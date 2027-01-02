"""The extension runtime, its generated registry and the 1.2.1 adapter, without a device.

Extensions live in their own folders and repositories, with their own tests
(sdk.py test --extension). The SDK's probe extension (tests/fixtures/extension_probe)
exercises the adapter here.
"""
from tooling import platform_files
import os
from pathlib import Path
import subprocess
import tempfile
import unittest
from platform_fixture import copy_unit
from test_sample_services import HOST_CXX
from tooling.language import PORTABLE_STD

ROOT = Path(__file__).resolve().parents[1]
PLATFORM = ROOT / 'sdk/platform/opxy-1.2.1'
PROBE = ROOT / 'tests/fixtures/extension_probe'


def build_and_run(test, source, folder, includes=()):
    """Compile one host test program with the SDK's include paths and run it."""
    hidden = dict(creationflags=subprocess.CREATE_NO_WINDOW) if os.name == 'nt' else {}
    binary = Path(folder) / ('test.exe' if os.name == 'nt' else 'test')
    command = [HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Wextra', '-Werror',
               *('-I' + str(path) for path in (folder, *includes, ROOT / 'sdk/include', ROOT / 'sdk/platform', *platform_files.INCLUDES)),
               str(source), '-o', str(binary)]
    built = subprocess.run(command, capture_output=True, text=True, timeout=120, **hidden)
    test.assertEqual(built.returncode, 0, built.stdout + built.stderr)
    ran = subprocess.run([str(binary)], capture_output=True, text=True, timeout=30, **hidden)
    test.assertEqual(ran.returncode, 0, f'{source.name}: check failed at line {ran.returncode}\n{ran.stdout}{ran.stderr}')


def map_stock(folder):
    stock = (PLATFORM / 'runtime/Stock.hpp').read_text()
    stock = stock.replace('typedef __UINTPTR_TYPE__ Address;',
                          'typedef __UINTPTR_TYPE__ Address;\nAddress host_stock_address(Address);')
    for pointer in ('T*', 'const volatile u32*', 'const volatile unsigned char*'):
        stock = stock.replace('reinterpret_cast<' + pointer + '>(address)',
                              'reinterpret_cast<' + pointer + '>(host_stock_address(address))')
    (folder / 'Stock.hpp').write_text(stock)


class KeyQueueHook(unittest.TestCase):
    def test_queued_event_keeps_absolute_call_and_exact_nop_padding(self):
        from tooling.firmware import hook_instruction, hook_target
        from tooling.pipeline import config
        patch = next(p for p in config()['patches'] if p.get('symbol') == 'sdk_extensions_key_queue')
        self.assertEqual(patch['length'], 12)
        target = 0x8d450380
        encoded = hook_instruction(patch, target)
        self.assertEqual(hook_target(patch, encoded), (target, True))
        for bad in (encoded[:-2], encoded + b'\0\0', encoded[:-1] + b'\1'):
            with self.assertRaises(ValueError):
                hook_target(patch, bad)
        with self.assertRaises(ValueError):
            hook_instruction(dict(patch, call=False), target)


@unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
class Runtime(unittest.TestCase):
    def run_fixture(self, name, prepare=None):
        with tempfile.TemporaryDirectory(prefix='extension-test-') as folder:
            if prepare:
                prepare(Path(folder))
            build_and_run(self, ROOT / 'tests/fixtures' / (name + '.cpp'), folder)

    def test_double_tap_without_holds_chords_or_repeats(self):
        self.run_fixture('double_tap')

    def test_claimed_chords_preserve_stock_controls_and_balanced_releases(self):
        self.run_fixture('extension_controls')

    def test_checkpoint_storage_round_trip_capacity_and_malformed_runs(self):
        self.run_fixture('checkpoint_storage')

    def test_checkpoint_actions_require_the_chord_owner_and_current_context(self):
        self.run_fixture('checkpoint_runtime')

    def test_checkpoint_control_state_and_aux_presence(self):
        self.run_fixture('checkpoint_control')

    def test_scene_checkpoint_stock_boundaries_and_recovery(self):
        def prepare(folder):
            stock = (PLATFORM / 'runtime/Stock.hpp').read_text().replace('typedef __UINTPTR_TYPE__ Address;',
                'typedef __UINTPTR_TYPE__ Address;\nAddress host_stock_address(Address);')
            for pointer in ('T*', 'const volatile u32*', 'const volatile unsigned char*'):
                stock = stock.replace('reinterpret_cast<' + pointer + '>(address)',
                    'reinterpret_cast<' + pointer + '>(host_stock_address(address))')
            (folder / 'Stock.hpp').write_text(stock)
            (folder / 'Checkpoint.cpp').write_text((PLATFORM / 'project/Checkpoint.cpp').read_text())
        self.run_fixture('checkpoint', prepare)
        self.run_fixture('checkpoint_lfo', prepare)

    def test_confirm_lets_a_second_press_through_within_its_window(self):
        self.run_fixture('confirm')

    def test_extension_observers_order_and_write_ownership(self):
        self.run_fixture('extension_runtime')

    def test_loop_bars_grant_validation_and_ending(self):
        self.run_fixture('extension_loop_runtime')

    def test_bar_loop_hooks_fold_split_and_end_with_stock_doubles(self):
        def prepare(folder):
            map_stock(folder)
            copy_unit(folder, 'ExtensionLoop.cpp')
        self.run_fixture('extension_loop', prepare)

    def test_settings_rows_reach_their_extension_once_per_change(self):
        self.run_fixture('extension_settings_runtime')

    def test_settings_pages_follow_stocks_with_their_rows_and_saved_values(self):
        def prepare(folder):
            map_stock(folder)
            copy_unit(folder, 'ExtensionSettings.cpp')
        self.run_fixture('extension_settings', prepare)

    def test_input_monitor_envelope_and_audio_scratch(self):
        def prepare(folder):
            stock = (PLATFORM / 'runtime/Stock.hpp').read_text().replace(
                'typedef __UINTPTR_TYPE__ Address;',
                'typedef __UINTPTR_TYPE__ Address;\nAddress host_stock_address(Address);')
            for pointer in ('T*', 'const volatile u32*', 'const volatile unsigned char*'):
                stock = stock.replace('reinterpret_cast<' + pointer + '>(address)',
                                      'reinterpret_cast<' + pointer + '>(host_stock_address(address))')
            (folder / 'Stock.hpp').write_text(stock)
            (folder / 'InputMonitorAudio.cpp').write_text((PLATFORM / 'extension/InputMonitorAudio.cpp').read_text())
        self.run_fixture('input_monitor_audio', prepare)

    def test_input_monitor_reuses_stock_send_popup_and_animation(self):
        def prepare(folder):
            stock = (PLATFORM / 'runtime/Stock.hpp').read_text().replace(
                'typedef __UINTPTR_TYPE__ Address;',
                'typedef __UINTPTR_TYPE__ Address;\nAddress host_stock_address(Address);')
            stock = stock.replace('reinterpret_cast<T*>(address)',
                                  'reinterpret_cast<T*>(host_stock_address(address))')
            (folder / 'Stock.hpp').write_text(stock)
            for name in ('InputMonitorUi.cpp', 'InputMonitorPopup.hpp'):
                copy_unit(folder, name)
        self.run_fixture('input_monitor_ui', prepare)

    def test_input_monitor_opt_in_persistence_and_lease(self):
        def prepare(folder):
            stock = (PLATFORM / 'runtime/Stock.hpp').read_text().replace(
                'typedef __UINTPTR_TYPE__ Address;',
                'typedef __UINTPTR_TYPE__ Address;\nAddress host_stock_address(Address);')
            for pointer in ('T*', 'const volatile u32*', 'const volatile unsigned char*'):
                stock = stock.replace('reinterpret_cast<' + pointer + '>(address)',
                                      'reinterpret_cast<' + pointer + '>(host_stock_address(address))')
            (folder / 'Stock.hpp').write_text(stock)
            copy_unit(folder, 'StockBrowser.hpp')
            (folder / 'InputMonitorStock.cpp').write_text((PLATFORM / 'extension/InputMonitorStock.cpp').read_text().replace(
                '#include "../ExtensionRuntime.hpp"', '#include <ExtensionRuntime.hpp>'))
        self.run_fixture('input_monitor_controls', prepare)

    def test_generated_registry_omits_disabled_extensions_and_preserves_order(self):
        from tooling.extensions import Extension, generate_collection
        def prepare(folder):
            generate_collection(folder, [
                Extension('capture', PROBE, ('record_double_tap',), ('edit_notes',), {}),
                Extension('observer', PROBE, (), (), {}),
            ])
        self.run_fixture('extension_selection', prepare)

    def test_stock_adapter_events_keys_and_writes_with_the_probe_subscribed(self):
        from dataclasses import replace
        from tooling.extensions import extension_at, generate_collection, generate_extension
        def prepare(folder):
            map_stock(folder)
            copy_unit(folder, 'StockBrowser.hpp')
            (folder / 'InputMonitorStock.cpp').write_text((PLATFORM / 'extension/InputMonitorStock.cpp').read_text().replace(
                '#include "../ExtensionRuntime.hpp"', '#include <ExtensionRuntime.hpp>'))
            (folder / 'ExtensionStock.cpp').write_text((PLATFORM / 'extension/ExtensionStock.cpp').read_text().replace(
                '#include "../ExtensionRuntime.hpp"', '#include <ExtensionRuntime.hpp>'))
            copy_unit(folder, 'ExtensionLoop.cpp')
            # The probe also holds withholding claims here, to drive the key hook's
            # skip, and loop_bars, which links the bar_loop service (the sequencer view).
            probe = extension_at(PROBE)
            probe = replace(probe, motion=True, actions=probe.actions + ('loop_bars',),
                            claims=('record_double_tap', 'song_page_shift_m1', 'record_stop', 'bar_menu'))
            generate_collection(folder, [probe])
            generate_extension(folder, probe)
        self.run_fixture('extension_stock', prepare)

    def test_live_input_shift_controls_publish_complete_choices_to_audio(self):
        def prepare(folder):
            map_stock(folder)
            for name in ('StockBrowser.hpp', 'LiveInputMenu.cpp', 'LiveInputStock.cpp', 'AuxMenu.cpp'):
                copy_unit(folder, name)
        self.run_fixture('live_input', prepare)
