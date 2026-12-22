"""A grayscale design with its own display headers (SDK 1.45, docs/display.md): its declaration, and the units a
browser kit carries for it (native.graphics_objects)."""
from contextlib import redirect_stdout
import io
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

from tooling import custom_preview, machines
from tooling.machines import machine_at
from tooling.pipeline import ROOT, TOOLCHAIN_HOME

TOOLS = Path(os.environ.get('OPXY_TEST_COMPILER') or ROOT / TOOLCHAIN_HOME) / 'bin'
HIDDEN = dict(creationflags=subprocess.CREATE_NO_WINDOW) if os.name == 'nt' else {}
OFFSET = '#pragma once\n#include <opxy/types.hpp>\nnamespace grayprobe {\nconstexpr opxy::i32 row = %d;\n}\n'


def scaffold(folder, include=True):
    """A synth whose display code places its nodes at a row a header of its own holds, with a grey design that moves
    them (its own header) when `include`."""
    with redirect_stdout(io.StringIO()):
        custom_preview.scaffold(folder, 'grayprobe', 'Gray Probe', repository=True, schema=1)
    original = (folder / 'panel.svg.fragment').read_bytes()
    (folder / 'panel.svg.fragment').write_bytes(original.replace(b'#ffffff', b'#ff0000'))
    (folder / 'row.h').write_text(OFFSET % 120)
    display_h = (folder / 'display.h').read_text()
    (folder / 'display.h').write_text(display_h.replace('#include <opxy/ui/Drawing.hpp>\n', '#include <opxy/ui/Drawing.hpp>\n#include "row.h"\n'))
    display = (folder / 'display.cpp').read_text()
    (folder / 'display.cpp').write_text(display.replace('120 * unit', 'row * unit'))
    (folder / 'grayscale/include').mkdir(parents=True)
    (folder / 'grayscale/panel.svg.fragment').write_bytes(original.replace(b'#ffffff', b'#bbbbbb'))
    (folder / 'grayscale/include/row.h').write_text(OFFSET % 100)
    record = json.loads((folder / 'machine.json').read_bytes())
    record['graphics'] = {'grayscale': {'artwork': 'grayscale/panel.svg.fragment', 'include': 'grayscale/include'}
                          if include else 'grayscale/panel.svg.fragment'}
    (folder / 'machine.json').write_text(json.dumps(record))
    return record


FIXTURES = ROOT / 'tests/fixtures/machines'
GREY_TAG = '\n[[gnu::used]] static const char grayscale_look[] = "grey";\n'


def grey_hex(match):
    """A #RRGGBB colour as the grey of its luminance."""
    r, g, b = (int(match.group(1)[i:i + 2], 16) for i in (0, 2, 4))
    level = round(0.299 * r + 0.587 * g + 0.114 * b)
    return '#%02x%02x%02x' % (level, level, level)


def other_kinds(folder):
    """A drum kit, a sample engine drawing its own screen and a note player drawing its page, each copied from a
    fixture, with a grey design: its artwork in greys and its own display.h (a marked copy, so its display unit
    differs). Returns their folders."""
    import re
    import shutil
    made = []
    for name, source in (('probekit16', 'probekit16'), ('probesample', 'probesample'), ('probeplayer', 'probeplayer')):
        target = folder / name
        shutil.copytree(FIXTURES / source, target)
        if name == 'probesample':
            # The sampler fork drawing its own screen (SDK 1.8), with the synth fixture's display code.
            definition = json.loads((target / 'definition.json').read_text(encoding='utf-8'))
            synth = json.loads((FIXTURES / 'probesynth/definition.json').read_text(encoding='utf-8'))
            for key in ('padSettings', 'drumControls'):
                definition['resources'].pop(key)
            definition['resources']['display'] = synth['resources']['display']
            (target / 'definition.json').write_text(json.dumps(definition), encoding='utf-8')
            for file in ('display.cpp', 'display.h', 'core.h', 'panel.svg.fragment'):
                text = (FIXTURES / 'probesynth' / file).read_text(encoding='utf-8')
                (target / file).write_text(text.replace('probesynth', 'probesample'), encoding='utf-8')
            record = json.loads((target / 'machine.json').read_text(encoding='utf-8'))
            record.pop('identity', None)
            record.update(sdk='1.8', base='sampler')
            (target / 'machine.json').write_text(json.dumps(record), encoding='utf-8')
        (target / 'grayscale/include').mkdir(parents=True)
        panel = (target / 'panel.svg.fragment').read_text(encoding='utf-8')
        (target / 'grayscale/panel.svg.fragment').write_text(
            re.sub(r'#([0-9a-fA-F]{6})\b', grey_hex, panel), encoding='utf-8')
        (target / 'grayscale/include/display.h').write_text(
            (target / 'display.h').read_text(encoding='utf-8') + GREY_TAG, encoding='utf-8')
        record = json.loads((target / 'machine.json').read_text(encoding='utf-8'))
        record['graphics'] = {'grayscale': {'artwork': 'grayscale/panel.svg.fragment', 'include': 'grayscale/include'}}
        (target / 'machine.json').write_text(json.dumps(record), encoding='utf-8')
        made.append(target)
    return made


class DeclarationTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.source = Path(self.temp.name).resolve() / 'machine'
        self.record = scaffold(self.source)

    def save(self):
        (self.source / 'machine.json').write_text(json.dumps(self.record))

    def test_the_object_form_names_the_artwork_and_the_headers(self):
        m = machine_at(self.source)
        self.assertEqual((m.grayscale, m.grayscale_include), ('grayscale/panel.svg.fragment', 'grayscale/include'))
        self.assertEqual(sorted(machines.grayscale_headers(m.root, m.grayscale_include)), ['row.h'])
        # The string form and no declaration build as before.
        self.record['graphics'] = {'grayscale': 'grayscale/panel.svg.fragment'}; self.save()
        self.assertEqual((machine_at(self.source).grayscale, machine_at(self.source).grayscale_include),
                         ('grayscale/panel.svg.fragment', None))
        del self.record['graphics']; self.save()
        self.assertEqual((machine_at(self.source).grayscale, machine_at(self.source).grayscale_include), (None, None))

    def test_the_object_form_keeps_the_machines_own_sdk(self):
        # Declaring a design asks for no newer sdk, so the machine's other rules stay its own SDK's.
        for sdk in ('1.44', '1.5'):
            with self.subTest(sdk=sdk):
                self.record['sdk'] = sdk; self.save()
                m = machine_at(self.source)
                self.assertEqual((m.sdk, m.grayscale_include), (machines.sdk_version(sdk), 'grayscale/include'))
        self.record['sdk'] = '1.4'; self.save()
        with self.assertRaisesRegex(ValueError, 'needs "sdk": "1.5"'):
            machine_at(self.source)

    def test_bad_declarations_and_headers_are_refused(self):
        artwork = 'grayscale/panel.svg.fragment'
        for graphics in ({'grayscale': {'include': 'grayscale/include'}},
                         {'grayscale': {'artwork': artwork, 'include': 'grayscale/include', 'extra': 1}},
                         {'grayscale': {'artwork': artwork, 'include': '../include'}},
                         {'grayscale': {'artwork': artwork, 'include': '/include'}},
                         {'grayscale': {'artwork': artwork, 'include': 'missing'}},
                         {'grayscale': {'artwork': artwork, 'include': '.'}}):
            with self.subTest(graphics=graphics):
                self.record['graphics'] = graphics; self.save()
                with self.assertRaises(ValueError):
                    machine_at(self.source)
        self.record['graphics'] = {'grayscale': {'artwork': artwork, 'include': 'grayscale/include'}}; self.save()
        include = self.source / 'grayscale/include'
        for name, text, message in (('other.h', '#pragma once\n', 'replaces no header'),
                                    ('engine.cpp', '// not a header\n', 'a grayscale header is'),
                                    ('empty.hpp', '', 'a grayscale header is')):
            with self.subTest(name=name):
                (include / name).write_text(text)
                with self.assertRaisesRegex(ValueError, message):
                    machine_at(self.source)
                (include / name).unlink()
        (include / 'row.h').unlink()
        with self.assertRaisesRegex(ValueError, '1 to 64 headers'):
            machine_at(self.source)

    def test_its_bindings_may_move_only_with_its_own_headers(self):
        variant = self.source / 'grayscale/panel.svg.fragment'
        variant.write_bytes(variant.read_bytes().replace(
            b'id="grayprobe_node_0"', b'id="grayprobe_node_0" transform="matrix(1 0 0 1 1 0)"'))
        machine_at(self.source)
        self.record['graphics'] = {'grayscale': 'grayscale/panel.svg.fragment'}; self.save()
        with self.assertRaisesRegex(ValueError, 'origin or fill behavior'):
            machine_at(self.source)

    def test_a_drum_kit_a_sample_engine_and_a_player_read_their_designs(self):
        for folder in other_kinds(self.source.parent):
            with self.subTest(machine=folder.name):
                m = machine_at(folder)
                self.assertEqual((m.grayscale, m.grayscale_include), ('grayscale/panel.svg.fragment', 'grayscale/include'))
                self.assertEqual(sorted(machines.grayscale_headers(m.root, m.grayscale_include)), ['display.h'])

    def test_a_drawn_page_of_any_kind_may_declare_a_design(self):
        effect = self.source.parent / 'effect'
        with redirect_stdout(io.StringIO()):
            custom_preview.scaffold(effect, 'grayeffect', 'Gray Effect', kind='effect', repository=True)
        record = json.loads((effect / 'machine.json').read_bytes())
        record['kind'] = 'drum'
        record['graphics'] = {'grayscale': 'panel.grayscale.svg.fragment'}
        (effect / 'panel.grayscale.svg.fragment').write_text('<g/>')
        (effect / 'machine.json').write_text(json.dumps(record))
        for kind in ('drum', 'sample', 'player'):
            for sdk in ('1.0', '1.44'):
                record.update(kind=kind, sdk=sdk)
                self.assertEqual(machines.graphics_variant(record), ('panel.grayscale.svg.fragment', None))
        record['kind'] = 'extension'
        with self.assertRaisesRegex(ValueError, 'synth, effect, drum kit, sample engine or note player'):
            machines.graphics_variant(record)


