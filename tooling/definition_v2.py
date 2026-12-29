"""Schema 2 controls. Project the saved words onto the existing firmware contract."""
from copy import deepcopy
import json
import re

from . import definitions as v1, parameter_math, roles
from .formats import require
from .hardware import AUX_TRACKS

UNITS = ('none', 'hz', 'ms', 's', 'db', 'cents', 'semitones', 'percent', 'ratio', 'bpm')
STYLES = ('stock00to99', 'value', 'valueWithUnit', 'enumLabel', 'division', 'custom')
STYLES_V1 = {
    'ratio': ('ratio', 'valueWithUnit', 1), 'duration': ('ms', 'valueWithUnit', 0),
    'percent': ('none', 'stock00to99', 0), 'division': ('none', 'division', 0),
    'enum': ('none', 'enumLabel', 0), 'bipolar': ('percent', 'valueWithUnit', 0),
    'semitones': ('semitones', 'valueWithUnit', 1),
}


class Definition(dict):
    """Validated runtime projection. Never accept derived fields from JSON."""


def check(ok, path, rule, hint):
    require(ok, f'{path}: {rule}. {hint}')


def choice_ids(labels):
    result = []
    for i, label in enumerate(labels):
        parts = re.findall('[A-Za-z0-9]+', label)
        name = ''.join(part.title() for part in parts)
        name = name[:1].lower() + name[1:]
        if not name or not name[0].isalpha() or name in result:
            name = f'choice{i}'
        while name in result:
            name += 'x'
        result.append(name)
    return result


def identity(value):
    """Parameter order, Shift packing and enum encodings are independent of artwork."""
    result = {}
    for group in ('parameters', 'shift'):
        result[group] = []
        for p in value.get(group, []):
            names = p['mapping'].get('labels', [])
            ids = p.get('savedChoices') or [v['id'] if isinstance(v, dict) else v for v in names]
            result[group].append([p['id'], bool(p.get('absent')), ids])
    return result


def upgrade(value):
    result = deepcopy(value)
    if result['schema'] == 2:
        return result
    result['schema'] = 2
    for group in ('parameters', 'shift'):
        for i, p in enumerate(result.get(group, [])):
            p['slot'] = i
            display = p.pop('display')
            unit, style, precision = STYLES_V1[display]
            p.update(unit=unit, caption=style)
            if precision:
                p['precision'] = precision
            if display in ('bipolar', 'semitones'):
                p['sign'] = 'always'
            if display == 'enum':
                labels = p['mapping']['labels']
                p['mapping']['labels'] = [dict(id=k, label=s) for k, s in zip(choice_ids(labels), labels)]
    result['savedOrder'] = identity(result)
    return result


def named_layout(value, kind):
    layout = value.pop('layout', {})
    check(isinstance(layout, dict) and set(layout) <= {'pages', 'shift'}, '/layout',
          'unknown layout', 'List pages of up to four parameter IDs')
    for key, rows in layout.items():
        group = 'parameters' if key == 'pages' else 'shift'
        controls = value.get(group, [])
        ids = [p.get('id') for p in controls]
        path = '/layout/' + key
        check(isinstance(rows, list) and 1 <= len(rows) <= 2 and
              all(isinstance(r, list) and 1 <= len(r) <= 4 for r in rows), path,
              'invalid page count or size', 'Use one or two rows of one to four IDs')
        flat = [v for row in rows for v in row if v is not None]
        check(all(isinstance(v, str) for v in flat) and sorted(flat) == sorted(ids), path,
              'missing or duplicate control', 'List each ID once, using null for gaps')
        for i, p in enumerate(controls):
            page = next(n for n, r in enumerate(rows) if p['id'] in r)
            column = rows[page].index(p['id'])
            wired = group == 'shift' or kind not in ('synth', 'drum', 'effect', 'master') or i < 4
            check(page == i // 4 and (not wired or column == i % 4), path,
                  'position would move a fixed firmware slot', 'Keep primary and Shift slots in saved order')
            if not wired:
                check(p.get('control', column) == column, path, 'conflicting control', 'Remove the control field')
                p['control'] = column


