"""Diagnostic collection generation, ABI forwarding and strict report attribution."""
from tooling import platform_files
from dataclasses import replace
import json
from pathlib import Path
from unittest.mock import patch
import struct
import tempfile
import unittest

from tooling import records
from tooling.benchmark import cases, decode
from machine_fixtures import fixture
from tooling.language import PORTABLE_STD


def generate(folder, machines, sweep=False):
    """The machines' records (tooling/records.py), which carry their diagnostic runs."""
    path = Path(folder) / 'records.cpp'
    path.write_text(''.join(records.render(m, sweep) for m in machines), encoding='utf-8')
    return path


def rows(source, name):
    """The rows of a record's table `name` (benchmark_runs, benchmark_settings)."""
    body = source.split(f' {name}[] = {{\n', 1)[1].split('\n};', 1)[0]
    return [line.strip() for line in body.splitlines() if line.strip()]
from tooling.pipeline import config
from tooling.firmware import decode_branch


class Benchmark(unittest.TestCase):
    def test_wire_codec_matches_retrieved_device_requests(self):
        from tools import benchmark as transport
        transport.selftest()
        self.assertEqual(transport.frame(0x21, 5, 0).hex(), 'f000207621660002210205020c00f7')
        self.assertEqual(transport.frame(0x21, 9, 1).hex(), 'f000207621660004210109027300f7')
        self.assertEqual(transport.frame(0x21, 0xc8, 2).hex(), 'f000207621660804210248024900f7')

    def test_arbitrary_names_and_all_machine_kinds(self):
        synth = replace(fixture('probesynth'), id='unfamiliar', identity=dict(engine=46, page=91))
        selected = [fixture('probefx'), synth, fixture('probesample')]
        # By kind, then ID, as the records list them (machines.record_order).
        self.assertEqual([c['kind'] for c in cases(selected)[9:]], ['synth', 'sample', 'effect'])
        self.assertEqual([c['metric'] for c in cases(selected)[9:]], [5, 3, 7])
        self.assertEqual(cases(selected)[9]['name'], 'unfamiliar')
        with tempfile.TemporaryDirectory() as folder:
            source = generate(folder, selected).read_text(encoding='utf-8')
            self.assertIn('unfamiliar_ready', source)
            self.assertNotIn('probesynth', source)
            self.assertIn('probefx_benchmark', source)
            self.assertIn('probesample_benchmark', source)

    def test_a_drum_kit_runs_each_model_and_level_then_the_whole_kit(self):
        from tooling.benchmark import case_label, drum_cases
        base = fixture('probesynth')
        definition = dict(base.definition, resources=dict(base.definition['resources'], modelCount=3, voiceCapacity=8))
        drum = replace(base, kind='drum', id='probedrum', definition=definition)
        own = cases([drum, fixture('probefx')])[9:]
        runs = [c['drum']['run'] for c in own if c['name'] == 'probedrum']
        self.assertEqual(runs, ['kit'] + ['voice'] * 9 + ['choke', 'ceiling', 'filter'])
        self.assertEqual(own[-1]['name'], 'probefx')
        self.assertEqual({(c['drum']['model'], c['drum']['level']) for c in own if c.get('drum', {}).get('run') == 'voice'},
                         {(m, l) for m in range(3) for l in (0, 64, 127)})
        self.assertEqual(all(c['benchmark'] == 'opxy-drum-callback-v3' for c in own[:-1]), True)
        self.assertEqual(case_label(own[1]), 'model 0 at 64')
        self.assertEqual(case_label(own[-2]), 'the heaviest model, 8 voices, M3 on (ladder)')
        # A synth beside a kit keeps its sweep, in its own record; a kit sweeps nothing.
        with tempfile.TemporaryDirectory() as folder:
            self.assertIn('benchmark_settings, ', generate(folder, [fixture('probesynth')], sweep=True).read_text(encoding='utf-8'))
            self.assertNotIn('benchmark_settings', generate(folder, [drum], sweep=True).read_text(encoding='utf-8'))
        with tempfile.TemporaryDirectory() as folder:
            source = generate(folder, [drum]).read_text(encoding='utf-8')
        for run in range(len(drum_cases(drum))):
            self.assertIn(f'probedrum_ready, nullptr, 3, {drum.prefix}_benchmark, {run}}}', source.replace('probesynth_ready', 'probedrum_ready'))

    def test_a_sweep_runs_each_synth_control_through_its_positions_after_the_standard_run(self):
        from tooling.benchmark import SWEEP, sweep_settings
        from tooling.cpu import sweep
        synth, effect = fixture('probesynth'), fixture('probefx')
        parameters = synth.definition['parameters']
        settings = sweep_settings(synth)
        self.assertEqual(len(settings), sum(len(sweep(p)) for p in parameters))
        defaults = [round(p['default'] * 0x7fffffff) for p in parameters] + [0] * (8 - len(parameters))
        for control, label, value, _option in settings:
            self.assertEqual(label, parameters[control]['label'])
            self.assertIn(value, sweep(parameters[control]))
        plain, swept = cases([effect, synth]), cases([effect, synth], sweep=True)
        # The synth's standard run (its record comes first), its sweep, then the effect's run.
        self.assertEqual(swept[:10] + swept[-1:], plain)
        extra = swept[10:-1]
        # Each swept setting, then every control at its heaviest position.
        self.assertEqual([c['benchmark'] for c in extra], [SWEEP] * (len(settings) + 1))
        self.assertEqual([(c['setting']['control'], c['setting']['value']) for c in extra[:-1]],
                         [(control, value) for control, _label, value, _option in settings])
        self.assertTrue(extra[-1]['combined'] and 'setting' not in extra[-1])
        with tempfile.TemporaryDirectory() as folder:
            # The synth's record: a row per setting with its control and value, and its
            # controls' defaults; the effect sweeps nothing.
            source = generate(folder, [synth], sweep=True).read_text(encoding='utf-8')
            self.assertEqual(rows(source, 'benchmark_settings'), ['{%d, %d},' % (c, v) for c, _l, v, _o in settings])
            self.assertIn('benchmark_defaults[8] = {%s};' % ', '.join(map(str, defaults)), source)
            self.assertIn(f'benchmark_runs, 1, benchmark_settings, {len(settings)}, benchmark_defaults\n', source)
            self.assertNotIn('benchmark_settings', generate(folder, [effect], sweep=True).read_text(encoding='utf-8'))
            self.assertNotIn('benchmark_settings', generate(folder, [synth]).read_text(encoding='utf-8'))
        runtime = (Path(__file__).resolve().parents[1] / 'sdk/platform/opxy-1.2.1/benchmark/Benchmark.cpp').read_text(encoding='utf-8')
        self.assertIn('sdk_benchmark_parameters = controls;', runtime)

    def test_a_synth_with_a_track_stage_runs_its_stage_after_its_voice_runs(self):
        from tooling.benchmark import STAGE, STAGE_METRIC, case_label
        stage, synth = fixture('probestage'), fixture('probesynth')
        for sweep in (False, True):
            own = [c for c in cases([synth, stage], sweep=sweep) if c['name'] == 'probestage']
            self.assertEqual(own[-1], dict(own[0], benchmark=STAGE, metric=STAGE_METRIC, stage=True))
            self.assertEqual(case_label(own[-1]), 'track stage')
            self.assertFalse(any(c.get('stage') for c in own[:-1]))
            # A synth without a stage runs as before.
            self.assertEqual([c for c in cases([synth, stage], sweep=sweep) if c['name'] == 'probesynth'],
                             cases([synth], sweep=sweep)[9:])
        with tempfile.TemporaryDirectory() as folder:
            source = generate(folder, [synth, stage], sweep=True).read_text(encoding='utf-8')
            plain = generate(folder, [synth], sweep=True).read_text(encoding='utf-8')
        self.assertIn('    {"probestage", probestage_engine_id, probestage_ready, probestage_stage_benchmark, 7, nullptr, 0},',
                      source)
        self.assertIn('probestage_stage_benchmark() __asm__("probestage_stage_benchmark");', source)
        self.assertNotIn('stage_benchmark', plain)
        # A stage synth's record runs its voice, then its stage; its sweep follows the first.
        with tempfile.TemporaryDirectory() as folder:
            source = generate(folder, [stage], sweep=True).read_text(encoding='utf-8')
        runs = rows(source, 'benchmark_runs')
        self.assertEqual([row.split(',')[0] for row in runs], ['{"probestage"', '{"probestage"'])
        self.assertIn('stage_benchmark', runs[1])
        self.assertIn('benchmark_runs, 2, benchmark_settings, ', source)

    def test_the_readout_adds_a_synths_stage_once_and_never_as_a_voice(self):
        from tools.benchmark import readout
        stage, synth = fixture('probestage'), fixture('probesynth')
        expected = cases([synth, stage])
        def frame(average, peak):
            return dict(command=0x94, route=0x12, payload_hex=(struct.pack('>HHH', peak, average, 1451) * 20).hex())
        frames = [frame(1000, 2000) for _ in expected]
        at = next(i for i, c in enumerate(expected) if c.get('stage'))
        frames[at] = frame(6000, 9000)     # the stage run: heavier than any voice run alone
        lines = readout(decode(dict(complete=True, errors=[], frames=frames), expected))
        text = '\n'.join(lines)
        self.assertIn('| probestage | track stage callback | track stage | 9.155% | 13.733% |', text)
        # The voice's heaviest and worst, each with the stage once; the synth without one alone.
        self.assertIn('- probestage: heaviest 10.681% at midpoint (stock) with its track stage in this run.', text)
        self.assertIn('- probestage: worst observed block 16.785% at midpoint (stock) with its track stage in this run.', text)
        self.assertIn('- probesynth: heaviest 1.526% at midpoint (stock) in this run.', text)
        self.assertNotIn('at track stage', text)
        # A clipped part makes the sum a lower bound.
        frames[at] = frame(6000, 65535)
        text = '\n'.join(readout(decode(dict(complete=True, errors=[], frames=frames), expected)))
        self.assertIn('- probestage: worst observed block >=103.052% (clipped; exact peak unavailable)', text)
        # A silent stage run is named, and left out of the figures.
        frames[at] = frame(0, 0)
        text = '\n'.join(readout(decode(dict(complete=True, errors=[], frames=frames), expected)))
        self.assertIn('- probestage: its track stage run failed or was silent', text)
        self.assertIn('- probestage: heaviest 1.526% at midpoint (stock) in this run.', text)

    def test_preload_reports_split_and_whole_synths_only(self):
        machines = [replace(fixture(name), loadable=i + 1) for i, name in enumerate(
            ('probefx', 'probestage', 'probesample', 'probesynth'))]
        runs = cases(machines, preload=True)[9:]
        self.assertEqual([run['name'] for run in runs], ['probestage', 'probesynth'])
        self.assertTrue(all(run['loaded'] for run in runs))

    def test_a_preloaded_synth_runs_once_after_the_built_in_ones_and_joins_the_mix(self):
        from tooling.benchmark import MIX, case_key, mix_synths
        synth = fixture('probesynth')
        built = replace(synth, id='built', identity=dict(engine=46, page=91))
        filed = replace(synth, id='filed', identity=dict(engine=77, page=92), loadable=1)
        # Without preloading, a loaded synth has no run, and one synth makes no mix.
        plain = cases([filed, built], sweep=True, mix=True)
        self.assertEqual({c['name'] for c in plain[9:]}, {'built'})
        own = cases([filed, built], sweep=True, mix=True, preload=True)[9:]
        # After every record's runs, the loaded synth's standard run only: its file has no sweep.
        runs = [c for c in own if c['source'] == 'sdk']
        self.assertEqual(runs[-1], dict(name='filed', engine=77, source='sdk', kind='synth',
                                        benchmark='opxy-synth-c8-v1', metric=5, loaded=True))
        self.assertEqual([c['name'] for c in runs[:-1]], ['built'] * (len(runs) - 1))
        # The mix plays it after the built-in synths: each alone, then both, the loaded one marked.
        mixed = own[len(runs):]
        self.assertTrue(all(c['source'] == 'mix' and c['benchmark'] == MIX for c in mixed))
        self.assertEqual([case_key(c) for c in mixed], ['mixed: built', 'mixed: filed', 'mixed: built+filed'])
        self.assertEqual(mixed[2]['mix'], [dict(name='built', metric=10), dict(name='filed', metric=11, loaded=True)])
        # Loaded synths follow the bytewise ID order the runtime gives their slots.
        later = replace(filed, id='later', identity=dict(engine=78, page=93), loadable=2)
        self.assertEqual([m.id for m in mix_synths([later, built, filed], preload=True)], ['built', 'filed', 'later'])
        self.assertEqual([c['name'] for c in cases([later, filed], preload=True)[9:]], ['filed', 'later'])

    def test_the_readout_marks_a_loaded_run_and_the_mix_lists_it_beside_built_in(self):
        from tools.benchmark import readout, results_of
        synth = fixture('probesynth')
        built = replace(synth, id='built', identity=dict(engine=46, page=91))
        filed = replace(synth, id='filed', identity=dict(engine=77, page=92), loadable=1)
        expected = cases([built, filed], mix=True, preload=True)
        def frame(averages):
            return dict(command=0x94, route=0x12, payload_hex=b''.join(
                struct.pack('>HHH', 2 * averages.get(i, 1000), averages.get(i, 1000), 1451) for i in range(20)).hex())
        frames = ([frame({}) for _ in expected[:-3]] +
                  [frame({3: 2000, 10: 2000}), frame({3: 4000, 10: 4000}), frame({3: 6600, 10: 2200, 11: 4400})])
        decoded = decode(dict(complete=True, errors=[], frames=frames), expected)
        engines = [item for item in decoded if item['machine'].get('kind') != 'mix']
        self.assertIn('| filed | whole voice, loaded | midpoint (stock) | 1.526% | 3.052% |', '\n'.join(readout(engines)))
        results, lines = results_of(decoded, dict(firmware_sha256='c' * 64))
        together = results['mixes'][2]
        self.assertEqual(together['members'], ['built', 'filed'])
        self.assertEqual(together['change_percent'], {'built': 10.0, 'filed': 10.0})
        self.assertIn('| | filed | 6.714% | 13.428% | 6.104% | +10.0% |', '\n'.join(lines))

    def test_placement_reads_the_compile_report_and_the_gui_log(self):
        from tooling.benchmark import loaded_addresses, placement_lines
        log = ('index slots=3 (gui)\n'
               'gui slot 0 bloom engine=207 page=104 ms=9 name=bloom bytes=1 parameters=4 display=generic reason=no-part '
               'audio-at=00a40000 audio-bytes=81920 screen=1 registered=1\n'
               'gui slot 1 macroosc engine=40 page=41 ms=4 name=macroosc bytes=1 parameters=8 display=part reason=ok '
               'at=8c100000 heap=1 part=1 imports=1 veneers=0 audio-at=00a54000 audio-bytes=20480 screen=1 registered=1\n'
               'gui slot 2 sift engine=41 page=42 ms=1 failed reason=17 shows=sift: does not fit in memory '
               'display=generic reason=failed screen=1 registered=1\n')
        self.assertEqual(loaded_addresses(log), {'bloom': ['0x00a40000'], 'macroosc': ['0x00a54000']})
        report = dict(benchmark_placement={
            'fm2op': dict(placement='built in', factory=dict(address='0x00a01000', bytes=40),
                          render=dict(address='0x00a01100', bytes=300)),
            'bloom': dict(placement='loaded', slot=0, used_bytes=81920, image_bytes=70000, align=32)})
        self.assertEqual(placement_lines(report, log),
                         ['fm2op: built in, factory at 0x00a01000 (40 bytes), render at 0x00a01100 (300 bytes)',
                          'bloom: loaded, slot 0, 81920 bytes placed, at 0x00a40000'])
        self.assertIn('at the address in its GUI loader log', placement_lines(report)[1])
        self.assertEqual(placement_lines({}), [])

    def test_a_profiling_builds_mixed_workload_comes_last_and_leaves_the_rest_alone(self):
        from tooling.benchmark import MIX, MIX_SYNTHS, case_key, case_label, mix_groups
        synth = fixture('probesynth')
        many = [replace(synth, id=f'synth{i}', identity=dict(engine=40 + i, page=90 + i)) for i in range(6)]
        selected = [fixture('probefx'), *reversed(many)]
        plain, mixed = cases(selected, sweep=True), cases(selected, sweep=True, mix=True)
        # Every other report is the same, in the same order; the mixed ones follow.
        self.assertEqual(mixed[:len(plain)], plain)
        own = mixed[len(plain):]
        self.assertEqual(len(own), 10)
        self.assertTrue(all(c['source'] == 'mix' and c['kind'] == 'mix' and c['benchmark'] == MIX and c['metric'] == 3
                            for c in own))
        # Each synth alone, then threes, then fives, in record order (by ID), wrapping round.
        self.assertEqual([[p['name'] for p in c['mix']] for c in own],
                         [[f'synth{i}'] for i in range(6)] +
                         [['synth0', 'synth1', 'synth2'], ['synth3', 'synth4', 'synth5'],
                          ['synth0', 'synth1', 'synth2', 'synth3', 'synth4'],
                          ['synth5', 'synth0', 'synth1', 'synth2', 'synth3']])
        self.assertEqual([p['metric'] for p in own[-1]['mix']], [10, 11, 12, 13, 14])
        self.assertEqual(case_key(own[7]), 'mixed: synth3+synth4+synth5')
        self.assertEqual(case_label(own[7]), '3 synths together, 2 notes each')
        self.assertEqual(case_label(own[0]), '1 synth alone, 2 notes')
        # Fewer synths: groups of all of them; one synth, or none, makes no mix.
        self.assertEqual(mix_groups(2), [(0,), (1,), (0, 1)])
        self.assertEqual(mix_groups(4), [(0,), (1,), (2,), (3,), (0, 1, 2), (3, 0, 1), (0, 1, 2, 3)])
        self.assertEqual(mix_groups(1), [])
        self.assertEqual(cases([synth, fixture('probefx')], mix=True), cases([synth, fixture('probefx')]))
        # Bounded: at most MIX_SYNTHS synths play, each in at least one group of every size.
        lots = [replace(synth, id=f'synth{i:02}', identity=dict(engine=40 + i, page=90 + i)) for i in range(30)]
        own = cases(lots, mix=True)[9 + 30:]
        self.assertEqual(len(own), MIX_SYNTHS + 8 + 5)
        self.assertEqual({p['name'] for c in own for p in c['mix']}, {f'synth{i:02}' for i in range(MIX_SYNTHS)})
        for groups in (mix_groups(n) for n in range(2, MIX_SYNTHS + 1)):
            self.assertTrue(all(len(set(g)) == len(g) <= 5 for g in groups))

    def test_results_add_a_mix_section_and_keep_every_other_report_as_before(self):
        from tools.benchmark import results_of
        synth = fixture('probesynth')
        two = [replace(synth, id=name, identity=dict(engine=40 + i, page=90 + i)) for i, name in enumerate(('alpha', 'beta'))]
        identity = dict(firmware_sha256='c' * 64)
        def frame(averages, peaks=None):
            peaks = peaks or {}
            return dict(command=0x94, route=0x12, payload_hex=b''.join(
                struct.pack('>HHH', peaks.get(i, 2 * averages.get(i, 1000)), averages.get(i, 1000), 1451)
                for i in range(20)).hex())
        # A build without the mix: the same results as before, no new section.
        plain = cases(two)
        decoded = decode(dict(complete=True, errors=[], frames=[frame({}) for _ in plain]), plain)
        results, lines = results_of(decoded, identity)
        self.assertEqual(results['engines'], decoded)
        self.assertNotIn('mixes', results)
        self.assertFalse(any('Synths together' in line for line in lines))
        # With it: alpha alone, beta alone, then both; beta's share is 20% above its own run alone.
        expected = cases(two, mix=True)
        self.assertEqual(len(expected), len(plain) + 3)
        frames = [frame({}) for _ in plain] + [frame({3: 2000, 10: 2000}), frame({3: 3000, 10: 3000}),
                                               frame({3: 5600, 10: 2000, 11: 3600}, {3: 65535})]
        results, lines = results_of(decode(dict(complete=True, errors=[], frames=frames), expected), identity)
        self.assertEqual(results['engines'], decoded)
        alone, together = results['mixes'][1], results['mixes'][2]
        self.assertEqual((alone['members'], alone['measured']), (['beta'], True))
        self.assertAlmostEqual(alone['total']['mean_budget_percent'], 100 * 3000 / 65535, places=5)
        self.assertEqual(together['members'], ['alpha', 'beta'])
        self.assertTrue(together['total']['worst_block_clipped'])
        self.assertAlmostEqual(together['shares']['beta']['mean_budget_percent'], 100 * 3600 / 65535, places=5)
        self.assertEqual(together['change_percent'], {'alpha': 0.0, 'beta': 20.0})
        text = '\n'.join(lines)
        self.assertIn('## Synths together (opxy-synth-mix-v1)', text)
        self.assertIn('| mixed: alpha+beta | **total** | 8.545% | >=100% (clipped) | | |', text)
        self.assertIn('| | beta | 5.493% | 10.986% | 4.578% | +20.0% |', text)
        self.assertNotIn('mixed', '\n'.join(l for l in lines if l.startswith('- ')))
        # A group that could not run (silent: a member not registered) is listed without figures.
        frames[-1] = frame({i: 0 for i in range(20)}, {i: 0 for i in range(20)})
        results, lines = results_of(decode(dict(complete=True, errors=[], frames=frames), expected), identity)
        self.assertEqual(results['mixes'][2]['measured'], False)
        self.assertNotIn('total', results['mixes'][2])
        self.assertIn('| mixed: alpha+beta | (not measured', '\n'.join(lines))

    def test_with_the_loader_every_group_runs_once_per_placement_with_its_code_location(self):
        from tools.benchmark import results_of
        from tooling.benchmark import MIX_PLACEMENTS
        synth = fixture('probesynth')
        two = [replace(synth, id=name, identity=dict(engine=40 + i, page=90 + i)) for i, name in enumerate(('alpha', 'beta'))]
        plain, placed = cases(two, mix=True), cases(two, mix=True, loader=True)
        own = placed[len(plain) - 3:]
        self.assertEqual(placed[:len(plain) - 3], plain[:-3])
        self.assertEqual([c['placement'] for c in own], [MIX_PLACEMENTS[0]] * 3 + [MIX_PLACEMENTS[1]] * 3)
        self.assertEqual([c['name'] for c in own[3:]],
                         ['mixed (cache-aware): alpha', 'mixed (cache-aware): beta', 'mixed (cache-aware): alpha+beta'])
        def frame(averages, counts):
            return dict(command=0x94, route=0x12, payload_hex=b''.join(
                struct.pack('>HHH', counts[i], counts[i], 1451) if i in counts else
                struct.pack('>HHH', 2 * averages.get(i, 1000), averages.get(i, 1000), 1451) for i in range(20)).hex())
        def mixed(averages, pass_, where, phases, padding=0, fallbacks=0):
            counts = {0: pass_, 1: padding, 2: fallbacks}
            counts.update({15 + i: w for i, w in enumerate(where)})
            counts.update({4 + i: ph for i, ph in enumerate(phases)})
            return frame(averages, counts)
        frames = [frame({}, {}) for _ in plain[:-3]] + [
            mixed({3: 2000, 10: 2000}, 1, [1], [129]), mixed({3: 3000, 10: 3000}, 1, [1], [1]),
            mixed({3: 6000, 10: 2400, 11: 3600}, 1, [1, 3], [65, 0]),
            mixed({3: 2000, 10: 2000}, 2, [1], [1]), mixed({3: 3000, 10: 3000}, 2, [1], [1]),
            mixed({3: 5400, 10: 2200, 11: 3200}, 2, [1, 1], [1, 2049], 2016, 0)]
        results, lines = results_of(decode(dict(complete=True, errors=[], frames=frames), placed), dict(firmware_sha256='c' * 64))
        first, spread = results['mixes'][2], results['mixes'][5]
        self.assertEqual(first['code'], {'alpha': dict(where='L2', entry_phase=64), 'beta': dict(where='DDR (did not fit)')})
        self.assertEqual(spread['code'], {'alpha': dict(where='L2', entry_phase=0), 'beta': dict(where='L2', entry_phase=2048)})
        self.assertEqual((spread['padding_bytes'], spread['fallbacks']), (2016, 0))
        # Each pass against its own members alone; the cache-aware whole against the first-fit one.
        self.assertEqual(first['change_percent'], {'alpha': 20.0, 'beta': 20.0})
        self.assertEqual(spread['change_percent'], {'alpha': 10.0, 'beta': 6.667})
        self.assertEqual(spread['versus_first_fit_percent'], -10.0)
        text = '\n'.join(lines)
        self.assertIn('| -10.0% vs first fit |', text)
        self.assertIn('| mixed (cache-aware): alpha+beta | alpha L2 @0, beta L2 @2048 | 2016 | 0 |', text)
        # A report from the other pass than this build's order is refused.
        frames[-1] = mixed({3: 5400, 10: 2200, 11: 3200}, 1, [1, 1], [1, 2049])
        with self.assertRaisesRegex(ValueError, 'pass differs'):
            results_of(decode(dict(complete=True, errors=[], frames=frames), placed), dict(firmware_sha256='c' * 64))

    def test_only_a_build_with_the_mix_compiles_the_runner_with_it(self):
        from tooling import native
        with tempfile.TemporaryDirectory() as folder:
            plain = native.sdk_unit_source([], (), (), set(), '0.0.0')(folder, 'benchmark')
            self.assertEqual(plain[1], 'sdk/platform/opxy-1.2.1/benchmark/Benchmark.cpp')
            mixed = native.sdk_unit_source([], (), (), set(), '0.0.0', mix=True)(folder, 'benchmark')
            source = Path(mixed[1]).read_text(encoding='utf-8')
            self.assertIn('#define OPXY_BENCHMARK_MIX 1', source)
            self.assertIn('#define OPXY_ENGINE_RECORDS 0x', source)
            self.assertTrue(source.endswith('#include "Benchmark.cpp"\n'))
            self.assertNotIn('OPXY_BENCHMARK_L2', source)
            # With the on-chip loader: the runner loads each group, and the loader unit has the placement; neither
            # without the mix, so a build without profiling compiles the loader as before.
            loader = {'l2_loader'}
            unit = native.sdk_unit_source([], (), (), loader, '0.0.0', mix=True)
            self.assertIn('#define OPXY_BENCHMARK_L2 1', Path(unit(folder, 'benchmark')[1]).read_text(encoding='utf-8'))
            self.assertIn(native.L2_PLACEMENT_DEFINE, unit(folder, 'l2_loader')[3])
            wide = native.sdk_unit_source([], (), (), loader | {'l2_wide'}, '0.0.0', mix=True)(folder, 'l2_loader')[3]
            self.assertIn(native.L2_PLACEMENT_DEFINE, wide)
            self.assertIn(native.L2_WIDE_DEFINE, wide)
            for services in (loader, loader | {'l2_wide'}):
                plain_unit = native.sdk_unit_source([], (), (), services, '0.0.0')(folder, 'l2_loader')
                self.assertNotIn(native.L2_PLACEMENT_DEFINE, plain_unit[3] if len(plain_unit) > 3 else ())
        with self.assertRaisesRegex(ValueError, 'mixed workload needs a profiling build'):
            native.compile_collection(folder, None, None, {}, [], {}, '0.0.0', profiling=False, mix=True)
        # The runner keeps its mixed workload behind the build's define.
        runtime = (Path(__file__).resolve().parents[1] / 'sdk/platform/opxy-1.2.1/benchmark/Benchmark.cpp').read_text(encoding='utf-8')
        self.assertEqual(runtime.count('#ifdef OPXY_BENCHMARK_MIX'), 3)

    def test_list_controls_name_their_option(self):
        from tooling.benchmark import position
        self.assertEqual(position(dict(control=1, label='Octave', value=7, option='+2')), 'Octave +2')
        self.assertEqual(position(dict(control=0, label='Tone', value=0x7fffffff)), 'Tone 100.0%')
        synth = fixture('probesynth')
        options = {p['label']: p['mapping']['labels'] for p in synth.definition['parameters'] if p['mapping']['kind'] == 'enum'}
        for case in cases([synth], sweep=True):
            setting = case.get('setting')
            if setting:
                self.assertEqual('option' in setting, setting['label'] in options)

    def test_the_combined_run_takes_each_controls_first_heaviest_position(self):
        from tooling.benchmark import combined_positions
        a0, a1, b0, b1 = (dict(control=c, label=l, value=v) for c, l, v in
                          ((0, 'A', 0), (0, 'A', 9), (1, 'B', 0), (1, 'B', 9)))
        self.assertEqual(combined_positions([(a0, 5), (a1, 7), (b0, 3), (b1, 3)]), [a1, b0])
        self.assertEqual(combined_positions([]), [])

    def test_hook_replaces_only_the_explicit_diagnostic_runner(self):
        patch = next(p for p in config()['patches'] if p.get('symbol') == 'sdk_benchmark_run')
        self.assertEqual(decode_branch(int(patch['address'], 16), bytes.fromhex(patch['before'])),
                         (0x8d57cbbc, True))
        self.assertEqual(patch['length'], 4)

    def test_reports_refuse_missing_extra_corrupt_or_wrong_endpoint_data(self):
        expected = cases([fixture('probesynth')])
        frame = dict(command=0x94, route=0x12, payload_hex=(struct.pack('>HHH', 65535, 1000, 300) * 20).hex())
        capture = dict(complete=True, errors=[], frames=[frame] * len(expected))
        result = decode(capture, expected)
        self.assertEqual(result[-1]['machine']['name'], 'probesynth')
        self.assertTrue(result[-1]['metrics'][3]['maximum_clipped'])
        self.assertEqual(result[-1]['metrics'][3]['maximum_budget_percent'], 100)
        self.assertAlmostEqual(result[-1]['metrics'][3]['average_budget_percent'], 100000 / 65535)
        for change in [dict(complete=False), dict(errors=['CRC']), dict(frames=capture['frames'][:-1]),
                       dict(frames=capture['frames'] + [frame]),
                       dict(frames=[dict(frame, route=0x15)] * len(expected)),
                       dict(frames=[dict(frame, payload_hex='00')] * len(expected))]:
            with self.assertRaises(ValueError):
                decode(dict(capture, **change), expected)

    def test_collector_rejects_disabled_or_missing_profiling_before_device_access(self):
        from tools import benchmark as transport
        with tempfile.TemporaryDirectory() as folder:
            package = Path(folder)
            for value in (False, None, 1, 'on'):
                (package / 'manifest.json').write_text(json.dumps(dict(profiling=value)))
                with patch('sys.argv', ['benchmark.py', 'benchmark', '--package', str(package),
                                        '--out', str(package / 'capture')]):
                    with self.assertRaisesRegex(ValueError, 'profiling-enabled'):
                        transport.main()
                self.assertFalse((package / 'capture').exists())

    def test_effect_and_sample_callback_workloads_execute_and_release_private_storage(self):
        import os, subprocess
        from tooling.benchmark import append_callback
        from test_sample_services import HOST_CXX, ROOT
        if not HOST_CXX:
            self.skipTest('No working host C++ compiler')
        cases = [('probefx', 'fx.cpp', False), ('probesample', 'sample.cpp', False),
                 ('probesample', 'sample.cpp', True)]
        for name, source, adaptive in cases:
            with self.subTest(name=name, adaptive=adaptive), tempfile.TemporaryDirectory() as folder:
                folder = Path(folder)
                machine = fixture(name)
                if adaptive:
                    resources = dict(voiceCapacity=256, sampleAnalysis=32768)
                    machine = replace(machine, definition=dict(machine.definition, resources=resources))
                resources = machine.definition['resources']
                generated = folder / 'generated_bench.cpp'
                generated.write_text('#include "' + (machine.root / source).as_posix() + '"\n')
                with generated.open('a') as output:
                    if resources.get('sampleAnalysis'):
                        if adaptive:
                            output.write('''static opxy::u32 adaptive_words(const opxy::SampleView& view, opxy::u32 available) {
    return available == 8192u ? probesample::analysis_words(view) : 0;
}
''')
                        sizing = 'adaptive_words' if adaptive else machine.id + '::analysis_words'
                        output.write(f'''#include <SampleMachines.hpp>
opxy::u32 {machine.prefix}_analysis_words(const opxy::SampleView* view, opxy::u32 available) {{
    return opxy::platform::size_analysis({sizing}, *view, available);
}}
''')
                    if resources.get('padSettings'):
                        output.write(f'''opxy::PadSettings {machine.prefix}_sample_defaults() {{ return {machine.id}::sample_defaults(); }}
opxy::PadSettings {machine.prefix}_sample_assign(const opxy::SampleAssignment* input) {{ return {machine.id}::sample_assign(*input); }}
''')
                append_callback(generated, machine)
                binary = folder / ('test.exe' if os.name == 'nt' else 'test')
                command = [HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror', '-Wno-unused-variable',
                           '-I' + str(folder), '-I' + str(ROOT / 'sdk/include'),
                           *platform_files.FLAGS,
                           '-DBENCHMARK=' + name + '_benchmark',
                           *(['-DSAMPLE_BENCHMARK'] if machine.kind == 'sample' else []),
                           str(ROOT / 'tests/fixtures/benchmark_callbacks.cpp'), '-o', str(binary)]
                hidden = dict(creationflags=subprocess.CREATE_NO_WINDOW) if os.name == 'nt' else {}
                result = subprocess.run(command, capture_output=True, text=True, **hidden)
                self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                result = subprocess.run([str(binary)], capture_output=True, text=True, **hidden)
                self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
