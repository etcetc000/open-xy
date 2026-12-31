"""A send's slot is cleared before stock builds an effect in it (effect_slot.s)."""
import os
from pathlib import Path
import re
import struct
import unittest

from tooling import native
from tooling.firmware import active_services
from tooling.formats import ldr, mapped_offset
from tooling.pipeline import config

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'sdk/platform/opxy-1.2.1/audio/effect_slot.s'
SITE = 0x8d506f54


class EffectSlot(unittest.TestCase):
    def test_linked_with_an_effect_or_the_loader_and_only_then(self):
        hook, = [p for p in config()['patches'] if p.get('symbol') == 'sdk_effect_slot']
        self.assertEqual((int(hook['address'], 16), hook['length'], hook['kind'], hook['call'], hook['service']),
                         (SITE, 4, 'hook', True, 'effect_slot'))
        self.assertIn('effect_slot', native.SDK_UNITS)
        self.assertEqual(native.UNIT_SERVICES['effect_slot'], 'effect_slot')
        for users, linked in (((), False), (('synth', 'drum', 'player'), False), (('effect',), True), (('loadable',), True)):
            self.assertEqual('effect_slot' in active_services(config(), users), linked, users)

    def test_the_whole_slot_is_cleared_before_the_factory_runs(self):
        code = re.sub(r'/\*.*?\*/', '', SOURCE.read_text(encoding='utf-8'), flags=re.S).split('sdk_effect_slot:\n')[1]
        body = [line.strip() for line in code.split('.size')[0].splitlines() if line.strip()]
        # The instructions the call replaces, R0 = R1 + R0 and CALL (P1), with the clear of 4 * 120 bytes between.
        self.assertEqual(body, ['R0 = R1 + R0;', 'P0 = R0;', 'R1 = 0;', 'P2 = 120;',
                                'LSETUP (.Lclear, .Lclear) LC0 = P2;', '.Lclear:', '[P0++] = R1;', 'JUMP (P1);'])

    @unittest.skipUnless(os.environ.get('OPXY_TEST_STOCK_OS'), 'Stock OS image not supplied')
    def test_stock_builds_every_effect_there(self):
        data = Path(os.environ['OPXY_TEST_STOCK_OS']).read_bytes()
        offset = mapped_offset(ldr(data), 0x8d506f46, 18)
        # R0 = 480 (X); R0 *= R6; R1 = 0x84c66b9c; R0 = R1 + R0; CALL (P1): R6 the track, P1 the factory.
        self.assertEqual(data[offset:offset + 18].hex(), '20e1e001' 'f040' '01dac6849c6b0000' '0150' '6100')
        hook, = [p for p in config()['patches'] if p.get('symbol') == 'sdk_effect_slot']
        self.assertEqual(int(hook['file_offset'], 16), offset + 14)
        # Stock's one call of that routine, from the audio loop: CALL.X with a displacement in halfwords.
        site = mapped_offset(ldr(data), 0x8d512520, 4)
        high, low = struct.unpack('<HH', data[site:site + 4])
        self.assertEqual(high >> 8, 0xe3)
        delta = ((high & 0xff) << 16 | low) - ((high & 0x80) << 17)
        self.assertEqual(0x8d512520 + 2 * delta, 0x8d506f10)


if __name__ == '__main__':
    unittest.main()
