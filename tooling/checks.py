"""Contributor checks. Public mode needs no firmware and never uses private fixtures."""
import argparse
import io
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import threading
import time
import unittest
from .formats import require
from .pipeline import require_release_host, resolve_toolchain

ROOT = Path(__file__).resolve().parents[1]
FIXTURES = {
    'stock_os': ('OPXY_TEST_STOCK_OS', None),
    'stock_content': ('OPXY_TEST_STOCK_CONTENT', 'op1_factory.json'),
    'native_package': ('OPXY_TEST_NATIVE_PACKAGE', 'analysis/module.elf'),
}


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
# on a simulator (about 31 minutes on the release host), so each step gets an hour. The parallel suite ends its
# workers, and whatever they started, a minute before.
STEP_TIMEOUT = 3600
SUITE_TIMEOUT = STEP_TIMEOUT - 60
# Prefix of a worker's messages to the parallel suite, on a stream of their own (test output goes to stderr).
MESSAGE = 'opxy-check-worker '
# The default number of workers at most: the tests' own subprocess timeouts were set for one module at a time, and
# four is what the suite is checked with (a few modules dominate it beyond that).
DEFAULT_JOBS = 4
# The modules unittest discovery runs (its default pattern).
PATTERN = 'test*.py'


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


def run_module(start, name):
    """One test module: its counts and the runner's report of what failed."""
    began = time.monotonic()
    stream = io.StringIO()
    try:
        suite = unittest.TestLoader().discover(str(start), pattern=name)
        result = unittest.TextTestRunner(stream=stream, verbosity=1).run(suite)
        ok, run, skipped = result.wasSuccessful(), result.testsRun, [f'{t.id()}: {why}' for t, why in result.skipped]
    except BaseException as error:  # SystemExit from a module fixture too: the module fails, the worker goes on
        ok, run, skipped = False, 0, []
        stream.write(f'{name}: {type(error).__name__}: {error}\n')
    return dict(name=name, ok=ok, run=run, skipped=skipped, seconds=time.monotonic() - began,
                report=stream.getvalue())


def end_own_tree():
    """Ends this process and everything it started (a worker leads its own process group)."""
    if os.name == 'nt':
        subprocess.run(['taskkill', '/F', '/T', '/PID', str(os.getpid())], capture_output=True)
    else:
        import signal
        os.killpg(os.getpgrp(), signal.SIGKILL)
    os._exit(1)


def worker(start):
    """A parallel suite's worker: imports every test module first, as the serial run does (one module's import-time
    settings hold for all: machine_fixtures resolves tempfile's directory, which machine_at needs), then runs each
    module the suite names and answers it. Its own pipes are private: the tests and the programs they start read an
    empty stdin and write stdout to stderr, as in a serial run without a terminal. When the suite goes away (its end
    of the pipe closes, however it ended), a worker still running a module ends itself and what it started."""
    names = os.fdopen(os.dup(0), 'r', encoding='utf-8')
    messages = os.fdopen(os.dup(1), 'w', encoding='utf-8')
    sys.stdout.flush()
    with open(os.devnull, 'rb') as empty:
        os.dup2(empty.fileno(), 0)
    os.dup2(2, 1)
    queue, busy = [], threading.Event()
    arrived = threading.Condition()

    def read():
        for line in names:
            with arrived:
                queue.append(line.strip())
                arrived.notify()
        with arrived:
            if busy.is_set() or queue:  # the suite ended while this worker had a module
                end_own_tree()
            queue.append(None)
            arrived.notify()

    threading.Thread(target=read, daemon=True).start()
    unittest.TestLoader().discover(str(start))
    # Each module starts from the state the imports left, whichever modules this worker ran before it.
    environment, folder, temporary = dict(os.environ), os.getcwd(), tempfile.tempdir
    messages.write(MESSAGE + 'ready\n')
    messages.flush()
    while True:
        with arrived:
            arrived.wait_for(lambda: queue)
            name = queue.pop(0)
            if name is None:
                return 0
            busy.set()
        result = run_module(start, name)
        os.environ.clear()
        os.environ.update(environment)
        os.chdir(folder)
        tempfile.tempdir = temporary
        with arrived:
            busy.clear()
        messages.write(MESSAGE + json.dumps(result) + '\n')
        messages.flush()


def failed_module(name, why):
    return dict(name=name, ok=False, run=0, skipped=[], seconds=0.0, report=f'{name}: {why}\n')


def end_tree(process):
    """Ends a worker and the processes it started: its process group on POSIX (a program a test puts in a session of
    its own is outside it), its live process tree on Windows (taskkill /T finds no children once the worker exited)."""
    if os.name == 'nt':
        subprocess.run(['taskkill', '/F', '/T', '/PID', str(process.pid)], capture_output=True)
    else:
        import signal
        try:
            os.killpg(process.pid, signal.SIGKILL)
        except (ProcessLookupError, PermissionError):
            pass
    process.kill()
    process.wait()


