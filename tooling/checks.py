"""Contributor checks. Public mode needs no firmware and never uses private fixtures."""
import argparse
import json
import hashlib
import importlib.metadata
import os
from pathlib import Path
import shutil
import subprocess
import sys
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


def file_digest(path):
    digest = hashlib.sha256()
    with Path(path).open('rb') as data:
        for block in iter(lambda: data.read(1 << 20), b''):
            digest.update(block)
    return digest.hexdigest()


def folder_fingerprint(folder):
    """A digest of every file's relative path and contents under a tools folder."""
    folder, digest, files, seen = Path(folder).resolve(), hashlib.sha256(), [], set()
    for top, directories, names in os.walk(folder, followlinks=True):  # bundles link folders, too
        directories.sort()  # the same bundle reaches a linked folder by the same path every time
        real = os.path.realpath(top)
        if real in seen:  # a link loop, or a folder already reached another way
            directories[:] = []
            continue
        seen.add(real)
        files += [Path(top) / name for name in names if (Path(top) / name).is_file()]
    for path in sorted(files):
        digest.update(f'{path.relative_to(folder).as_posix()}\0{file_digest(path)}\n'.encode('utf-8'))
    return digest.hexdigest()


def tool_version(*command):
    """A host tool's resolved path, contents digest and --version output, or None when it does not run."""
    executable = shutil.which(command[0])
    if not executable:
        return None
    try:
        result = subprocess.run([executable, *command[1:]], capture_output=True, text=True, errors='replace',
                                timeout=60)
    except (OSError, subprocess.SubprocessError):
        return None
    resolved = Path(executable).resolve()
    return [str(resolved), file_digest(resolved), result.stdout.strip()]


def host_compiler(name):
    """The host C++ driver and the compiler proper, assembler and linker it runs."""
    found = {'driver': tool_version(name, '--version')}
    for part in ('cc1plus', 'as', 'ld'):
        located = tool_version(name, f'-print-prog-name={part}')
        program = located and shutil.which(located[2])
        found[part] = program and file_digest(program)
    return found


def cces_tools():
    """The CrossCore Embedded Studio files the simulator tests run (tests/test_floor_hooks.py: CCES)."""
    cces = Path('C:/Analog Devices/CrossCore Embedded Studio 2.12.1')
    return {name: file_digest(cces / name) if (cces / name).is_file() else None
            for name in ('ccblkfn.exe', 'System/chipfactory.exe', 'Blackfin/ldf/ADSP-BF707.ldf')}


def wasm_tools():
    """Every WASM preview compiler the tests may pick (OPXY_WASM_CXX, clang++ on PATH, the Windows LLVM
    default) and the wasm-ld beside each one or on PATH."""
    compilers = [os.environ.get('OPXY_WASM_CXX'), 'clang++', 'C:/Program Files/LLVM/bin/clang++.exe']
    found = {}
    for name in filter(None, compilers):
        version = tool_version(name, '--version')
        if version:
            found[version[0]] = version
            linker = Path(version[0]).with_name('wasm-ld' + Path(version[0]).suffix)
            found[str(linker)] = tool_version(str(linker), '--version')
    found['wasm-ld'] = tool_version('wasm-ld', '--version')
    return found


def suite_record(options):
    """What a native suite's result depends on, or None when the checkout has local changes."""
    def git(*arguments):
        return subprocess.run(['git', *arguments], cwd=ROOT, capture_output=True, text=True, errors='replace',
                              check=True).stdout.strip()
    # Anything that cannot be read only means no reuse: the whole suite runs, as without a record.
    try:
        if git('status', '--porcelain'):
            return None
        compiler = Path(options.compiler).resolve()
        # test_stock_l1_loads compares against the tree this branch starts from.
        base = subprocess.run(['git', 'merge-base', 'HEAD', 'origin/staging'], cwd=ROOT, capture_output=True,
                              text=True, errors='replace').stdout.strip()
        return dict(commit=git('rev-parse', 'HEAD'), base=base,
                    stock_os=sha(read(Path(options.stock_os))),
                    stock_content=sha(read(Path(options.stock_content) / 'op1_factory.json')),
                    # The default toolchain (local/toolchain/bin) lies inside the compiler bundle: hashed once.
                    toolchain=(Path(options.toolchain).resolve().relative_to(compiler).as_posix()
                               if compiler in Path(options.toolchain).resolve().parents
                               else folder_fingerprint(options.toolchain)),
                    compiler=folder_fingerprint(compiler),
                    host_cxx=host_compiler(options.host_cxx), cces=cces_tools(), node=tool_version('node', '--version'),
                    wasm=wasm_tools(),
                    # The interpreter and the environment whose packages the suite imports.
                    python=[str(Path(sys.executable).resolve()), sys.version, str(Path(sys.prefix).resolve()),
                            sorted(f'{d.metadata["Name"]}=={d.version}' for d in importlib.metadata.distributions())])
    except (OSError, ValueError, subprocess.SubprocessError):
        return None


