"""Check machine and extension folders anywhere, as their repositories' CI does.

For each machine: its records and sources against this SDK, a browser preview
build of a synth or drum kit, its own host tests (tests/*.cpp, compiled against the SDK
headers and run) and an estimate of its CPU cost next to Open-XY's core
machines'. For each extension: its extension.json and sources against the SDK's
registry and source rules, and its own host tests, which it must have.
Optionally a native compile of every folder together. No stock files and no device.
"""
import argparse
from concurrent.futures import ProcessPoolExecutor
import contextlib
import io
import json
import os
from pathlib import Path
from . import local_platform
import shutil
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET

from . import boundary, cpu
from .formats import require
from .machines import machine_at
from .memory import CHOICES as MEMORY_CHOICES, STANDARD
from .native import check_sources, host_units
from .pipeline import NO_WINDOW, ROOT
from .language import PORTABLE_STD


def parameter_paths(m, scratch):
    from .parameters import paths
    return paths(scratch, getattr(m, 'definition', None) or {}, m.kind) if hasattr(m, 'kind') else []


def host_tests(m, host_cxx, scratch):
    """Compiles and runs each tests/*.cpp of a machine or extension; its own checks."""
    tests = sorted((m.root / 'tests').glob('*.cpp'))
    for test in tests:
        binary = scratch / (m.id + '-' + test.stem + ('.exe' if os.name == 'nt' else ''))
        # The folder's include paths, as its preview and native builds use them.
        includes = [ROOT / 'sdk/include', *local_platform.headers(m.root), *parameter_paths(m, scratch), m.root,
                    *(m.root / extra for extra in getattr(m, 'includes', ()))]
        # Its own units' defines (native.own_unit_defines): a track instrument player's Controls.instrument.
        from . import machine_modules
        from .native import own_unit_defines
        flags = [host_cxx, PORTABLE_STD, '-O2', '-Wall', '-Werror', *own_unit_defines(m),
                 *('-I' + str(path) for path in includes)]
        if getattr(m, 'drum_synth', False):
            from .platform_files import PLATFORM
            flags.extend(['-include', str(PLATFORM / 'synth/DrumSynth.hpp')])
        # Drum tests link their extra units. The other kinds include the sources they exercise.
        sources = [test, *machine_modules.sources(m), *(m.root / s for s in (m.sources if getattr(m, 'kind', None) == 'drum' else ()))]
        if getattr(m, 'kind', None) in ('synth', 'drum', 'sample', 'effect', 'player'):
            from . import runtime
            flags.append(runtime.TABLES)
            objects = []
            for n, source in enumerate(sources):
                obj = scratch / f'{test.stem}-{n}.o'
                result = subprocess.run([*flags, '-c', str(source), '-o', str(obj)], capture_output=True,
                                        text=True, timeout=300, creationflags=NO_WINDOW)
                require(result.returncode == 0, f'{m.id}: {test.name} does not compile:\n{result.stdout}{result.stderr}')
                objects.append(obj)
            imports = boundary.host_imports(m.id, objects)
            providers = boundary.host_providers(imports) + boundary.host_tables(imports)
            command = [*flags, *map(str, objects), *providers]
        else:
            command = [*flags, *map(str, sources)]
        command += [*map(str, host_units(m)), '-o', str(binary)]
        result = subprocess.run(command, capture_output=True, text=True, timeout=300, creationflags=NO_WINDOW)
        require(result.returncode == 0, f'{m.id}: {test.name} does not compile:\n{result.stdout}{result.stderr}')
        result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=300, creationflags=NO_WINDOW)
        require(result.returncode == 0, f'{m.id}: {test.name} failed:\n{result.stdout}{result.stderr}')
    return len(tests)


