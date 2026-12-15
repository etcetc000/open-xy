"""Contributor checks. Public mode needs no firmware and never uses private fixtures."""
import argparse
import functools
import json
import hashlib
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import threading
import time
import unittest
from .formats import require, sha
from .pipeline import read, require_release_host, resolve_toolchain

ROOT = Path(__file__).resolve().parents[1]
FIXTURES = {
    'stock_os': ('OPXY_TEST_STOCK_OS', None),
    'stock_content': ('OPXY_TEST_STOCK_CONTENT', 'op1_factory.json'),
    'native_package': ('OPXY_TEST_NATIVE_PACKAGE', 'analysis/module.elf'),
}
# The inputs of the last native suite that passed on a clean checkout. The suite tests the checked-out tree (and
# the base it is compared with), the stock files and the tools. Only PACKAGE_TESTS read the package
# (OPXY_TEST_NATIVE_PACKAGE), and a reused pass runs them again on the package in hand, so a record never vouches
# for a package (test_checks PackageTests).
RECORD = ROOT / 'local/checks/native-suite.json'
PACKAGE_TESTS = 'test_native_package.py'
# Each module's last duration and whether it failed, per kind of run (public or native): the parallel suite starts
# last run's failures first, then the longest modules. Only an order: it never decides what runs or passes.
ORDER = ROOT / 'local/checks/suite-order.json'
TESTS = ROOT / 'tests'


def fixture_environment(options, inherited):
    # Public CI and a developer's public check must mean the same thing, even
    # when the calling shell retains fixture paths from an earlier experiment.
    env = {k: v for k, v in inherited.items() if not k.startswith('OPXY_TEST_')}
    supplied = [getattr(options, key) for key in (*FIXTURES, 'toolchain')]
    if not any(supplied):
        return env, False
    if not all(supplied):
        raise ValueError('Native checks require --native-package, '
                         '--stock-os, --stock-content and --toolchain together.')
    for key, (variable, relative) in FIXTURES.items():
        path = Path(getattr(options, key)).resolve()
        expected = path / relative if relative else path
        if not expected.is_file():
            raise ValueError(f'Missing {key} input: {expected}')
        env[variable] = str(path)
    if not Path(options.toolchain).is_dir():
        raise ValueError(f'Missing toolchain directory: {options.toolchain}')
    env['OPXY_TEST_NATIVE_ELF'] = str(Path(env['OPXY_TEST_NATIVE_PACKAGE']) / 'analysis/module.elf')
    # Tests that compile or link for the device use the compiler qualification was
    # given, not whatever this checkout's local/toolchain holds.
    if getattr(options, 'compiler', None):
        env['OPXY_TEST_COMPILER'] = str(Path(options.compiler).resolve())
    return env, True


# A hang guard, not a budget: with every fixture the suite compiles and links whole collections and runs stock code
# on a simulator. On the release host it once took about 31 minutes; with nothing to reuse it now runs past an hour,
# so each step gets two. The parallel suite ends its processes, and whatever they started, a minute before.
STEP_TIMEOUT = 7200
SUITE_TIMEOUT = STEP_TIMEOUT - 60
# The default number of processes at most: the tests' own subprocess timeouts were set for one module at a time,
# and four is what the suite is checked with (a few modules dominate it beyond that).
DEFAULT_JOBS = 4
# The test modules the checks run.
PATTERN = 'test_*.py'


def default_jobs():
    """One process per CPU this process may use (its affinity; a container's CPU quota is not seen: pass --jobs),
    at most DEFAULT_JOBS."""
    if hasattr(os, 'process_cpu_count'):
        count = os.process_cpu_count()
    elif hasattr(os, 'sched_getaffinity'):
        count = len(os.sched_getaffinity(0))
    else:
        count = os.cpu_count()
    return max(1, min(count or 1, DEFAULT_JOBS))


def jobs_value(text):
    value = int(text)
    if value < 1:
        raise argparse.ArgumentTypeError('must be at least 1')
    return value


@functools.cache
def windows_kernel():
    import ctypes
    from ctypes import wintypes
    kernel = ctypes.WinDLL('kernel32', use_last_error=True)
    kernel.CreateJobObjectW.restype = wintypes.HANDLE
    kernel.CreateJobObjectW.argtypes = (ctypes.c_void_p, wintypes.LPCWSTR)
    kernel.OpenProcess.restype = wintypes.HANDLE
    kernel.OpenProcess.argtypes = (wintypes.DWORD, wintypes.BOOL, wintypes.DWORD)
    kernel.AssignProcessToJobObject.argtypes = (wintypes.HANDLE, wintypes.HANDLE)
    kernel.TerminateJobObject.argtypes = (wintypes.HANDLE, wintypes.UINT)
    kernel.CloseHandle.argtypes = (wintypes.HANDLE,)
    return kernel


