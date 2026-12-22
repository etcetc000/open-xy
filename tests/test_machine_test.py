"""sdk.py test's per-folder results: --keep-going checks every folder and --report keeps the matrix
the catalog canary publishes."""
import contextlib
import io
import json
from pathlib import Path
import subprocess
import tempfile
from types import SimpleNamespace
import unittest
from unittest import mock

from tooling import machine_test


def checked(root, *_rest):
    if Path(root).name.startswith('bad'):
        raise ValueError('preview failed')
    return f'PASS: {Path(root).name}'


def loaded(folder):
    if Path(folder).name == 'unreadable':
        raise ValueError('machine.json: not JSON')
    return SimpleNamespace(id=Path(folder).name, root=Path(folder), kind='synth')


class KeepGoing(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.report = Path(temporary.name) / 'canary' / 'report.json'
        for patcher in (mock.patch.object(machine_test, 'machine_at', loaded),
                        mock.patch.object(machine_test, 'check_machine', checked)):
            patcher.start()
            self.addCleanup(patcher.stop)

    def run_main(self, *folders, keep_going=True, extra=()):
        out = io.StringIO()
        argv = [f'--machine={folder}' for folder in folders] + ['--report', str(self.report)]
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(out):
            status = machine_test.main(argv + list(extra) + (['--keep-going'] if keep_going else []))
        return status, out.getvalue(), json.loads(self.report.read_text(encoding='utf-8'))

    def test_every_folder_is_checked_and_reported(self):
        status, out, report = self.run_main('bad_one', 'good', 'unreadable')
        self.assertEqual(status, 1, out)
        self.assertEqual((report['passed'], report['failed']), (1, 2))
        results = {r['id']: r for r in report['results']}
        self.assertEqual(results['good']['status'], 'pass')
        self.assertEqual(results['bad_one']['error'], 'bad_one: preview failed')
        self.assertIn('machine.json: not JSON', results['unreadable']['error'])
        self.assertIn('FAIL: 2 of 3 folders failed', out)

    def test_without_keep_going_the_first_failure_ends_the_run(self):
        status, out, report = self.run_main('bad_one', 'good', keep_going=False)
        self.assertEqual(status, 1, out)
        self.assertEqual([r['id'] for r in report['results']], ['bad_one'])
        self.assertNotIn('PASS: good', out)

    def test_failed_fetch_is_reported_and_never_publishes_a_partial_collection(self):
        from tooling import catalog
        entries = [dict(id=name, kind='synth', path=name, repository='example', status='published',
                        commit='a' * 40, tag='v1') for name in ('missing', 'good')]

        def fetch(entry, *_args):
            if entry['id'] == 'missing':
                raise ValueError('pinned machine does not load')
            return loaded(entry['path'])

        out = io.StringIO()
        with mock.patch.object(catalog, 'load', return_value=entries), \
                mock.patch.object(catalog, 'load_extensions', return_value=[]), \
                mock.patch.object(catalog, 'fetch', fetch), mock.patch.object(catalog, 'prune') as prune, \
                mock.patch.object(catalog, 'write_collection') as write, \
                contextlib.redirect_stdout(out), contextlib.redirect_stderr(out):
            status = catalog.main(['test', '--keep-going', '--prune', '--report', str(self.report)])
        report = json.loads(self.report.read_text(encoding='utf-8'))
        self.assertEqual((status, report['passed'], report['failed']), (1, 1, 1), out.getvalue())
        self.assertEqual({r['id']: r['status'] for r in report['results']}, {'missing': 'fail', 'good': 'pass'})
        write.assert_not_called()
        prune.assert_not_called()

    def test_failed_firmware_does_not_leave_a_passing_report(self):
        with mock.patch.object(subprocess, 'run', side_effect=subprocess.CalledProcessError(1, 'compile')):
            status, _, report = self.run_main('good', extra=['--firmware'])
        self.assertEqual((status, report['status'], report['firmware']), (1, 'fail', 'fail'))
        self.assertEqual(report['passed'], 1)
        self.assertIn('compile', report['error'])
        with mock.patch.object(subprocess, 'run'):
            status, _, report = self.run_main('good', extra=['--firmware'])
        self.assertEqual((status, report['status'], report['firmware']), (0, 'pass', 'pass'))

    def test_firmware_memory_is_explicit_and_reported(self):
        with mock.patch.object(subprocess, 'run') as run:
            status, _, report = self.run_main('good', extra=['--firmware'])
            self.assertEqual((status, report['memory']), (0, 'standard'))
            self.assertNotIn('--memory', run.call_args.args[0])
            status, _, report = self.run_main('good', extra=['--firmware', '--memory', 'expanded'])
            self.assertEqual((status, report['memory']), (0, 'expanded'))
            command = run.call_args.args[0]
            self.assertEqual(command[command.index('--memory') + 1], 'expanded')
        with self.assertRaises(SystemExit):
            self.run_main('good', extra=['--memory', 'expanded'])

    def test_unreadable_extension_and_invalid_source_do_not_stop_the_run(self):
        def machine(folder):
            m = loaded(folder)
            if m.id == 'invalid':
                m.kind = 'player'
            return m
        with mock.patch.object(machine_test, 'machine_at', machine), \
                mock.patch.object(machine_test, 'check_sources', side_effect=ValueError('source boundary')), \
                mock.patch('tooling.extensions.extension_at', side_effect=ValueError('bad extension')):
            status, _, report = self.run_main('invalid', 'good', extra=['--extension=broken', '--firmware'])
        self.assertEqual((status, report['passed'], report['failed'], report['firmware']), (1, 1, 2, 'skipped'))
        self.assertEqual({r['id']: r['status'] for r in report['results']},
                         {'invalid': 'fail', 'broken': 'fail', 'good': 'pass'})


if __name__ == '__main__':
    unittest.main()
