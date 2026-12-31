"""The l2_data capability (docs/cpu-capabilities.md#l2_data): send effects' buffers placed at run time in the spare
on-chip L2. Its planner on the host (tests/fixtures/l2_data.cpp), mutants of it the fixture must catch, its page-table
edits (against stock when OPXY_TEST_STOCK_OS names an image), and what a build with it generates and compiles
differently (and a build without it does not)."""
from tooling import platform_files
import copy
from dataclasses import replace
import os
from pathlib import Path
import subprocess
import tempfile
from types import SimpleNamespace
import unittest

from machine_fixtures import fixture
from test_sample_services import HOST_CXX
from tooling import l2_loader
from tooling.formats import ldr
from tooling.pipeline import config
from tooling.language import PORTABLE_STD

ROOT = Path(__file__).resolve().parents[1]
PLATFORM = ROOT / 'sdk/platform/opxy-1.2.1'
HIDDEN = dict(creationflags=subprocess.CREATE_NO_WINDOW) if os.name == 'nt' else {}
DEFINES = ('-DOPXY_L2_WIDE=1', '-DOPXY_L2_DATA=1')


def run_fixture(header_dir, wide_bytes=None, extra=()):
    # The fixture's code range: tooling's, an l2_data build's second range (blob_limit(DATA)), unless a test stretches it.
    wide_bytes = l2_loader.blob_limit(l2_loader.DATA) if wide_bytes is None else wide_bytes
    with tempfile.TemporaryDirectory(prefix='l2-data-') as folder:
        binary = Path(folder) / ('data.exe' if os.name == 'nt' else 'data')
        command = [HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror', *DEFINES, *extra, f'-DFIXTURE_WIDE_BYTES={wide_bytes:#x}',
                   '-I' + str(header_dir),
                   *platform_files.FLAGS, str(ROOT / 'tests/fixtures/l2_data.cpp'), '-o', str(binary)]
        built = subprocess.run(command, capture_output=True, text=True, timeout=120, **HIDDEN)
        if built.returncode:
            return built
        return subprocess.run([str(binary)], capture_output=True, text=True, timeout=600, **HIDDEN)


class Planner(unittest.TestCase):
    def test_planner(self):
        self.assertTrue(HOST_CXX, 'No working host C++ compiler: set OPXY_TEST_HOST_CXX (the l2_data planner test '
                                  'cannot run, and must not be reported as passed)')
        result = run_fixture(PLATFORM)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        for line in ('spread ok:', 'largest first ok', 'split ok', 'release ok', 'status ok', 'switch ok', 'late offer ok',
                     'records ok', 'glue ok', 'reset ok', 'random ok:', 'file buffers ok'):
            self.assertIn(line, result.stdout)
        self.assertTrue(result.stdout.endswith('ok\n'), result.stdout)

    def test_wide_code_and_send_buffers_with_multi_lfo(self):
        self.assertTrue(HOST_CXX, 'No working host C++ compiler')
        result = run_fixture(PLATFORM, extra=('-DOPXY_MULTI_LFO_FAST=1',))
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn('LFO reservation ok', result.stdout)
        self.assertIn('random ok:', result.stdout)

    def mutant(self, old, new, expect):
        """The fixture fails against L2Loader.hpp with `old` replaced by `new`, naming `expect`."""
        self.assertTrue(HOST_CXX, 'No working host C++ compiler: set OPXY_TEST_HOST_CXX')
        source = (PLATFORM / 'runtime/L2Loader.hpp').read_text(encoding='utf-8')
        self.assertEqual(source.count(old), 1, old)
        with tempfile.TemporaryDirectory(prefix='l2-data-mutant-') as folder:
            (Path(folder) / 'L2Loader.hpp').write_text(source.replace(old, new), encoding='utf-8')
            (Path(folder) / 'L2Data.hpp').write_text((PLATFORM / 'runtime/L2Data.hpp').read_text(encoding='utf-8'),
                                                      encoding='utf-8')
            result = run_fixture(folder)
        self.assertNotEqual(result.returncode, 0, result.stdout)
        self.assertRegex(result.stderr, expect)

    def test_data_below_the_data_pages_is_caught(self):
        # The fixed split: data never enters the code's ranges, however much room they have.
        self.mutant('    const u32 floor = data::kFloor;\n', '    const u32 floor = data::kFloor - 0x1000;\n',
                    'outside the data range|do not fit|overlaps code')

    def test_code_in_the_data_pages_is_caught(self):
        # The code's range stretched over the first line of the data pages: refused.
        self.assertTrue(HOST_CXX, 'No working host C++ compiler: set OPXY_TEST_HOST_CXX')
        result = run_fixture(PLATFORM, l2_loader.WIDE_END - l2_loader.WIDE_START + 32)
        self.assertNotEqual(result.returncode, 0, result.stdout)
        self.assertRegex(result.stderr, 'code in the data range|written into the data range|overlaps code')

    def test_the_code_loader_is_the_one_without_it(self):
        # Code placement neither reads data regions nor waits for them: the loader's code path has no l2_data branch
        # before the data planner, which comes after every code function.
        source = (PLATFORM / 'runtime/L2Loader.hpp').read_text(encoding='utf-8')
        code = source.split('namespace opxy { namespace platform { namespace l2_loader {', 1)[1]
        code = code.split('// ------------------------------------------------------------------------------------------------ l2_data', 1)[0]
        self.assertEqual(code.count('OPXY_L2_DATA'), 2)    # the state's region records and the planner's own #ifdef
        self.assertNotIn('s.data', code)
        self.assertNotIn('mask', code)

    def test_the_ranges_meet_only_at_the_boundary(self):
        # The code and data ranges meet exactly at the end of the wide page.
        self.assertTrue(all(end <= l2_loader.CODE_END for _start, end in l2_loader.arena(l2_loader.DATA)))
        self.assertEqual(max(end for _start, end in l2_loader.arena(l2_loader.DATA)), l2_loader.CODE_END)
        # The arena contributes 63 KiB in addition to the full 256 KiB page.
        code = sum(end - start for start, end in l2_loader.arena(l2_loader.DATA))
        self.assertEqual((code, l2_loader.CODE_END % 8192), (319 * 1024, 0))
        self.assertEqual(l2_loader.DATA_END - l2_loader.CODE_END, 512 * 1024)
        self.assertEqual(l2_loader.CODE_END, l2_loader.WIDE_END)
        header = (PLATFORM / 'runtime/L2Data.hpp').read_text(encoding='utf-8')
        self.assertIn(f'kFloor = {l2_loader.CODE_END:#010x};', header)
        self.assertIn(f'kUpper = {l2_loader.DATA_START:#010x};', header)
        self.assertIn(f'kTop = {l2_loader.DATA_END:#010x};', header)

    def test_a_switch_that_waits_for_its_own_old_region_is_caught(self):
        # Without the one-object-per-send rule, a send switching between large buffers misses while the old one fades.
        self.mutant('|| r.track == mine) continue;\n            if (r.base < at + bytes',
                    '|| (mine && false)) continue;\n            if (r.base < at + bytes', 'missed while the old one faded')

    def test_placing_over_the_other_send_is_caught(self):
        self.mutant('|| r.track == mine) continue;\n            if (r.base < at + bytes',
                    '|| (mine || true)) continue;\n            if (r.base < at + bytes', "sends' data regions overlap|over a live buffer|not below the first")

    def test_an_offer_for_a_built_effect_is_caught(self):
        self.mutant('    if (current == number) { ++d.count.built; return; }\n', '',
                    'an offer for an effect already built')

    def test_an_untaken_offer_kept_forever_is_caught(self):
        self.mutant('        const bool orphan = r.state == data::kOffered && !r.taken;\n',
                    '        const bool orphan = false;\n', 'never took was kept|freed room')

    def test_buffers_preserve_the_entire_code_range(self):
        self.assertEqual(l2_loader.arena(True), l2_loader.arena(l2_loader.DATA))
        self.assertEqual(l2_loader.arena(True), ((0x08025000, 0x08034c00), (0x08040000, 0x08080000)))
        self.assertEqual((l2_loader.BLOB_LIMIT, l2_loader.blob_limit(True)), (0x40000, 0x40000))
        self.assertEqual(l2_loader.blob_limit(l2_loader.DATA), 0x40000)
        self.assertEqual(l2_loader.arena(l2_loader.DATA)[1], (0x08040000, 0x08080000))
        import struct
        self.assertEqual(l2_loader.records_data([], 0x8d400000, True),
                         struct.pack('<5I', 0, 0x08025000, 0xfc00, 0x08040000, 0x40000))
        self.assertEqual(l2_loader.records_data([], 0x8d400000, l2_loader.DATA),
                         struct.pack('<5I', 0, 0x08025000, 0xfc00, 0x08040000, 0x40000))
        self.assertIn('.long 0x8040000, 262144', l2_loader.records_text([], True))
        self.assertIn('.long 0x8040000, 262144', l2_loader.records_text([], l2_loader.DATA))
        # The build's choice follows its services.
        from unittest import mock
        from tooling import native
        cases = (({'l2_loader'}, False), ({'l2_loader', 'l2_wide'}, True),
                 ({'l2_loader', 'l2_wide', 'l2_data'}, l2_loader.DATA))
        for services, expected in cases:
            with self.subTest(services=sorted(services)), mock.patch.object(native, 'active_services', return_value=services), \
                    mock.patch.object(native, 'service_users', return_value={}):
                self.assertIs(native.l2_wide_on({}, []), expected)

    def test_a_split_check_that_accepts_any_records_is_caught(self):
        self.mutant('        if (t.range[r].bytes && t.range[r].start + t.range[r].bytes > data::kFloor) return false;\n',
                    '        if (t.range[r].bytes && false) return false;\n', 'loaded split|past kFloor')

    def test_tooling_refuses_l2_data_records_past_the_split(self):
        # The tooling guard: an l2_data build whose code range would pass CODE_END writes no records.
        from unittest import mock
        l2_loader.check_split(l2_loader.DATA)
        l2_loader.check_split(True)
        l2_loader.records_text([], l2_loader.DATA)
        with mock.patch.object(l2_loader, 'code_end', return_value=l2_loader.WIDE_END + 32):
            with self.assertRaisesRegex(ValueError, 'l2_data'):
                l2_loader.records_text([], l2_loader.DATA)
            with self.assertRaisesRegex(ValueError, 'l2_data'):
                l2_loader.records_data([], 0x8d400000, l2_loader.DATA)
            l2_loader.records_text([], True)              # without l2_data nothing is checked

    def test_the_device_check_refuses_records_past_the_split(self):
        source = (PLATFORM / 'runtime/L2Loader.cpp').read_text(encoding='utf-8')
        check = source.split('void data_check() {', 1)[1].split('\n}\n', 1)[0]
        self.assertIn('ll::data_split_ok(sdk_l2_table)', check)

    def test_first_file_effect_can_use_the_pool_before_the_first_tick(self):
        source = (PLATFORM / 'runtime/L2Loader.cpp').read_text(encoding='utf-8')
        startup = source.split('void sdk_l2_startup() {', 1)[1].split('\n}\n', 1)[0]
        self.assertNotIn('if (!banks) return;', startup)
        self.assertLess(startup.index('word(kL2Init) = banks'), startup.index('data_check();'))
        self.assertIn('(word(kL2Istat) & required) == required', startup)
        init = source.split('int* sdk_l2_file_buffer(u32 track, u32 bytes) {', 1)[1].split('\n}\n', 1)[0]
        self.assertIn('ll::data_file_take(', init)
        self.assertNotIn('data_check()', init)

    def test_a_release_that_does_not_wait_is_caught(self):
        self.mutant('        if (r.flag == flag && now - r.since < settle) continue;\n', '',
                    'no region for the effect|before a block boundary|freed or moved')

    def test_moving_a_taken_region_is_caught(self):
        self.mutant('!(r.state == data::kOffered && !r.taken)', '!(r.state == data::kOffered)', 'moved|not below the first')

    def test_the_audio_side_is_a_lookup(self):
        # The init's call takes no lock, loops over the four region records only and writes nothing but the flag
        # and a counter: no allocation, copy or zero fill on the audio task.
        source = (PLATFORM / 'runtime/L2Loader.hpp').read_text(encoding='utf-8')
        take = source.split('inline u32 data_take(', 1)[1].split('\n}\n', 1)[0]
        self.assertNotIn('data_put', take)
        self.assertNotIn('mask', take)
        self.assertIn('for (u32 k = 0; k < data::kRegions; ++k)', take)


class Profile(unittest.TestCase):
    def test_the_profile_carries_the_booted_edits(self):
        profile = config()
        edits = [p for p in profile['patches'] if p.get('service') == l2_loader.DATA_SERVICE]
        self.assertEqual([(int(p['address'], 16), bytes.fromhex(p['before']), bytes.fromhex(p['after'])) for p in edits],
                         l2_loader.data_edits())
        self.assertEqual(profile['services'][l2_loader.DATA_SERVICE], [l2_loader.DATA_SERVICE])
        l2_loader.check_profile(profile)
        # Edits that differ from the booted ones are refused.
        changed = copy.deepcopy(profile)
        next(p for p in changed['patches'] if p.get('service') == l2_loader.DATA_SERVICE)['after'] = '00' * 8
        with self.assertRaisesRegex(ValueError, 'l2_data'):
            l2_loader.check_profile(changed)

    @unittest.skipUnless(os.environ.get('OPXY_TEST_STOCK_OS'), 'Stock OS image not supplied')
    def test_the_edits_leave_a_whole_table_with_cached_data_pages(self):
        image = bytearray(Path(os.environ['OPXY_TEST_STOCK_OS']).read_bytes())
        blocks = ldr(bytes(image))
        for at, before, after in l2_loader.wide_edits() + l2_loader.data_edits():
            offset = next(b['offset'] + 16 + at - b['target'] for b in blocks
                          if b['count'] and not b['fill'] and b['target'] <= at and at + 8 <= b['target'] + b['count'])
            self.assertEqual(bytes(image[offset:offset + 8]), before, hex(at))
            image[offset:offset + 8] = after
        entries = l2_loader.page_table(bytes(image), ldr(bytes(image)), l2_loader.DCPLB_TABLE)
        self.assertEqual(len(entries), 14)
        spans = sorted((s, s + n) for s, n, _w in entries)
        self.assertTrue(all(spans[k][1] <= spans[k + 1][0] for k in range(len(spans) - 1)), 'overlapping data pages')
        def page(address):
            hit = [e for e in entries if e[0] <= address < e[0] + e[1]]
            self.assertEqual(len(hit), 1, hex(address))
            return hit[0]
        for address in range(l2_loader.WIDE_START, l2_loader.DATA_END, 0x1000):
            _start, _size, word = page(address)
            self.assertTrue(word & 1 and word & 4 and ((word >> 12) & 7) in (1, 3, 5, 7), hex(address))
        ddr = page(0x80000000)
        self.assertEqual((ddr[0], ddr[1], ddr[2] & ~0xf0000), (0x80000000, 256 << 20, 0x0000109d))
        # Stock's two small entries kept.
        self.assertEqual({e[0] for e in entries} >= {0x70000000, 0x38000000}, True)


class Build(unittest.TestCase):
    def effect(self, bytes_=271128):
        m = fixture('probefx')
        definition = copy.deepcopy(m.definition)
        definition['resources']['bufferBytes'] = bytes_
        return replace(m, definition=definition)

    def test_it_needs_the_loader_and_its_wide_range(self):
        from tooling import native
        native.check_l2_services({'l2_loader', 'l2_wide', 'l2_data'})
        native.check_l2_services({'l2_loader', 'l2_wide'})
        for services in ({'l2_data'}, {'l2_loader', 'l2_data'}):
            with self.assertRaisesRegex(ValueError, 'l2_data needs'):
                native.check_l2_services(services)

    def test_multi_lfo_l1_needs_fast_memory_and_wide_startup_but_l2_also_needs_data(self):
        from tooling import native
        m = self.effect()
        full = {'fast_memory', 'multi_lfo', 'l2_data', 'l2_wide', 'l2_loader'}
        with tempfile.TemporaryDirectory() as folder:
            for off in (None, 'fast_memory', 'multi_lfo', 'l2_data', 'l2_wide'):
                services = full - {off}
                if off == 'l2_wide':
                    services.discard('l2_data')
                # A loader base compiles the same CPU acceleration but never the built-in GUI room.
                based = native.sdk_unit_source([m], (), (), services | {'loadable'}, '0.0.0')
                self.assertNotIn('OPXY_MULTI_LFO_ROOM', str(based(folder, 'multi_lfo_state')))
                lfos = SimpleNamespace(id='lfos', capabilities=('multi_lfo',), loadable=0)
                source = native.sdk_unit_source(native.Collection([m], [lfos]), (), (), services, '0.0.0')
                self.assertIn('OPXY_MULTI_LFO_ROOM', str(source(folder, 'multi_lfo_state')))
                for name in ('multi_lfo_audio', 'multi_lfo_state', 'multi_lfo_hooks', 'l2_loader'):
                    with self.subTest(off=off, name=name):
                        unit = str(source(folder, name))
                        fast = (name == 'multi_lfo_audio' and off in (None, 'l2_data') or
                                name == 'l2_loader' and off is None)
                        self.assertEqual('OPXY_MULTI_LFO_FAST' in unit, fast)
                        self.assertEqual('OPXY_MULTI_LFO_FAST' in str(based(folder, name)), fast)
                        if name == 'multi_lfo_audio':
                            self.assertEqual(native.L2_DATA_DEFINE in unit, off is None)

    def test_only_a_build_with_it_compiles_the_units_with_it(self):
        from tooling import native
        m = self.effect()
        wide = {'l2_loader', 'l2_wide'}
        with tempfile.TemporaryDirectory() as folder:
            for mix in (False, True):
                plain = native.sdk_unit_source([m], (), (), wide, '0.0.0', mix=mix)
                self.assertNotIn(native.L2_DATA_DEFINE, plain(folder, 'l2_loader')[3])
                benchmark = plain(folder, 'benchmark')
                self.assertNotIn(native.L2_DATA_DEFINE, benchmark[3] if len(benchmark) > 3 else ())
                on = native.sdk_unit_source([m], (), (), wide | {'l2_data'}, '0.0.0', mix=mix)
                loader = on(folder, 'l2_loader')
                self.assertIn(native.L2_DATA_DEFINE, loader[3])
                self.assertIn(native.L2_WIDE_DEFINE, loader[3])
                self.assertEqual(native.L2_PLACEMENT_DEFINE in loader[3], mix)
                self.assertIn(native.L2_DATA_DEFINE, on(folder, 'benchmark')[3])
                text = Path(loader[1]).read_text(encoding='utf-8')
                self.assertIn(f'extern const char {m.prefix}_fx_id[] __asm__("{m.prefix}_fx_id") __attribute__((weak));', text)
                self.assertIn(f'{{{m.prefix}_fx_id, 271128u}}', text)
                self.assertIn('sdk_l2_effects __asm__("sdk_l2_effects") = {1u, sdk_l2_effect_list};', text)
                self.assertTrue(text.endswith('#include "L2Loader.cpp"\n'))
            # An effect without a buffer, or a synth, is not listed.
            text = Path(native.l2_data_unit(folder, [fixture('probefx'), fixture('probesynth')])).read_text(encoding='utf-8')
            self.assertIn('= {0u, sdk_l2_effect_list};', text)

    def test_the_effect_takes_its_region_only_with_it(self):
        from tooling.adapters import generate_fx_object
        m = self.effect()
        with tempfile.TemporaryDirectory() as a, tempfile.TemporaryDirectory() as b, tempfile.TemporaryDirectory() as c:
            default = Path(generate_fx_object(a, m, benchmark=True)).read_text(encoding='utf-8')
            off = Path(generate_fx_object(b, m, benchmark=True, l2_data=False)).read_text(encoding='utf-8')
            on = Path(generate_fx_object(c, m, benchmark=True, l2_data=True)).read_text(encoding='utf-8')
        self.assertEqual(default, off)
        self.assertNotIn('sdk_l2_data', off)
        self.assertIn(f'slot == 14 || slot == 15 ? sdk_l2_data_buffer(slot, {m.prefix}_fx_id, 271128u)', on)
        init = on.split('static void init(', 1)[1].split('static void process(', 1)[0]
        # A send's scratch only through the loader's fallback. The third send's effect (slot 12) takes FX II's
        # stock scratch directly: the loader keys regions by send and effect, so asking it as send 15 could hand
        # out FX II's own region (third_send.cpp).
        self.assertEqual(init.count('OPXY_STOCK(8d50e048)'), 1)
        self.assertIn(': slot == 12 ? opxy::platform::stock<opxy::i32*(opxy::u32, opxy::u32)>(OPXY_STOCK(8d50e048))(15u, 271128u) : nullptr;',
                      init)
        # Only the init and its declarations differ: the effect's own code and its benchmark run are compiled from
        # the same text (the run's buffer comes from Benchmark.cpp's allocate, which borrows it).
        self.assertEqual(off.split('static void init(', 1)[1].split('\n}\n', 1)[1],
                         on.split('static void init(', 1)[1].split('\n}\n', 1)[1])
        self.assertNotIn('sdk_l2_data_borrow', on)
        # An effect without a buffer: nothing changes.
        plain = fixture('probefx')
        with tempfile.TemporaryDirectory() as a, tempfile.TemporaryDirectory() as b:
            self.assertEqual(Path(generate_fx_object(a, plain, benchmark=True)).read_text(encoding='utf-8'),
                             Path(generate_fx_object(b, plain, benchmark=True, l2_data=True)).read_text(encoding='utf-8'))

    def test_the_report_says_where_the_buffer_was(self):
        from tooling.benchmark import data_status
        def item(kind, status, kb, phase):
            metrics = [dict(encoded_maximum=0, encoded_average=100, encoded_accumulated=100, maximum_clipped=False,
                            maximum_budget_percent=1.0, average_budget_percent=1.0) for _ in range(20)]
            metrics[19]['encoded_maximum'], metrics[18]['encoded_maximum'], metrics[17]['encoded_maximum'] = status, kb, phase
            return dict(machine=dict(name='x', kind=kind), metrics=metrics)
        self.assertIsNone(data_status(item('effect', 0, 0, 0)))
        self.assertIsNone(data_status(item('synth', 1, 5, 1)))
        where = data_status(item('effect', 1, (0x080bc000 - 0x08040000) // 1024 + 1, 0x1000 // 32 + 1))
        self.assertEqual(where, dict(where='on-chip L2', address_kb=0x080bc000 // 1024,
                                     address='0x080bc000 (to the KB)', line_phase=0x1000))
        self.assertEqual(data_status(item('effect', 3, 0, 0)), dict(where='DDR (did not fit)'))
        from tools.benchmark import readout
        lines = readout([dict(item('effect', 1, 1, 1), insufficient_voice_activity=False,
                              machine=dict(name='fx', kind='effect', metric=7, source='sdk'))])
        self.assertIn('- fx: effect buffer in on-chip L2 at 0x08040000 (to the KB), line phase 0 modulo 8 KB.', lines)

    def test_the_benchmark_unit_reports_only_with_it(self):
        source = (PLATFORM / 'benchmark/Benchmark.cpp').read_text(encoding='utf-8')
        self.assertEqual(source.count('#ifdef OPXY_L2_DATA'), 7)
        # Armed only for an effect the loader's table lists, for its one allocation of exactly its buffer's bytes.
        self.assertIn('if (l2_armed && bytes == l2_armed) {', source)
        self.assertIn('l2_armed = sdk_l2_effects.effect[k].bytes;', source)
        loader = (PLATFORM / 'runtime/L2Loader.cpp').read_text(encoding='utf-8')
        self.assertIn('ll::data_release(sdk_l2_state, effect_alive, effect_built, flag(), cycles(), kSettle, file_alive);', loader)


if __name__ == '__main__':
    unittest.main()
