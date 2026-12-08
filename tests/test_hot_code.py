"""The hot_code build capability (docs/cpu-capabilities.md#hot_code): the registry entry, which has no setting, that
it is on wherever an extension declares it, with the collection's plan or, when it names none, the SDK's shipped plan
for the firmware, the audio code placement that rides with it, the browser kit, and the step's checks on synthetic
code. With the pinned Blackfin tools and the stock OS, a fixture collection is built without it and with it, end to
end, through sdk.py build's own verification.

tests/test_hot_code_place.py runs place and verify on a synthetic firmware; tests/test_stock_l1_loads.py and
tests/test_stock_l1_sources.py hold the SDK to the whole loads the step's page scan needs.
"""
from concurrent.futures import ThreadPoolExecutor
import contextlib
import copy
import hashlib
import io
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

import off_path_code
from off_path_code import FIXTURES, toolchain
import test_stock_l1_loads
from tooling import browser_kit, catalog, extensions, hot_code, l1_decode, native, settings as image_settings
from tooling.extensions import extension_at
from tooling.formats import header, ldr
from tooling.machines import read_collection
from tooling.pipeline import ROOT, config, document

REGISTRY = document(ROOT / 'profiles/extensions.json')['capabilities']


def stock_os():
    path = os.environ.get('OPXY_TEST_STOCK_OS')
    return Path(path) if path and Path(path).is_file() else None


def settings_extension(test, capabilities, settings=None):
    root = Path(tempfile.mkdtemp())
    test.addCleanup(shutil.rmtree, root)
    data = {'id': 'hot_test', 'name': 'Hot test', 'description': 'Turns on CPU capabilities.', 'claims': [],
            'actions': [], 'capabilities': list(capabilities), **({'settings': settings} if settings else {})}
    (root / 'extension.json').write_text(json.dumps(data), encoding='utf-8')
    return root


def collection_file(test, capabilities, settings=None, plan=None, machines=('probesynth',), extensions_=()):
    """A collection of fixture machines (names under FIXTURES, or folders), extension folders and, with
    `capabilities`, a settings extension selecting them."""
    root = Path(tempfile.mkdtemp())
    test.addCleanup(shutil.rmtree, root)
    data = {'schema': 1, 'machines': [{'path': str(FIXTURES / m)} for m in machines]}
    data['extensions'] = [{'path': str(e)} for e in extensions_]
    if capabilities:
        data['extensions'].append({'path': str(settings_extension(test, capabilities, settings))})
    if plan is not None:
        (root / 'plan.json').write_text(json.dumps(plan), encoding='utf-8')
        data['hot_code'] = 'plan.json'
    (root / 'collection.json').write_text(json.dumps(data), encoding='utf-8')
    return root / 'collection.json'


def ldr_image(records):
    """A loader image: FIRST, one stored record per (address, bytes), FINAL."""
    return header(0x5004, 0, 0, 0) + b''.join(header(1, a, len(d), 0) + d for a, d in records) + header(0x8004, 0, 0, 0)


PLAN = {'format': hot_code.FORMAT, 'firmware': 'opxy-1.2.1',
        'regions': [{'entry': '0x8d500000', 'end': '0x8d500010', 'stock_sha256': '0' * 64}]}


class Registry(unittest.TestCase):
    def test_a_step_capability_has_no_setting_and_no_edit(self):
        self.assertEqual(REGISTRY['hot_code'], {'build': True, 'step': True})
        self.assertIn('hot_code', extensions.capabilities())
        self.assertEqual(extensions.step_capabilities(), ('hot_code',))
        self.assertNotIn('hot_code', extensions.unit_capabilities())
        self.assertEqual([p for p in config()['patches'] if p.get('service') == 'hot_code'], [])
        self.assertEqual(config()['services']['hot_code'], ['hot_code'])

    def test_the_registry_refuses_other_shapes(self):
        real = document
        setting = {'label': 'Hot code', 'unit': '0 off, 1 on', 'minimum': 0, 'maximum': 1, 'default': 0}
        for shape in ({'build': True, 'step': True, 'setting': setting},
                      {'step': True},
                      {'build': True, 'step': False},
                      {'build': True, 'step': True, 'units': ['divide']}):
            def fake(path, shape=shape):
                data = real(path)
                if Path(path).name == 'extensions.json':
                    data = copy.deepcopy(data)
                    data['capabilities']['hot_code'] = shape
                return data
            with self.subTest(shape=shape), mock.patch.object(extensions, 'document', fake), \
                    self.assertRaisesRegex(ValueError, 'Invalid build capability: hot_code'):
                extensions.capabilities()

    def test_an_image_cannot_take_it_or_be_read_for_it(self):
        cpu = extension_at(ROOT / 'extensions/cpu')
        self.assertIn('hot_code', cpu.capabilities)
        # settings.built leaves it out, as it does fast_helpers: the build's analysis/hot-code.json records it.
        stock = stock_os()
        if stock is not None:
            self.assertNotIn('hot_code', image_settings.built(stock.read_bytes()))
        with self.assertRaisesRegex(ValueError, 'Chosen when the firmware is built'):
            image_settings.apply(b'', [extension_at(settings_extension(self, ['hot_code']))])


