"""The pattern_notes build capability (docs/extensions.md#patterns-from-pad-notes,
docs/abi-1.2.1.md#patterns-from-pad-notes): a Launchpad Mini MK3 pad note launches the pattern its grid
cell names and is silenced. Its registry entry and profile service, its hook site against the stock
instruction it replaces and the stub that redoes it, off unless an extension names it, and its pure part
on the host."""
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
SITE = ('0x8d58e4b6', 'sdk_pattern_notes_note_on_hook', '81e411000ac63902',
        ['HOOK_SAVE;', 'R0 = P0;', 'CALL sdk_pattern_notes_note_on;', 'HOOK_RESULT R0;',
         'HOOK_RESTORE;', 'R1 = B [P0 + 0x11] (Z);', 'R1 = EXTRACT (R1, R7.L) (Z);', 'RTS;'])
OFF_SITE = ('0x8d58e452', 'sdk_pattern_notes_note_off_hook', 'ffe354ff',
            ['HOOK_SAVE;', 'R0 = P0;', 'CALL sdk_pattern_notes_note_off;', 'HOOK_RESULT R0;',
             'HOOK_RESTORE;', 'P1 = P0;', 'R1 = B [P0 + 0x11] (Z);', 'R1 = R1 << 0x1f;',
             'CC = R1 == 0x0;', 'IF CC JUMP .Lnote_off_p1;', 'P1.L = stock_840a0534;',
             'P1.H = stock_840a0534;', '.Lnote_off_p1:', 'RTS;'])
CC_SITE = ('0x8d58ec90', 'sdk_pattern_notes_control_change_hook', 'ffe33cfd')
USB_SITE = ('0x8c06a5a0', 'sdk_pattern_notes_usb_midi_hook', '00e80000c3041832',
            ['LINK 0;', '[--SP] = (P5:3);', 'P3 = R0;', 'HOOK_SAVE;', 'R0 = P3;',
             'CALL sdk_pattern_notes_usb_midi;', 'HOOK_RESTORE;', 'P0.H = stock_8c06a5a8;',
             'P0.L = stock_8c06a5a8;', 'JUMP (P0);'])
BRAIN_SITES = (
    ('0x8d595c26', 'sdk_pattern_notes_brain_start_hook', 'ffe315b3'),
    ('0x8d58c4fc', 'sdk_pattern_notes_brain_remap_hook', 'ffe3aafe'),
)
UNITS = ('pattern_cc', 'pattern_cc_hooks', 'pattern_notes', 'pattern_notes_hooks')
CC_SITES = ('0x8d58e712', '0x8d5986c0')


class Machines(list):
    def __init__(self, *extensions_):
        super().__init__()
        self.extensions = extensions_


def settings_extension(test, capabilities):
    root = Path(tempfile.mkdtemp())
    test.addCleanup(shutil.rmtree, root)
    (root / 'extension.json').write_text(json.dumps(
        {'id': 'pattern_test', 'name': 'Pattern test',
         'description': 'Plays a pattern from a Launchpad pad note.',
         'claims': [], 'actions': [], 'capabilities': list(capabilities)}), encoding='utf-8')
    return extension_at(root)


def edits(profile, service):
    return [p for p in profile['patches'] if p.get('service') == service]


def body(hooks, symbol):
    plain = re.sub(r'/\*.*?\*/', '', hooks, flags=re.S)
    found = re.search(r'^%s:\n(.*?)^\.size' % symbol, plain, re.M | re.S)
    return None if found is None else [l.strip() for l in found[1].splitlines() if l.strip()]


