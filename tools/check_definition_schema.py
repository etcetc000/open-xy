"""Check schema 2 editor support against a collection without changing any machine."""
import argparse
import json
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))

from tooling import definition_v2, definitions, parameters
from tooling.machines import machine_at, read_collection


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--collection', type=Path, required=True)
    args = parser.parse_args()
    try:
        from jsonschema import Draft202012Validator
    except ImportError:
        parser.error('Install jsonschema with Draft 2020-12 support for this optional corpus check')
    schema = json.loads((ROOT / 'sdk/schema/definition.v2.json').read_bytes())
    Draft202012Validator.check_schema(schema)
    validator = Draft202012Validator(schema)
    count = 0
    for entry in read_collection(args.collection):
        if 'path' not in entry:
            continue
        root = Path(entry['path'])
        machine = machine_at(root)
        source = json.loads((root / 'definition.json').read_bytes())
        candidate = definition_v2.upgrade(source)
        checked = definitions.validate_definition(candidate, machine.kind)
        for error in validator.iter_errors(candidate):
            parser.error(f'{machine.id} {error.json_path} {error.message}')
        parameters.header(checked, machine.kind)
        count += 1
    if not count:
        parser.error('The collection contains no machines')
    print(f'PASS: {count} definitions passed the SDK, editor schema and header generator')


if __name__ == '__main__':
    main()