def windows_job(process):
    """A Windows job object holding a module process just started (before its Python has run any test) and every
    process it starts, whether or not their parents still run, or None if Windows refuses one. Without kill-on-close:
    only the suite's stop ends the job, so a module that ends by itself still leaves its programs."""
    kernel = windows_kernel()
    job = kernel.CreateJobObjectW(None, None)
    if not job:
        return None
    handle = kernel.OpenProcess(0x0100 | 0x0001, False, process.pid)  # PROCESS_SET_QUOTA | PROCESS_TERMINATE
    assigned = bool(handle) and kernel.AssignProcessToJobObject(job, handle)
    if handle:
        kernel.CloseHandle(handle)
    if not assigned:
        kernel.CloseHandle(job)
        return None
    return job


def end_tree(process, job=None):
    """Ends a running module process and the processes it started: its process group on POSIX (a program a test puts
    in a session of its own is outside it); on Windows its job (windows_job: also programs whose parent already
    exited), then its live process tree. Only the suite's stop calls it: a module that ends by itself leaves its
    programs, as the serial run does, though one ending just as the suite stops may have them ended too."""
    if job:  # its programs too, even after it exited
        windows_kernel().TerminateJobObject(job, 1)
    if process.poll() is None:
        if os.name == 'nt':
            subprocess.run(['taskkill', '/F', '/T', '/PID', str(process.pid)], capture_output=True)
        else:
            import signal
            try:  # its group: the suite started it as the group's leader
                os.killpg(process.pid, signal.SIGKILL)
            except (ProcessLookupError, PermissionError):
                pass
        process.kill()
    process.wait()


def module_process(start, name, out, trace=None):
    """Runs one test module in a process of its own, as the parallel suite starts it, and writes its result to out.
    It first imports every test module, as the serial run does (one module's import-time settings hold for all:
    machine_fixtures resolves tempfile's directory, which machine_at needs). Its stdin is the suite's lifeline: the
    tests read an empty one, and if the suite goes away (however it ended), this process ends itself and what it
    started. trace ('trace'): records what the process reads, lists and starts (check_cache.Trace), from before it
    imports the tests, for the suite's module reuse."""
    lifeline = os.fdopen(os.dup(0), 'rb')
    with open(os.devnull, 'rb') as empty:
        os.dup2(empty.fileno(), 0)

    def watch():
        lifeline.read()  # returns when the suite's end closes
        if os.name == 'nt':
            subprocess.run(['taskkill', '/F', '/T', '/PID', str(os.getpid())], capture_output=True)
        elif os.getpgrp() == os.getpid():  # started by the suite, it leads its own group
            import signal
            os.killpg(os.getpgrp(), signal.SIGKILL)
        os._exit(1)

    threading.Thread(target=watch, daemon=True).start()
    if trace:
        from .check_cache import Trace
        trace = Trace().start()
    began = time.monotonic()
    # Each test's name and outcome as it runs, flushed per line: if the process dies, the suite shows how far it got.
    stream = open(out + '.log', 'w', encoding='utf-8', buffering=1)
    try:
        unittest.TestLoader().discover(str(start))
        suite = unittest.TestLoader().discover(str(start), pattern=name)
        result = unittest.TextTestRunner(stream=stream, verbosity=2).run(suite)
        ok, run, skipped = result.wasSuccessful(), result.testsRun, [f'{t.id()}: {why}' for t, why in result.skipped]
    except BaseException as error:  # SystemExit from a module fixture too: the module fails and is reported
        ok, run, skipped = False, 0, []
        stream.write(f'{name}: {type(error).__name__}: {error}\n')
    stream.close()
    seconds = time.monotonic() - began
    Path(out).write_text(json.dumps(dict(name=name, ok=ok, run=run, skipped=skipped, seconds=seconds,
                                         report=Path(out + '.log').read_text(encoding='utf-8'),
                                         trace=trace.report() if trace else None)),
                         encoding='utf-8')
    return 0


def read_order(order):
    """The recorded modules of order (path, kind): {name: {'seconds', 'failed'}}, or {} without a readable one."""
    try:
        modules = json.loads(Path(order[0]).read_text(encoding='utf-8')).get(order[1], {})
        return {name: dict(seconds=float(m['seconds']), failed=bool(m['failed'])) for name, m in modules.items()}
    except (OSError, ValueError, TypeError, KeyError, AttributeError):
        return {}


