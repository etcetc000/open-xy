import argparse
import ast
import os
import tempfile
import time
from pathlib import Path
import unittest

from tooling.checks import FIXTURES, fixture_environment, parallel_suite, run_suite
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


def running(pid):
    """Whether a process runs (POSIX). An ended one waiting to be reaped (a zombie, where PID 1 reaps nothing) does
    not."""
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

    @unittest.skipIf(os.name == 'nt', 'POSIX signals')
    def test_a_killed_suite_leaves_nothing_running(self):
        # However the suite ends (here SIGKILL, as a hang guard or a cancelled CI job ends it), a module's process
        # still running ends itself and what it started.
        import signal
        import subprocess
        import sys
        with tempfile.TemporaryDirectory() as temp:
            (Path(temp) / 'test_hang.py').write_text(self.MODULES['test_hang.py'], encoding='utf-8')
            child = Path(temp) / 'child'
            suite = subprocess.Popen([sys.executable, '-c', 'import sys; from tooling.checks import parallel_suite; '
                                      'parallel_suite(sys.argv[1], 1)', temp], cwd=ROOT,
                                     env=dict(os.environ, OPXY_CHECKS_CHILD=str(child)),
                                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            self.addCleanup(suite.wait)
            self.addCleanup(suite.kill)
            for _ in range(300):
                if child.exists() and child.read_text():
                    break
                time.sleep(0.1)
            else:
                self.fail('the running test did not start its program')
            pid = int(child.read_text())
            suite.send_signal(signal.SIGKILL)
            suite.wait()
            for _ in range(100):
                if not running(pid):
                    break
                time.sleep(0.1)
            else:
                self.fail(f'process {pid} started by the running test outlived the suite')

    def test_a_module_exiting_from_a_fixture_fails_and_the_others_still_report(self):
        (ok, _run, _skipped), out = self.suite('test_exit.py', 'test_fail.py', 'test_pass.py')
        self.assertFalse(ok)
        self.assertIn('FAILED: test_exit.py, test_fail.py', out)

    def test_a_module_running_past_the_timeout_fails_and_what_it_started_is_ended(self):
        with tempfile.TemporaryDirectory() as temp:
            child = Path(temp) / 'child'
            began = time.monotonic()
            with patch.dict(os.environ, OPXY_CHECKS_CHILD=str(child)):
                (ok, _run, _skipped), out = self.suite('test_hang.py', timeout=20)
            self.assertLess(time.monotonic() - began, 90)
            self.assertFalse(ok)
            self.assertIn('test_hang.py: still running when the suite stopped after 20s', out)
            if os.name != 'nt':  # the hung test's own program was ended with its process
                self.assertTrue(child.exists(), 'the hung test did not start its program within the timeout')
                pid = int(child.read_text())
                for _ in range(50):
                    if not running(pid):
                        break
                    time.sleep(0.1)
                else:
                    self.fail(f'process {pid} started by the hung test still runs')

    def test_every_process_imports_every_module_first(self):
        (ok, _run, _skipped), out = self.suite('test_a_sets.py', 'test_b_reads.py')
        self.assertTrue(ok, out)

    def test_require_all_still_rejects_a_skip(self):
        with patch('tooling.checks.parallel_suite', return_value=(True, 3, 1)), patch('builtins.print'):
            self.assertEqual(run_suite(require_all=True, jobs=2), 1)
            self.assertEqual(run_suite(require_all=False, jobs=2), 0)
