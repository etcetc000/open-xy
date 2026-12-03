"""A machine's hot functions (docs/cpu-capabilities.md#hot-functions): the optional hot-functions.json, the compile of
a machine that has it (one code section per function, its listed functions' sections renamed), the check that every
listed name still names a function, and the audio code placement (hot_code at 1) taking the listed sections, in the
native build and in the browser builder alike. Only a collection offering hot_code (an extension selecting it, the
collection's plan) reads a list; any other compiles and links as if no machine had one.
"""
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

from off_path_code import FIXTURES, toolchain
from tooling import hot_code, native
from tooling.pipeline import ROOT


def machine(test, functions=None, raw=None):
    root = Path(tempfile.mkdtemp())
    test.addCleanup(shutil.rmtree, root)
    if functions is not None or raw is not None:
        (root / native.HOT_FUNCTIONS).write_text(raw if raw is not None else
                                                 json.dumps({'schema': 1, 'functions': functions}), encoding='utf-8')
    return mock.Mock(id='probe', root=root)


ASSEMBLY = '\n'.join([
    '\t.section\t.text.probe_render,"ax",@progbits',
    '_probe_render:',
    '\tcall _helper;',
    '\t.section\t.rodata',
    '\t.section\t.text.probe_render,"ax",@progbits',
    '\trts;',
    '\t.section\t.text.unlikely.probe_start,"ax",@progbits',
    '_probe_start:',
    '\trts;',
    '\t.section\t.text.helper.isra.0,"ax",@progbits',
    '_helper.isra.0:',
    '\trts;',
    '.text;',
])


class File(unittest.TestCase):
    def test_absent_means_none(self):
        self.assertIsNone(native.hot_functions(machine(self)))
        self.assertIsNone(native.hot_functions(mock.Mock(id='probe', root=None)))

    def test_the_listed_names_in_order(self):
        self.assertEqual(native.hot_functions(machine(self, ['probe_render', '_ZN5probe6renderEv'])),
                         ('probe_render', '_ZN5probe6renderEv'))

    def test_anything_else_is_refused(self):
        for raw in ('[]', '{"schema": 1}', '{"schema": 2, "functions": ["a"]}', '{"schema": 1, "functions": []}',
                    '{"schema": 1, "functions": ["a", "a"]}', '{"schema": 1, "functions": ["a b"]}',
                    '{"schema": 1, "functions": [3]}', '{"schema": 1, "functions": ["a"], "rodata": []}'):
            with self.subTest(raw=raw), self.assertRaisesRegex(ValueError, 'hot-functions.json is'):
                native.hot_functions(machine(self, raw=raw))


class Mark(unittest.TestCase):
    def test_only_the_listed_sections_are_renamed(self):
        work = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, work)
        path = work / 'unit.s'
        path.write_text(ASSEMBLY, encoding='utf-8')
        found, functions = native.mark_hot_functions(path, ('probe_render', 'probe_start', 'helper', 'gone'))
        self.assertEqual(found, {'probe_render', 'probe_start'})
        self.assertEqual(functions, {'probe_render', 'probe_start', 'helper.isra.0'})
        self.assertEqual(path.read_text(encoding='utf-8'), ASSEMBLY
                         .replace('.text.probe_render,', '.text.hotlist.probe_render,')
                         .replace('.text.unlikely.probe_start,', '.text.hotlist.probe_start,'))

    def test_a_name_the_compiler_no_longer_gives_stops_the_build(self):
        m = machine(self, ['probe_render', 'helper', 'gone'])
        with self.assertRaisesRegex(ValueError, r'probe: hot-functions.json lists functions .*: helper \(compiled as '
                                                r'helper.isra.0\); gone$'):
            native.check_hot_functions(m, {'probe_render'}, {'probe_render', 'helper.isra.0'})
        native.check_hot_functions(machine(self, ['probe_render']), {'probe_render'}, {'probe_render'})


