"""Contributor checks. Public mode needs no firmware and never uses private fixtures."""
import argparse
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
# The inputs of the last native suite that passed on a clean checkout. The suite tests the commit, the stock
# files and the tools; only PACKAGE_TESTS test the package itself, so a kit's fresh package reuses the rest.
RECORD = ROOT / 'local/checks/native-suite.json'
PACKAGE_TESTS = 'test_native_package.py'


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
# processes, and whatever they started, a minute before.
STEP_TIMEOUT = 3600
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


def end_tree(process):
    """Ends a running module process and the processes it started: its process group on POSIX (a program a test puts
    in a session of its own is outside it), its live process tree on Windows. Only the suite's stop calls it: a
    module that ends by itself leaves its programs, as the serial run does, though one ending just as the suite
    stops may have them ended too."""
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


def module_process(start, name, out):
    """Runs one test module in a process of its own, as the parallel suite starts it, and writes its result to out.
    It first imports every test module, as the serial run does (one module's import-time settings hold for all:
    machine_fixtures resolves tempfile's directory, which machine_at needs). Its stdin is the suite's lifeline: the
    tests read an empty one, and if the suite goes away (however it ended), this process ends itself and what it
    started."""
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
    Path(out).write_text(json.dumps(dict(name=name, ok=ok, run=run, skipped=skipped,
                                         seconds=time.monotonic() - began,
                                         report=Path(out + '.log').read_text(encoding='utf-8'))),
                         encoding='utf-8')
    return 0


def parallel_suite(start, jobs, pattern=PATTERN, timeout=SUITE_TIMEOUT, name_skips=False):
    """Every module matching pattern under start, each in a process of its own, jobs at a time. A module fails when
    its tests fail or its process does not end cleanly (a crash, an exit code, a hang past the timeout). At the
    timeout, or on an interrupt, every process and what it started is ended. Prints each failing module's report
    (and every skip, with name_skips) and a summary; returns (ok, tests run, tests skipped)."""
    names = sorted(path.name for path in Path(start).glob(pattern))
    # Discovery would also run packages below start; the parallel run starts only the top level.
    packages = sorted(str(p.parent) for p in Path(start).glob('*/__init__.py'))
    require(not packages, f'The parallel suite runs only top-level test modules; run --jobs 1 or move {packages}')
    jobs = max(1, min(jobs, len(names) or 1))
    began, done, queue, live = time.monotonic(), {}, list(reversed(names)), set()
    lock, stop, ended = threading.Lock(), threading.Event(), set()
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
                                        str(out)], cwd=ROOT, stdin=subprocess.PIPE, **options)
        except OSError as error:
            return failed(name, f'its process could not be started ({type(error).__name__}: {error})')
        with lock:
            live.add(process)
            stopped = stop.is_set()  # end_all ran while it started
        if stopped:
            ended.add(process)
            end_tree(process)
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
            with lock:
                done[name] = result
            print('.' if result['ok'] else 'F', end='', flush=True)

    def end_all():
        with lock:
            stop.set()
            running = list(live)
            ended.update(running)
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
    finally:
        for thread in threads:
            thread.join()
        results.cleanup()
    for name in names:
        if name not in done:
            done[name] = failed(name, f'not started when the suite stopped after {timeout}s')
    print()
    finished = [done[name] for name in names]
    failures = [m for m in finished if not m['ok']]
    for module in failures:
        print(f'\n=== {module["name"]} ===\n{module["report"]}', file=sys.stderr)
    if name_skips:
        for skip in sorted(skip for m in finished for skip in m['skipped']):
            print(f'SKIPPED {skip}', file=sys.stderr)
    run_count, skipped = sum(m['run'] for m in finished), sum(len(m['skipped']) for m in finished)
    slowest = ', '.join(f'{m["name"]} {m["seconds"]:.0f}s' for m in sorted(finished, key=lambda m: -m['seconds'])[:5])
    print(f'Ran {run_count} tests in {len(names)} modules in {time.monotonic() - began:.1f}s with {jobs} processes '
          f'(skipped={skipped}). Slowest: {slowest}')
    print('FAILED: ' + ', '.join(m['name'] for m in failures) if failures else 'OK')
    return not failures, run_count, skipped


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


