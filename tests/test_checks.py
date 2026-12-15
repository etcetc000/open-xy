import argparse
import ast
import json
import os
import re
import subprocess
import tempfile
import time
from pathlib import Path
import unittest

from tooling import checks
from tooling.checks import FIXTURES, PACKAGE_TESTS, fixture_environment, parallel_suite, passed_before, run_suite
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]


class Sources(unittest.TestCase):
    def test_sdk_checks_use_require_never_assert(self):
        # python -O strips assert, and checks run once, under normal Python.
        files = [ROOT / 'sdk.py', *(ROOT / 'tooling').rglob('*.py'), *(ROOT / 'tools').glob('*.py')]
        found = [f'{path.relative_to(ROOT)}:{node.lineno}' for path in files
                 for node in ast.walk(ast.parse(path.read_text(encoding='utf-8'))) if isinstance(node, ast.Assert)]
        self.assertEqual(found, [], 'use tooling.formats.require instead of assert')


class CheckRunnerTests(unittest.TestCase):
    def options(self, **values):
        return argparse.Namespace(**{key: values.get(key) for key in (*FIXTURES, 'toolchain', 'compiler')})

    def test_public_mode_does_not_silently_use_stale_private_fixtures(self):
        env, native = fixture_environment(self.options(), {'PATH': 'retained', 'OPXY_TEST_NATIVE_ELF': 'stale',
                                                           'OPXY_TEST_COMPILER': 'stale'})
        self.assertEqual(env, {'PATH': 'retained'})
        self.assertFalse(native)

    def test_partial_native_inputs_fail_instead_of_falling_back_to_public(self):
        with self.assertRaises(ValueError):
            fixture_environment(self.options(native_package=Path('missing')), {})

    def test_native_inputs_must_exist_and_bind_elf_to_package(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            values = {}
            for key, (_env, relative) in FIXTURES.items():
                values[key] = root / key
                file = values[key] / relative if relative else values[key]
                file.parent.mkdir(parents=True, exist_ok=True)
                file.write_bytes(b'fixture')
            values['toolchain'] = root / 'tools'
            values['toolchain'].mkdir()
            env, native = fixture_environment(self.options(**values), {})
            self.assertTrue(native)
            # Hosted Windows runners can expose TEMP through an 8.3 alias.
            self.assertEqual(Path(env['OPXY_TEST_NATIVE_ELF']),
                             (values['native_package'] / 'analysis/module.elf').resolve())
            self.assertNotIn('OPXY_TEST_COMPILER', env)
            # The compiler qualification was given reaches the tests that compile for the device.
            env, _native = fixture_environment(self.options(**values, compiler=root / 'compiler'), {})
            self.assertEqual(Path(env['OPXY_TEST_COMPILER']), (root / 'compiler').resolve())
            values['stock_os'].unlink()
            with self.assertRaises(ValueError):
                fixture_environment(self.options(**values), {})

    def test_native_suite_rejects_skipped_test_even_when_unittest_succeeds(self):
        with patch('tooling.checks.unittest.TestLoader.discover'), patch('builtins.print'), \
             patch('tooling.checks.unittest.TextTestRunner') as runner:
            result = runner.return_value.run.return_value
            result.wasSuccessful.return_value = True
            result.skipped = [('case', 'missing input')]
            self.assertEqual(run_suite(require_all=True), 1)
            self.assertEqual(run_suite(require_all=False), 0)

    def test_only_an_unlicensed_simulator_skip_is_accepted_and_only_when_asked(self):
        import test_floor_hooks
        unlicensed = 'test_floor_hooks.FloorHooks.test_sim: ' + test_floor_hooks.SIMULATOR_UNLICENSED
        other = 'test_x.X.test_y: Stock OS image not supplied'
        self.assertTrue(test_floor_hooks.SIMULATOR_UNLICENSED.startswith(checks.SIMULATOR_UNLICENSED))
        with patch.dict(os.environ), patch('builtins.print'):
            os.environ.pop('OPXY_ALLOW_UNLICENSED_SIMULATOR', None)
            self.assertEqual(checks.required_skips([unlicensed, other]), 2)
            os.environ['OPXY_ALLOW_UNLICENSED_SIMULATOR'] = '1'
            self.assertEqual(checks.required_skips([unlicensed, other]), 1)
            self.assertEqual(checks.required_skips([unlicensed]), 0)


def whole_suite(command):
    """The suite command's arguments that matter here, without the --jobs it is run with."""
    command = command[command.index('_suite'):]
    if '--jobs' in command:
        at = command.index('--jobs')
        command = command[:at] + command[at + 2:]
    return command


class FreshPackageTests(unittest.TestCase):
    """sdk.py kit checks the package it just built (fresh_package): no second rebuild. With --reuse-check
    (reuse) the native suite runs only when this tree has not passed it with the same inputs."""
    RECORD = {'tree': 'c' * 40, 'base': 'b' * 40, 'stock_os': 'os', 'stock_content': 'content', 'toolchain': 't',
              'compiler': 'c', 'host_cxx': 'g++'}

    def check(self, fresh_package=True, saved=None, current=RECORD, reuse=True, env=None):
        with tempfile.TemporaryDirectory() as temp:
            record = Path(temp) / 'native-suite.json'
            if saved is not None:
                record.write_text(json.dumps(saved), encoding='utf-8')
            with patch.object(checks, 'RECORD', record), \
                 patch('tooling.checks.resolve_toolchain', return_value=(Path('t'), Path('c'))), \
                 patch('tooling.checks.fixture_environment', return_value=(env or {}, True)), \
                 patch('tooling.checks.require_release_host'), patch('builtins.print'), \
                 patch('tooling.checks.suite_record', return_value=current), \
                 patch('tooling.checks.subprocess.run') as run:
                status = checks.main(['--native-package', 'p', '--stock-os', 's', '--stock-content', 'c',
                                      '--toolchain', 't', '--compiler', 'c'], fresh_package=fresh_package,
                                     reuse=reuse)
                written = json.loads(record.read_text(encoding='utf-8')) if record.exists() else None
        commands = [[str(part) for part in call.args[0]] for call in run.call_args_list]
        return status, commands, written

    def test_a_passing_suite_for_the_same_inputs_leaves_only_the_package_tests(self):
        status, commands, _written = self.check(saved=self.RECORD)
        self.assertEqual(status, 0)
        self.assertEqual(len(commands), 1)
        self.assertEqual(commands[0][-4:], ['_suite', '--require-all', '--pattern', PACKAGE_TESTS])

    def test_without_reuse_a_matching_pass_still_runs_the_whole_suite(self):
        status, commands, _written = self.check(saved=self.RECORD, reuse=False)
        self.assertEqual(status, 0)
        self.assertFalse(any('verify' in command for command in commands))
        self.assertEqual(whole_suite(commands[-1]), ['_suite', '--require-all', '--reuse'])

    def test_without_a_matching_pass_the_whole_suite_runs_without_a_second_rebuild(self):
        for saved in (None, dict(self.RECORD, tree='d' * 40)):
            with self.subTest(saved=saved):
                status, commands, written = self.check(saved=saved)
                self.assertEqual(status, 0)
                self.assertFalse(any('verify' in command for command in commands))
                self.assertEqual(whole_suite(commands[-1]), ['_suite', '--require-all', '--reuse'])
                self.assertEqual(written, self.RECORD)

    def test_a_maintainers_check_still_rebuilds_and_never_reuses(self):
        status, commands, written = self.check(False, saved=self.RECORD, reuse=False)
        self.assertEqual(status, 0)
        self.assertTrue(any('verify' in command for command in commands))
        self.assertEqual(whole_suite(commands[-1]), ['_suite', '--require-all', '--reuse'])
        self.assertEqual(written, self.RECORD)

    def test_simulator_waiver_neither_reuses_nor_records_a_release_pass(self):
        status, commands, written = self.check(fresh_package=False, reuse=False, saved=self.RECORD,
                                               env={'OPXY_ALLOW_UNLICENSED_SIMULATOR': '1'})
        self.assertEqual(status, 0)
        self.assertTrue(any('verify' in command for command in commands))
        self.assertEqual(whole_suite(commands[-1]), ['_suite', '--require-all', '--reuse'])
        self.assertIsNone(written)

    def test_release_kit_refuses_the_local_simulator_waiver_even_with_a_saved_pass(self):
        for reuse in (False, True):
            with self.subTest(reuse=reuse):
                status, commands, _ = self.check(reuse=reuse, saved=self.RECORD,
                                                  env={'OPXY_ALLOW_UNLICENSED_SIMULATOR': '1'})
                self.assertEqual(status, 1)
                self.assertEqual(commands, [])

    def test_local_changes_are_neither_reused_nor_recorded(self):
        status, commands, written = self.check(saved=self.RECORD, current=None)
        self.assertEqual(status, 0)
        self.assertEqual(whole_suite(commands[-1]), ['_suite', '--require-all', '--reuse'])
        self.assertIsNone(written)  # only a passing run on a clean checkout records
        self.assertFalse(passed_before(None))

    def test_a_failed_run_removes_the_earlier_pass(self):
        with tempfile.TemporaryDirectory() as temp:
            record = Path(temp) / 'native-suite.json'
            record.write_text(json.dumps(self.RECORD), encoding='utf-8')
            with patch.object(checks, 'RECORD', record), \
                 patch('tooling.checks.resolve_toolchain', return_value=(Path('t'), Path('c'))), \
                 patch('tooling.checks.fixture_environment', return_value=({}, True)), \
                 patch('tooling.checks.require_release_host'), patch('builtins.print'), \
                 patch('tooling.checks.suite_record', return_value=dict(self.RECORD, host_cxx='other')), \
                 patch('tooling.checks.subprocess.run', side_effect=subprocess.CalledProcessError(1, 'suite')):
                self.assertEqual(checks.main(['--native-package', 'p', '--stock-os', 's', '--stock-content', 'c',
                                              '--toolchain', 't', '--compiler', 'c']), 1)
            self.assertFalse(record.exists())

    def test_a_run_fail_fast_stopped_records_nothing_and_a_passing_one_records(self):
        def suite(stopped):  # the Python checks end with an error when --fail-fast stopped them
            def run(command, **_options):
                if stopped and '_suite' in [str(part) for part in command]:
                    raise subprocess.CalledProcessError(1, command)
            return run
        for stopped, status, kept in ((True, 1, None), (False, 0, self.RECORD)):
            with self.subTest(stopped=stopped), tempfile.TemporaryDirectory() as temp:
                record = Path(temp) / 'native-suite.json'
                record.write_text(json.dumps(dict(self.RECORD, tree='d' * 40)), encoding='utf-8')
                with patch.object(checks, 'RECORD', record), \
                     patch('tooling.checks.resolve_toolchain', return_value=(Path('t'), Path('c'))), \
                     patch('tooling.checks.fixture_environment', return_value=({}, True)), \
                     patch('tooling.checks.require_release_host'), patch('builtins.print'), \
                     patch('tooling.checks.suite_record', return_value=self.RECORD), \
                     patch('tooling.checks.subprocess.run', side_effect=suite(stopped)) as run:
                    self.assertEqual(checks.main(['--native-package', 'p', '--stock-os', 's', '--stock-content', 'c',
                                                  '--toolchain', 't', '--compiler', 'c', '--fail-fast'],
                                                 fresh_package=True, reuse=True), status)
                self.assertIn('--fail-fast', [str(part) for part in run.call_args.args[0]])
                written = json.loads(record.read_text(encoding='utf-8')) if record.exists() else None
                self.assertEqual(written, kept)

    def test_a_tools_folder_linked_from_outside_is_never_reused(self):
        # As os.walk(followlinks=True) reports a bundle whose lib/ links to a shared folder (no symbolic link
        # needed: Windows hosts may not allow creating one).
        with tempfile.TemporaryDirectory() as temp:
            bundle, shared = Path(temp).resolve() / 'bundle', Path(temp).resolve() / 'shared'
            walk = [(str(bundle), ['lib'], []), (str(bundle / 'lib'), [], ['cc1'])]
            real = {str(bundle): str(bundle), str(bundle / 'lib'): str(shared)}
            realpath = os.path.realpath
            with patch('tooling.checks.os.walk', return_value=walk), \
                 patch('tooling.checks.os.path.realpath', side_effect=lambda path, **o: real.get(str(path)) or
                       realpath(path, **o)):
                with self.assertRaises(ValueError):
                    checks.folder_fingerprint(bundle)

    def test_reuse_needs_a_fresh_package(self):
        status, commands, _written = self.check(False, saved=self.RECORD, reuse=True)
        self.assertEqual(status, 1)
        self.assertEqual(commands, [])

    def test_fresh_package_needs_the_native_inputs(self):
        with patch('builtins.print'):
            self.assertEqual(checks.main([], fresh_package=True), 1)


class RecordTests(unittest.TestCase):
    def test_an_unwritable_record_warns_and_leaves_no_partial_file(self):
        with tempfile.TemporaryDirectory() as temp:
            blocker = Path(temp) / 'file'
            blocker.write_text('not a folder', encoding='utf-8')
            with patch.object(checks, 'RECORD', blocker / 'native-suite.json'), patch('builtins.print') as shown:
                checks.save_record({'commit': 'c'})
            self.assertIn('not recorded', shown.call_args.args[0])
            self.assertEqual([p.name for p in Path(temp).iterdir()], ['file'])

    def test_a_record_reads_back_only_for_the_same_inputs(self):
        record = {'tree': 't', 'base': 'b', 'stock_os': 's'}
        with tempfile.TemporaryDirectory() as temp, patch.object(checks, 'RECORD', Path(temp) / 'r.json'):
            checks.save_record(record)
            self.assertTrue(passed_before(record))
            for changed in (dict(tree='u'), dict(stock_os='o'), dict(base='c'), dict(extra=1)):
                with self.subTest(changed=changed):
                    self.assertFalse(passed_before({**record, **changed}))
            self.assertFalse(passed_before({'tree': 't', 'base': 'b'}))  # an older record's keys never match
            # The base may differ only where the comparison is of the tree with itself (after the merge).
            self.assertTrue(passed_before({**record, 'base': 't'}))
            self.assertEqual([p.name for p in Path(temp).iterdir()], ['r.json'])



class SuiteRecordTests(unittest.TestCase):
    """suite_record on a real checkout: the tree and every input, never the commit; nothing on a dirty checkout."""
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.temp = Path(temp.name)
        self.repo = self.temp / 'checkout'
        self.repo.mkdir()
        self.git('init', '-q')
        (self.repo / '.gitignore').write_text('local/\n', encoding='utf-8')
        (self.repo / 'source.cpp').write_text('int a;\n', encoding='utf-8')
        self.git('add', '-A')
        self.git('commit', '-q', '-m', 'first')
        self.git('update-ref', 'refs/remotes/origin/staging', 'HEAD')  # as fetched: the base of the branch below
        self.git('checkout', '-q', '-b', 'fix')
        (self.repo / 'source.cpp').write_text('int fixed;\n', encoding='utf-8')
        self.git('commit', '-q', '-am', 'fix')
        stock = self.temp / 'stock'
        (stock / 'content').mkdir(parents=True)
        (stock / 'os.ldr').write_bytes(b'os')
        (stock / 'content' / FIXTURES['stock_content'][1]).write_text('{}', encoding='utf-8')
        for folder in ('toolchain/bin', 'compiler/bin'):
            (self.temp / folder).mkdir(parents=True)
            (self.temp / folder / 'tool').write_bytes(folder.encode())
        self.options = argparse.Namespace(stock_os=stock / 'os.ldr', stock_content=stock / 'content',
                                          toolchain=self.temp / 'toolchain', compiler=self.temp / 'compiler',
                                          host_cxx='g++')

    def git(self, *arguments, check=True):
        return subprocess.run(['git', '-c', 'user.name=t', '-c', 'user.email=t@example.com',
                               '-c', 'commit.gpgsign=false', *arguments], cwd=self.repo, check=check,
                              capture_output=True, text=True).stdout.strip()

    def record(self, **changed):
        with patch.object(checks, 'ROOT', self.repo), patch('builtins.print'):
            return checks.suite_record(argparse.Namespace(**{**vars(self.options), **changed}))

    def test_the_record_names_the_tree_and_every_input_not_the_commit(self):
        record = self.record()
        self.assertEqual(set(record), {'tree', 'base', 'stock_os', 'stock_content', 'toolchain', 'compiler',
                                       'host_cxx'})
        self.assertEqual(record['tree'], self.git('rev-parse', 'HEAD^{tree}'))
        self.assertEqual(record['base'], self.git('rev-parse', 'origin/staging^{tree}'))

    def reused_after(self, change):
        with tempfile.TemporaryDirectory() as temp, patch.object(checks, 'RECORD', Path(temp) / 'r.json'):
            checks.save_record(self.record())
            change()
            return passed_before(self.record())

    def test_the_merge_of_the_branch_reuses_its_pass(self):
        # As GitHub merges a branch already up to date with staging: a new commit of the same tree, and staging,
        # fetched, at that commit, so the history-dependent tests compare the tree with itself.
        def merge():
            branch = self.git('rev-parse', 'HEAD')
            self.git('checkout', '-q', '--detach', 'origin/staging')
            self.git('merge', '-q', '--no-ff', '-m', 'Merge pull request', branch)
            self.assertNotEqual(self.git('rev-parse', 'HEAD'), branch)
            self.git('update-ref', 'refs/remotes/origin/staging', 'HEAD')
        self.assertTrue(self.reused_after(merge))

    def test_the_same_tree_against_another_base_is_not_reused(self):
        # The same tree, compared against another base by the history-dependent tests: their result may differ.
        def move():  # staging moves on; the fix is cherry-picked onto it as a commit of the branch's tree
            tree = self.git('rev-parse', 'HEAD^{tree}')
            self.git('checkout', '-q', '--detach', 'origin/staging')
            (self.repo / 'other.cpp').write_text('int o;\n', encoding='utf-8')
            self.git('add', 'other.cpp')
            self.git('commit', '-q', '-m', 'other staging')
            self.git('update-ref', 'refs/remotes/origin/staging', 'HEAD')
            self.git('read-tree', '-u', '--reset', 'fix')
            self.git('commit', '-q', '-m', 'the fix again')
            self.assertEqual(self.git('rev-parse', 'HEAD^{tree}'), tree)
        self.assertFalse(self.reused_after(move))

    def test_without_the_base_nothing_is_recorded(self):
        self.git('update-ref', '-d', 'refs/remotes/origin/staging')
        self.assertIsNone(self.record())

    def test_a_changed_tree_is_not_reused(self):
        first = self.record()
        (self.repo / 'source.cpp').write_text('int b;\n', encoding='utf-8')
        self.git('commit', '-q', '-am', 'change')
        self.assertNotEqual(self.record(), first)
        self.assertNotEqual(self.record()['tree'], first['tree'])

    def test_a_dirty_checkout_records_nothing(self):
        for dirty in ('edit', 'staged', 'untracked', 'deleted'):
            with self.subTest(dirty=dirty):
                self.git('reset', '-q', '--hard')
                self.git('clean', '-qfd')
                if dirty == 'edit':
                    (self.repo / 'source.cpp').write_text('int c;\n', encoding='utf-8')
                elif dirty == 'staged':
                    (self.repo / 'source.cpp').write_text('int c;\n', encoding='utf-8')
                    self.git('add', 'source.cpp')
                elif dirty == 'untracked':
                    (self.repo / 'new.cpp').write_text('int d;\n', encoding='utf-8')
                else:
                    (self.repo / 'source.cpp').unlink()
                self.assertIsNone(self.record())

    def test_local_git_settings_cannot_hide_a_difference(self):
        def hidden(how):
            excludes = self.temp / 'excludes'
            excludes.write_text('new.cpp\n', encoding='utf-8')
            info = Path(self.git('rev-parse', '--git-path', 'info/exclude'))
            info = info if info.is_absolute() else self.repo / info
            if how == 'showUntrackedFiles':
                self.git('config', 'status.showUntrackedFiles', 'no')
            elif how in ('info/exclude', 'core.excludesFile'):
                if how == 'info/exclude':
                    info.parent.mkdir(parents=True, exist_ok=True)
                    info.write_text('new.cpp\n', encoding='utf-8')
                else:
                    self.git('config', 'core.excludesFile', str(excludes))
            elif how in ('skip-worktree', 'assume-unchanged'):
                self.git('update-index', '--' + how, 'source.cpp')
                (self.repo / 'source.cpp').write_text('int hidden;\n', encoding='utf-8')
                self.assertEqual(self.git('status', '--porcelain'), '')  # git status alone sees nothing
                return
            else:  # sparse: the file a sparse checkout leaves out is skip-worktree
                self.git('sparse-checkout', 'set', '--no-cone', '/.gitignore')
                self.assertFalse((self.repo / 'source.cpp').exists())
                return
            (self.repo / 'new.cpp').write_text('int d;\n', encoding='utf-8')
            if how != 'showUntrackedFiles':
                self.assertEqual(self.git('status', '--porcelain'), '')
        for how in ('showUntrackedFiles', 'info/exclude', 'core.excludesFile', 'skip-worktree', 'assume-unchanged',
                    'sparse'):
            with self.subTest(how=how):
                self.setUp()  # a fresh checkout for each
                self.assertIsNotNone(self.record())
                hidden(how)
                self.assertIsNone(self.record())

    def test_only_the_listed_ignored_folders_may_be_present(self):
        (self.repo / '.gitignore').write_text('local/\nnode_modules/\nbuild/\n__pycache__/\n*.o\n',
                                              encoding='utf-8')
        for folder in ('tests', 'sdk', 'extensions/cpu'):  # tracked folders, as in the repository
            (self.repo / folder).mkdir(parents=True)
            (self.repo / folder / 'kept.txt').write_text('x', encoding='utf-8')
        self.git('add', '-A')
        self.git('commit', '-q', '-m', 'ignores')
        self.git('update-ref', 'refs/remotes/origin/staging', 'HEAD')
        for allowed in ('local/checks/native-suite.json', 'node_modules/x/index.js', 'tests/__pycache__/t.pyc',
                        'build/x'):
            (self.repo / allowed).parent.mkdir(parents=True, exist_ok=True)
            (self.repo / allowed).write_text('x', encoding='utf-8')
        self.assertIsNotNone(self.record())
        # An extension's folder is read whole, ignored files too; any other ignored file may be read by a test.
        for refused in ('extensions/cpu/build/x', 'extensions/cpu/__pycache__/x.pyc', 'sdk/unit.o', 'tests/x/build/y'):
            with self.subTest(refused=refused):
                path = self.repo / refused
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text('x', encoding='utf-8')
                self.assertIsNone(self.record())
                path.unlink()

    def test_other_stock_files_or_tools_are_not_reused(self):
        first = self.record()
        stock = self.temp / 'other'
        (stock / 'content').mkdir(parents=True)
        (stock / 'os.ldr').write_bytes(b'other os')
        (stock / 'content' / FIXTURES['stock_content'][1]).write_text('{"other": 1}', encoding='utf-8')
        tools = self.temp / 'other-tools'
        (tools / 'bin').mkdir(parents=True)
        (tools / 'bin/tool').write_bytes(b'other')
        for name, changed in (('stock_os', dict(stock_os=stock / 'os.ldr')),
                              ('stock_content', dict(stock_content=stock / 'content')),
                              ('toolchain', dict(toolchain=tools)), ('compiler', dict(compiler=tools)),
                              ('host_cxx', dict(host_cxx='clang++'))):
            with self.subTest(changed=name):
                record = self.record(**changed)
                self.assertNotEqual(record[name], first[name])
                self.assertEqual({k: v for k, v in record.items() if k != name},
                                 {k: v for k, v in first.items() if k != name})
        (self.temp / 'toolchain/bin/tool').write_bytes(b'rebuilt')  # a tool changed in place
        self.assertNotEqual(self.record()['toolchain'], first['toolchain'])


class PackageTests(unittest.TestCase):
    """A reused pass reruns PACKAGE_TESTS on the package in hand and skips the rest, so no other test may read the
    package: otherwise a record would vouch for a package that part of the suite never saw."""
    READS = re.compile(r'OPXY_TEST_NATIVE_|\bnative_package\b|checks\b.*\bFIXTURES\b')
    # check_cache names the variables only to leave them out of a module record's inputs (it never records
    # PACKAGE_TESTS).
    OWNERS = {'tests/' + PACKAGE_TESTS, 'tests/test_checks.py', 'tooling/checks.py', 'tooling/check_cache.py'}

    def readers(self, root):
        """Every tracked script of the checkout at root, but the package tests and the checks that set them up,
        that names the package's variables or the fixture table (FIXTURES, native_package) they are reached
        through. Tracked files are all a reused pass vouches for: a clean checkout has no other file the suite runs
        (checks.unclean), and what is parked in the ignored folders must not decide this test."""
        names = subprocess.run(['git', 'ls-files', '-z', '--', '*.py', '*.mjs', '*.js', '*.cjs'], cwd=root,
                               capture_output=True, check=True).stdout.decode('utf-8').split('\0')
        return sorted(name for name in names if name and name not in self.OWNERS and self.READS.search(
            (Path(root) / name).read_text(encoding='utf-8', errors='replace')))

    def test_only_the_package_tests_read_the_package(self):
        self.assertEqual(self.readers(ROOT), [])

    def test_the_guard_finds_readers_in_node_tests_and_through_the_fixture_table(self):
        probes = {  # what review found the first guard missed
            'tests/test_zz.mjs': "const p = process.env.OPXY_TEST_NATIVE_PACKAGE;\n",
            'tests/test_zz.py': "import os\nfrom tooling.checks import FIXTURES\n"
                                "package = os.environ[FIXTURES['native_package'][0]]\n",
            'tools/zz.py': "import os\nelf = os.environ['OPXY_TEST_NATIVE_ELF']\n",
            'builder/zz.js': "const p = process.env['OPXY_TEST_NATIVE_' + 'PACKAGE'];\n",
        }
        with tempfile.TemporaryDirectory() as temp:
            for name, text in probes.items():
                (Path(temp) / name).parent.mkdir(parents=True, exist_ok=True)
                (Path(temp) / name).write_text(text, encoding='utf-8')
            (Path(temp) / 'tests/test_drum.py').write_text('# test_native_package checks it\n', encoding='utf-8')
            (Path(temp) / 'tests/machines.py').write_text("FIXTURES = 'fixtures/machines'\n", encoding='utf-8')
            (Path(temp) / 'local/old').mkdir(parents=True)  # not tracked: a parked copy decides nothing
            (Path(temp) / 'local/old/test_zz.py').write_text(probes['tests/test_zz.py'], encoding='utf-8')
            subprocess.run(['git', 'init', '-q'], cwd=temp, check=True)
            subprocess.run(['git', 'add', '--', 'tests', 'tools', 'builder'], cwd=temp, check=True)
            self.assertEqual(self.readers(temp), sorted(probes))

class KitCheckTests(unittest.TestCase):
    """sdk.py kit checks its fresh package in process, and any refusal fails the export."""
    def kit(self, status, personal=False, extra=()):
        from tooling import browser_kit
        with tempfile.TemporaryDirectory() as temp:
            out = Path(temp)
            (out / 'builder.pending.html').write_text('', encoding='utf-8')
            check = patch('tooling.browser_kit.checks.main', side_effect=[status]
                          if not isinstance(status, BaseException) else status)
            with patch('tooling.browser_kit.require_release_host'), \
                 patch('tooling.browser_kit.resolve_toolchain', return_value=('t', 'c')), \
                 patch('tooling.browser_kit.native'), patch('tooling.browser_kit.refuse_adapter_capabilities'), \
                 patch('tooling.browser_kit.catalog_sources'), patch('tooling.browser_kit.extension_origins'), \
                 patch('tooling.browser_kit.fresh_output', return_value=out), \
                 patch('tooling.browser_kit.export'), patch('tooling.browser_kit.tool_paths'), \
                 patch('tooling.browser_kit.read'), patch('tooling.browser_kit.subprocess.run'), \
                 patch('builtins.print'), patch('sys.stderr'), check as main:
                try:
                    result = browser_kit.main(['--stock-os', 's', '--out', str(out), '--host-cxx', 'cxx',
                                               *(['--personal'] if personal else []), *extra])
                except SystemExit as error:
                    result = error.code
        return result, main

    def test_the_kit_checks_its_fresh_package(self):
        status, main = self.kit(0)
        self.assertEqual(status, 0)
        arguments = main.call_args.args[0]
        self.assertEqual(arguments[0], '--native-package')
        self.assertEqual(arguments[-2:], ['--host-cxx', 'cxx'])
        self.assertEqual(main.call_args.kwargs, {'fresh_package': True, 'reuse': False})

    def test_a_failed_or_refused_check_fails_the_export(self):
        for outcome in (1, SystemExit(2)):
            with self.subTest(outcome=outcome):
                status, _main = self.kit(outcome)
                self.assertEqual(status, 1)

    def test_a_personal_kit_runs_no_release_check(self):
        status, main = self.kit(0, personal=True)
        self.assertEqual(status, 0)
        main.assert_not_called()

    def test_reuse_check_is_refused_for_a_personal_kit(self):
        from tooling import browser_kit
        with patch('sys.stderr'), self.assertRaises(SystemExit) as refused:
            browser_kit.main(['--stock-os', 's', '--out', 'o', '--personal', '--reuse-check'])
        self.assertEqual(refused.exception.code, 2)


def running(pid):
    """Whether a process runs. On POSIX an ended one waiting to be reaped (a zombie, where PID 1 reaps nothing) does
    not."""
    if os.name == 'nt':  # os.kill would end it
        import ctypes
        from ctypes import wintypes
        kernel = ctypes.WinDLL('kernel32', use_last_error=True)
        kernel.OpenProcess.restype = wintypes.HANDLE
        kernel.OpenProcess.argtypes = (wintypes.DWORD, wintypes.BOOL, wintypes.DWORD)
        kernel.WaitForSingleObject.argtypes = (wintypes.HANDLE, wintypes.DWORD)
        kernel.CloseHandle.argtypes = (wintypes.HANDLE,)
        handle = kernel.OpenProcess(0x00100000 | 0x1000, False, pid)  # SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION
        if not handle:  # access denied: a process has the number, perhaps not ours: not proof that it ended
            return ctypes.get_last_error() == 5
        try:
            return kernel.WaitForSingleObject(handle, 0) == 0x102  # WAIT_TIMEOUT: still running
        finally:
            kernel.CloseHandle(handle)
    try:
        os.kill(pid, 0)
    except ProcessLookupError:
        return False
    except PermissionError:  # a process has the number, perhaps not ours: not proof that it ended
        return True
    try:
        return Path(f'/proc/{pid}/stat').read_text().rsplit(')', 1)[1].split()[0] != 'Z'
    except (OSError, IndexError):
        return True


class ParallelSuiteTests(unittest.TestCase):
    """sdk.py check runs each test module in a process of its own: a failure, an import error, a skip, a crash or a
    hang in any module reaches the result, named."""
    MODULES = {
        'test_pass.py': 'import unittest\nclass T(unittest.TestCase):\n    def test_a(self): pass\n    def test_b(self): pass\n',
        'test_skip.py': 'import unittest\nclass T(unittest.TestCase):\n'
                        '    @unittest.skip("no input")\n    def test_a(self): pass\n',
        'test_fail.py': 'import unittest\nclass T(unittest.TestCase):\n'
                        '    def test_a(self): self.fail("the failing check")\n',
        'test_broken.py': 'import missing_module_for_the_test\n',
        'test_crash.py': 'import os, unittest\nclass T(unittest.TestCase):\n    def test_a(self): os._exit(3)\n',
        # Hangs, with a program of its own running: the timeout ends both.
        'test_hang.py': 'import os, subprocess, sys, time, unittest\nclass T(unittest.TestCase):\n'
                        '    def test_a(self):\n'
                        '        child = subprocess.Popen([sys.executable, "-c", "import time; time.sleep(120)"])\n'
                        '        open(os.environ["OPXY_CHECKS_CHILD"], "w").write(str(child.pid))\n'
                        '        time.sleep(120)\n',
        # A program a test starts reads an empty stdin, as in a serial run without a terminal.
        'test_stdin.py': 'import subprocess, sys, unittest\nclass T(unittest.TestCase):\n'
                         '    def test_a(self):\n'
                         '        subprocess.run([sys.executable, "-c", "import sys; sys.stdin.read()"], timeout=20, check=True)\n',
        'test_dies_at_import.py': 'import os\nos._exit(3)\n',
        # A module's leftover environment change does not reach the modules after it.
        'test_a_leaves.py': 'import os, unittest\nclass T(unittest.TestCase):\n'
                            '    def test_a(self): os.environ["OPXY_CHECKS_LEFT"] = "left"; os.chdir("/")\n',
        'test_b_finds.py': 'import os, unittest\nclass T(unittest.TestCase):\n'
                           '    def test_a(self):\n'
                           '        self.assertNotIn("OPXY_CHECKS_LEFT", os.environ)\n'
                           '        self.assertNotEqual(os.getcwd(), os.path.abspath("/"))\n',
        'test_exits_late.py': 'import atexit, os, unittest\nclass T(unittest.TestCase):\n'
                              '    def test_a(self): atexit.register(os._exit, 3)\n',
        'test_kills_soon.py': 'import os, threading, time\n'
                              'threading.Thread(target=lambda: (time.sleep(0.5), os._exit(4)), daemon=True).start()\n',
        # Its tests pass, but its process never exits (a non-daemon thread): the serial run would hang.
        'test_never_exits.py': 'import threading, time, unittest\nclass T(unittest.TestCase):\n'
                               '    def test_a(self): threading.Thread(target=time.sleep, args=(600,)).start()\n',
        'test_slow.py': 'import time, unittest\nclass T(unittest.TestCase):\n    def test_a(self): time.sleep(2)\n',
        'test_exit.py': 'import sys, unittest\ndef setUpModule(): sys.exit(0)\n'
                        'class T(unittest.TestCase):\n    def test_a(self): pass\n',
        # One module's import-time setting reaches another, as in the serial run (machine_fixtures and tempfile).
        'test_a_sets.py': 'import os\nos.environ["OPXY_CHECKS_PROBE"] = "set at import"\n',
        'test_b_reads.py': 'import os, unittest\nclass T(unittest.TestCase):\n'
                           '    def test_a(self): self.assertEqual(os.environ.get("OPXY_CHECKS_PROBE"), "set at import")\n',
    }

    def suite(self, *names, **options):
        with tempfile.TemporaryDirectory() as temp:
            for name in names:
                (Path(temp) / name).write_text(self.MODULES[name], encoding='utf-8')
            with patch('builtins.print') as printed:
                result = parallel_suite(temp, 2, **options)
        return result, ' '.join(str(arg) for call in printed.call_args_list for arg in call.args)

    def test_counts_and_skips_are_the_modules_together(self):
        (ok, run, skipped), _out = self.suite('test_pass.py', 'test_skip.py')
        self.assertEqual((ok, run, skipped), (True, 3, 1))

    def test_a_failing_or_unimportable_module_fails_the_suite_and_is_named(self):
        for name, text in (('test_fail.py', 'the failing check'), ('test_broken.py', 'missing_module_for_the_test')):
            with self.subTest(name=name):
                (ok, _run, _skipped), out = self.suite('test_pass.py', name)
                self.assertFalse(ok)
                self.assertIn(name, out)
                self.assertIn(text, out)

    def test_a_crash_fails_only_its_module(self):
        (ok, run, _skipped), out = self.suite('test_pass.py', 'test_skip.py', 'test_crash.py')
        self.assertFalse(ok)
        self.assertEqual(run, 3)  # the other modules still ran and passed
        self.assertIn('test_crash.py: its process ended with code 3 before reporting', out)
        self.assertIn('test_a (test_crash.T', out)  # how far it got: the test that was running
        self.assertIn('FAILED: test_crash.py', out)

    def test_a_module_ending_the_process_at_import_fails_the_suite(self):
        # Every module's process imports them all, as the serial run does: it ends each, as it ended that run.
        (ok, run, _skipped), out = self.suite('test_pass.py', 'test_dies_at_import.py')
        self.assertFalse(ok)
        self.assertEqual(run, 0)
        self.assertIn('FAILED: test_dies_at_import.py, test_pass.py', out)

    def test_each_module_starts_from_the_imports_state(self):
        with tempfile.TemporaryDirectory() as temp:
            for name in ('test_a_leaves.py', 'test_b_finds.py'):
                (Path(temp) / name).write_text(self.MODULES[name], encoding='utf-8')
            with patch('builtins.print') as printed:
                ok, run, _skipped = parallel_suite(temp, 1)  # one at a time: both modules, in order
        self.assertTrue(ok, printed.call_args_list)
        self.assertEqual(run, 2)

    def test_a_qualification_names_every_skip(self):
        (_ok, _run, skipped), out = self.suite('test_pass.py', 'test_skip.py', name_skips=True)
        self.assertEqual(skipped, 1)
        self.assertIn('SKIPPED test_skip.T.test_a: no input', out)

    def test_a_process_failing_at_exit_fails_its_module(self):
        (ok, _run, _skipped), out = self.suite('test_exits_late.py', 'test_pass.py')
        self.assertFalse(ok)
        self.assertIn('test_exits_late.py: its process exited with code 3 after its tests', out)
        self.assertIn('FAILED: test_exits_late.py\n', out + '\n')

    def test_a_module_that_soon_ends_every_process_ends_the_suite_too(self):
        began = time.monotonic()
        (ok, _run, _skipped), out = self.suite('test_slow.py', 'test_kills_soon.py')
        self.assertLess(time.monotonic() - began, 60)
        self.assertFalse(ok)

    def test_tests_and_their_programs_read_an_empty_stdin(self):
        (ok, run, _skipped), out = self.suite('test_stdin.py')
        self.assertTrue(ok, out)
        self.assertEqual(run, 1)

    def test_a_module_exiting_from_a_fixture_fails_and_the_others_still_report(self):
        (ok, _run, _skipped), out = self.suite('test_exit.py', 'test_fail.py', 'test_pass.py')
        self.assertFalse(ok)
        self.assertIn('FAILED: test_exit.py, test_fail.py', out)

    def test_every_process_imports_every_module_first(self):
        (ok, _run, _skipped), out = self.suite('test_a_sets.py', 'test_b_reads.py')
        self.assertTrue(ok, out)

    def test_require_all_still_rejects_a_skip(self):
        with patch('tooling.checks.parallel_suite', return_value=(True, 3, 1)), patch('builtins.print'):
            self.assertEqual(run_suite(require_all=True, jobs=2), 1)
            self.assertEqual(run_suite(require_all=False, jobs=2), 0)
