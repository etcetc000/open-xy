"""The late-block counter (sdk/platform/opxy-1.2.1/runtime/LateBlocks.hpp, docs/profiling.md#late-blocks-while-you-play):
its pure counting on the host against a model of the audio task and the DMA; its hook sites, each a stock call
the wrapper makes itself, and the audio task's wait, which every build hooks (AudioRelief.cpp); linked only into a hardware-profiling build (never a kit's, the builder's or a
--profiling off build); and the host's reading of its report."""
from tooling import platform_files
import os
from pathlib import Path
import re
import struct
import subprocess
import tempfile
import unittest

from tooling import late_blocks, native
from tooling.firmware import absolute_target, decode_branch, hook_symbol, patch_active
from tooling.pipeline import ROOT, config
from test_sample_services import HOST_CXX
from tooling.language import PORTABLE_STD

PLATFORM = ROOT / 'sdk/platform/opxy-1.2.1'
# Site -> (the wrapper the hook enters, the stock function the replaced call reached, which the wrapper calls).
SITES = {'0x8d51e5b2': ('sdk_late_cut', 0x8d51cf3c, 'OPXY_STOCK_AT(kCutKill, 8d51cf3c);'),
         '0x8d51e5d2': ('sdk_late_tails', 0x8d51e3fc, 'OPXY_STOCK_AT(kTailKill, 8d51e3fc);'),
         '0x8c0c7b80': ('sdk_late_send', 0x11a00ec0, 'stock_whole<Send, 0x11a00ec0>()'),
         '0x8d5aee38': ('sdk_late_subscribe', 0x8d5ae858, 'OPXY_STOCK_AT(kSubscribe, 8d5ae858);')}


class Machines(list):
    def __init__(self, machines=(), inputs=None):
        super().__init__(machines)
        self.extensions = ()
        self.inputs = dict(inputs or {})


class Counting(unittest.TestCase):
    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
    def test_counts_against_a_model_of_the_task_and_the_dma(self):
        with tempfile.TemporaryDirectory(prefix='late-blocks-') as folder:
            binary = Path(folder) / ('late.exe' if os.name == 'nt' else 'late')
            hidden = dict(creationflags=subprocess.CREATE_NO_WINDOW) if os.name == 'nt' else {}
            command = [HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror', '-I' + str(ROOT / 'sdk/include'),
                       *platform_files.FLAGS, str(ROOT / 'tests/fixtures/late_blocks.cpp'), '-o', str(binary)]
            result = subprocess.run(command, capture_output=True, text=True, timeout=120, **hidden)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=60, **hidden)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertEqual(result.stdout.strip(), 'ok')


class Sites(unittest.TestCase):
    def test_each_hook_replaces_the_call_its_wrapper_makes(self):
        profile = config()
        self.assertEqual(profile['services'][native.LATE_BLOCKS], [native.LATE_BLOCKS_USER])
        found = {p['address']: p for p in profile['patches'] if p.get('service') == native.LATE_BLOCKS}
        self.assertEqual(sorted(found), sorted(SITES))
        source = (PLATFORM / 'runtime/LateBlocks.cpp').read_text(encoding='utf-8')
        for address, (symbol, target, constant) in SITES.items():
            with self.subTest(site=address):
                patch = found[address]
                self.assertEqual((patch['kind'], patch['call'], patch['symbol']), ('hook', True, symbol))
                self.assertNotIn('profiling', patch)
                before = bytes.fromhex(patch['before'])
                site = int(address, 16)
                reached = absolute_target(before) if patch['length'] == 8 else decode_branch(site, before)[0]
                self.assertEqual(reached, target)
                self.assertIn(constant, source)
                self.assertRegex(source, r'\b%s\(' % symbol)
                # The neighbouring reviewed edits place the site in the stock image.
                self.assertTrue(patch['file_offset'].startswith('0x'))

    def test_the_wait_is_the_overload_reliefs_and_the_counter_enters_it(self):
        patch, = (p for p in config()['patches'] if p['address'] == '0x8d4d247e')
        self.assertNotIn('service', patch)
        self.assertEqual(hook_symbol(patch, ()), 'sdk_audio_wait')
        self.assertEqual(hook_symbol(patch, {native.LATE_BLOCKS}), 'sdk_late_wait')
        source = (PLATFORM / 'runtime/LateBlocks.cpp').read_text(encoding='utf-8')
        self.assertIn('= sdk_audio_wait(semaphore, timeout);', source)

    def test_the_report_fits_one_frame_and_matches_the_host(self):
        header = (PLATFORM / 'runtime/LateBlocks.hpp').read_text(encoding='utf-8')
        body = re.search(r'struct Counters \{(.*?)\n\};', header, re.S)[1]
        names = re.findall(r'^\s*u32 (\w+);', body, re.M)
        self.assertEqual(tuple(names), late_blocks.NAMES)
        self.assertLessEqual(4 * (1 + len(names)), 249)
        self.assertIn('const u32 kCommand = %#x;' % late_blocks.COMMAND, header)
        self.assertIn('const u32 kMagic = %#xu;' % late_blocks.MAGIC, header)


