"""ROM float (SDK 1.34, docs/api.md#rom-float): a machine declaring resources.romFloat has its own
single-precision float operations and maths functions served by the chip's boot ROM.

The build renames the references in that machine's objects to the entries of rom_float.s, which
jump to the ROM addresses of the profile's boot_rom record. Other machines' objects and every
build without such a machine are unchanged. The browser preview computes the maths functions
itself (sdk/host/FloatMaths.cpp)."""
import base64
import copy
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import tempfile
from types import SimpleNamespace
import unittest

from tooling import native, preview, rom_float
from tooling.definitions import ROM_FLOAT_SDK, validate_definition
from tooling.firmware import active_services
from tooling.machines import SDK_VERSION, machine_at, read_collection, site_reserved
from tooling.pipeline import ROOT, config
from machine_fixtures import FOLDER, fixture
from test_native_stack import BASE, SYMBOLS, MACHINE, disassembly, image
from test_sample_services import HOST_CXX
from test_service_links import TOOLS, run, symbols
from tooling.language import PORTABLE_STD

HIDDEN = dict(creationflags=subprocess.CREATE_NO_WINDOW) if os.name == 'nt' else {}
HAS_TOOLS = (TOOLS / ('bfin-elf-g++' + ('.exe' if os.name == 'nt' else ''))).is_file()


def copy_fixture(directory, name='probefloat', sdk=None, rom=True, source=None):
    """A fixture machine in `directory`, declaring romFloat as `rom` (False: not at all), its SDK
    and its display source replaced when given."""
    folder = Path(directory) / name
    shutil.copytree(FOLDER / name, folder)
    if sdk is not None:
        record = json.loads((folder / 'machine.json').read_text(encoding='utf-8'))
        record['sdk'] = sdk
        record.pop('identity', None)
        (folder / 'machine.json').write_text(json.dumps(record), encoding='utf-8')
    definition = json.loads((folder / 'definition.json').read_text(encoding='utf-8'))
    if rom is False:
        definition['resources'].pop('romFloat', None)
    else:
        definition['resources']['romFloat'] = int(rom)
    (folder / 'definition.json').write_text(json.dumps(definition), encoding='utf-8')
    if source is not None:
        (folder / 'display.cpp').write_text(source, encoding='utf-8')
    return folder


class Declaration(unittest.TestCase):
    def test_the_fixture_declares_it_with_its_sdk(self):
        m = fixture('probefloat')
        self.assertEqual(m.sdk, ROM_FLOAT_SDK)
        self.assertEqual(m.definition['resources']['romFloat'], 1)
        self.assertGreaterEqual(SDK_VERSION, ROM_FLOAT_SDK)
        for path in (rom_float.SOURCE, 'tooling/rom_float.py', 'sdk/include/opxy/math/RomFloat.hpp',
                     preview.FLOAT_MATHS):
            self.assertIn('SDK 1.34', (ROOT / path).read_text(encoding='utf-8'), path)

    def test_every_kind_may_declare_it_as_0_or_1(self):
        for name, kind in (('probesynth', 'synth'), ('probekit21', 'drum'), ('probefx', 'effect'),
                           ('probesample', 'sample'), ('probepads', 'player')):
            for value in (0, 1):
                definition = copy.deepcopy(fixture(name).definition)
                definition['resources']['romFloat'] = value
                with self.subTest(kind=kind, value=value):
                    validate_definition(definition, kind)
                    self.assertEqual(rom_float.declares(definition), value == 1)
            for bad in (2, -1, True, '1', 1.0):
                definition = copy.deepcopy(fixture(name).definition)
                definition['resources']['romFloat'] = bad
                with self.subTest(kind=kind, value=bad), self.assertRaises(ValueError):
                    validate_definition(definition, kind)

    def test_a_master_processor_may_not(self):
        definition = dict(schema=1, id='probe', name='Probe', parameters=[dict(
            id='sweep', label='filter', default=.5, mapping=dict(kind='linear', minimum=0, maximum=1), display='percent')],
            presets={}, resources=dict(display=dict(stateBytes=4, stateAlignment=4, paths=0, points=0, nodes=1, texts=0,
                                                    palette=1)))
        validate_definition(copy.deepcopy(definition), 'master')
        definition['resources']['romFloat'] = 1
        with self.assertRaises(ValueError):
            validate_definition(definition, 'master')

    def test_a_machine_declaring_an_older_sdk_is_refused(self):
        older = '%d.%d' % (ROM_FLOAT_SDK[0], ROM_FLOAT_SDK[1] - 1)
        with tempfile.TemporaryDirectory() as directory:
            with self.assertRaisesRegex(ValueError, 'romFloat'):
                machine_at(copy_fixture(directory, sdk=older))
        with tempfile.TemporaryDirectory() as directory:  # even as 0: the key itself
            with self.assertRaisesRegex(ValueError, 'romFloat'):
                machine_at(copy_fixture(directory, 'probesynth', sdk=older, rom=0))

    def test_any_kind_uses_the_service_and_0_is_not_declaring_it(self):
        with tempfile.TemporaryDirectory() as directory:
            m = machine_at(copy_fixture(directory, 'probefx', sdk='1.34'))
            self.assertEqual(m.kind, 'effect')
            self.assertIn('romFloat', native.service_users([m]))
        with tempfile.TemporaryDirectory() as directory:
            m = machine_at(copy_fixture(directory, rom=0))
            self.assertNotIn('romFloat', native.service_users([m]))


