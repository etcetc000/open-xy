"""--fail-fast and the suite's order: the first failing module stops the run and ends what runs; failures print as
they happen; last run's failures and the longest modules start first. Apart from test_checks so they run beside it."""
import io
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import time
import unittest
from unittest.mock import patch

import test_checks
from tooling import checks
from tooling.checks import parallel_suite, run_order, run_suite

ROOT = Path(__file__).resolve().parents[1]
MODULES = dict(test_checks.ParallelSuiteTests.MODULES)
MODULES.update({
    # Starts a program of its own and hangs: only the suite's stop ends both.
    'test_a_hang.py': MODULES['test_hang.py'],
    # Fails once the hanging module's program runs, so that module is still running when this one fails.
    'test_b_fails.py': 'import os, time, unittest\nclass T(unittest.TestCase):\n'
                       '    def test_a(self):\n'
                       '        path = os.environ["OPXY_CHECKS_CHILD"]\n'
                       '        for _ in range(600):\n'
                       '            if os.path.exists(path) and open(path).read():\n'
                       '                break\n'
                       '            time.sleep(0.1)\n'
                       '        self.fail("the failing check")\n',
    'test_c_pass.py': MODULES['test_pass.py'],
    'test_d_pass.py': MODULES['test_pass.py'],
    # Its helper starts a program and exits first: the program is an orphan, outside any live process tree.
    'test_a_orphans.py': 'import os, subprocess, sys, time, unittest\nclass T(unittest.TestCase):\n'
                         '    def test_a(self):\n'
                         '        subprocess.run([sys.executable, "-c", "import os, subprocess, sys; '
                         'p = subprocess.Popen([sys.executable, \'-c\', \'import time; time.sleep(120)\']); '
                         'f = open(os.environ[\'OPXY_CHECKS_CHILD\'], \'w\'); f.write(str(p.pid)); f.close()"], '
                         'check=True)\n'
                         '        time.sleep(120)\n',
    # Fails, then hangs as its process exits (its result already written): still running when the stop comes.
    'test_a_fails_slow_exit.py': 'import atexit, os, time, unittest\n'
                                 'def linger():\n'
                                 '    with open(os.environ["OPXY_CHECKS_CHILD"], "w") as f: f.write("exiting")\n'
                                 '    time.sleep(120)\n'
                                 'class T(unittest.TestCase):\n'
                                 '    def test_a(self):\n'
                                 '        atexit.register(linger)\n'
                                 '        self.fail("a failure found as it exits")\n',
    'test_ff_serial.py': 'import unittest\nclass T(unittest.TestCase):\n'
                         '    def test_a(self): self.fail("first")\n    def test_b(self): self.fail("second")\n',
})
# Each writes its name when its test runs: the order the suite started them in, one process at a time.
for letter in 'abcd':
    MODULES[f'test_{letter}_order.py'] = ('import os, unittest\nclass T(unittest.TestCase):\n    def test_a(self):\n'
                                          '        open(os.environ["OPXY_CHECKS_ORDER"], "a").write(__name__ + "\\n")\n')


def write(folder, names):
    for name in names:
        (Path(folder) / name).write_text(MODULES[name], encoding='utf-8')


def run(names, jobs=2, **options):
    """The suite's result and every line it printed, as (text, stream) in order."""
    with tempfile.TemporaryDirectory() as temp:
        write(temp, names)
        with patch('builtins.print') as printed:
            result = parallel_suite(temp, jobs, **options)
    lines = [(' '.join(str(a) for a in call.args), 'stderr' if call.kwargs.get('file') is sys.stderr else 'stdout')
             for call in printed.call_args_list]
    return result, lines


def summary_start(lines):
    """Where the suite's summary starts: the line break that ends its progress marks."""
    return max(at for at, line in enumerate(lines) if line == ('', 'stdout'))


def summary(lines):
    return lines[summary_start(lines) + 1:]


