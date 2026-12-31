"""The CPU estimate sdk.py test prints: its control sweep, its benchmarks and its advice."""
from contextlib import redirect_stdout
import io
import json
from pathlib import Path
import re
import tempfile
import unittest
from unittest import mock

from tooling import cpu, custom_preview, machine_test
from tooling.machines import machine_at
from machine_fixtures import fixture
from test_sample_services import HOST_CXX


class Sweep(unittest.TestCase):
    def test_lists_take_each_option_and_ranges_nine_positions(self):
        options = cpu.sweep({'mapping': {'kind': 'enum', 'labels': ['a', 'b', 'c', 'd']}})
        self.assertEqual(len(options), 4)
        self.assertTrue(all(0 < v < 0x7fffffff for v in options) and options == sorted(options))
        positions = cpu.sweep({'mapping': {'kind': 'linear', 'minimum': 0, 'maximum': 1}})
        self.assertEqual((len(positions), positions[0], positions[-1]), (9, 0, 0x7fffffff))


class Advice(unittest.TestCase):
    def test_an_estimate_that_cannot_run_is_reported_not_failed(self):
        with mock.patch.object(cpu, 'block_cost', side_effect=ValueError('probesynth: the CPU estimate does not compile:\nerror')):
            line = cpu.summary(fixture('probesynth'), 'c++', '.')
        self.assertTrue(line.startswith('CPU: not estimated (probesynth: the CPU estimate does not compile:)'), line)

    def test_limits_frame_the_estimate(self):
        m = fixture('probesynth')
        for cost, ending in ((5000, '(docs/api.md#cpu)'), (20000, 'make it lighter where you can'),
                             (30000, 'may drop audio')):
            with self.subTest(cost=cost), \
                 mock.patch.object(cpu, 'block_cost', return_value=cost * 10.0), \
                 mock.patch.object(cpu, 'reference_cost', return_value=cpu.REFERENCE_INSTRUCTIONS * 10.0):
                line = cpu.summary(m, 'c++', '.')
            self.assertIn(f'about {cost:,} Blackfin instructions per voice block', line)
            self.assertIn(ending, line)


# Each start consumes one strike. The eight-control sound check must also
# restart the voice: that version of the probe is silent until the second note.
STRIKE = '''#include "core.h"
#include <cstdlib>
namespace strike {
static unsigned starts;
inline void initialize(Voice& v, Shared&, opxy::u32) { starts = 0; v.phase = 0; }
inline void note(Voice& v, Shared&, opxy::u32 velocity) {
    if (!@EXPECTED@ || v.phase) std::exit(1);
    v.phase = velocity;
}
inline void start(Voice& v, Shared&, opxy::u32) {
    if (v.phase != @EXPECTED@) std::exit(2);
    v.phase = 0;
    ++starts;
}
inline void render(Voice&, Shared&, opxy::u32, opxy::Output output, opxy::Parameters, opxy::Pitch) {
    for (unsigned i = 0; i < opxy::block_frames; ++i) output[i] = starts >= @STARTS@ ? 65536 : 0;
}
}
'''


@unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
class Benchmarks(unittest.TestCase):
    def test_sound_checks_and_cpu_runs_strike_before_each_start(self):
        # In v1 the same function is an unrelated helper and must never run.
        for schema, expected in ((1, 0), (2, 127)):
            for controls, starts in ((4, 1), (8, 2)):
                with self.subTest(schema=schema, controls=controls), tempfile.TemporaryDirectory() as scratch:
                    root = Path(scratch) / 'machine'
                    with redirect_stdout(io.StringIO()):
                        custom_preview.scaffold(root, 'strike', 'Strike', controls=controls, schema=schema)
                    if schema == 2:
                        record = root / 'machine.json'
                        record.write_text(json.dumps(dict(json.loads(record.read_text()), experimental=['synthVelocity'])))
                    m = machine_at(root)
                    engine = STRIKE.replace('@EXPECTED@', str(expected)).replace('@STARTS@', str(starts))
                    (root / 'engine.cpp').write_text(engine, encoding='utf-8')
                    self.assertEqual(machine_test.host_tests(m, HOST_CXX, Path(scratch)), 1)
                    self.assertGreater(cpu.block_cost(m, HOST_CXX, scratch), 0)

    def test_synth_and_effect_benchmarks_build_and_run(self):
        with tempfile.TemporaryDirectory() as scratch:
            cpu._reference.clear()
            self.assertGreater(cpu.reference_cost(HOST_CXX, scratch), 0)
            # probesources also compiles its extra translation unit and include folder.
            for name in ('probesynth', 'probesources', 'probefx'):
                with self.subTest(machine=name):
                    line = cpu.summary(fixture(name), HOST_CXX, scratch)
                    self.assertRegex(line, r'about [\d,]+ Blackfin instructions per (voice|effect) block')
            self.assertIsNone(cpu.block_cost(fixture('probesample'), HOST_CXX, scratch))


if __name__ == '__main__':
    unittest.main()