class Profile(unittest.TestCase):
    def test_the_record_covers_every_routine_inside_the_rom(self):
        profile = config()
        rom_float.check_profile(profile)
        record = profile['boot_rom']
        self.assertEqual(tuple(record['routines']), rom_float.ROUTINES)
        self.assertEqual(record['revisions'], ['1.0', '1.1'])
        self.assertEqual(active_services(profile, ['synth', 'romFloat']), {'rom_float'})
        self.assertEqual(active_services(profile, ['synth']), set())
        definitions = rom_float.definitions(profile)
        self.assertEqual(set(definitions), {rom_float.address_symbol(name) for name in rom_float.ROUTINES})
        # The vendor's map names the add at 0x040218e2 and the subtract two bytes before it.
        self.assertEqual(definitions['opxy_boot_rom_addsf3'] - definitions['opxy_boot_rom_subsf3'], 2)

    def test_a_changed_record_is_refused(self):
        def changed(edit):
            profile = copy.deepcopy(config())
            edit(profile['boot_rom']['routines'], profile)
            with self.assertRaises(ValueError):
                rom_float.check_profile(profile)
        changed(lambda r, p: r.pop('sinf'))
        changed(lambda r, p: r['sinf'].update(address='0x0401cfb9'))   # odd
        changed(lambda r, p: r['sinf'].update(address='0x08000000'))   # not the ROM
        changed(lambda r, p: r['sinf'].update(address=r['logf']['address']))
        changed(lambda r, p: r['sinf'].update(stack_bytes=-4))
        changed(lambda r, p: r['sinf'].update(stack_bytes=6))
        changed(lambda r, p: r['sinf'].update(address='401cfb8'))      # no 0x
        changed(lambda r, p: p['boot_rom'].update(revisions='1.0'))
        changed(lambda r, p: p['services'].update(rom_float=['synth']))

        def reorder(routines, _profile):
            items = list(routines.items())
            routines.clear()
            routines.update(reversed(items))
        changed(reorder)

    def test_the_unit_has_one_entry_per_routine_jumping_to_its_address_symbol(self):
        source = (ROOT / rom_float.SOURCE).read_text(encoding='utf-8')
        entries = re.findall(r'^ROM_ENTRY (\w+)$', source, re.M)
        self.assertEqual(entries, [rom_float.stem(name) for name in rom_float.ROUTINES])
        self.assertIn('P1.L = opxy_boot_rom_\\name;', source)
        self.assertIn('P1.H = opxy_boot_rom_\\name;', source)
        self.assertIn('JUMP (P1);', source)
        self.assertEqual(native.UNIT_SERVICES[rom_float.UNIT], rom_float.SERVICE)
        self.assertIn(rom_float.UNIT, native.SDK_UNITS)