class FailFastTests(unittest.TestCase):
    def test_the_first_failure_stops_the_suite_and_ends_what_runs(self):
        with tempfile.TemporaryDirectory() as temp:
            child = Path(temp) / 'child'
            began = time.monotonic()
            with patch.dict(os.environ, OPXY_CHECKS_CHILD=str(child)):
                (ok, _run, _skipped), lines = run(['test_a_hang.py', 'test_b_fails.py', 'test_c_pass.py',
                                                   'test_d_pass.py'], fail_fast=True)
            self.assertLess(time.monotonic() - began, 60)  # not the hanging module's 120 s
            self.assertFalse(ok)
            out = '\n'.join(text for text, _stream in lines)
            # The failing module's whole report, printed as it failed, before the summary.
            report = [at for at, (text, stream) in enumerate(lines)
                      if stream == 'stderr' and text.startswith('\n=== test_b_fails.py ===') and 'the failing check' in text]
            self.assertTrue(report, out)
            self.assertLess(report[0], [at for at, (text, _s) in enumerate(lines) if text.startswith('Ran ')][0])
            tail = [text for text, _stream in summary(lines)][-6:]
            self.assertEqual(tail, ['Stopped at the first failure (--fail-fast): test_b_fails.py',
                                    'Finished: test_b_fails.py',
                                    'Failed: test_b_fails.py',
                                    'Ended unfinished: test_a_hang.py',
                                    'Not run: test_c_pass.py, test_d_pass.py',
                                    'FAILED: test_b_fails.py'])
            # The ended module is no failure of its own: no report of it.
            self.assertNotIn('=== test_a_hang.py ===', out)
            pid = int(child.read_text())
            for _ in range(100):
                if not test_checks.running(pid):
                    break
                time.sleep(0.1)
            else:
                self.fail(f'process {pid} started by the ended module still runs')

    def test_a_program_whose_parent_already_exited_is_ended_too(self):
        with tempfile.TemporaryDirectory() as temp:
            child = Path(temp) / 'child'
            with patch.dict(os.environ, OPXY_CHECKS_CHILD=str(child)):
                (ok, _run, _skipped), lines = run(['test_a_orphans.py', 'test_b_fails.py'], fail_fast=True)
            self.assertFalse(ok)
            self.assertIn('Ended unfinished: test_a_orphans.py', [text for text, _stream in lines])
            pid = int(child.read_text())
            for _ in range(100):
                if not test_checks.running(pid):
                    break
                time.sleep(0.1)
            else:
                self.fail(f'process {pid}, orphaned by the ended module, still runs')

    def test_a_failure_found_as_its_process_exits_stays_a_failure(self):
        with tempfile.TemporaryDirectory() as temp:
            with patch.dict(os.environ, OPXY_CHECKS_CHILD=str(Path(temp) / 'child')):
                (ok, _run, _skipped), lines = run(['test_a_fails_slow_exit.py', 'test_b_fails.py'], fail_fast=True)
        self.assertFalse(ok)
        texts = [text for text, _stream in lines]
        self.assertIn('Failed: test_a_fails_slow_exit.py, test_b_fails.py', texts)
        self.assertIn('Ended unfinished: none', texts)
        report = [text for text, stream in lines if stream == 'stderr' and '=== test_a_fails_slow_exit.py ===' in text]
        self.assertEqual(len(report), 1)
        self.assertIn('a failure found as it exits', report[0])

    def test_without_it_a_failure_stops_nothing_and_the_summary_is_unchanged(self):
        (ok, run_count, _skipped), lines = run(['test_fail.py', 'test_pass.py'])
        self.assertFalse(ok)
        self.assertEqual(run_count, 3)  # the passing module still ran
        # The report prints once, as the module fails; the summary's lines are as before.
        reports = [text for text, stream in lines if stream == 'stderr']
        self.assertEqual(len(reports), 1)
        self.assertLess(lines.index((reports[0], 'stderr')), summary_start(lines))
        self.assertTrue(reports[0].startswith('\n=== test_fail.py ===\n'))
        self.assertIn('the failing check', reports[0])
        end = summary(lines)
        self.assertEqual(len(end), 2, end)
        self.assertRegex(end[0][0],r'^Ran 3 tests in 2 modules in [0-9.]+s with 2 processes \(skipped=0\)\. '
                                    r'Slowest: test_\w+\.py \d+s, test_\w+\.py \d+s$')
        self.assertEqual(end[1], ('FAILED: test_fail.py', 'stdout'))

    def test_a_passing_fail_fast_run_prints_what_a_default_run_prints(self):
        shown = []
        for fail_fast in (False, True):
            (ok, _run, _skipped), lines = run(['test_pass.py', 'test_skip.py'], fail_fast=fail_fast)
            self.assertTrue(ok)
            # Modules taking the same time may be listed as slowest in either order: not compared.
            shown.append([re.sub(r'Slowest: .*', 'Slowest:', re.sub(r'[0-9.]+s', 'Ns', text)) for text, _stream in lines])
        self.assertEqual(shown[0], shown[1])

    def test_the_exit_code(self):
        with tempfile.TemporaryDirectory() as temp, patch.object(checks, 'TESTS', Path(temp)), \
                patch.object(checks, 'ORDER', Path(temp) / 'order.json'), patch('builtins.print'):
            write(temp, ['test_fail.py', 'test_pass.py'])
            self.assertEqual(run_suite(jobs=2, fail_fast=True), 1)
            (Path(temp) / 'test_fail.py').unlink()
            self.assertEqual(run_suite(jobs=2, fail_fast=True), 0)

    def test_one_process_stops_at_the_first_failing_test(self):
        with tempfile.TemporaryDirectory() as temp, patch.object(checks, 'TESTS', Path(temp)), \
                patch('sys.stderr', new_callable=io.StringIO) as error:
            write(temp, ['test_ff_serial.py'])
            self.assertEqual(run_suite(jobs=1, fail_fast=True), 1)
        self.assertIn('Ran 1 test', error.getvalue())

    def test_the_flag_reaches_the_suite_and_a_failing_run_records_no_pass(self):
        record = test_checks.FreshPackageTests.RECORD
        for fails in (True, False):
            with self.subTest(fails=fails), tempfile.TemporaryDirectory() as temp:
                saved = Path(temp) / 'native-suite.json'
                saved.write_text(json.dumps(dict(record, commit='d' * 40)), encoding='utf-8')
                commands = []

                def step(command, **_options):
                    commands.append([str(part) for part in command])
                    if fails and '_suite' in commands[-1]:
                        raise subprocess.CalledProcessError(1, command)

                with patch.object(checks, 'RECORD', saved), \
                        patch('tooling.checks.resolve_toolchain', return_value=(Path('t'), Path('c'))), \
                        patch('tooling.checks.fixture_environment', return_value=({}, True)), \
                        patch('tooling.checks.require_release_host'), patch('builtins.print'), \
                        patch('tooling.checks.suite_record', return_value=record), \
                        patch('tooling.checks.subprocess.run', side_effect=step):
                    status = checks.main(['--native-package', 'p', '--stock-os', 's', '--stock-content', 'c',
                                          '--toolchain', 't', '--compiler', 'c', '--fail-fast'], fresh_package=True)
                suite = [c for c in commands if '_suite' in c]
                self.assertEqual(test_checks.whole_suite(suite[0]),
                                 ['_suite', '--require-all', '--fail-fast', '--reuse'])
                if fails:
                    self.assertEqual(status, 1)
                    self.assertFalse(saved.exists())  # neither a pass nor the earlier one stands
                else:  # a fail-fast run that passes ran every module
                    self.assertEqual(status, 0)
                    self.assertEqual(json.loads(saved.read_text(encoding='utf-8')), record)

    def test_the_kit_and_the_release_pass_it_on(self):
        _status, main = test_checks.KitCheckTests.kit(self, 0, extra=['--fail-fast'])
        self.assertEqual(main.call_args.args[0][-3:], ['--host-cxx', 'cxx', '--fail-fast'])
        _status, main = test_checks.KitCheckTests.kit(self, 0)
        self.assertNotIn('--fail-fast', main.call_args.args[0])
        from tooling import browser_kit
        with patch('sys.stderr'), self.assertRaises(SystemExit) as refused:  # a personal kit runs no checks
            browser_kit.main(['--stock-os', 's', '--out', 'o', '--personal', '--fail-fast'])
        self.assertEqual(refused.exception.code, 2)
        from tooling import release
        with tempfile.TemporaryDirectory() as temp:
            for extra in ([], ['--fail-fast']):
                with patch.object(release, 'outside_checkouts', return_value=True), \
                        patch.object(release, 'run') as step, patch('builtins.print'):
                    self.assertEqual(release.main(['--stock-os', 'os.ldr', '--stock-content', 'content',
                                                   '--out', str(Path(temp) / f'out{len(extra)}'), *extra]), 0)
                steps = [[str(part) for part in call.args[0]] for call in step.call_args_list]
                (kit,) = [command for command in steps if command[1:3] == ['sdk.py', 'kit']]
                self.assertEqual('--fail-fast' in kit, bool(extra))


