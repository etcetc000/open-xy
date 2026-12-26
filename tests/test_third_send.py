"""The third send, a send effect on Aux 5: its effect list, its extension key, its firmware
edits and its behaviour against stock boundary doubles."""
import copy
import dataclasses
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

from tooling import extensions, firmware, native, startup, stock_tables
from tooling.adapters import STOCK_CATALOG, catalog_defaults, generate_fx_object, generate_third_send_table, third_send_effects
from tooling.definitions import EFFECT_BUFFER_LIMIT
from tooling.firmware import active_services, hook_symbol, patch_active
from tooling.pipeline import ROOT, config
from tooling.stock_tables import THIRD_SEND_LIMIT
from test_sample_services import HOST_CXX
from machine_fixtures import fixture
from platform_fixture import copy_unit
from test_lock_handles import host_stock
from test_service_links import TOOLS, run

PLATFORM = ROOT / 'sdk/platform/opxy-1.2.1'
PROBE = ROOT / 'tests/fixtures/extension_probe'
# The third send's own edits, by symbol and address (service third_send).
OWN_HOOKS = {
    'sdk_third_send_call': 0x8d51234e, 'sdk_third_send_click': 0x8c08f7d2, 'sdk_third_send_shown': 0x8d5299a0,
    'sdk_third_send_find_inputs': 0x8d529730, 'sdk_third_send_find_inactive': 0x8d529742,
    'sdk_third_send_icons': 0x8d529a80, 'sdk_third_send_vector': 0x8d53b5ac,
    'sdk_third_send_effect': 0x8d53b5c0, 'sdk_third_send_name_call': 0x8d53b83e,
    # Stock's tests for FX I and II, so the keyboard plays through on send, and the track key.
    'sdk_third_send_forward_hook': 0x8d595280, 'sdk_third_send_record_hook': 0x8d596ed2,
    'sdk_third_send_minus_hook': 0x8c091a02, 'sdk_third_send_plus_hook': 0x8c091c32,
    'sdk_third_send_track_key_hook': 0x8c091fc8,
    # The mixer's send bars, FX III's while Shift + encoder 1 sets it.
    'sdk_third_send_masked_bars': 0x8d5464d8, 'sdk_third_send_selected_bars': 0x8d5464ec,
}
# The aux controller's sites it shares: address -> (service, the third send's stub, the aux stub).
SHARED = {
    0x8c08f540: ('aux_controller', 'sdk_third_send_page_hook', 'sdk_aux_page_hook'),
    0x8c08f610: ('aux_controller', 'sdk_third_send_shift_track_hook', 'sdk_aux_shift_track_hook'),
    0x8c08fd30: ('aux_controller', 'sdk_third_send_key_hook', 'sdk_aux_key_hook'),
    0x8c08f6ec: ('aux_menu', 'sdk_third_send_shift_m1_hook', 'sdk_aux_shift_m1_hook'),
    0x8c08fa14: ('aux_menu', 'sdk_third_send_turn_hook', 'sdk_aux_turn_hook'),
}
# Entry points that are C functions, called straight from their site.
# The third send's C++ units.
UNITS = ('extension/ThirdSend.cpp', 'extension/ThirdSendMarks.cpp')
C_ENTRY = ('sdk_third_send_vector', 'sdk_third_send_effect', 'sdk_third_send_shown',
           'sdk_third_send_find_inputs', 'sdk_third_send_find_inactive', 'sdk_third_send_icons',
           'sdk_third_send_masked_bars', 'sdk_third_send_selected_bars')

CONTROLS = '''
#include <opxy/extension/ThirdSend.hpp>
namespace opxy { namespace extensions { namespace probe {
namespace { bool gesture(u32) { return false; } }
extern constexpr third_send::Controls send_controls = {gesture};
}}}
'''


def effect(n):
    m = fixture('probefx')
    return dataclasses.replace(m, id=f'fx{n}')


class Folder:
    """A copy of the probe extension, declaring the third send."""

    def __init__(self, declaration=None, controls=CONTROLS):
        self.declaration = {} if declaration is None else declaration
        self.controls = controls

    def __enter__(self):
        self.temporary = tempfile.TemporaryDirectory(prefix='third-send-')
        self.root = Path(self.temporary.name) / 'probe'
        shutil.copytree(PROBE, self.root)
        data = json.loads((self.root / 'extension.json').read_text(encoding='utf-8'))
        data['third_send'] = self.declaration
        (self.root / 'extension.json').write_text(json.dumps(data), encoding='utf-8')
        with (self.root / 'extension.cpp').open('a', encoding='utf-8') as out:
            out.write(self.controls)
        return self

    def __exit__(self, *_):
        self.temporary.cleanup()