class Plan(unittest.TestCase):
    def test_only_a_build_with_a_declaring_machine_links_the_unit_and_the_addresses(self):
        for names, expected in ((('probesynth',), False), (('probefloat',), True), (('probesynth', 'probefloat'), True)):
            with self.subTest(names=names):
                profile, machines, definitions = native.configuration(read_collection(None, [FOLDER / n for n in names]))
                steps = [step for _name, owner, step in native.plan(machines, profile) if owner is None]
                self.assertEqual(rom_float.UNIT in steps, expected)
                self.assertEqual(any(k.startswith('opxy_boot_rom_') for k in definitions), expected)
                self.assertEqual('rom_float' in active_services(profile, native.service_users(machines)), expected)

    def test_without_it_nothing_differs(self):
        # Zero cost: a collection without the key plans, defines and selects exactly what it
        # would without ROM float at all.
        profile, machines, definitions = native.configuration(
            read_collection(None, [FOLDER / n for n in ('probesynth', 'probesources', 'probefx', 'probesample')]))
        units = native.plan(machines, profile)
        self.assertNotIn(rom_float.UNIT, [step for _n, _o, step in units])
        self.assertFalse(set(definitions) & set(rom_float.definitions(profile)))
        self.assertNotIn('romFloat', native.service_users(machines))
        self.assertEqual(preview.float_maths(machines[0].definition), ())
        self.assertEqual(preview.float_maths(fixture('probefloat').definition), (ROOT / preview.FLOAT_MATHS,))

    def test_no_sdk_header_can_shadow_a_machines_math_h(self):
        # The declarations live in opxy/rom_float.hpp, which only a declaring machine includes:
        # no include folder of any build gains a <math.h>.
        self.assertEqual([p for p in (ROOT / 'sdk').rglob('math.h')], [])

    def test_a_link_missing_a_maths_function_names_the_key(self):
        output = ("display.o: in function `probesynth_display':\n(.text+0x2a): relocation truncated to fit: "
                  "R_BFIN_PCREL24 against undefined symbol `_sinf'\n")
        with self.assertRaisesRegex(ValueError, r'sinf: only a machine declaring "romFloat": 1'):
            rom_float.require_declared(output)
        with self.assertRaisesRegex(ValueError, r'logf, log10f: only a machine declaring'):
            rom_float.require_declared("undefined reference to `_log10f'\nundefined reference to `_logf'")
        rom_float.require_declared("undefined reference to `_memcpy'")  # anything else: ld's message stands


class AudioStack(unittest.TestCase):
    def test_an_entry_counts_its_routines_stack_and_reaches_nothing_else(self):
        # render calls a ROM entry, whose indirect jump would otherwise reach every function
        # whose address the module stores.
        text = disassembly([('render', ['LINK 0x10;', f'CALL 0x{BASE + 0x108:x} <opxy_rom_sinf>;', 'UNLINK;', 'RTS;']),
                            ('opxy_rom_sinf', ['P1.L = 0xcfb8;', 'P1.H = 0x401;', 'JUMP (P1);'])])
        module = image(BASE + 0x100)
        self.assertEqual(native.audio_stack_bounds(text, module, BASE, SYMBOLS, MACHINE, rom={BASE + 0x108: 40}),
                         {'m': 0x18 + 40})

    def test_a_files_stack_bound_counts_the_routine_behind_a_bases_entry(self):
        # The entry is the base's, below the file's part (loaded.link_file).
        entry = BASE - 0x700
        text = disassembly([('render', ['LINK 0x10;', f'CALL 0x{entry:x} <opxy_rom_sinf>;', 'UNLINK;', 'RTS;'])])
        module = image(BASE + 0x100)
        self.assertEqual(native.audio_stack_bounds(text, module, BASE, SYMBOLS, MACHINE, rom={entry: 40}), {'m': 0x18 + 40})
        self.assertEqual(native.audio_stack_bounds(text, module, BASE, SYMBOLS, MACHINE), {'m': 0x18})


