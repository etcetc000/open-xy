"""Four LFOs (multi_lfo) on stock’s instrument page: host doubles of both
roles, the companion round trip, and the reviewed stock call sites."""
import base64
import json
from pathlib import Path
import re
import subprocess
import tempfile
import unittest

from tooling import data_moves, native
from tooling.firmware import absolute_target, active_services, decode_branch
from tooling.pipeline import config
from test_extension_runtime import build_and_run, map_stock
from test_sample_services import HOST_CXX

ROOT = Path(__file__).resolve().parents[1]
PLATFORM = ROOT / 'sdk/platform/opxy-1.2.1/extension'
PROFILE = config()

# Each reviewed site: what stock does there and where the SDK takes it. The
# stock calls kept by the SDK's stubs are named by their stock target.
AUDIO_SITES = {
    '0x8c0b590a': ('sdk_lfo_dots', 0x8d51e918),
    '0x8d593b2c': ('sdk_multi_lfo_alt_step', 0x8d5936c0),
    '0x8d581d7c': ('sdk_lfo_sound_copy', 0x40201c4),
    '0x8d581f02': ('sdk_lfo_sound_paste', 0x8d4dc794),
    '0x8d4e5918': ('sdk_lfo_export_hook', 0x8c05589c),
    '0x8d4e35bc': ('sdk_lfo_import', 0x8d4e22d4),
    '0x8d5939b0': ('sdk_lfo_step_hook', 0x8d58781c),
    '0x8d597682': ('sdk_lfo_refresh', 0x8d4dc794),
    '0x8d581a5e': ('sdk_multi_lfo_pattern', 0x040201c4),
    '0x8d581ad8': ('sdk_multi_lfo_pattern', 0x040201c4),
    '0x8d5106e8': ('sdk_multi_lfo_aux_words', 0x8d518d94),
    '0x8d51072c': ('sdk_lfo_aux_restore', 0x8d518d36),
    '0x8d50f2f6': ('sdk_multi_lfo_aux_reset', 0x8d50f2c0),
    # Voice renderer in L1 (11a09308): its LFO-on gates before passes 0 and 1.
    '0x11a0953e': ('sdk_multi_lfo_a_pass0', None),
    '0x11a095f6': ('sdk_multi_lfo_a_pass1', None),
    '0x11a09bfc': ('sdk_multi_lfo_voice_restore', 0x8d518d36),
    '0x11a09f32': ('sdk_multi_lfo_reset', 0x8d5047fe),
    # Voice renderer 8d51b274.
    '0x8d51b3d8': ('sdk_multi_lfo_b_pass0', None),
    '0x8d51b520': ('sdk_multi_lfo_b_pass1', None),
    '0x8d51b8dc': ('sdk_multi_lfo_voice_restore', 0x8d518d36),
    '0x8d51bb9e': ('sdk_multi_lfo_reset', 0x8d5047fe),
    # The audio loop's track passes and restores.
    '0x8d510aac': ('sdk_multi_lfo_loop_pass2', None),
    '0x8d510c02': ('sdk_multi_lfo_loop_pass4', None),
    '0x8d512404': ('sdk_multi_lfo_loop_pass3', None),
    '0x8d512360': ('sdk_multi_lfo_restore_before', 0x8d518d36),
    '0x8d512372': ('sdk_multi_lfo_restore_after', 0x8d518d36),
    '0x8d50e8b6': ('sdk_multi_lfo_reset', 0x8d5047fe),
    # Stock's telemetry call inside the evaluator.
    '0x11a04628': ('sdk_multi_lfo_telemetry', 0x8d4d68b8),
}
PAGE_SITES = {'0x8c0b12e4': 'sdk_page_turn', '0x8c08fa0c': 'sdk_page_aux_turn'}


def stock_call(address, before):
    """The stock target of a 4-byte relative or 8-byte absolute call, else None."""
    if len(before) == 4 and before[1] & 0xfe == 0xe2:
        target, call = decode_branch(address, before)
        return target if call else None
    return absolute_target(before) if len(before) == 8 and before[:2] == b'\x00\xde' else None