class Compile(unittest.TestCase):
    def command(self, hot):
        runs = []
        with mock.patch.object(native.subprocess, 'run', side_effect=lambda args, **_k: runs.append(args)), \
                mock.patch.object(native, 'execute'), \
                mock.patch.object(native, 'mark_hot_functions', return_value=(set(), set())) as mark:
            native.compile_cxx('cxx', 'as', 'machines/probe/engine.cpp', Path(tempfile.gettempdir()) / 'probe.o',
                               (), ('-DX=1',), hot)
        return runs[0], mark.called

    def test_without_a_list_the_flags_are_every_build_s(self):
        args, marked = self.command(None)
        self.assertEqual(args[1:len(native.CXX_FLAGS) + 2], [*native.CXX_FLAGS, '-DX=1'])
        self.assertNotIn('-ffunction-sections', args)
        self.assertFalse(marked)

    def test_with_a_list_one_section_per_function(self):
        args, marked = self.command(('probe_render',))
        self.assertEqual(args[1:len(native.CXX_FLAGS) + 3], [*native.CXX_FLAGS, '-ffunction-sections', '-DX=1'])
        self.assertTrue(marked)

    def test_every_compile_of_a_machine_unit_passes_its_list_only_when_hot_code_is_offered(self):
        source = (ROOT / 'tooling/native.py').read_text(encoding='utf-8')
        self.assertIn("split = function_sections(machines, active_services(profile, service_users(machines)))", source)
        self.assertIn("hot = None if m is None or not split else hot_functions(m)", source)
        self.assertIn("compile_cxx(gcc['cxx'], tools['as'], source, obj, includes(m), unit_defines, hot)", source)
        self.assertIn('if split and hot_functions(m) is not None:\n'
                      '            check_hot_functions(m, *hot_found.get(m.id, (set(), set())))', source)

    @unittest.skipUnless(toolchain(), 'No Blackfin compiler (set OPXY_TEST_COMPILER)')
    def test_a_listed_function_gets_its_own_renamed_section(self):
        home = toolchain()
        tools, gcc = native.tool_paths(home / 'bin'), native.compiler_paths(home)
        work = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, work)
        source = work / 'probe.cpp'
        source.write_text('extern "C" int probe_render(int x) { return x * 3 + 1; }\n'
                          'extern "C" int probe_cold(int x) { return x - 7; }\n', encoding='utf-8')

        def sections(obj):
            out = native.execute([tools['objdump'], '-h', obj])
            return [line.split()[1] for line in out.splitlines() if line.split() and line.split()[0].isdigit()]
        plain = native.compile_cxx(gcc['cxx'], tools['as'], str(source), work / 'plain.o')
        found = native.compile_cxx(gcc['cxx'], tools['as'], str(source), work / 'hot.o', hot=('probe_render',))
        self.assertEqual(found[0], {'probe_render'})
        self.assertEqual([s for s in sections(plain) if s.startswith('.text')], ['.text'])
        self.assertEqual([s for s in sections(work / 'hot.o') if s.startswith('.text')],
                         ['.text', '.text.hotlist.probe_render', '.text.probe_cold'])


def offering(machines, plan=True):
    """A machine list as a collection carrying a hot-code plan (or none)."""
    return native.Collection(machines, inputs={hot_code.SERVICE: Path('plan.json')} if plan else {})


class Offered(unittest.TestCase):
    def test_only_a_collection_with_the_capability_and_its_plan(self):
        listed = machine(self, ['probe_render'])
        for machines, services, split in ((offering([listed]), {hot_code.SERVICE}, True),
                                          (offering([]), {hot_code.SERVICE}, True),
                                          (offering([listed], plan=False), {hot_code.SERVICE}, False),
                                          (offering([listed]), set(), False), ([listed], {hot_code.SERVICE}, False)):
            with self.subTest(services=services, plan=bool(native.collection_inputs(machines))):
                self.assertEqual(native.function_sections(machines, services), split)

    def test_the_build_record_says_so_and_a_pack_variant_keeps_it(self):
        from tooling import machine_pack
        from tooling.pipeline import config
        profile = config()
        plain = native.shared_build(profile, [])
        self.assertNotIn('functionSections', plain)
        with mock.patch.object(native, 'function_sections', return_value=True):
            site = native.shared_build(profile, [])
        self.assertIs(site['functionSections'], True)
        none = dict(services=[], defines=[], headers=[])
        adds = [dict(services=[], defines=[], headers=['control_interaction'])]
        self.assertEqual(machine_pack.variant_build(site, dict(none, headers=['control_interaction']), adds),
                         dict(target=dict(services=site['services'], defines=[], headers=['control_interaction'],
                                          functionSections=True)))
        self.assertNotIn('functionSections', machine_pack.variant_build(
            plain, dict(none, headers=['control_interaction']), adds)['target'])


class Transport(unittest.TestCase):
    def test_the_snapshot_transport_splits_only_when_hot_code_is_offered_whatever_the_lists(self):
        listed, plain = machine(self, ['probe_render']), machine(self)
        for machines, services, split in ((offering([plain]), {hot_code.SERVICE}, True),
                                          (offering([plain, listed]), {hot_code.SERVICE}, True),
                                          ([plain, listed], {hot_code.SERVICE}, False),
                                          (offering([plain, listed], plan=False), {hot_code.SERVICE}, False),
                                          (offering([listed]), set(), False), ([], set(), False)):
            source = native.sdk_unit_source(machines, ('-DX=1',), [], services, '0.0.0')
            for step, path in (('telemetry_protocol', native.TEMPLATES + 'telemetry/protocol.cpp'),
                               ('telemetry_native', native.TEMPLATES + 'telemetry_native.cpp')):
                with self.subTest(step=step, split=split):
                    self.assertEqual(source(None, step), ('cxx', path, native.includes(),
                                                          ('-DX=1', '-ffunction-sections') if split else ('-DX=1',)))
            # No other SDK unit changes.
            self.assertEqual(source(None, 'telemetry_registry'),
                             ('cxx', native.TEMPLATES + 'telemetry_registry.cpp', native.includes(), ('-DX=1',)))


