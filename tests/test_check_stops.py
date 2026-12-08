"""The parallel suite's timeout and its end: what it stops, and what stops with it. Apart from test_checks so the
two run beside each other (these wait for timeouts)."""
import os
from pathlib import Path
import tempfile
import time
import unittest
from unittest.mock import patch

import test_checks
from test_checks import running

ROOT = Path(__file__).resolve().parents[1]


class SuiteStopTests(unittest.TestCase):
    MODULES = test_checks.ParallelSuiteTests.MODULES
    suite = test_checks.ParallelSuiteTests.suite

    def test_a_killed_suite_leaves_nothing_running(self):
        # However the suite ends (here SIGKILL, or TerminateProcess on Windows, as a hang guard or a cancelled CI job
        # ends it), a module's process still running ends itself and what it started.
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
            self.assertTrue(running(pid))
            suite.kill()  # SIGKILL; TerminateProcess on Windows: the suite gets no chance to clean up
            suite.wait()
            for _ in range(100):
                if not running(pid):
                    break
                time.sleep(0.1)
            else:
                self.fail(f'process {pid} started by the running test outlived the suite')

    def test_a_module_running_past_the_timeout_fails_and_what_it_started_is_ended(self):
        with tempfile.TemporaryDirectory() as temp:
            child = Path(temp) / 'child'
            began = time.monotonic()
            with patch.dict(os.environ, OPXY_CHECKS_CHILD=str(child)):
                (ok, _run, _skipped), out = self.suite('test_hang.py', timeout=20)
            self.assertLess(time.monotonic() - began, 90)
            self.assertFalse(ok)
            self.assertIn('test_hang.py: still running when the suite stopped after 20s', out)
            # The hung test's own program was ended with its process.
            self.assertTrue(child.exists(), 'the hung test did not start its program within the timeout')
            pid = int(child.read_text())
            for _ in range(50):
                if not running(pid):
                    break
                time.sleep(0.1)
            else:
                self.fail(f'process {pid} started by the hung test still runs')

    def test_a_process_that_never_exits_fails_its_module(self):
        (ok, _run, _skipped), out = self.suite('test_never_exits.py', timeout=10)
        self.assertFalse(ok)
        self.assertIn('test_never_exits.py: still running when the suite stopped after 10s', out)