def run_order(names, recorded):
    """Last run's failures first, then modules not yet recorded, then the rest, longest first within each, so the
    parallel slots finish together. Without a record, names keep their order."""
    def key(name):
        module = recorded.get(name)
        return (0 if module['failed'] else 2, -module['seconds']) if module else (1, 0.0)
    return sorted(names, key=key) if recorded else list(names)


def save_order(order, start, finished):
    """Records the modules that ran to their end (a module ended by --fail-fast, or never started, keeps its earlier
    entry) and drops those no longer under start. Replaced in one step, so a reader never sees half a file; of two
    runs saving at once the last wins, and a write Windows refuses (another run reading it) is dropped. Either only
    costs the next run its order, which is all the record decides."""
    path, kind = Path(order[0]), order[1]
    try:
        whole = json.loads(path.read_text(encoding='utf-8'))
        whole = whole if isinstance(whole, dict) else {}
    except (OSError, ValueError):
        whole = {}
    modules = {name: m for name, m in read_order(order).items() if (Path(start) / name).is_file()}
    modules.update({m['name']: dict(seconds=round(m['seconds'], 1), failed=not m['ok'])
                    for m in finished if not m.get('cut')})
    whole[kind] = dict(sorted(modules.items()))
    partial = path.with_name(f'{path.name}.{os.getpid()}.tmp')
    try:
        path.parent.mkdir(parents=True, exist_ok=True)
        partial.write_text(json.dumps(whole, indent=1) + '\n', encoding='utf-8')
        os.replace(partial, path)
    except OSError:
        try:
            partial.unlink(missing_ok=True)
        except OSError:
            pass


# The skip reason of the BF707 simulator tests when CCES is installed but its licence has expired
# (tests/test_floor_hooks.py SIMULATOR_UNLICENSED). Private qualification accepts that skip only when asked:
# OPXY_ALLOW_UNLICENSED_SIMULATOR=1, each accepted skip named. Every other skip still fails it.
SIMULATOR_UNLICENSED = 'CCES licence expired'


def required_skips(skips):
    """How many of the skips ('test id: reason') private qualification refuses."""
    if os.environ.get('OPXY_ALLOW_UNLICENSED_SIMULATOR') == '1':
        accepted = [s for s in skips if s.partition(': ')[2].startswith(SIMULATOR_UNLICENSED)]
        for skip in accepted:
            print(f'ACCEPTED SKIP (OPXY_ALLOW_UNLICENSED_SIMULATOR=1) {skip}', file=sys.stderr)
        skips = [s for s in skips if s not in accepted]
    return len(skips)


