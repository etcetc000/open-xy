"""Shared native LFO selection, slot names and exact stock hook contracts."""
import copy
from dataclasses import replace
import os
from pathlib import Path
import tempfile
import unittest

from tooling.adapters import generate_synth_controls, generate_voice
from tooling.firmware import absolute_target, decode_branch
from tooling.formats import ldr, mapped_offset, sha
from tooling.pipeline import config
from machine_fixtures import fixture
from platform_fixture import copy_unit
from test_extension_runtime import build_and_run, map_stock
import test_sample_services as services


class Lfo(unittest.TestCase):
    run_fixture = services.SampleServices.run_fixture

    @unittest.skipUnless(services.HOST_CXX, 'No working host C++ compiler')
    def test_destinations_cycle_declared_slots_and_use_assigned_encoder_icons(self):
        self.run_fixture('lfo', ('sdk/platform/opxy-1.2.1/synth/Lfo.cpp',))

    @unittest.skipUnless(services.HOST_CXX, 'No working host C++ compiler')
    def test_value_and_random_pages_show_the_amp_tile(self):
        with tempfile.TemporaryDirectory() as directory:
            folder = Path(directory)
            map_stock(folder)
            copy_unit(folder, 'LfoIcon.cpp')
            build_and_run(self, services.ROOT / 'tests/fixtures/lfo_icon.cpp', folder)

    def test_metadata_includes_instrument_records_and_stable_slot_names(self):
        machines = [fixture(name) for name in ('probesynth', 'probesample', 'probefx')]
        definition = copy.deepcopy(machines[0].definition)
        for i in range(4):
            parameter = copy.deepcopy(definition['parameters'][i])
            parameter.update(id='extra' + str(i), label='Extra ' + str(i), control=(3, 3, 0, 2)[i])
            definition['parameters'].append(parameter)
        machines[0] = replace(machines[0], definition=definition)
        with tempfile.TemporaryDirectory() as directory:
            table = generate_synth_controls(directory, machines).read_text(encoding='utf-8')
            voice = generate_voice(directory, machines[0]).read_text(encoding='utf-8')
        self.assertIn('{probesynth_engine_id, probesynth_record_ready, 8, {0, 1, 2, 3, 3, 3, 0, 2}}', table)
        self.assertIn('{probesample_engine_id, probesample_record_ready, 3, {0, 1, 2}}', table)
        self.assertNotIn('probefx_record_ready', table)
        self.assertNotIn('sdk_synth_title_slot(', voice)
        self.assertIn('? labels[index] : ""', voice)

    @unittest.skipUnless(os.environ.get('OPXY_TEST_STOCK_OS'), 'Private stock input not supplied')
    def test_hooks_match_the_reviewed_stock_instructions(self):
        data = Path(os.environ['OPXY_TEST_STOCK_OS']).read_bytes()
        profile = config()
        self.assertEqual(sha(data), profile['stock_sha256'])
        expected = {
            0x8d53f828: ('sdk_lfo_range', 0x8d4d6f28),
            0x8d53fb18: ('sdk_lfo_range', 0x8d4d6f28),
            0x8d540afa: ('sdk_lfo_random_page', 0x8d4d6f28),
            0x8d543280: ('sdk_lfo_value_page', 0x8d4d6f28),
            0x8d5ad4ba: ('sdk_lfo_step', 0x8d5ad2e8),
            0x8d5ad59e: ('sdk_lfo_step', 0x8d5ad2e8),
            0x11a04260: ('sdk_lfo_audio', 0x8d518ec4),
            0x8d5466f6: ('sdk_synth_title', 0x8d506c4c),
            0x8d54023e: ('sdk_lfo_element_icon', 0x8d602114),
            0x8d541736: ('sdk_lfo_random_icon', 0x8d602114),
            0x8d543d92: ('sdk_lfo_value_icon', 0x8d602114),
            0x8d53ffb0: ('sdk_lfo_element_name', 0x8d4d7f88),
            0x8d53f888: ('sdk_lfo_element_initial_icon', None),
            0x8c0b2d54: ('sdk_lfo_cycle', 0x8d5acf28),
            0x8d54107e: ('sdk_lfo_label', 0x8d4d7f88),
            0x8d543970: ('sdk_lfo_label', 0x8d4d7f88),
            0x8d543982: ('sdk_lfo_value_draw', 0x8d51fe1c),
            0x8d541324: ('sdk_lfo_random_draw', 0x8d51fe1c),
        }
        seen = set()
        for patch in profile['patches']:
            address = int(patch['address'], 16)
            if address not in expected:
                continue
            offset = mapped_offset(ldr(data), address, patch['length'])
            before = data[offset:offset + patch['length']]
            self.assertEqual(before.hex(), patch['before'])
            self.assertEqual(offset, int(patch['file_offset'], 16))
            self.assertEqual(patch['symbol'], expected[address][0])
            self.assertTrue(patch['call'])
            if expected[address][1] is None:
                # Element stores the raw destination before calculating the
                # icon offset. The hook replays only that offset calculation.
                self.assertEqual(before.hex(), '504f79c20820b14f')
                self.assertEqual(data[offset - 8:offset].hex(), '07cc08c2a8b10000')
            else:
                target = absolute_target(before) if len(before) == 8 else decode_branch(address, before)[0]
                self.assertEqual(target, expected[address][1])
            seen.add(address)
        self.assertEqual(seen, set(expected))
        # The module decode is entered by a jump inside stock's helper, which only the
        # evaluator calls. The stub replays the displaced R1 = R2 >>> 8 and jumps back.
        decode = next(p for p in profile['patches'] if p.get('symbol') == 'sdk_lfo_group')
        self.assertEqual((decode['address'], decode['length'], decode['call'], decode.get('service')),
                         ('0x8d504b22', 4, False, None))
        offset = mapped_offset(ldr(data), 0x8d504b22, 4)
        self.assertEqual((offset, data[offset:offset + 4].hex()), (int(decode['file_offset'], 16), '82c6c203'))
        self.assertEqual(decode['before'], '82c6c203')
        # Pitch reads the first sample just before its hook. The stub replays the displaced
        # R1 = R7 * R0 (T) || R0 = [P5++], and returns to stock's own read of the pitch buffer.
        pitch = next(p for p in profile['patches'] if p.get('symbol') == 'sdk_lfo_pitch')
        self.assertEqual((pitch['address'], pitch['length'], pitch['call'], pitch.get('service')),
                         ('0x11a0439a', 8, True, None))
        offset = mapped_offset(ldr(data), 0x11a0439a, 8)
        self.assertEqual((offset, data[offset - 2:offset + 8].hex()),
                         (int(pitch['file_offset'], 16), '2890' + pitch['before']))
        self.assertEqual(data[offset + 8:offset + 16].hex(), '09da9011002c0000')
        # Table 84047998 sends group 4 there, and 840479b0 lists Value's four shapes: the last three
        # end by storing one sample at 11902b00.
        def words(address, count):
            at = mapped_offset(ldr(data), address, 4 * count)
            return [int.from_bytes(data[i:i + 4], 'little') for i in range(at, at + 4 * count, 4)]
        self.assertEqual(words(0x84047998, 6)[4], 0x11a04398)
        self.assertEqual(words(0x840479b0, 4), [0x8d504956, 0x8d5049c0, 0x8d5049f0, 0x8d504a18])
        for address in (0x8d5049e0, 0x8d504a08, 0x8d504a3e):
            at = mapped_offset(ldr(data), address, 8)
            self.assertEqual(data[at:at + 8].hex(), '00d89011002b0002')
        # The icon draws Element's tile: the page object its accessor returns, the group its binder
        # keeps at +0x2c, the matrix 8d51fe1c starts from, and the two methods of each node kind in it.
        for address, before in (
            (0x8d53f8ee, '00daeb84044d0000'),
            (0x8d53f762, '82ce07c0d8b2b9a0'),
            (0x8d51fe38, '0cda030834bf0000'),
        ):
            at = mapped_offset(ldr(data), address, 8)
            self.assertEqual(data[at:at + 8].hex(), before)
        for table, draw, forget in (
            (0x840c34d0, 0x8d5f0ddc, 0x8d5f0c90),
            (0x840c4d74, 0x8d5fa74c, 0x8d5fa9c4),
            (0x840c5158, 0x8d600a5c, 0x8d5f0c90),
        ):
            methods = words(table, 12)
            self.assertEqual((methods[2], methods[11]), (draw, forget))
        # The engine-group audio hook follows a store of the folded index.
        # The same scratch word is read later as publication argument R1.
        for address, before in (
            (0x11a04250, '00d8048450790202'),
            (0x11a04618, '00d8048450790100'),
            (0x11a04628, '00de4d8db8680000'),
        ):
            offset = mapped_offset(ldr(data), address, 8)
            self.assertEqual(data[offset:offset + 8].hex(), before)
