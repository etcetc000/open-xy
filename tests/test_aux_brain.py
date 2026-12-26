"""The aux_brain build capability (docs/extensions.md#aux-brain, docs/abi-1.2.1.md#aux-brain): stock's Brain on the
MIDI and CV aux tracks. Its registry entry and profile service, its three hook sites against the stock instruction
each replaces and the stub that redoes it, off unless an extension names it, and its pure part on the host."""
from tooling import platform_files
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import unittest

from tooling import extensions, native
from tooling.extensions import extension_at
from tooling.firmware import active_services, patch_active
from tooling.pipeline import ROOT, config, document
from test_sample_services import HOST_CXX
from tooling.language import PORTABLE_STD

PLATFORM = ROOT / 'sdk/platform/opxy-1.2.1'
# Site -> (the stub its CALL enters, the SP offset of the record's pitch byte stock loads into R1, the track register).
SITES = {'0x8d595a3c': ('sdk_aux_brain_start_hook', 0x65, 'R0'),
         '0x8d59554c': ('sdk_aux_brain_release_hook', 0x49, 'R6'),
         '0x8d59285e': ('sdk_aux_brain_cut_hook', 0x35, 'R0')}
UNITS = ('aux_brain', 'aux_brain_hooks')


class Machines(list):
    def __init__(self, *extensions_):
        super().__init__()
        self.extensions = extensions_


def settings_extension(test, capabilities):
    root = Path(tempfile.mkdtemp())
    test.addCleanup(shutil.rmtree, root)
    (root / 'extension.json').write_text(json.dumps(
        {'id': 'aux_test', 'name': 'Aux test', 'description': 'Turns on the Brain on the aux tracks.',
         'claims': [], 'actions': [], 'capabilities': list(capabilities)}), encoding='utf-8')
    return extension_at(root)


def edits(profile):
    return [p for p in profile['patches'] if p.get('service') == 'aux_brain']


class Profile(unittest.TestCase):
    def test_a_build_capability_with_its_own_service(self):
        self.assertEqual(document(ROOT / 'profiles/extensions.json')['capabilities']['aux_brain'], {'build': True})
        self.assertIn('aux_brain', extensions.capabilities())
        self.assertIn('aux_brain', extensions.build_capabilities())
        self.assertNotIn('aux_brain', extensions.adapter_capabilities())
        self.assertEqual(config()['services']['aux_brain'], ['aux_brain'])
        # Its units are also in every build with the loader, which switches the sites (tests/test_loadable_sites.py).
        self.assertEqual(config()['services']['site_switch'], ['aux_brain', 'loadable'])
        self.assertEqual({u: s for u, s in native.UNIT_SERVICES.items() if s == 'site_switch'},
                         dict.fromkeys(UNITS, 'site_switch'))
        self.assertTrue(set(UNITS) <= set(native.SDK_UNITS))
        # Not a CPU capability: the CPU extension does not select it.
        self.assertNotIn('aux_brain', extension_at(ROOT / 'extensions/cpu').capabilities)

    def test_each_site_is_a_pitch_load_the_stub_redoes(self):
        profile = config()
        found = {p['address']: p for p in edits(profile)}
        self.assertEqual(sorted(found), sorted(SITES))
        hooks = (PLATFORM / 'track/aux_brain_hooks.s').read_text(encoding='utf-8')
        # The neighbouring note start's transpose call (samples service) gives the segment's file offset.
        transpose = next(p for p in profile['patches'] if p['address'] == '0x8d595a40')
        delta = int(transpose['address'], 16) - int(transpose['file_offset'], 16)
        for address, (symbol, offset, track) in SITES.items():
            with self.subTest(site=address):
                patch = found[address]
                self.assertEqual((patch['kind'], patch['length'], patch['call'], patch['symbol']),
                                 ('hook', 4, True, symbol))
                self.assertNotIn('symbols', patch)
                self.assertEqual(int(patch['address'], 16) - int(patch['file_offset'], 16), delta)
                # R1 = B [SP + offset] (Z): the 32-bit byte load, P6 (SP) to R1, the offset in the second half.
                self.assertEqual(patch['before'], 'b1e4%02x00' % offset)
                body = re.search(r'^%s:\n(.*?)^\.size' % symbol, hooks, re.M | re.S)
                self.assertIsNotNone(body, symbol)
                lines = [l.strip() for l in body[1].splitlines() if l.strip()]
                self.assertEqual(lines[0], 'R1 = B [SP + 0x%02x] (Z);' % offset)
                self.assertEqual(lines[1], 'HOOK_SAVE;')
                self.assertEqual(lines[-3:], ['[SP + 16] = R0;', 'HOOK_RESTORE;', 'RTS;'])
                self.assertEqual('R0 = R6;' in lines, track == 'R6')
        # Each site directly precedes stock's project transpose (or, for the release, reaches it with R1 unchanged):
        # the note start's is the instruction before the samples service's hook on that CALL.
        self.assertEqual(int(transpose['address'], 16), 0x8d595a3c + 4)

    def test_the_brain_map_and_its_flags(self):
        source = (PLATFORM / 'track/AuxBrain.cpp').read_text(encoding='utf-8')
        self.assertIn('OPXY_STOCK_AT(kBrainMap, 8d58c250);', source)
        self.assertIn('unsigned char flags[2] = {0, 0};', source)
        header = (PLATFORM / 'track/AuxBrain.hpp').read_text(encoding='utf-8')
        self.assertIn('kMidiTrack = static_cast<u32>(hardware::AuxId::ExternalMidi)', header)
        self.assertIn('kCvTrack = static_cast<u32>(hardware::AuxId::ExternalCv)', header)
        facts = (ROOT / 'sdk/include/opxy/hardware/Facts.hpp').read_text()
        self.assertIn('ExternalMidi = 10,', facts)
        self.assertIn('ExternalCv = 11,', facts)