class OrderTests(unittest.TestCase):
    def test_last_failures_then_unrecorded_then_longest_first(self):
        names = ['test_a.py', 'test_b.py', 'test_c.py', 'test_d.py', 'test_e.py']
        self.assertEqual(run_order(names, {}), names)
        recorded = {'test_a.py': dict(seconds=2.0, failed=False), 'test_b.py': dict(seconds=1.0, failed=True),
                    'test_c.py': dict(seconds=40.0, failed=False), 'test_e.py': dict(seconds=9.0, failed=True)}
        self.assertEqual(run_order(names, recorded), ['test_e.py', 'test_b.py', 'test_d.py', 'test_c.py', 'test_a.py'])

    def test_the_suite_starts_modules_in_the_recorded_order_and_records_this_run(self):
        names = [f'test_{letter}_order.py' for letter in 'abcd']
        with tempfile.TemporaryDirectory() as temp:
            order, started = Path(temp) / 'order.json', Path(temp) / 'started'
            order.write_text(json.dumps({
                'native': {'test_a_order.py': {'seconds': 1.0, 'failed': True}},
                'public': {'test_b_order.py': {'seconds': 30.0, 'failed': False},
                           'test_c_order.py': {'seconds': 5.0, 'failed': False},
                           'test_d_order.py': {'seconds': 1.0, 'failed': True},
                           'test_gone.py': {'seconds': 99.0, 'failed': True}}}), encoding='utf-8')
            with patch.dict(os.environ, OPXY_CHECKS_ORDER=str(started)):
                (ok, _run, _skipped), _lines = run(names, jobs=1, order=(order, 'public'))
            self.assertTrue(ok)
            self.assertEqual(started.read_text().split(), ['test_d_order', 'test_a_order', 'test_b_order',
                                                           'test_c_order'])
            saved = json.loads(order.read_text(encoding='utf-8'))
        self.assertEqual(saved['native'], {'test_a_order.py': {'seconds': 1.0, 'failed': True}})  # another kind's
        self.assertEqual(sorted(saved['public']), names)  # a module no longer there is dropped
        self.assertFalse(any(m['failed'] for m in saved['public'].values()))

    def test_a_fail_fast_run_records_its_failure_and_keeps_what_it_cut(self):
        with tempfile.TemporaryDirectory() as temp:
            order, child = Path(temp) / 'order.json', Path(temp) / 'child'
            order.write_text(json.dumps({'public': {'test_c_pass.py': {'seconds': 7.0, 'failed': False}}}),
                             encoding='utf-8')
            with patch.dict(os.environ, OPXY_CHECKS_CHILD=str(child)):
                (ok, _run, _skipped), _lines = run(['test_a_hang.py', 'test_b_fails.py', 'test_c_pass.py'],
                                                   fail_fast=True, order=(order, 'public'))
            self.assertFalse(ok)
            saved = json.loads(order.read_text(encoding='utf-8'))['public']
        self.assertTrue(saved['test_b_fails.py']['failed'])
        self.assertNotIn('test_a_hang.py', saved)  # ended unfinished: its time says nothing
        self.assertEqual(saved['test_c_pass.py'], {'seconds': 7.0, 'failed': False})  # not run: kept

    def test_a_corrupt_record_orders_nothing_and_is_rewritten(self):
        names = [f'test_{letter}_order.py' for letter in 'abcd']
        corrupt = [b'', b'not json', b'null', b'[]', b'7', b'\xff\xfe', b'{"public": []}', b'{"public": 7}',
                   b'{"public": {"test_b_order.py": 3}}', b'{"public": {"test_b_order.py": {"seconds": "x"}}}',
                   b'{"public": {"test_b_order.py": {"seconds": 3}}}']
        with tempfile.TemporaryDirectory() as temp:
            write(temp, names)
            order = Path(temp) / 'order.json'
            for content in corrupt:
                with self.subTest(content=content):
                    order.write_bytes(content)
                    self.assertEqual(checks.read_order((order, 'public')), {})
                    self.assertEqual(run_order(names, checks.read_order((order, 'public'))), names)
                    finished = [dict(name=name, ok=True, seconds=1.0) for name in names]
                    checks.save_order((order, 'public'), temp, finished)
                    self.assertEqual(sorted(checks.read_order((order, 'public'))), names)

    def test_no_record_keeps_name_order(self):
        with tempfile.TemporaryDirectory() as temp:
            started = Path(temp) / 'started'
            with patch.dict(os.environ, OPXY_CHECKS_ORDER=str(started)):
                run([f'test_{letter}_order.py' for letter in 'abcd'], jobs=1, order=(Path(temp) / 'none.json', 'public'))
            self.assertEqual(started.read_text().split(), [f'test_{letter}_order' for letter in 'abcd'])


if __name__ == '__main__':
    unittest.main()
