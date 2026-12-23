"""Only compare like-for-like, complete CPU profiles. Always report absolute deadline misses."""
from unittest import TestCase
from unittest.mock import patch

from tooling.cpu_compare import capture_rows, compare


def batch(mean, peak, phase=1, workloads='a'):
    case = dict(index=1, placement='first-fit', code={'test': {'entry_phase': phase, 'where': 'L2'}},
                name='test', label='mix', mean=mean, peak=peak)
    return workloads, [[case]]


class Comparisons(TestCase):
    def test_medians_maximum_and_placement(self):
        baseline = batch(3, 5)
        candidate = batch(4, 6, 2)
        candidate[1].extend(batch(3, 5)[1] + batch(10, 11)[1])
        result, = compare(baseline, candidate, 0.5, 3)
        self.assertTrue(result['placement_changed'])
        self.assertEqual(result['mean'], [3, 4])
        self.assertEqual(result['peak'], [5, 11])
        self.assertEqual(result['review'], ['mean', 'peak'])
        self.assertEqual(compare(baseline, batch(3, 100), 0, 200)[0]['review'], ['over-budget'])

    def test_identity_and_completeness(self):
        with self.assertRaisesRegex(ValueError, 'Different CPU'):
            compare(batch(1, 2), batch(1, 2, workloads='b'), 0, 0)
        with self.assertRaises(ValueError):
            compare(batch(1, 2), batch(1, 2), float('nan'), 0)
        for changes in (dict(package='another'), dict(complete=False), dict(errors=['lost']),
                        dict(expected_cases=['different'])):
            capture = dict(package='a', expected_cases=[], complete=True, errors=[])
            with self.assertRaisesRegex(ValueError, 'Incomplete'):
                capture_rows({**capture, **changes}, 'a', [])

    def test_residency_and_clipping(self):
        case = dict(kind='mix', source='sdk', metric=0, mix=[], name='test')
        capture = dict(package='a', expected_cases=[case], complete=True, errors=[])
        metric = dict(maximum_clipped=False, encoded_average=4, average_budget_percent=1, maximum_budget_percent=2)
        row = dict(machine=case, metrics=[metric], insufficient_voice_activity=False)
        group = dict(measured=True, fallbacks=0, members=['test'], code={'test': {'where': 'external'}})
        with patch('tooling.cpu_compare.decode', return_value=[row]), \
                patch('tooling.cpu_compare.mix_results', return_value=[group]):
            with self.assertRaisesRegex(ValueError, 'L2'):
                capture_rows(capture, 'a', [case])
            metric['maximum_clipped'] = True
            with self.assertRaisesRegex(ValueError, 'Clipped'):
                capture_rows(capture, 'a', [case])

    def test_adaptive_winners_must_match(self):
        before, after = batch(35, 40), batch(42, 50)
        for run, winner in [(before, (0, 127)), (after, (1, 64))]:
            run[1][0][0]['selected'] = dict(voices=[winner], ambiguous=False)
        row, = compare(before, after, 0, 0)
        self.assertFalse(row['comparable'])
        self.assertIsNone(row['mean'])
        self.assertEqual(row['review'], [])
        after[1][0][0]['peak'] = 101
        self.assertEqual(compare(before, after, 0, 0)[0]['review'], ['over-budget'])

    def test_fixed_cases_are_ordered_and_scoped(self):
        from types import SimpleNamespace
        from tooling.benchmark import drum_cases, drum_probes
        kit = SimpleNamespace(id='demo', kind='drum', definition={'resources': dict(modelCount=2, voiceCapacity=16)})
        base = drum_cases(kit)
        with drum_probes(['demo:1:64'], [kit], True):
            rows = drum_cases(kit)
            self.assertEqual(rows[:-2], base)
            self.assertEqual([(r['model'], r['level'], r['voices'], r['filtered']) for r in rows[-2:]],
                             [(1, 64, 16, False), (1, 64, 16, True)])
        self.assertEqual(drum_cases(kit), base)
        for bad in (['demo:2:64'], ['demo:1:65'], ['other:1:0'], ['demo:1:0'] * 2):
            with self.assertRaises(ValueError), drum_probes(bad, [kit], True):
                self.fail()