def parallel_suite(start, jobs, pattern=PATTERN, timeout=SUITE_TIMEOUT, name_skips=False, fail_fast=False,
                   order=None, cache=None, report=None):
    """Every module matching pattern under start, each in a process of its own, jobs at a time. A module fails when
    its tests fail or its process does not end cleanly (a crash, an exit code, a hang past the timeout). At the
    timeout, or on an interrupt, every process and what it started is ended. Prints each failing module's report as
    it fails, then every skip (with name_skips) and a summary; returns (ok, tests run, tests skipped
    that private qualification refuses: required_skips).
    fail_fast: the first failing module stops the suite: no module starts after it, and every running one is ended
    with what it started, as at the timeout. order (record path, kind): starts modules in the recorded order
    (run_order) and records this run's (save_order). cache (check_cache.Cache): a module that passed earlier with
    the same inputs is not run again, and each module that passes is recorded (never PACKAGE_TESTS) when the suite
    ends, only if its inputs did not change during the run (Cache.commit). report: a file
    to write which modules ran, passed, failed or were reused."""
    names = sorted(path.name for path in Path(start).glob(pattern))
    # Discovery would also run packages below start; the parallel run starts only the top level.
    packages = sorted(str(p.parent) for p in Path(start).glob('*/__init__.py'))
    require(not packages, f'The parallel suite runs only top-level test modules; run --jobs 1 or move {packages}')
    began, done, live, reused, unrecorded = time.monotonic(), {}, set(), {}, {}
    if cache:
        for name in names:
            entry = None if name == PACKAGE_TESTS else cache.lookup(name)
            if entry:
                reused[name] = dict(name=name, ok=True, run=entry['run'], skipped=entry['skipped'], seconds=0.0,
                                    report='', reused=True, earlier=entry['seconds'])
        done.update(reused)
    waiting = [name for name in names if name not in reused]
    jobs = max(1, min(jobs, len(waiting) or 1))
    queue = list(reversed(run_order(waiting, read_order(order)) if order else waiting))
    lock, stop, ended, halted, jobs_of = threading.Lock(), threading.Event(), set(), [], {}
    options = dict(creationflags=subprocess.CREATE_NEW_PROCESS_GROUP) if os.name == 'nt' else dict(start_new_session=True)
    results = tempfile.TemporaryDirectory(prefix='opxy-checks-')

    def failed(name, why, report='', seconds=0.0):
        if report and not report.endswith('\n'):
            report += '\n'
        return dict(name=name, ok=False, run=0, skipped=[], seconds=seconds, report=f'{report}{name}: {why}\n')

    def progress(out):
        """The last lines a module's process wrote about its tests: how far it got."""
        try:
            return ''.join(Path(str(out) + '.log').read_text(encoding='utf-8').splitlines(True)[-20:])
        except OSError:
            return ''

    def run(name):
        out = Path(results.name) / (name + '.json')
        started = time.monotonic()
        try:
            process = subprocess.Popen([sys.executable, '-m', 'tooling.checks', '_module', str(start), name,
                                        str(out), *(['trace'] if cache else [])], cwd=ROOT, stdin=subprocess.PIPE,
                                       **options)
        except OSError as error:
            return failed(name, f'its process could not be started ({type(error).__name__}: {error})')
        job = windows_job(process) if os.name == 'nt' else None
        with lock:
            jobs_of[process] = job  # closed when the suite ends, never while a stop may still use it
            live.add(process)
            stopped = stop.is_set()  # end_all ran while it started
        if stopped:
            ended.add(process)
            end_tree(process, job)
        code = process.wait()
        with lock:
            live.discard(process)
        process.stdin.close()
        try:
            result = json.loads(out.read_text(encoding='utf-8'))
        except (OSError, ValueError):
            result = None
        seconds = time.monotonic() - started
        if process in ended and (result is None or code):
            # Still running when the suite ended it (in its tests, or at exit after them), or ending just then.
            if halted and result is not None and not result['ok']:  # its tests had failed: a failure all the same
                return dict(result, report=result['report'] + f'{name}: ended by --fail-fast as its process exited\n')
            if halted:  # --fail-fast ended it: not a failure of its own
                return dict(failed(name, f'ended unfinished when {halted[0]} failed (--fail-fast)', progress(out),
                                   0.0 if stopped else seconds), cut=True)
            why = f'still running when the suite stopped after {timeout}s (code {code})'
            return failed(name, why, progress(out), seconds) if result is None else \
                dict(result, ok=False, report=result['report'] + f'{name}: {why}\n')
        if result is None:
            return failed(name, f'its process ended with code {code} before reporting (a crash or exit)', progress(out),
                          seconds)
        if code:
            return dict(result, ok=False, report=result['report'] + f'{name}: its process exited with code {code} '
                                                                       'after its tests (an exit or crash at exit)\n')
        return result

    def slot():
        while not stop.is_set():
            with lock:
                if not queue:
                    return
                name = queue.pop()
            try:
                result = run(name)
            except Exception as error:  # the suite's own error: the module fails with it, the others go on
                result = failed(name, f'the suite could not run it ({type(error).__name__}: {error})')
            trace = result.pop('trace', None)
            if cache and name != PACKAGE_TESTS and result['ok']:
                why = cache.store(name, result, trace)
                if why:
                    with lock:
                        unrecorded[name] = why
            with lock:
                done[name] = result
            print('.' if result['ok'] else 'F', end='', flush=True)
            if not result['ok'] and not result.get('cut'):
                # As it fails, not only at the end of a long run.
                print(f'\n=== {name} ===\n{result["report"]}', file=sys.stderr, flush=True)
                if fail_fast:
                    with lock:
                        first = not halted
                        if first:
                            halted.append(name)
                    if first:
                        end_all()

    def end_all():
        with lock:
            stop.set()
            running = list(live)
            ended.update(running)
        for process in running:
            end_tree(process, jobs_of.get(process))

    threads = [threading.Thread(target=slot, daemon=True) for _ in range(jobs)]
    try:
        for thread in threads:
            thread.start()
        for thread in threads:
            thread.join(max(0.0, began + timeout - time.monotonic()))
        if any(thread.is_alive() for thread in threads):
            end_all()
    except BaseException:  # Ctrl+C: nothing keeps running
        end_all()
        raise
    finally:
        for thread in threads:
            thread.join()
        results.cleanup()
        for job in filter(None, jobs_of.values()):
            windows_kernel().CloseHandle(job)
    for name in names:
        if name not in done:
            done[name] = dict(failed(name, f'not run: {halted[0]} failed first (--fail-fast)' if halted else
                                     f'not started when the suite stopped after {timeout}s'), cut=True)
    if cache:  # the passes are written only now, and only if nothing changed while they ran
        unrecorded.update(cache.commit())
    print()
    finished = [done[name] for name in names]
    if order:
        save_order(order, start, [m for m in finished if not m.get('reused')])
    # Under --fail-fast, a module ended or never started is not a failure of its own: it is listed below instead.
    failures = [m for m in finished if not m['ok'] and not (halted and m.get('cut'))]
    for module in failures:
        if module.get('cut'):  # never started: its report was not printed as it failed
            print(f'\n=== {module["name"]} ===\n{module["report"]}', file=sys.stderr)
    if name_skips:
        for skip in sorted(skip for m in finished for skip in m['skipped']):
            print(f'SKIPPED {skip}', file=sys.stderr)
    run_count, skipped = sum(m['run'] for m in finished), sum(len(m['skipped']) for m in finished)
    ran = [m for m in finished if not m.get('reused')]
    slowest = ', '.join(f'{m["name"]} {m["seconds"]:.0f}s' for m in sorted(ran, key=lambda m: -m['seconds'])[:5])
    print(f'Ran {sum(m["run"] for m in ran)} tests in {len(ran)} modules in {time.monotonic() - began:.1f}s with '
          f'{jobs} processes (skipped={skipped}). Slowest: {slowest or "none"}')
    if cache:
        print(f'Reused {len(reused)} modules ({run_count - sum(m["run"] for m in ran)} tests, '
              f'{sum(m["earlier"] for m in reused.values()):.0f}s when they last ran) that passed earlier '
              f'with the same inputs ({cache.place}; inputs read in {cache.seconds:.1f}s); ran: '
              + (', '.join(m['name'] for m in ran) or 'none'))
        for name, why in sorted(unrecorded.items()):
            print(f'Not recorded, so it runs again next time: {name}: {why}')
        cache.prune()
    if report:
        write_report(report, finished, unrecorded, cache)
    if halted:
        def listed(modules):
            return ', '.join(m['name'] for m in modules) or 'none'
        print(f'Stopped at the first failure (--fail-fast): {halted[0]}')
        print('Finished: ' + listed(m for m in finished if not m.get('cut')))
        print('Failed: ' + listed(failures))
        print('Ended unfinished: ' + listed(m for m in finished if m.get('cut') and m['seconds']))
        print('Not run: ' + listed(m for m in finished if m.get('cut') and not m['seconds']))
    print('FAILED: ' + ', '.join(m['name'] for m in failures) if failures else 'OK')
    return not failures, run_count, required_skips([skip for m in finished for skip in m['skipped']])


