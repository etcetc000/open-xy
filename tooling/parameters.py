"""Small, deterministic per-machine parameter headers for all three compilers."""
import json
from pathlib import Path
import re
import sys

from . import definition_v2, definitions, parameter_math
from .formats import require

SUFFIX = dict(none='', hz=' Hz', ms=' ms', s=' s', db=' dB', cents='c', semitones=' st',
              percent='%', ratio=':1', bpm=' BPM')


def caption(p, word):
    """Reference for the caption at the saved control word, before buffer truncation."""
    style = p['caption']
    position = parameter_math.position(word)
    if style == 'custom' or p.get('absent'):
        return ''
    if style == 'stock00to99':
        return f'{((position >> 8) * 100) >> 23:02}'
    if style == 'enumLabel':
        labels = p['mapping']['labels']
        return labels[parameter_math.choice(word, len(labels))]
    if style == 'division':
        from .hardware import DIVISIONS
        return DIVISIONS[position >> 28][0]
    n = parameter_math.interpolate(position, p['samples'])
    places = p['precision']
    digits = str(abs(n)).zfill(places + 1)
    if places:
        digits = digits[:-places] + '.' + digits[-places:]
    sign = '-' if n < 0 else '+' if p['sign'] == 'always' else ''
    return sign + digits + (SUFFIX[p['unit']] if style == 'valueWithUnit' else '')


def upper(name):
    return ''.join(s[:1].upper() + s[1:] for s in re.split('[-_]+', name))


def unique(name, taken):
    candidate = name
    while candidate in taken or candidate in definitions.CXX_KEYWORDS:
        candidate += 'Control'
    if name != candidate:
        print(f'warning: generated {candidate} instead of {name} to avoid a C++ name collision', file=sys.stderr)
    taken.add(candidate)
    return candidate


def array(values):
    return '{' + ', '.join(str(x) for x in values) + '}'


def models(rows, custom_defaults=False):
    body = []
    for row in rows:
        body.append('{' + ', '.join([json.dumps(row['name']), str(row['count']),
                    array(map(json.dumps, row['labels'])), array(row.get('defaults', []))]) + '}')
    result = """
namespace params {
struct Model { const char* name; opxy::u32 count; const char* labels[8]; opxy::u8 defaults[8]; };
static constexpr Model kModels[] = """ + array(body) + """;
inline const Model& modelAt(opxy::u32 index) {
    return kModels[index < sizeof(kModels) / sizeof(kModels[0]) ? index : 0];
}
}
inline const char* model_name(opxy::u32 model) { return params::modelAt(model).name; }
inline opxy::u32 parameter_count(opxy::u32 model) { return params::modelAt(model).count; }
inline const char* parameter_name(opxy::u32 model, opxy::u32 slot) {
    return slot < parameter_count(model) ? params::modelAt(model).labels[slot] : "";
}
"""
    if custom_defaults:
        return result
    return result + """inline void drum_defaults(opxy::u32 key, opxy::u8* model, opxy::u8* words) {
    *model = static_cast<opxy::u8>((key >= 53 ? key - 53 : 0) % """ + str(len(rows)) + """);
    for(unsigned i=0;i<8;++i) words[i]=params::kModels[*model].defaults[i];
}
"""