def parallel_suite(start, jobs, pattern=PATTERN, timeout=SUITE_TIMEOUT, name_skips=False):
    """Every module matching pattern under start, spread over jobs worker processes, each module whole in one. A
    module whose worker dies fails, named, and a new worker takes the rest. At the timeout, or on an interrupt, every
    worker and what it started is ended, and modules not finished fail. Prints each failing module's report and a
    summary; returns (ok, tests run, tests skipped)."""
    names = sorted(path.name for path in Path(start).glob(pattern))
    # Discovery would also run packages below start; the parallel run sends only the top level.
    packages = sorted(str(p.parent) for p in Path(start).glob('*/__init__.py'))
    require(not packages, f'The parallel suite runs only top-level test modules; run --jobs 1 or move {packages}')
    jobs = max(1, min(jobs, len(names) or 1))
    began, done, queue, live = time.monotonic(), {}, list(reversed(names)), set()
    lock, stop = threading.Lock(), threading.Event()
    unfinished = [f'still running or not started when the suite stopped after {timeout}s']
    import_failures = [0]
    options = dict(creationflags=subprocess.CREATE_NEW_PROCESS_GROUP) if os.name == 'nt' else dict(start_new_session=True)

    def record(result):
        with lock:
            done[result['name']] = result
        print('.' if result['ok'] else 'F', end='', flush=True)

    def message(process):
        for line in process.stdout:
            if line.startswith(MESSAGE):
                return line[len(MESSAGE):].strip()
        return None  # the worker ended

    def give_up(why):
        with lock:
            if not stop.is_set():
                unfinished[0] = why
        end_all()

    def blame(ended, name, previous):
        """A worker ended abnormally: fails the module it shows, and runs the one it never received again."""
        after = previous['name'] if previous else None
        if ended == 'running':
            record(failed_module(name, 'its worker process died while running it' +
                                 (f' (or right after {after})' if after else '') + ' (a crash or exit)'))
        elif ended in ('import', 'between') and after is None:
            # Before any answer: while importing the test modules. Once may be chance (memory, a signal); twice, a
            # module ends every worker at import, and the suite stops and says so once.
            with lock:
                if name is not None:
                    queue.append(name)
                import_failures[0] += 1
                again = import_failures[0] < 2
            if not again:
                give_up('not finished: worker processes kept ending while importing the test modules (run with '
                        '--jobs 1 to see which module ends them)')
        elif ended == 'between':
            with lock:
                if name is not None:
                    queue.append(name)
            record(failed_module(after, 'its worker process ended after running it (an exit or crash from a '
                                        'thread, a child or atexit)'))
        else:
            record(failed_module(after or 'a worker process', f'its worker process {ended}'))

    def slot():
        while not stop.is_set():
            with lock:
                if not queue:
                    return
            try:
                process = subprocess.Popen([sys.executable, '-m', 'tooling.checks', '_worker', str(start)], cwd=ROOT,
                                           stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True,
                                           encoding='utf-8', **options)
            except OSError as error:
                give_up(f'not run: a worker process could not be started ({type(error).__name__}: {error})')
                return
            with lock:
                live.add(process)
                stopped = stop.is_set()  # end_all ran while it started
            if stopped:
                end_tree(process)
                process.stdout.close()
                return
            name, previous, ended = None, None, None
            try:
                if message(process) != 'ready':
                    ended = 'import'
                while not ended:
                    with lock:
                        name = queue.pop() if queue and not stop.is_set() else None
                    if name is None:
                        break
                    if process.poll() is not None:
                        ended = 'between'  # after its last answer, before this module reached it
                        break
                    try:
                        process.stdin.write(name + '\n')
                        process.stdin.flush()
                    except OSError:
                        ended = 'between'
                        break
                    answer = message(process)
                    if answer is None:
                        ended = 'running'
                        break
                    try:
                        previous = json.loads(answer)
                    except ValueError as error:
                        previous = failed_module(name, f'its worker answered unreadably: {error}')
                    record(previous)
                    name = None
                if not ended:
                    # Nothing more to run: the worker exits, as a serial run's process would, or its module fails.
                    process.stdin.close()
                    try:
                        code = process.wait(timeout=10)
                        if code:
                            ended = f'exited with code {code} after its last module'
                    except subprocess.TimeoutExpired:
                        ended = 'did not exit after its last module (a thread or child it waits for)'
            except OSError:  # its pipes closed: it ended
                ended = 'running' if name is not None else 'between'
            finally:
                if ended and not stop.is_set():
                    blame(ended, name, previous)
                try:
                    process.stdin.close()
                except OSError:
                    pass
                if ended or stop.is_set():  # end whatever it left running
                    end_tree(process)
                with lock:  # listed until it has exited, so end_all can still end it
                    live.discard(process)
                process.stdout.close()

    def end_all():
        with lock:
            stop.set()
            running = list(live)
        for process in running:
            end_tree(process)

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
    for thread in threads:
        thread.join()
    for name in names:
        if name not in done:
            done[name] = failed_module(name, unfinished[0])
    print()
    results = list(done.values())
    failed = sorted((m for m in results if not m['ok']), key=lambda m: m['name'])
    for module in failed:
        print(f'\n=== {module["name"]} ===\n{module["report"]}', file=sys.stderr)
    if name_skips:
        for skip in sorted(skip for m in results for skip in m['skipped']):
            print(f'SKIPPED {skip}', file=sys.stderr)
    run, skipped = sum(m['run'] for m in results), sum(len(m['skipped']) for m in results)
    slowest = ', '.join(f'{m["name"]} {m["seconds"]:.0f}s' for m in sorted(results, key=lambda m: -m['seconds'])[:5])
    print(f'Ran {run} tests in {len(names)} modules in {time.monotonic() - began:.1f}s with {jobs} processes '
          f'(skipped={skipped}). Slowest: {slowest}')
    print('FAILED: ' + ', '.join(m['name'] for m in failed) if failed else 'OK')
    return not failed, run, skipped