def suite_record(options):
    """The commit, stock files, Blackfin tools and --host-cxx a native suite ran with, or None when the checkout has
    local changes or an input cannot be read. Host tools are not recorded: reusing a pass is the
    maintainer's call (sdk.py kit --reuse-check)."""
    def git(*arguments):
        return subprocess.run(['git', *arguments], cwd=ROOT, capture_output=True, text=True, errors='replace',
                              check=True).stdout.strip()
    try:
        if git('status', '--porcelain'):
            print('This checkout has local changes: a native pass is neither reused nor recorded.')
            return None
        return dict(commit=git('rev-parse', 'HEAD'),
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
        print(f'Warning: the pass was not recorded ({error}); a kit of this commit runs the whole suite.',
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
    """Whether the native suite last passed with exactly these inputs."""
    try:
        return record is not None and json.loads(RECORD.read_text(encoding='utf-8')) == record
    except (OSError, ValueError):
        return False


def run_suite(require_all=False, jobs=1, pattern=PATTERN):
    if jobs > 1:
        ok, _run, skipped = parallel_suite(ROOT / 'tests', jobs, pattern, name_skips=require_all)
    else:
        suite = unittest.TestLoader().discover(str(ROOT / 'tests'), pattern=pattern)
        result = unittest.TextTestRunner(verbosity=1).run(suite)
        ok, skipped = result.wasSuccessful(), len(result.skipped)
    if require_all and skipped:
        print('FAIL: private qualification may not skip tests.', file=sys.stderr)
        return 1
    return 0 if ok else 1


def main(argv=None, fresh_package=False, reuse=False):
    """fresh_package: only sdk.py kit, whose package it has just built from this checkout, passes it. It skips
    the independent rebuild (sdk.py build recompiled and compared the package). reuse (kit --reuse-check): when
    the native suite passed on this clean commit with the same stock files, Blackfin tools and --host-cxx, run only the
    package tests (docs/build.md#release-verification)."""
    parser = argparse.ArgumentParser(description=__doc__)
    for name in (*FIXTURES, 'toolchain'):
        parser.add_argument('--' + name.replace('_', '-'), type=Path)
    parser.add_argument('--compiler', type=Path)
    parser.add_argument('--host-cxx', default='g++')
    parser.add_argument('--jobs', type=jobs_value, default=default_jobs(),
                        help='processes for the Python checks, each running whole test modules (default: one per '
                             f'CPU, at most {DEFAULT_JOBS}; 1 runs them in one process, as unittest does)')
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
        record = suite_record(args) if native else None
        reused = reuse and passed_before(record)
        if reuse and not reused:
            print(('No passing native check on this commit with these stock files, tools and --host-cxx '
                   f'({RECORD})' if record else 'No native pass can be reused (above)') +
                  ': running the whole suite.')
        if reused:
            print(f'The native suite passed on {record["commit"][:12]} with these stock files and tools '
                  f'({RECORD}): checking only the package.')
            run('Package checks', [sys.executable, '-m', 'tooling.checks', '_suite', '--require-all',
                                   '--pattern', PACKAGE_TESTS])
            print('\nPASS: package checked; this commit\'s native suite passed earlier with the same inputs.')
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
        run('Python checks', [sys.executable, '-m', 'tooling.checks', '_suite', '--jobs', str(args.jobs),
                              *(['--require-all'] if native else [])])
        if record and suite_record(args) != record:
            print('The checkout, stock files or tools changed during the run: the pass is not recorded.')
        elif record:  # a later kit export of this commit reuses it
            save_record(record)
        print('\nPASS: ' + ('fresh package; all fixture tests required.' if args.fresh_package else
                           'native package verified; all fixture tests required.' if native else
                           'public source checks; private tests explicitly skipped.'))
        print('Host checks only: device timing, behavior and recovery are not covered.')
        return 0
    except (ValueError, OSError, subprocess.SubprocessError) as error:
        print(f'FAIL: {error}', file=sys.stderr)
        return 1


if __name__ == '__main__':
    if sys.argv[1:2] == ['_module']:
        raise SystemExit(module_process(*sys.argv[2:5]))
    if sys.argv[1:2] == ['_suite']:
        suite = argparse.ArgumentParser(prog='tooling.checks _suite')
        suite.add_argument('--require-all', action='store_true')
        suite.add_argument('--jobs', type=jobs_value, default=1)
        suite.add_argument('--pattern', default=PATTERN)
        options = suite.parse_args(sys.argv[2:])
        try:
            raise SystemExit(run_suite(options.require_all, options.jobs, options.pattern))
        except ValueError as error:
            print(f'FAIL: {error}', file=sys.stderr)
            raise SystemExit(1)
    raise SystemExit(main())