@unittest.skipUnless(HOST_CXX, 'No host C++11 compiler')
class PreviewMaths(unittest.TestCase):
    def test_the_previews_functions_give_the_expected_results(self):
        """FloatMaths.cpp built for the host (the preview builds it for wasm): exact square
        roots, the others' values at known points and the special cases."""
        probe = r'''
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#define sqrtf preview_sqrtf
#define sinf preview_sinf
#define logf preview_logf
#define log10f preview_log10f
#include "%s"
static uint32_t b(float x) { uint32_t u; memcpy(&u, &x, 4); return u; }
static float f(uint32_t u) { float x; memcpy(&x, &u, 4); return x; }
int main() {
    printf("%%08x %%08x %%08x %%08x %%08x\n", b(sqrtf(2.0f)), b(sqrtf(-1.0f)) & 0x7fc00000u, b(sqrtf(f(1))), b(sqrtf(-0.0f)), b(sqrtf(f(0x7f800000))));
    printf("%%08x %%08x %%08x %%08x %%08x %%08x\n", b(sinf(1.0f)), b(sinf(-0.0f)), b(sinf(f(1))), b(sinf(1e30f)), b(sinf(f(0x7f800000))) & 0x7fc00000u, b(sinf(3.14159274f)));
    printf("%%08x %%08x %%08x %%08x %%08x\n", b(logf(2.0f)), b(logf(1.0f)), b(logf(0.0f)), b(logf(-1.0f)) & 0x7fc00000u, b(logf(f(1))));
    printf("%%08x %%08x %%08x %%08x\n", b(log10f(1000.0f)), b(log10f(1e-30f)), b(log10f(0.5f)), b(log10f(f(0x7f800000))));
    return 0;
}
''' % (ROOT / preview.FLOAT_MATHS).as_posix()
        with tempfile.TemporaryDirectory(prefix='float-maths-') as folder:
            source, binary = Path(folder) / 'probe.cpp', Path(folder) / ('probe.exe' if os.name == 'nt' else 'probe')
            source.write_text(probe, encoding='utf-8')
            built = subprocess.run([HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror', str(source), '-o', str(binary)],
                                   capture_output=True, text=True, timeout=120, **HIDDEN)
            self.assertEqual(built.returncode, 0, built.stderr)
            lines = subprocess.run([str(binary)], capture_output=True, text=True, timeout=60, **HIDDEN).stdout.split('\n')
        # Expected binary32 values: exact for sqrt, correctly rounded at these points for the others.
        self.assertEqual(lines[0].split(), ['3fb504f3', '7fc00000', '1a3504f3', '80000000', '7f800000'])
        self.assertEqual(lines[1].split(), ['3f576aa4', '80000000', '00000001', 'bf4a89b0', '7fc00000', 'b3bbbd2e'])
        self.assertEqual(lines[2].split(), ['3f317218', '00000000', 'ff800000', '7fc00000', 'c2ce8ed0'])
        self.assertEqual(lines[3].split(), ['40400000', 'c1f00000', 'be9a209b', '7f800000'])

    def test_a_host_test_compares_within_the_stated_bounds(self):
        """opxy/rom_float.hpp on the host, as a declaring machine's host test includes it: the
        host's <math.h>, the ROM functions' simulator-measured bounds as the docs state them,
        and ulps_apart's distances across zero, signs and the exponent boundary."""
        probe = r'''
#include <opxy/rom_float.hpp>
#include <stdio.h>
int main() {
    using namespace opxy::rom_float;
    printf("%u %u %u %u\n", sqrtf_ulps, sinf_ulps, logf_ulps, log10f_ulps);
    printf("%u %u %u %u %u\n", ulps_apart(1.0f, 1.0f), ulps_apart(0.0f, -0.0f), ulps_apart(1.0f, 1.00000012f),
           ulps_apart(-1.00000012f, -1.0f), ulps_apart(1.99999988f, 2.0f));
    printf("%u %u\n", ulps_apart(1.4e-45f, -1.4e-45f), ulps_apart(sinf(1.0f), 0.84147098f) <= sinf_ulps + 1);
    return 0;
}
'''
        with tempfile.TemporaryDirectory(prefix='rom-float-host-') as folder:
            source, binary = Path(folder) / 'probe.cpp', Path(folder) / ('probe.exe' if os.name == 'nt' else 'probe')
            source.write_text(probe, encoding='utf-8')
            built = subprocess.run([HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror', '-I' + str(ROOT / 'sdk/include'),
                                    str(source), '-o', str(binary)], capture_output=True, text=True, timeout=120, **HIDDEN)
            self.assertEqual(built.returncode, 0, built.stderr)
            lines = subprocess.run([str(binary)], capture_output=True, text=True, timeout=60, **HIDDEN).stdout.split('\n')
        self.assertEqual(lines[0].split(), ['1', '2', '2', '3'])
        self.assertEqual(lines[1].split(), ['0', '0', '1', '1', '1'])
        self.assertEqual(lines[2].split(), ['2', '1'])
        # The bounds in the header are the ones the docs' table states.
        docs = (ROOT / 'docs/api.md').read_text(encoding='utf-8')
        self.assertIn('| `sqrtf` | Within 1 unit in the last place', docs)
        self.assertIn('| `sinf` | Within 2 units', docs)
        self.assertIn('Within 2 (`logf`) and 3 (`log10f`) units', docs)


@unittest.skipUnless(HAS_TOOLS, 'No Blackfin toolchain in local/toolchain (python sdk.py toolchain fetch, or set OPXY_TEST_COMPILER)')
class Links(unittest.TestCase):
    def compile(self, folder, *machines):
        out = Path(folder) / 'module'
        result = run([sys.executable, ROOT / 'sdk.py', 'compile', *(a for m in machines for a in ('--machine', m)),
                      '--toolchain', TOOLS, '--compiler', TOOLS.parent, '--out', out])
        return out, result

    def test_the_declaring_machine_alone_calls_the_entries(self):
        """A real build of probesynth beside probefloat: probefloat's objects call the ROM entries
        and nothing of libgcc's float or a maths library, probesynth's objects are the bytes a
        build without probefloat makes, and the entries jump to the profile's addresses. The
        browser linker (builder/core.mjs linkKit) links each selection, and the unit only with
        probefloat."""
        from tooling import browser_kit
        from tooling.machines import FIXED_NUMBERS
        with tempfile.TemporaryDirectory(prefix='links-rom-float-') as folder:
            both, result = self.compile(Path(folder) / 'both', FOLDER / 'probesynth', FOLDER / 'probefloat')
            self.assertEqual(result.returncode, 0, result.stdout[-4000:] + result.stderr[-4000:])
            alone, result = self.compile(Path(folder) / 'alone', FOLDER / 'probesynth')
            self.assertEqual(result.returncode, 0, result.stdout[-4000:] + result.stderr[-4000:])
            report = json.loads((both / 'compile-report.json').read_text(encoding='utf-8'))
            self.assertIn('rom_float', report['services'])
            self.assertNotIn('runtime', report)  # no libgcc member: only probefloat uses float
            imports = set()
            for obj in (both / 'probefloat').glob('*.o'):
                imports |= symbols(obj)[1]
            self.assertTrue({rom_float.entry(n) for n in ('__mulsf3', '__floatsisf', 'sinf', 'logf', 'log10f',
                                                          'sqrtf')} <= imports, imports)
            self.assertFalse({'_' + n for n in rom_float.ROUTINES} & imports)
            for obj in sorted((alone / 'probesynth').glob('*.o')):
                with self.subTest(obj=obj.name):
                    self.assertEqual(obj.read_bytes(), (both / 'probesynth' / obj.name).read_bytes())
            self.assertNotIn('rom_float', json.loads((alone / 'compile-report.json').read_text(encoding='utf-8'))['services'])
            self.assertFalse((alone / 'sdk/rom_float.o').exists())
            listing = (both / 'disassembly.txt').read_text(encoding='utf-8')
            for name, routine in config()['boot_rom']['routines'].items():
                address = int(routine['address'], 16)
                with self.subTest(name=name):
                    body = re.search(r'<%s>:\n(.*\n.*\n.*\n)' % re.escape(rom_float.entry(name)), listing).group(1)
                    self.assertIn('P1.L = 0x%x;' % (address & 0xffff), body)
                    self.assertIn('P1.H = 0x%x;' % (address >> 16), body)
                    self.assertIn('JUMP (P1);', body)
            # The browser linker over the same objects.
            profile, machines, definitions = native.configuration(
                read_collection(None, [FOLDER / 'probesynth', FOLDER / 'probefloat']))
            owners, services = native.object_owners(machines, profile), native.object_services(machines, profile)
            objects = [dict(name=name, owner=owner, service=services.get(name),
                            bytes=base64.b64encode((both / name).read_bytes()).decode('ascii'))
                       for name, owner in owners.items()]
            entries = [browser_kit.machine_entry(m, profile, {}, Path(folder), 'clang++') for m in machines]
            self.assertEqual(entries[1].get('features'), ['romFloat'])
            # Each entry built the machine's browser preview (wasm), probefloat's with FloatMaths.cpp.
            self.assertTrue(list(Path(folder).rglob('preview-probefloat')))
            # The fallbacks and reserved numbers the export writes (browser_kit.write): a site that declares
            # kit_controls (site_features) builds the shared drum units calling the kit controls in every build,
            # and its reserved numbers (site_reserved) number the native build's machines.
            fallbacks = native.service_fallbacks(native.active_services(profile, native.service_users(machines)),
                                                 native.master_shared(machines))
            kit = dict(version='0.0.0', profile=profile, fixed=FIXED_NUMBERS, machines=entries, serviceFallbacks=fallbacks,
                       **({'reserved': site_reserved()} if site_reserved() else {}),
                       definitions={key: value for key, value in definitions.items()
                                    if key in native.DEFINITIONS or key in rom_float.definitions(profile)})
            script = """
import {linkKit, readObject} from %s;
let input = '';
for await (const chunk of process.stdin) input += chunk;
const {kit, objects, selections} = JSON.parse(input);
kit.objects = objects.map(({bytes, service, ...o}) =>
  ({...readObject(Buffer.from(bytes, 'base64')), ...o, ...(service ? {service} : {})}));
process.stdout.write(JSON.stringify(selections.map(selection => {
  const linked = linkKit(kit, selection);
  return {objects: linked.objects.map(o => o.name), services: [...linked.services],
          sin: linked.globals.get('opxy_rom_sinf') ?? null, module: Buffer.from(linked.module).toString('base64')};
})));
""" % json.dumps((ROOT / 'builder/core.mjs').as_uri())
            def link(kit, selections):
                result = subprocess.run(['node', '--input-type=module', '-e', script], capture_output=True, text=True,
                                        encoding='utf-8', cwd=ROOT, timeout=120,
                                        input=json.dumps(dict(kit=kit, objects=objects, selections=selections)))
                self.assertEqual(result.returncode, 0, result.stderr[-4000:])
                return json.loads(result.stdout)
            selections = [['probesynth'], ['probefloat'], ['probesynth', 'probefloat']]
            native_module = (both / 'module.bin').read_bytes()
            # A kit without the ROM addresses links the same module for the selection without the key.
            plain = dict(kit, definitions={k: v for k, v in kit['definitions'].items()
                                           if k not in rom_float.definitions(profile)})
            without, = link(plain, [['probesynth']])
            for selection, linked in zip(selections, link(kit, selections)):
                with self.subTest(selection=selection):
                    expected = 'probefloat' in selection
                    self.assertEqual('sdk/rom_float.o' in linked['objects'], expected)
                    self.assertEqual('rom_float' in linked['services'], expected)
                    self.assertEqual(linked['sin'] is not None, expected)
                    if len(selection) == 2:  # the browser reproduces the native module
                        self.assertEqual(base64.b64decode(linked['module']), native_module)
                    if selection == ['probesynth']:
                        self.assertEqual(linked['module'], without['module'])

    def test_a_machine_without_the_key_keeps_libgcc_beside_one_with_it(self):
        """probesynth, its screen given a float multiply, beside probefloat: the build links libgcc's
        multiply for probesynth alone, and probefloat's objects still call only the entries."""
        with tempfile.TemporaryDirectory(prefix='links-rom-float-mixed-') as folder:
            machine = Path(folder) / 'probesynth'
            shutil.copytree(FOLDER / 'probesynth', machine)
            display = (machine / 'display.cpp').read_text(encoding='utf-8')
            old = 'const opxy::i32 motion = input.reduced_motion ? 0'
            self.assertIn(old, display)
            (machine / 'display.cpp').write_text(display.replace(old, 'const opxy::i32 scaled = static_cast<opxy::i32>(\n'
                '        static_cast<float>(input.parameters[3] >> 26) * 0.75f);\n    ' + old.replace('? 0', '? scaled')),
                encoding='utf-8')
            out, result = self.compile(Path(folder) / 'out', machine, FOLDER / 'probefloat')
            self.assertEqual(result.returncode, 0, result.stdout[-4000:] + result.stderr[-4000:])
            report = json.dumps(json.loads((out / 'compile-report.json').read_text(encoding='utf-8')).get('runtime'))
            self.assertIn('_mul_sf.o', report)  # libgcc's multiply
            imports = set()
            for obj in (out / 'probefloat').glob('*.o'):
                imports |= symbols(obj)[1]
            self.assertFalse({'_' + n for n in rom_float.ROUTINES} & imports)
            mixed = set()
            for obj in (out / 'probesynth').glob('*.o'):
                mixed |= symbols(obj)[1]
            self.assertIn('___mulsf3', mixed)

    def test_declaring_0_builds_the_same_objects_as_no_key(self):
        """probesynth at SDK 1.34 with "romFloat": 0 and without the key: the same objects."""
        with tempfile.TemporaryDirectory(prefix='links-rom-float-0-') as folder:
            built = {}
            for key in (None, 0):
                machine = Path(folder) / ('key%s' % key) / 'probesynth'
                shutil.copytree(FOLDER / 'probesynth', machine)
                meta = json.loads((machine / 'machine.json').read_text(encoding='utf-8'))
                meta['sdk'] = '%d.%d' % ROM_FLOAT_SDK
                meta.pop('identity', None)
                (machine / 'machine.json').write_text(json.dumps(meta, indent=2), encoding='utf-8')
                if key is not None:
                    definition = json.loads((machine / 'definition.json').read_text(encoding='utf-8'))
                    definition['resources']['romFloat'] = key
                    (machine / 'definition.json').write_text(json.dumps(definition, indent=2), encoding='utf-8')
                out, result = self.compile(machine.parent, machine)
                self.assertEqual(result.returncode, 0, result.stdout[-4000:] + result.stderr[-4000:])
                built[key] = out
            names = sorted(o.relative_to(built[None]) for o in built[None].rglob('*.o'))
            self.assertTrue(names)
            self.assertEqual(names, sorted(o.relative_to(built[0]) for o in built[0].rglob('*.o')))
            for name in names:
                with self.subTest(obj=str(name)):
                    self.assertEqual((built[None] / name).read_bytes(), (built[0] / name).read_bytes())
            self.assertEqual((built[None] / 'module.bin').read_bytes(), (built[0] / 'module.bin').read_bytes())

    def test_a_native_routine_of_a_declaring_machine_has_no_maths_functions(self):
        with tempfile.TemporaryDirectory(prefix='links-rom-float-native-') as folder:
            machine = Path(folder) / 'probefloat'
            shutil.copytree(FOLDER / 'probefloat', machine)
            (machine / 'native').mkdir()
            (machine / 'native/tap.s').write_text(
                '.section .text\n.align 4\n.global _probefloat_native_tap\n.type _probefloat_native_tap, STT_FUNC\n'
                '_probefloat_native_tap:\n    [--SP] = RETS;\n    SP += -12;\n    CALL _sinf;\n    SP += 12;\n'
                '    RETS = [SP++];\n    RTS;\n.size _probefloat_native_tap, .-_probefloat_native_tap\n', encoding='ascii')
            (machine / 'native/tap.json').write_text(json.dumps(
                dict(symbol='probefloat_native_tap', stackBytes=16, range='any')), encoding='utf-8')
            _out, result = self.compile(Path(folder) / 'out', machine)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn('these, from its C++', result.stdout + result.stderr)
            self.assertIn('native routines and extensions cannot', result.stdout + result.stderr)

    def test_a_machine_calling_a_maths_function_without_the_key_is_told_so(self):
        with tempfile.TemporaryDirectory(prefix='rom-float-undeclared-') as folder:
            machine = copy_fixture(folder, rom=False)
            _out, result = self.compile(Path(folder) / 'out', machine)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn('only a machine declaring "romFloat": 1', result.stdout + result.stderr)

    def test_a_machine_defining_a_routine_itself_is_refused(self):
        source = (FOLDER / 'probefloat/display.cpp').read_text(encoding='utf-8')
        with tempfile.TemporaryDirectory(prefix='rom-float-own-') as folder:
            machine = copy_fixture(folder, source='extern "C" float sqrtf(float x) { return x; }\n' + source)
            _out, result = self.compile(Path(folder) / 'out', machine)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn('defines sqrtf itself', result.stdout + result.stderr)

    def test_renaming_changes_only_the_undefined_references(self):
        """An object calling three routines and defining a function: after renaming, its sections'
        bytes and relocations are the same, its three imports name the entries, and it links
        with the unit at the profile's addresses."""
        from tooling.formats import elf_sections
        suffix = '.exe' if os.name == 'nt' else ''
        source = (".text\n.align 2\n.global _caller\n_caller:\n LINK 12;\n CALL ___addsf3;\n CALL _sinf;\n"
                  " CALL ___fixsfsi;\n UNLINK;\n RTS;\n.data\n.align 4\n_table: .long ___addsf3\n")
        with tempfile.TemporaryDirectory(prefix='rom-float-rename-') as folder:
            folder = Path(folder)
            (folder / 'caller.s').write_text(source, encoding='ascii')
            assembled = run([TOOLS / ('bfin-elf-as' + suffix), '-mcpu=bf707', '-o', folder / 'caller.o', folder / 'caller.s'])
            self.assertEqual(assembled.returncode, 0, assembled.stderr)
            before = (folder / 'caller.o').read_bytes()
            after = rom_float.rename_imports(before)
            self.assertEqual(rom_float.rename_imports(after), after)
            old = elf_sections(before)
            (_t, table), = [(at, h) for at, h in old if h[1] == 2]
            names_at, names = old[table[6]]
            # The original bytes stay, but for the symbol string table's header offset and size and
            # the symbols' name words; after them comes the string table, its old bytes first.
            restored = bytearray(after[:len(before)])
            restored[names_at + 16:names_at + 24] = before[names_at + 16:names_at + 24]
            for at in range(table[4], table[4] + table[5], 16):
                restored[at:at + 4] = before[at:at + 4]
            self.assertEqual(bytes(restored), before)
            moved = elf_sections(after)[table[6]][1]
            self.assertEqual((moved[4], after[moved[4]:moved[4] + names[5]]), (len(before), before[names[4]:names[4] + names[5]]))
            self.assertEqual(moved[4] + moved[5], len(after))
            (folder / 'renamed.o').write_bytes(after)
            defined, undefined = symbols(folder / 'renamed.o')
            self.assertEqual(undefined, {'opxy_rom_addsf3', 'opxy_rom_sinf', 'opxy_rom_fixsfsi'})
            self.assertIn('_caller', defined)
            assembled = run([TOOLS / ('bfin-elf-as' + suffix), '-mcpu=bf707', '-o', folder / 'unit.o', ROOT / rom_float.SOURCE])
            self.assertEqual(assembled.returncode, 0, assembled.stderr)
            definitions = rom_float.definitions(config())
            linked = run([TOOLS / ('bfin-elf-ld' + suffix), '-Ttext=0x8d2d0380', '-e', '_caller', '-o', folder / 'linked.elf',
                          *(f'--defsym={k}={v:#x}' for k, v in definitions.items()), folder / 'renamed.o', folder / 'unit.o'])
            self.assertEqual(linked.returncode, 0, linked.stdout + linked.stderr)
            listing = run([TOOLS / ('bfin-elf-objdump' + suffix), '-d', folder / 'linked.elf']).stdout
            self.assertRegex(listing, r'CALL 0x[0-9a-f]+ <opxy_rom_sinf>')
            self.assertIn('P1=0x%x <opxy_boot_rom_sinf>' % definitions['opxy_boot_rom_sinf'], listing)
        with self.assertRaisesRegex(ValueError, 'defines sinf itself'):
            with tempfile.TemporaryDirectory(prefix='rom-float-own-') as folder:
                folder = Path(folder)
                (folder / 'own.s').write_text('.text\n.global _sinf\n_sinf:\n RTS;\n', encoding='ascii')
                run([TOOLS / ('bfin-elf-as' + suffix), '-mcpu=bf707', '-o', folder / 'own.o', folder / 'own.s'])
                rom_float.rename_imports((folder / 'own.o').read_bytes())


if __name__ == '__main__':
    unittest.main()