@unittest.skipUnless((TOOLS / ('bfin-elf-g++' + ('.exe' if os.name == 'nt' else ''))).is_file(),
                     'No firmware toolchain (sdk.py toolchain fetch, or set OPXY_TEST_COMPILER)')
class GraphicsObjectTests(unittest.TestCase):
    def test_a_kit_carries_the_units_its_own_headers_change(self):
        from tooling import native
        from tooling.pipeline import tool_paths
        with tempfile.TemporaryDirectory(prefix='grayscale-headers-') as folder:
            folder = Path(folder).resolve()
            source = folder / 'machine'
            scaffold(source)
            out = folder / 'module'
            result = subprocess.run([sys.executable, str(ROOT / 'sdk.py'), 'compile', '--machine', str(source),
                                     '--toolchain', str(TOOLS), '--compiler', str(TOOLS.parent), '--out', str(out)],
                                    capture_output=True, text=True, timeout=1200, cwd=ROOT, **HIDDEN)
            self.assertEqual(result.returncode, 0, result.stdout[-4000:] + result.stderr[-4000:])
            report = json.loads((out / 'compile-report.json').read_text(encoding='utf-8'))
            objects = {name: (out / name).read_bytes() for name in report['objects']}
            profile, machines_, _definitions = native.configuration([{'path': str(source)}])
            tools, sweep = tool_paths(TOOLS), report.get('benchmark_sweep', False)
            built = native.graphics_objects(folder / 'looks', tools, TOOLS.parent, profile, machines_, objects, sweep)
            # Only the display unit includes the header; every other unit compiles as the native build's.
            self.assertEqual(sorted(built), ['grayprobe/display.o'])
            self.assertNotEqual(built['grayprobe/display.o'], objects['grayprobe/display.o'])
            # A unit including none of the design's headers is not compiled again (the native object serves both
            # looks); one that does must, from the copy as it is, give the native build's object back.
            shared = dict(objects, **{'grayprobe/voice.o': objects['grayprobe/voice.o'] + b'x'})
            self.assertEqual(sorted(native.graphics_objects(folder / 'shared', tools, TOOLS.parent, profile, machines_,
                                                            shared, sweep)), ['grayprobe/display.o'])
            changed = dict(objects, **{'grayprobe/display.o': objects['grayprobe/display.o'] + b'x'})
            with self.assertRaisesRegex(ValueError, 'differs from the native build'):
                native.graphics_objects(folder / 'again', tools, TOOLS.parent, profile, machines_, changed, sweep)
            # With kept units, the second build of the same machine is kept, and leaves in its GRAYSCALE folder the
            # objects and assembly the first left (l2_loader_graphics links them); a changed design header builds again.
            from unittest import mock
            from tooling import object_cache
            looks = lambda name: {p.relative_to(folder / name).as_posix(): p.read_bytes()
                                  for p in (folder / name / native.GRAYSCALE / 'objects').rglob('*') if p.suffix in ('.o', '.s')}
            with mock.patch.dict(os.environ, {'OPXY_BUILD_CACHE': str(folder / 'cache')}):
                first = native.graphics_objects(folder / 'kept1', tools, TOOLS.parent, profile, machines_, objects,
                                                sweep)
                with mock.patch.object(native, 'compile_machine_cxx', side_effect=AssertionError('compiled')):
                    self.assertEqual(native.graphics_objects(folder / 'kept2', tools, TOOLS.parent, profile, machines_,
                                                             objects, sweep), first)
                self.assertEqual(first, built)
                self.assertEqual(looks('kept2'), looks('kept1'))
                self.assertTrue(looks('kept1'))
                header = source / 'grayscale/include/row.h'
                header.write_bytes(header.read_bytes() + b'\n#define GRAYPROBE_CHANGED 1\n')
                with mock.patch.object(native, 'compile_machine_cxx', wraps=native.compile_machine_cxx) as compiles:
                    self.assertEqual(native.graphics_objects(folder / 'kept3', tools, TOOLS.parent, profile,
                                                             machines_, objects, sweep), first)  # a define nothing uses
                self.assertTrue(compiles.called)
                self.assertEqual(sorted(looks('kept3')), sorted(looks('kept1')))
            # A design without its own headers, or none, builds no units: the kit is as before.
            record = json.loads((source / 'machine.json').read_bytes())
            record['graphics'] = {'grayscale': 'grayscale/panel.svg.fragment'}
            (source / 'machine.json').write_text(json.dumps(record))
            _profile, plain, _ = native.configuration([{'path': str(source)}])
            self.assertEqual(native.graphics_objects(folder / 'none', tools, TOOLS.parent, profile, plain, objects, sweep), {})



