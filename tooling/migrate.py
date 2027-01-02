"""Upgrade definitions and apply mechanical SDK edits. Review the diff before opting into v2."""
import argparse
import difflib
import json
from pathlib import Path
import re
import sys
from tempfile import NamedTemporaryFile

from . import definition_v2, definitions, parameters, roles
from .formats import require
from .machines import check_player_steps, tree
from .machines.features import machine_features
from .machines.versions import sdk_version
from .migration_map import TABLE, rewrite

CHECKS = {
    'C++17 using declarations': r'\busing\s+(?:::)?opxy::',
    'enum buckets': r'>>\s*16.*>>\s*15|\bchoice\s*\(',
    'digit formatters': r"'0'\s*\+",
    'screen input': r'\b(?:AudioInput|TelemetryInput|EncoderInput|LevelInput|draw::Input|WithEncoderActivity|WithOutputLevels)\b',
    'numeric captions': r'%\s*10\b|\b(?:snprintf|sprintf)\s*\(',
    'note names': r'"C"\s*,\s*"C#"',
    'hardware constants': r'\b44100[uUlLfF]*\b|\btrack\s*<\s*8\b',
    'DSP or math': r'\b(?:noise|sine|sin|exp2|xorshift|rand|lcg|prng|rng)\w*\b',
    'platform dependencies': r'(?:sdk/platform|/platform/|opxy::(?:detail|platform)::|\b(?:sdk|opxy)_\w+\s*\()',
}


def sources(root, definition, apply):
    controls = definition['parameters'] + definition.get('shift', [])
    labels = {label for p in controls for label in [p.get('label'), *p.get('mapping', {}).get('labels', [])] if label}
    for model in definition.get('models', []):
        labels.update([model['name'], *model['labels']])
    for file in tree(root):
        if file.suffix not in ('.cpp', '.h', '.hpp', '.cc', '.cxx', '.hxx') or any(
                part.lower() in ('vendor', 'third_party', 'external') for part in file.relative_to(root).parts):
            continue
        require(file.resolve() == file and file.is_file(), f'Refusing a redirected source {file}')
        before = file.read_bytes()
        source = before.decode('utf-8')
        found = [name for name, pattern in CHECKS.items() if re.search(pattern, source, re.I)]
        found.extend(f'{key} -> {target}' for key, target in TABLE['review'].items() if key in source)
        if len(set(re.findall(r'"([^"\n]+)"', source)) & labels) >= 2:
            found.append('repeated labels')
        if found:
            print(f'Review {file.relative_to(root)} for ' + ', '.join(found))
        if apply:
            after = rewrite(source).encode()
            if before != after:
                yield file, before, after


def replace(path, expected, data):
    """Stage next to the source, preserving permissions and refusing stale inputs."""
    temp = None
    try:
        with NamedTemporaryFile(dir=path.parent, delete=False) as f:
            temp = Path(f.name)
            f.write(data)
        require(path.resolve() == path and path.read_bytes() == expected, f'{path.name} changed during migration')
        temp.chmod(path.stat().st_mode)
        temp.replace(path)
    finally:
        if temp:
            temp.unlink(missing_ok=True)


def migrate(root, dry_run, *, generate_only=False, against=None, suggestions=True, source_edits=False):
    root = Path(root).resolve()
    path = root / 'definition.json'
    require(path.resolve() == path, 'Refusing a redirected definition')
    record = json.loads((root / 'machine.json').read_bytes())
    version = sdk_version(record.get('sdk'))
    role = roles.manifest(record, version)
    kind = roles.implementation_kind(role)
    before = path.read_bytes()
    old = definition_v2.read(path, role, sdk=version)
    raw = json.loads(before)
    new = definition_v2.upgrade(raw)
    checked = definitions.validate_definition(new, role, sdk=version)
    if version[0] == 2:
        timed_step = role == 'player' and check_player_steps(root, checked['id'], checked['resources'].get('lifecycle') == 1)
        machine_features(record, version, checked, timed_step)
    if against:
        previous = json.loads(Path(against).read_bytes())
        definitions.validate_definition(previous, kind)
        baseline = definitions.validate_definition(definition_v2.upgrade(previous), kind)
        require(baseline['id'] == checked['id'] and definition_v2.identity(baseline) == definition_v2.identity(checked),
                '/savedOrder: incompatible saved slots or choices. Restore the published IDs and order')
        # Generated IDs can follow positions. Only the published labels identify legacy
        # choices, even if the working copy was already converted in a separate step.
        if previous['schema'] == 1:
            for group in ('parameters', 'shift'):
                for index, parameter in enumerate(previous.get(group, [])):
                    labels = parameter['mapping'].get('labels')
                    if labels is not None:
                        require(checked[group][index]['mapping'].get('labels') == labels,
                                f'/savedOrder/{group}/{index}: restore the published choice labels and order')
    if old['schema'] == 2 and not generate_only:
        new.setdefault('savedOrder', definition_v2.identity(checked))
    parameters.header(checked, kind)
    changes = list(sources(root, checked, source_edits)) if suggestions else []
    after = (json.dumps(new, indent=2, ensure_ascii=False) + '\n').encode() if new != raw and not generate_only else before
    if before != after:
        changes.append((path, before, after))
    if dry_run or source_edits:
        for file, original, revised in changes:
            name = file.relative_to(root).as_posix()
            print(''.join(difflib.unified_diff(original.decode().splitlines(True), revised.decode().splitlines(True),
                                              'a/' + name, 'b/' + name)))
    if source_edits:
        print('Review callbacks and experimental features before selecting ^2.0 in machine.json. '
              'DSP and math suggestions require manual review.')
    if dry_run:
        print('Would generate .opxy/generated/' + parameters.include(checked))
        return
    done = []
    try:
        for file, original, revised in changes:
            replace(file, original, revised)
            done.append((file, original, revised))
        parameters.editor_copy(root, checked, kind)
    except (OSError, ValueError):
        for file, original, revised in reversed(done):
            replace(file, revised, original)
        raise
    print(f'{checked["id"]} generated .opxy/generated/' + parameters.include(checked))


def main(command, argv):
    parser = argparse.ArgumentParser(prog='sdk.py ' + command, description=__doc__)
    if command == 'definition':
        parser.add_argument('action', choices=('upgrade', 'generate'))
    parser.add_argument('--machine', type=Path, required=True)
    parser.add_argument('--dry-run', action='store_true')
    parser.add_argument('--against', type=Path, help='Previous published definition.json for saved-slot comparison')
    args = parser.parse_args(argv)
    try:
        migrate(args.machine, args.dry_run, generate_only=getattr(args, 'action', '') == 'generate',
                against=args.against, suggestions=command == 'migrate', source_edits=command == 'migrate')
    except (OSError, ValueError, KeyError, TypeError) as error:
        print(f'FAIL: {error}', file=sys.stderr)
        return 1
    return 0
