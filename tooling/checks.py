"""Contributor checks. Public mode needs no firmware and never uses private fixtures."""
import argparse
from concurrent.futures import ProcessPoolExecutor, TimeoutError as FuturesTimeout, as_completed
from concurrent.futures.process import BrokenProcessPool
import io
import json
import os
from pathlib import Path
import subprocess
import sys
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
# on a simulator (about 31 minutes on the release host), so each step gets an hour. The parallel suite stops its own
# workers a minute before, so none outlives the step.
STEP_TIMEOUT = 3600
SUITE_TIMEOUT = STEP_TIMEOUT - 60
# ProcessPoolExecutor's limit on Windows.
WINDOWS_WORKERS = 61


def default_jobs():
    """One process per CPU this process may use (affinity and container limits included)."""
    if hasattr(os, 'process_cpu_count'):
        count = os.process_cpu_count()
    elif hasattr(os, 'sched_getaffinity'):
        count = len(os.sched_getaffinity(0))
    else:
        count = os.cpu_count()
    count = max(1, count or 1)
    return min(count, WINDOWS_WORKERS) if sys.platform == 'win32' else count


def jobs_value(text):
    value = int(text)
    if value < 1:
        raise argparse.ArgumentTypeError('must be at least 1')
    return value


def start_worker(start):
    # The serial run imports every test module before running any, so one module's import-time settings hold for
    # all (machine_fixtures resolves tempfile's directory, which machine_at needs): each worker imports them too.
    unittest.TestLoader().discover(str(start))


def run_module(start, name):
    """One test module, in a worker process: its counts and the runner's report of what failed."""
    began = time.monotonic()
    stream = io.StringIO()
    try:
        suite = unittest.TestLoader().discover(str(start), pattern=name)
        result = unittest.TextTestRunner(stream=stream, verbosity=1).run(suite)
        ok, run, skipped = result.wasSuccessful(), result.testsRun, len(result.skipped)
    except Exception as error:  # an import or discovery error fails the module, as it fails the serial suite
        ok, run, skipped = False, 0, 0
        stream.write(f'{name}: {type(error).__name__}: {error}\n')
    return dict(name=name, ok=ok, run=run, skipped=skipped, seconds=time.monotonic() - began,
                report=stream.getvalue())


def failed_module(name, why):
    return dict(name=name, ok=False, run=0, skipped=0, seconds=0.0, report=f'{name}: {why}\n')


def stop_workers(pool):
    """Ends a pool's workers now, a module still running in one included."""
    kill = getattr(pool, 'kill_workers', None)  # Python 3.14
    if kill:
        kill()
    else:
        for process in list((getattr(pool, '_processes', None) or {}).values()):
            process.kill()
    pool.shutdown(wait=False, cancel_futures=True)


def run_pool(start, names, jobs, deadline, done):
    """Runs names over jobs workers, adding each result to done. Returns 'ok', 'broken' (a worker died, which ends
    the pool: the modules not in done did not finish) or 'timeout'."""
    pool = ProcessPoolExecutor(max_workers=jobs, initializer=start_worker, initargs=(str(start),))
    futures = [pool.submit(run_module, start, name) for name in names]
    try:
        for future in as_completed(futures, timeout=max(0.0, deadline - time.monotonic())):
            try:
                result = future.result()
            except BrokenProcessPool:
                stop_workers(pool)
                for other in futures:  # modules that finished before the break keep their results
                    if other.done() and not other.cancelled() and other.exception() is None:
                        done.setdefault(other.result()['name'], other.result())
                return 'broken'
            done[result['name']] = result
            print('.' if result['ok'] else 'F', end='', flush=True)
    except FuturesTimeout:
        stop_workers(pool)
        return 'timeout'
    pool.shutdown()
    return 'ok'


def parallel_suite(start, jobs, pattern='test_*.py', timeout=SUITE_TIMEOUT):
    """Every module matching pattern under start, spread over jobs worker processes (each module whole, in one
    process). A worker that dies breaks the pool: the modules it left unfinished run again one per process, so the
    one that crashes is named. Modules still running at the timeout fail, and their workers are stopped. Prints each
    failing module's report and a summary; returns (ok, tests run, tests skipped)."""
    names = sorted(path.name for path in Path(start).glob(pattern))
    jobs = max(1, min(jobs, len(names) or 1))
    if sys.platform == 'win32':
        jobs = min(jobs, WINDOWS_WORKERS)
    began, done = time.monotonic(), {}
    deadline = began + timeout
    state = run_pool(start, names, jobs, deadline, done)
    if state == 'broken':
        for name in [n for n in names if n not in done]:
            if run_pool(start, [name], 1, deadline, done) == 'timeout':
                break
            if name not in done:
                done[name] = failed_module(name, 'its worker process died while running it (a crash or exit)')
                print('F', end='', flush=True)
    for name in names:
        if name not in done:
            done[name] = failed_module(name, f'still running or not started when the suite stopped after {timeout}s')
    print()
    results = list(done.values())
    failed = sorted((m for m in results if not m['ok']), key=lambda m: m['name'])
    for module in failed:
        print(f'\n=== {module["name"]} ===\n{module["report"]}', file=sys.stderr)
    run, skipped = sum(m['run'] for m in results), sum(m['skipped'] for m in results)
    slowest = ', '.join(f'{m["name"]} {m["seconds"]:.0f}s' for m in sorted(results, key=lambda m: -m['seconds'])[:5])
    print(f'Ran {run} tests in {len(names)} modules in {time.monotonic() - began:.1f}s with {jobs} processes '
          f'(skipped={skipped}). Slowest: {slowest}')
    print('FAILED: ' + ', '.join(m['name'] for m in failed) if failed else 'OK')
    return not failed, run, skipped


def run_suite(require_all=False, jobs=1):
    if jobs > 1:
        ok, _run, skipped = parallel_suite(ROOT / 'tests', jobs)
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
                             'CPU; 1 runs them in one process, as unittest does)')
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
    if sys.argv[1:2] == ['_suite']:
        suite = argparse.ArgumentParser(prog='tooling.checks _suite')
        suite.add_argument('--require-all', action='store_true')
        suite.add_argument('--jobs', type=jobs_value, default=1)
        options = suite.parse_args(sys.argv[2:])
        raise SystemExit(run_suite(options.require_all, options.jobs))
    raise SystemExit(main())