from browser_kit_export_support import KitExport, needs_tools  # noqa: E402


@needs_tools
class GrayscaleKitExport(KitExport, unittest.TestCase):
    def test_a_kit_carries_the_design_and_links_it_as_gnu_ld_does(self):
        # The export's own check (tools/check_browser_kit.mjs) links the collection and the machine alone with its
        # design's units and requires GNU ld's module; the builder then links them only while it is set to grayscale.
        with tempfile.TemporaryDirectory(prefix='grayscale-kit-') as folder:
            source = Path(folder).resolve() / 'grayprobe'
            scaffold(source)
            kit_dir = self.export(source)
            kit = json.loads((kit_dir / 'kit.json').read_text(encoding='utf-8'))
            entry = next(m for m in kit['machines'] if m['id'] == 'grayprobe')
            self.assertTrue(entry['grayscaleCode'])
            # Its preview runs its own display code too (core.previewModule).
            self.assertNotEqual(entry['preview']['grayscale']['wasm'], entry['preview']['wasm'])
            self.assertEqual([o['name'] for o in kit['graphicsObjects']['grayscale']], ['grayprobe/display.o'])
            self.assertTrue((kit_dir / 'objects/graphics/grayscale/grayprobe/display.o').is_file())
            self.assertTrue((kit_dir / 'reference/selections-grayscale.json').is_file())
            script = ("import {readFileSync} from 'node:fs';"
                      "import {openKit, linkKit, graphicsKit} from './builder/core.mjs';"
                      "const kit = await openKit(JSON.parse(readFileSync(process.argv[1], 'utf8')));"
                      "const link = graphics => Buffer.from(linkKit(graphicsKit(kit, {graphics}), ['grayprobe']).module).toString('hex');"
                      "console.log(JSON.stringify([link('colorful') === Buffer.from(linkKit(kit, ['grayprobe']).module).toString('hex'),"
                      " link('grayscale') !== link('colorful')]));")
            result = subprocess.run(['node', '--input-type=module', '-e', script, str(kit_dir / 'kit.json')], cwd=ROOT,
                                    capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stderr[-2000:])
            self.assertEqual(json.loads(result.stdout), [True, True])
            # The same machine without its own headers: no units, the kit as before.
            record = json.loads((source / 'machine.json').read_bytes())
            record['graphics'] = {'grayscale': 'grayscale/panel.svg.fragment'}
            (source / 'machine.json').write_text(json.dumps(record))
            plain = json.loads((self.export(source) / 'kit.json').read_text(encoding='utf-8'))
            self.assertNotIn('graphicsObjects', plain)
            plain_entry = next(m for m in plain['machines'] if m['id'] == 'grayprobe')
            self.assertNotIn('grayscaleCode', plain_entry)
            self.assertNotIn('grayscale', plain_entry['preview'])

    def test_with_the_cpu_extension_hot_code_and_the_loader_link_the_designs_units_as_gnu_ld_does(self):
        # The export's check links the design's units with hot code and the on-chip loader on, alone and together,
        # in each memory layout, against GNU ld; the loader's verdicts for them come from links with them.
        with tempfile.TemporaryDirectory(prefix='grayscale-cpu-kit-') as folder:
            source = Path(folder).resolve() / 'grayprobe'
            scaffold(source)
            kit_dir = self.export(source, extensions=[ROOT / 'extensions/cpu'])
            kit = json.loads((kit_dir / 'kit.json').read_text(encoding='utf-8'))
            self.assertIn('grayprobe', kit['l2']['plans'])
            self.assertTrue(kit['hotCode'])
            checked = [json.loads((kit_dir / 'reference' / name).read_text(encoding='utf-8'))
                       for name in ('selections-grayscale.json', 'selections-grayscale-expanded.json')
                       if (kit_dir / 'reference' / name).is_file()]
            self.assertEqual(len(checked), 2 if 'experimental_memory' in kit['profile'] else 1)
            for results in checked:
                settings = [r.get('settings', {}) for r in results]
                for wanted in ({}, {'hot_code': 1}, {'l2_loader': 1}, {'hot_code': 1, 'l2_loader': 1}):
                    self.assertIn(wanted, settings)

    def test_a_drum_kit_a_sample_engine_and_a_player_link_their_designs_and_preview_them(self):
        # Each kind's design units ship in the kit and link as GNU ld links them (the export's check); a machine with
        # a browser preview gets the design's own.
        with tempfile.TemporaryDirectory(prefix='grayscale-kinds-') as folder:
            folders = other_kinds(Path(folder).resolve())
            kit_dir = self.export(*folders)
            kit = json.loads((kit_dir / 'kit.json').read_text(encoding='utf-8'))
            owners = {o['owner'] for o in kit['graphicsObjects']['grayscale']}
            self.assertEqual(owners, {f.name for f in folders})
            for f in folders:
                entry = next(m for m in kit['machines'] if m['id'] == f.name)
                self.assertTrue(entry['grayscaleCode'], f.name)
                if 'wasm' in entry.get('preview', {}):
                    self.assertNotEqual(entry['preview']['grayscale']['wasm'], entry['preview']['wasm'], f.name)
            checked = json.loads((kit_dir / 'reference/selections-grayscale.json').read_text(encoding='utf-8'))
            self.assertTrue({f.name for f in folders} <= {id for r in checked for id in r['selected']})

class GraphicsLayoutClash(unittest.TestCase):
    def test_a_header_changing_a_unit_the_larger_layout_replaces_is_refused(self):
        from unittest import mock
        from tooling import browser_kit, native
        m = mock.Mock(grayscale_include='grayscale/include')
        with tempfile.TemporaryDirectory() as out, \
                mock.patch.object(native, 'object_owners', return_value={'heapy/voice.o': 'heapy'}), \
                mock.patch.object(native, 'graphics_objects', return_value={'heapy/voice.o': b'grey'}):
            with self.assertRaisesRegex(ValueError, 'larger memory layout also replaces.*heapy/voice.o'):
                browser_kit.graphics_objects(Path(out), {}, 'compiler', {}, [m], {}, False, out, ['heapy/voice.o'])
            # Units the layout does not replace are carried.
            looks = browser_kit.graphics_objects(Path(out), {}, 'compiler', {}, [m], {}, False, out, ['heapy/registration.o'])
            self.assertEqual([o['name'] for o in looks['grayscale']], ['heapy/voice.o'])

if __name__ == '__main__':
    unittest.main()