def drum_storage(m, host_cxx, scratch):
    """A drum kit's models, as its parameter_count names them, fit its storage: one of
    more than 16 models holds at most 15 that use all eight controls (DrumStorage.hpp)."""
    count = m.definition['resources']['modelCount']
    probe = scratch / (m.id + '-drum-storage.cpp')
    probe.write_text(f'''#include "core.h"
#include "engine.cpp"
#include <cstdio>
int main() {{
    unsigned full = 0, over = 0;
    for (opxy::u32 model = 0; model < {count}; ++model) {{
        const opxy::u32 controls = {m.definition['id']}::parameter_count(model);
        full += controls == 8;
        over += controls > 8;
    }}
    std::printf("%u %u\\n", full, over);
    return 0;
}}
''', encoding='utf-8')
    binary = scratch / (m.id + '-drum-storage' + ('.exe' if os.name == 'nt' else ''))
    includes = [ROOT / 'sdk/include', *local_platform.headers(m.root), *parameter_paths(m, scratch), m.root,
                *(m.root / extra for extra in getattr(m, 'includes', ()))]
    from . import machine_modules
    from .native import own_unit_defines
    command = [host_cxx, PORTABLE_STD, '-O2', *own_unit_defines(m), *('-I' + str(path) for path in includes),
               str(probe), *map(str, machine_modules.sources(m)),
               *(str(m.root / source) for source in m.sources), '-o', str(binary)]
    result = subprocess.run(command, capture_output=True, text=True, timeout=300, creationflags=NO_WINDOW)
    require(result.returncode == 0, f'{m.id}: its models\' control counts do not compile:\n{result.stdout}{result.stderr}')
    result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=60, creationflags=NO_WINDOW)
    full, over = map(int, result.stdout.split())
    require(not over, f'{m.id}: {over} models claim more than eight controls')
    require(count <= 16 or full <= 15,
            f'{m.id}: {full} of its {count} models use all eight controls; a kit of more than 16 models '
            'stores at most 15 such (docs/api.md, synthesis drum kits)')
    return full