class EffectList(unittest.TestCase):
    def test_stock_effects_come_from_the_stock_catalog_then_the_collections_in_order(self):
        stock = json.loads(STOCK_CATALOG.read_bytes())['fx_types']
        synth = fixture('probesynth')
        rows = third_send_effects([effect(2), synth, effect(1)])
        self.assertEqual([r[2] for r in rows], [t['type'] for t in stock] + ['fx2', 'fx1'])
        self.assertEqual([r[0] for r in rows[:len(stock)]], [str(t['id']) for t in stock])
        self.assertTrue(all(r[1] == 'nullptr' for r in rows[:len(stock)]), 'Stock effects are always present')
        self.assertEqual(rows[-1][:2], ('fx1_fx_id', 'fx1_ready'))
        # Defaults: stock's catalog values, and the machine's as its catalog entry has them, Q15 to Q31.
        self.assertEqual(rows[0][3], [v << 16 for v in stock[0]['default_params']])
        self.assertEqual(rows[-1][3], [v << 16 for v in catalog_defaults(effect(1).definition)])

    def test_a_build_without_collection_effects_lists_stocks_alone(self):
        self.assertEqual(len(third_send_effects([fixture('probesynth')])),
                         len(json.loads(STOCK_CATALOG.read_bytes())['fx_types']))

    def test_labels_fit_the_stock_list(self):
        long = dataclasses.replace(fixture('probefx'), id='a' * 32)
        self.assertEqual(third_send_effects([long])[-1][2], 'a' * 15)

    def test_the_list_is_bounded(self):
        stock = len(json.loads(STOCK_CATALOG.read_bytes())['fx_types'])
        third_send_effects([effect(n) for n in range(THIRD_SEND_LIMIT - stock)])
        with self.assertRaisesRegex(ValueError, 'The third send lists at most'):
            third_send_effects([effect(n) for n in range(THIRD_SEND_LIMIT - stock + 1)])

    def test_invalid_stock_defaults_are_refused(self):
        catalog = json.loads(STOCK_CATALOG.read_bytes())
        catalog['fx_types'][0]['default_params'][0] = 40000
        with self.assertRaisesRegex(ValueError, 'Invalid third send effect'):
            third_send_effects([], json.dumps(catalog))

    def test_the_table_takes_firmware_facts_from_their_declarations(self):
        with tempfile.TemporaryDirectory() as directory:
            text = generate_third_send_table(directory, [effect(1)]).read_text(encoding='utf-8')
        self.assertIn('sdk_third_send_records = %#x;' % stock_tables.EFFECT_RECORDS, text)
        self.assertIn('sdk_third_send_record_bytes = %d;' % stock_tables.RECORD_BYTES, text)
        self.assertIn('sdk_third_send_record_count = %d;' % stock_tables.EFFECT_COUNT, text)
        self.assertIn('sdk_third_send_buffer_limit = %d;' % EFFECT_BUFFER_LIMIT, text)
        # A collection effect is named by its link-time symbols, so a build without
        # it has nothing to resolve; stock's are numbers.
        self.assertIn('extern const char fx1_fx_id[] __asm__("fx1_fx_id");', text)
        self.assertIn('int fx1_ready() __asm__("fx1_ready");', text)
        self.assertIn('{fx1_fx_id, fx1_ready, "fx1",', text)
        self.assertIn('{reinterpret_cast<const char*>(0), nullptr, "delay",', text)

    def test_effect_adapters_handle_aux_5_slot_12(self):
        base = fixture('probefx')
        defn = copy.deepcopy(base.definition)
        defn['resources'] = {'bufferBytes': 4096}
        defn['shift'] = [{'id': 'mode', 'label': 'Mode', 'default': 0,
                          'mapping': {'kind': 'enum', 'labels': ['a', 'b']}}]
        m = dataclasses.replace(base, definition=defn)
        with tempfile.TemporaryDirectory() as directory:
            plain = generate_fx_object(directory, m, l2_data=False).read_text(encoding='utf-8')
            self.assertIn('slot == 12 ? 15u : slot', plain)
            self.assertIn('OPXY_STOCK(8d50e048))(send, 4096u)', plain)
            self.assertIn('slot == 12 || slot == 14 || slot == 15', plain)
            l2 = generate_fx_object(directory, m, l2_data=True).read_text(encoding='utf-8')
            self.assertIn('slot == 12 ? opxy::platform::stock<opxy::i32*(opxy::u32, opxy::u32)>(OPXY_STOCK(8d50e048))(15u, 4096u)', l2)


