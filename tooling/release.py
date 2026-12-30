"""Release the builder site: the catalog's machines in a verified kit, then the site.

1. Fetch every published catalog machine at its pinned commit, confirming
   its tag (sdk.py catalog fetch --tags).
2. Pack every one of them the loader loads as a verified .xymod file (sdk.py catalog package).
3. Export the release kit with the startup loader and those files, the rest compiled in, and the
   SDK's own extensions (extensions/, such as cpu), with release verification on the release host
   (sdk.py kit).
4. Build the site around the kit and deploy it to Cloudflare: --deploy beta
   from staging (beta.open-xy.com), --deploy production from main
   (open-xy.com). --dry-run builds and checks everything without publishing.

Stock files, the kit and the site stay outside every checkout.
"""
import argparse
import os
from pathlib import Path
import subprocess
import sys

from .extensions import development_capabilities, extension_at
from .formats import require
from .native import STOCK_CONTENT
from .pipeline import NO_WINDOW, ROOT, add_overwrite_argument, fresh_output

# The site each deployment publishes, and the branch it comes from (docs/builder.md).
TARGETS = {'beta': ('staging', ['--env', 'beta']), 'production': ('main', [])}


def run(command, **options):
    print('$ ' + ' '.join(str(part) for part in command), flush=True)
    subprocess.run([str(part) for part in command], cwd=ROOT, check=True, creationflags=NO_WINDOW, **options)


def git(*arguments):
    result = subprocess.run(['git', *arguments], cwd=ROOT, capture_output=True, text=True, check=True,
                            creationflags=NO_WINDOW)
    return result.stdout.strip()


def branch():
    return git('rev-parse', '--abbrev-ref', 'HEAD')


def published(source):
    """The checkout is exactly the reviewed branch: no local edits, nothing unpushed or behind."""
    git('fetch', '--quiet', 'origin', source)
    return not git('status', '--porcelain') and git('rev-parse', 'HEAD') == git('rev-parse', 'origin/' + source)


def outside_checkouts(path):
    """No folder above the path is a git checkout: firmware and stock content stay out of every one."""
    path = Path(os.path.abspath(path))
    return not any((folder / '.git').exists() for folder in (path, *path.parents))


def main(argv=None):
    parser = argparse.ArgumentParser(prog='sdk.py release', description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--stock-os', type=Path, required=True)
    parser.add_argument('--stock-content', type=Path, default=STOCK_CONTENT,
                        help="the folder holding op1_factory.json (default: this repository's copy)")
    parser.add_argument('--out', type=Path, required=True, help='new folder outside every checkout: kit and site')
    add_overwrite_argument(parser)
    parser.add_argument('--deploy', choices=sorted(TARGETS), help='publish the site to this Cloudflare environment')
    parser.add_argument('--dry-run', action='store_true', help='build and check the deployment without publishing')
    parser.add_argument('--preview-cxx', default='clang++', help='Clang++ with wasm32/wasm-ld')
    parser.add_argument('--host-cxx', default='g++', help='host C++17 compiler for the release fixtures')
    parser.add_argument('--toolchain', help='pinned binutils directory (default: local/toolchain/bin)')
    parser.add_argument('--compiler', help='pinned Blackfin GCC bundle root (default: local/toolchain)')
    parser.add_argument('--reuse-check', action='store_true',
                        help="reuse this tree's passing native check with the same stock files, tools and --host-cxx "
                             '(sdk.py kit --reuse-check)')
    parser.add_argument('--fail-fast', action='store_true',
                        help='stop the release checks at the first failing test module (sdk.py kit --fail-fast)')
    parser.add_argument('--full-check', action='store_true',
                        help='run every release test module, reusing no earlier module pass (sdk.py kit --full-check)')
    parser.add_argument('--bundles', type=Path,
                        help='the folder holding the site bundles catalog/bundles.json lists for this release')
    args = parser.parse_args(argv)
    try:
        require(args.deploy or not args.dry_run, '--dry-run checks a deployment: name it with --deploy')
        require(outside_checkouts(args.out), 'Keep --out outside every checkout: the kit holds firmware and stock content')
        if args.deploy and not args.dry_run:
            source, _options = TARGETS[args.deploy]
            require(branch() == source, f'Deploy {args.deploy} from {source}; this checkout is on {branch()}')
            require(published(source), f'Deploy exactly origin/{source}: commit, push or pull first')
        out = fresh_output(args.out, args.overwrite,
                           [args.stock_os, args.stock_content, *filter(None, (args.toolchain, args.compiler))])
        python = sys.executable
        run([python, 'sdk.py', 'catalog', 'fetch', '--tags'])
        kit, packages = out / 'kit', out / 'packages'
        tools = [*(['--toolchain', args.toolchain] if args.toolchain else []),
                 *(['--compiler', args.compiler] if args.compiler else [])]
        # A machine that cannot be a file is named and stays compiled into the kit (browser_kit.kit_collection_entries).
        # Each with its browser preview file beside it (tooling/package_preview.py).
        run([python, 'sdk.py', 'catalog', 'package', '--out', packages, '--cxx', args.preview_cxx, *tools])
        # The SDK's own extensions ship with the SDK, not the catalog (browser_kit.sdk_extension); those for
        # developers alone (extensions/dev) do not ship.
        folders = [ROOT / Path(name).parent for name in sorted(git('ls-files', ':(glob)extensions/*/extension.json').split())]
        own = [arg for folder in folders if not set(extension_at(folder).capabilities) & set(development_capabilities())
               for arg in ('--extension', folder)]
        run([python, 'sdk.py', 'kit', '--collection', ROOT / 'local/catalog/collection.json', *own,
             '--stock-os', args.stock_os.resolve(), '--stock-content', args.stock_content.resolve(),
             '--preview-cxx', args.preview_cxx, '--host-cxx', args.host_cxx, '--out', kit,
             '--loader-base', '--packages', packages, *tools,
             *(['--reuse-check'] if args.reuse_check else []), *(['--fail-fast'] if args.fail_fast else []),
             *(['--full-check'] if args.full_check else []), '--check-report', out / 'checks.json'])
        print('Release kit: ' + str(kit / 'kit.json'))
        print('Test modules run and reused: ' + str(out / 'checks.json'))
        if args.deploy:
            _source, options = TARGETS[args.deploy]
            # The builder's own tests, then the release site built around this kit.
            run(['npm', 'run', 'test:web'], shell=os.name == 'nt')
            environment = dict(os.environ, OPEN_XY_KIT=str(kit / 'kit.json'), OPEN_XY_OUT_DIR=str(out / 'site'))
            # Listed site bundles are published beside the site (vite.config.mjs listedBundles).
            if args.bundles:
                environment['OPEN_XY_BUNDLES'] = str(args.bundles.resolve())
            run(['node', 'tools/deploy_cloudflare.mjs', *options, *(['--dry-run'] if args.dry_run else [])],
                env=environment)
            print(('Checked, not published: ' if args.dry_run else 'Published: ') +
                  ('beta.open-xy.com' if args.deploy == 'beta' else 'open-xy.com'))
        return 0
    except (ValueError, OSError, subprocess.SubprocessError) as error:
        print('FAIL: ' + str(error), file=sys.stderr)
        return 1
