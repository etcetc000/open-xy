"""sdk.py test's per-folder results: --keep-going checks every folder and --report keeps the matrix
the catalog canary publishes."""
import contextlib
import io
import json
from pathlib import Path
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

    def run_main(self, *folders, keep_going=True):
        out = io.StringIO()
        argv = [f'--machine={folder}' for folder in folders] + ['--report', str(self.report)]
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(out):
            status = machine_test.main(argv + (['--keep-going'] if keep_going else []))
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


if __name__ == '__main__':
    unittest.main()