def parameter(p, path, i, kind, shift):
    allowed = {'id', 'default', 'mapping', 'label', 'absent', 'control', 'description', 'steps',
               'caption', 'precision', 'sign', 'slot', 'unit'}
    if kind == 'synth' and not shift:
        allowed.add('toggle' if i >= 4 else 'pressStep')
    check(set(p) <= allowed, path, 'unexpected parameter field', 'Use unit and caption instead of display')
    check(type(p.get('slot', i)) is int and p.pop('slot', i) == i, path + '/slot',
          'slot differs from its saved position', 'Restore the original array order')
    check(isinstance(p.get('description', ''), str), path + '/description', 'text required', 'Use a string')
    if 'steps' in p:
        check(not shift and not p.get('absent') and kind in ('synth', 'effect', 'player', 'drum') and
              type(p['steps']) is int and 2 <= p['steps'] <= 255, path + '/steps',
              'invalid encoder count', 'Use 2 to 255 positions for a main control')
    mapping = p.get('mapping')
    check(isinstance(mapping, dict), path + '/mapping', 'missing mapping', 'Declare a mapping object')
    enum = mapping.get('kind') == 'enum'
    if enum:
        labels = mapping.get('labels')
        check(isinstance(labels, list), path + '/mapping/labels', 'missing choices', 'List 2 to 256 choices')
        ids, names, saved = [], [], []
        for n, entry in enumerate(labels):
            where = f'{path}/mapping/labels/{n}'
            if isinstance(entry, str):
                saved.append('label:' + entry)
                entry = dict(id=f'choice{n}', label=entry)
            check(isinstance(entry, dict) and set(entry) == {'id', 'label'} and
                  isinstance(entry['id'], str) and re.fullmatch('[a-z][a-zA-Z0-9_-]{0,63}', entry['id'])
                  and entry['id'] not in ids, where, 'invalid or duplicate choice ID', 'Give each choice a stable ID')
            if len(saved) == n:
                saved.append(entry['id'])
            ids.append(entry['id'])
            names.append(entry['label'])
        p['choiceIds'] = ids
        p['savedChoices'] = saved
        mapping['labels'] = names
        check('steps' not in p, path + '/steps', 'enum steps are implicit', 'Remove steps')
    unit = p.setdefault('unit', 'none')
    style = p.setdefault('caption', 'enumLabel' if enum else 'stock00to99')
    precision = p.setdefault('precision', 0)
    sign = p.setdefault('sign', 'auto')
    check(unit in UNITS, path + '/unit', 'unsupported unit', 'Use ' + ', '.join(UNITS))
    check(style in STYLES and (style in ('enumLabel', 'custom') if enum else style != 'enumLabel')
          and (style not in ('division', 'enumLabel') or unit == 'none'),
          path + '/caption', 'incompatible style or mapping', 'Use enumLabel for choices or a numeric style')
    check(type(precision) is int and 0 <= precision <= 4, path + '/precision',
          'precision outside 0..4', 'Use an integer decimal count')
    check(sign in ('auto', 'always'), path + '/sign', 'invalid sign', 'Use auto or always')
    display = 'enum' if enum else 'division' if style == 'division' else 'percent'
    legacy = {k: v for k, v in p.items() if k in ('id', 'default', 'mapping', 'label', 'control', 'absent', 'toggle', 'pressStep')}
    legacy['display'] = display
    if enum:
        # The v1 validator checks the remaining fields and the enum length and uniqueness.
        check(all(isinstance(s, str) and re.fullmatch(r'[A-Za-z0-9 .:*+_/-]{1,15}', s) for s in names)
              and len(set(names)) == len(names), path + '/mapping/labels',
              'invalid choice labels', 'Use distinct short printable names')
        legacy['mapping'] = dict(mapping, labels=[str(n) for n in range(len(names))])
    try:
        v1.validate_parameter(legacy, not shift and i >= 4 and kind in ('synth', 'drum', 'effect', 'master'),
                              kind in ('synth', 'drum'))
    except ValueError as error:
        raise diagnostic(path, str(error)) from error
    p['display'] = display
    if not enum:
        try:
            p['samples'], p['scale'] = samples(p)
        except ValueError as error:
            check(style not in ('value', 'valueWithUnit'), path + '/mapping', str(error),
                  'Use a less extreme mapping or a custom caption')
    return legacy


def samples(p):
    mapping = p['mapping']
    percent = p['unit'] == 'percent'
    scale = 10 ** p['precision']
    if percent:
        scale *= 100
    return list(parameter_math.integer_table(mapping, scale)), scale


