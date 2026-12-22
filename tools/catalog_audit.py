"""Which machines use which optional SDK features, across one or more populations of machines.

A population is a collection file of {"path": ...} entries (local/catalog/collection.json from
`python sdk.py catalog fetch`) or a folder searched for machines (a private repository, a folder of
fixtures). Each machine's features are what its machine.json and definition.json declare, and the
optional callbacks and helpers its own C++ uses (tests, tools and previews excluded). Extensions
declaring a master processor are scanned for the optional display callback too.

    python tools/catalog_audit.py --population public=local/catalog/collection.json \\
        --population private=<folder of private machines> --out local/audit

Writes audit.json (every machine's features) and features.md (each feature's users per population).
A private population's results stay with whoever runs the tool: share the counts, not the sources.
"""
import argparse
import json
import os
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))

from tooling import definitions as D  # noqa: E402
from tooling.formats import require  # noqa: E402
from tooling import roles  # noqa: E402

MACHINE_FIELDS = ('identity', 'base', 'sources', 'includes', 'icon', 'presetDefaults', 'presets', 'samples',
                  'dryParameter', 'dryLevel', 'graphics', 'title')
IGNORED = {'.git', 'node_modules', '__pycache__', '.venv', 'local', 'build', 'dist', 'tests', 'test', 'tools',
           'web', 'simulator', 'preview', 'scripts', 'docs'}
SOURCES = ('.cpp', '.cc', '.h', '.hpp', '.inc', '.c')
# Optional callbacks and helpers a machine's own C++ uses, by pattern.
CALLBACKS = {
    'callback.settled': r'\bbool\s+settled\s*\(',
    'callback.display_parameter_reset': r'\bdisplay_parameter_reset\s*\(',
    'callback.player_step': r'\bvoid\s+step\s*\(\s*State\s*&',
    'callback.player_loop': r'\bvoid\s+loop\s*\(\s*State\s*&',
    'callback.player_running': r'\bbool\s+running\s*\(\s*const\s+State\s*&',
    'callback.player_turns_only': r'\bturns_only\s*\(',
    'callback.player_save_load': r'\bu32\s+save\s*\(\s*const\s+State',
    'callback.player_global': r'\bsave_global\s*\(',
    'callback.edit_parameter': r'\bedit_parameter\s*\(',
    'callback.edit_model_parameter': r'\bedit_model_parameter\s*\(',
    'callback.track_process': r'\btrack_process\s*\(',
    'helper.page_header': r'\bpage_header\s*\(',
    'helper.header_amount': r'\bheader_amount\s*\(',
    'helper.NoteTracker': r'\bNoteTracker\b',
    'helper.native_routine': r'\bOPXY_NATIVE\s*\(',
    'helper.quotient16': r'\bquotient16\s*\(',
    'helper.LeasePool': r'\bLeasePool\b',
    'helper.clock_ticks': r'\bclock_ticks\s*\(',
    'helper.state_extra': r'\bstate_extra\s*\(',
    'helper.control_interaction': r'\bcontrol_interaction::latest\s*\(',
    'helper.device_identity': r'\bdevice_identity\s*\(',
    'helper.tone_offset': r'\btone_offset\s*\(',
    'helper.sample_kernel': r'\bsample_(?:interpolate|crossfade)\s*\(',
}


def load(path):
    try:
        return json.loads(Path(path).read_text(encoding='utf-8'))
    except (OSError, ValueError) as error:
        return {'__error__': str(error)}


def machine_folders(source):
    """The machine folders of a population: a collection file's machine paths, relative to the file,
    or every folder below `source` holding machine.json and definition.json."""
    source = Path(source)
    if source.is_file():
        document = load(source)
        require('machines' in document, f'{source}: not a collection file')
        return [source.parent / entry['path'] for entry in document['machines']]
    require(source.is_dir(), f'{source}: no such collection file or folder')
    found = []
    for folder, folders, files in os.walk(source):
        folders[:] = sorted(f for f in folders if f not in IGNORED)
        if 'machine.json' in files and 'definition.json' in files:
            found.append(Path(folder))
    return sorted(found)


def extension_folders(source):
    """Extension folders of a collection file (its "extensions" entries), or below a folder."""
    source = Path(source)
    if source.is_file():
        return [source.parent / entry['path'] for entry in load(source).get('extensions', [])]
    found = []
    for folder, folders, files in os.walk(source):
        folders[:] = sorted(f for f in folders if f not in IGNORED)
        if 'extension.json' in files:
            found.append(Path(folder))
    return sorted(found)


def source_text(folder):
    text = []
    for path, folders, files in os.walk(folder):
        folders[:] = sorted(f for f in folders if f not in IGNORED)
        for name in sorted(files):
            if name.endswith(SOURCES):
                text.append((Path(path) / name).read_text(encoding='utf-8', errors='replace'))
    return '\n'.join(text)