def write_report(path, finished, unrecorded, cache):
    """Which modules ran (passed or failed) and which were reused, for a release's records."""
    reused = [m['name'] for m in finished if m.get('reused')]
    data = dict(reuse=bool(cache), cache=str(cache.place) if cache else None,
                reused=reused, ran=[m['name'] for m in finished if not m.get('reused') and not m.get('cut')],
                failed=[m['name'] for m in finished if not m['ok'] and not m.get('cut')],
                not_run=[m['name'] for m in finished if m.get('cut')],
                seconds={m['name']: round(m['seconds'], 1) for m in finished if not m.get('reused')},
                reused_seconds={m['name']: m['earlier'] for m in finished if m.get('reused')},
                not_recorded=unrecorded)
    try:
        Path(path).parent.mkdir(parents=True, exist_ok=True)
        Path(path).write_text(json.dumps(data, indent=1) + '\n', encoding='utf-8')
    except OSError as error:
        print(f'Warning: the check report was not written ({error})', file=sys.stderr)


def file_digest(path):
    digest = hashlib.sha256()
    with Path(path).open('rb') as data:
        for block in iter(lambda: data.read(1 << 20), b''):
            digest.update(block)
    return digest.hexdigest()


def folder_fingerprint(folder):
    """A digest of every file's relative path and contents under a tools folder."""
    folder, digest, files, seen = Path(folder).resolve(), hashlib.sha256(), [], set()
    def unreadable(error):  # a folder left out could change unseen
        raise error
    for top, directories, names in os.walk(folder, onerror=unreadable, followlinks=True):  # bundles link folders
        directories.sort()  # the same bundle reaches a linked folder by the same path every time
        real = os.path.realpath(top)
        # A folder linked from outside the bundle could change unseen: such a bundle is never reused.
        require(Path(real).is_relative_to(folder), f'{top} links outside {folder}')
        if real in seen:  # a link loop, or a folder reached twice
            directories[:] = []
            continue
        seen.add(real)
        files += [Path(top) / name for name in names if (Path(top) / name).is_file()]
    for path in sorted(files):
        digest.update(f'{path.relative_to(folder).as_posix()}\0{file_digest(path)}\n'.encode('utf-8'))
    return digest.hexdigest()