def validate(value, kind, *, sdk=None):
    role = kind
    kind = roles.check_role(value, role, sdk)
    if isinstance(value, Definition):
        return value
    check(type(value['schema']) is int, '/schema', 'invalid version', 'Use the integer 2')
    value = deepcopy(value)
    for k in ('$schema', 'description'):
        check(isinstance(value.get(k, ''), str), '/' + k, 'text required', 'Use a string')
    for group in ('parameters', 'shift'):
        entries = value.get(group, [])
        check(isinstance(entries, list) and all(isinstance(p, dict) and isinstance(p.get('id'), str)
              for p in entries), '/' + group, 'invalid list', 'Use control objects with IDs')
    named_layout(value, kind)
    if isinstance(value.get('resources'), dict):
        control = value['resources'].get('trackControl')
        if isinstance(control, dict) and control.get('aux') in (['externalCv'], 'externalCv'):
            control['aux'] = list(AUX_TRACKS)
    for key in ('models', 'savedOrder', 'drumDefaults'):
        check(key not in value or value[key] is not None, '/' + key, 'null is invalid', 'Omit this field if unused')
    order = value.pop('savedOrder', None)
    models = value.pop('models', None)
    defaults = value.pop('drumDefaults', None)
    check(defaults is None or (defaults == 'custom' and models is not None), '/drumDefaults',
          'invalid drum defaults', 'Use custom with models or omit this field')
    value.pop('$schema', None)
    legacy = dict(value, schema=1)
    legacy.pop('description', None)
    for group in ('parameters', 'shift'):
        if group in value:
            legacy[group] = [parameter(p, f'/{group}/{i}', i, kind, group == 'shift')
                             for i, p in enumerate(value[group])]
    v1.validate_legacy(legacy, role, sdk=sdk)
    if order is not None:
        check(identity(value) == order, '/savedOrder', 'saved slots or choices would change',
              'Restore the IDs and order or migrate saved data first')
    if models is not None:
        check(kind == 'drum' and isinstance(models, list) and len(models) == value['resources']['modelCount'],
              '/models', 'model count mismatch', 'Declare one entry per drum model')
        if defaults == 'custom':
            value['drumDefaults'] = defaults
        for i, model in enumerate(models):
            check(isinstance(model, dict) and {'name', 'count'} <= model.keys()
                  and model.keys() <= {'name', 'count', 'labels', 'defaults'}
                  and type(model['count']) is int and 1 <= model['count'] <= 8,
                  f'/models/{i}', 'invalid drum model', 'Supply a name and a count from 1 to 8')
            model.setdefault('labels', [p['label'] for p in value['parameters'][:model['count']]])
            check(isinstance(model['labels'], list) and len(model['labels']) == model['count']
                  and ((defaults == 'custom' and 'defaults' not in model)
                       or (isinstance(model.get('defaults'), list) and len(model['defaults']) == model['count']
                           and all(type(n) is int and 0 <= n <= 127 for n in model['defaults']))),
                  f'/models/{i}', 'invalid drum model', 'Match count to 1..8 labels and defaults in 0..127')
            for name in [model['name'], *model['labels']]:
                try:
                    v1.control_label(name)
                except ValueError as error:
                    check(False, f'/models/{i}', str(error), 'Use a short model name and labels')
        value['models'] = models
    return Definition(value)


def diagnostic(path, message):
    if not path and message.startswith('Machine ') and ': its ID names' in message:
        return ValueError(f'/id: {message}')
    if not path and message.startswith(('Machine name', 'Invalid identifier')):
        return ValueError(f'/id: {message}. Choose a unique lower-case machine ID')
    if message == 'Linear mapping must increase':
        return ValueError(f'{path}/mapping/maximum: {message}. Set maximum above minimum')
    for key in ('maximum', 'minimum', 'exponent', 'default', 'label', 'control', 'mapping', 'preset', 'display'):
        if key in message.lower():
            path += ('/mapping/' if key in ('maximum', 'minimum', 'exponent') else '/') + key
            break
    return ValueError(f'{path or "/"}: {message}. Check the declared fields and limits in docs/parameters.md')


def line_of(text, pointer):
    """Locate a JSON value without matching keys inside strings or sibling objects."""
    tokens = iter(re.finditer(r'"(?:\\.|[^"\\])*"|[^\s,:{}\[\]"]+|[{}\[\]]', text))
    lines = {}

    def walk(token, path):
        lines[path] = text.count('\n', 0, token.start()) + 1
        if token[0] in ('{', '['):
            i = 0
            for child in tokens:
                if child[0] in ('}', ']'):
                    break
                name = str(i)
                if token[0] == '{':
                    name = json.loads(child[0]).replace('~', '~0').replace('/', '~1')
                    child = next(tokens)
                walk(child, path + '/' + name)
                i += 1
    walk(next(tokens), '')
    while pointer not in lines:
        pointer = pointer.rpartition('/')[0]
    return lines[pointer]


def read(path, kind, *, sdk=None):
    text = path.read_text(encoding='utf-8')
    try:
        return v1.validate_definition(json.loads(text), kind, sdk=sdk)
    except json.JSONDecodeError as error:
        raise ValueError(f'{path}:{error.lineno}: /: {error.msg}. Fix the JSON syntax') from error
    except (ValueError, TypeError, KeyError) as error:
        message = str(error)
        if not message.startswith('/'):
            message = str(diagnostic('', message))
        line = line_of(text, message.split(':', 1)[0])
        raise ValueError(f'{path}:{line}: {message}') from error