def drawn_player(m, host_cxx, scratch):
    """A note player's own drawn page (SDK 1.26): its artwork against its declared display,
    then its display on the host with player.cpp, as the device unit compiles them, over a
    held key's frames: every frame valid. Returns the frames drawn."""
    from .adapters import catalog_defaults, display_input_type, player_frame
    from . import machine_modules
    from .native import own_unit_defines, validate_panel
    validate_panel(m)
    display = m.definition['resources']['display']
    from .adapters.display import screen_arguments
    view = screen_arguments(m, m.definition, 'player', 'input')
    input_type = display_input_type(m.definition)
    words = ', '.join(str(word << 16) for word in catalog_defaults(m.definition))
    paged = 'true' if m.definition.get('press') == 'page' else 'false'
    probe = scratch / (m.id + '-drawn-page.cpp')
    # The check's own names live in opxy_page_check and the player's are called by its namespace, so no
    # name a player gives its own code (a frame(), a state) can clash with them.
    probe.write_text(f'''// Generated by sdk.py test: {m.id}'s own page over a held key's frames.
#include <opxy/ui/EncoderActivity.hpp>
#include "player.cpp"
#include "display.cpp"
{view["HISTORY"]}#include <cstdio>
namespace opxy_page_check {{
typedef {player_frame(display)} Frame;
template<class S> auto next_update(S& s, const opxy::player::Controls& c, opxy::player::Update& u, int)
    -> decltype(update(s, c, u)) {{ return update(s, c, u); }}
template<class S> bool next_update(S&, const opxy::player::Controls&, opxy::player::Update&, long) {{ return false; }}
{m.definition['id']}::State state;
{m.definition['id']}::DisplayState display_state;
Frame frame;
// As the device unit asserts them (player_drawing.cpp.in).
static_assert(sizeof({m.definition['id']}::DisplayState) == {display['stateBytes']}, "Declared display size differs from C++ type");
static_assert(alignof({m.definition['id']}::DisplayState) == {display['stateAlignment']}, "Declared display alignment differs from C++ type");
static_assert(__is_trivial({m.definition['id']}::DisplayState) && __is_standard_layout({m.definition['id']}::DisplayState),
              "Display state must be trivial standard-layout data");
}}
int main() {{
    namespace subject = {m.definition['id']};
    opxy::player::Controls controls = {{}};
    const opxy::i32 defaults[8] = {{{words}}};
    for (int i = 0; i < 8; ++i) controls.value[i] = defaults[i];
    controls.lowest_key = 53;
    controls.bpm_x10 = 1200;
    subject::display_reset(opxy_page_check::display_state);
    opxy::draw::{input_type} input = {{}};
    input.elapsed = 17;
    input.held_notes = opxy::draw::notes_unavailable;
    input.amp.attack = input.amp.decay = input.amp.sustain = input.amp.release = opxy::draw::envelope_unavailable;
    int invalid = 0;
    for (int n = 0; n < 720; ++n) {{
        opxy::player::Plan plan;
        if (n == 30) subject::press(opxy_page_check::state, controls, 60, 100, plan);
        if (n == 600) subject::release(opxy_page_check::state, 60);
        // 120 BPM at 60 frames a second: 8 player steps a frame.
        opxy::player::Update change;
        for (int step = 0; step < 8; ++step)
            for (int k = 0; k < 8 && opxy_page_check::next_update(opxy_page_check::state, controls, change, 0); ++k) {{}}
        const unsigned row = {paged} && n >= 360 && n < 480 ? 4 : 0;
        for (unsigned i = 0; i < 8; ++i) input.slots[i] = controls.value[i];
        for (unsigned i = 0; i < 4; ++i) {{
            input.shown[i] = static_cast<opxy::u8>(row + i);
            input.parameters[i] = controls.value[row + i];
        }}
        subject::display(opxy_page_check::display_state, static_cast<const subject::State&>(opxy_page_check::state),
                         static_cast<const opxy::player::Controls&>(controls),
                         {view["SCREEN"]}, opxy_page_check::frame);
        invalid += !opxy::draw::valid(opxy_page_check::frame);
    }}
    std::printf("%d\\n", invalid);
    return 0;
}}
''', encoding='utf-8')
    binary = scratch / (m.id + '-drawn-page' + ('.exe' if os.name == 'nt' else ''))
    # Match the player unit's control layout, lifecycle and module bindings.
    command = [host_cxx, PORTABLE_STD, '-O2', '-Wall', '-Werror', '-Wno-unused-variable',
               *own_unit_defines(m),
               *('-I' + str(path) for path in parameter_paths(m, scratch)),
               '-I' + str(ROOT / 'sdk/include'), '-I' + str(m.root),
               *('-I' + str(p) for p in local_platform.headers(m.root)),
               str(probe), *map(str, machine_modules.sources(m)), '-o', str(binary)]
    result = subprocess.run(command, capture_output=True, text=True, timeout=300, creationflags=NO_WINDOW)
    require(result.returncode == 0, f'{m.id}: its own page does not compile with player.cpp, as the device unit '
            f'compiles it (display(DisplayState&, const State&, const player::Controls&, const draw::{input_type}&, Frame&)):\n'
            f'{result.stdout}{result.stderr}')
    result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=60, creationflags=NO_WINDOW)
    require(result.returncode == 0, f'{m.id}: its own page stopped on the host:\n{result.stdout}{result.stderr}')
    invalid = int(result.stdout.split()[0])
    require(not invalid, f'{m.id}: {invalid} of its 720 frames are invalid (opxy::draw::valid); the device skips them')
    return 720


def check_machine(root, cxx, host_cxx, no_cpu, scratch):
    """A machine's preview build, host tests and CPU estimate; its report."""
    m = machine_at(root)
    scratch.mkdir(parents=True)
    if m.definition.get('schema') == 2:
        from .parameters import editor_copy
        editor_copy(m.root, m.definition, m.kind)
    done = [f'{m.kind} {m.id} ({m.root})']
    from .preview import build, workbench_previewed
    if workbench_previewed(m):
        build(cxx, m, scratch / ('preview-' + m.id))
        done.append('preview built')
    if m.kind == 'player' and m.display == 'drawing':
        frames = drawn_player(m, host_cxx, scratch)
        done.append(f'own page drew {frames} valid frames')
    if m.kind == 'drum':
        full = drum_storage(m, host_cxx, scratch)
        done.append(f'{full} of {m.definition["resources"]["modelCount"]} models use all eight controls')
    count = host_tests(m, host_cxx, scratch)
    done.append(f'{count} host test{"s" * (count != 1)} passed')
    report = 'PASS: ' + '; '.join(done)
    return report if no_cpu else report + '\n' + cpu.summary(m, host_cxx, scratch)


