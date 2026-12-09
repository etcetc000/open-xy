"""Builds run units side by side (native.in_parallel) with the same results and failures as one at a time."""
import os
import threading
import time
import unittest
from unittest import mock

from tooling import native
from tooling.formats import require


class InParallel(unittest.TestCase):
    def test_each_group_runs_in_order_and_groups_run_side_by_side(self):
        seen, lock, running, most = [], threading.Lock(), [0], [0]

        def work(item):
            with lock:
                running[0] += 1
                most[0] = max(most[0], running[0])
            time.sleep(0.02)
            with lock:
                seen.append(item)
                running[0] -= 1

        groups = [[('a', i) for i in range(3)], [('b', i) for i in range(3)], [('c', 0)], []]
        native.in_parallel(groups, work, jobs=3)
        self.assertEqual(sorted(seen), sorted(item for g in groups for item in g))
        for name in 'abc':
            self.assertEqual([i for n, i in seen if n == name], sorted(i for n, i in seen if n == name))
        self.assertGreater(most[0], 1)

    def test_the_first_failure_in_group_order_is_raised_whatever_finishes_first(self):
        def work(item):
            if item == 'late':
                time.sleep(0.05)
                require(False, 'late failed')
            if item == 'early':
                require(False, 'early failed')

        with self.assertRaisesRegex(ValueError, 'late failed'):
            native.in_parallel([['late'], ['early'], ['fine']], work, jobs=3)

    def test_a_group_stops_at_its_failure(self):
        seen = []

        def work(item):
            seen.append(item)
            require(item != 1, 'one failed')

        with self.assertRaisesRegex(ValueError, 'one failed'):
            native.in_parallel([[0, 1, 2]], work, jobs=4)
        self.assertEqual(seen, [0, 1])

    def test_jobs_come_from_the_environment_or_the_processor_count(self):
        with mock.patch.dict(os.environ, {'OPXY_BUILD_JOBS': '3'}):
            self.assertEqual(native.build_jobs(), 3)
        for bad in ('0', 'x', '-1'):
            with mock.patch.dict(os.environ, {'OPXY_BUILD_JOBS': bad}), self.assertRaises(ValueError):
                native.build_jobs()
        with mock.patch.dict(os.environ, {}, clear=True), mock.patch.object(os, 'cpu_count', return_value=32):
            self.assertEqual(native.build_jobs(), 8)
        with mock.patch.dict(os.environ, {}, clear=True), mock.patch.object(os, 'cpu_count', return_value=None):
            self.assertEqual(native.build_jobs(), 1)


if __name__ == '__main__':
    unittest.main()