class OffUnlessAsked(unittest.TestCase):
    def test_no_extension_leaves_its_sites_stock_and_links_nothing(self):
        profile = config()
        for selection in (Machines(), Machines(extension_at(ROOT / 'extensions/cpu'))):
            services = active_services(profile, native.service_users(selection))
            self.assertNotIn('aux_brain', services)
            for profiling in (False, True):
                self.assertFalse([p for p in edits(profile) if patch_active(p, services, profiling)])
            self.assertFalse(set(UNITS) & {step for _n, _m, step in native.plan(selection)})

    def test_an_extension_naming_it_turns_on_its_sites_and_units_only(self):
        profile = config()
        selection = Machines(settings_extension(self, ['aux_brain']))
        services = active_services(profile, native.service_users(selection))
        self.assertEqual(services, {'aux_brain', 'site_switch'})
        for profiling in (False, True):
            self.assertEqual(sorted(p['address'] for p in edits(profile) if patch_active(p, services, profiling)),
                             sorted(SITES))
        steps = [step for _n, _m, step in native.plan(selection)]
        self.assertEqual([s for s in steps if s in UNITS], list(UNITS))
        bare = [step for _n, _m, step in native.plan(Machines())]
        self.assertEqual([s for s in steps if s not in UNITS], bare)


class Latch(unittest.TestCase):
    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
    def test_starts_map_and_releases_send_what_was_sent(self):
        with tempfile.TemporaryDirectory(prefix='aux-brain-') as folder:
            binary = Path(folder) / ('aux_brain.exe' if os.name == 'nt' else 'aux_brain')
            hidden = dict(creationflags=subprocess.CREATE_NO_WINDOW) if os.name == 'nt' else {}
            command = [HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror', '-I' + str(ROOT / 'sdk/include'),
                       *platform_files.FLAGS, str(ROOT / 'tests/fixtures/aux_brain.cpp'), '-o', str(binary)]
            result = subprocess.run(command, capture_output=True, text=True, timeout=120, **hidden)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=60, **hidden)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertEqual(result.stdout.strip(), 'ok')


if __name__ == '__main__':
    unittest.main()