def check_extension(root, host_cxx, scratch):
    """An extension's host tests, which it must have; its report."""
    from .extensions import extension_at
    e = extension_at(root)
    if e.instrument is not None:
        from .adapters.display import envelope_view
        from .native import validate_panel
        check_sources([e.instrument])
        validate_panel(envelope_view(e.instrument))
    elif not e.linked:
        return f'PASS: settings extension {e.id} ({e.root}): capabilities {", ".join(e.capabilities)}; no code to test'
    scratch.mkdir(parents=True)
    count = host_tests(e.instrument or e, host_cxx, scratch)
    require(count, f'{e.id}: an extension carries host tests in tests/*.cpp')
    return f'PASS: extension {e.id} ({e.root}); {count} host test{"s" * (count != 1)} passed'


ERRORS = (ValueError, OSError, KeyError, TypeError, ET.ParseError, subprocess.SubprocessError)


def captured(work):
    """Runs one check in a worker process: what it printed and reported, and its error if it failed."""
    check, *rest = work
    output = io.StringIO()
    with contextlib.redirect_stdout(output), contextlib.redirect_stderr(output):
        try:
            print(check(*rest))
            return output.getvalue(), None
        except ERRORS as error:
            return output.getvalue(), f'{Path(rest[0]).name}: {error}'


def write_report(path, results, firmware=None, error=None, memory=None):
    """Each checked folder's result, as `--report` keeps it: the SDK it was checked against, the totals and one
    record per folder (kind, ID, folder, pass or fail and its error)."""
    if path is None:
        return
    from .machines import SDK_VERSION
    failed = sum(r['status'] == 'fail' for r in results)
    document = {'schema': 1, 'sdk': '.'.join(map(str, SDK_VERSION)), 'passed': len(results) - failed,
                'failed': failed, 'results': results}
    if firmware:
        document['firmware'] = firmware
        document['memory'] = memory or STANDARD
    if error:
        document['error'] = str(error)
    document['status'] = 'fail' if failed or error else 'pass'
    Path(path).parent.mkdir(parents=True, exist_ok=True)
    Path(path).write_text(json.dumps(document, indent=1) + '\n', encoding='utf-8')


