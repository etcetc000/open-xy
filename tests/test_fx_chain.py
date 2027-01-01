"""FX chain (fx_chain): a second effect on each FX send. Host doubles of both processors, and the reviewed stock sites."""
import subprocess
import tempfile
import unittest
from pathlib import Path

from tooling import extensions, native, platform_files
from tooling.firmware import active_services
from tooling.pipeline import config
from test_extension_runtime import PORTABLE_STD
from test_sample_services import HOST_CXX

ROOT = Path(__file__).resolve().parents[1]
PROFILE = config()
UNITS = {'fx_chain_audio', 'fx_chain_control', 'fx_chain_stock', 'fx_chain_hooks'}
# Each reviewed site and the stock bytes the stub there replays or replaces.
SITES = {
    '0x8d50f6c8': ('sdk_fx_chain_hook', '61007ab9'),
    '0x8d50f28a': ('sdk_fx_chain_reset', '00e3bf6a'),
    '0x8d5b144e': ('sdk_fx_chain_receive_hook', '2d6c2a91'),
    '0x8d51f204': ('sdk_fx_chain_turn_hook', '00602168'),
    '0x8d5214d8': ('sdk_fx_chain_frame', 'ffe368ef'),
    '0x8d4e2092': ('sdk_fx_chain_choose_hook', '7260866f'),
    '0x8c08f65c': ('sdk_fx_chain_listed', '00de588d1c780000'),
    '0x8d527d64': ('sdk_fx_chain_page', 'fee388ea'),
    '0x8d53b83e': ('sdk_fx_chain_name', 'ffe37efe'),
}


@unittest.skipUnless(HOST_CXX, 'No working host C++ compiler')
class Host(unittest.TestCase):
    def run_fixture(self, name, *defines):
        with tempfile.TemporaryDirectory(prefix='fx-chain-') as folder:
            binary = Path(folder) / 'fx_chain_test.exe'
            includes = (ROOT / 'sdk/include', ROOT / 'sdk/platform', *platform_files.INCLUDES)
            built = subprocess.run([HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Wextra', '-Werror', *defines,
                                    *('-I' + str(path) for path in includes),
                                    str(ROOT / 'tests/fixtures' / name), '-o', str(binary)],
                                   capture_output=True, text=True, timeout=120)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            ran = subprocess.run([str(binary)], capture_output=True, text=True, timeout=30)
            self.assertEqual(ran.returncode, 0, ran.stdout + ran.stderr)

    def test_second_effects_run_change_and_restart(self):
        self.run_fixture('fx_chain_audio.cpp', '-DOPXY_FX_CHAIN_IDLE')

    def test_a_build_whose_sends_never_idle_takes_changes_too(self):
        self.run_fixture('fx_chain_audio.cpp')

    def test_gestures_storage_and_messages(self):
        self.run_fixture('fx_chain_control.cpp')


class Wiring(unittest.TestCase):
    def test_every_site_holds_the_reviewed_stock_bytes(self):
        patches = [p for p in PROFILE['patches'] if p.get('service') == 'fx_chain']
        self.assertEqual({p['address']: (p['symbol'], p['before']) for p in patches}, SITES)
        self.assertTrue(all(p['kind'] == 'hook' and p['call'] and p['length'] == len(p['before']) // 2 for p in patches))

    def test_units_link_only_with_the_capability(self):
        self.assertEqual({u for u in native.SDK_UNITS if native.UNIT_SERVICES.get(u) == 'fx_chain'}, UNITS)
        self.assertEqual(extensions.document(ROOT / extensions.PROFILE)['capabilities']['fx_chain'], {'build': True})
        for users in (['synth'], ['effect'], ['effect', 'multi_lfo'], ['effect', 'idle']):
            self.assertNotIn('fx_chain', active_services(PROFILE, users))
            enabled = active_services(PROFILE, users + ['fx_chain'])
            self.assertLessEqual({'fx_chain', 'extensions', 'control_keys'}, enabled)

    def test_only_its_builds_compile_its_source(self):
        for services, wanted in ((set(), ()), ({'fx_chain'}, ('-DOPXY_FX_CHAIN',)),
                                 ({'fx_chain', 'idle'}, ('-DOPXY_FX_CHAIN', '-DOPXY_FX_CHAIN_IDLE'))):
            source = native.sdk_unit_source([], (), (), services, '2.0.0')
            with tempfile.TemporaryDirectory() as folder:
                for step in ('send_fx', 'synth_controls', 'extension_stock', 'loadable', 'l2_loader'):
                    self.assertEqual(tuple(o for o in source(folder, step)[3] if 'FX_CHAIN' in o), wanted, step)

    def test_a_selection_without_it_still_links_shared_units(self):
        fallbacks = native.service_fallbacks(active_services(PROFILE, ['effect', 'fx_chain']))
        absent = fallbacks['fx_chain']
        self.assertEqual(fallbacks['loadable']['sdk_load_effect_waits'], 'kit_absent')
        self.assertEqual(set(absent.values()), {'kit_absent'})
        self.assertLessEqual({'sdk_fx_chain_second', 'sdk_fx_chain_hold', 'sdk_fx_chain_uses'}, set(absent))
        self.assertNotIn('fx_chain', native.service_fallbacks(active_services(PROFILE, ['effect'])))


if __name__ == '__main__':
    unittest.main()
