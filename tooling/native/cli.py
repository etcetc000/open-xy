"""Open-XY native / cli."""
import argparse
import json
import shutil
import subprocess
import sys
import xml.etree.ElementTree as ET
from pathlib import Path
from .. import startup_label
from ..formats import require, sha
from ..loadable import budgets, loader_source, xymod
from ..machines import layout_memory, read_collection, read_layout
from ..memory import CHOICES as MEMORY_CHOICES, EXPANDED, FULL, build_memory, summary as memory_label
from ..pipeline import (
    add_overwrite_argument, document, fresh_output, read, require_release_host, resolve_toolchain,
    tool_paths
)
from .compile import compiler_paths
from .objects import memory_summary
from .package import package_loadable_base, package_memory, verification
from .settings import STOCK_CONTENT


def add_collection_arguments(parser):
    parser.add_argument('--collection', type=Path,
                        help='collection file of {"path": ...} machine and extension folders, such as '
                             'local/catalog/collection.json from python sdk.py catalog fetch')
    parser.add_argument('--machine', type=Path, action='append', default=[],
                        help='a machine folder to add to the collection; repeatable')
    parser.add_argument('--extension', type=Path, action='append', default=[],
                        help='an extension folder to add to the collection; repeatable')


def selected_collection(args):
    return read_collection(args.collection, args.machine, args.extension)


COMMANDS = {
    'compile': 'Compile and link the collection into the native module alone; needs no stock files.',
    'build': 'Build firmware: link the collection into stock OP-XY 1.2.1 and check the result.',
    'verify': 'Rebuild an existing package independently and compare it (release host only).',
}


