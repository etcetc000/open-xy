"""Stock data blocks moved into free L1 data memory (tooling/data_moves.py, the fast_memory
capability): the profile's move edits, the data symbols, the loader's zero fill and the scan of an image."""
import copy
import os
from pathlib import Path
import struct
import tempfile
import unittest

from tooling import data_moves as dm
from tooling.firmware import hooks
from tooling.formats import header, ldr, mapped_offset
from tooling.pipeline import config


class DataMoves(unittest.TestCase):
    def setUp(self):
        self.profile = config()

    def test_profile_moves_the_mix_buses_and_the_engine_state(self):
        dm.check_profile(self.profile)
        self.assertEqual([b.name for b in dm.enabled(self.profile)], ['mix_buses', 'engine_state'])
        self.assertEqual(dm.fill_records(self.profile), [(0x11905ba4, 0x84caad40 - 0x84ca9ba4),
                                                        (0x11906d9c, 0x84c69aa4 - 0x84c6899c)])
        edits = dm.edits(self.profile)
        self.assertEqual(len(edits), 56 + 137)
        self.assertTrue(all(p['service'] == 'fast_memory' for p in edits))
        sites = {int(p['address'], 16) for p in edits}
        # No move edit shares a byte with any other edit (hooks included).
        for p in self.profile['patches']:
            if p['kind'] != 'move':
                lo = int(p['address'], 16)
                self.assertFalse(any(lo - 8 < s < lo + p['length'] for s in sites), p['address'])
        self.assertTrue(sites.isdisjoint(hooks(self.profile)))

    def test_the_move_keeps_layout_and_stays_in_free_bank_b(self):
        b = dm.MIX_BUSES
        self.assertEqual(b.delta % 0x4000, 0)
        self.assertEqual((b.to, b.to + b.end - b.start), (0x11905ba4, 0x11906d40))
        self.assertTrue(dm.BANK_B_FREE[0] + 0x1f0 <= b.to and b.to + b.end - b.start <= dm.BANK_B_FREE[1])
        self.assertEqual(b.moved(0x84ca9ba0), 0x84ca9ba0)   # the last word of the objects at 84c69aa4
        self.assertEqual(b.moved(0x84caad40), 0x84caad40)   # the parameter object after the block
        self.assertEqual(b.moved(0x84caa740), 0x11906740)

    def test_the_engine_block_keeps_layout_and_stays_in_free_bank_b(self):
        b = dm.ENGINE_STATE
        self.assertEqual(b.delta % 0x400, 0)
        self.assertEqual((b.to, b.to + b.end - b.start), (0x11906d9c, 0x11907ea4))
        dm.check_blocks([dm.MIX_BUSES, b])
        self.assertEqual(b.moved(0x84c68998), 0x84c68998)   # the last effect slot's last word
        self.assertEqual(b.moved(0x84c69aa4), 0x84c69aa4)   # the 8 x 0x8020 objects after the block
        self.assertEqual(b.moved(0x84c696fc), 0x11907afc)   # the engine
        self.assertEqual(b.moved(0x84c69799), 0x11907b99)   # a byte read keeps its odd address
        with self.assertRaises(ValueError):
            dm.check_blocks([dm.MIX_BUSES, b._replace(to=0x11906d20)])   # overlaps the buses
        with self.assertRaises(ValueError):
            dm.check_blocks([b._replace(to=0x11906d90)])                  # not 32-byte aligned
        with self.assertRaises(ValueError):
            dm.check_blocks([b._replace(to=0x11907000)])                  # past the free part of bank B

    def test_the_data_symbols_follow_the_capability(self):
        stock = dm.symbols(self.profile, set())
        self.assertEqual(stock, dm.SYMBOLS)
        self.assertEqual(dm.symbols(self.profile, {'block_trims', 'output_slack'}), stock)
        moved = dm.symbols(self.profile, {'fast_memory'})
        self.assertEqual(moved['stock_mix_buses'], 0x11905ba4)
        self.assertEqual(moved['stock_engine_state'], 0x11906d9c)
        self.assertEqual(moved['stock_audio_engine'], 0x11907afc)
        self.assertEqual(moved['stock_audio_tempo'], 0x11907c24)
        self.assertEqual(moved['stock_fx1_bus'], 0x11906140)
        self.assertEqual(moved['stock_fx2_bus'], 0x11906340)
        for name, address in dm.SYMBOLS.items():
            self.assertEqual(moved[name], next(b.moved(address) for b in dm.BLOCKS.values() if b.start <= address < b.end))

    def test_protected_sites_only_for_their_move_edits(self):
        from tooling.pipeline import check_patch_boundaries
        check_patch_boundaries(self.profile, len(self.profile['patches']))
        moves = {int(p['address'], 16): i for i, p in enumerate(self.profile['patches']) if p['kind'] == 'move'}
        self.assertTrue(set(dm.PROTECTED_SITES) <= set(moves))
        for p in self.profile['patches']:
            if int(p['address'], 16) in dm.PROTECTED_SITES:
                # Only the immediate (bytes 2..5) changes; opcode and tail stay.
                b, a = bytes.fromhex(p['before']), bytes.fromhex(p['after'])
                self.assertEqual((b[:2], b[6:]), (a[:2], a[6:]))
        # Any other edit kind at those sites, or a move edit elsewhere in protected code, is refused.
        for change in (dict(kind='heap'), dict(address='0x11a02654')):
            altered = copy.deepcopy(self.profile)
            altered['patches'][moves[0x11a02652]].update(change)
            with self.subTest(change=change), self.assertRaises(ValueError):
                check_patch_boundaries(altered, len(altered['patches']))

    def test_altered_edits_records_or_symbols_are_rejected(self):
        moves = [i for i, p in enumerate(self.profile['patches']) if p['kind'] == 'move']
        for index, change in ((moves[0], dict(after='09da90116c9e0000')), (moves[2], dict(after='00d89011649e0000')),
                              (moves[-1], dict(address='0x8d512770')), (moves[5], dict(move='other')),
                              (moves[7], dict(service='block_trims'))):
            altered = copy.deepcopy(self.profile)
            altered['patches'][index].update(change)
            with self.subTest(index=index, change=change), self.assertRaises(ValueError):
                dm.check_profile(altered)
        altered = copy.deepcopy(self.profile)
        del altered['patches'][moves[3]]
        with self.assertRaises(ValueError):
            dm.check_profile(altered)
        for change in (dict(to='0x11905ba8'), dict(bytes=4512), dict(name='engine_state'), dict(name='other'),
                       dict(service='idle')):
            altered = copy.deepcopy(self.profile)
            altered['data_moves'][0].update(change)
            with self.subTest(change=change), self.assertRaises(ValueError):
                dm.check_profile(altered)
        for change in (dict(stock_fx1_bus='0x84caa144'), dict(other='0x84caa140')):
            altered = copy.deepcopy(self.profile)
            altered['data_symbols'].update(change)
            with self.subTest(change=change), self.assertRaises(ValueError):
                dm.check_profile(altered)

    def test_decode_and_encode(self):
        raw = bytes.fromhex('09daca8440a70000')
        opcode, value = dm.decode('load', raw)
        self.assertEqual(value, 0x84caa740)
        self.assertEqual(dm.encode('load', opcode, 0x11906740).hex(), '09da901140670000')
        opcode, value = dm.decode('store', bytes.fromhex('00d8ca84649e0002'))
        self.assertEqual((value, dm.encode('store', opcode, 0x11905e64).hex()), (0x84ca9e64, '00d89011645e0002'))
        # The audited absolute forms: 32-bit loads/stores, halfword loads/stores of .L/.H halves.
        for raw, value, moved in (('00d8c6849c890000', 0x84c6899c, '00d890119c6d0000'),   # R0 = [abs]
                                  ('00d8c6849c890200', 0x84c6899c, '00d890119c6d0200'),   # R2 = [abs]
                                  ('00d8c6849c890202', 0x84c6899c, '00d890119c6d0202'),   # [abs] = R2
                                  ('00d8c684408a0106', 0x84c68a40, '00d89011406e0106'),   # W [abs] = R1.L
                                  ('00d8c6843c8a400e', 0x84c68a3c, '00d890113c6e400e'),   # W [abs] = R0.H
                                  ('00d8c6843c8a020c', 0x84c68a3c, '00d890113c6e020c')):  # R2.L = W [abs]
            opcode, v = dm.decode('abs', bytes.fromhex(raw))
            self.assertEqual((v, dm.encode('abs', opcode, dm.ENGINE_STATE.moved(v)).hex()), (value, moved))
        for form, raw in (('load', 'e1da...'), ('load', '09dbca8440a70000'), ('store', '00d8ca84649e0000'),
                          ('abs', '00d8c6849c890004'),     # a tail no audited site uses
                          ('abs', '00d8c6843d8a020c'),     # a halfword load from an odd address
                          ('abs', '00d8c6843e8a0000'),     # a 32-bit load from a 2-aligned address
                          ('abs', '09dac6843c8f0000')):    # an immediate load is not an absolute access
            with self.subTest(raw=raw), self.assertRaises(ValueError):
                dm.decode(form, bytes.fromhex(raw.replace('.', '0')))

    def test_scan_finds_every_constant_form(self):
        code = (bytes.fromhex('09daca8440a70000') + struct.pack('<I', 0x84ca9f40) +
                struct.pack('<4H', 0xe14a, 0x84ca, 0xe10a, 0xa140) + bytes(8))
        image = header(0x5004, 0x11a00000, 0, 16 + 16 + len(code) + 16) + header(4, 0x8d000000, len(code), 0) + code
        image += header(0x8004, 0x11a00000, 0, 0)
        found = {(k, a, v) for k, a, v in dm.scan(image, [(dm.MIX_BUSES.start, dm.MIX_BUSES.end)])}
        self.assertEqual(found, {('Q', 0x8d000002, 0x84caa740), ('W', 0x8d000008, 0x84ca9f40),
                                 ('S', 0x8d00000c, 0x84caa140)})

    @unittest.skipUnless(os.environ.get('OPXY_TEST_STOCK_OS'), 'Stock OS image not supplied')
    def test_stock_holds_no_other_constant_into_the_blocks(self):
        stock = Path(os.environ['OPXY_TEST_STOCK_OS']).read_bytes()
        moved = dm.stock_with_moves(stock, self.profile)
        for b in (dm.MIX_BUSES, dm.ENGINE_STATE):
            with self.subTest(block=b.name):
                before = sorted(a for k, a, _ in dm.scan(stock, [(b.start, b.end)]))
                # Every hit is the immediate of an audited site (2 bytes into the 64-bit form), nothing else.
                self.assertEqual(before, sorted(s + 2 for s, _ in b.sites))
                self.assertEqual(dm.scan(moved, [(b.start, b.end)]), [])
        records = ldr(stock)
        for p in dm.edits(self.profile):
            self.assertEqual(mapped_offset(records, int(p['address'], 16), 8), int(p['file_offset'], 16))
        # Nothing in stock forms an address in the free part of bank B, and no loader record writes it.
        self.assertEqual(dm.scan(stock, [(dm.BANK_B_FREE[0], dm.BANK_B_FREE[1])]), [])
        self.assertFalse([r for r in records if r['target'] < dm.BANK_B_FREE[1] and dm.BANK_B_FREE[0] < r['target'] + r['count']])
        # The engine block is zero in the loaded image: inside stock's BSS zero-fill record, in no data record.
        b = dm.ENGINE_STATE
        covering = [r for r in records if r['target'] < b.end and b.start < r['target'] + r['count']]
        self.assertEqual([(r['fill'], r['argument']) for r in covering], [(True, 0)])

    def test_sdk_source_names_moved_data_only_through_the_symbols(self):
        # A raw literal in a block keeps reading the old range when fast_memory moves it. Only the
        # deprecated idle send hook keeps its own (fast_memory refuses idle).
        self.assertEqual(sorted((path, text) for path, _line, text in dm.raw_references()),
                         [('sdk/platform/opxy-1.2.1/audio/SendFx.cpp', 'OPXY_STOCK_AT(kLeft, 84ca9f40'),
                          ('sdk/platform/opxy-1.2.1/audio/SendFx.cpp', 'OPXY_STOCK_AT(kRight, 84caa040'),
                          ('sdk/platform/opxy-1.2.1/audio/SendFx.cpp', 'OPXY_STOCK_AT(kTempo, 84c69824')])

    def test_a_raw_literal_in_a_block_is_found(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            (root / 'sdk').mkdir()
            (root / 'sdk/a.cpp').write_text(
                '// 0x84caa140 in a comment is fine\n'
                'int* fine = stock_fx1_bus;\n'
                'int* raw = (int*)0x84caa340u;\n'
                'int* outside = (int*)0x84cab000;\n'
                'u32 named = OPXY_STOCK(84caa140);\n')
            (root / 'sdk/b.s').write_text('    P0.H = 0x84c6; P0.L = 0x9700;\n    P1.H = 0x84cb;\n'
                                          '    P2.L = stock_mix_buses + 0x59c; P2.H = stock_mix_buses + 0x59c;\n'
                                          '    P1.H = stock_84cab000; P1.L = stock_84cab000;\n')
            # A stock symbol in a block (runtime/StockSymbol.hpp OPXY_STOCK) still names the old range.
            self.assertEqual(dm.raw_references(root), [('sdk/a.cpp', 3, '0x84caa340u'), ('sdk/a.cpp', 5, 'OPXY_STOCK(84caa140'),
                                                       ('sdk/b.s', 1, '.H = 0x84c6')])
            self.assertEqual(dm.raw_references(root, named=False), [('sdk/a.cpp', 3, '0x84caa340u'), ('sdk/b.s', 1, '.H = 0x84c6')])

    def test_every_literal_form_of_a_block_address_is_found(self):
        # Each form names 0x84caa140 (the FX I bus) or a block's high half without a data symbol.
        cxx = ['0x84caa140U', '0x84caa140UL', '0x84caa140ul', '0X84CAA140', '2227871040', '2227871040u',
               "0x84ca'a140", '(0x84ca << 16) | 0xa140', '0x84ca9ba0 + 0x5a0', '0x84caa000 + 0x140', '0x84ca << 16',
               '0b10000100110010101010000101000000', '020462520500', '0x84ca * 0x10000 + 0xa140', '0x84ca0000 ^ 0xa140',
               '0x84ca * 0x10000', '0x84ca * 65536', '-2067096256', '~0x7b355ebfu']
        asm = ['P0.H = 0x84ca;', 'P0.H = 33994;', 'P0.h = 0X84CA;', 'P0.H = 0x84c6;', 'P0.H = -31542;']
        # A block's high half in a C++ inline asm string, and in a .s.in template.
        inline = ['asm("P0.H = 0x84ca;");']
        template = ['P0.H = 0x84ca;  /* @NAME@ */']
        for form in cxx + asm + inline + template:
            with self.subTest(form=form), tempfile.TemporaryDirectory() as folder:
                root = Path(folder)
                (root / 'sdk').mkdir()
                name = 'b.s' if form in asm else 'c.s.in' if form in template else 'a.cpp'
                (root / 'sdk' / name).write_text(('    ' + form + '\n') if form in asm + inline + template else
                                                  f'int* raw = reinterpret_cast<int*>({form});\n')
                found = dm.raw_references(root)
                self.assertEqual(len(found), 1, found)
                self.assertEqual(found[0][:2], ('sdk/' + name, 1))
        # Not addresses in a block: outside them, a high half not shifted, a symbol plus an offset, comments.
        for form in ['0x84cab000u', '0x84ca + 1', 'stock_fx1_bus', '-1', '~0u', 'x - 5', 'stock_mix_buses + 0x59c',
                     '0x84ca * 2', '/* 0x84caa140U */ 0', '08', "1'000"]:
            with self.subTest(form=form), tempfile.TemporaryDirectory() as folder:
                root = Path(folder)
                (root / 'sdk').mkdir()
                (root / 'sdk/a.cpp').write_text(f'int* fine = reinterpret_cast<int*>({form});\n')
                self.assertEqual(dm.raw_references(root), [])


if __name__ == '__main__':
    unittest.main()
