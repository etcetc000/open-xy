"""Contributor checks. Public mode needs no firmware and never uses private fixtures."""
import argparse
from concurrent.futures import ProcessPoolExecutor, as_completed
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


def parallel_suite(start, jobs, pattern='test_*.py'):
    """Every module matching pattern under start, spread over jobs worker processes (each module whole, in one
    process). Prints each failing module's report and a summary; returns (ok, tests run, tests skipped)."""
    names = sorted(path.name for path in Path(start).glob(pattern))
    began, done = time.monotonic(), []
    with ProcessPoolExecutor(max_workers=jobs) as pool:
        futures = {pool.submit(run_module, start, name): name for name in names}
        for future in as_completed(futures):
            try:
                done.append(future.result())
            except Exception as error:  # the worker died (a crash or exit inside the module)
                done.append(dict(name=futures[future], ok=False, run=0, skipped=0, seconds=0.0,
                                 report=f'{futures[future]}: worker failed: {type(error).__name__}: {error}\n'))
            print('.' if done[-1]['ok'] else 'F', end='', flush=True)
    print()
    failed = sorted((m for m in done if not m['ok']), key=lambda m: m['name'])
    for module in failed:
        print(f'\n=== {module["name"]} ===\n{module["report"]}', file=sys.stderr)
    run, skipped = sum(m['run'] for m in done), sum(m['skipped'] for m in done)
    slowest = ', '.join(f'{m["name"]} {m["seconds"]:.0f}s' for m in sorted(done, key=lambda m: -m['seconds'])[:5])
    print(f'Ran {run} tests in {len(names)} modules in {time.monotonic() - began:.1f}s with {jobs} processes '
          f'(skipped={skipped}). Slowest: {slowest}')
    print('FAILED: ' + ', '.join(m['name'] for m in failed) if failed else 'OK')
    return not failed and len(done) == len(names), run, skipped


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
    parser.add_argument('--jobs', type=int, default=os.cpu_count() or 1,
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
            # A hang guard, not a budget: with every fixture the suite compiles and links
            # whole collections and runs stock code on a simulator (about 31 minutes on the
            # release host), so each step gets an hour.
            subprocess.run([str(x) for x in command], cwd=ROOT, env=env,
                           check=True, timeout=3600)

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
        if args.jobs < 1:
            raise ValueError('--jobs must be at least 1')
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
        suite.add_argument('--jobs', type=int, default=1)
        options = suite.parse_args(sys.argv[2:])
        raise SystemExit(run_suite(options.require_all, options.jobs))
    raise SystemExit(main())