class MultiLfo(unittest.TestCase):
    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler')
    def test_fast_memory_routes_warm_start_and_full_restore_stack(self):
        for file in (False, True):
            with self.subTest(file=file), tempfile.TemporaryDirectory(prefix='lfo-memory-') as folder:
                map_stock(Path(folder))
                source = Path(folder) / 'fast.cpp'
                definitions = ''.join('#define ' + d[2:].replace('=', ' ') + '\n' for d in data_moves.LFO_DEFINES)
                source.write_text(definitions + ('#define OPXY_TEST_LFO_FILE\n' if file else '') +
                                  '#include "multi_lfo_fast.cpp"\n', encoding='utf-8')
                build_and_run(self, source, folder, (ROOT / 'tests/fixtures',))

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler')
    def test_display_packets_are_bounded_and_do_not_consume_machine_traffic(self):
        with tempfile.TemporaryDirectory(prefix='lfo-display-') as tmp:
            folder = Path(tmp)
            # Keep the native service and actual wire codec. Supply host doubles
            # for the device clock, queue, selected track and machine registry.
            transport = PLATFORM.parent / 'telemetry'
            (folder / 'telemetry').mkdir()
            for header in ('AudioTransportNative.hpp', 'telemetry/XyStock.hpp'):
                (folder / header).touch()
            (folder / 'TelemetryNative.cpp').write_bytes((transport / 'TelemetryNative.cpp').read_bytes())
            build_and_run(self, ROOT / 'tests/fixtures/multi_lfo_display.cpp', folder, (transport,))

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
    def test_binary_dots_all_types_selections_enable_masks_and_frame_bounds(self):
        with tempfile.TemporaryDirectory(prefix='lfo-dots-') as tmp:
            folder = Path(tmp)
            map_stock(folder)
            build_and_run(self, ROOT / 'tests/fixtures/multi_lfo_dots.cpp', folder)

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
    def test_synth_preset_property_and_ordinary_preset_fallback(self):
        with tempfile.TemporaryDirectory(prefix='lfo-presets-') as tmp:
            folder = Path(tmp)
            map_stock(folder)
            build_and_run(self, ROOT / 'tests/fixtures/multi_lfo_presets.cpp', folder)

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
    def test_off_until_an_extension_brings_memory_and_one_task_at_a_time(self):
        with tempfile.TemporaryDirectory(prefix='lfo-room-') as folder:
            build_and_run(self, ROOT / 'tests/fixtures/multi_lfo_room.cpp', folder)

    def test_fast_storage_is_outside_all_reviewed_data_moves(self):
        blocks = data_moves.enabled(PROFILE)
        self.assertEqual((data_moves.LFO_ORIGINALS, data_moves.LFO_TAGS, data_moves.LFO_DEPTH),
                         (0x119059a8, 0x11907ec0, 96))
        with self.assertRaisesRegex(ValueError, 'overlapping'):
            data_moves.check_blocks([data_moves.MIX_BUSES._replace(to=data_moves.LFO_ORIGINALS)])
        for start, size in ((0x119059a8, 384), (0x11907ec0, 192)):
            self.assertGreaterEqual(start, data_moves.BANK_B_FREE[0])
            self.assertLessEqual(start + size, data_moves.BANK_B_FREE[1])
            for block in blocks:
                self.assertTrue(start + size <= block.to or start >= block.to + block.end - block.start)
        hooks = (PLATFORM / 'multi_lfo_hooks.s').read_text(encoding='utf-8')
        self.assertIn('P0.H = sdk_multi_lfo_gates;', hooks)
        self.assertIn('P0.L = sdk_multi_lfo_gates;', hooks)

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
    def test_lfos_run_through_stock_code_restore_last_in_first_out_and_swap_at_a_block(self):
        with tempfile.TemporaryDirectory(prefix='multi-lfo-') as folder:
            build_and_run(self, ROOT / 'tests/fixtures/multi_lfo.cpp', folder)

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
    def test_lfo_left_keeps_running_through_a_swap_even_when_its_messages_are_lost(self):
        with tempfile.TemporaryDirectory(prefix='multi-lfo-swap-') as folder:
            build_and_run(self, ROOT / 'tests/fixtures/multi_lfo_swap.cpp', folder)

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
    def test_copies_round_trip_through_the_project_companion(self):
        import os
        from test_projects import host_writer
        with tempfile.TemporaryDirectory(prefix='lfo-companion-') as directory:
            folder = Path(directory)
            flags = ("-DOPXY_MULTI_LFO",)
            writer, reader = host_writer(folder, flags=flags), host_writer(folder, 'project_load.cpp', flags)
            project = folder / 'song.xy'
            saved = subprocess.run([str(writer), str(project), '1'], capture_output=True, text=True, timeout=30,
                                   env=dict(os.environ, LFO='1'))
            self.assertEqual(saved.returncode, 0, saved.stderr)
            for mode in ('busy', 'clear', 'random'):
                reset = subprocess.run([str(writer), str(project), '1', mode], capture_output=True, text=True,
                                       timeout=30, env=dict(os.environ, LFO='1'))
                self.assertEqual(reset.returncode, 0, reset.stderr)
            companion = project.with_suffix('.oxy')
            document = json.loads(companion.read_bytes())
            section = document['sections']['open-xy.lfo-copies']
            self.assertEqual(section['version'], 4)
            data = base64.b64decode(section['copies'])
            self.assertEqual(len(data), 32 + 106)
            # Track 3 shows LFO 2: slot 0 holds LFO 1 (stock's), slot 1 LFO 3 (the duck).
            self.assertEqual(data[:32], bytes(4) + b"\x01" + bytes(27))
            at = 32
            self.assertEqual(data[at], 1)
            self.assertEqual(data[at + 1:at + 5], bytes([0, 1, 1, 11]))
            self.assertEqual(data[at + 36:at + 40], bytes([2, 1, 6, 100]))
            self.assertEqual(int.from_bytes(data[at + 43:at + 47], 'little', signed=True), -200)
            self.assertEqual(data[at + 71], 3)
            loaded = subprocess.run([str(reader), str(project), '1', 'lfo'], capture_output=True, text=True, timeout=30)
            self.assertEqual(loaded.returncode, 0, loaded.stderr)
            self.assertEqual(loaded.stdout.split(), ['show:2,1', 'lfo:2,0,0,1,1,11,12,13,14,15,16,17,18',
                                                     'lfo:2,1,2,1,6,100,-200,300,0,5,6,7,-8'])
            self.assertEqual(list(document['sections']), sorted(document['sections']))
            # A zero-valued, off fourth slot survives without changing any legacy bytes.
            self.assertNotIn('assigned', section)
            zero = folder / 'zero.xy'
            subprocess.run([str(writer), str(zero), '1'], check=True, capture_output=True, timeout=30,
                           env=dict(os.environ, LFO='1', LFO_ZERO='1'))
            zero_file = zero.with_suffix('.oxy')
            zero_doc = json.loads(zero_file.read_bytes())
            extra = zero_doc['sections']['open-xy.lfo-copies']
            self.assertEqual(extra['copies'], section['copies'])
            self.assertEqual(base64.b64decode(extra['assigned']), bytes(16) + bytes([8]) + bytes(111))
            def read_zero():
                return subprocess.run([str(reader), str(zero), '1', 'lfo'], check=True, capture_output=True,
                                      text=True, timeout=30).stdout.split()
            self.assertEqual(read_zero(), ['pool:2,8'] + loaded.stdout.split())
            # Read an optional field before copies too. Ignore truncated or oversized masks.
            zero_file.write_text(json.dumps(zero_doc, sort_keys=True))
            self.assertEqual(read_zero(), ['pool:2,8'] + loaded.stdout.split())
            for length in (127, 129):
                extra['assigned'] = base64.b64encode(bytes([255]) * length).decode()
                zero_file.write_text(json.dumps(zero_doc))
                self.assertEqual(read_zero(), loaded.stdout.split())
            # All 256 rows and 60 KiB of other sections fit together. This
            # also checks the parser consumes inactive rows in track order.
            dense = json.loads(companion.read_bytes())
            rows = bytes([255] * 32) + data[32:] * 256
            # Maximal hidden-lock pool spread over all 256 patterns.
            fields = b''.join(((k // 3 << 5) | ((k % 3) << 3)).to_bytes(2, 'little') + b'\x01\x00'
                              for k in range(32))
            tail = b''.join(bytes((i, 32, 0)) + fields for i in range(256))
            dense['sections']['open-xy.lfo-copies'] = dict(version=5, copies=base64.b64encode(rows + tail).decode())
            dense['padding'] = 'x' * (60 * 1024)
            companion.write_text(json.dumps(dense), encoding='utf-8')
            self.assertGreater(companion.stat().st_size, 64 * 1024)
            full = subprocess.run([str(reader), str(project), '1', 'lfo'], capture_output=True, text=True, timeout=30)
            self.assertEqual(full.returncode, 0, full.stderr)
            self.assertIn('show:15,1', full.stdout.split())
            self.assertEqual(full.stdout.count('show:'), 16)
            # A later sections object supersedes all earlier entries.
            last = dict(document['sections'])
            del last['open-xy.lfo-copies']
            duplicate = json.dumps(document)[:-1] + ', "sections": ' + json.dumps(last) + '}'
            companion.write_text(duplicate, encoding='utf-8')
            loaded = subprocess.run([str(reader), str(project), '1', 'lfo'], capture_output=True, text=True, timeout=30)
            self.assertEqual((loaded.returncode, loaded.stdout.strip()), (0, ''))
            # Version 1 (the first test build's): LFO 1 shown, slot c holding LFO c + 2.
            v1 = bytearray(8 * 3 * 34)
            v1[(2 * 3 + 1) * 34:(2 * 3 + 1) * 34 + 3] = bytes([1, 6, 9])
            document['sections']['open-xy.lfo-copies'] = {'copies': base64.b64encode(bytes(v1)).decode(), 'version': 1}
            companion.write_text(json.dumps(document, indent=2), encoding='utf-8')
            loaded = subprocess.run([str(reader), str(project), '1', 'lfo'], capture_output=True, text=True, timeout=30)
            self.assertEqual(loaded.returncode, 0, loaded.stderr)
            self.assertEqual(loaded.stdout.split(), ['lfo:2,1,2,1,6,9,0,0,0,0,0,0,0'])
            # A version-2 section of version 1's length is not whole: nothing loads.
            document['sections']['open-xy.lfo-copies']['version'] = 2
            companion.write_text(json.dumps(document, indent=2), encoding='utf-8')
            loaded = subprocess.run([str(reader), str(project), '1', 'lfo'], capture_output=True, text=True, timeout=30)
            self.assertEqual((loaded.returncode, loaded.stdout.strip()), (0, ''))
            # Without copies the section is left out, and a load clears what was set.
            plain = folder / 'plain.xy'
            self.assertEqual(subprocess.run([str(writer), str(plain), '1'], timeout=30).returncode, 0)
            self.assertNotIn('open-xy.lfo-copies', json.loads(plain.with_suffix('.oxy').read_bytes())['sections'])
            loaded = subprocess.run([str(reader), str(plain), '1', 'lfo'], capture_output=True, text=True, timeout=30)
            self.assertEqual((loaded.returncode, loaded.stdout.strip()), (0, ''))
            # A failed load keeps the copies the GUI had.
            loaded = subprocess.run([str(reader), str(project), '0', 'lfo'], capture_output=True, text=True, timeout=30)
            self.assertEqual(loaded.returncode, 0, loaded.stderr)
            self.assertEqual(loaded.stdout.split(), ['lfo:0,0,1,1,0,1,1,1,1,1,1,1,1'])

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler')
    def test_shift_turn_on_eight_instrument_tracks_and_receiver_forwarding(self):
        with tempfile.TemporaryDirectory(prefix='lfo-control-') as folder:
            map_stock(Path(folder))
            build_and_run(self, ROOT / 'tests/fixtures/multi_lfo_control.cpp', folder)

    def test_every_site_holds_the_reviewed_stock_bytes(self):
        sites = {p['address']: p for p in PROFILE['patches'] if p.get('service') == 'multi_lfo'}
        self.assertEqual(set(sites), set(AUDIO_SITES) | set(PAGE_SITES))
        for address, (symbol, target) in AUDIO_SITES.items():
            patch = sites[address]
            with self.subTest(address=address):
                self.assertEqual((patch['kind'], patch['symbol'], patch['call'], patch['service']),
                                 ('hook', symbol, True, 'multi_lfo'))
                before = bytes.fromhex(patch['before'])
                self.assertEqual(stock_call(int(address, 16), before), target)
        for address, symbol in PAGE_SITES.items():
            patch = sites[address]
            with self.subTest(address=address):
                self.assertEqual((patch['symbol'], patch['call'], patch['length'], patch['service']),
                                 (symbol, False, 8, 'multi_lfo'))
                # LINK, then the register push the trampoline replays.
                self.assertEqual(patch['before'][:4], '00e8')
        # The build checks each site's bytes against the stock image (tooling.firmware).

    def test_trampolines_replay_the_bytes_they_replace(self):
        source = (PLATFORM / 'page_layer_hooks.s').read_text(encoding='utf-8')
        for address, symbol in PAGE_SITES.items():
            resume = int(address, 16) + 8
            stub = symbol.replace('sdk_page_', 'sdk_page_stock_')
            body = re.search(stub + r':\n(.*?)\.size', source, re.S)
            self.assertIsNotNone(body, stub)
            self.assertIn(f'P0.H = stock_{resume:08x}; P0.L = stock_{resume:08x};', body.group(1))
        loop = (PLATFORM / 'multi_lfo_hooks.s').read_text(encoding='utf-8')
        # Pass 3's fallback rejoins the loop where stock's taken branch went.
        self.assertIn('R0.H = stock_8d510ca0;', loop)
        self.assertIn('R0.L = stock_8d510ca0;', loop)

    def test_muted_tracks_skip_the_hook_frame_but_pending_edits_wake_pass_two(self):
        source = (PLATFORM / 'multi_lfo_hooks.s').read_text(encoding='utf-8')
        gate_body = source.split('.macro VOICE_GATE', 1)[1].split('.endm', 1)[0]
        self.assertIn('R0 = B[P0 + 12] (Z);', gate_body)
        copies = source.split('.macro VOICE_COPIES', 1)[1].split('.endm', 1)[0]
        enabled, muted = copies.split('1:\n', 1)
        self.assertIn('R0 = B[P1] (Z);\n    CC = R0 == 0;\n    IF CC JUMP 1f;', enabled)
        self.assertIn('LINK 12;', enabled)
        self.assertNotIn('HOOK_SAVE', enabled)
        self.assertIn(r'CALL sdk_multi_lfo_voice\pass;', enabled)
        self.assertIn('UNLINK;\n    \\result = R0;\n    JUMP 2f;', enabled)
        self.assertIn('HOOK_SAVE', muted)
        self.assertIn(r'CALL sdk_multi_lfo_voice\pass;', muted)
        self.assertIn('HOOK_RESULT_R3 R0', muted)
        self.assertIn('HOOK_RESTORE', muted)
        for name, _ in AUDIO_SITES.values():
            if '_pass' not in name:
                continue
            with self.subTest(name=name):
                body = source.split(name + ':\n', 1)[1].split('.size', 1)[0]
                track = '_loop_' in name
                fast, active = body.split('TRACK_PASS' if track else 'VOICE_COPIES', 1)
                gate = fast.strip().splitlines()[0]
                self.assertIn('TRACK_GATE' if track else 'VOICE_GATE', gate)
                if track:
                    self.assertTrue(gate.endswith({'2': 'R0, 1', '3': 'R0', '4': 'R1'}[name[-1]]))
                    self.assertIn('SINGLE_TRACK ' + name[-1], fast)
                else:
                    voice = 'R6' if '_a_pass' in name else 'R5'
                    self.assertIn(f'SINGLE_VOICE {voice}, {name[-1]}', fast)
                    result = 'R3' if name.endswith('pass1') else ('R7' if '_a_' in name else 'R4')
                    self.assertEqual(active.strip().splitlines()[0], f'{voice}, {name[-1]}, {result}')
                    self.assertEqual('SKIP 4' in active, name.endswith('a_pass0'))
                    self.assertEqual('SKIP 2' in active, name.endswith('a_pass1'))
                    if name.endswith('a_pass0'):
                        self.assertIn('SKIP 4', fast)
                if name.endswith('pass3'):
                    self.assertIn('[FP - 0x4c] = R3;', fast)
                    self.assertIn('JUMP .Lpass3_resume;', fast)
                else:
                    self.assertIn('RTS;', fast)
                    self.assertEqual('SKIP 2' in fast, '_a_pass' in name)

    def test_services_link_only_with_an_extension_that_uses_them(self):
        services = PROFILE['services']
        self.assertEqual(services['multi_lfo'], ['multi_lfo'])
        for unit in ('multi_lfo_audio', 'multi_lfo_audio_stock', 'multi_lfo_hooks', 'multi_lfo_send',
                     'multi_lfo_state', 'multi_lfo_frame', 'multi_lfo_recall', 'multi_lfo_dots', 'multi_lfo_presets', 'multi_lfo_control', 'page_layer_hooks'):
            self.assertEqual(native.UNIT_SERVICES[unit], 'multi_lfo')
        from tooling.firmware import hook_symbol
        receiver = next(p for p in PROFILE['patches'] if p.get('address') == '0x8d5b145e')
        for users in ([], ['master_filter'], ['deviceIdentity'], ['sampleStudio'], ['tape']):
            enabled = active_services(PROFILE, users + ['multi_lfo'])
            self.assertTrue({'parameter_receive', 'extensions', 'multi_lfo', 'control_or_lfo',
                             'telemetry', 'audio_tick'} <= enabled)
            self.assertEqual(hook_symbol(receiver, enabled), 'sdk_lfo_receive')
            self.assertNotIn('multi_lfo', active_services(PROFILE, users))

    def test_a_selection_without_an_aux_machine_links(self):
        # The unit is compiled once for the collection, so it names the aux service's symbol in every selection.
        fallbacks = native.service_fallbacks(active_services(PROFILE, ['multi_lfo', 'auxTrack']))
        self.assertEqual(fallbacks['aux']['sdk_lfo_aux_publish'], 'kit_absent')
        self.assertNotIn('sdk_lfo_aux_publish', native.service_fallbacks(active_services(PROFILE, ['auxTrack']))['aux'])
        self.assertIn('auxTrack', native.LOADER_BASE_USERS)  # where it can be off, and calls it


if __name__ == '__main__':
    unittest.main()