class Placement(unittest.TestCase):
    # As tests/test_hot_code.py Placement: the method table names render; render calls helper. start is listed hot
    # (nothing reaches it) and calls _sdk_fn, which is not followed; cold is neither reached nor listed.
    OBJECTS = [
        ('probesynth/engine.o', (
            [('', 0, 0), ('.text._ZN5probe6renderEv', 6, 0x20), ('.text._ZN5probe4coldEv', 6, 0x10),
             ('.text.helper', 6, 0x10), ('.rodata', 2, 16), ('.text.hotlist.probe_start', 6, 0x18)],
            [('', 0, 0, 0), ('_probe_vtable', 0, 1, 4), ('render', 0, 0, 1), ('___mulsf3', 0, 1, 0),
             ('.text.helper', 0, 0, 3), ('_sdk_fn', 0, 1, 0)],
            [(4, 8, 18, 2), (1, 0, 10, 4), (5, 0, 10, 5)])),
        ('sdk/startup.o', ([('', 0, 0), ('.text', 6, 0x40)], [('', 0, 0, 0), ('_sdk_fn', 0, 1, 1)], [])),
    ]
    HOT = [('probesynth/engine.o', '.text._ZN5probe6renderEv'), ('probesynth/engine.o', '.text.helper'),
           ('probesynth/engine.o', '.text.hotlist.probe_start')]

    def test_the_listed_sections_are_placed_with_the_audio_code(self):
        tables = dict(self.OBJECTS)
        m = mock.Mock(prefix='probe', kind='synth', id='probe')
        with mock.patch.object(native, 'object_tables', side_effect=lambda name: tables[name]):
            self.assertEqual(native.audio_sections([(name, name) for name, _t in self.OBJECTS], [m]), self.HOT)

    def test_the_builder_places_the_same_sections(self):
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


@unittest.skipUnless(toolchain(), 'No Blackfin compiler (set OPXY_TEST_COMPILER)')
class Image(unittest.TestCase):
    """sdk.py compile of a machine listing a hot function: a collection without a hot-code plan links the module of the
    same machine without the file, byte for byte, with no CPU extension and with hot_code selected at 0; one with the
    plan compiles the listed function in its own renamed section."""
    HOT = 'probesynth_hot_probe'

    def machine(self, listed):
        root = Path(tempfile.mkdtemp(prefix='hot-functions-'))
        self.addCleanup(shutil.rmtree, root, ignore_errors=True)
        folder = root / 'probesynth'
        shutil.copytree(FIXTURES / 'probesynth', folder)
        with (folder / 'engine.cpp').open('a', encoding='utf-8') as f:
            f.write(f'\nextern "C" int {self.HOT}(int x) {{ return x * 3 + 1; }}\n')
        if listed:
            (folder / native.HOT_FUNCTIONS).write_text(json.dumps({'schema': 1, 'functions': [self.HOT]}),
                                                       encoding='utf-8')
        return folder

    def compile(self, folder, capabilities=None, plan=None):
        from test_hot_code import settings_extension
        root = Path(tempfile.mkdtemp(prefix='hot-functions-out-'))
        self.addCleanup(shutil.rmtree, root, ignore_errors=True)
        data = {'schema': 1, 'machines': [{'path': str(folder)}]}
        if capabilities is not None:
            data['extensions'] = [{'path': str(settings_extension(self, capabilities, {'hot_code': 0}))}]
        if plan is not None:
            (root / 'plan.json').write_text(json.dumps(plan), encoding='utf-8')
            data['hot_code'] = 'plan.json'
        (root / 'collection.json').write_text(json.dumps(data), encoding='utf-8')
        out = root / 'out'
        result = subprocess.run([sys.executable, str(ROOT / 'sdk.py'), 'compile', '--toolchain', str(toolchain() / 'bin'),
                                 '--compiler', str(toolchain()), '--out', str(out), '--profiling', 'off',
                                 '--collection', str(root / 'collection.json')],
                                cwd=ROOT, capture_output=True, text=True, timeout=1800)
        self.assertEqual(result.returncode, 0, result.stdout[-3000:] + result.stderr[-3000:])
        return out

    def test_without_a_plan_the_list_changes_no_byte_and_with_one_it_is_placed(self):
        from test_hot_code import PLAN
        plain, listed = self.machine(False), self.machine(True)
        for capabilities in (None, ['load_governor', 'hot_code']):
            with self.subTest(capabilities=capabilities):
                a, b = self.compile(plain, capabilities), self.compile(listed, capabilities)
                for name in ('module.bin', 'module.elf'):
                    self.assertEqual((b / name).read_bytes(), (a / name).read_bytes(), name)
        offered = self.compile(listed, ['load_governor', 'hot_code'], PLAN)
        objdump = native.tool_paths(toolchain() / 'bin')['objdump']
        headers = ''.join(native.execute([objdump, '-h', o]) for o in offered.rglob('*.o') if 'probesynth' in o.parts)
        self.assertIn(native.HOT_SECTION + self.HOT, headers)


if __name__ == '__main__':
    unittest.main()
