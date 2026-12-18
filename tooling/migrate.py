"""Upgrade machine definitions without rewriting contributor C++ or audio code."""
import argparse
import difflib
import json
from pathlib import Path
import re
import sys
from tempfile import NamedTemporaryFile

from . import definition_v2, definitions, parameters
from .formats import require
from .machines import tree

CHECKS = {
    'enum buckets': r'>>\s*16.*>>\s*15|\bchoice\s*\(',
    'numeric captions': r'%\s*10\b|\b(?:snprintf|sprintf)\s*\(',
    'note names': r'"C"\s*,\s*"C#"',
    'hardware constants': r'\b44100\b|\btrack\s*<\s*8\b',
    'DSP or math': r'\b(?:noise|sine|sin|exp2|xorshift)\w*\b',
    'platform dependencies': r'(?:sdk/platform|/platform/|extern "C".*sdk_)',
}


def report(root, definition):
    labels = {label for p in definition['parameters'] for label in [p['label'], *p['mapping'].get('labels', [])] if label}
    for file in tree(root):
        if file.suffix not in ('.cpp', '.h', '.hpp', '.cc') or 'vendor' in file.relative_to(root).parts:
            continue
        source = file.read_text(encoding='utf-8')
        found = [name for name, pattern in CHECKS.items() if re.search(pattern, source)]
        if len(set(re.findall(r'"([^"\n]+)"', source)) & labels) >= 2:
            found.append('repeated labels')
        if found:
            print(f'Review {file.relative_to(root)} for ' + ', '.join(found))


def migrate(root, dry_run, *, generate_only=False, against=None, suggestions=True):
    root = Path(root).resolve()
    path = root / 'definition.json'
    require(path.resolve() == path, 'Refusing a redirected definition')
    kind = json.loads((root / 'machine.json').read_bytes())['kind']
    before = path.read_bytes()
    old = definition_v2.read(path, kind)
    raw = json.loads(before)
    new = definition_v2.upgrade(raw)
    checked = definitions.validate_definition(new, kind)
    if against:
        previous = json.loads(Path(against).read_bytes())
        definitions.validate_definition(previous, kind)
        baseline = definitions.validate_definition(definition_v2.upgrade(previous), kind)
        require(baseline['id'] == checked['id'] and definition_v2.identity(baseline) == definition_v2.identity(checked),
                '/savedOrder: incompatible saved slots or choices. Restore the published IDs and order')
    if old['schema'] == 2 and not generate_only:
        new.setdefault('savedOrder', definition_v2.identity(checked))
    parameters.header(checked, kind)
    if suggestions:
        report(root, checked)
    after = (json.dumps(new, indent=2, ensure_ascii=False) + '\n').encode() if new != raw and not generate_only else before
    if dry_run:
        print(''.join(difflib.unified_diff(before.decode().splitlines(True), after.decode().splitlines(True),
                                          'definition.json', 'definition.json')), end='')
        print('Would generate .opxy/generated/' + parameters.include(checked))
        return
    parameters.editor_copy(root, checked, kind)
    if after != before:
        with NamedTemporaryFile(dir=root, delete=False) as f:
            temp = Path(f.name)
            f.write(after)
        try:
            require(path.read_bytes() == before, 'Definition changed during migration')
            temp.replace(path)
        finally:
            temp.unlink(missing_ok=True)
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
                against=args.against, suggestions=command == 'migrate')
    except (OSError, ValueError, KeyError, TypeError) as error:
        print(f'FAIL: {error}', file=sys.stderr)
        return 1
    return 0