class ExtensionKey(unittest.TestCase):
    def test_a_third_send_extension_is_accepted(self):
        with Folder() as folder:
            self.assertTrue(extensions.extension_at(folder.root).third_send)
        self.assertFalse(extensions.extension_at(PROBE).third_send)

    def test_the_declaration_takes_no_fields(self):
        with Folder({'x': 1}) as folder:
            with self.assertRaisesRegex(ValueError, 'third_send takes no fields'):
                extensions.extension_at(folder.root)

    def test_the_controls_must_be_exported(self):
        with Folder(controls='') as folder, self.assertRaisesRegex(ValueError, 'exports .*send_controls'):
            extensions.extension_at(folder.root)
        # Declared but not constexpr, or of another type, is not the export either.
        text = CONTROLS.replace('extern constexpr', 'extern const')
        with Folder(controls=text) as folder, self.assertRaisesRegex(ValueError, 'exports .*send_controls'):
            extensions.extension_at(folder.root)

    def test_one_extension_owns_the_third_send(self):
        with Folder() as folder:
            send = extensions.extension_at(folder.root)
            extensions.check_collection([send])
            other = dataclasses.replace(send, id='other', claims=(), actions=())
            with self.assertRaisesRegex(ValueError, 'The third send has multiple owners'):
                extensions.check_collection([send, other])
            # An extension that doesn't declare it can share the build.
            extensions.check_collection([send, dataclasses.replace(extensions.extension_at(PROBE), id='plain', claims=(), actions=())])

    def test_the_adapter_hands_the_controls_to_the_sdk(self):
        with Folder() as folder:
            send = extensions.extension_at(folder.root)
            output = folder.root.parent / 'generated'
            output.mkdir()
            adapter = extensions.generate_extension(output, send).read_text(encoding='utf-8')
            self.assertIn('sdk_third_send_controls() __asm__("sdk_third_send_controls")', adapter)
            self.assertIn('return &opxy::extensions::probe::send_controls;', adapter)
            self.assertTrue(extensions.metadata([send], {'probe': 'personal'})[0]['third_send'])
            probe = extensions.generate_extension(output, extensions.extension_at(PROBE)).read_text(encoding='utf-8')
            self.assertNotIn('sdk_third_send_controls', probe)


