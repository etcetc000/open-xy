"""Stock work every block pays, done exactly with less: the LFO evaluator's pass check
without its two DDR calls (sdk_lfo_pass) and the tape track while the tape is silent
(sdk_tape_play, sdk_tape_tail), all in floor_hooks.s."""
import os
from pathlib import Path
import unittest

from tooling import native
from tooling.formats import ldr
from tooling.pipeline import config

ROOT = Path(__file__).resolve().parents[1]
PLATFORM = ROOT / 'sdk/platform/opxy-1.2.1'
# symbol: (address, length, preimage, where it jumps back to, as the source writes it)
HOOKS = {
    'sdk_lfo_pass': (0x11a044e6, 8, '00de508dd44a0000', ('P1 = 0x11a0451c;\n    JUMP (P1);',)),
    'sdk_tape_play': (0x8d503878, 4, 'ffe368fe', ('P1.L = stock_8d503904; P1.H = stock_8d503904;\n    JUMP (P1);',
                                                  'P1.L = stock_8d50387c; P1.H = stock_8d50387c;\n    JUMP (P1);')),
    'sdk_tape_tail': (0x8d50fac4, 8, '09dab011d51d0000', ('P1.L = stock_8d50fd22; P1.H = stock_8d50fd22;\n    JUMP (P1);',
                                                          'P2.L = stock_8d50facc; P2.H = stock_8d50facc;\n    JUMP (P2);')),
}
# Stock's instructions the LFO hook stands for, 11a044e6..11a0451c (both calls and the stores between).


def stock_regions(data):
    return [(b['target'], data[b['offset'] + 16:b['offset'] + 16 + b['count']]) for b in ldr(data) if b['count'] and not b['fill']]


def stock_bytes(regions, address, count):
    for base, data in regions:
        if base <= address and address + count <= base + len(data):
            return data[address - base:address - base + count]
    raise AssertionError(f'No stock bytes at {address:#x}')


class FloorHooks(unittest.TestCase):
    def test_block_trims_jumps_to_the_three_hooks(self):
        source = (PLATFORM / 'runtime/floor_hooks.s').read_text()
        for symbol, (address, length, before, backs) in HOOKS.items():
            found = [p for p in config()['patches'] if p.get('symbol') == symbol]
            self.assertEqual(len(found), 1, symbol)
            p = found[0]
            # Jumps, never calls: each hook leaves through stock's own code.
            self.assertEqual((int(p['address'], 16), p['length'], p['call'], p['kind'], p['before']),
                             (address, length, False, 'hook', before))
            self.assertEqual(p['service'], 'block_trims')
            self.assertNotIn('profiling', p)
            body = source.split(f'\n{symbol}:\n')[1].split('.size')[0]
            for back in backs:
                self.assertEqual(body.count(back), 1, (symbol, back))
        self.assertIn('floor_hooks', native.SDK_UNITS)
        self.assertEqual(native.UNIT_SERVICES['floor_hooks'], 'block_trims')
        # The idle playback still makes stock's call whenever the tape may sound.
        self.assertIn('P2.L = stock_8d503548; P2.H = stock_8d503548;\n    CALL (P2);', source)

    @unittest.skipUnless(os.environ.get('OPXY_TEST_STOCK_OS'), 'Stock OS image not supplied')
    def test_the_hooks_replace_stock_instructions(self):
        data = Path(os.environ['OPXY_TEST_STOCK_OS']).read_bytes()
        regions = stock_regions(data)
        for symbol, (address, length, before, _) in HOOKS.items():
            p = next(p for p in config()['patches'] if p.get('symbol') == symbol)
            offset = int(p['file_offset'], 16)
            self.assertEqual(data[offset:offset + length].hex(), before, symbol)
            self.assertEqual(stock_bytes(regions, address, length).hex(), before, symbol)


if __name__ == '__main__':
    unittest.main()
