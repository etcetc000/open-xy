"""Open-XY adapters / common."""
import json
from pathlib import Path
from typing import NamedTuple
from .. import platform_files
from ..definitions import ROOT, output_gain, output_level
from ..formats import require


# An effect's shift-row controls follow its eight parameter words (slots 8..11).
SHIFT_SLOT = 8

TEMPLATES = ROOT / 'sdk/platform/opxy-1.2.1'
# The init preset's authored settings, shared with builder/core.mjs's defaultPreset
# (which embeds this same file's content at its import). Engine params, the
# machine's type and its amp overrides are merged in at default_preset below.
DEFAULT_PRESET_TEMPLATE = json.loads((Path(__file__).parents[1] / 'default_preset.json').read_text(encoding='utf-8'))


def expand(template, values, destination, root=TEMPLATES):
    if root == TEMPLATES:
        template = platform_files.relative(template)
    source = (root / template).read_text(encoding='utf-8')
    for key, value in values.items():
        source = source.replace('@' + key + '@', str(value))
    require('@' not in source, 'Unexpanded template ' + template)
    destination = Path(destination)
    destination.write_text(source, encoding='utf-8', newline='\n')
    return destination

# The method-table entry stock calls each block for the level it multiplies a voice by after the
# render (voice.cpp.in, drum_voice.cpp.in, sample_voice.cpp.in). Without an output gain the entry
# stays stock's own method, so the adapter's text, and its object, are as before.
DEFAULT_LEVEL = 'opxy::platform::kVoiceDefaultMethod.pointer()'


def loaded(m):
    """Whether a synth's adapter is the base's, around its own file's parts (tooling/loadable/eligible.py in_parts)."""
    from ..loadable.eligible import in_parts
    return in_parts(m)


def level_values(m):
    """A voice adapter's LEVEL_METHOD and LEVEL_FUNCTION for the machine's outputGainDb."""
    gain = output_gain(m.definition['resources'])
    if not gain:
        return dict(LEVEL_METHOD=DEFAULT_LEVEL, LEVEL_FUNCTION='')
    return dict(LEVEL_METHOD=f'reinterpret_cast<const void*>(&{m.prefix}_output_level)',
                LEVEL_FUNCTION=f'// The level stock gives each voice after its render: its own engine level raised by\n'
                               f'// outputGainDb, {gain:g} dB (docs/machines/synth.md#output-gain). Stock asks once a block.\n'
                               f'static opxy::i32 {m.prefix}_output_level() {{ return {output_level(gain):#010x}; }}\n')


class Row(NamedTuple):
    """A machine's row in one of the SDK's shared tables, which startup builds from the selected
    machines' records (MachineTables.cpp, tooling/records.py): the C++ it needs first
    (declarations and static data, inside extern "C"), the row's initializer, and any function
    it names (outside extern "C")."""
    declarations: tuple
    value: str
    definitions: str = ''


def host_tables(destination, headers, tables, machines, usings=()):
    """For host checks: tables as startup builds them from these machines' records, in their
    order, as one source defining each table and its count as MachineTables.cpp does. Each
    table is (C++ type, symbol, count symbol or None for a table that ends with an empty row,
    row function)."""
    declarations, definitions, body = [], [], []
    for type_name, symbol, count, row in tables:
        rows = [r for r in map(row, machines) if r is not None]
        for r in rows:
            declarations += [d for d in r.declarations if d not in declarations]
            if r.definitions:
                definitions.append(r.definitions)
        body.append(f'static const {type_name} {symbol}_rows[] = {{\n' + ''.join(f'    {r.value},\n' for r in rows) +
                     '    {}\n};')
        body.append(f'const {type_name}* {symbol} = {symbol}_rows;')
        if count:
            body.append(f'opxy::u32 {count} = {len(rows)};')
    source = ('// Generated for host checks: tables as startup builds them from these machines\' records\n'
              '// (MachineTables.cpp).\n' + ''.join(f'#include "{h}"\n' for h in headers) +
              'extern "C" {\n' + ''.join(d + '\n' for d in declarations) + '}\n' +
              ''.join(f'using {u};\n' for u in usings) + ''.join(d + '\n' for d in definitions) +
              '\n'.join(body) + '\n')
    destination = Path(destination)
    destination.write_text(source, encoding='utf-8', newline='\n')
    return destination


def stock_identity(m):
    """A machine's stock identity in the shape the templates expand."""
    return dict(native_name=m.native_name, symbol_prefix=m.prefix)