class FirmwareEdits(unittest.TestCase):
    def patches(self):
        return [p for p in config()['patches'] if p['kind'] == 'hook']

    def test_the_third_sends_hooks_belong_to_its_service(self):
        by_symbol = {p['symbol']: p for p in self.patches()}
        for symbol, address in OWN_HOOKS.items():
            with self.subTest(symbol=symbol):
                self.assertEqual(int(by_symbol[symbol]['address'], 16), address)
                self.assertEqual(by_symbol[symbol].get('service'), 'third_send')
        # The shared sites' third send stubs are named by symbols; nothing else names it.
        named = {s for p in self.patches() for s in [p['symbol'], *p.get('symbols', {}).values()] if 'third_send' in s}
        expected = set(OWN_HOOKS) | {stub for _service, stub, _aux in SHARED.values()} | {'sdk_third_send_mixer_turn'}
        self.assertEqual(named, expected)
        self.assertEqual(sorted(s for s, p in by_symbol.items() if p.get('service') == 'third_send'), sorted(OWN_HOOKS))

    def test_the_profile_services_are_the_third_sends_users(self):
        services = config()['services']
        self.assertEqual(services['third_send'], ['thirdSend'])
        self.assertIn('thirdSend', services['aux_controller'])
        self.assertIn('thirdSend', services['aux_menu'])

    def test_the_shared_aux_controller_sites(self):
        by_address = {int(p['address'], 16): p for p in self.patches()}
        for address, (service, stub, aux) in SHARED.items():
            with self.subTest(address=hex(address)):
                patch = by_address[address]
                self.assertEqual(patch['service'], service)
                self.assertEqual(patch['symbols']['third_send'], stub)
                self.assertEqual(patch['symbols'].get('aux'), aux)
                # With only the third send, its stub; with the aux track as well, the aux's.
                self.assertEqual(hook_symbol(patch, {service, 'third_send'}), stub)
                self.assertEqual(hook_symbol(patch, firmware.active_services(config(), ['thirdSend'])), stub)
                self.assertEqual(hook_symbol(patch, firmware.active_services(config(), ['thirdSend', 'auxTrack'])), aux)

    def test_the_shared_mixer_turn_site(self):
        # 8c093888, the mixer's turn: the master processor's handler asks the third send first,
        # so with both its symbol wins; with the third send alone, the third send's own entry.
        patch = {int(p['address'], 16): p for p in self.patches()}[0x8c093888]
        self.assertEqual(patch['service'], 'mix_encoders')
        self.assertEqual(config()['services']['mix_encoders'], ['master_filter', 'thirdSend'])
        self.assertEqual(hook_symbol(patch, active_services(config(), ['thirdSend'])), 'sdk_third_send_mixer_turn')
        self.assertEqual(hook_symbol(patch, active_services(config(), ['master_filter'])), 'sdk_master_turn')
        self.assertEqual(hook_symbol(patch, active_services(config(), ['thirdSend', 'master_filter'])), 'sdk_master_turn')
        self.assertFalse(patch_active(patch, active_services(config(), native.service_users([fixture('probesynth')]))))
        master = (PLATFORM / 'extension/MasterFilterStock.cpp').read_text(encoding='utf-8')
        self.assertIn('sdk_third_send->mixerTurn(controller, position, event)', master)
        self.assertIn('__asm__("sdk_third_send_mixer_turn")', (PLATFORM / 'extension/ThirdSendMarks.cpp').read_text(encoding='utf-8'))
        self.assertRegex((PLATFORM / 'extension/third_send_hooks.s').read_text(encoding='utf-8'),
                         r'\.global sdk_third_send_stock_mixer_turn\n')

    def test_a_plain_build_does_not_activate_the_third_send(self):
        plain = native.service_users([fixture('probesynth')])
        self.assertNotIn('thirdSend', plain)
        services = active_services(config(), plain)
        self.assertNotIn('third_send', services)
        for patch in self.patches():
            if patch.get('service') == 'third_send':
                self.assertFalse(patch_active(patch, services), patch['symbol'])

    def test_a_third_send_extension_activates_it(self):
        with Folder() as folder:
            collection = native.Collection([fixture('probesynth')], [extensions.extension_at(folder.root)])
            users = native.service_users(collection)
            self.assertIn('thirdSend', users)
            services = active_services(config(), users)
            self.assertTrue({'third_send', 'aux_controller', 'aux_menu'} <= services)
            for patch in self.patches():
                if patch.get('service') == 'third_send':
                    self.assertTrue(patch_active(patch, services), patch['symbol'])
            # Only the third send is the shared sites' user here, so its stubs are entered.
            by_address = {int(p['address'], 16): p for p in self.patches()}
            for address, (_service, stub, _aux) in SHARED.items():
                self.assertEqual(hook_symbol(by_address[address], services), stub)
            units = {step for _n, _m, step in native.plan(collection)}
            self.assertTrue({'third_send', 'third_send_hooks', 'third_send_table'} <= units)
            self.assertIn('thirdSend', native.service_users(native.Collection([], [extensions.extension_at(folder.root)])))
            self.assertEqual(native.service_fallbacks(services)['third_send'], {'sdk_third_send_startup': 'kit_absent'})
        self.assertNotIn('third_send', native.service_fallbacks(active_services(config(), ['synth'])))

    def test_the_third_send_units_are_linked_only_with_it(self):
        for unit in ('third_send', 'third_send_hooks', 'third_send_table'):
            with self.subTest(unit=unit):
                self.assertEqual(native.UNIT_SERVICES[unit], 'third_send')
                self.assertIn(unit, native.SDK_UNITS)
        units = {step for _name, _m, step in native.plan([fixture('probesynth')])}
        self.assertFalse({'third_send', 'third_send_hooks', 'third_send_table'} & units)

    def test_startup_starts_the_third_send_only_when_linked(self):
        self.assertIn('sdk_third_send_startup();', startup.render(third_send=True))
        self.assertNotIn('sdk_third_send_startup', startup.render())

    def test_the_stage_is_a_hook_of_its_own(self):
        self.assertIn('__asm__("sdk_third_send_stage")', (PLATFORM / 'extension/ThirdSend.cpp').read_text(encoding='utf-8'))

    def test_every_hook_symbol_is_defined_in_its_unit(self):
        hooks = (PLATFORM / 'extension/third_send_hooks.s').read_text(encoding='utf-8')
        source = ''.join((PLATFORM / name).read_text(encoding='utf-8') for name in UNITS)
        stubs = [s for s in OWN_HOOKS if s not in C_ENTRY] + [stub for _a, stub, _b in SHARED.values()]
        for symbol in stubs:
            with self.subTest(symbol=symbol):
                self.assertRegex(hooks, rf'\.global {symbol}\n')
        for symbol in C_ENTRY:
            with self.subTest(symbol=symbol):
                self.assertIn(f'__asm__("{symbol}")', source)

    def test_third_send_symbols_are_never_weak(self):
        # The browser builder's linker refuses weak symbols (builder/core.mjs).
        for path in PLATFORM.rglob('*.cpp'):
            for line in path.read_text(encoding='utf-8').splitlines():
                if 'sdk_third_send_' in line:
                    self.assertNotIn('weak', line, path.name)

    def test_the_build_generates_the_effect_table(self):
        with tempfile.TemporaryDirectory() as directory:
            unit = native.sdk_unit_source([], (), (), {'third_send'}, '0.0.0')(Path(directory), 'third_send_table')
            self.assertEqual(unit[0], 'cxx')
            self.assertIn('"delay"', Path(unit[1]).read_text(encoding='utf-8'))

    def test_the_platform_source_names_no_effect(self):
        source = ''.join((PLATFORM / name).read_text(encoding='utf-8') for name in UNITS)
        # No effect machine is named in the platform source, nor a relocated table.
        self.assertNotRegex(source, r'\w+_fx_id')
        self.assertNotIn('%#x' % stock_tables.EFFECT_RECORDS, source)
        self.assertNotRegex(source, r'0x80000\b')  # the borrowed scratch offset is the effect buffer limit