# The base a native pass is recorded against: the merge base of HEAD and this ref, as this checkout last fetched it.
BASE_REF = 'origin/staging'
# The only git-ignored paths a clean checkout may hold (docs/build.md#release-verification): root folders no test
# reads, and Python's bytecode caches outside extensions/ (an extension's folder is read whole, ignored files too).
IGNORED_FOLDERS = ('local/', 'node_modules/', 'build/', 'dist/')


def unclean(git):
    """Why this checkout is not exactly HEAD's tree, or None. Only the repository's own .gitignore files count:
    .git/info/exclude and core.excludesFile are local, so a file they hide is still a difference."""
    if git('status', '--porcelain', '--untracked-files=all', '--ignore-submodules=none'):
        return 'it has local changes'
    flagged = [line for line in git('ls-files', '-v').splitlines() if not line.startswith('H ')]
    if flagged:  # S skip-worktree (and every file a sparse checkout leaves out), lowercase assume-unchanged
        return f'git is told to overlook {len(flagged)} tracked files (skip-worktree, assume-unchanged or unmerged)'
    if git('config', '--get', '--bool', 'core.sparseCheckout', check=False) == 'true':
        return 'it is a sparse checkout'
    if git('ls-files', '--others', '--exclude-per-directory=.gitignore'):
        return 'it has untracked files (hidden by a local exclude)'
    ignored = [path for path in git('ls-files', '--others', '--ignored', '--exclude-per-directory=.gitignore',
                                    '--directory').splitlines()
               if path not in IGNORED_FOLDERS and not (path.endswith('__pycache__/') and
                                                       not path.startswith('extensions/'))]
    # --directory may list a folder as well as the paths under it: name the deepest.
    ignored = [path for path in ignored if not any(other != path and other.startswith(path) for other in ignored)]
    if ignored:
        return 'it holds ignored files the tests may read: ' + ', '.join(ignored[:5])
    return None


def suite_record(options):
    """The tree, the tree it is compared against (BASE_REF), stock files, Blackfin tools and --host-cxx a native
    suite ran with, or None when the checkout is not exactly HEAD's tree (unclean) or an input cannot be read. The
    tree (HEAD^{tree}), not the commit: merging a branch already up to date with its base makes a new commit of the
    same tree, and the branch's pass counts for it (docs/build.md#release-verification). Host tools are not
    recorded: reusing a pass is the maintainer's call (sdk.py kit --reuse-check)."""
    def git(*arguments, check=True):
        return subprocess.run(['git', *arguments], cwd=ROOT, capture_output=True, text=True, errors='replace',
                              check=check).stdout.strip()
    try:
        why = unclean(git)
        if why:
            print(f'This checkout is not exactly its commit ({why}): a native pass is neither reused nor recorded.')
            return None
        return dict(tree=git('rev-parse', 'HEAD^{tree}'),
                    base=git('rev-parse', git('merge-base', 'HEAD', BASE_REF) + '^{tree}'),
                    stock_os=sha(read(Path(options.stock_os))),
                    stock_content=sha(read(Path(options.stock_content) / 'op1_factory.json')),
                    toolchain=folder_fingerprint(options.toolchain), compiler=folder_fingerprint(options.compiler),
                    host_cxx=options.host_cxx)
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        print(f'A native pass is neither reused nor recorded: {error}')
        return None


def save_record(record):
    """Replace the record in one step, so an interrupted or concurrent write never leaves half a file. A
    record that cannot be written only means the next kit runs the whole suite again."""
    partial = RECORD.with_name(f'{RECORD.name}.{os.getpid()}.tmp')
    try:
        RECORD.parent.mkdir(parents=True, exist_ok=True)
        partial.write_text(json.dumps(record, indent=2) + '\n', encoding='utf-8')
        os.replace(partial, RECORD)
    except OSError as error:
        print(f'Warning: the pass was not recorded ({error}); a kit of this tree runs the whole suite.',
              file=sys.stderr)
        try:
            partial.unlink(missing_ok=True)
        except OSError:
            pass


