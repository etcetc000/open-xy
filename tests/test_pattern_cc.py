"""The pattern_cc build capability (docs/extensions.md#patterns-on-midi-cc,
docs/abi-1.2.1.md#patterns-on-midi-cc): a MIDI CC selects a pattern on a track. Its registry entry and
profile service, its two hook sites against the stock instruction each replaces and the stub that redoes it,
off unless an extension names it, and its pure part on the host."""
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import unittest

from tooling import extensions, native, platform_files
from tooling.extensions import extension_at
from tooling.firmware import active_services, patch_active
from tooling.pipeline import ROOT, config, document
from test_sample_services import HOST_CXX

PLATFORM = ROOT / 'sdk/platform/opxy-1.2.1'
# Site -> (the stub its CALL enters, the stock bytes it replaces, the stub's first lines and its last).
SITES = {'0x8d58e712': ('sdk_pattern_cc_control_change_hook', '7a600998d1548998',
                        ['R2 = 0xf;', 'R1 = B [P1 + 0] (Z);', 'R3 = R1 & R2;',
                         'R0 = B [P1 + 1] (Z);', 'R1 = B [P1 + 2] (Z);', 'HOOK_SAVE;'],
                        ['R0 = P1;', 'R1 = B [P1 + 1] (Z);', 'RTS;']),
         '0x8d5986c0': ('sdk_pattern_cc_controller_update_hook', '28323830866f4f32',
                        ['P5 = R0;', 'R7 = R0;', 'SP += -0x10;', 'P1 = FP;', 'HOOK_SAVE;'],
                        ['HOOK_RESTORE;', 'RTS;'])}
UNITS = ('pattern_cc', 'pattern_cc_hooks')


class Machines(list):
    def __init__(self, *extensions_):
        super().__init__()
        self.extensions = extensions_


def settings_extension(test, capabilities):
    root = Path(tempfile.mkdtemp())
    test.addCleanup(shutil.rmtree, root)
    (root / 'extension.json').write_text(json.dumps(
        {'id': 'pattern_test', 'name': 'Pattern test',
         'description': 'Plays a pattern from a MIDI control change.',
         'claims': [], 'actions': [], 'capabilities': list(capabilities)}), encoding='utf-8')
    return extension_at(root)


def edits(profile):
    return [p for p in profile['patches'] if p.get('service') == 'pattern_cc']


def body(hooks, symbol):
    """The stub's assembly lines, with the file's comments removed."""
    plain = re.sub(r'/\*.*?\*/', '', hooks, flags=re.S)
    found = re.search(r'^%s:\n(.*?)^\.size' % symbol, plain, re.M | re.S)
    return None if found is None else [l.strip() for l in found[1].splitlines() if l.strip()]


class Profile(unittest.TestCase):
    def test_a_build_capability_with_its_own_service(self):
        self.assertEqual(document(ROOT / 'profiles/extensions.json')['capabilities']['pattern_cc'], {'build': True})
        self.assertIn('pattern_cc', extensions.capabilities())
        self.assertIn('pattern_cc', extensions.build_capabilities())
        self.assertNotIn('pattern_cc', extensions.adapter_capabilities())
        self.assertEqual(config()['services']['pattern_cc'], ['pattern_cc'])
        self.assertEqual({u: s for u, s in native.UNIT_SERVICES.items() if s == 'pattern_cc'},
                         dict.fromkeys(UNITS, 'pattern_cc'))
        self.assertTrue(set(UNITS) <= set(native.SDK_UNITS))
        # Not a CPU capability: the CPU extension does not select it.
        self.assertNotIn('pattern_cc', extension_at(ROOT / 'extensions/cpu').capabilities)

    def test_each_site_is_a_stock_instruction_the_stub_redoes(self):
        profile = config()
        found = {p['address']: p for p in edits(profile)}
        self.assertEqual(sorted(found), sorted(SITES))
        hooks = (PLATFORM / platform_files.relative('pattern_cc_hooks.s')).read_text(encoding='utf-8')
        # Both sites are in stock code: the segment's address-to-file delta is the same for each.
        deltas = {int(p['address'], 16) - int(p['file_offset'], 16) for p in found.values()}
        self.assertEqual(len(deltas), 1)
        for address, (symbol, before, first, last) in SITES.items():
            with self.subTest(site=address):
                patch = found[address]
                self.assertEqual((patch['kind'], patch['length'], patch['call'], patch['symbol']),
                                 ('hook', 8, True, symbol))
                self.assertEqual(patch['before'], before)
                self.assertNotIn('symbols', patch)
                lines = body(hooks, symbol)
                self.assertIsNotNone(lines, symbol)
                self.assertEqual(lines[:len(first)], first)
                self.assertEqual(lines[-len(last):], last)

    def test_the_range_and_the_queue(self):
        header = (PLATFORM / platform_files.relative('PatternCc.hpp')).read_text(encoding='utf-8')
        self.assertIn('const u32 kFirstCc = 108;\nconst u32 kTracks = 16;\nconst u32 kPatterns = 16;', header)
        source = (PLATFORM / platform_files.relative('PatternCc.cpp')).read_text(encoding='utf-8')
        # The MIDI task only queues; the paste runs on the controller path.
        self.assertIn('if (!requestFor(number, value, request)) {', source)
        self.assertIn('if (!launch_enabled) {', source)
        self.assertIn('if (!holds(request.index, count(project, request.track))) {', source)
        self.assertIn('stock<void(const void*)>(kPaste)(record);', source)
        # A new pattern keeps that track's mute in the scene.
        self.assertIn('if (muted) {', source)
        self.assertIn('stock<void(u32, u32, u32)>(kMute)(controller, track, kMuteFlag);', source)