class OnlyInProfilingBuilds(unittest.TestCase):
    def test_the_service_needs_the_profiling_build_flag(self):
        profile = config()
        plain = native.service_users(Machines())
        late = native.service_users(Machines(inputs={native.LATE_BLOCKS: True}))
        self.assertNotIn(native.LATE_BLOCKS_USER, plain)
        self.assertIn(native.LATE_BLOCKS_USER, late)
        services = native.active_services(profile, late)
        self.assertIn(native.LATE_BLOCKS, services)
        self.assertNotIn(native.LATE_BLOCKS, native.active_services(profile, plain))
        hooks = [p for p in profile['patches'] if p.get('service') == native.LATE_BLOCKS]
        for patch in hooks:
            self.assertFalse(patch_active(patch, native.active_services(profile, plain), True))
            self.assertTrue(patch_active(patch, services, True))
        self.assertEqual(native.UNIT_SERVICES['late_blocks'], native.LATE_BLOCKS)
        steps = [step for _name, _m, step in native.sdk_plan(services, [], [])]
        self.assertIn('late_blocks', steps)
        self.assertNotIn('late_blocks', [s for _n, _m, s in native.sdk_plan(services - {native.LATE_BLOCKS}, [], [])])

    def test_output_slack_stamps_its_delivery_only_beside_the_counter(self):
        with tempfile.TemporaryDirectory() as folder:
            def how(services):
                source = native.sdk_unit_source(Machines(), (), (), services, 'v')
                return source(Path(folder), 'output_slack')
            plain, late = how({'output_slack'}), how({'output_slack', native.LATE_BLOCKS})
            self.assertNotIn(native.LATE_BLOCKS_DEFINE, plain[3])
            self.assertIn(native.LATE_BLOCKS_DEFINE, late[3])
            self.assertEqual(plain[1], late[1])
        text = (PLATFORM / 'runtime/OutputSlack.cpp').read_text(encoding='utf-8')
        self.assertEqual(text.count('#ifdef OPXY_LATE_BLOCKS'), 2)

    def test_build_and_verify_carry_it_in_the_manifest(self):
        source = (ROOT / 'tooling/native/package.py').read_text(encoding='utf-8')
        self.assertIn("**({'late_blocks': True} if late else {}),", source)
        self.assertIn("late = manifest.get('late_blocks', False)", source)
        # The browser kit builds its source package without it.
        kit = (ROOT / 'tooling/browser_kit.py').read_text(encoding='utf-8')
        self.assertNotIn('late', re.search(r'native\.build\((.*?)\)\n', kit, re.S)[1])


def report(**values):
    words = [values.get(name, 0) for name in late_blocks.NAMES]
    return struct.pack('<%dI' % (1 + len(words)), late_blocks.MAGIC, *words)