class OnWhenDeclaredWithAPlan(unittest.TestCase):
    def configure(self, *args, **kwargs):
        err = io.StringIO()
        with contextlib.redirect_stderr(err):
            result = native.configuration(read_collection(collection_file(self, *args, **kwargs)))
        self.warnings = err.getvalue()
        return result

    def test_off_without_the_capability(self):
        for capabilities in ([], ['load_governor']):
            with self.subTest(capabilities=capabilities):
                profile, machines, _defs = self.configure(capabilities)
                self.assertFalse(native.hot_code_on(machines, profile))
                self.assertFalse(native.hot_code_offered(machines, profile))
                self.assertEqual(native.hot_code_step('unused', b'stock', b'linked', profile, profile, machines),
                                 (b'linked', {}))
                self.assertEqual(machines.inputs, {})
                self.assertNotIn('hot-code plan', self.warnings)

    def test_declared_without_a_plan_it_takes_the_shipped_one(self):
        # A collection that selects hot_code and names no plan builds with the SDK's plan for its firmware (the one a
        # fetched catalog names), and says so.
        shipped = native.shipped_hot_code_plan(config())
        self.assertEqual(shipped, catalog.HOT_CODE_PLAN)
        profile, machines, _defs = self.configure(['hot_code'])
        self.assertEqual(machines.inputs, {'hot_code': str(shipped)})
        self.assertTrue(native.hot_code_on(machines, profile))
        self.assertIn("INFO: hot_code runs with the SDK plan, profiles/opxy-1.2.1-hot-code.json", self.warnings)
        # Never a build without the step: with no plan anywhere for the firmware, the build stops.
        with mock.patch.object(native, 'shipped_hot_code_plan', lambda profile: None),                 self.assertRaisesRegex(ValueError, 'ships no hot-code plan for opxy-1.2.1.*the build stops'):
            self.configure(['hot_code'])

    def test_the_cpu_extension_always_runs_the_shipped_plan(self):
        # The SDK's cpu extension takes no plan from the collection: one that differs is ignored, said on stderr; the
        # shipped one (as a fetched catalog names it) is taken silently; and without a shipped plan the build stops,
        # whatever the collection names.
        cpu = (ROOT / 'extensions/cpu',)
        shipped = native.shipped_hot_code_plan(config())
        for plan, warned in ((None, False), (PLAN, True), (json.loads(shipped.read_text(encoding='utf-8')), False)):
            with self.subTest(plan=None if plan is None else plan is PLAN):
                profile, machines, _defs = self.configure([], None, plan, extensions_=cpu)
                self.assertEqual(machines.inputs, {'hot_code': str(shipped)})
                self.assertTrue(native.hot_code_on(machines, profile))
                self.assertEqual('ignoring the collection plan' in self.warnings, warned)
        with mock.patch.object(native, 'shipped_hot_code_plan', lambda profile: None),                 self.assertRaisesRegex(ValueError, 'ships no hot-code plan for opxy-1.2.1 .*: the build stops'):
            self.configure([], None, PLAN, extensions_=cpu)

    @unittest.skipUnless(stock_os(), 'needs the stock OS (OPXY_TEST_STOCK_OS)')
    def test_a_plan_that_does_not_match_the_stock_firmware_stops_the_step(self):
        # A shipped plan whose region hash is not stock's (tampered, or for another build of the firmware) is refused
        # by the step, so the build stops instead of running without hot code.
        profile = config()
        plan = json.loads(native.shipped_hot_code_plan(profile).read_text(encoding='utf-8'))
        plan['regions'][0]['stock_sha256'] = '0' * 64
        view = l1_decode.View(stock_os().read_bytes(), ldr)
        with self.assertRaisesRegex(ValueError, "stock does not hold the plan's bytes"):
            hot_code.pin(plan, view, view, hot_code.Facts(profile), profile, {}, {})
        with self.assertRaisesRegex(ValueError, 'a plan for opxy-0.0.0, not opxy-1.2.1'):
            path = Path(tempfile.mkdtemp()) / 'plan.json'
            self.addCleanup(shutil.rmtree, path.parent)
            path.write_text(json.dumps({**plan, 'firmware': 'opxy-0.0.0'}), encoding='utf-8')
            hot_code.read_plan(path, profile)

    def test_on_when_declared_with_its_plan(self):
        # Declared with the collection's plan it is on, even from an extension.json that still sets it to 0 (an
        # earlier copy of extensions/cpu): the value is ignored with a warning.
        for settings in (None, {'hot_code': 0}, {'hot_code': 1}):
            with self.subTest(settings=settings):
                profile, machines, _defs = self.configure(['hot_code'], settings, PLAN)
                self.assertTrue(native.hot_code_on(machines, profile))
                self.assertTrue(native.hot_code_offered(machines, profile))
                self.assertEqual('ignoring settings for hot_code' in self.warnings, settings is not None)
                self.assertNotIn('SDK plan', self.warnings)   # another extension's collection plan is kept
                self.assertNotEqual(machines.inputs['hot_code'], str(native.shipped_hot_code_plan(profile)))
        self.assertEqual(set(machines.inputs), {'hot_code'})
        self.assertEqual(set(native.subset(machines, machines[:1]).inputs), {'hot_code'})
        # A plan without an extension selecting hot_code is unused: nothing is offered or compiled for it.
        for capabilities in (['load_governor'], []):
            with self.subTest(capabilities=capabilities):
                profile, machines, _defs = self.configure(capabilities, None, PLAN)
                self.assertFalse(native.hot_code_offered(machines, profile))
                self.assertFalse(native.hot_code_on(machines, profile))

    def test_the_cpu_extension_turns_it_on(self):
        cpu = extension_at(ROOT / 'extensions/cpu')
        self.assertIn('hot_code', cpu.capabilities)
        self.assertEqual(cpu.settings, {})

    def test_a_collection_names_its_plan_beside_it(self):
        path = collection_file(self, ['hot_code'], None, PLAN)
        data = json.loads(path.read_text(encoding='utf-8'))
        data['hot_code'] = 'missing.json'
        path.write_text(json.dumps(data), encoding='utf-8')
        with self.assertRaisesRegex(ValueError, 'names its hot_code file beside it'):
            read_collection(path)


class BrowserKit(unittest.TestCase):
    def test_a_kit_carries_it_without_a_setting(self):
        # The builder runs the step as sdk.py build does (builder/hot_code.mjs;
        # tests/test_browser_kit_export_hot_code.py compares the images), so a kit carries the capability, with no
        # setting: selected, it is on (builder/core.mjs chosenSettings).
        cpu = extension_at(ROOT / 'extensions/cpu')
        browser_kit.refuse_adapter_capabilities([cpu])
        row = extensions.metadata([cpu], {'cpu': 'official'})[0]
        self.assertIn('hot_code', row['capabilities'])
        self.assertNotIn('settings', row)


class Home(unittest.TestCase):
    # (reserved_end, module_end, size, claims): the top of the tail; under one claimed range at the top; under two
    # stacked ranges; under a range in the middle that the first try overlaps; and no room.
    CASES = [(0x8d6c0000, 0x8d300000, 12304, []),
             (0x8d6c0000, 0x8d300000, 12304, [(0x8d6b0000, 0x8d6c0000)]),
             (0x8d6c0000, 0x8d300000, 12304, [(0x8d6b0000, 0x8d6c0000), (0x8d6a8000, 0x8d6b0000)]),
             (0x8d6c0000, 0x8d300000, 12304, [(0x8d6bf000, 0x8d6bf004)]),
             (0x8d6c0000, 0x8d6bc000, 12304, [(0x8d6be000, 0x8d6c0000)])]

    def expected(self):
        out = []
        for reserved, module, size, claims in self.CASES:
            try:
                out.append(hot_code.home_address(reserved, module, size, claims))
            except ValueError:
                out.append(None)
        return out

    def test_the_home_avoids_every_claimed_range(self):
        self.assertEqual(self.expected(), [0x8d6bcfe0, 0x8d6acfe0, 0x8d6a4fe0, 0x8d6bbfe0, None])

    def test_the_builder_puts_it_in_the_same_place(self):
        script = ("import {homeAddress} from './builder/hot_code.mjs';\n"
                  "console.log(JSON.stringify(JSON.parse(process.argv[1]).map(([r, m, s, c]) => {"
                  " try { return homeAddress(r, m, s, c); } catch { return null; } })));")
        result = subprocess.run(['node', '--input-type=module', '-e', script, json.dumps(self.CASES)], cwd=ROOT,
                                capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stderr[-2000:])
        self.assertEqual(json.loads(result.stdout), self.expected())

    def test_a_kit_takes_a_collection_offering_it(self):
        # The site offers 1 from the same objects it builds at 0 (tests/test_browser_kit_export_hot_code.py): no
        # refusal, and every SDK unit compiles with the hot-code define.
        self.assertFalse(hasattr(browser_kit, 'refuse_hot_code_plan'))
        profile, machines, _defs = native.configuration(read_collection(collection_file(self, ['hot_code'], None, PLAN)))
        self.assertIn(native.HOT_CODE_DEFINE, native.sdk_unit_defines(profile, machines))
        # Declared without a plan it takes the SDK's shipped one, so it is offered all the same.
        profile, machines, _defs = native.configuration(read_collection(collection_file(self, ['hot_code'])))
        self.assertIn(native.HOT_CODE_DEFINE, native.sdk_unit_defines(profile, machines))