def still_at(record):
    """Whether the checkout is still the clean commit a record names (the tools were hashed before the run)."""
    try:
        status = subprocess.run(['git', 'status', '--porcelain'], cwd=ROOT, capture_output=True, text=True,
                                errors='replace', check=True).stdout.strip()
        head = subprocess.run(['git', 'rev-parse', 'HEAD'], cwd=ROOT, capture_output=True, text=True,
                              errors='replace', check=True).stdout.strip()
    except (OSError, subprocess.SubprocessError):
        return False
    return not status and head == record['commit']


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


def passed_before(record):
    """Whether the native suite last passed with exactly these inputs."""
    try:
        return record is not None and json.loads(RECORD.read_text(encoding='utf-8')) == record
    except (OSError, ValueError):
        return False


def run_suite(require_all=False, pattern='test_*.py'):
    suite = unittest.TestLoader().discover(str(ROOT / 'tests'), pattern=pattern)
    result = unittest.TextTestRunner(verbosity=1).run(suite)
    if require_all and result.skipped:
        print('FAIL: private qualification may not skip tests.', file=sys.stderr)
        return 1
    return 0 if result.wasSuccessful() else 1


def main(argv=None, fresh_package=False):
    """fresh_package: only sdk.py kit, whose package it has just built from this checkout, passes it. It skips
    the independent rebuild (sdk.py build recompiled and compared the package), and when the native suite
    passed on this clean commit with the same inputs, runs only the package tests
    (docs/build.md#release-verification)."""
    parser = argparse.ArgumentParser(description=__doc__)
    for name in (*FIXTURES, 'toolchain'):
        parser.add_argument('--' + name.replace('_', '-'), type=Path)
    parser.add_argument('--compiler', type=Path)
    parser.add_argument('--host-cxx', default='g++')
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
        if args.fresh_package and not native:
            raise ValueError('A fresh package check requires all native qualification inputs')
        def run(label, command):
            print(f'\n{label}', flush=True)
            # A hang guard, not a budget: with every fixture the suite compiles and links
            # whole collections and runs stock code on a simulator (about 31 minutes on the
            # release host), so each step gets an hour.
            subprocess.run([str(x) for x in command], cwd=ROOT, env=env,
                           check=True, timeout=3600)

        if native and not args.compiler:
            raise ValueError('Native verification needs --compiler')
        # Recorded only on a clean checkout; a kit reads it, any native check refreshes it.
        record = suite_record(args) if native else None
        if args.fresh_package and passed_before(record):
            print(f'The native suite passed on {record["commit"][:12]} with these stock files and tools '
                  f'({RECORD}): checking only the package.')
            run('Package checks', [sys.executable, '-m', 'tooling.checks', '_suite', '--require-all',
                                   '--pattern', PACKAGE_TESTS])
            print('\nPASS: package checked; this commit\'s native suite passed earlier with the same inputs.')
            print('Host checks only: device timing, behavior and recovery are not covered.')
            return 0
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
        run('Python checks', [sys.executable, '-m', 'tooling.checks', '_suite', *(['--require-all'] if native else [])])
        if record and still_at(record):  # a later kit export of this commit reuses it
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
    if sys.argv[1:2] == ['_suite']:
        suite = argparse.ArgumentParser(prog='tooling.checks _suite')
        suite.add_argument('--require-all', action='store_true')
        suite.add_argument('--pattern', default='test_*.py')
        options = suite.parse_args(sys.argv[2:])
        raise SystemExit(run_suite(options.require_all, options.pattern))
    raise SystemExit(main())