class HostReading(unittest.TestCase):
    def test_decode_refuses_other_frames(self):
        self.assertEqual(late_blocks.decode(report(late=3, flags=3 | 0 << 8))['late'], 3)
        with self.assertRaises(ValueError):
            late_blocks.decode(report()[:-4])
        with self.assertRaises(ValueError):
            late_blocks.decode(b'\0\0\0\0' + report()[4:])

    def test_a_watch_counts_from_its_first_reading(self):
        first = late_blocks.decode(report(flags=3, period=580498, blocks=1000, late=5, absorbed=5, worst=600000,
                                          worst_at=900, last_late=990, cut_blocks=1, budget_min=14, budget=20))
        later = late_blocks.decode(report(flags=3, period=580498, blocks=1689, late=7, absorbed=6, overruns=1,
                                          repeats=1, worst=700000, worst_at=1500, last_late=1600, last_overrun=1600,
                                          cut_blocks=1, budget_min=14, budget=24))
        value = late_blocks.since(later, first)
        self.assertEqual((value['blocks'], value['late'], value['absorbed'], value['overruns']), (689, 2, 1, 1))
        self.assertEqual((value['worst'], value['worst_at'], value['last_late']), (700000, 500, 600))
        self.assertEqual(value['budget_min'], 0)   # no cut since the watch began
        line = late_blocks.line(value)
        self.assertIn('late 2 (1 absorbed by the output slack)', line)
        self.assertIn('glitches 1 (repeated 1, dropped 0)', line)
        self.assertIn('worst block 120.6%', line)
        # A worst block from before the watch is not this watch's.
        quiet = late_blocks.since(late_blocks.decode(report(flags=3, period=580498, blocks=2000, worst=700000,
                                                            worst_at=1500)), later)
        self.assertEqual(quiet['worst'], 0)

    def test_a_device_reset_starts_the_counts_over(self):
        before = late_blocks.decode(report(blocks=5000, late=9, resets=0))
        after = late_blocks.decode(report(blocks=10, late=1, resets=1))
        self.assertEqual(late_blocks.since(after, before)['late'], 1)

    def test_the_subscription_goes_to_the_dsp_board(self):
        # The counting runs on the DSP board (node 5); the GUI board (node 1, the one with USB) passes frames on.
        self.assertEqual(late_blocks.subscription(True, reset=True), (0x25, 0x93, bytes([1, 0x80])))
        self.assertEqual(late_blocks.subscription(True), (0x25, 0x93, bytes([1, 0])))
        self.assertEqual(late_blocks.subscription(False, reset=True), (0x25, 0x93, bytes([0, 0])))

    def test_only_the_dsp_boards_counts_are_read(self):
        value = late_blocks.received(0x52, report(flags=3, period=580498, blocks=100, late=1))
        self.assertEqual(value['board'], 'DSP board')
        self.assertTrue(late_blocks.line(value).startswith('DSP board '))
        # A report from the GUI board (route 0x12, role byte 1 in the flags), or one claiming the wrong board.
        for route, flags in ((0x12, 3 | 1 << 8), (0x12, 3), (0x52, 3 | 1 << 8), (0x51, 3)):
            with self.assertRaises(ValueError):
                late_blocks.received(route, report(flags=flags, period=580498, blocks=100))

    def test_only_the_dsp_board_appends_counts(self):
        source = (PLATFORM / 'runtime/LateBlocks.cpp').read_text(encoding='utf-8')
        self.assertIn('if (command != kStageReport || byte(kRole) != 0) return;', source)
        # The device command subscribes, reads and unsubscribes through the routed helpers.
        tool = (ROOT / 'tools/benchmark.py').read_text(encoding='utf-8')
        self.assertEqual(tool.count('late_blocks.subscription('), 2)
        self.assertIn('late_blocks.received(route, payload)', tool)
        self.assertNotIn('send(late_blocks.SUBSCRIBE', tool)

    def test_without_the_slack_absorbed_is_not_available(self):
        line = late_blocks.line(late_blocks.decode(report(flags=2, period=580498, blocks=100, late=1)))
        self.assertIn('absorbed n/a', line)
        line = late_blocks.line(late_blocks.decode(report(period=580498, blocks=100)))
        self.assertIn('glitches n/a', line)


if __name__ == '__main__':
    unittest.main()