class Placement(unittest.TestCase):
    MAP = '\n'.join([
        '.text           0x8d2d0380     0x2000',
        ' *(.text .text.*)',
        ' .text          0x8d2d0380       0x40 sdk/startup.o',
        ' .text._ZN5probe6renderEv',
        '                0x8d2d03c0       0x20 probesynth/engine.o',
        ' .text._ZN5probe4coldEv',
        '                0x8d2d03e0       0x10 probesynth/engine.o',
        ' .text.helper   0x8d2d03f0       0x10 probesynth/engine.o',
        ' .text          0x8d2d0400        0x0 sdk/empty.o',
        ' .text          0x8d2d0400       0x30 runtime/_mulsf3.o',
    ])

    def test_the_map_reader_takes_wrapped_names_and_skips_empty_sections(self):
        self.assertEqual(native.map_input_sections(self.MAP), [
            ('sdk/startup.o', '.text', 0x8d2d0380, 0x40),
            ('probesynth/engine.o', '.text._ZN5probe6renderEv', 0x8d2d03c0, 0x20),
            ('probesynth/engine.o', '.text._ZN5probe4coldEv', 0x8d2d03e0, 0x10),
            ('probesynth/engine.o', '.text.helper', 0x8d2d03f0, 0x10),
            ('runtime/_mulsf3.o', '.text', 0x8d2d0400, 0x30)])

    # Three objects as object_tables reads them: (sections [(name, flags, size)], symbols [(name, value,
    # binding, section)], relocations [(section, offset, type, symbol)]). The synth's method table names render;
    # render calls helper (pcrel24 call) and jumps to ___mulsf3 (JUMP.L); cold calls _sdk_fn but nothing reaches it.
    OBJECTS = [
        ('probesynth/engine.o', (
            [('', 0, 0), ('.text._ZN5probe6renderEv', 6, 0x20), ('.text._ZN5probe4coldEv', 6, 0x10),
             ('.text.helper', 6, 0x10), ('.rodata', 2, 16)],
            [('', 0, 0, 0), ('_probe_vtable', 0, 1, 4), ('render', 0, 0, 1), ('___mulsf3', 0, 1, 0),
             ('.text.helper', 0, 0, 3), ('_sdk_fn', 0, 1, 0)],
            [(4, 8, 18, 2), (1, 0, 10, 4), (1, 6, 13, 3), (2, 0, 10, 5)])),
        ('sdk/startup.o', ([('', 0, 0), ('.text', 6, 0x40)], [('', 0, 0, 0), ('_sdk_fn', 0, 1, 1)], [])),
        ('runtime/_mulsf3.o', ([('', 0, 0), ('.text', 6, 0x30)], [('', 0, 0, 0), ('___mulsf3', 0, 1, 1)], [])),
    ]
    HOT = [('probesynth/engine.o', '.text._ZN5probe6renderEv'), ('probesynth/engine.o', '.text.helper'),
           ('runtime/_mulsf3.o', '.text')]

    def test_the_audio_slots_reach_by_direct_calls_only(self):
        tables = dict(self.OBJECTS)
        m = mock.Mock(prefix='probe', kind='synth', id='probe')
        with mock.patch.object(native, 'object_tables', side_effect=lambda name: tables[name]):
            self.assertEqual(native.audio_sections([(name, name) for name, _t in self.OBJECTS], [m]), self.HOT)

    def test_the_builder_reaches_the_same_sections(self):
        # builder/core.mjs audioSections on the same objects, as readObject gives them.
        objects = [dict(name=name, sections=[dict(name=n, size=size, group='text' if n.startswith('.text') else
                                                  'rodata' if flags else None) for n, flags, size in sections],
                        symbols=[dict(name=n, value=v, binding=b, section=x) for n, v, b, x in symbols],
                        relocations=[dict(section=x, offset=o, type=t, symbol=y) for x, o, t, y in relocations])
                   for name, (sections, symbols, relocations) in self.OBJECTS]
        script = ("import {audioSections} from './builder/core.mjs';\n"
                  "const objects = JSON.parse(process.argv[1]);\n"
                  "const hot = audioSections(objects, [{id: 'probe', prefix: 'probe', kind: 'synth'}]);\n"
                  "console.log(JSON.stringify(objects.flatMap(o => o.sections.filter(s => hot.has(s)).map(s => [o.name, s.name]))));")
        result = subprocess.run(['node', '--input-type=module', '-e', script, json.dumps(objects)], cwd=ROOT,
                                capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stderr[-2000:])
        self.assertEqual([tuple(x) for x in json.loads(result.stdout)], self.HOT)

    def test_a_call_to_stock_reaches_no_module_function(self):
        # render calls stock (_stock_fn, which no object defines): it reaches no module function, so only render is
        # placed, in both builders.
        objects = [('probesynth/engine.o', (
            [('', 0, 0), ('.text._ZN5probe6renderEv', 6, 0x20), ('.text._ZN5probe4coldEv', 6, 0x10), ('.rodata', 2, 16)],
            [('', 0, 0, 0), ('_probe_vtable', 0, 1, 3), ('render', 0, 0, 1), ('_stock_fn', 0, 1, 0)],
            [(3, 8, 18, 2), (1, 0, 10, 3)]))]
        tables = dict(objects)
        m = mock.Mock(prefix='probe', kind='synth', id='probe')
        with mock.patch.object(native, 'object_tables', side_effect=lambda name: tables[name]):
            self.assertEqual(native.audio_sections([(name, name) for name, _t in objects], [m]),
                             [('probesynth/engine.o', '.text._ZN5probe6renderEv')])
        rows = [dict(name=name, sections=[dict(name=n, size=size, group='text' if n.startswith('.text') else
                                               'rodata' if flags else None) for n, flags, size in sections],
                     symbols=[dict(name=n, value=v, binding=b, section=x) for n, v, b, x in symbols],
                     relocations=[dict(section=x, offset=o, type=t, symbol=y) for x, o, t, y in relocations])
                for name, (sections, symbols, relocations) in objects]
        script = ("import {audioSections} from './builder/core.mjs';\n"
                  "const objects = JSON.parse(process.argv[1]);\n"
                  "const hot = audioSections(objects, [{id: 'probe', prefix: 'probe', kind: 'synth'}]);\n"
                  "console.log(JSON.stringify(objects.flatMap(o => o.sections.filter(s => hot.has(s)).map(s => [o.name, s.name]))));")
        result = subprocess.run(['node', '--input-type=module', '-e', script, json.dumps(rows)], cwd=ROOT,
                                capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stderr[-2000:])
        self.assertEqual(json.loads(result.stdout), [['probesynth/engine.o', '.text._ZN5probe6renderEv']])

    def test_the_placed_script_is_the_reviewed_one_with_the_audio_code_first(self):
        directory = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, directory)
        script = native.placed_script(directory, [('probesynth/engine.o', '.text._ZN5probe6renderEv'),
                                                  ('runtime/_mulsf3.o', '.text')])
        reviewed = (ROOT / native.LINKER).read_text(encoding='utf-8')
        placed = script.read_text(encoding='utf-8')
        self.assertEqual(placed, reviewed.replace(
            native.PUBLIC_TEXT, '  .text : { probesynth/engine.o(.text._ZN5probe6renderEv) runtime/_mulsf3.o(.text) '
                                '*(.text .text.*) } > MODULE\n'))
        for bad in ([('x.o) } INCLUDE evil.ld {', '.text')], [('a.o', '.text) *(.data')]):
            with self.subTest(bad=bad), self.assertRaisesRegex(ValueError, 'Unexpected object or section name'):
                native.placed_script(directory, bad)