@unittest.skipUnless((TOOLS / ('bfin-elf-g++' + ('.exe' if os.name == 'nt' else ''))).is_file(),
                     'No Blackfin toolchain in local/toolchain (python sdk.py toolchain fetch, or set OPXY_TEST_COMPILER)')
class Stack(unittest.TestCase):
    def test_aux_5s_stage_adds_little_to_the_effects_stack(self):
        # The stage runs the effect inside the stub's and its own frames, which stock's
        # sends don't have; an effect's stack measured alone must stay its budget there.
        with Folder() as send, tempfile.TemporaryDirectory(prefix='third-send-stack-') as folder:
            out = Path(folder) / 'module'
            result = run([sys.executable, ROOT / 'sdk.py', 'compile', '--machine', ROOT / 'tests/fixtures/machines/probefx',
                          '--extension', send.root, '--toolchain', TOOLS, '--compiler', TOOLS.parent, '--out', out])
            self.assertEqual(result.returncode, 0, result.stdout[-4000:] + result.stderr[-4000:])
            stack = json.loads((out / 'compile-report.json').read_text(encoding='utf-8'))['audio_stack_bytes']
            self.assertLessEqual(stack['sdk:third_send'] - stack['probefx'], 256)


@unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
class Behaviour(unittest.TestCase):
    def run_fixture(self, fixture, sources):
        with tempfile.TemporaryDirectory(prefix='third-send-') as directory:
            folder = Path(directory)
            # Substitute only the stock-address boundary, as other SDK fixtures do.
            host_stock(folder)
            for name in (*sources, 'StockSymbol.hpp'):
                copy_unit(folder, name)
            binary = folder / ('test.exe' if os.name == 'nt' else 'test')
            hidden = dict(creationflags=subprocess.CREATE_NO_WINDOW) if os.name == 'nt' else {}
            result = subprocess.run([HOST_CXX, '-std=c++17', '-O2', '-Wall', '-Werror',
                '-I' + str(folder), '-I' + str(ROOT / 'sdk/include'),
                str(ROOT / 'tests/fixtures' / fixture), '-o', str(binary)],
                capture_output=True, text=True, timeout=120, **hidden)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=30, **hidden)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_real_third_send_against_stock_doubles(self):
        self.run_fixture('third_send.cpp', ('ThirdSend.cpp', 'ThirdSend.hpp', 'StockBrowser.hpp', 'ShiftRow.hpp'))

    def test_its_names_and_mixer_send_against_stock_doubles(self):
        self.run_fixture('third_send_marks.cpp', ('ThirdSendMarks.cpp', 'ThirdSend.hpp', 'Overlay.hpp',
                                                  'InputMonitorPopup.hpp'))

if __name__ == '__main__':
    unittest.main()
