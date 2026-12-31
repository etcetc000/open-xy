"""Link each catalog alternative in CI. A device build still checks exactly what was selected."""
import argparse
from pathlib import Path
import subprocess
import sys
import tempfile

from .catalog import write_collection
from .extensions import catalog_groups, extension_at
from .machines import read_collection
from .pipeline import ROOT


def compile_catalog(collection, out):
    """Run the usual native checks for every LFO owner without altering the fetched catalog."""
    entries = read_collection(collection)
    machines = [Path(e['path']) for e in entries if 'path' in e]
    extensions = [extension_at(e['extension']) for e in entries if 'extension' in e]
    plan = next((Path(e['hot_code']) for e in entries if 'hot_code' in e), None)
    groups = catalog_groups(extensions)
    with tempfile.TemporaryDirectory(prefix='opxy-catalog-') as temp:
        for i, group in enumerate(groups):
            source = collection
            if len(groups) > 1:
                source = write_collection(Path(temp) / str(i), machines, [e.root for e in group], plan)
            target = out if not i else out.with_name(f'{out.name}-{i + 1}')
            subprocess.run([sys.executable, str(ROOT / 'sdk.py'), 'compile', '--collection', str(source),
                            '--out', str(target)], check=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--collection', required=True, type=Path)
    parser.add_argument('--out', required=True, type=Path)
    args = parser.parse_args()
    compile_catalog(args.collection, args.out)