class Facts(unittest.TestCase):
    def test_the_profile_holds_the_firmware_facts(self):
        facts = hot_code.Facts(config())
        self.assertEqual(facts.slot[1] - facts.slot[0], 12288)
        self.assertEqual(facts.home_bytes, 12288 + 16)
        self.assertEqual(len(facts.jump_entries), 11)
        self.assertEqual(facts.module, (config()['module_base'], config()['module_base'] + config()['reserved_bytes'] -
                                        config()['table_bytes']))
        profile = copy.deepcopy(config())
        del profile['hot_code']
        with self.assertRaisesRegex(ValueError, 'no firmware facts'):
            hot_code.Facts(profile)

    @unittest.skipUnless(stock_os(), 'Stock OS image not supplied (OPXY_TEST_STOCK_OS)')
    def test_the_facts_are_stocks(self):
        facts = hot_code.Facts(config())
        stock = l1_decode.View(stock_os().read_bytes(), ldr)
        self.assertEqual(struct.unpack('<I', stock.read(facts.method_slot, 4))[0], facts.method_entry)
        self.assertEqual(struct.unpack('<11I', stock.read(facts.jump_table, 44)), facts.jump_entries)
        for pc, target in facts.near_calls.items():
            self.assertEqual(hot_code.call_target(pc, stock.read(pc, 4)), target)
        # The method slot's entry is the render drumline.cpp loads whole, the load the step points at its new place.
        self.assertEqual(facts.method_entry, 0x11a06d28)
        self.assertIn('stock_whole<Render, 0x11a06d28>()', (ROOT / 'sdk/platform/opxy-1.2.1/drumline.cpp').read_text(encoding='utf-8'))


class Pin(unittest.TestCase):
    """pin takes only the build's own edits in a region: a hook, or fixed bytes that are whole instructions."""
    site = 0x8d500000

    def plan(self, code):
        return {'regions': [dict(entry=hex(self.site), end=hex(self.site + len(code)), subs=[], dismissed=[],
                                 stock_sha256=hashlib.sha256(code).hexdigest())]}

    def pin(self, stock_code, built_code, edit):
        stock = l1_decode.View(ldr_image([(self.site, stock_code + bytes(8))]), ldr)
        build = l1_decode.View(ldr_image([(self.site, built_code + bytes(8))]), ldr)
        with mock.patch.object(l1_decode, 'references', lambda *a: []):
            return hot_code.pin(self.plan(stock_code), build, stock, hot_code.Facts(config()), {'patches': [edit]}, {}, set())

    def test_a_fixed_byte_edit_of_whole_instructions_is_taken(self):
        # Window (4 NOPs), R1 >>= 2 (LSHIFT) at +8 becomes R1 >>>= 3 (ASHIFT), NOP, RTS: as load_governor's.
        H = lambda *h: struct.pack('<%dH' % len(h), *h)
        stock_code = bytes(8) + H(0x4e11, 0, 0x0010, 0)
        built_code = bytes(8) + H(0x4d19, 0, 0x0010, 0)
        edit = dict(kind='limit', build=True, address=hex(self.site + 8), length=2, before='114e', after='194d', name='l')
        pinned, report = self.pin(stock_code, built_code, edit)
        self.assertEqual(pinned['regions'][0]['sha256'], hashlib.sha256(built_code).hexdigest())
        self.assertEqual(report, [dict(entry=hex(self.site), changed_bytes=2, edits=1)])
        # Half an instruction, an edit with a setting, or one in the entry window: refused.
        with self.assertRaisesRegex(ValueError, 'not whole instructions'):
            self.pin(bytes(8) + H(0xe100, 0x1234, 0x0010, 0), bytes(8) + H(0xe100, 0x1235, 0x0010, 0),
                     dict(edit, address=hex(self.site + 10), before='3412', after='3512'))
        with self.assertRaisesRegex(ValueError, 'is a limit edit'):
            self.pin(stock_code, built_code, dict(edit, choices={'0': '114e', '1': '194d'}))
        with self.assertRaisesRegex(ValueError, 'in an entry window'):
            self.pin(H(0x4e11) + bytes(6) + H(0, 0, 0x0010, 0), H(0x4d19) + bytes(6) + H(0, 0, 0x0010, 0),
                     dict(edit, address=hex(self.site)))

    def test_a_data_move_of_one_whole_instruction_is_taken(self):
        # fast_memory's move (tooling/data_moves.py): the address immediate of one 8-byte load, here its first
        # site's, P1 = 84ca9e24 becoming P1 = 11905e24, then NOP, RTS.
        H = lambda *h: struct.pack('<%dH' % len(h), *h)
        before, after = bytes.fromhex('09daca84249e0000'), bytes.fromhex('09da9011245e0000')
        stock_code, built_code = bytes(8) + before + H(0, 0x0010), bytes(8) + after + H(0, 0x0010)
        edit = dict(kind='move', service='fast_memory', move='mix_buses', address=hex(self.site + 8), length=8,
                    before=before.hex(), after=after.hex(), name='m')
        pinned, report = self.pin(stock_code, built_code, edit)
        self.assertEqual(pinned['regions'][0]['sha256'], hashlib.sha256(built_code).hexdigest())
        self.assertEqual([a['kind'] for a in pinned['regions'][0]['absorbed']], ['move'])
        self.assertEqual(report, [dict(entry=hex(self.site), changed_bytes=3, edits=1)])
        with self.assertRaisesRegex(ValueError, 'in an entry window'):
            self.pin(before + bytes(8) + H(0, 0x0010), after + bytes(8) + H(0, 0x0010), dict(edit, address=hex(self.site)))

    def test_a_byte_no_edit_explains_is_refused(self):
        H = lambda *h: struct.pack('<%dH' % len(h), *h)
        stock_code = bytes(8) + H(0x4e11, 0, 0x0010, 0)
        with self.assertRaisesRegex(ValueError, 'outside any SDK edit'):
            self.pin(stock_code, bytes(8) + H(0x4d19, 0, 0x0010, 0),
                     dict(kind='limit', address=hex(self.site + 0x20), length=2, before='0000', after='0100'))


