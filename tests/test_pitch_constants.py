"""pitch_constants (docs/cpu-capabilities.md): stock's note-to-pitch routine (8d5c09d6), which every synth voice
start runs, converts the float constants 1200.0 and 100.0 to fixed point on every call through 8d5bf5ec (software
floating point). The capability loads the two words those calls return. These tests pin the two
edits (where they are, the stock bytes they replace, the words they load)."""
import json
import os
from pathlib import Path
import struct
import tempfile
import unittest

from tooling import extensions, native
from tooling.extensions import extension_at
from tooling.firmware import active_services, patch_active
from tooling.formats import ldr, mapped_offset, sha
from tooling.pipeline import ROOT, config

# What 8d5bf5ec returns for 1200.0f and 100.0f.
FIRST, SECOND = 0x04b00000, 0x00640000
# Stock 1.2.1 at 8d5c0a1e and 8d5c0a2c: LOAD R0 = 1200.0f / 100.0f (a 32-bit immediate: opcode, high half, low
# half, a zero half), then CALL 8d5bf5ec.
STOCK = {0x8d5c0a1e: '00da964400000000ffe3e3f5', 0x8d5c0a2c: '00dac84200000000ffe3dcf5'}


def load_r0(word):
    """LOAD R0 = word in the encoding stock uses at the site, then two 16-bit NOPs where the CALL was."""
    return (bytes.fromhex('00da') + struct.pack('<HH', word >> 16, word & 0xffff) + bytes(6)).hex()


def stock_fixed(constant):
    """8d5bf5ec as stock's code computes it, in single precision: the integer part (as a 16-bit value) in the high
    half, the hundredths of the rest (plus 0.005, times 100, truncated) in the low half."""
    f32 = lambda x: struct.unpack('<f', struct.pack('<f', x))[0]
    whole = int(constant // 1)
    fraction = f32(f32(f32(constant - f32(whole)) + f32(0.005)) * 100.0)
    return (whole & 0xffff) << 16 | (int(fraction) & 0xffff)


def edits():
    return [p for p in config()['patches'] if p.get('service') == 'pitch_constants']


class PitchConstants(unittest.TestCase):
    def test_registry_and_selection(self):
        registry = json.loads((ROOT / extensions.PROFILE).read_text(encoding='utf-8'))['capabilities']
        self.assertEqual(registry['pitch_constants'], {'build': True})
        self.assertIn('pitch_constants', extensions.build_capabilities())
        profile = config()
        self.assertEqual(profile['services']['pitch_constants'], ['pitch_constants'])
        cpu = json.loads((ROOT / 'extensions/cpu/extension.json').read_text(encoding='utf-8'))
        self.assertIn('pitch_constants', cpu['capabilities'])   # the cpu extension names it, with no setting
        self.assertNotIn('pitch_constants', cpu.get('settings', {}))
        # Off, both sites keep stock's bytes; the cpu extension, or any extension naming it, turns both on.
        class Machines(list):
            def __init__(self, *extensions_):
                super().__init__()
                self.extensions = extensions_
        off = active_services(profile, native.service_users(Machines()))
        self.assertFalse([p for p in edits() if patch_active(p, off, False) or patch_active(p, off, True)])
        with_cpu = active_services(profile, native.service_users(Machines(extension_at(ROOT / 'extensions/cpu'))))
        self.assertEqual(len([p for p in edits() if patch_active(p, with_cpu, False) and patch_active(p, with_cpu, True)]), 2)
        with tempfile.TemporaryDirectory() as folder:
            (Path(folder) / 'extension.json').write_text(json.dumps(
                {'id': 'pitch_test', 'name': 'Pitch test', 'description': 'Turns on pitch_constants.', 'claims': [],
                 'actions': [], 'capabilities': ['pitch_constants']}), encoding='utf-8')
            on = active_services(profile, native.service_users(Machines(extension_at(Path(folder)))))
        self.assertIn('pitch_constants', on)
        self.assertEqual(len([p for p in edits() if patch_active(p, on, False) and patch_active(p, on, True)]), 2)

    def test_two_edits_at_the_constants(self):
        found = edits()
        self.assertEqual([int(p['address'], 16) for p in found], sorted(STOCK))
        for p, word in zip(found, (FIRST, SECOND)):
            with self.subTest(address=p['address']):
                self.assertEqual((p['kind'], p['length'], p.get('build')), ('limit', 12, True))
                self.assertEqual(p['before'], STOCK[int(p['address'], 16)])
                self.assertEqual(p['after'], load_r0(word))
                self.assertNotIn('choices', p)
                # Only the immediate and the call differ: the opcode and the zero half are stock's.
                before, after = bytes.fromhex(p['before']), bytes.fromhex(p['after'])
                self.assertEqual(before[:2] + before[6:8], after[:2] + after[6:8])
                self.assertEqual(after[8:], bytes(4))

    def test_the_words_are_stocks_conversion(self):
        self.assertEqual(stock_fixed(1200.0), FIRST)
        self.assertEqual(stock_fixed(100.0), SECOND)
        self.assertEqual(struct.unpack('<f', bytes.fromhex('00009644'))[0], 1200.0)
        self.assertEqual(struct.unpack('<f', bytes.fromhex('0000c842'))[0], 100.0)

    @unittest.skipUnless(os.environ.get('OPXY_TEST_STOCK_OS'), 'Stock OS image not supplied')
    def test_stock_bytes_and_the_routine(self):
        stock = Path(os.environ['OPXY_TEST_STOCK_OS']).read_bytes()
        self.assertEqual(sha(stock), config()['stock_sha256'])
        blocks = ldr(stock)

        def code(address, length):
            offset = mapped_offset(blocks, address, length)
            return stock[offset:offset + length].hex()
        for p in edits():
            self.assertEqual(code(int(p['address'], 16), 12), p['before'])
            self.assertEqual(int(p['file_offset'], 16), mapped_offset(blocks, int(p['address'], 16), 12))
        # Both CALLs reach 8d5bf5ec (pc-relative, in halfwords).
        for site in (0x8d5c0a26, 0x8d5c0a34):
            hi, lo = struct.unpack('<HH', bytes.fromhex(code(site, 4)))
            offset = ((hi & 0xff) << 16 | lo) - (1 << 24 if hi & 0x80 else 0)
            self.assertEqual(site + 2 * offset, 0x8d5bf5ec)


if __name__ == '__main__':
    unittest.main()
