"""Links with their on-chip loader analysis side by side (native.in_folders): each job in its own copy of the folder,
results and the first failure in item order, the same at any job count."""
import os
from pathlib import Path
import tempfile
import threading
import time
import unittest
from unittest import mock

from tooling import native


class InFolders(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.folder = Path(temporary.name) / 'analysis'
        self.folder.mkdir()
        (self.folder / 'unit.o').write_bytes(b'object')

    def work(self, folder, index, item):
        # Every link writes the same records file: in a shared folder two would meet.
        records = folder / 'records.o'
        records.write_text(str(item), encoding='utf-8')
        time.sleep(0.01 * (5 - item % 5))
        self.assertEqual(records.read_text(encoding='utf-8'), str(item))
        self.assertEqual((folder / 'unit.o').read_bytes(), b'object')
        return item * item, folder.name

    def test_results_come_in_item_order_at_any_job_count(self):
        for jobs in (1, 3, 8):
            with self.subTest(jobs=jobs):
                found = native.in_folders(self.folder, range(10), self.work, jobs)
                self.assertEqual([r[0] for r in found], [i * i for i in range(10)])
                self.assertEqual(len({r[1] for r in found}), min(jobs, 10))
        # The copies are gone (one job works in the folder itself, as a build without jobs did).
        self.assertEqual(sorted(p.name for p in self.folder.parent.iterdir()), ['analysis'])

    def test_the_first_failure_in_item_order_is_raised(self):
        def work(folder, index, item):
            if item in (7, 4):
                raise ValueError(f'item {item} failed')
            return item
        for jobs in (1, 2, 4):
            with self.subTest(jobs=jobs), self.assertRaisesRegex(ValueError, 'item 4 failed'):
                native.in_folders(self.folder, range(10), work, jobs)

    def test_the_job_count_can_be_set(self):
        with mock.patch.dict(os.environ, {'OPXY_LINK_JOBS': '2'}):
            self.assertEqual(native.link_jobs(), 2)
        with mock.patch.dict(os.environ, {'OPXY_LINK_JOBS': 'many'}), self.assertRaisesRegex(ValueError, 'OPXY_LINK_JOBS'):
            native.link_jobs()


if __name__ == '__main__':
    unittest.main()