def header(definition, kind):
    from .adapters.display import player_frame
    if definition['schema'] == 1:
        definition = definitions.validate_definition(definition_v2.upgrade(definition), kind)
    namespace = definition['id']
    lines = ['// Generated from definition.json. Do not edit.', '#pragma once',
             '#include <opxy/parameters/Caption.hpp>', '#include <opxy/ui/ExtendedFrame.hpp>',
             f'namespace {namespace} {{', 'namespace params {']
    fields, rows, functions = [], [], []
    used = {'Id', 'Values', 'Table', 'Frame', 'Model', 'modelAt', 'normalized', 'words', 'kTable', 'mapped'}
    slots = list(definition['parameters'])
    if definition.get('shift'):
        slots += [None] * (8 - len(slots)) + definition['shift']
    for i, p in enumerate(slots):
        if not p or p.get('absent'):
            # A blank alternate can explicitly clear a column. Other gaps own none.
            position = p.get('control', 255) if p else 255
            rows.append('{"", "", nullptr, nullptr, 0, 1, 0, opxy::parameters::Caption::Custom, '
                        f'opxy::parameters::Mapping::Linear, 0, {position}, 0, false}}')
            continue
        name = unique(upper(p['id']), used)
        method = unique(name[0].lower() + name[1:], used)
        fields.append(f'{name} = {i}')
        mapping = p['mapping']['kind']
        samples = labels = 'nullptr'
        count = 0
        value = f'normalized(Id::{name})'
        if mapping == 'enum':
            if any(s.startswith('label:') for s in p['savedChoices']):
                print(f"warning: {p['id']} uses positional choices. Supply stable choice IDs.", file=sys.stderr)
            keys = set()
            choices = [unique(upper(k), keys) for k in p['choiceIds']]
            lines.append(f'enum class {name} : opxy::u8 ' + array(choices) + ';')
            count = len(choices)
            labels = f'kChoices{i}'
            lines.append(f'static constexpr const char* {labels}[] = ' +
                         array(map(json.dumps, p['mapping']['labels'])) + ';')
            functions.append(f'constexpr {name} {method}() const {{ return static_cast<{name}>({value}.toChoice({count})); }}')
        else:
            functions.append(f'constexpr opxy::parameters::NormalizedValue {method}() const {{ return {value}; }}')
            if 'samples' in p:
                samples = f'kSamples{i}'
                count = len(p['samples'])
                lines.append(f'inline constexpr opxy::i32 {samples}[] = ' + array(p['samples']) + ';')
                scale = p['scale']
                suffix = 'Mapped'
                if p['unit'] == 'cents':
                    scale, suffix = 100, 'CentiCents'
                elif p['unit'] == 'none':
                    scale = 10000
                table = samples
                if scale != p['scale']:
                    try:
                        exact = parameter_math.integer_table(p['mapping'], scale)
                    except ValueError:
                        scale, suffix = p['scale'], 'Mapped'
                    else:
                        table = f'kMapped{i}'
                        lines.append(f'inline constexpr opxy::i32 {table}[] = ' + array(exact) + ';')
                getter = unique(method + suffix, used)
                constant = unique(f'k{name}Scale', used)
                functions += [f'static constexpr opxy::u32 {constant} = {scale};',
                              f'constexpr opxy::i32 {getter}() const {{ return {value}.fromTable({table}); }}']
        rows.append(array([json.dumps(p['label']), json.dumps(SUFFIX[p['unit']]), samples, labels,
                           int(p['default'] * 0x7fffffff + 0.5), p.get('scale', 1), count,
                           'opxy::parameters::Caption::' + upper(p['caption']),
                           'opxy::parameters::Mapping::' + upper(mapping), p['precision'], p.get('control', i % 4),
                           p.get('steps', 0), str(p['sign'] == 'always').lower()]))
    # Strings have local relocations on Blackfin. Keep pointer-bearing tables
    # local to the units that use them, and share the large numeric arrays.
    lines.extend(['enum class Id : opxy::u8 ' + array(fields) + ';',
                  f'static constexpr opxy::parameters::Table<{len(rows)}, {len(definition["parameters"])}> kTable = ' + array([array(rows)]) + ';',
                  'class Values {', '    const opxy::i32* words_;', 'public:',
                  '    constexpr explicit Values(const opxy::i32* words) : words_(words) {}',
                  '    constexpr opxy::parameters::NormalizedValue normalized(Id id) const {',
                  '        return opxy::parameters::NormalizedValue{words_[static_cast<unsigned>(id)]};', '    }',
                  *('    ' + f for f in functions), '};', '} // namespace params'])
    if definition['resources'].get('display'):
        lines.append('using Frame = ' + player_frame(definition['resources']['display']) + ';')
    if 'models' in definition:
        lines.append(models(definition['models'], definition.get('drumDefaults') == 'custom'))
    lines += [f'}} // namespace {namespace}', '']
    return '\n'.join(lines)


def include(definition):
    return f'opxy_generated/{definition["id"]}/parameters.hpp'


def write(directory, definition, kind):
    """Generate into a build-owned folder. Existing checked-out headers are never build inputs."""
    directory = Path(directory)
    path = directory / include(definition)
    require(path.resolve().is_relative_to(directory.resolve()), 'Generated parameter header leaves the build')
    path.parent.mkdir(parents=True, exist_ok=True)
    data = header(definition, kind).encode()
    if not path.exists() or path.read_bytes() != data:
        # Multiple compiler jobs can request the same machine at once.
        from tempfile import NamedTemporaryFile
        with NamedTemporaryFile(dir=path.parent, delete=False) as output:
            temp = Path(output.name)
            output.write(data)
        try:
            try:
                temp.replace(path)
            except PermissionError:
                if not path.is_file() or path.read_bytes() != data:
                    raise
        finally:
            temp.unlink(missing_ok=True)
    return directory


def paths(directory, definition, kind):
    if definition.get('schema') != 2:
        return []
    return [write(directory, definition, kind)]


def editor_copy(root, definition, kind):
    from tempfile import NamedTemporaryFile
    folder = root / '.opxy'
    generated = folder / 'generated'
    dest = generated / include(definition)
    require(dest.resolve() == dest.absolute(), 'Refusing a redirected generated header')
    dest.parent.mkdir(exist_ok=True, parents=True)
    ignore = folder / '.gitignore'
    if not ignore.exists():
        with ignore.open('x', encoding='utf-8') as f:
            f.write('*\n')
    data = header(definition, kind).encode()
    if dest.exists() and dest.read_bytes() == data:
        return
    with NamedTemporaryFile(dir=dest.parent, delete=False) as output:
        temp = Path(output.name)
        output.write(data)
    try:
        temp.replace(dest)
    finally:
        temp.unlink(missing_ok=True)