def run_suite(require_all=False, jobs=1):
    if jobs > 1:
        ok, _run, skipped = parallel_suite(ROOT / 'tests', jobs, name_skips=require_all)
    else:
        suite = unittest.TestLoader().discover(str(ROOT / 'tests'))
        result = unittest.TextTestRunner(verbosity=1).run(suite)
        ok, skipped = result.wasSuccessful(), len(result.skipped)
    if require_all and skipped:
        print('FAIL: private qualification may not skip tests.', file=sys.stderr)
        return 1
    return 0 if ok else 1


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    for name in (*FIXTURES, 'toolchain'):
        parser.add_argument('--' + name.replace('_', '-'), type=Path)
    parser.add_argument('--compiler', type=Path)
    parser.add_argument('--host-cxx', default='g++')
    parser.add_argument('--jobs', type=jobs_value, default=default_jobs(),
                        help='processes for the Python checks, each running whole test modules (default: one per '
                             f'CPU, at most {DEFAULT_JOBS}; 1 runs them in one process, as unittest does)')
    args = parser.parse_args(argv)
    try:
        if any(getattr(args, key) for key in FIXTURES):  # tools default to the fetched toolchain
            args.toolchain, args.compiler = resolve_toolchain(args.toolchain, args.compiler)
        env, native = fixture_environment(args, os.environ)
        if native:
            require_release_host()
            env['OPXY_TEST_HOST_CXX'] = args.host_cxx
        if args.compiler and not native:
            raise ValueError('Compiler arguments require all native qualification inputs')
        def run(label, command):
            print(f'\n{label}', flush=True)
            subprocess.run([str(x) for x in command], cwd=ROOT, env=env,
                           check=True, timeout=STEP_TIMEOUT)

        node_tests = sorted((ROOT / 'tests').glob('test_*.mjs'))
        if node_tests:
            run('Browser tests', ['node', '--test', *node_tests])
        if native:
            if not args.compiler:
                raise ValueError('Native verification needs --compiler')
            run('Independent native source rebuild and package verification',
                [sys.executable, ROOT / 'sdk.py', 'verify', '--stock-os', args.stock_os.resolve(),
                 '--stock-content', args.stock_content.resolve(), '--package', args.native_package.resolve(),
                 '--toolchain', args.toolchain.resolve(), '--compiler', args.compiler.resolve()])
        # One pass: SDK code checks with require(), never assert (test_checks), so
        # python -O would run the same checks again.
        run('Python checks', [sys.executable, '-m', 'tooling.checks', '_suite', '--jobs', str(args.jobs),
                              *(['--require-all'] if native else [])])
        print('\nPASS: ' + ('native package verified; all fixture tests required.' if native else
                           'public source checks; private tests explicitly skipped.'))
        print('Host checks only: device timing, behavior and recovery are not covered.')
        return 0
    except (ValueError, OSError, subprocess.SubprocessError) as error:
        print(f'FAIL: {error}', file=sys.stderr)
        return 1


if __name__ == '__main__':
    if sys.argv[1:2] == ['_worker']:
        raise SystemExit(worker(sys.argv[2]))
    if sys.argv[1:2] == ['_suite']:
        suite = argparse.ArgumentParser(prog='tooling.checks _suite')
        suite.add_argument('--require-all', action='store_true')
        suite.add_argument('--jobs', type=jobs_value, default=1)
        options = suite.parse_args(sys.argv[2:])
        try:
            raise SystemExit(run_suite(options.require_all, options.jobs))
        except ValueError as error:
            print(f'FAIL: {error}', file=sys.stderr)
            raise SystemExit(1)
    raise SystemExit(main())