class Decoder(unittest.TestCase):
    def test_decoder_classes(self):
        read = lambda data: (lambda a, n: (data + bytes(8))[a:a + n])
        self.assertEqual(l1_decode.decode(read(bytes.fromhex('1000')), 0)[:2], (2, 'rts'))
        call = l1_decode.enc_pcrel24(0xe300, 0x100, 0x200)
        self.assertEqual(l1_decode.kind(0x100, struct.unpack('<HH', call) + (0, 0)), ('call', 0x200, None))
        self.assertEqual(l1_decode.kind(0, (0xdc00, 0x11a0, 0x4748, 0)), ('jumpa', 0x11a04748, None))
        self.assertEqual(l1_decode.kind(0, (0xda00, 0x84ca, 0x9ba4, 0)), ('imm64', 0x84ca9ba4, None))
        self.assertEqual(l1_decode.jump_absolute(0x11a04748), bytes.fromhex('00dca01148470000'))

    # The idle tape hook's stock path (sdk_tape_play): it clears its SDK flag through P2, then loads stock's
    # resume into P2 16 bytes after the flag's low half. Its pairs are the flag and the resume only, never stock's
    # high half with the flag's low one, which with the flag's low half at 0x389c (as a build with an effect and a
    # sampler places it) named a resume mid-instruction inside a planned region and stopped the build.
    HOOK = struct.pack('<11H', 0xe10a, 0x389c, 0xe14a, 0x1190, 0x6003, 0x0000, 0xe10a, 0x3548, 0xe14a, 0x8d50, 0x0052)
    HOOK_NAMES = [0x11903548, 0x1190389c, 0x8d503548]

    def test_a_half_load_overwritten_before_its_pair_names_nothing(self):
        read = lambda a, n: (self.HOOK + bytes(16))[a:a + n]
        self.assertEqual(sorted(l1_decode.constants(read, 0)), self.HOOK_NAMES)

    def test_the_builder_pairs_half_loads_the_same_way(self):
        script = ("import {constants} from './builder/hot_code.mjs';\n"
                  "const code = Buffer.from(process.argv[1], 'hex');\n"
                  "const read = (a, n) => { const out = new Uint8Array(n); out.set(code.subarray(a, a + n)); return out; };\n"
                  "console.log(JSON.stringify([...constants(read, 0)].sort((x, y) => x - y)));")
        result = subprocess.run(['node', '--input-type=module', '-e', script, self.HOOK.hex()], cwd=ROOT,
                                capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stderr[-2000:])
        self.assertEqual(json.loads(result.stdout), self.HOOK_NAMES)

    def test_every_loop_setup_form(self):
        kind = lambda pc, h0, h1: l1_decode.kind(pc, (h0, h1, 0, 0))
        self.assertEqual(kind(0x100, 0xe082, 0x0005), ('lsetup', 0x104, 0x10a))
        self.assertEqual(kind(0x100, 0xe0a2, 0x1005), ('lsetup', 0x104, 0x10a))
        self.assertEqual(kind(0x100, 0xe0f3, 0x3006), ('lsetup', 0x106, 0x10c))
        # Blackfin+ immediate count (rop 2): the loop starts at the next instruction. Stock 1.2.1 8d518d16.
        self.assertEqual(kind(0x8d518d16, 0xe0c0, 0x100c), ('lsetup', 0x8d518d1a, 0x8d518d2e))
        self.assertEqual(kind(0x8d518d16, 0xe0d1, 0xfc0c), ('lsetup', 0x8d518d1a, 0x8d518d2e))
        # LSETUPZ / LSETUPLEZ (rop 1 or 3, loop_z 1 or 2): also the next instruction.
        self.assertEqual(kind(0x100, 0xe0a0, 0x1406), ('lsetup', 0x104, 0x10c))
        self.assertEqual(kind(0x100, 0xe0e0, 0x1806), ('lsetup', 0x104, 0x10c))
        # Forms not known here are refused (unsafe in a region).
        self.assertEqual(kind(0x100, 0xe0a0, 0x1c06)[0], 'unknown32')
        self.assertEqual(kind(0x100, 0xe080, 0x0406)[0], 'unknown32')