class OffUnlessAsked(unittest.TestCase):
    def test_no_extension_leaves_its_sites_stock_and_links_nothing(self):
        profile = config()
        for selection in (Machines(), Machines(extension_at(ROOT / 'extensions/cpu'))):
            services = active_services(profile, native.service_users(selection))
            self.assertNotIn('pattern_cc', services)
            for profiling in (False, True):
                self.assertFalse([p for p in edits(profile) if patch_active(p, services, profiling)])
            self.assertFalse(set(UNITS) & {step for _n, _m, step in native.plan(selection)})

    def test_an_extension_naming_it_turns_on_its_sites_and_units_only(self):
        profile = config()
        selection = Machines(settings_extension(self, ['pattern_cc']))
        services = active_services(profile, native.service_users(selection))
        self.assertEqual(services, {'pattern_cc'})
        for profiling in (False, True):
            self.assertEqual(sorted(p['address'] for p in edits(profile) if patch_active(p, services, profiling)),
                             sorted(SITES))
        steps = [step for _n, _m, step in native.plan(selection)]
        self.assertEqual([s for s in steps if s in UNITS], list(UNITS))
        bare = [step for _n, _m, step in native.plan(Machines())]
        self.assertEqual([s for s in steps if s not in UNITS], bare)


class Range(unittest.TestCase):
    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
    def test_delete_shifts_records_scenes_and_pending_launches(self):
        with tempfile.TemporaryDirectory(prefix='pattern-cc-delete-') as folder:
            work = Path(folder)
            stock = (PLATFORM / platform_files.relative('Stock.hpp')).read_text(encoding='utf-8')
            stock = stock.replace('typedef __UINTPTR_TYPE__ Address;',
                                  'typedef __UINTPTR_TYPE__ Address;\nAddress host_stock_address(Address);')
            for pointer in ('T*', 'const volatile u32*', 'const volatile unsigned char*'):
                stock = stock.replace('reinterpret_cast<' + pointer + '>(address)',
                                      'reinterpret_cast<' + pointer + '>(host_stock_address(address))')
            (work / 'Stock.hpp').write_text(stock, encoding='utf-8')
            (work / 'pattern_cc_impl.cpp').write_text(
                (PLATFORM / platform_files.relative('PatternCc.cpp')).read_text(encoding='utf-8'), encoding='utf-8')
            binary = work / ('pattern_cc_delete.exe' if os.name == 'nt' else 'pattern_cc_delete')
            hidden = dict(creationflags=subprocess.CREATE_NO_WINDOW) if os.name == 'nt' else {}
            command = [HOST_CXX, '-std=c++17', '-O2', '-Wall', '-Werror',
                       '-I' + str(work), '-I' + str(ROOT / 'sdk/include'), *platform_files.FLAGS,
                       str(ROOT / 'tests/fixtures/pattern_cc_delete.cpp'),
                       str(work / 'pattern_cc_impl.cpp'), '-o', str(binary)]
            result = subprocess.run(command, capture_output=True, text=True, timeout=120, **hidden)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=60, **hidden)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertEqual(result.stdout.strip(), 'ok')

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
    def test_the_range_and_the_ignore_rule(self):
        with tempfile.TemporaryDirectory(prefix='pattern-cc-') as folder:
            binary = Path(folder) / ('pattern_cc.exe' if os.name == 'nt' else 'pattern_cc')
            hidden = dict(creationflags=subprocess.CREATE_NO_WINDOW) if os.name == 'nt' else {}
            command = [HOST_CXX, '-std=c++17', '-O2', '-Wall', '-Werror', '-I' + str(ROOT / 'sdk/include'), *platform_files.FLAGS,
                       str(ROOT / 'tests/fixtures/pattern_cc.cpp'), '-o', str(binary)]
            result = subprocess.run(command, capture_output=True, text=True, timeout=120, **hidden)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=60, **hidden)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertEqual(result.stdout.strip(), 'ok')


if __name__ == '__main__':
    unittest.main()