def forget_record():
    try:
        RECORD.unlink(missing_ok=True)
    except OSError:
        pass


def passed_before(record):
    """Whether the native suite last passed with exactly these inputs. The base may differ only where it is this
    tree: after merging the branch that passed, the history-dependent tests compare the tree with itself."""
    if record is None:
        return False
    try:
        saved = json.loads(RECORD.read_text(encoding='utf-8'))
    except (OSError, ValueError):
        return False
    if not isinstance(saved, dict) or saved.keys() != record.keys():
        return False
    if any(saved[key] != record[key] for key in record if key != 'base'):
        return False
    return saved['base'] == record['base'] or record['base'] == record['tree']


def suite_cache(kind, reuse, jobs):
    """The module records this suite reuses and adds to (check_cache), or None: with --full, in CI (every module
    runs there), with --jobs 1, or when its inputs cannot be read."""
    if not reuse:
        return None
    if os.environ.get('CI'):
        print('CI: every module runs (no module reuse).')
        return None
    if jobs < 2:
        print('One process (--jobs 1): every module runs (no module reuse).')
        return None
    try:
        from .check_cache import Cache
        return Cache(kind, TESTS, os.environ)
    except Exception as error:  # reuse is only a saving: without it, every module runs
        print(f'Every module runs: the inputs for module reuse could not be read ({type(error).__name__}: {error}).')
        return None


def run_suite(require_all=False, jobs=1, pattern=PATTERN, fail_fast=False, reuse=False, report=None):
    if jobs > 1:
        kind = 'native' if require_all else 'public'
        ok, _run, skipped = parallel_suite(TESTS, jobs, pattern, name_skips=require_all, fail_fast=fail_fast,
                                           order=(ORDER, kind), cache=suite_cache(kind, reuse, jobs), report=report)
    else:  # one process: unittest's own failfast stops at the first failing test
        suite = unittest.TestLoader().discover(str(TESTS), pattern=pattern)
        result = unittest.TextTestRunner(verbosity=1, failfast=fail_fast).run(suite)
        ok, skipped = result.wasSuccessful(), required_skips([f'{t}: {why}' for t, why in result.skipped])
    if require_all and skipped:
        print('FAIL: private qualification may not skip tests.', file=sys.stderr)
        return 1
    return 0 if ok else 1


