"""Links with their on-chip loader analysis side by side (native.in_folders): each job a process in its own copy of
the folder, results and the first failure in item order, the same at any job count, and a kit trace told what the
jobs read."""
import functools
import os
from pathlib import Path
import tempfile
import time
import unittest
from unittest import mock

from tooling import kit_reuse, native


def work(base, folder, index, item):
    # Every link writes the same records file: in a shared folder two would meet.
    records = folder / 'records.o'
    records.write_text(str(item), encoding='utf-8')
    time.sleep(0.01 * (5 - item % 5))
    assert records.read_text(encoding='utf-8') == str(item)
    assert (folder / 'unit.o').read_bytes() == b'object'
    (base / 'input.txt').read_text(encoding='utf-8')
    return item * item, folder.name, os.getpid()


def slow(folder, index, item):
    (folder.parent / f'pid-{os.getpid()}').write_text('', encoding='utf-8')
    time.sleep(60)
    return item


def failing(folder, index, item):
    if item in (7, 4):
        raise ValueError(f'item {item} failed')
    return item


def alive(pid):
    import subprocess
    if os.name == 'nt':
        out = subprocess.run(['tasklist', '/FI', f'PID eq {pid}', '/NH'], capture_output=True, text=True).stdout
        return str(pid) in out
    try:
        os.kill(pid, 0)
        return True
    except OSError:
        return False


class InFolders(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.base = Path(temporary.name).resolve()
        self.folder = self.base / 'analysis'
        self.folder.mkdir()
        (self.folder / 'unit.o').write_bytes(b'object')
        (self.base / 'input.txt').write_text('read by a job', encoding='utf-8')

    def test_results_come_in_item_order_at_any_job_count(self):
        for jobs in (1, 3):
            with self.subTest(jobs=jobs):
                found = native.in_folders(self.folder, range(8), functools.partial(work, self.base), jobs)
                self.assertEqual([r[0] for r in found], [i * i for i in range(8)])
                self.assertEqual(len({r[1] for r in found}), jobs)
                self.assertEqual(len({r[2] for r in found}) > 1, jobs > 1)  # processes, not threads
        self.assertEqual(sorted(p.name for p in self.base.iterdir()), ['analysis', 'input.txt'])

    def test_the_first_failure_in_item_order_is_raised(self):
        for jobs in (1, 2, 4):
            with self.subTest(jobs=jobs), self.assertRaisesRegex(ValueError, 'item 4 failed'):
                native.in_folders(self.folder, range(10), failing, jobs)

    def test_a_kit_trace_sees_what_the_jobs_read_and_refuses_nothing(self):
        trace = kit_reuse.Trace(self.base / 'out', [self.base]).start()
        try:
            with mock.patch.object(kit_reuse, '_active', trace):
                native.in_folders(self.folder, range(4), functools.partial(work, self.base), 2)
        finally:
            trace.stopped = True
        self.assertEqual(trace.refusals, set())
        self.assertIn(os.path.normcase(str(self.base / 'input.txt')), {os.path.normcase(str(p)) for p in trace.files})

    def test_an_interruption_stops_every_job_at_once(self):
        import _thread
        import threading
        def interrupt():  # once both jobs are running their first item, or after a minute
            deadline = time.monotonic() + 60
            while len(list(self.base.glob('pid-*'))) < 2 and time.monotonic() < deadline:
                time.sleep(0.2)
            _thread.interrupt_main()
        timer = threading.Thread(target=interrupt, daemon=True)
        timer.start()
        started = time.monotonic()
        with self.assertRaises(KeyboardInterrupt):
            native.in_folders(self.folder, range(4), slow, 2)
        self.assertLess(time.monotonic() - started, 75)
        pids = [int(p.name[4:]) for p in self.base.glob('pid-*')]
        self.assertTrue(pids)
        time.sleep(2)
        for pid in pids:
            self.assertFalse(alive(pid), pid)

    def test_the_job_count_can_be_set(self):
        with mock.patch.dict(os.environ, {'OPXY_LINK_JOBS': '2'}):
            self.assertEqual(native.link_jobs(), 2)
        for value in ('many', '0', '17'):
            with mock.patch.dict(os.environ, {'OPXY_LINK_JOBS': value}), self.assertRaisesRegex(ValueError, 'OPXY_LINK_JOBS'):
                native.link_jobs()


if __name__ == '__main__':
    unittest.main()