class Profile(unittest.TestCase):
    def test_a_build_capability_with_its_own_service(self):
        self.assertEqual(document(ROOT / 'profiles/extensions.json')['capabilities']['pattern_notes'], {'build': True})
        self.assertIn('pattern_notes', extensions.capabilities())
        self.assertIn('pattern_notes', extensions.build_capabilities())
        self.assertNotIn('pattern_notes', extensions.adapter_capabilities())
        self.assertEqual(config()['services']['pattern_notes'], ['pattern_notes'])
        self.assertEqual({u: s for u, s in native.UNIT_SERVICES.items() if s == 'pattern_notes'},
                         dict.fromkeys(('pattern_notes', 'pattern_notes_hooks'), 'pattern_notes'))
        self.assertTrue({'pattern_notes', 'pattern_notes_hooks'} <= set(native.SDK_UNITS))
        self.assertNotIn('pattern_notes', extension_at(ROOT / 'extensions/cpu').capabilities)

    def test_the_sites_are_stock_instructions_the_hooks_redo(self):
        profile = config()
        found = {p['address']: p for p in edits(profile, 'pattern_notes')}
        self.assertEqual(len(found), 6)
        hooks = (PLATFORM / platform_files.relative('pattern_notes_hooks.s')).read_text(encoding='utf-8')
        for (address, symbol, before, lines_expected), size in ((SITE, 8), (OFF_SITE, 4), (USB_SITE, 8)):
            patch = found[address]
            self.assertEqual((patch['address'], patch['kind'], patch['length'], patch['call'],
                              patch['symbol']), (address, 'hook', size, address != USB_SITE[0], symbol))
            self.assertEqual(patch['before'], before)
            self.assertNotIn('symbols', patch)
            lines = body(hooks, symbol)
            self.assertIsNotNone(lines, symbol)
            self.assertEqual(lines, lines_expected)
        source = (PLATFORM / platform_files.relative('PatternNotes.cpp')).read_text(encoding='utf-8')
        self.assertIn('void sdkPatternNotesUsbMidi(', source)
        self.assertEqual(found[USB_SITE[0]]['file_offset'], '0xa17dc')
        for address, symbol, before in ((CC_SITE[0], CC_SITE[1], CC_SITE[2]),) + BRAIN_SITES:
            patch = found[address]
            length = 4 if address in (CC_SITE[0], BRAIN_SITES[0][0], BRAIN_SITES[1][0]) else 8
            self.assertEqual((patch['address'], patch['kind'], patch['length'], patch['call'],
                              patch['symbol'], patch['before']),
                             (address, 'hook', length, True, symbol, before))
            self.assertNotIn('symbols', patch)
            function = symbol[:-5] if address != CC_SITE[0] and symbol.endswith('_hook') else symbol
            name = ''.join(part if i == 0 else part[:1].upper() + part[1:]
                           for i, part in enumerate(function.split('_')))
            self.assertIn(name + '(', source)
        # The 8d sites are in the app segment, the same address-to-file delta as the pattern_cc sites.
        cc = edits(profile, 'pattern_cc')
        self.assertEqual(sorted(p['address'] for p in cc), sorted(CC_SITES))
        app = [found[a] for a in (SITE[0], OFF_SITE[0], CC_SITE[0],
                                  BRAIN_SITES[0][0], BRAIN_SITES[1][0])]
        deltas = {int(p['address'], 16) - int(p['file_offset'], 16) for p in cc + app}
        self.assertEqual(len(deltas), 1)


