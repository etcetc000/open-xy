import argparse
import ast
import json
import os
import subprocess
import tempfile
from pathlib import Path
import unittest

from tooling import checks
from tooling.checks import FIXTURES, PACKAGE_TESTS, fixture_environment, passed_before, run_suite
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


class FreshPackageTests(unittest.TestCase):
    """sdk.py kit checks the package it just built (fresh_package): no second rebuild. With --reuse-check
    (reuse) the native suite runs only when this commit has not passed it with the same inputs."""
    RECORD = {'commit': 'c' * 40, 'stock_os': 'os', 'stock_content': 'content', 'toolchain': 't', 'compiler': 'c'}

    def check(self, fresh_package=True, saved=None, current=RECORD, reuse=True):
        with tempfile.TemporaryDirectory() as temp:
            record = Path(temp) / 'native-suite.json'
            if saved is not None:
                record.write_text(json.dumps(saved), encoding='utf-8')
            with patch.object(checks, 'RECORD', record), \
                 patch('tooling.checks.resolve_toolchain', return_value=(Path('t'), Path('c'))), \
                 patch('tooling.checks.fixture_environment', return_value=({}, True)), \
                 patch('tooling.checks.require_release_host'), patch('builtins.print'), \
                 patch('tooling.checks.suite_record', return_value=current), \
                 patch('tooling.checks.still_at', return_value=True), \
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
        self.assertEqual(commands[-1][-2:], ['_suite', '--require-all'])

    def test_without_a_matching_pass_the_whole_suite_runs_without_a_second_rebuild(self):
        for saved in (None, dict(self.RECORD, commit='d' * 40)):
            with self.subTest(saved=saved):
                status, commands, written = self.check(saved=saved)
                self.assertEqual(status, 0)
                self.assertFalse(any('verify' in command for command in commands))
                self.assertEqual(commands[-1][-2:], ['_suite', '--require-all'])
                self.assertEqual(written, self.RECORD)

    def test_a_maintainers_check_still_rebuilds_and_never_reuses(self):
        status, commands, written = self.check(False, saved=self.RECORD, reuse=False)
        self.assertEqual(status, 0)
        self.assertTrue(any('verify' in command for command in commands))
        self.assertEqual(commands[-1][-2:], ['_suite', '--require-all'])
        self.assertEqual(written, self.RECORD)

    def test_local_changes_are_neither_reused_nor_recorded(self):
        status, commands, written = self.check(saved=self.RECORD, current=None)
        self.assertEqual(status, 0)
        self.assertEqual(commands[-1][-2:], ['_suite', '--require-all'])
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
        with tempfile.TemporaryDirectory() as temp, patch.object(checks, 'RECORD', Path(temp) / 'r.json'):
            checks.save_record({'commit': 'c'})
            self.assertTrue(passed_before({'commit': 'c'}))
            self.assertFalse(passed_before({'commit': 'd'}))
            self.assertEqual([p.name for p in Path(temp).iterdir()], ['r.json'])


class KitCheckTests(unittest.TestCase):
    """sdk.py kit checks its fresh package in process, and any refusal fails the export."""
    def kit(self, status, personal=False):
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
                                               *(['--personal'] if personal else [])])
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