def main(argv=None, fresh_package=False, reuse=False):
    """fresh_package: only sdk.py kit, whose package it has just built from this checkout, passes it. It skips
    the independent rebuild (sdk.py build recompiled and compared the package). reuse (kit --reuse-check): when
    the native suite passed on this clean tree with the same stock files, Blackfin tools and --host-cxx, run only the
    package tests (docs/build.md#release-verification)."""
    parser = argparse.ArgumentParser(description=__doc__)
    for name in (*FIXTURES, 'toolchain'):
        parser.add_argument('--' + name.replace('_', '-'), type=Path)
    parser.add_argument('--compiler', type=Path)
    parser.add_argument('--host-cxx', default='g++')
    parser.add_argument('--jobs', type=jobs_value, default=default_jobs(),
                        help='processes for the Python checks, each running whole test modules (default: one per '
                             f'CPU, at most {DEFAULT_JOBS}; 1 runs them in one process, as unittest does)')
    parser.add_argument('--fail-fast', action='store_true',
                        help='stop the Python checks at the first failing module: end the running ones, start no '
                             'more, and list what finished, failed and did not run')
    parser.add_argument('--full', action='store_true',
                        help='run every test module, reusing no earlier pass (docs/build.md#module-reuse); the '
                             'passes still refresh the records')
    parser.add_argument('--report', type=Path, help='write which test modules ran and which were reused (JSON)')
    args = parser.parse_args(argv)
    args.fresh_package = fresh_package
    try:
        if any(getattr(args, key) for key in FIXTURES):  # tools default to the fetched toolchain
            args.toolchain, args.compiler = resolve_toolchain(args.toolchain, args.compiler)
        env, native = fixture_environment(args, os.environ)
        if native:
            require_release_host()
            env['OPXY_TEST_HOST_CXX'] = args.host_cxx
        if args.compiler and not native:
            raise ValueError('Compiler arguments require all native qualification inputs')
        if (fresh_package or reuse) and not native:
            raise ValueError('A fresh package check requires all native qualification inputs')
        # Only a package just built and compared (sdk.py build) may skip the independent rebuild.
        require(fresh_package or not reuse, 'Reusing a native pass needs a freshly built package')
        def run(label, command):
            print(f'\n{label}', flush=True)
            subprocess.run([str(x) for x in command], cwd=ROOT, env=env,
                           check=True, timeout=STEP_TIMEOUT)

        if native and not args.compiler:
            raise ValueError('Native verification needs --compiler')
        # Recorded only on a clean checkout; a kit reads it, any native check refreshes it.
        # A development run that permits unlicensed simulator skips cannot certify a release.
        local_only = native and env.get('OPXY_ALLOW_UNLICENSED_SIMULATOR') == '1'
        require(not (fresh_package and local_only),
                'Unset OPXY_ALLOW_UNLICENSED_SIMULATOR before building a release kit.')
        record = suite_record(args) if native and not local_only else None
        reused = reuse and passed_before(record)
        if reuse and not reused:
            print(('No passing native check of this tree with these stock files, tools and --host-cxx '
                   f'({RECORD})' if record else 'No native pass can be reused (above)') +
                  ': running the whole suite.')
        if reused:
            print(f'The native suite passed on tree {record["tree"][:12]} with these stock files and tools '
                  f'({RECORD}): checking only the package.')
            run('Package checks', [sys.executable, '-m', 'tooling.checks', '_suite', '--require-all',
                                   '--pattern', PACKAGE_TESTS, *(['--fail-fast'] if args.fail_fast else [])])
            print('\nPASS: package checked; this tree\'s native suite passed earlier with the same inputs.')
            print('Host checks only: device timing, behavior and recovery are not covered.')
            return 0
        if native:  # only a passing run on a clean checkout records; any other leaves no earlier pass standing
            forget_record()
        node_tests = sorted((ROOT / 'tests').glob('test_*.mjs'))
        if node_tests:
            run('Browser tests', ['node', '--test', *node_tests])
        if native and not args.fresh_package:  # a fresh package was just built from these same sources
            run('Independent native source rebuild and package verification',
                [sys.executable, ROOT / 'sdk.py', 'verify', '--stock-os', args.stock_os.resolve(),
                 '--stock-content', args.stock_content.resolve(), '--package', args.native_package.resolve(),
                 '--toolchain', args.toolchain.resolve(), '--compiler', args.compiler.resolve()])
        # One pass: SDK code checks with require(), never assert (test_checks), so
        # python -O would run the same checks again.
        # A failing suite raises here, so only a complete passing run is recorded below.
        run('Python checks', [sys.executable, '-m', 'tooling.checks', '_suite', '--jobs', str(args.jobs),
                              *(['--require-all'] if native else []), *(['--fail-fast'] if args.fail_fast else []),
                              *([] if args.full else ['--reuse']),
                              *(['--report', args.report.resolve()] if args.report else [])])
        if record and suite_record(args) != record:
            print('The checkout, stock files or tools changed during the run: the pass is not recorded.')
        elif record:  # a later kit export of this tree reuses it
            save_record(record)
        print('\nPASS: ' + ('local native checks with simulator waiver. No release pass recorded.' if local_only else
                           'fresh package; all fixture tests required.' if args.fresh_package else
                           'native package verified; all fixture tests required.' if native else
                           'public source checks; private tests explicitly skipped.'))
        print('Host checks only: device timing, behavior and recovery are not covered.')
        return 0
    except (ValueError, OSError, subprocess.SubprocessError) as error:
        print(f'FAIL: {error}', file=sys.stderr)
        return 1


if __name__ == '__main__':
    if sys.argv[1:2] == ['_module']:
        raise SystemExit(module_process(*sys.argv[2:6]))
    if sys.argv[1:2] == ['_suite']:
        suite = argparse.ArgumentParser(prog='tooling.checks _suite')
        suite.add_argument('--require-all', action='store_true')
        suite.add_argument('--jobs', type=jobs_value, default=1)
        suite.add_argument('--pattern', default=PATTERN)
        suite.add_argument('--fail-fast', action='store_true')
        suite.add_argument('--reuse', action='store_true')
        suite.add_argument('--report', type=Path)
        options = suite.parse_args(sys.argv[2:])
        try:
            raise SystemExit(run_suite(options.require_all, options.jobs, options.pattern, options.fail_fast,
                                       options.reuse, options.report))
        except ValueError as error:
            print(f'FAIL: {error}', file=sys.stderr)
            raise SystemExit(1)
    raise SystemExit(main())