class OffUnlessAsked(unittest.TestCase):
    def test_no_extension_leaves_its_sites_stock_and_links_nothing(self):
        profile = config()
        for selection in (Machines(), Machines(extension_at(ROOT / 'extensions/cpu'))):
            services = active_services(profile, native.service_users(selection))
            self.assertNotIn('pattern_notes', services)
            for profiling in (False, True):
                self.assertFalse([p for p in edits(profile, 'pattern_notes') if patch_active(p, services, profiling)])
            self.assertFalse({'pattern_notes', 'pattern_notes_hooks'} & {step for _n, _m, step in native.plan(selection)})

    def test_pattern_notes_alone_also_links_its_pattern_cc_queue(self):
        profile = config()
        selection = Machines(settings_extension(self, ['pattern_notes']))
        services = active_services(profile, native.service_users(selection))
        self.assertEqual(services, {'pattern_cc', 'pattern_notes'})
        steps = [step for _n, _m, step in native.plan(selection)]
        self.assertEqual([s for s in steps if s in UNITS], list(UNITS))
        active = sorted(p['address'] for p in profile['patches']
                        if p.get('service') in ('pattern_cc', 'pattern_notes') and patch_active(p, services))
        self.assertEqual(active, sorted(CC_SITES + (SITE[0], OFF_SITE[0], CC_SITE[0], USB_SITE[0])
                                        + tuple(site[0] for site in BRAIN_SITES)))

    def test_an_extension_naming_both_turns_on_both_services_and_units(self):
        profile = config()
        selection = Machines(settings_extension(self, ['pattern_cc', 'pattern_notes']))
        services = active_services(profile, native.service_users(selection))
        self.assertEqual(services, {'pattern_cc', 'pattern_notes'})
        for profiling in (False, True):
            active = sorted(p['address'] for p in profile['patches']
                            if p.get('service') in ('pattern_cc', 'pattern_notes') and patch_active(p, services, profiling))
            self.assertEqual(active, sorted(CC_SITES + (SITE[0], OFF_SITE[0], CC_SITE[0], USB_SITE[0])
                                            + tuple(site[0] for site in BRAIN_SITES)))
        steps = [step for _n, _m, step in native.plan(selection)]
        self.assertEqual([s for s in steps if s in UNITS], list(UNITS))
        bare = [step for _n, _m, step in native.plan(Machines())]
        self.assertEqual([s for s in steps if s not in UNITS], bare)


class Grid(unittest.TestCase):
    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
    def test_the_fader_and_mixer_paths_against_stock_doubles(self):
        with tempfile.TemporaryDirectory(prefix='pattern-notes-fader-') as folder:
            work = Path(folder)
            stock = (PLATFORM / platform_files.relative('Stock.hpp')).read_text(encoding='utf-8')
            stock = stock.replace('typedef __UINTPTR_TYPE__ Address;',
                                  'typedef __UINTPTR_TYPE__ Address;\nAddress host_stock_address(Address);')
            for pointer in ('T*', 'const volatile u32*', 'const volatile unsigned char*'):
                stock = stock.replace('reinterpret_cast<' + pointer + '>(address)',
                                      'reinterpret_cast<' + pointer + '>(host_stock_address(address))')
            (work / 'Stock.hpp').write_text(stock, encoding='utf-8')
            (work / 'pattern_notes_impl.cpp').write_text(
                (PLATFORM / platform_files.relative('PatternNotes.cpp')).read_text(encoding='utf-8'), encoding='utf-8')
            binary = work / ('pattern_notes_fader.exe' if os.name == 'nt' else 'pattern_notes_fader')
            hidden = dict(creationflags=subprocess.CREATE_NO_WINDOW) if os.name == 'nt' else {}
            command = [HOST_CXX, '-std=c++17', '-O2', '-Wall', '-Werror',
                       '-I' + str(work), '-I' + str(ROOT / 'sdk/include'), *platform_files.FLAGS,
                       str(ROOT / 'tests/fixtures/pattern_notes_fader.cpp'),
                       str(work / 'pattern_notes_impl.cpp'), '-o', str(binary)]
            result = subprocess.run(command, capture_output=True, text=True, timeout=120, **hidden)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=60, **hidden)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertEqual(result.stdout.strip(), 'ok')

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
    def test_the_grid_mapping_and_the_refused_notes(self):
        with tempfile.TemporaryDirectory(prefix='pattern-notes-') as folder:
            binary = Path(folder) / ('pattern_notes.exe' if os.name == 'nt' else 'pattern_notes')
            hidden = dict(creationflags=subprocess.CREATE_NO_WINDOW) if os.name == 'nt' else {}
            command = [HOST_CXX, '-std=c++17', '-O2', '-Wall', '-Werror', '-I' + str(ROOT / 'sdk/include'), *platform_files.FLAGS,
                       str(ROOT / 'tests/fixtures/pattern_notes.cpp'), '-o', str(binary)]
            result = subprocess.run(command, capture_output=True, text=True, timeout=120, **hidden)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=60, **hidden)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertEqual(result.stdout.strip(), 'ok')


if __name__ == '__main__':
    unittest.main()