def declared(kind, machine, definition):
    """The optional features a machine declares, by name (machine.*, definition.*, resources.*, display.*,
    trackControl.*, trackStage.*)."""
    out = [f'machine.{field}' for field in MACHINE_FIELDS if field in machine]
    for key in ('press', 'hidePages', 'shift'):
        if key in definition:
            value = definition[key]
            out.append(f'definition.{key}' + (f'={value}' if isinstance(value, str) else ''))
    parameters = definition.get('parameters', [])
    if any(isinstance(p, dict) and p.get('absent') for p in parameters):
        out.append('definition.absent')
    if roles.implementation_kind(kind) in ('synth', 'effect') and len(parameters) > D.SYNTH_POSITIONS:
        out.append('definition.alternates')
    policy = roles.definition_role(kind)
    required = policy.required if policy else ()
    for key, value in definition.get('resources', {}).items():
        if key == 'display':
            if 'display' not in required:
                out.append('resources.display')
            out += [f'display.{k}' for k in D.EXTENDED_KEYS if value.get(k)]
            continue
        if key == 'trackControl':
            out.append('resources.trackControl')
            out += [f'trackControl.{k}' for k in D.CONTROL_OPTIONS if value.get(k) not in (None, False)]
            continue
        if key == 'trackStage':
            out.append('resources.trackStage')
            out += ['trackStage.audio'] if value.get('audio') else []
            continue
        if key in required or value in (0, None, False, [], {}):
            continue
        out.append(f'resources.{key}')
    return out


def machine_record(folder, population):
    machine, definition = load(folder / 'machine.json'), load(folder / 'definition.json')
    errors = [name for name, document in (('machine.json', machine), ('definition.json', definition))
              if '__error__' in document]
    kind = machine.get('kind', '?')
    text = source_text(folder)
    features = [] if errors else declared(kind, machine, definition)
    features += [name for name, pattern in CALLBACKS.items() if re.search(pattern, text)]
    return {'population': population, 'id': definition.get('id', folder.name), 'folder': str(folder), 'kind': kind,
            'sdk': machine.get('sdk'), 'features': sorted(features), 'errors': errors}


def extension_record(folder, population):
    extension = load(folder / 'extension.json')
    text = source_text(folder)
    features = [f'extension.{key}' for key in sorted(extension)
                if key not in ('schema', 'id', 'name', 'description', 'note', 'claims', 'actions')]
    features += [f'claim.{c}' for c in extension.get('claims', [])] + [f'action.{a}' for a in extension.get('actions', [])]
    features += [f'capability.{c}' for c in extension.get('capabilities', [])]
    features += [name for name, pattern in CALLBACKS.items() if re.search(pattern, text)]
    return {'population': population, 'id': extension.get('id', folder.name), 'folder': str(folder),
            'kind': 'extension', 'sdk': None, 'features': sorted(features), 'errors': []}


def audit(populations):
    """Every machine's and extension's record, for {population name: collection file or folder}."""
    records = []
    for name, source in populations.items():
        records += [machine_record(folder, name) for folder in machine_folders(source)]
        records += [extension_record(folder, name) for folder in extension_folders(source)]
    return records


def matrix(records, populations):
    """features.md: each feature's users in each population, the names listed when few."""
    users = {}
    for record in records:
        for feature in record['features']:
            users.setdefault(feature, {}).setdefault(record['population'], []).append(record['id'])
    lines = ['| Feature | ' + ' | '.join(populations) + ' | Total |', '|---|' + '---|' * (len(populations) + 1)]
    for feature in sorted(users, key=lambda f: (-sum(map(len, users[f].values())), f)):
        cells = []
        for population in populations:
            ids = sorted(users[feature].get(population, []))
            cells.append(f'{len(ids)}' + (f' ({", ".join(ids)})' if 0 < len(ids) <= 5 else ''))
        lines.append(f'| `{feature}` | ' + ' | '.join(cells) + f' | {sum(map(len, users[feature].values()))} |')
    counts = {p: sum(1 for r in records if r['population'] == p) for p in populations}
    head = ['# Optional feature usage', '', 'Machines and extensions per population: ' +
            ', '.join(f'{p} {n}' for p, n in counts.items()) + '.', '']
    return '\n'.join(head + lines) + '\n'


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--population', action='append', required=True, metavar='NAME=PATH',
                        help='a population: a collection file or a folder of machines (repeatable)')
    parser.add_argument('--out', type=Path, required=True, help='folder for audit.json and features.md')
    args = parser.parse_args(argv)
    populations = {}
    for value in args.population:
        name, _, path = value.partition('=')
        require(name and path and name not in populations, f'Invalid or repeated population: {value}')
        populations[name] = Path(path)
    records = audit(populations)
    args.out.mkdir(parents=True, exist_ok=True)
    (args.out / 'audit.json').write_text(json.dumps(records, indent=1) + '\n', encoding='utf-8')
    (args.out / 'features.md').write_text(matrix(records, list(populations)), encoding='utf-8')
    print(f'{len(records)} machines and extensions: {args.out / "features.md"}')


if __name__ == '__main__':
    main()