def main(argv=None, *, fetch_failures=()):
    parser = argparse.ArgumentParser(prog='sdk.py test', description=__doc__)
    parser.add_argument('--machine', type=Path, action='append', default=[], help='machine folder; repeatable')
    parser.add_argument('--extension', type=Path, action='append', default=[], help='extension folder; repeatable')
    parser.add_argument('--cxx', default='clang++', help='Clang++ with wasm32/wasm-ld, for synth, drum, effect and drawing-player previews')
    parser.add_argument('--host-cxx', default='c++', help='host C++17 compiler for tests/*.cpp')
    parser.add_argument('--no-cpu', action='store_true', help='skip the CPU estimate')
    parser.add_argument('--jobs', type=int, default=1,
                        help='folders checked at once (default: 1); CPU estimates are host-timed, so use --no-cpu with more')
    parser.add_argument('--firmware', action='store_true',
                        help='also compile these folders together with the pinned Blackfin tools')
    parser.add_argument('--memory', choices=MEMORY_CHOICES,
                        help='module memory for --firmware (default: standard). Experimental expanded memory '
                             'reduces the stock application heap.')
    parser.add_argument('--keep-going', action='store_true',
                        help='check every folder even after one fails, then fail if any did')
    parser.add_argument('--report', type=Path,
                        help='write each folder\'s result to this JSON file (the catalog canary\'s matrix)')
    local_platform.declare(parser)
    parser.add_argument('--stock-os', type=Path, help='authenticated stock for a local address hook')
    args = parser.parse_args(argv)
    if args.memory and not args.firmware:
        parser.error('--memory requires --firmware')
    if not args.machine and not args.extension and not fetch_failures:
        parser.error('pass --machine or --extension')
    results = list(fetch_failures)
    firmware = 'skipped' if args.firmware else None
    stack = contextlib.ExitStack()
    try:
        if args.allow_local_platform_extensions:
            from .machines import read_collection
            from .pipeline import config
            from .memory import memory_profile, STANDARD
            entries = read_collection(None, args.machine, args.extension)
            stage = stack.enter_context(local_platform.session(entries, True, args.stock_os))
            stage.profile(memory_profile(config(), args.memory or STANDARD))
            args.jobs = 1  # Keep the local staging context in this process.
        from .extensions import check_collection, extension_at
        machines, extensions = [], []
        for kind, folders in (('machine', args.machine), ('extension', args.extension)):
            for folder in folders:
                try:
                    if kind == 'machine':
                        m = machine_at(folder)
                        require(all(other.id != m.id for other in machines), 'Each machine folder needs its own ID')
                        if m.kind not in ('synth', 'drum', 'effect'):
                            check_sources([m])  # previews check their own sources
                        machines.append(m)
                    else:
                        extension = extension_at(folder)
                        check_collection([*extensions, extension])
                        extensions.append(extension)
                except ERRORS as error:
                    results.append({'kind': kind, 'id': folder.name, 'root': str(folder),
                                    'status': 'fail', 'error': f'{folder.name}: {error}'})
                    if not args.keep_going:
                        raise
        require(args.jobs >= 1, '--jobs is at least 1')
        host_cxx = shutil.which(args.host_cxx) or args.host_cxx
        with tempfile.TemporaryDirectory(prefix='opxy-machine-test-') as scratch:
            scratch = Path(scratch)
            work = [(check_machine, m.root, args.cxx, host_cxx, args.no_cpu, scratch / m.id) for m in machines]
            work += [(check_extension, e.root, host_cxx, scratch / ('extension-' + e.id)) for e in extensions]
            subjects = [('machine', m) for m in machines] + [('extension', e) for e in extensions]
            if args.jobs == 1 and not args.keep_going and not args.report:
                for check, *rest in work:
                    print(check(*rest))
            else:
                # Each folder's report printed whole and in order; with more jobs, each in its own process.
                with (ProcessPoolExecutor(max_workers=args.jobs) if args.jobs > 1
                      else contextlib.nullcontext()) as pool:
                    outcomes = pool.map(captured, work) if pool else map(captured, work)
                    for (kind, subject), (output, error) in zip(subjects, outcomes):
                        print(output, end='')
                        results.append({'kind': kind, 'id': subject.id, 'root': str(subject.root),
                                        'status': 'fail' if error else 'pass',
                                        **({'error': error} if error else {})})
                        if error and not args.keep_going:
                            raise ValueError(error)
            failed = [r for r in results if r['status'] == 'fail']
            if failed:
                for r in failed:
                    print(f"FAIL: {r['kind']} {r['id']}: {r['error']}", file=sys.stderr)
                raise ValueError(f'{len(failed)} of {len(results)} folders failed')
            if args.firmware:
                command = [sys.executable, str(ROOT / 'sdk.py'), 'compile', '--out', str(scratch / 'module')]
                if args.allow_local_platform_extensions:
                    command += [local_platform.FLAG]
                    if args.stock_os:
                        command += ['--stock-os', str(args.stock_os.resolve())]
                if args.memory:
                    command += ['--memory', args.memory]
                for m in machines:
                    command += ['--machine', str(m.root)]
                for e in extensions:
                    command += ['--extension', str(e.root)]
                firmware = 'fail'
                subprocess.run(command, check=True, cwd=ROOT, timeout=1800, creationflags=NO_WINDOW)
                firmware = 'pass'
    except ERRORS as error:
        print('FAIL: ' + str(error), file=sys.stderr)
        failure = error
    else:
        failure = None
    finally:
        stack.close()
    try:
        write_report(args.report, results, firmware, failure, args.memory)
    except OSError as error:
        print('FAIL: ' + str(error), file=sys.stderr)
        return 1
    if failure is not None:
        return 1
    print('PASS: machine and extension checks; no stock files or device operations.')
    return 0
