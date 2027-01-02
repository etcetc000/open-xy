"""The reviewed experimental 3.84 MiB layout the builder and `sdk.py build --memory expanded` offer as an opt-in.

profiles/opxy-1.2.1.json `experimental_memory` moves only the module base and the
two heap immediates (builder/core.mjs expandedProfile, tooling/memory.py). These checks
hold it to the same stock instruction forms and table placement as the standard layout,
and a standard build to exactly the reviewed profile and linker script. A real build at
both sizes against the builder is in test_browser_kit_export_machines.py.
"""
import importlib.util
import json
from pathlib import Path
import subprocess
import tempfile
import unittest

from tooling import native, stock_tables
from tooling.machines import layout_document, layout_memory, read_collection, read_layout
from tooling.memory import EXPANDED_SCRIPT, LAYOUT_STEP, expanded_profile, linker_text, memory_profile, mib_name, summary
from tooling.pipeline import ROOT, config

FIXTURES = ROOT / 'tests/fixtures/machines'

BROWSER = """
import {expandedProfile} from %s;
let input = '';
for await (const chunk of process.stdin) input += chunk;
process.stdout.write(JSON.stringify(expandedProfile(JSON.parse(input))));
"""


class ExperimentalMemory(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        # The browser's derived profile, computed once for every test that compares it.
        script = BROWSER % json.dumps((ROOT / 'builder/core.mjs').as_uri())
        cls.browser = subprocess.run(['node', '--input-type=module', '-e', script], input=json.dumps(config()),
                                     capture_output=True, text=True, cwd=ROOT, timeout=60, check=True).stdout

    def setUp(self):
        self.profile = config()
        self.layout = self.profile['experimental_memory']

    def test_larger_layout_ends_where_the_reviewed_reservation_ends(self):
        p, x = self.profile, self.layout
        self.assertEqual(set(x), {'module_base', 'reserved_bytes', 'heap_after'})
        # 3936 KiB: the most 16 KiB steps (LAYOUT_STEP) within 3.85 MiB, so the base keeps the
        # standard layout's offset within 16 KiB, and so its section padding and data-cache sets.
        self.assertEqual(x['reserved_bytes'], 3936 * 1024)
        self.assertEqual(x['reserved_bytes'] % LAYOUT_STEP, 0)
        self.assertLessEqual(x['reserved_bytes'], 3.85 * 1024 * 1024)
        self.assertGreater(x['reserved_bytes'] + LAYOUT_STEP, 3.85 * 1024 * 1024)
        self.assertEqual(x['module_base'] % LAYOUT_STEP, p['module_base'] % LAYOUT_STEP)
        self.assertEqual(x['module_base'], 0x8d0f8380)
        self.assertEqual(x['module_base'] + x['reserved_bytes'], stock_tables.RESERVATION_END)
        self.assertEqual(p['module_base'] + p['reserved_bytes'], stock_tables.RESERVATION_END)
        self.assertLessEqual(x['module_base'] + x['reserved_bytes'] - p['table_bytes'], stock_tables.TABLES_START)
        # Still inside the unchanged stock zero-fill, leaving 16544 KiB (about 16.2 MiB) of heap below it.
        self.assertEqual(x['module_base'] - p['heap_fill_base'], 16544 * 1024)

    def test_heap_edits_change_only_the_immediate(self):
        heaps = [e for e in self.profile['patches'] if e['kind'] == 'heap']
        self.assertEqual(len(heaps), 2)
        new_opcode, size = stock_tables.decode('imm32', bytes.fromhex(self.layout['heap_after']))
        for edit in heaps:
            opcode, original = stock_tables.decode('imm32', bytes.fromhex(edit['before']))
            self.assertEqual((new_opcode, size), (opcode, self.layout['module_base'] - self.profile['heap_fill_base']))
            self.assertEqual(original, self.profile['heap_fill_bytes'])

    def test_relative_hooks_reach_the_whole_larger_module(self):
        low, high = self.layout['module_base'], stock_tables.RESERVATION_END
        for edit in self.profile['patches']:
            if edit['kind'] == 'hook' and edit['length'] in (4, 6):
                site = int(edit['address'], 16)
                self.assertTrue(-(1 << 24) <= low - site and high - site < 1 << 24, edit['address'])

    def test_browser_applies_exactly_the_reviewed_values(self):
        expanded = json.loads(self.browser)
        self.assertEqual((expanded['module_base'], expanded['reserved_bytes']),
                         (self.layout['module_base'], self.layout['reserved_bytes']))
        for edit, reviewed in zip(expanded['patches'], self.profile['patches']):
            changed = {k for k in reviewed if edit[k] != reviewed[k]}
            self.assertEqual(changed, {'after', 'name'} if reviewed['kind'] == 'heap' else set())
            if reviewed['kind'] == 'heap':
                self.assertEqual(edit['after'], self.layout['heap_after'])
                self.assertEqual(edit['name'], 'IN-MEMORY application heap 0x1400000 -> 0x1028000 '
                                               '(3936 KiB module reservation, experimental)')
        derived = ('module_base', 'reserved_bytes', 'patches', 'experimental_memory')
        self.assertNotIn('experimental_memory', expanded)  # it offers no further layout
        self.assertEqual({k: v for k, v in expanded.items() if k not in derived},
                         {k: v for k, v in self.profile.items() if k not in derived})

    def test_release_check_applies_the_same_layout_as_the_browser(self):
        # tools/check_browser_firmware.py assembles larger-memory LDRs from its own copy of the layout.
        spec = importlib.util.spec_from_file_location('check_browser_firmware', ROOT / 'tools/check_browser_firmware.py')
        release = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(release)
        browser = json.loads(self.browser)
        # The release check and sdk.py build share tooling.memory's derivation.
        self.assertIs(release.expanded_profile, expanded_profile)
        python = release.expanded_profile(self.profile)
        for patches in (browser['patches'], python['patches']):
            for patch in patches:
                patch.pop('name', None)
        self.assertEqual(python, browser)
        self.assertEqual(self.profile, config())  # the reviewed profile is not changed

    def test_a_standard_build_uses_the_reviewed_profile_and_script_unchanged(self):
        # Off means off: without --memory expanded a build links exactly as before.
        profile = native.configuration(read_collection(None, [FIXTURES / 'probesynth']))[0]
        self.assertEqual(profile, config())
        self.assertIs(memory_profile(self.profile, 'standard'), self.profile)
        with tempfile.TemporaryDirectory() as directory:
            self.assertEqual(native.linker_script(directory, profile), ROOT / native.LINKER)
            self.assertEqual(list(Path(directory).iterdir()), [])  # no derived script written

    def test_an_expanded_build_moves_only_the_module_region(self):
        profile = native.configuration(read_collection(None, [FIXTURES / 'probesynth']), memory='expanded')[0]
        self.assertEqual(profile, expanded_profile(self.profile))
        with tempfile.TemporaryDirectory() as directory:
            script = native.linker_script(directory, profile)
            self.assertEqual(script, Path(directory) / EXPANDED_SCRIPT)
            reviewed = (ROOT / native.LINKER).read_text(encoding='utf-8').splitlines()
            derived = script.read_text(encoding='utf-8').splitlines()
        changed = [(a, b) for a, b in zip(reviewed, derived) if a != b]
        self.assertEqual(len(reviewed), len(derived))
        # The region tools/check_browser_kit.mjs writes for the builder's GNU reference links.
        self.assertEqual(changed, [('MEMORY { MODULE (rwx) : ORIGIN = 0x8d2d0380, LENGTH = 0x1fc000 }',
                                    'MEMORY { MODULE (rwx) : ORIGIN = 0x8d0f8380, LENGTH = 0x3d4000 }')])
        with self.assertRaisesRegex(ValueError, 'module region differs'):
            linker_text('MEMORY { }', self.profile, profile)

    def test_heap_voices_build_with_expanded_memory_as_the_builder_links_them(self):
        # Both layouts take a heap synth: the larger one keeps its voices in module memory
        # (test_voice_heap.py NativeLink builds it), as the builder's memoryKit links them.
        entries = read_collection(None, [FIXTURES / 'voiceheap'])
        self.assertEqual(native.configuration(entries)[0], config())
        self.assertEqual(native.configuration(entries, memory='expanded')[0], expanded_profile(self.profile))
        with self.assertRaisesRegex(ValueError, 'Memory must be one of'):
            native.configuration(entries, memory='large')

    def test_a_layout_records_and_restores_the_memory_choice(self):
        x = self.layout['reserved_bytes']
        self.assertNotIn('memory', layout_document({}))
        self.assertEqual(layout_document({}, x), dict(layout_document({}), memory='expanded', reserved_bytes=x))
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / 'layout.json'
            path.write_text(json.dumps(layout_document({}, x)), encoding='utf-8')
            self.assertEqual((read_layout(path), layout_memory(path)), ({}, 'expanded'))
            path.write_text(json.dumps(dict(layout_document({}), memory='expanded', reserved_bytes=4030464.0)), encoding='utf-8')
            self.assertEqual(layout_memory(path), 'expanded')  # as JavaScript's JSON.parse reads it
            # A layout from the first experimental size, 4 MiB, keeps its numbers but not its memory.
            path.write_text(json.dumps(layout_document({}, 4 * 1024 * 1024)), encoding='utf-8')
            self.assertEqual(read_layout(path), {})
            with self.assertRaisesRegex(ValueError, ' 4 MiB experimental memory, which this SDK does not offer'):
                layout_memory(path)
            path.write_text(json.dumps(layout_document({}, 8 * 1024 * 1024)), encoding='utf-8')
            self.assertEqual(read_layout(path), {})  # project companions need only the numbers
            with self.assertRaisesRegex(ValueError, '8 MiB experimental memory, which this SDK does not offer'):
                layout_memory(path)
            path.write_text(json.dumps(layout_document({})), encoding='utf-8')
            self.assertEqual(layout_memory(path), 'standard')

    def test_sizes_are_named_as_the_builder_names_them(self):
        self.assertEqual([mib_name(n) for n in (4030464, 3981312, 4194304, 2097152, 8 * 1024 * 1024)],
                         ['3.84 MiB', '3.8 MiB', '4 MiB', '2 MiB', '8 MiB'])
        self.assertTrue(summary(expanded_profile(self.profile)).startswith(
            '3.84 MiB experimental memory (3920 KiB for machines;'))

    def test_a_layout_memory_choice_has_the_shape_the_builder_accepts(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / 'layout.json'
            # An integral float reads as the builder reads it; Infinity and NaN do not.
            for reserved, ok in ((4194304.0, True), (float('inf'), False), (float('nan'), False), (4194304.5, False), (10 ** 400, False),  # Infinity in JavaScript
                                 (2 ** 60 + 1, True)):  # rounds to 2**60, as in JavaScript
                path.write_text(json.dumps(dict(layout_document({}), memory='expanded', reserved_bytes=reserved)), encoding='utf-8')
                if ok:
                    self.assertEqual(read_layout(path), {})
                else:
                    with self.assertRaisesRegex(ValueError, 'invalid memory'):
                        read_layout(path)
            for extra in ({'memory': None}, {'memory': 'large', 'reserved_bytes': 1}, {'memory': 'expanded'},
                          {'reserved_bytes': 4 * 1024 * 1024}, {'memory': 'expanded', 'reserved_bytes': '4'},
                          {'memory': 'expanded', 'reserved_bytes': 5}, {'memory': 'expanded', 'reserved_bytes': 0}):
                path.write_text(json.dumps(dict(layout_document({}), **extra)), encoding='utf-8')
                with self.assertRaisesRegex(ValueError, 'invalid memory'):
                    read_layout(path)
            path.write_text(json.dumps(layout_document({})), encoding='utf-8')
            self.assertEqual(read_layout(path), {})


if __name__ == '__main__':
    unittest.main()
