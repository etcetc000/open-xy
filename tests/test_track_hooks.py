"""The audio loop's per-track mixing without stock's dead weight: the five bus mixes
that skip silence (sdk_track_mix, track_hooks.s)."""
import os
from pathlib import Path
import re
import unittest

from tooling import native
from tooling.formats import ldr
from tooling.pipeline import config

ROOT = Path(__file__).resolve().parents[1]
PLATFORM = ROOT / 'sdk/platform/opxy-1.2.1'


def stock_regions(data):
    return [(b['target'], data[b['offset'] + 16:b['offset'] + 16 + b['count']]) for b in ldr(data) if b['count'] and not b['fill']]


def stock_bytes(regions, address, count):
    for base, data in regions:
        if base <= address and address + count <= base + len(data):
            return data[address - base:address - base + count]
    raise AssertionError(f'No stock bytes at {address:#x}')


class TrackHooks(unittest.TestCase):
    def test_block_trims_jumps_to_the_mix_hook(self):
        found = [p for p in config()['patches'] if p.get('symbol') == 'sdk_track_mix' and 'profiling' not in p]
        self.assertEqual(len(found), 1)
        p = found[0]
        # 8d511014 R0 = [P2++] and the aux loop's LSETUP: a jump, never a return.
        self.assertEqual((int(p['address'], 16), p['length'], p['call'], p['kind'], p['before']),
                         (0x8d511014, 6, False, 'hook', '1090c1e00afc'))
        self.assertEqual(p['service'], 'block_trims')
        self.assertNotIn('profiling', p)
        self.assertIn('track_hooks', native.SDK_UNITS)
        self.assertEqual(native.UNIT_SERVICES['track_hooks'], 'block_trims')
        source = (PLATFORM / 'track/track_hooks.s').read_text()
        # The hook jumps back to 8d511182, stock's code after the five mixes.
        self.assertEqual(source.count('P1.L = stock_8d511182; P1.H = stock_8d511182;\n    JUMP (P1);'), 1)

    def test_no_other_edit_is_passed_by(self):
        # The hook takes the place of stock's 8d511014..8d511182. An edit in there never runs unless the hook sees to it:
        # the per-key sends' three, which it goes back into stock for (at the first), when sdk_mixer_kept says so.
        inside = {(int(p['address'], 16), p['symbol'], p['service']) for p in config()['patches']
                  if p['kind'] == 'hook' and 0x8d510f04 <= int(p['address'], 16) < 0x8d511182 and p['symbol'] != 'sdk_track_mix'}
        self.assertEqual(inside, {(0x8d511088, 'sdk_drum_send_source_1', 'drum_sends'),
                                  (0x8d5110ca, 'sdk_drum_send_source_2', 'drum_sends'),
                                  (0x8d511116, 'sdk_drum_send_own', 'mixer')})
        source = (PLATFORM / 'track/track_hooks.s').read_text()
        call, back = source.index('    CALL sdk_mixer_kept;'), source.index('    P1.L = stock_8d511088; P1.H = stock_8d511088;\n    JUMP (P1);')
        self.assertLess(call, back)
        self.assertLess(back, source.index('    MIX R2, stock_mix_buses+0x59c'))   # before the hook's own FX I
        self.assertEqual(native.service_fallbacks({'block_trims'})['mixer'], {'sdk_mixer_kept': 'kit_absent'})
        mixer = (PLATFORM / 'audio/Mixer.cpp').read_text(encoding='utf-8')
        self.assertIn('if (sdk_drum_send_kept(track)) {\n        return 1;\n    }\n    sdk_studio_level(track, level);\n    return 0;', mixer)

    def test_the_silence_scan_reads_all_128_words(self):
        # Both halves of the 128-word track buffer (11903600: I0 the first 64 words, I1 the second), every word
        # once: the loop count times the loads a pass makes from each half covers 64 words of each.
        source = (PLATFORM / 'track/track_hooks.s').read_text()
        head, body = source.split('LSETUP (.Lscan, .Lscan_end) LC0 = P1;\n')
        count = int(re.findall(r'P1 = (\d+);\n\s*$', head)[0])
        body = body.split('.Lscan_end:')[0]
        self.assertIn('I0.L = 0x3600; I0.H = 0x1190;\n    I1.L = 0x3700; I1.H = 0x1190;', head)
        self.assertEqual((count * body.count('[I0++]'), count * body.count('[I1++]')), (64, 64))

    def test_without_profiling_the_tap_timer_end_is_skipped(self):
        # 8d510f04 CLI R0; R2 = CYCLES, the start of the monitor tap's stage
        # timer end (slot 17: 08035228), jumps straight to the mixes in builds
        # without profiling; profiling builds keep stock's timing.
        found = [p for p in config()['patches'] if p.get('symbol') == 'sdk_track_mix' and 'profiling' in p]
        self.assertEqual(len(found), 1)
        p = found[0]
        self.assertEqual((int(p['address'], 16), p['length'], p['call'], p['kind'], p['before'], p['profiling']),
                         (0x8d510f04, 4, False, 'hook', '30009631', False))
        self.assertEqual(p['service'], 'block_trims')

    @unittest.skipUnless(os.environ.get('OPXY_TEST_STOCK_OS'), 'Stock OS image not supplied')
    def test_the_hook_replaces_stock_instructions(self):
        data = Path(os.environ['OPXY_TEST_STOCK_OS']).read_bytes()
        for p in (p for p in config()['patches'] if p.get('symbol') == 'sdk_track_mix'):
            offset, size = int(p['file_offset'], 16), p['length']
            self.assertEqual(data[offset:offset + size].hex(), p['before'])
            self.assertEqual(stock_bytes(stock_regions(data), int(p['address'], 16), size).hex(), p['before'])


if __name__ == '__main__':
    unittest.main()