class Analyse(unittest.TestCase):
    """analyse refuses anything that could run into an entry window or a region's loop from outside it."""
    site = 0x8d500000

    def facts(self):
        return mock.Mock(stock_code=[(self.site - 0x100, self.site + 0x100)],
                         scan_code=[(self.site - 0x100, self.site + 0x100)], module=(0x8d2d0380, 0x8d4cc380))

    def image(self, code, extra=b''):
        block = bytearray(0x200)
        block[0x100:0x100 + len(code)] = code
        block[:len(extra)] = extra
        return l1_decode.View(ldr_image([(self.site - 0x100, bytes(block))]), ldr)

    def regs(self, code, dismissed=()):
        return [dict(entry=self.site, end=self.site + len(code), subs=[], sha256=hashlib.sha256(code).hexdigest(),
                     dismissed=list(dismissed))]

    def test_a_loop_from_outside_reaching_into_a_region_is_refused(self):
        code = bytes(8) + struct.pack('<2H', 0xe082, 0x0003) + bytes(6) + struct.pack('<H', 0x0010) + bytes(4)
        windows, _dismissed = hot_code.analyse(self.image(code), self.image(code), self.regs(code), self.facts())
        self.assertEqual(set(windows), {self.site})
        outside = struct.pack('<2H', 0xe088, 0x000a)   # LSETUP at site - 4, top inside the region
        view = self.image(code, bytes(0x100 - 4) + outside)
        with self.assertRaisesRegex(ValueError, 'loop into a region'):
            hot_code.analyse(view, view, self.regs(code), self.facts())

    def test_absolute_transfers_and_pairs_into_a_window_are_refused(self):
        H = lambda *h: struct.pack('<%dH' % len(h), *h)
        s = self.site
        for name, form in (('JUMP.A', H(0xdc00, (s + 2) >> 16, (s + 2) & 0xffff, 0)),
                           ('CALL.A', H(0xde00, (s + 2) >> 16, (s + 2) & 0xffff, 0) + H(0x0010))):
            code = bytes(8) + form + H(0x0010)
            with self.subTest(form=name), self.assertRaisesRegex(ValueError, 'lands in its window'):
                hot_code.analyse(self.image(code), self.image(code), self.regs(code), self.facts())

    def test_a_pair_split_across_a_region_entry_is_checked(self):
        # P0.L = lo(entry+4) just before the region, then entry: P0.H = hi; NOP; NOP; JUMP (P0).
        H = lambda *h: struct.pack('<%dH' % len(h), *h)
        v = self.site + 4
        before, region = H(0xe108, v & 0xffff), H(0xe148, v >> 16) + H(0, 0) + H(0x0050, 0x0010) + H(0, 0)
        block = bytearray(0x200)
        block[0x100 - len(before):0x100] = before
        block[0x100:0x100 + len(region)] = region
        view = l1_decode.View(ldr_image([(self.site - 0x100, bytes(block))]), ldr)
        with self.assertRaisesRegex(ValueError, 'references into entry windows'):
            hot_code.analyse(view, view, self.regs(region), self.facts())

    def test_a_dismissal_proves_only_hits_of_its_own_kind(self):
        H = lambda *h: struct.pack('<%dH' % len(h), *h)
        at = self.site - 0x40
        outside = H(0xe100, 0xe100) + H(0x2000 | (((self.site + 2 - at) // 2) & 0xfff)) + H(0x0010)
        region = bytes(8) + H(0x0010) + bytes(6)
        block = bytearray(0x200)
        block[0x100 - 0x44:0x100 - 0x44 + len(outside)] = outside
        block[0x100:0x100 + len(region)] = region
        view = l1_decode.View(ldr_image([(self.site - 0x100, bytes(block))]), ldr)
        bogus = dict(kind='ldimm', at=hex(at), value=hex(self.site + 2), witness=hex(at - 2))
        for dismissed in ([], [bogus]):
            with self.subTest(dismissed=dismissed), self.assertRaisesRegex(ValueError, 'references into entry windows'):
                hot_code.analyse(view, view, self.regs(region, dismissed), self.facts())
        plan = {'regions': [dict(entry=hex(self.site), subs=[], dismissed=[bogus])]}
        with self.assertRaisesRegex(ValueError, 'dismisses short branches only'):
            hot_code.check_witnesses(plan, 'plan', {at - 2})


class Plan(unittest.TestCase):
    def test_a_plan_is_for_this_firmware_and_lists_its_regions(self):
        directory = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, directory)
        path = directory / 'plan.json'
        for plan, message in ((dict(PLAN, format='other'), 'not a hot-code plan'),
                              (dict(PLAN, firmware='opxy-9.9.9'), 'a plan for opxy-9.9.9'),
                              (dict(PLAN, regions=[]), 'lists its regions'),
                              (dict(PLAN, regions=[{'entry': '0x1'}]), 'invalid region')):
            path.write_text(json.dumps(plan), encoding='utf-8')
            with self.subTest(message=message), self.assertRaisesRegex(ValueError, message):
                hot_code.read_plan(path, config())
        path.write_text(json.dumps(PLAN), encoding='utf-8')
        self.assertEqual(hot_code.read_plan(path, config())['regions'], PLAN['regions'])


# Stock's load governor smoother, which docs/cpu-capabilities.md#load_governor reads (8d51c480), runs once a
# block: the end-to-end plan clones it, with load_governor's fixed-byte edits inside it.
SMOOTHER = 0x8d51c480


def smoother_plan(stock):
    """A one-region plan made here from the stock OS: the routine at SMOOTHER up to the end of what decodes."""
    view = l1_decode.View(stock, ldr)
    info = l1_decode.region(view.read, SMOOTHER, SMOOTHER + 0x200)
    end = max(pc + v[0] for pc, v in info['ins'].items())
    return {'format': hot_code.FORMAT, 'firmware': config()['id'],
            'regions': [{'entry': hex(SMOOTHER), 'end': hex(end), 'subs': [],
                         'stock_sha256': hashlib.sha256(view.read(SMOOTHER, end - SMOOTHER)).hexdigest()}]}


# A routine of stock's audio loop (8d50f144..8d50f1ca, once a block) whose code names fast_memory's engine block at
# six sites: a region of it holds six of the capability's moves.
MOVE_REGION = (0x8d50f144, 0x8d50f1ca)


def move_plan(stock):
    """smoother_plan with a second region, MOVE_REGION, made here from the stock OS."""
    plan = smoother_plan(stock)
    view = l1_decode.View(stock, ldr)
    entry, end = MOVE_REGION
    plan['regions'].append({'entry': hex(entry), 'end': hex(end), 'subs': [],
                            'stock_sha256': hashlib.sha256(view.read(entry, end - entry)).hexdigest()})
    return plan


@unittest.skipUnless(toolchain() and stock_os(), 'needs the pinned Blackfin tools (OPXY_TEST_COMPILER) and the '
                                                 'stock OS (OPXY_TEST_STOCK_OS)')
class Build(unittest.TestCase):
    """sdk.py build of a fixture collection that links every SDK unit naming stock's L1 code a build of it can
    (a synth, an effect, a kit with a Drumline page extension, a master processor; profiling on): without the
    capability the image is the one the tree this branch starts from builds (test_stock_l1_loads.base_tree), byte
    for byte; with it, the step places the plan, points the Drumline page's whole
    load of stock's render at its new place, sdk.py build's own verification rebuilds it, and the record says so;
    sdk.py verify rebuilds it from the package's copy of the plan, whatever became of the collection's."""

    def setUp(self):
        work = Path(tempfile.mkdtemp(prefix='hot-code-machines-'))
        self.addCleanup(shutil.rmtree, work, ignore_errors=True)
        kit, page, master = work / 'kit', work / 'probepage', work / 'probemaster'
        off_path_code.kit_folder(kit, {})
        off_path_code.page_folder(page)
        off_path_code.master_folder(master)
        self.machines, self.extensions = ('probesynth', 'probefx', kit), (page, master)

    def build(self, capabilities, settings=None, plan=None, root=ROOT):
        out = Path(tempfile.mkdtemp(prefix='hot-code-')) / 'package'
        self.addCleanup(shutil.rmtree, out.parent, ignore_errors=True)
        path = collection_file(self, capabilities, settings, plan, self.machines, self.extensions)
        command = [sys.executable, str(Path(root) / 'sdk.py'), 'build', '--toolchain', str(toolchain() / 'bin'),
                   '--compiler', str(toolchain()), '--stock-os', str(stock_os()), '--collection', str(path),
                   '--out', str(out)]
        result = subprocess.run(command, cwd=root, capture_output=True, text=True, timeout=1800)
        self.assertEqual(result.returncode, 0, result.stdout[-3000:] + result.stderr[-3000:])
        return out

    def test_without_a_plan_it_builds_with_the_shipped_one(self):
        # The cpu extension in a collection that names no plan: the build takes the SDK's shipped plan, so its image
        # has hot code and is byte for byte the build of the same collection naming that plan itself.
        # Every capability the cpu extension names, as it ships: the shipped plan's regions hold block_trims' sites.
        shipped = json.loads(native.shipped_hot_code_plan(config()).read_text(encoding='utf-8'))
        cpu = list(extension_at(ROOT / 'extensions/cpu').capabilities)
        with ThreadPoolExecutor(max_workers=2) as pool:
            jobs = [pool.submit(self.build, cpu), pool.submit(self.build, cpu, None, shipped)]
            default, named = (job.result() for job in jobs)
        record = json.loads((default / 'analysis/hot-code.json').read_text(encoding='utf-8'))
        self.assertEqual(record['verification']['checks'], 'all passed')
        self.assertEqual(json.loads((default / native.HOT_CODE_PLAN).read_text(encoding='utf-8')), shipped)
        for name in ('candidate/os.ldr', 'analysis/module.bin'):
            self.assertEqual((default / name).read_bytes(), (named / name).read_bytes(), name)
        self.assertNotEqual((default / 'candidate/os.ldr').read_bytes(), (default / 'analysis/linked-os.ldr').read_bytes())

    def test_an_effect_and_a_sampler_with_the_cpu_extension_build(self):
        # A synth, an effect and a sampler with the cpu extension and the shipped plan: their layout put the idle
        # tape hook's flag where the step once paired its low half with stock's resume and stopped the build
        # (Decoder.HOOK). The step runs and verifies.
        self.machines, self.extensions = ('probesynth', 'probefx', 'probesample'), ()
        out = self.build(list(extension_at(ROOT / 'extensions/cpu').capabilities))
        record = json.loads((out / 'analysis/hot-code.json').read_text(encoding='utf-8'))
        self.assertEqual(record['verification']['checks'], 'all passed')

    def test_off_is_the_image_without_it_and_on_places_the_plan(self):
        work = Path(tempfile.mkdtemp(prefix='hot-code-base-'))
        self.addCleanup(shutil.rmtree, work, ignore_errors=True)
        base = test_stock_l1_loads.base_tree(work / 'base')
        if base is None:
            self.skipTest('git cannot name the base tree (set OPXY_TEST_BASE_REF)')
        with ThreadPoolExecutor(max_workers=2) as pool:
            jobs = [pool.submit(self.build, ['load_governor'], root=base), pool.submit(self.build, ['load_governor'])]
            before, without = (job.result() for job in jobs)
        report = json.loads((without / 'analysis/compile-report.json').read_text(encoding='utf-8'))
        self.assertTrue({'drumline', 'samples', 'master_filter'} <= set(report['services']), report['services'])
        self.assertTrue(report['profiling'])
        for name in ('candidate/os.ldr', 'analysis/module.bin'):
            self.assertEqual((without / name).read_bytes(), (before / name).read_bytes(), 'base tree: ' + name)
        self.assertFalse((without / 'analysis/hot-code.json').exists())
        self.assertNotIn('code_placement', json.loads((without / 'analysis/compile-report.json').read_text()))

        plan = smoother_plan(stock_os().read_bytes())
        on = self.build(['load_governor', 'hot_code'], None, plan)
        record = json.loads((on / 'analysis/hot-code.json').read_text(encoding='utf-8'))
        self.assertEqual(record['verification']['checks'], 'all passed')
        self.assertEqual(record['verification']['regions'], 1)
        # load_governor's edits in the smoother are taken as fixed bytes.
        self.assertEqual({a['kind'] for a in record['pinned']['regions'][0]['absorbed']}, {'limit'})
        report = json.loads((on / 'analysis/compile-report.json').read_text(encoding='utf-8'))
        self.assertGreater(report['code_placement']['sections'], 0)
        # The image the step started from is the build's own, kept beside it, and differs from what it installs.
        self.assertNotEqual((on / 'analysis/linked-os.ldr').read_bytes(), (on / 'candidate/os.ldr').read_bytes())
        facts = hot_code.Facts(config())
        image = l1_decode.View((on / 'candidate/os.ldr').read_bytes(), ldr)
        home = int(record['report']['drumline']['moved_to'], 16)
        self.assertEqual(struct.unpack('<I', image.read(facts.method_slot, 4))[0],
                         home + facts.method_entry - facts.slot[0])
        self.assertEqual(image.read(SMOOTHER, 8), l1_decode.jump_absolute(int(record['report']['regions'][0]['clone'], 16)))
        # The Drumline page's render calls stock's render through whole loads, each now of its new place.
        loads = [int(at, 16) for at in record['report']['drumline']['module_loads']]
        self.assertTrue(loads)
        for at in loads:
            self.assertEqual(l1_decode.decode(image.read, at)[1:3], ('imm64', home + facts.method_entry - facts.slot[0]))
        # The package keeps the plan as read; sdk.py verify rebuilds from that copy, not the collection's file.
        self.assertEqual(json.loads((on / native.HOT_CODE_PLAN).read_text(encoding='utf-8')), plan)
        entries = json.loads((on / 'manifest.json').read_text(encoding='utf-8'))['collection']
        collection_plan = Path(next(e['hot_code'] for e in entries if 'hot_code' in e))
        collection_plan.unlink()   # moved away (nothing reads it, so an edited one is the same)
        catalog = next(native.STOCK_CONTENT.glob('*_factory.json'))   # the repository's copy of stock's catalog
        native.verification(stock_os().read_bytes(), catalog.read_bytes(), on,
                            toolchain() / 'bin', toolchain(), require_record=False)

    def test_with_fast_memory_each_alone_and_together(self):
        # fast_memory's data moves and hot_code's step meet in the stock image (the step pins its regions to the
        # build's edits, moves included, and adds its record beside the moves' fills). Each alone and both together.
        # The plan's second region
        # holds six move sites: with fast_memory the step takes them as the build's fixed bytes and the clone keeps
        # the moved addresses; without it the same region is stock's.
        from tooling import data_moves
        plan = move_plan(stock_os().read_bytes())
        with ThreadPoolExecutor(max_workers=3) as pool:
            jobs = [pool.submit(self.build, ['load_governor', 'fast_memory']),
                    pool.submit(self.build, ['load_governor', 'hot_code'], None, plan),
                    pool.submit(self.build, ['load_governor', 'fast_memory', 'hot_code'], None, plan)]
            moved, hot, both = (job.result() for job in jobs)
        self.assertFalse((moved / 'analysis/hot-code.json').exists())
        moves = data_moves.edits(config())
        fills = data_moves.fill_records(config())
        for package, with_moves in ((moved, True), (hot, False), (both, True)):
            image = (package / 'candidate/os.ldr').read_bytes()
            view = l1_decode.View(image, ldr)
            with self.subTest(package=package.parent.name):
                self.assertEqual([view.read(int(p['address'], 16), 8).hex() for p in moves],
                                 [p['after' if with_moves else 'before'] for p in moves])
                added = [(r['target'], r['count']) for r in ldr(image) if r['fill'] and (r['target'], r['count']) in fills]
                self.assertEqual(added, fills if with_moves else [])
        for package in (hot, both):
            record = json.loads((package / 'analysis/hot-code.json').read_text(encoding='utf-8'))
            self.assertEqual(record['verification']['checks'], 'all passed')
            self.assertEqual(record['verification']['regions'], 2)
            sites = [p for p in moves if MOVE_REGION[0] <= int(p['address'], 16) < MOVE_REGION[1]]
            self.assertEqual(len(sites), 6)
            absorbed = [a for a in record['pinned']['regions'][1]['absorbed'] if a['kind'] == 'move']
            self.assertEqual(sorted(int(a['at'], 16) for a in absorbed),
                             sorted(int(p['address'], 16) for p in sites) if package is both else [])
            # The clone in L1 holds each site's instruction as the build left it: moved with fast_memory.
            clone = int(record['report']['regions'][1]['clone'], 16)
            view = l1_decode.View((package / 'candidate/os.ldr').read_bytes(), ldr)
            for p in sites:
                at = clone + int(p['address'], 16) - MOVE_REGION[0]
                self.assertEqual(view.read(at, 8).hex(), p['after' if package is both else 'before'], hex(at))
        # Together, the step places the regions where it places them alone; only the move region's bytes (its
        # sha256 of the build's bytes) differ, by the moves.
        alone, together = (json.loads((p / 'analysis/hot-code.json').read_text(encoding='utf-8'))['report']
                           for p in (hot, both))
        drop = lambda regions: [{k: v for k, v in r.items() if k != 'sha256'} for r in regions]
        self.assertEqual(drop(together['regions']), drop(alone['regions']))
        self.assertEqual([a['sha256'] == b['sha256'] for a, b in zip(alone['regions'], together['regions'])],
                         [True, False])

    def test_with_the_on_chip_loader_fast_memory_each_alone_and_together(self):
        # fast_memory and l2_loader share no stock site and no memory: the moves are in stock's audio code and its
        # blocks go to L1 data bank B; the loader's edits are its ring sites and hooks, its ring goes to the module
        # reservation's top and its arena is on-chip L2. They meet in one data symbol: the loader reads stock's voice
        # wrappers (stock_voice_wrappers), which are in fast_memory's engine block, so with both the loader reads them
        # where the move puts them. Each alone and both.
        from tooling import data_moves, l2_loader
        profile = config()
        moves = data_moves.edits(profile)
        loader_edits = [p for p in profile['patches'] if p.get('service') in (l2_loader.SERVICE, l2_loader.WIDE_SERVICE)]
        spans = lambda edits: {a for p in edits for a in range(int(p['address'], 16), int(p['address'], 16) + p['length'])}
        self.assertTrue(loader_edits)
        self.assertFalse(spans(moves) & spans(loader_edits))
        bank_b = [(b.to, b.to + b.end - b.start) for b in data_moves.enabled(profile)]
        theirs = [*l2_loader.arena(True), (l2_loader.RING_HOME, l2_loader.RING_HOME + l2_loader.RING_BYTES)]
        self.assertFalse([(a, b) for a in bank_b for b in theirs if a[0] < b[1] and b[0] < a[1]])
        caps = ['load_governor', 'fast_memory', 'l2_loader']
        with ThreadPoolExecutor(max_workers=3) as pool:
            jobs = [pool.submit(self.build, ['load_governor', 'fast_memory']),
                    pool.submit(self.build, ['load_governor', 'l2_loader']),
                    pool.submit(self.build, caps)]
            moved, loader, both = (job.result() for job in jobs)
        report = lambda out: json.loads((out / 'analysis/compile-report.json').read_text(encoding='utf-8'))
        self.assertNotIn('l2_loader', report(moved))
        self.assertEqual(sorted(b['owner'] for b in report(both)['l2_loader']['blobs']),
                         sorted(b['owner'] for b in report(loader)['l2_loader']['blobs']))
        self.assertTrue(report(both)['l2_loader']['blobs'])
        fills = data_moves.fill_records(profile)
        wrappers = data_moves.SYMBOLS['stock_voice_wrappers']
        for package, with_moves in ((moved, True), (loader, False), (both, True)):
            image = (package / 'candidate/os.ldr').read_bytes()
            view = l1_decode.View(image, ldr)
            with self.subTest(package=package.parent.name):
                self.assertEqual([view.read(int(p['address'], 16), 8).hex() for p in moves],
                                 [p['after' if with_moves else 'before'] for p in moves])
                self.assertEqual([(r['target'], r['count']) for r in ldr(image) if r['fill'] and
                                  (r['target'], r['count']) in fills], fills if with_moves else [])
                _data, _sections, symbols = off_path_code.read_elf(package / 'analysis/module.elf')
                value = {s['name']: s['value'] for s in symbols}.get('stock_voice_wrappers')
                if package is not moved:   # only the loader names it
                    self.assertEqual(value, data_moves.ENGINE_STATE.moved(wrappers) if with_moves else wrappers)


    def test_with_the_on_chip_loader_each_works_alone_and_together(self):
        # hot_code and l2_loader share no profile site; they share the module's link (the loader's records are
        # finalized from the placed link and linked again with its script) and the reservation's free tail
        # (Drumline's home goes below the loader's moved log ring, the ring is its free-tail claim, native.TAIL_CLAIMS). Each alone and
        # both: every build passes sdk.py build's own verification.
        from tooling import l2_loader
        plan = smoother_plan(stock_os().read_bytes())
        caps = ['load_governor', 'hot_code', 'l2_loader']
        with ThreadPoolExecutor(max_workers=3) as pool:
            jobs = [pool.submit(self.build, ['load_governor', 'hot_code'], None, plan),
                    pool.submit(self.build, ['load_governor', 'l2_loader']),
                    pool.submit(self.build, caps, None, plan)]
            hot, loader, both = (job.result() for job in jobs)
        report = lambda out: json.loads((out / 'analysis/compile-report.json').read_text(encoding='utf-8'))
        record = lambda out: json.loads((out / 'analysis/hot-code.json').read_text(encoding='utf-8'))
        home = lambda out: int(record(out)['report']['drumline']['moved_to'], 16)
        facts = hot_code.Facts(config())
        # hot_code alone: Drumline at the reservation's top; the loader alone: blobs, no placement, no step.
        self.assertTrue(facts.module[1] - 32 < home(hot) + facts.home_bytes <= facts.module[1])
        self.assertGreater(home(hot), l2_loader.RING_HOME)
        self.assertNotIn('l2_loader', report(hot))
        self.assertTrue(report(loader)['l2_loader']['blobs'])
        self.assertNotIn('code_placement', report(loader))
        self.assertFalse((loader / 'analysis/hot-code.json').exists())
        # Both: the step verified, Drumline below the moved ring, the placement and the loader's blobs in one image.
        self.assertEqual(record(both)['verification']['checks'], 'all passed')
        self.assertLessEqual(home(both) + facts.home_bytes, l2_loader.RING_HOME)
        self.assertGreaterEqual(home(both), int(record(both)['report']['drumline']['module_end'], 16))
        self.assertGreater(report(both)['code_placement']['sections'], 0)
        self.assertEqual(sorted(b['owner'] for b in report(both)['l2_loader']['blobs']),
                         sorted(b['owner'] for b in report(loader)['l2_loader']['blobs']))
        image = l1_decode.View((both / 'candidate/os.ldr').read_bytes(), ldr)
        self.assertEqual(image.read(SMOOTHER, 8), l1_decode.jump_absolute(int(record(both)['report']['regions'][0]['clone'], 16)))


if __name__ == '__main__':
    unittest.main()