def main(argv=None, command=None):
    from . import build, compile_collection, configuration, package_collection
    command = command or 'build'
    parser = argparse.ArgumentParser(prog='sdk.py ' + command, description=COMMANDS[command] + ' No device operations.')
    parser.add_argument('--toolchain', type=Path, help='pinned binutils directory (default: local/toolchain/bin)')
    parser.add_argument('--compiler', type=Path, help='pinned Blackfin GCC bundle root (default: local/toolchain)')
    if command == 'verify':
        parser.add_argument('--package', type=Path, required=True)
    else:
        parser.add_argument('--out', type=Path, required=True)
        add_overwrite_argument(parser)
    if command != 'compile':
        parser.add_argument('--stock-os', type=Path, required=True)
        parser.add_argument('--stock-content', type=Path, default=STOCK_CONTENT,
                            help="the folder holding op1_factory.json (default: this repository's copy)")
    if command != 'verify':  # a package records its own collection
        parser.add_argument('--profiling', choices=('on', 'off'), default='on',
                            help='per-voice diagnostic timing (default: on for SDK development builds)')
        parser.add_argument('--sweep', choices=('on', 'off'),
                            help='time each synth control through its positions on the device '
                                 '(docs/profiling.md; default: on with profiling)')
        parser.add_argument('--mix', choices=('on', 'off'),
                            help='end the diagnostic with several synths rendering together, and each alone '
                                 '(docs/profiling.md; default: on with profiling)')
        if command == 'build':
            parser.add_argument('--late', choices=('on', 'off'),
                                help='count late blocks while a project plays (docs/profiling.md#late-blocks-while-you-play; '
                                     'default: on with profiling). Off with --mix off, a profiling build is the image '
                                     'the browser builder links with profiling')
        add_collection_arguments(parser)
        parser.add_argument('--layout', type=Path,
                            help="the machine numbers your OP-XY's projects use: the layout.json of your last build")
        parser.add_argument('--memory', choices=MEMORY_CHOICES,
                            help='module memory: standard (2 MiB); expanded, the experimental 3.84 MiB the browser '
                                 'builder offers, which shrinks the stock application heap and may be unstable under '
                                 'heavy use; or full, the experimental layout that moves the stock OS so the module '
                                 'and one heap share about 220 MiB per processor (default: what --layout records, '
                                 'else standard; full with --loader-base or --loadable, which take full or standard '
                                 'alone)')
        parser.add_argument('--loader-base', action='store_true',
                            help='include the startup loader of machines and extensions kept in their own files, even with none named '
                                 '(docs/loadable.md)')
    if command == 'build':
        parser.add_argument('--loadable', action='append', default=[], metavar='ID',
                            help='experimental: link this machine or extension apart, loaded on the device at run time (docs/loadable.md)')
        parser.add_argument('--loadable-root', default=xymod.DEFAULT_ROOT,
                            help=f'the device folder holding open-xy/ (default {xymod.DEFAULT_ROOT})')
        parser.add_argument('--loadable-preload', action='store_true',
                            help='development: the GUI role, where the benchmark runs, places every enabled '
                                 'machine\'s audio part too; a profiling build then measures loaded machines '
                                 '(docs/profiling.md)')
        parser.add_argument('--loadable-disagree', metavar='ID',
                            help='development: the GUI role reports this loaded machine wrong, so the two '
                                 'processors disagree and leave it off (docs/loadable.md)')
        parser.add_argument('--loadable-drop', choices=sorted(loader_source.DROPS),
                            help='development: the first of these messages between the processors is not sent, '
                                 'so the start has to recover (docs/loadable.md)')
        parser.add_argument('--loadable-leave', type=int, default=None, metavar='MS',
                            help='development: a machine nothing uses leaves memory after this long instead of '
                                 f'{loader_source.LEAVE_MS} ms, and an illegal instruction fills what it gives back, so a '
                                 'late call into it stops the OS (docs/loadable.md)')
        parser.add_argument('--loadable-heap-budget', type=int, default=None, metavar='BYTES',
                            help='development: the heap the start\'s mods may take in all on each processor, '
                                 f'instead of {budgets.FULL_BUDGET} (full memory), or {budgets.HEAP_BUDGET} audio and '
                                 f'{budgets.GUI_BUDGET} GUI (standard) (a stress test past them: see docs/loadable.md)')
        parser.add_argument('--drum-probe', action='append', default=[], metavar='KIT:MODEL:LEVEL',
                            help='repeatable fixed full-polyphony test, with and without M3 (profiling only)')
    from .. import benchmark, local_platform
    from contextlib import ExitStack
    local_platform.declare(parser)
    if command == 'compile':
        parser.add_argument('--stock-os', type=Path, help='authenticated stock for a local address hook')
    args = parser.parse_args(argv)
    stack = ExitStack()
    # A failed command removes only the --out folder it created itself.
    created = command != 'verify' and not args.out.exists()
    try:
        if command != 'verify':
            sweep = (args.sweep or args.profiling) == 'on'
            require(args.profiling == 'on' or not sweep, 'A control sweep needs --profiling on')
            mix = (args.mix or args.profiling) == 'on'
            require(args.profiling == 'on' or not mix, 'The mixed workload needs --profiling on')
        if command == 'verify':
            require_release_host()  # only its tools reproduce published package bytes
        if command != 'compile':
            require((args.stock_content / 'op1_factory.json').is_file(),
                    f'--stock-content must be the folder holding op1_factory.json '
                    f'(a copy of the device\'s /content): {args.stock_content}')
        # A package records the collection it was built from.
        entries = package_collection(args.package) if command == 'verify' else selected_collection(args)
        stack.enter_context(local_platform.session(entries, args.allow_local_platform_extensions, args.stock_os))
        layout = read_layout(args.layout) if command != 'verify' and args.layout else None
        # An explicit --memory wins; otherwise a layout's build keeps the memory it used, and one with the
        # startup loader has full memory.
        memory = (package_memory(args.package) if command == 'verify' else
                  build_memory(args.memory, layout_memory(args.layout) if args.layout else None,
                               args.loader_base or bool(getattr(args, 'loadable', ()))))
        # A hardware-profiling build counts late blocks while a project plays (LateBlocks.hpp); a package records it.
        # `compile` (the module alone, as the builder links it) never has it.
        late = (document(args.package / 'manifest.json').get('late_blocks', False) if command == 'verify' else
                command == 'build' and (args.late or args.profiling) == 'on')
        require(command != 'build' or args.profiling == 'on' or not late, 'The late-block counter needs --profiling on')
        loader_base = package_loadable_base(args.package) if command == 'verify' else args.loader_base
        loadable = (document(args.package / 'manifest.json').get('loadable', {}).get('machines', ()) if command == 'verify'
                    else getattr(args, 'loadable', ()))
        profile, machines, definitions = configuration(entries, layout, memory, late, loader_base=loader_base,
                                                       loadable=loadable)
        if command == 'build':
            stack.enter_context(benchmark.drum_probes(args.drum_probe, machines, args.profiling == 'on'))
        elif command == 'verify':
            manifest = document(args.package / 'manifest.json')
            stack.enter_context(benchmark.drum_probes(manifest.get('drum_probes', []), machines, manifest['profiling']))
        if memory in (EXPANDED, FULL):
            print('Experimental: ' + memory_label(profile))
        tools = resolve_toolchain(args.toolchain, args.compiler)
        tool_paths(tools[0])
        compiler_paths(tools[1])
        if command == 'compile':
            require(not any(m.contains(args.out) for m in machines), 'Keep build output outside every machine folder')
            output = fresh_output(args.out, args.overwrite, [*tools, *(m.root for m in machines)])
            _module, report, _patches = compile_collection(output, *tools, profile, machines, definitions,
                                                           startup_label.release_version(), args.profiling == 'on',
                                                           sweep, mix)
            print(json.dumps(report['sizes'], indent=2))
            print('Memory ' + memory_summary(report['memory'], report['sizes']['allocated_span_bytes'],
                                            report['module_bytes']))
            if report.get('heap_voices'):
                print('Heap voices, reserved from the stock heap at boot: ' + ', '.join(
                    f'{name} {size / 1024:.1f} KiB' for name, size in report['heap_voices'].items()))
            if len(report['linked']) < len(machines):
                print('Not every machine fits at once: linked the official machines and the extensions that fit with them; '
                      'each other machine fits on its own, and each extension beside the official machines.')
            print('Non-bootable development module; not an OS image.')
        elif command == 'verify':
            stock, catalog = read(args.stock_os), read(args.stock_content / 'op1_factory.json')
            expected_stock = profile['full_memory']['stock_sha256'] if profile.get('full_memory') else profile['stock_sha256']
            require(sha(stock) == expected_stock, 'Stock OS hash mismatch')
            print(json.dumps(verification(stock, catalog, args.package.resolve(), *tools), indent=2))
        else:
            output, result = build(args.out, *tools, args.stock_os, args.stock_content, entries, layout,
                                   args.profiling == 'on', sweep, args.overwrite, memory, late, mix, args.loadable,
                                   args.loadable_root, args.loadable_preload, args.loadable_disagree,
                                   loader_base=loader_base, loadable_heap_budget=args.loadable_heap_budget,
                                   loadable_drop=args.loadable_drop, loadable_leave=args.loadable_leave)
            print(json.dumps(result, indent=2))
            print('Local experimental package: ' + str(output))
            candidate = output / 'candidate'
            print('Files to install (docs/build.md, step 5), in ' + str(candidate) + ':')
            for path in sorted(p for p in candidate.rglob('*') if p.is_file()):
                print('  ' + path.relative_to(candidate).as_posix())
            print('Machine numbers: ' + str(output / 'layout.json') + ' (pass it as --layout to your next build)')
            print('With the OP-XY in file-transfer mode, copy everything in one step: ' +
                  f'python sdk.py device push {candidate}')
        return 0
    except (ValueError, OSError, KeyError, ET.ParseError, subprocess.SubprocessError) as error:
        print('ERROR: ' + str(error), file=sys.stderr)
        for stream in ('output', 'stderr'):
            if isinstance(error, subprocess.CalledProcessError) and getattr(error, stream, None):
                print(getattr(error, stream), file=sys.stderr)
        if created and args.out.exists():
            shutil.rmtree(args.out)
        return 1
    finally:
        stack.close()
