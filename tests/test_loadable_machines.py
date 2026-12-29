"""Packages of whole machines (tooling/loadable/, loadable.cpp.in): a machine's part whose entry is its
MachineRecord, the numbers the device gives it, its rows in the shared tables and its entry in stock's lists."""
import dataclasses
import json
import re
import shutil
import struct
import subprocess
import tempfile
from pathlib import Path
from types import SimpleNamespace
import unittest
from unittest import mock
import zlib

from machine_fixtures import FOLDER, fixture
from tooling import adapters, extensions, native, platform_files, rom_float
from tooling.formats import elf_sections
from tooling.language import PORTABLE_STD
from tooling.loadable import budgets, container, eligible, packing, part_link, reference_loader, verifier, xymod
from tooling.machines import machine_at
from tooling.pipeline import resolve_toolchain
import loadable_source
from test_divide import blackfin_compiler
from test_extensions import Folder
from test_loadable import EXPORTS, HOST_CXX, LinkedPart

KERNEL_USER = """
void kernel_user(opxy::i32* output, const opxy::u32* positions, opxy::u32 count, const opxy::SampleTaps& taps) {
    opxy::sample_interpolate(output, positions, count, taps);
}
"""
FX, FX_PAGE, STOCK_PAGE = 'echo_fx_id', 'echo_fx_page_id', 21
KIND = 3
# Its record (kind, then the 25 words after it) in .data, after code that reads its number and its page.
SOURCE = f'''.text
_code:
    R0.L = {FX};
    R0.H = {FX};
    R1.L = {FX_PAGE};
    R1.H = {FX_PAGE};
    CALL _memset;
    RTS;
.data
.global _entry
_entry:
    .long {KIND}, _code
    .space {reference_loader.MACHINE_RECORD_BYTES - 16}
    .long {FX} + 2, {FX_PAGE}
'''
AT, END = 0x8d110000, 0x8d200000


def linked(page=xymod.GIVEN_PAGE):
    return LinkedPart.link(SOURCE, numbers={FX: xymod.GIVEN_NUMBER, FX_PAGE: page})


def package(part, drop=(), extra=(), own_page=False, **fields):
    sections = [(b'MACH', container.encode_part(part)), (b'CONT', container.encode_cont({}))]
    head = container.manifest('echo', 'Echo', 'effect', licence='MIT', own_page=own_page, **fields)
    return container.pack(head, [s for s in sections if s[0] not in drop] + list(extra))


def refused(data, end=END):
    try:
        reference_loader.place_machine(data, AT, end, EXPORTS, 'echo', (11, 251))
    except xymod.Refused as error:
        return error.reason
    return 0


class GivenNumbers(unittest.TestCase):
    """A part is linked without the number and page its slot gets: each use of one is a fix-up."""

    @unittest.skipUnless(blackfin_compiler(), 'No Blackfin compiler in local/toolchain (set OPXY_TEST_COMPILER)')
    def test_each_use_of_a_number_is_a_fix_up(self):
        part = linked()
        given = sorted((kind, index, addend) for _at, kind, base, index, addend in part['fixups'] if base == xymod.BASE_NUMBER)
        self.assertEqual(given, sorted([(xymod.LOW, 0, 0), (xymod.HIGH, 0, 0), (xymod.LOW, 1, 0), (xymod.HIGH, 1, 0),
                                        (xymod.WORD, 0, 2), (xymod.WORD, 1, 0)]))

    @unittest.skipUnless(blackfin_compiler(), 'No Blackfin compiler in local/toolchain (set OPXY_TEST_COMPILER)')
    def test_one_file_takes_the_numbers_of_each_device(self):
        data = container.encode_part(linked())
        for number, page in ((11, 251), (62, 186)):
            image = reference_loader.place_part(data, AT, END, EXPORTS, [], 1, (number, page))['image']
            self.assertEqual(struct.unpack_from('<2I', image, len(image) - 8), (number + 2, page))

    @unittest.skipUnless(blackfin_compiler(), 'No Blackfin compiler in local/toolchain (set OPXY_TEST_COMPILER)')
    def test_a_stock_page_is_a_constant(self):
        part = linked(page=(STOCK_PAGE,))
        self.assertNotIn(xymod.GIVEN_PAGE, [index for _at, _kind, base, index, _a in part['fixups'] if base == xymod.BASE_NUMBER])
        self.assertEqual(struct.unpack_from('<I', part['image'], len(part['image']) - 4), (STOCK_PAGE,))

    @unittest.skipUnless(blackfin_compiler(), 'No Blackfin compiler in local/toolchain (set OPXY_TEST_COMPILER)')
    def test_a_part_that_uses_a_number_it_is_not_given_is_refused(self):
        with self.assertRaises(xymod.Refused) as caught:
            reference_loader.place_part(container.encode_part(linked()), AT, END, EXPORTS, [], 1)
        self.assertEqual(caught.exception.reason, 14)

    def test_the_symbols_of_each_kind(self):
        m = lambda kind, display='stock': SimpleNamespace(prefix='x', kind=kind, display=display, sample_page=7)
        number, page = xymod.GIVEN_NUMBER, xymod.GIVEN_PAGE
        for made, symbols in ((m('effect'), {'x_fx_id': number, 'x_fx_page_id': (STOCK_PAGE,)}),
                              (m('effect', 'own'), {'x_fx_id': number, 'x_fx_page_id': page}),
                              (m('drum', 'own'), {'x_engine_id': number, 'x_page_id': page}),
                              (m('sample'), {'x_engine_id': number, 'x_page_id': (7,)}),
                              (m('sample', 'own'), {'x_engine_id': number, 'x_page_id': (7,), 'x_screen_page_id': page}),
                              (m('player', 'own'), {'x_player_id': number, 'x_page_id': page})):
            self.assertEqual(eligible.machine_numbers(made, STOCK_PAGE), symbols)


class LoaderBaseServices(unittest.TestCase):
    """What every loader base links, whichever machines it names (LOADER_BASE_USERS)."""

    def test_the_builder_links_the_same_services(self):
        text = (xymod.ROOT / 'builder/core.mjs').read_text(encoding='utf-8')
        listed = text.split('export const LOADER_BASE_USERS = [')[1].split('];')[0]
        self.assertEqual(tuple(re.findall(r"'(\w+)'", listed)), native.LOADER_BASE_USERS)

    def test_a_build_without_the_project_service_links_the_loaders_calls_into_it(self):
        # A build that loads a synth alone links the loader but no player's project service: each project-service entry
        # the loader calls falls back to kit_absent (a link once failed on one).
        loader = ''.join((xymod.ROOT / 'sdk/platform/opxy-1.2.1/loadable' / name).read_text(encoding='utf-8')
                         for name in ('LoadStandIns.hpp', 'LoadRooms.hpp'))
        project = (xymod.ROOT / 'sdk/platform/opxy-1.2.1/player/lifecycle/PlayerProject.cpp').read_text(encoding='utf-8')
        defined = set(re.findall(r'^(?:void|u32|opxy::u32|const opxy::u8\*) (sdk_player_\w+)\(', project, re.M))
        called = {name for name in defined if re.search(r'\b%s\(' % name, loader)}
        self.assertEqual(called, {'sdk_player_project_forget', 'sdk_player_state_track', 'sdk_player_project_spilled'})
        services = set(native.active_services(native.config(), ['synth', 'loadable']))
        self.assertNotIn('player_project', services)
        fallbacks = native.service_fallbacks(services)
        self.assertLessEqual({name: 'kit_absent' for name in called}.items(), fallbacks['player_project'].items())

    def test_they_cover_what_a_machine_of_each_kind_declares(self):
        # Every option of a kit, a sample engine, an effect with its own audio on screen, a player and a whole synth.
        machines = list(map(fixture, ('probekit16', 'probekit21', 'probekit25', 'probekittone', 'probesample',
                                      'probemeter', 'probepads', 'probeplayer', 'probestagemeter')))
        profile = native.config()
        linked = set(native.active_services(profile, native.LOADER_BASE_USERS))
        for m in machines:
            self.assertLessEqual(set(native.active_services(profile, native.service_users([m]))), linked, m.id)
        # The rest behind the exports: only a player that is refused a package needs it (eligible.PLAYER_REFUSED).
        behind = {service for name, service in xymod.EXPORTS['services'].items() if name != 'comment'}
        self.assertEqual(behind - linked, {'player_global'})
        options = ('padMix', 'trackEnvelope', 'lifecycle', 'projectState')
        self.assertLessEqual(set(native.active_services(profile, options)), linked)
        # The shared drum editor turns across models for a kit loaded later, as for one built in.
        base = native.Collection(inputs={native.LOADABLE_BASE: True})
        self.assertEqual(native.units.sdk_defines(base), native.units.sdk_defines([fixture('probekit25')]))


class EnabledKinds(unittest.TestCase):
    @unittest.skipUnless(blackfin_compiler(), 'No Blackfin compiler in local/toolchain (set OPXY_TEST_COMPILER)')
    def test_a_synths_code_says_whether_it_is_whole(self):
        head = container.manifest('echo', 'Echo', 'synth', licence='MIT', own_page=False)
        whole = container.pack(head, [(b'MACH', container.encode_part(linked())), (b'CONT', container.encode_cont({}))])
        self.assertEqual(xymod.HEADER.unpack_from(whole)[-1], xymod.SYNTH | xymod.WHOLE)
        self.assertEqual(refused(whole), 0)
        # A kind the head and the manifest disagree on is refused.
        effect = bytearray(whole)
        struct.pack_into('<I', effect, xymod.HEADER.size - 4, KIND)
        struct.pack_into('<I', effect, 12, 0)
        struct.pack_into('<I', effect, 12, zlib.crc32(effect))
        self.assertEqual(refused(bytes(effect)), 10)

    @unittest.skipUnless(blackfin_compiler(), 'No Blackfin compiler in local/toolchain (set OPXY_TEST_COMPILER)')
    def test_a_kind_is_refused_until_it_is_enabled(self):
        with mock.patch.dict(xymod.KINDS, {'effect': xymod.Kind(KIND, 'effect')}):
            data = package(linked())
            self.assertEqual(refused(data), 0)
        with mock.patch.dict(xymod.KINDS, {'synth': xymod.KINDS['synth']}, clear=True):
            self.assertEqual(refused(data), 10)
            self.assertEqual(eligible.disqualified(SimpleNamespace(kind='effect', definition={'resources': {}})),
                             'the loader does not load effect machines yet')

    @staticmethod
    def imports(part):
        image, _bss, _align, entries_at, entries, count = xymod.PART.unpack_from(part)[:6]
        at = entries_at + 4 * entries + -(-image // 4) * 4
        return [xymod.EXPORT_NAMES[i] for i in struct.unpack_from(f'<{count}I', part, at)]

    @unittest.skipUnless(blackfin_compiler(), 'No Blackfin compiler in local/toolchain (set OPXY_TEST_COMPILER)')
    def test_a_machine_of_every_kind_imports_only_the_export_table(self):
        # The interface holds what the adapters of every kind use, enabled or not.
        kinds = {'effect': xymod.Kind(3, 'effect'), 'drum': xymod.Kind(1, 'engine'), 'sample': xymod.Kind(2, 'engine'),
                 'player': xymod.Kind(4, 'player')}
        with tempfile.TemporaryDirectory() as temporary, mock.patch.dict(xymod.KINDS, kinds), \
                mock.patch.dict(eligible.PLAYER_REFUSED, clear=True):
            root = Path(temporary)
            shutil.copytree(FOLDER / 'probesample', root / 'probesample')
            source = root / 'probesample/sample.cpp'  # it carries its own sample kernel
            source.write_text('#include <opxy/sample_kernel.hpp>\n' + source.read_text(encoding='utf-8') + KERNEL_USER,
                              encoding='utf-8')
            sample = dataclasses.replace(fixture('probesample'), root=root / 'probesample')
            machines = [sample, *map(fixture, ('probemeter', 'probescope', 'probestagemeter', 'probefx', 'probecurves', 'probekit16', 'probekit25', 'probekittone',
                                               'probepads', 'probeplayer', 'probetones'))]
            index = native.package_machines(root / 'out', *resolve_toolchain(blackfin_compiler().parent, blackfin_compiler().parents[1]), machines)
            files = {p['id']: (root / 'out' / p['file']).read_bytes() for p in index['packages']}
            parts = {id: container.unpack(data) for id, data in files.items()}
            imports = {id: self.imports(next(d for tag, d, _word in part['sections'] if tag == b'MACH'))
                       for id, part in parts.items()}
        self.assertEqual({p['id']: p['kind'] for p in index['packages']}, {m.id: m.kind for m in machines})
        # Each states what a start marks its number as.
        self.assertEqual({id: part['manifest'].get('start_marks') for id, part in parts.items()},
                         {m.id: packing.start_marks(m) for m in machines})
        for id, data in files.items():
            verifier.verify_package(data, id)
            stated = parts[id]['manifest'].get('start_marks')
            for marks in {0, 2, 6, 8, 16, 32} - {stated}:
                fields = container.unpack(data)
                fields['manifest']['start_marks'] = marks
                with self.subTest(id=id, marks=marks), self.assertRaisesRegex(ValueError, 'start_marks'):
                    verifier.verify_package(container.pack(**fields), id)
        # A synth with its own audio on screen or a track stage is whole, which its head's kind code says.
        codes = {id: xymod.HEADER.unpack_from(files[id])[-1] for id in parts}
        self.assertEqual({codes[id] for id in ('probescope', 'probestagemeter')}, {xymod.SYNTH | xymod.WHOLE})
        self.assertEqual(codes['probemeter'], xymod.KINDS['effect'].code)
        # A file does not name the services it uses: every loader base has them.
        self.assertLessEqual({need for part in parts.values() for need in part['manifest']['needs']}, set(xymod.CAPABILITIES))
        # Only a synth with a stage gets a second redirectable word. Check the
        # DDR originals at two placements, including the telemetry stage.
        exports = part_link.synthetic_exports()
        for name, count in (('probescope', 1), ('probestagemeter', 2)):
            data = files[name]
            plan = container.section_bytes(data)[b'L2PL']
            for base in (0x8c100000, 0x8c204000):
                part = reference_loader.place_machine(data, base, base + 0x1000000, exports, name, xymod.SYNTHETIC_NUMBERS)
                blob = container.decode_l2pl(plan, part['at'], exports)
                self.assertEqual(len(blob['entries']), count)
                for word, original, dest in blob['entries']:
                    self.assertEqual(struct.unpack_from('<I', part['image'], word - part['at'])[0], original)
                    self.assertTrue(any(a <= original < a + n and o + original - a == dest
                                        for a, n, o in blob['segments']))
        # A loader base links the service behind each export a file uses.
        linked = set(native.active_services(native.config(), native.LOADER_BASE_USERS))
        for id, part in parts.items():
            used = {xymod.EXPORTS['services'].get(name) for name in imports[id]} - {None}
            self.assertEqual(used - linked, set(), id)

    def test_a_player_that_needs_a_service_no_base_links_is_refused(self):
        reason = lambda **resources: eligible.disqualified(SimpleNamespace(kind='player', definition={'resources': resources}))
        for name in eligible.PLAYER_REFUSED:
            self.assertIn(f'(resources.{name})', reason(**{name: 1}))
            self.assertIsNone(reason(**{name: 0}))
        self.assertIsNone(reason(trackInstrument=1, encoderTurns=1, lifecycle=1, controlUpdates=1, saveShift=1,
                                 runAfterReset=1))
        # Every base serves the most room and extra state a player may declare (LoadRooms.hpp).
        self.assertIsNone(reason(lifecycle=1, projectState=1, projectStateBytes=4096, stateExtraBytes=4096))

    def test_the_builder_reads_the_same_kinds(self):
        text = (xymod.ROOT / 'builder/core.mjs').read_text(encoding='utf-8')
        listed = text.split('export const LOADABLE_KINDS = [')[1].split(']')[0]
        self.assertEqual([kind.strip(" '") for kind in listed.split(',')], list(xymod.KINDS))


@unittest.skipUnless(blackfin_compiler(), 'No Blackfin compiler in local/toolchain (set OPXY_TEST_COMPILER)')
class RomFloat(unittest.TestCase):
    """Machines whose float maths run in the chip's boot ROM (romFloat): a file imports the base's entries."""

    @staticmethod
    def machines(root):
        """The romFloat synth with float in its audio as well as on its screen, and a romFloat effect."""
        for name in ('probefloat', 'probefx'):
            shutil.copytree(FOLDER / name, root / name)
        engine = root / 'probefloat/engine.cpp'
        text = engine.read_text(encoding='utf-8').replace(
            'parameters[0]);', 'static_cast<opxy::i32>(static_cast<float>(parameters[0]) * 0.5f));')
        engine.write_text(text, encoding='utf-8')
        effect = root / 'probefx/fx.cpp'
        text = effect.read_text(encoding='utf-8')
        assert text.count('drive = parameters[0],') == 1 and '* 0.5f' in engine.read_text(encoding='utf-8')
        effect.write_text('#include <opxy/rom_float.hpp>\n' + text.replace(
            'drive = parameters[0],', 'drive = static_cast<opxy::i32>(sinf(static_cast<float>(parameters[0]))),'),
            encoding='utf-8')
        for name, change in (('machine.json', dict(sdk='1.34')), ('definition.json', dict(resources=dict(romFloat=1)))):
            path = root / 'probefx' / name
            value = {**json.loads(path.read_text(encoding='utf-8')), **change}
            value.pop('identity', None)  # SDK 1.5 on: each build gives the numbers
            path.write_text(json.dumps(value), encoding='utf-8')
        return [machine_at(root / name) for name in ('probefloat', 'probefx')]

    def test_a_file_calls_the_entries_of_its_base(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            machines = self.machines(root)
            self.assertEqual([native.package_refusal(m) for m in machines], [None, None])
            native.package_machines(root / 'out', *resolve_toolchain(compiler=blackfin_compiler().parents[1]), machines)
            files = {m.id: (root / f'out/{m.id}.xymod').read_bytes() for m in machines}
        entries = {name: rom_float.entry(name) for name in rom_float.ROUTINES}
        found = {(id, tag.decode()): set(EnabledKinds.imports(part)) for id, data in files.items()
                 for tag, part, _word in container.unpack(data)['sections'] if tag in (b'AUDP', b'GUIP', b'MACH')}
        self.assertEqual(set(found), {('probefloat', 'AUDP'), ('probefloat', 'GUIP'), ('probefx', 'MACH')})
        self.assertLessEqual({entries['__mulsf3'], entries['__floatsisf']}, found['probefloat', 'AUDP'])
        self.assertLessEqual({entries[name] for name in ('sinf', 'sqrtf', 'logf', 'log10f')}, found['probefloat', 'GUIP'])
        self.assertIn(entries['sinf'], found['probefx', 'MACH'])
        # The base alone knows where the ROM's routines are.
        addresses = [int(r['address'], 16) for r in native.config()['boot_rom']['routines'].values()]
        for id, data in files.items():
            for address in addresses:
                self.assertNotIn(struct.pack('<I', address), data, id)
            # Every loader base has the entries, so the file names no service, only the interface's version.
            head = container.unpack(data)['manifest']
            self.assertEqual([need for need in head['needs'] if need.startswith('service.')], [])
            self.assertIn('rom_float', native.active_services(native.config(), native.LOADER_BASE_USERS))
            self.assertEqual(reference_loader.manifest_reason(json.dumps(head).encode(), id, xymod.HEADER.unpack_from(data)[-1])[0], 0)
        # The audio's on-chip copy is too far from the entries for a call: it goes through a veneer, at any base's address.
        plan = container.section_bytes(files['probefloat'])[b'L2PL']
        entry = xymod.EXPORT_NAMES.index(entries['__mulsf3'])
        for shift in (0, 0x24680):
            exports = [address + shift for address in EXPORTS]
            halves = {half for _at, half in container.decode_l2pl(plan, AT, exports)['patches']}
            self.assertLessEqual({exports[entry] >> 16, exports[entry] & 0xffff}, halves)


class LastControl(unittest.TestCase):
    """Synths whose screen reads the last control touched (opxy/ui/ControlInteraction.hpp) from the base."""
    LATEST = '__ZN4opxy19control_interaction6detail13native_latestEm'

    def test_a_base_that_can_load_one_captures_it_and_no_other_build_does(self):
        reader, plain = fixture('probecanvas'), fixture('probesynth')
        captured = lambda machines: 'control_interaction' in native.shared_headers(machines)
        services = lambda machines: native.active_services(native.config(), native.service_users(machines))
        with mock.patch.object(native.units, 'site_features', return_value=()):
            self.assertTrue(captured(native.Collection(inputs={native.LOADABLE_BASE: True})))
            self.assertTrue(captured([dataclasses.replace(reader, loadable=1)]))
            self.assertTrue(captured([reader]))
            self.assertFalse(captured([plain]))
            self.assertFalse(captured([dataclasses.replace(plain, loadable=1)]))
        self.assertIn('control_interaction', services([reader]))
        self.assertNotIn('control_interaction', services([plain]))

    @unittest.skipUnless(blackfin_compiler(), 'No Blackfin compiler in local/toolchain (set OPXY_TEST_COMPILER)')
    def test_a_file_reads_it_from_the_base(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            # One whole file (its own page renderer), and one whose screen is a GUI part.
            shutil.copytree(FOLDER / 'probefloat', root / 'probefloat')
            display = root / 'probefloat/display.cpp'
            text = display.read_text(encoding='utf-8')
            display.write_text('#include <opxy/control_interaction.hpp>\n' + text.replace(
                '++state.frames;', 'state.frames += opxy::control_interaction::latest(input.track).serial;', 1), encoding='utf-8')
            machines = [fixture('probecanvas'), machine_at(root / 'probefloat')]
            native.package_machines(root / 'out', *resolve_toolchain(compiler=blackfin_compiler().parents[1]), machines)
            files = {m.id: (root / f'out/{m.id}.xymod').read_bytes() for m in machines}
        for id, tag in (('probecanvas', b'MACH'), ('probefloat', b'GUIP')):
            with self.subTest(id=id):
                part = container.section_bytes(files[id])[tag]
                self.assertIn(self.LATEST, EnabledKinds.imports(part))
                head = container.unpack(files[id])['manifest']
                self.assertEqual([need for need in head['needs'] if need.startswith('service.')], [])
                self.assertIn('control_interaction', native.active_services(native.config(), native.LOADER_BASE_USERS))
                code, manifest = xymod.HEADER.unpack_from(files[id])[-1], json.dumps(head).encode()
                self.assertEqual(reference_loader.manifest_reason(manifest, id, code)[0], 0)

    @unittest.skipUnless(blackfin_compiler(), 'No Blackfin compiler in local/toolchain (set OPXY_TEST_COMPILER)')
    def test_a_synths_file_carries_its_own_sample_kernel(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            shutil.copytree(FOLDER / 'probefloat', root / 'probefloat')
            engine = root / 'probefloat/engine.cpp'
            engine.write_text('#include <opxy/sample_kernel.hpp>\n' + engine.read_text(encoding='utf-8') + KERNEL_USER,
                              encoding='utf-8')
            machine = machine_at(root / 'probefloat')
            index = native.package_machines(root / 'out', *resolve_toolchain(compiler=blackfin_compiler().parents[1]), [machine])
        self.assertEqual([p['id'] for p in index['packages']], ['probefloat'])
        self.assertFalse([name for name in xymod.EXPORT_NAMES if 'sample_interpolate' in name])


# An invented note player for the options a loader base serves: it counts presses and keeps the notes in State.
OPTION_PLAYER = r"""#include <opxy/player.hpp>
namespace probeoption {
struct State { opxy::u32 presses, loops, sources; opxy::u8 notes[64]; };
inline bool press(State& s, const opxy::player::Controls& c, opxy::u32 note, opxy::u32 velocity, opxy::player::Plan& plan) {
    ++s.presses;
    s.notes[s.presses % 64] = static_cast<opxy::u8>(note);
    PRESS
    plan.count = 1;
    plan.tones[0].pitch = static_cast<opxy::u8>(note);
    plan.tones[0].velocity = static_cast<opxy::u8>(velocity);
    plan.tones[0].delay = 0;
    return true;
}
inline bool release(State&, opxy::u32) { return false; }
inline void reset(State& s) { s.loops = 0; }
inline void display(const State& s, const opxy::player::Controls&, opxy::player::Display& d) {
    d.text[0] = static_cast<char>('0' + s.presses % 10);
}
MORE
}
"""


@unittest.skipUnless(blackfin_compiler(), 'No Blackfin compiler in local/toolchain (set OPXY_TEST_COMPILER)')
class PlayerOptions(unittest.TestCase):
    """A note player's options that every loader base serves: every loader base links the service behind them, its
    file names none in needs, and a base without it binds the exports it imports to kit_missing, which refuses the
    file (32)."""

    @staticmethod
    def player(root, name, resources, press='(void)c;', more=''):
        folder = root / name
        folder.mkdir()
        (folder / 'machine.json').write_text(json.dumps(dict(schema=1, sdk='1.46', kind='player',
                                                             description='Player options fixture.')), encoding='utf-8')
        (folder / 'definition.json').write_text(json.dumps(dict(
            schema=1, id=name, name='Options', presets={}, resources=resources,
            parameters=[dict(id=f'p{i}', label=f'P{i}', default=0, display='percent',
                             mapping=dict(kind='linear', minimum=0, maximum=1)) for i in range(4)])), encoding='utf-8')
        source = OPTION_PLAYER.replace('probeoption', name).replace('PRESS', press).replace('MORE', more)
        (folder / 'player.cpp').write_text(source, encoding='utf-8')
        panel = (FOLDER / 'probetones/panel.svg.fragment').read_text(encoding='utf-8')
        (folder / 'panel.svg.fragment').write_text(panel.replace('probetones', name), encoding='utf-8')
        return machine_at(folder)

    def packaged(self, root, machines):
        """Each machine's file: its manifest and the imports of its part."""
        for m in machines:
            self.assertIsNone(native.package_refusal(m), m.id)
        native.package_machines(root / 'out', *resolve_toolchain(blackfin_compiler().parent, blackfin_compiler().parents[1]),
                                machines)
        files = {m.id: (root / f'out/{m.id}.xymod').read_bytes() for m in machines}
        return {id: (container.unpack(data)['manifest'], data,
                     EnabledKinds.imports(next(d for tag, d, _word in container.unpack(data)['sections'] if tag == b'MACH')))
                for id, data in files.items()}

    def needs_service(self, id, manifest, data, service):
        """Every loader base links `service`; the file names no service in needs, and if it imports the service's
        exports a base without it refuses the file (32)."""
        self.assertIn(service, native.active_services(native.config(), native.LOADER_BASE_USERS))
        self.assertFalse([n for n in manifest['needs'] if n.startswith('service.')], id)
        code = xymod.HEADER.unpack_from(data)[-1]
        self.assertEqual(reference_loader.manifest_reason(json.dumps(manifest).encode(), id, code)[0], 0)
        self.assertEqual(manifest['imports'], {'open-xy': '1.2'}, id)  # a base before it serves none of them
        names = {n for n, s in xymod.EXPORTS['services'].items() if s == service}
        imports = EnabledKinds.imports(container.section_bytes(data)[b'MACH'])
        if names & set(imports):
            bare = [None if n in names else e for n, e in zip(xymod.EXPORT_NAMES, EXPORTS)]
            with self.assertRaises(xymod.Refused) as caught:
                reference_loader.place_machine(data, AT, END, bare, id, xymod.SYNTHETIC_NUMBERS)
            self.assertEqual(caught.exception.reason, 32)

    def test_a_full_loader_base_binds_every_export_but_global_state(self):
        # A player declaring globalState can't be packaged (eligible.PLAYER_REFUSED), so the base leaves its export
        # out: kit_missing refuses a file that imports it rather than answering 0. A version whose bases start to serve
        # one lists it in `served` (sdk/abi/minors.json).
        from tooling.loadable import loader_source
        symbols = loader_source.export_symbols(native.active_services(native.config(), native.LOADER_BASE_USERS))
        self.assertEqual([n for n, s in zip(xymod.EXPORT_NAMES, symbols) if s in ('kit_missing', 'kit_absent')],
                         ['__ZN4opxy8platform19player_global_bytesEmRmS1_'])

    def test_a_press_reads_where_its_note_came_from(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            m = self.player(root, 'probesource', dict(noteSource=1),
                            press='if (c.note_source == opxy::player::NoteSource::KeyboardNote) ++s.sources;')
            manifest, data, imports = self.packaged(root, [m])['probesource']
        self.assertIn('sdk_player_note_source', imports)
        self.needs_service('probesource', manifest, data, 'player_source')

    def test_a_player_hears_of_each_pass_through_its_pattern(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            m = self.player(root, 'probeloops', dict(lifecycle=1, patternLoop=1),
                            more='inline void loop(State& s, bool start) { s.loops += start ? 2 : 1; }')
            manifest, data, _imports = self.packaged(root, [m])['probeloops']
        self.assertEqual(manifest['uses'], ['patternLoop'])
        self.needs_service('probeloops', manifest, data, 'player_loops')

    def test_a_file_that_uses_none_of_them_states_the_version_before(self):
        # A kit reading its tones' offsets too: without a player that gives any they are 0, on any base.
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            m = self.player(root, 'probeplain', dict(lifecycle=1, encoderTurns=1))
            files = self.packaged(root, [m, fixture('probekittone')])
        self.assertIn('sdk_tone_voice_offset', files['probekittone'][2])
        for id, (manifest, _data, _imports) in files.items():
            self.assertEqual((manifest['imports'], {'player', 'uses'} & manifest.keys()), ({'open-xy': '1.0'}, set()), id)

    def test_a_player_counts_the_buttons_it_takes_with_shift(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            m = self.player(root, 'probebuttons', dict(shiftButtons=['minus', 'plus']), press='s.loops = c.shift_presses[1];')
            manifest, data, imports = self.packaged(root, [m])['probebuttons']
        self.assertIn('__ZN4opxy8platform12player_inputEPv', imports)
        self.assertEqual(manifest['uses'], ['shiftButtons'])
        self.needs_service('probebuttons', manifest, data, 'player_buttons')

    def test_a_player_moves_its_tones_in_pitch(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            manifest, data, imports = self.packaged(root, [fixture('probetones')])['probetones']
        self.assertLessEqual({'__ZN4opxy8platform9tone_playEPvmRKNS_6player4PlanE', '__ZN4opxy8platform9tone_stepEPv'},
                             set(imports))
        for service in ('tone_pitch', 'tone_voices', 'player_source'):
            self.needs_service('probetones', manifest, data, service)

    ROOM = '''inline opxy::u32 save(const State& s, opxy::u8* out, opxy::u32 capacity) {
    if (capacity < BYTES) return BYTES;
    const opxy::u8* extra = opxy::player::state_extra(&s);
    for (opxy::u32 i = 0; i < BYTES; ++i) out[i] = i < EXTRA ? extra[i] : static_cast<opxy::u8>(s.presses + i);
    return BYTES;
}
inline bool load(State& s, const opxy::u8* in, opxy::u32 size) {
    if (size != BYTES) return false;
    opxy::u8* extra = opxy::player::state_extra(&s);
    for (opxy::u32 i = 0; i < EXTRA; ++i) extra[i] = in[i];
    return true;
}'''

    def test_a_player_keeps_more_with_the_project_in_its_slot_room(self):
        from tooling.loadable import eligible
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            room = lambda name, bytes, extra: self.player(
                root, name, dict(lifecycle=1, projectState=1, projectStateBytes=bytes, **({'stateExtraBytes': extra} if extra else {})),
                more=self.ROOM.replace('BYTES', str(bytes)).replace('EXTRA', str(extra)) if extra else
                self.ROOM.replace('BYTES', str(bytes)).replace('opxy::player::state_extra(&s)', 's.notes').replace('EXTRA', '64'))
            big, extra, small = room('probebig', 3000, 1500), room('probeextra', 1024, 700), room('probesmall', 64, 0)
            files = self.packaged(root, [big, extra, small])
        # Its manifest states its room and extra state, which a player with the default room and none leaves out; its
        # file brings no buffers of the service's (the slot's are the loader's), and its manifest counts them.
        self.assertEqual(files['probebig'][0]['player'], {'project_bytes': 3000, 'extra_bytes': 1500})
        self.assertEqual(files['probeextra'][0]['player'], {'project_bytes': 1024, 'extra_bytes': 700})
        self.assertEqual(files['probesmall'][0]['player'], {'project_bytes': 64, 'extra_bytes': 0})
        # Its extra state's banks are its own, and the base says which track's a State is.
        for id in ('probebig', 'probeextra'):
            self.assertIn('sdk_player_state_track', files[id][2], id)
            self.needs_service(id, *files[id][:2], 'player_project')
        self.assertNotIn('sdk_player_state_track', files['probesmall'][2])
        self.assertEqual(eligible.room_block_bytes(1024), 0)
        self.assertEqual(eligible.room_block_bytes(3000), 10 * 3000 + 8 * (44 + 3000) + 3000 + 9 * 956)
        from tooling.loadable.budgets import counted_bytes, counted_gui_bytes
        gui = files['probebig'][0]['memory']['gui']
        self.assertEqual((gui['working'], gui['page']), (eligible.room_block_bytes(3000), 0))
        self.assertEqual(counted_gui_bytes(files['probebig'][1]) - counted_bytes(files['probebig'][1]),
                         eligible.room_block_bytes(3000))
        # A base serves the most of each a player may declare; past them a loader refuses the manifest by the field, as
        # the browser builder does.
        from tooling import definitions
        self.assertEqual((eligible.PLAYER_ROOM_MOST, eligible.PLAYER_EXTRA_MOST),
                         (definitions.PROJECT_STATE_MOST, definitions.STATE_EXTRA_MOST))
        loader = (xymod.ROOT / 'sdk/platform/opxy-1.2.1/loadable/LoadManifest.hpp').read_text(encoding='utf-8')
        self.assertIn('kPlayerRoomMost = %d, kPlayerExtraMost = %d;' % (eligible.PLAYER_ROOM_MOST, eligible.PLAYER_EXTRA_MOST),
                      loader)
        builder = (xymod.ROOT / 'builder/core.mjs').read_text(encoding='utf-8')
        self.assertIn('PLAYER_ROOM_MOST = %d, PLAYER_EXTRA_MOST = %d;' % (eligible.PLAYER_ROOM_MOST, eligible.PLAYER_EXTRA_MOST),
                      builder)
        manifest, data, _imports = files['probebig']
        code = xymod.HEADER.unpack_from(data)[-1]
        self.assertEqual(reference_loader.manifest_reason(json.dumps(manifest).encode(), 'probebig', code)[0], 0)
        for player, field in (({'project_bytes': 4097, 'extra_bytes': 0}, 'player.project_bytes'),
                              ({'project_bytes': 0, 'extra_bytes': 0}, 'player.project_bytes'),
                              ({'project_bytes': 64, 'extra_bytes': 4097}, 'player.extra_bytes'),
                              ({'project_bytes': 64}, 'player.extra_bytes'), (7, 'player.project_bytes'),
                              ({'project_bytes': 1e3, 'extra_bytes': 0}, 'player.project_bytes')):
            text = json.dumps(dict(manifest, player=player)).encode()
            self.assertEqual(reference_loader.manifest_reason(text, 'probebig', code), (21, field))
        # Written as the device reads them: plain digits only.
        for written, field in ((b'"extra_bytes": -0', 'player.extra_bytes'), (b'"project_bytes": 1e3', 'player.project_bytes')):
            name = field.split('.')[1].encode()
            text = re.sub(rb'"%s": [0-9]+' % name, written, json.dumps(dict(manifest, player={'project_bytes': 3000, 'extra_bytes': 0})).encode())
            self.assertIn(written, text)
            self.assertEqual(reference_loader.manifest_reason(text, 'probebig', code), (21, field))
        # Only the player object's own: the same key signed elsewhere in the manifest is not its.
        elsewhere = {'player': {'project_bytes': 3000, 'extra_bytes': 0}, 'notes': {'extra_bytes': -1, 'project_bytes': -0}}
        self.assertIsNone(reference_loader.player_room_refused(elsewhere, json.dumps(elsewhere).encode()))
        signed = b'{"notes": {"extra_bytes": 1}, "player": {"project_bytes": 3000, "extra_bytes": -0}}'
        self.assertEqual(reference_loader.player_room_refused(json.loads(signed), signed), 'player.extra_bytes')


class SynthServices(unittest.TestCase):
    """What a synth built in has that a file gets from its base or the loader: the device identity, a voice pool too
    large for module memory, hidden pages."""
    IDENTITY = '_opxy_device_identity'

    @staticmethod
    def offered():
        return native.active_services(native.config(), native.LOADER_BASE_USERS)

    def assert_served(self, data, id, service):
        """The file imports the service's exports, which every loader base links; a base without it binds them to
        kit_missing, and the loader refuses the file (32). Its needs name no service."""
        self.assertIn(service, self.offered())
        self.assertFalse([n for n in container.unpack(data)['manifest']['needs'] if n.startswith('service.')])
        names = {n for n, s in xymod.EXPORTS['services'].items() if s == service}
        sections = container.section_bytes(data)
        self.assertTrue(names & {n for tag in (b'AUDP', b'GUIP', b'MACH') if tag in sections
                                 for n in EnabledKinds.imports(sections[tag])})
        bare = [None if n in names else e for n, e in zip(xymod.EXPORT_NAMES, EXPORTS)]
        with self.assertRaises(xymod.Refused) as caught:
            if b'MACH' in sections:
                reference_loader.place_machine(data, AT, END, bare, id, xymod.SYNTHETIC_NUMBERS)
            elif any(n in names for n in EnabledKinds.imports(sections[b'AUDP'])):
                reference_loader.place(data, AT, END, bare, id)
            else:
                reference_loader.place_gui(data, AT, END, bare, id)
        self.assertEqual(caught.exception.reason, 32)

    def test_every_loader_base_links_the_identity_and_no_other_build_gains_it(self):
        services = lambda machines: native.active_services(native.config(), native.service_users(machines))
        self.assertIn('device_identity', services(native.Collection(inputs={native.LOADABLE_BASE: True})))
        self.assertNotIn('device_identity', services([fixture('probesynth')]))
        self.assertIn('device_identity', services([fixture('probeident')]))

    def test_a_loaded_synths_voices_are_never_in_the_stock_heap(self):
        from tooling import voice_heap
        heap = fixture('voiceheap')
        self.assertTrue(voice_heap.on_heap(heap))
        self.assertFalse(voice_heap.on_heap(dataclasses.replace(heap, loadable=1)))
        self.assertIsNone(native.package_refusal(heap))

    @unittest.skipUnless(blackfin_compiler(), 'No Blackfin compiler in local/toolchain (set OPXY_TEST_COMPILER)')
    def test_files_read_the_identity_from_the_base(self):
        from v2_fixtures import port
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            # A deviceSeed synth whose voices read the seed; probeident reads the raw identity on both roles.
            seeded = port(root, 'probefloat')
            definition = json.loads((seeded.root / 'definition.json').read_text(encoding='utf-8'))
            definition['resources']['deviceSeed'] = 1
            (seeded.root / 'definition.json').write_text(json.dumps(definition), encoding='utf-8')
            engine = seeded.root / 'engine.cpp'
            text = engine.read_text(encoding='utf-8')
            self.assertEqual(text.count('voice.phase = 0;'), 2)
            engine.write_text('#include <opxy/system/DeviceSeed.hpp>\n' + text.replace(
                'voice.phase = 0;', 'voice.phase = 0; opxy::deviceSeed(voice.phase);', 1), encoding='utf-8')
            machines = [fixture('probeident'), machine_at(seeded.root)]
            self.assertEqual([native.package_refusal(m) for m in machines], [None, None])
            native.package_machines(root / 'out', *resolve_toolchain(compiler=blackfin_compiler().parents[1]), machines)
            files = {m.id: (root / f'out/{m.id}.xymod').read_bytes() for m in machines}
        for id, tags in (('probeident', (b'AUDP', b'GUIP')), (seeded.id, (b'AUDP',))):
            with self.subTest(id=id):
                for tag in tags:
                    self.assertIn(self.IDENTITY, EnabledKinds.imports(container.section_bytes(files[id])[tag]), tag)
                self.assert_served(files[id], id, 'device_identity')
                self.assertEqual(container.unpack(files[id])['manifest']['imports'], {'open-xy': '1.1'})

    @unittest.skipUnless(blackfin_compiler(), 'No Blackfin compiler in local/toolchain (set OPXY_TEST_COMPILER)')
    def test_large_voice_pools_and_hidden_pages_package(self):
        from tooling import voice_heap
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            # A whole file (a track stage) with a pool above the static limit, and a synth in parts hiding a page.
            for name in ('probestage', 'probesynth'):
                shutil.copytree(FOLDER / name, root / name)
            path = root / 'probestage/definition.json'
            definition = json.loads(path.read_text(encoding='utf-8'))
            definition['resources']['voiceBytes'] = 16384
            path.write_text(json.dumps(definition), encoding='utf-8')
            path = root / 'probestage/core.h'
            path.write_text(path.read_text(encoding='utf-8').replace(
                'struct Voice { opxy::u32 phase; };', 'struct Voice { opxy::u32 phase; opxy::u32 room[4095]; };'),
                encoding='utf-8')
            path = root / 'probesynth/definition.json'
            path.write_text(json.dumps(dict(json.loads(path.read_text(encoding='utf-8')), hidePages=['envelope'])),
                            encoding='utf-8')
            path = root / 'probesynth/machine.json'
            declaration = json.loads(path.read_text(encoding='utf-8'))
            declaration.pop('identity')
            path.write_text(json.dumps(dict(declaration, sdk='1.9')), encoding='utf-8')
            machines = [fixture('voiceheap'), machine_at(root / 'probestage'), machine_at(root / 'probesynth')]
            self.assertTrue(voice_heap.on_heap(machines[1]))
            native.package_machines(root / 'out', *resolve_toolchain(compiler=blackfin_compiler().parents[1]), machines)
            files = {m.id: (root / f'out/{m.id}.xymod').read_bytes() for m in machines}
        reserve = re.compile(rb'voice_heap_reserve')
        for m in machines[:2]:
            with self.subTest(id=m.id):
                pool = voice_heap.pool_bytes(m.definition['resources'])
                self.assertGreater(pool, voice_heap.STATIC_VOICE_LIMIT)
                self.assertGreaterEqual(budgets.counted_bytes(files[m.id]), pool)  # in the slot's budget
                self.assertIsNone(reserve.search(files[m.id]))
        # In parts the base's block holds them (the voice record); whole, the part's bss.
        sections = container.section_bytes(files['voiceheap'])
        self.assertNotIn(b'MACH', sections)
        self.assertGreaterEqual(budgets.pool_bytes(budgets.desc_record(sections[b'DESC'], 2, budgets.VOICE)),
                                voice_heap.pool_bytes(machines[0].definition['resources']))
        self.assertGreaterEqual(xymod.PART.unpack_from(container.section_bytes(files['probestage'])[b'MACH'])[1],
                                voice_heap.pool_bytes(machines[1].definition['resources']))
        # The hidden pages' mask is in the descriptor the base's controls row reads (LoadRows.hpp addControl).
        sections = container.section_bytes(files['probesynth'])
        self.assertEqual(struct.unpack_from('<I', sections[b'DESC'], 12)[0], 2)
        # Served by the controls row of the control service every loader base links: nothing to import, no needs.
        self.assertIn('control', self.offered())
        self.assertFalse([n for n in container.unpack(files['probesynth'])['manifest']['needs'] if n.startswith('service.')])

    @unittest.skipUnless(blackfin_compiler(), 'No Blackfin compiler in local/toolchain (set OPXY_TEST_COMPILER)')
    def test_a_kit_file_hides_its_pages_as_built_in(self):
        # A kit is one part: its record's controls row, which the loader copies into the shared table (LoadRows.hpp
        # addMachineRows), carries the mask the control service's page check reads (SynthPages.cpp).
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            shutil.copytree(FOLDER / 'probekit25', root / 'probekit25')
            path = root / 'probekit25/definition.json'
            path.write_text(json.dumps(dict(json.loads(path.read_text(encoding='utf-8')), hidePages=['envelope', 'filter'])),
                            encoding='utf-8')
            kit = machine_at(root / 'probekit25')
            self.assertIsNone(native.package_refusal(kit))
            native.package_machines(root / 'out', *resolve_toolchain(compiler=blackfin_compiler().parents[1]), [kit])
            data = (root / 'out/probekit25.xymod').read_bytes()
        # Served by the controls row of the control service every loader base links: nothing to import, no needs.
        self.assertIn('control', self.offered())
        self.assertFalse([n for n in container.unpack(data)['manifest']['needs'] if n.startswith('service.')])
        placed = reference_loader.place_machine(data, AT, END, EXPORTS, 'probekit25', xymod.SYNTHETIC_NUMBERS)
        word = lambda address: struct.unpack_from('<I', placed['image'], address - placed['at'])[0]
        controls = word(placed['entries'][0] + 40)  # MachineRecord::controls
        self.assertEqual(word(controls), xymod.SYNTHETIC_NUMBERS[0])  # SynthControls::id: the number it is given
        self.assertEqual(placed['image'][controls - placed['at'] + 34], 6)  # SynthControls::hidden_pages


class StartMarks(unittest.TestCase):
    """What a manifest states for the start is what the loader finds in the machine's part (LoadActivate.hpp marksOf)."""
    def test_each_kind_states_its_marks(self):
        kit, sample = fixture('probekit16'), fixture('probesample')
        self.assertEqual([packing.start_marks(fixture(id)) for id in ('probesynth', 'probescope', 'probefx', 'probeplayer')], [0] * 4)
        self.assertEqual(packing.start_marks(sample), 32)
        for mixes in (False, True):
            with mock.patch.object(adapters, 'pad_mix', return_value=mixes):
                self.assertEqual(packing.start_marks(kit), 6 if mixes else 2)
        keys = SimpleNamespace(kind='sample', sample_page=2, definition={'resources': {}})
        for controls, marks in ((None, 8), (object(), 16)):
            with mock.patch.object(adapters, 'synth_control_row', return_value=controls):
                self.assertEqual(packing.start_marks(keys), marks)
        marks = dict(re.findall(r'(k(?:Drum|Sample)\w+) = (\d+)', (xymod.ROOT / 'sdk/platform/opxy-1.2.1/drum/DrumMachines.hpp').read_text()))
        self.assertEqual([marks[name] for name in ('kDrumKnown', 'kDrumPadMix', 'kSampleKeys', 'kSampleOwn', 'kSamplePads')],
                         ['2', '4', '8', '16', '32'])

    def test_a_controllers_file_states_none(self):
        with mock.patch.object(adapters, 'track_control_row', return_value=object()):
            self.assertIsNone(packing.start_marks(fixture('probesynth')))
            self.assertEqual(packing.start_facts(fixture('probesynth')), {})


class MachinePackages(unittest.TestCase):
    def setUp(self):
        self.enterContext(mock.patch.dict(xymod.KINDS, {'effect': xymod.Kind(KIND, 'effect')}))

    @unittest.skipUnless(blackfin_compiler(), 'No Blackfin compiler in local/toolchain (set OPXY_TEST_COMPILER)')
    def test_the_entry_is_the_machines_record(self):
        placed = reference_loader.place_machine(package(linked()), AT, END, EXPORTS, 'echo', (11, 251))
        at = placed['entries'][0] - placed['at']
        self.assertEqual(struct.unpack_from('<2I', placed['image'], at), (KIND, placed['at']))
        self.assertEqual(struct.unpack_from('<2I', placed['image'], at + reference_loader.MACHINE_RECORD_BYTES - 8), (13, 251))

    @unittest.skipUnless(blackfin_compiler(), 'No Blackfin compiler in local/toolchain (set OPXY_TEST_COMPILER)')
    def test_it_holds_the_machines_part_alone(self):
        self.assertEqual(refused(package(linked(), drop=[b'MACH'])), 12)
        cut = dict(linked())
        cut['entries'] = [len(cut['image']) - 4]
        self.assertEqual(refused(package(cut)), 13)  # a record past the part's end
        self.assertEqual(refused(package(linked()), end=AT + 64), 17)

    @unittest.skipUnless(blackfin_compiler(), 'No Blackfin compiler in local/toolchain (set OPXY_TEST_COMPILER)')
    def test_the_device_counts_the_part_on_both_processors(self):
        part = linked()
        data = package(part)
        self.assertEqual((budgets.counted_bytes(data), budgets.counted_gui_bytes(data)),
                         (len(part['image']) + part['bss'],) * 2)

    @unittest.skipUnless(blackfin_compiler(), 'No Blackfin compiler in local/toolchain (set OPXY_TEST_COMPILER)')
    def test_a_packaged_file_is_verified(self):
        verifier.verify_package(package(linked()), 'echo')
        with self.assertRaisesRegex(ValueError, 'artwork exactly when'):
            verifier.verify_package(package(linked(), own_page=True), 'echo')
        with self.assertRaisesRegex(ValueError, 'default_params'):
            verifier.verify_package(package(linked(), default_params=[1]), 'echo')


class ExtensionPackages(unittest.TestCase):
    """An extension's file: the kinds' whole part, whose entry is its ExtensionRecord."""
    PROBE = xymod.ROOT / 'tests/fixtures/extension_probe'

    def test_what_a_loader_does_not_serve_is_refused(self):
        plain = extensions.extension_at(self.PROBE)
        self.assertIsNone(eligible.disqualified(plain))
        refused = lambda **changes: eligible.disqualified(dataclasses.replace(plain, **changes))
        for field in eligible.EXTENSION_REFUSED:
            self.assertIn(f'({field})', refused(**{field: True}))
        self.assertIn('checkpoint (actions)', refused(actions=('checkpoint',)))
        self.assertIsNone(refused(actions=('monitor_input',), motion=True, live_input=True, live_input_controls=True))
        self.assertIn('the release_floor capability (capabilities), which is part of the base',
                      refused(capabilities=('aux_brain', 'release_floor')))
        self.assertIn('19 characters', refused(id='a' * 20))

    def test_a_loaded_extension_leaves_the_base(self):
        machine, probe = fixture('probesynth'), extensions.extension_at(self.PROBE)
        both = native.Collection([machine], [probe], {native.LOADABLE_BASE: True})
        chosen = native.with_loadable(both, ['probe'])
        self.assertEqual((native.extensions_of(chosen), [e.id for e in chosen.loaded_extensions]), ((), ['probe']))
        self.assertEqual(native.plan(chosen), native.plan(native.Collection([machine], (), {native.LOADABLE_BASE: True})))
        # A build that names one to load links the extension service, as one that has one built in.
        self.assertIn('extensions', native.active_services(native.config(), native.service_users(
            native.with_loadable(native.Collection([machine], [probe]), ['probe']))))
        with self.assertRaisesRegex(ValueError, 'same ID'):
            native.with_loadable(native.Collection([dataclasses.replace(machine, id='probe')], [probe]), ['probe'])

    @unittest.skipUnless(blackfin_compiler(), 'No Blackfin compiler in local/toolchain (set OPXY_TEST_COMPILER)')
    def test_its_entry_is_its_record(self):
        probe = dataclasses.replace(extensions.extension_at(self.PROBE), text={'name': 'A name of many characters', 'description': 'Text'})
        with tempfile.TemporaryDirectory() as temporary:
            out = Path(temporary) / 'out'
            index = native.package_machines(out, *resolve_toolchain(blackfin_compiler().parent, blackfin_compiler().parents[1]), [probe])
            data = (out / 'probe.xymod').read_bytes()
        entry = index['packages'][0]
        self.assertEqual((entry['kind'], entry['name'], entry['title'], entry['description'], entry['content']),
                         ('extension', 'probe', 'A name of many characters', 'Text', []))
        self.assertEqual(xymod.HEADER.unpack_from(data)[-1], xymod.KINDS['extension'].code)
        placed = reference_loader.place_machine(data, AT, END, EXPORTS, 'probe', ())
        at = placed['entries'][0] - placed['at']
        kind, _id, claims, actions, edits, hooks, motion, sites, live = struct.unpack_from('<9I', placed['image'], at)
        self.assertEqual((kind, claims, actions, edits, motion, sites, live), (5, *extensions.record_masks(probe), 0, 0, 0))
        self.assertTrue(placed['at'] <= hooks < placed['at'] + len(placed['image']))
        # A file whose record is another extension's, or no extension's, is refused.
        parts = container.unpack(data)
        part = next(body for tag, body, _word in parts['sections'] if tag == b'MACH')
        for wrong in (part.replace(b'probe\0', b'proba\0'), part.replace(struct.pack('<5I', 5, 0, claims, actions, edits),
                                                                       struct.pack('<5I', 4, 0, claims, actions, edits))):
            self.assertNotEqual(wrong, part)
            broken = container.pack(parts['manifest'], [(tag, wrong if tag == b'MACH' else body) for tag, body, _word in parts['sections']])
            with self.assertRaises(xymod.Refused) as caught:
                reference_loader.place_machine(broken, AT, END, EXPORTS, 'probe', ())
            self.assertEqual(caught.exception.reason, 13)

    @unittest.skipUnless(blackfin_compiler(), 'No Blackfin compiler in local/toolchain (set OPXY_TEST_COMPILER)')
    def test_a_live_input_file_carries_its_processor(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary) / 'monitor'
            root.mkdir()
            (root / 'extension.json').write_text(json.dumps({'id': 'monitor', 'name': 'Monitor', 'description': 'Text', 'claims': [],
                                                             'actions': ['monitor_input'], 'motion': True, 'live_input': True}),
                                                 encoding='utf-8')
            (root / 'extension.cpp').write_text('''#include <opxy/extension.hpp>
namespace opxy { namespace extensions { namespace monitor {
u32 blocks;
void reset_input() { blocks = 0; }
void process_input(i32* stereo) { stereo[0] = static_cast<i32>(++blocks); }
void motion(const Motion& m, const InputMonitor&, const MotionActions& actions) { actions.monitor_input(m.valid); }
extern constexpr Hooks hooks = Hooks();
extern constexpr MotionHooks motion_hooks = {motion, nullptr};
}}}
''', encoding='utf-8')
            out = Path(temporary) / 'out'
            index = native.package_machines(out, *resolve_toolchain(blackfin_compiler().parent, blackfin_compiler().parents[1]),
                                            [extensions.extension_at(root)])
            data = (out / 'monitor.xymod').read_bytes()
        placed = reference_loader.place_machine(data, AT, END, EXPORTS, 'monitor', ())
        inside = lambda address: placed['at'] <= address < placed['at'] + len(placed['image'])
        *_rest, motion, _sites, live = struct.unpack_from('<9I', placed['image'], placed['entries'][0] - placed['at'])
        self.assertTrue(inside(motion) and inside(live))
        controls, reset, prepare, process = struct.unpack_from('<4I', placed['image'], live - placed['at'])
        self.assertEqual((controls, prepare), (0, 0))
        self.assertTrue(inside(reset) and inside(process))

    @unittest.skipUnless(blackfin_compiler(), 'No Blackfin compiler in local/toolchain (set OPXY_TEST_COMPILER)')
    def test_a_drumline_pages_file_carries_its_table(self):
        page = {'parameters': [{'label': 'GRIT', 'choices': ['OFF', 'LOW', 'HIGH'], 'default': 1}, {'label': 'FX I', 'role': 'send1'}]}
        with Folder() as folder, tempfile.TemporaryDirectory() as temporary:
            (folder.root / 'extension.cpp').write_text('''#include <opxy/drumline_page.hpp>
#include <opxy/extension.hpp>
namespace opxy { namespace extensions { namespace grit {
extern constexpr Hooks hooks = Hooks();
void start(drumline::Voice& voice, const drumline::Choices&) { voice.word[0] = 1; }
void process(drumline::Voice& voice, const drumline::Choices& choices, i32* block) { block[0] += voice.word[0] << choices.choice[0]; }
extern const drumline::Processor drumline_processor = {start, process};
}}}
''', encoding='utf-8')
            source = extensions.extension_at(folder.declare(id='grit', claims=[], actions=[], drumline_page=page))
            self.assertIsNone(eligible.disqualified(source))
            out = Path(temporary) / 'out'
            index = native.package_machines(out, *resolve_toolchain(blackfin_compiler().parent, blackfin_compiler().parents[1]), [source])
            data = (out / 'grit.xymod').read_bytes()
        placed = reference_loader.place_machine(data, AT, END, EXPORTS, 'grit', ())
        read = lambda form, address: struct.unpack_from(form, placed['image'], address - placed['at'])
        text = lambda address: placed['image'][address - placed['at']:].split(b'\0')[0].decode('ascii')
        record = read(f'<{reference_loader.EXTENSION_RECORD_BYTES // 4}I', placed['entries'][0])
        tag, processor, parameters, count = read('<4I', record[11])
        self.assertEqual((record[8:11], tag, count), ((0, 0, 0), extensions.drumline_tag('grit'), 2))
        self.assertTrue(all(placed['at'] <= a < placed['at'] + len(placed['image']) for a in read('<2I', processor)))
        label, choices, choice_count, neutral = read('<4I', parameters)
        self.assertEqual((text(label), choice_count, neutral), ('GRIT', 3, 1))
        self.assertEqual([text(a) for a in read('<3I', choices)], ['OFF', 'LOW', 'HIGH'])

    @unittest.skipUnless(blackfin_compiler(), 'No Blackfin compiler in local/toolchain (set OPXY_TEST_COMPILER)')
    def test_a_sample_studios_file_carries_its_tables_and_artwork(self):
        svg = '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 480 222"><path id="a" d="M0 0 L1 1"/></svg>'
        with Folder() as folder, tempfile.TemporaryDirectory() as temporary:
            (folder.root / 'sample_studio.svg').write_text(svg, encoding='utf-8')
            (folder.root / 'extension.cpp').write_text('''#include <opxy/extension.hpp>
#include <opxy/sample_studio.hpp>
namespace opxy { namespace extensions { namespace editor_test {
extern constexpr Hooks hooks = Hooks();
bool press(u32, bool) { return studio::library_on_top(); }
bool release(u32) { return false; }
bool turn(u32, i32) { return false; }
bool frame(i32) { return false; }
void receive(u32, i32) {}
void mixer_begin() {}
void voice(i32*, u32) {}
void level(u32, i32) {}
void master_bus(i32*, i32*) {}
extern const studio::Editor editor = {press, release, turn, frame};
extern const studio::Player player = {receive, mixer_begin, voice, level, level, master_bus};
}}}
''', encoding='utf-8')
            source = extensions.extension_at(folder.declare(id='editor_test', claims=[], actions=[], sample_studio={}))
            self.assertIsNone(eligible.disqualified(source))
            self.assertIn('beside a master processor', eligible.disqualified(dataclasses.replace(source, master_processor={'artwork': 'x.svg'})))
            out = Path(temporary) / 'out'
            index = native.package_machines(out, *resolve_toolchain(blackfin_compiler().parent, blackfin_compiler().parents[1]), [source])
            data = (out / 'editor_test.xymod').read_bytes()
        self.assertEqual(index['packages'][0]['needs'], ['content.artwork'])
        placed = reference_loader.place_machine(data, AT, END, EXPORTS, 'editor_test', ())
        read = lambda form, address: struct.unpack_from(form, placed['image'], address - placed['at'])
        record = read(f'<{reference_loader.EXTENSION_RECORD_BYTES // 4}I', placed['entries'][0])
        inside = lambda a: placed['at'] <= a < placed['at'] + len(placed['image'])
        self.assertEqual((record[8], record[9], record[11]), (0, 0, 0))   # live, master and page
        self.assertTrue(all(map(inside, read('<4I', record[12]) + read('<6I', record[13]))))
        self.assertEqual(placed['image'][record[10] - placed['at']:].split(b'\0')[0], b'sample_studio.svg')

    @unittest.skipUnless(blackfin_compiler(), 'No Blackfin compiler in local/toolchain (set OPXY_TEST_COMPILER)')
    def test_a_master_processors_file_carries_its_page(self):
        svg = ('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 480 222"><path id="a_long_filter_id_node_0" d="M 0 0 L 1 1" '
               'fill="none" stroke="#000000" stroke-width="1"/><path id="a_long_filter_id_palette_0" d="M 0 0 L 1 0 L 1 1 Z" '
               'fill="#000000" stroke="#000000" stroke-width="1"/></svg>')
        with Folder() as folder, tempfile.TemporaryDirectory() as temporary:
            (folder.root / 'long.svg').write_text(svg, encoding='utf-8')
            namespace = 'namespace opxy { namespace extensions { namespace a_long_filter_id {\n'
            (folder.root / 'extension.cpp').write_text('#include <opxy/extension.hpp>\n#include <opxy/master_filter.hpp>\n' + namespace + '''
extern constexpr Hooks hooks = Hooks();
u32 blocks;
void reset() { blocks = 0; }
void prepare(Parameters) {}
void process(i32* left, i32*) { left[0] = static_cast<i32>(++blocks); }
extern const master::Filter filter = {"a filter", reset, prepare, process};
}}}
''', encoding='utf-8')
            source = extensions.extension_at(folder.declare(id='a_long_filter_id', claims=[], actions=[],
                                                            master_filter={'artwork': 'long.svg', 'state_id': 'long'}))
            (folder.root / 'display.h').write_text('#pragma once\n#include <opxy/draw.hpp>\n' + namespace + '''
struct DisplayState { u32 count; };
using Frame = draw::Frame<0, 0, 1, 0, 1>;
void display_reset(DisplayState&);
void display(DisplayState&, const draw::Input&, Frame&);
}}}
''', encoding='utf-8')
            (folder.root / 'display.cpp').write_text('#include "display.h"\n' + namespace + '''
void display_reset(DisplayState& s) { s.count = 0; }
void display(DisplayState& s, const draw::Input&, Frame& f) { ++s.count; f = {}; }
}}}
''', encoding='utf-8')
            self.assertIsNone(eligible.disqualified(source))
            out = Path(temporary) / 'out'
            index = native.package_machines(out, *resolve_toolchain(blackfin_compiler().parent, blackfin_compiler().parents[1]), [source])
            data = (out / 'a_long_filter_id.xymod').read_bytes()
        entry, id = index['packages'][0], 'a_long_filter_id'
        self.assertEqual(entry['needs'], ['content.artwork'])
        self.assertTrue(entry['own_page'])
        parts = container.unpack(data)
        sections = {tag: body for tag, body, _word in parts['sections']}
        self.assertEqual(container.decode_cont(sections[b'CONT']), {'display/long.svg': svg.encode('utf-8')})
        # Stock keeps the page's artwork once it has shown, so it counts on the GUI processor.
        self.assertEqual(budgets.counted_gui_bytes(data) - budgets.counted_bytes(data), budgets.artwork_bytes(svg.encode('utf-8')))
        placed = reference_loader.place_machine(data, AT, END, EXPORTS, id, ())
        word = lambda address: struct.unpack_from('<I', placed['image'], address - placed['at'])[0]
        text = lambda address: placed['image'][address - placed['at']:].split(b'\0')[0].decode('ascii')
        master, artwork = (word(placed['entries'][0] + at) for at in (36, 40))
        self.assertEqual((text(word(master)), text(word(word(master + 4))), text(artwork)), ('long', 'a filter', 'long.svg'))
        with self.assertRaisesRegex(ValueError, 'artwork exactly when it has a page'):
            verifier.verify_package(packing.with_content(data, {}), id, exports=EXPORTS)

    def test_a_settings_extension_the_loader_can_switch_on(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary) / 'longer'
            root.mkdir()
            (root / 'extension.json').write_text(json.dumps({'id': 'longer', 'name': 'Longer', 'description': 'Text', 'claims': [],
                                                             'actions': [], 'capabilities': ['long_samples']}), encoding='utf-8')
            longer = extensions.extension_at(root)
            self.assertIsNone(eligible.disqualified(longer))
            source = extensions.generate_extension(Path(temporary), longer).read_text(encoding='utf-8')
        self.assertNotIn('extension.cpp', source)
        self.assertIn('0x0u, 0x0u, 0x0u, &subscribed_hooks, nullptr, 0x2u, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr};', source)
        base = native.active_services(native.config(), native.service_users(native.Collection([], (), {native.LOADABLE_BASE: True})))
        self.assertIn('site_switch', base)
        self.assertFalse(base & {'aux_brain', 'long_samples'})  # their sites keep stock's bytes

    def test_four_lfos_file_turns_them_on_and_asks_for_the_base_that_has_them(self):
        with tempfile.TemporaryDirectory() as temporary:
            root, made = Path(temporary), {}
            for name, capability in (('lfos', 'multi_lfo'), ('longer', 'long_samples')):
                (root / name).mkdir()
                (root / name / 'extension.json').write_text(json.dumps(
                    {'id': name, 'name': name, 'description': 'Text', 'claims': [], 'actions': [], 'capabilities': [capability]}), encoding='utf-8')
                made[name] = extensions.extension_at(root / name)
                self.assertIsNone(eligible.disqualified(made[name]))
            source = extensions.generate_extension(root, made['lfos']).read_text(encoding='utf-8')
            self.assertIn('nullptr, nullptr, 1};', source)
            tools = blackfin_compiler()
            if not tools:
                self.skipTest('No Blackfin toolchain in local/toolchain (set OPXY_TEST_COMPILER)')
            folder = Path(tools).parent
            index = native.package_machines(root / 'out', folder, folder.parent, list(made.values()))
            rows = {p['id']: p for p in index['packages']}
            self.assertEqual(rows['lfos']['interface'], '1.7')
            memory = rows['lfos']['memory']  # the GUI processor's loader takes it, and the audio processor needs none
            self.assertEqual([memory[role]['working'] for role in ('gui', 'audio')], [452 * 1024, 0])
            self.assertLess(memory['gui']['data'] + memory['gui']['page'], 4096)
            self.assertEqual(rows['longer']['memory']['gui']['working'], 0)
            self.assertLess(int(rows['longer']['interface'].split('.')[1]), 7)
            manifest = container.unpack((root / 'out/lfos.xymod').read_bytes())['manifest']
            self.assertEqual(manifest['uses'], ['multi_lfo'])
        base = native.service_users(native.Collection([], (), {native.LOADABLE_BASE: True}))
        self.assertIn('multi_lfo', native.active_services(native.config(), base))

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
    def test_the_loader_takes_four_lfos_memory_on_the_gui_processor_alone(self):
        function = re.search(r'^u32 turnLfosOn\(.*?^\}\n', loadable_source.unit(), re.S | re.M)[0]
        harness = '''typedef unsigned u32;
namespace contract { const u32 kConflict = 29; }
const u32 kOverBudget = 18;
bool audio_role, fits = true, heap = true, on;
u32 cleared, counted;
struct Slot { const void* extension; u32 counted, countedGui; };
bool counts(Slot& s, u32, u32 gui) { counted = s.countedGui = gui; return fits; }
u32 take(Slot&, u32 bytes, u32) { return heap ? 0x20000000 + bytes : 0; }
void clear(u32 from, u32 to) { cleared = to - from; }
void* atAddress(u32 at) { return reinterpret_cast<void*>(static_cast<__UINTPTR_TYPE__>(at)); }
namespace op {
const u32 lfo_room_bytes = 4096;
namespace multi_lfo {
void* memory;
bool enabled() { return on; }
bool turnOn(const void*, void* m) { memory = m; return on = true; }
}
}
''' + function + '''
int main() {
    Slot s = {&s, 100, 200};
    audio_role = true;
    if (turnLfosOn(s) || !on || op::multi_lfo::memory || cleared || counted) return 1;
    if (turnLfosOn(s) != contract::kConflict) return 2;
    audio_role = on = fits = false;
    if (turnLfosOn(s) != kOverBudget || on) return 3;
    fits = true, heap = false, s.countedGui = 200;
    if (turnLfosOn(s) != 17 || on) return 4;
    heap = true, s.countedGui = 200;
    if (turnLfosOn(s) || !on || !op::multi_lfo::memory || cleared != 4096 || counted != 4296) return 5;
}'''
        with tempfile.TemporaryDirectory() as temporary:
            source, binary = Path(temporary) / 'lfos.cpp', Path(temporary) / 'lfos.exe'
            source.write_text(harness, encoding='utf-8')
            subprocess.run([HOST_CXX, PORTABLE_STD, '-DOPXY_MULTI_LFO', str(source), '-o', str(binary)], check=True, timeout=60)
            self.assertEqual(subprocess.run([str(binary)], timeout=30).returncode, 0)

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
    def test_the_start_names_the_one_left_out_or_how_many(self):
        harness = '''#include <cstdio>
#include "LoadExtensions.hpp"
int main() {
    char text[32];
    opxy::platform::contract::ExtensionNote note{text, 0, 0};
    note.add("capture_b", "blocked by", "capture"); std::puts(text);
    note.add("other", "damaged file", ""); std::puts(text);
    for (int i = 0; i < 10; ++i) note.add("more", "damaged file", "");
    std::puts(text);
    note = {text, 0, 0}; note.add("fifteen_letters", "skipped after a crash", ""); std::puts(text);
}'''
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            (root / 'h.cpp').write_text(harness, encoding='utf-8')
            subprocess.run([HOST_CXX, PORTABLE_STD, '-O1', '-Wno-unused-function', f'-I{xymod.ROOT / "sdk/include"}',
                            f'-I{xymod.ROOT / "sdk/platform/opxy-1.2.1/loadable"}', '-o', str(root / 'h'), str(root / 'h.cpp')],
                           check=True)
            said = subprocess.run([str(root / 'h')], check=True, capture_output=True, text=True).stdout
        self.assertEqual(said.splitlines(), ['capture_b: blocked by capture', '2 extensions off', '12 extensions off',
                                             'fifteen_letters: skipped after '])


def section(name):
    return loadable_source.piece(name)


FIX_HARNESS = r'''#include <cstdio>
typedef unsigned int u32; typedef unsigned char u8; typedef __UINTPTR_TYPE__ Address;
u32 get16(const u8* p) { return p[0] | p[1] << 8; }
u32 get32(const u8* p) { return get16(p) | get16(p + 2) << 16; }
void put16(u8* p, u32 v) { p[0] = static_cast<u8>(v); p[1] = static_cast<u8>(v >> 8); }
u32 value(const char*) { return 0; }
u8* atAddress(u32) { return nullptr; }
const void* const kExports[1] = {};
const u32 kVeneer = 10;
bool needsVeneer(const u8*) { return false; }
#include "section.cpp"
int main() {
    const u32 given[2] = {62, 186};
    for (u32 kind = 1; kind <= 3; ++kind)
        for (u32 index = 0; index < 3; ++index) {
            u8 record[12] = {4, 0, 0, 0, static_cast<u8>(kind), 3, static_cast<u8>(index), 0, 2, 0, 1, 0}, image[8] = {};
            u32 veneer = 0;
            const u32 reason = fix(record, image, 0x1000, 8, 0, nullptr, 0, nullptr, nullptr, 0, given, veneer);
            std::printf("%u %u %u %x\n", kind, index, reason, get32(image + 4));
        }
}
'''

RECORD_HARNESS = r'''#include <cstdio>
#include <cstring>
typedef unsigned int u32; typedef unsigned char u8;
u8 memory[64];  // address 0x100 on: a part's image of 24 bytes, then the block for its copies
u8* atAddress(u32 address) { return memory + (address - 0x100); }
void copy(u8* to, const u8* from, u32 bytes) { std::memcpy(to, from, bytes); }
struct RecordSize { u32 minor, bytes; };
#include "section.cpp"
struct Record { u32 first, second, third, fourth; };  // 8 bytes at first, 12 from minor 2 on, 16 from minor 5 on
constexpr RecordSize kSizes[] = {{0, 8}, {2, 12}, {5, 16}};
const Record* at(u32 address) { return reinterpret_cast<const Record*>(static_cast<__UINTPTR_TYPE__>(address)); }
int main() {
    const u32 entries[] = {0x100, 0x108, 0x10c, 0x110, 0x114, 0x118, 0x11c, 0x102, 0xfc}, minors[] = {0, 1, 2, 4, 5, 9};
    for (u32 entry : entries)
        for (u32 minor : minors) {
            for (u32 i = 0; i < 24; ++i) memory[i] = static_cast<u8>(i / 4 + 1);
            std::memset(memory + 24, 0xee, 40);
            TableRoom room{0x100, 0x118, minor, 0x118, 0x140, false};
            const Record* const r = placedTable(room, kSizes, at(entry));
            if (r) std::printf("%x %u: %x %x %x %x\n", entry, minor, r->first & 15, r->second & 15, r->third & 15, r->fourth & 15);
            else if (!room.bad) std::printf("unflagged %x %u\n", entry, minor);
        }
    // Two copies fit in the block's 40 bytes, a third does not; a null table is no copy and no fault.
    TableRoom room{0x100, 0x118, 9, 0x118, 0x140, false};
    const bool two = placedTable(room, kSizes, at(0x100)) && placedTable(room, kSizes, at(0x104)) && !room.bad;
    const bool none = !placedTable(room, kSizes, at(0)) && !room.bad;
    const bool full = placedTable(room, kSizes, at(0x100)) == nullptr;
    std::printf("room: %d %d %d %d\n", two, none, full, room.bad);
}
'''

ROWS_HARNESS = r'''#include <cstdio>
#include <cstring>
#include "AudioOwner.hpp"
#include "DrumKitControls.hpp"
#include "DrumMachines.hpp"
#include "DrumModelEdit.hpp"
#include "DrumSend.hpp"
#include "Lfo.hpp"
#include "MachineRecord.hpp"
#include "Players.hpp"
#include "SampleMachines.hpp"
#include "SynthControls.hpp"
#include "TrackControl.hpp"
#include "TrackStage.hpp"
typedef opxy::u32 u32; typedef opxy::u8 u8;
using namespace opxy::platform;
typedef __UINTPTR_TYPE__ Address;
u32 alignUp(u32 v, u32 a) { return (v + a - 1) & ~(a - 1); }
void observe();
namespace opxy { namespace platform { void barrier() { observe(); } } }
// Copies a word at a time, with the readers at every step.
void stepped_copy(void* to, const void* from, u32 bytes) {
    for (u32 i = 0; i < bytes; i += 4) std::memcpy(static_cast<u8*>(to) + i, static_cast<const u8*>(from) + i, 4), observe();
}
#define __builtin_memcpy stepped_copy
#define TABLE(T, name, count) static T built_##name[1]; const T* name = built_##name; u32 count = 1;
TABLE(SampleMachine, sdk_sample_machines, sdk_sample_machine_count)
TABLE(PlayerEntry, sdk_players, sdk_player_count)
TABLE(DrumMachine, sdk_drum_machines, sdk_drum_machine_count)
TABLE(DrumModelEdit, sdk_drum_model_edits, sdk_drum_model_edit_count)
TABLE(DrumKit, sdk_drum_kits, sdk_drum_kit_count)
TABLE(DrumSendKit, sdk_drum_send_kits, sdk_drum_send_kit_count)
TABLE(opxy::platform::track_stage::Stage, sdk_track_stages, sdk_track_stage_count)
TABLE(opxy::platform::telemetry::Owner, sdk_audio_owners, sdk_audio_owner_count)
TABLE(SynthControls, sdk_synth_controls, sdk_synth_control_count)
TABLE(LfoMachine, sdk_lfo_machines, sdk_lfo_machine_count)
#include "section.cpp"
const u32 kTables = sizeof row_tables / sizeof *row_tables, kMachines = 5;
// Include the last enabled slot and two saved machines. A byte owner would collide at 0 and 256.
const u32 ownerSlot[kMachines] = {0, 0, 255, 256, 271};
// Table t's row of machine k (0: the built-in one): every byte its own, so half of one row in another's place shows.
alignas(8) u8 made[kTables][kMachines][256];
bool started, shown[kMachines];
int place[kTables][kMachines], broken;
// What any reader may meet, at any moment: a row is empty or whole, and each shown one is where it always was.
void observe() {
    if (!started) return;
    for (u32 t = 0; t < kTables; ++t) {
        const RowTable& table = row_tables[t];
        for (u32 i = 0; i < *table.count; ++i) {
            bool whole = rowKey(table, i) == kEmptyRow;
            for (u32 k = 0; k < kMachines; ++k) whole |= !std::memcmp(rowAt(table, i), made[t][k], table.bytes);
            broken += !whole;
        }
        for (u32 k = 0; k < kMachines; ++k)
            if (shown[k])
                broken += static_cast<u32>(place[t][k]) >= *table.count ||
                          std::memcmp(rowAt(table, place[t][k]), made[t][k], table.bytes) != 0;
    }
}
void add(u32 k) {
    MachineRecord m = {};
    for (u32 t = 0; t < kTables; ++t)
        *reinterpret_cast<const void**>(reinterpret_cast<u8*>(&m) + row_tables[t].member) = made[t][k];
    addMachineRows(ownerSlot[k], m);
    for (u32 t = 0; t < kTables; ++t) {
        place[t][k] = -1;
        for (u32 i = 0; i < *row_tables[t].count; ++i)
            if (rowKey(row_tables[t], i) == *reinterpret_cast<const Address*>(made[t][k])) place[t][k] = static_cast<int>(i);
    }
    shown[k] = true;
    observe();
}
void hide(u32 k) {
    shown[k] = false;
    hideRows(ownerSlot[k]);
    observe();
    for (u32 t = 0; t < kTables; ++t)  // still whole behind its first word, for a reader that had found it
        broken += std::memcmp(rowAt(row_tables[t], place[t][k]) + sizeof(Address), made[t][k] + sizeof(Address),
                              row_tables[t].bytes - sizeof(Address)) != 0;
}
void print(const char* what) {
    // Every table alike: its count, and the machines' places.
    for (u32 t = 1; t < kTables; ++t) broken += *row_tables[t].count != *row_tables[0].count;
    std::printf("%s %u:", what, *row_tables[0].count);
    for (u32 k = 1; k < kMachines; ++k) {
        for (u32 t = 1; t < kTables; ++t) broken += shown[k] && place[t][k] != place[0][k];
        std::printf(" %d", shown[k] ? place[0][k] : -1);
    }
    std::printf(" %d\n", broken);
}
alignas(16) u8 room[65536];
int main(int argc, char**) {
    const u32 more = argc > 1 ? kMachines - 1 : 0;
    for (u32 t = 0; t < kTables; ++t)
        for (u32 k = 0; k < kMachines; ++k)
            for (u32 i = 0; i < row_tables[t].bytes; ++i) made[t][k][i] = static_cast<u8>(1 + k * 40 + (i + t) % 40);
    for (u32 t = 0; t < kTables; ++t) std::memcpy(const_cast<void*>(*row_tables[t].rows), made[t][0], row_tables[t].bytes);
    u8* at = room + machineTableBytes(more, more);
    machineTablesStart(room, more, more);
    if (!more) {  // a start with synths alone leaves the tables only machines add to as startup built them
        std::printf("%d %d %d\n", machineTableBytes(0, 0) == 0, sdk_drum_kits == built_sdk_drum_kits, sdk_players == built_sdk_players);
        return 0;
    }
    for (u32 i = 0; i < kSynthTables; ++i) extend(at, row_tables[i], *row_tables[i].count + more);
    std::printf("%d %d\n", at <= room + sizeof room, sdk_player_count);
    started = shown[0] = true;
    add(1); add(2); add(3); print("three join");
    hide(2); print("the second hides");
    add(4); print("its place is not taken yet");
    freeRows(ownerSlot[2]); print("free");
    add(2); print("back in it");
    hide(4); freeRows(ownerSlot[4]); print("the last one leaves");
    hide(1); freeRows(ownerSlot[1]); print("the first leaves");
    add(4); print("another takes its place");
    hide(3); hide(2); freeRows(ownerSlot[2]); print("a hidden one last");
    freeRows(ownerSlot[3]); print("then free");
    hide(4); freeRows(ownerSlot[4]); print("none");
}
'''

ENTRY_HARNESS = r'''#include <cstdio>
#include <opxy/types.hpp>
using opxy::u32;
typedef __UINTPTR_TYPE__ Address;
#include "section.cpp"
template <class F, class Shared> void written() {
    EntryPoint<F> e;
    e.write(reinterpret_cast<Shared>(static_cast<Address>(0x12345678)), 0x10003);
    for (const opxy::u16 half : e.code) std::printf("%02x%02x", half & 255, half >> 8);
    std::printf("\n");
}
int main() {
    written<int(), int (*)(u32)>();
    written<int(u32), int (*)(u32, u32)>();
    written<int(u32, u32), int (*)(u32, u32, u32)>();
    written<int(u32, u32, u32), int (*)(u32, u32, u32, u32)>();
}
'''


VOICES_HARNESS = r'''#include <cstdio>
#include <opxy/types.hpp>
typedef opxy::u32 u32;
typedef void* (*Factory)(u32, u32);
typedef int (*Render)(void*, opxy::i32*, const opxy::i32*);
namespace opxy { const u32 block_frames = 64; }
namespace opxy { namespace platform { struct { const void* pointer() const { return nullptr; } } kVoiceDefaultMethod; } }
namespace loaded { struct Machine {}; void* factory(Machine& m, u32) { return &m; } }
struct Slot { bool active, effect, kit; Factory ownFactory; loaded::Machine* machine; };
Slot slots[2] = {{}, {false, false, true, nullptr, nullptr}};
void* waitingEffect(u32, u32 storage) { return reinterpret_cast<void*>(static_cast<__UINTPTR_TYPE__>(storage)); }
const u32 slot_count = 2;
#include "section.cpp"
bool isKit(const Slot& s) { return s.kit; }
u32 asked[2];
void* own(u32 index, u32 track) { asked[0] = index; asked[1] = track; return asked; }
int main() {
    typedef int (*DrumRender)(void*, opxy::i32*, const void*, const void*);
    for (u32 k = 0; k < 2; ++k) {
        void* const voice = factoryOf(5, 3, k);
        const void* const* const methods = *static_cast<const void* const* const*>(voice);
        opxy::i32 block[65];
        for (opxy::i32& sample : block) sample = 7;
        if (k) reinterpret_cast<DrumRender>(const_cast<void*>(methods[3]))(voice, block, nullptr, nullptr);
        else reinterpret_cast<Render>(const_cast<void*>(methods[2]))(voice, block, nullptr);
        std::printf("%d %d %d %d\n", block[0], block[63], block[64], methods[2] == methods[3]);
    }
    slots[0].effect = true;  // it is asked with a send's storage
    std::printf("%d\n", factoryOf(480, 0, 0) == waitingEffect(0, 480));
    slots[1].active = true;
    slots[1].ownFactory = &own;
    const bool given = factoryOf(5, 3, 1) == asked;
    std::printf("%d %u %u\n", given, asked[0], asked[1]);
    // A synth that rests: a new note gets the silent object, while those that sound still find their machine.
    static loaded::Machine pool;
    slots[0] = {}, slots[0].machine = &pool;
    void* const quiet = factoryOf(5, 3, 0);
    slots[0].active = true;
    void* const sounds = factoryOf(5, 3, 0);
    slots[0].active = false;
    std::printf("%d %d\n", quiet != &pool && factoryOf(5, 3, 0) == quiet, sounds == &pool);
}
'''

SPLICE_HARNESS = r'''#include <cstdio>
#include <cstring>
typedef unsigned int u32;
#include "section.cpp"
int main(int, char** argv) {
    char to[256] = {};
    std::strcpy(to, argv[1]);
    const bool found = spliceList(to, static_cast<u32>(std::strlen(to)), argv[2], argv[3], static_cast<u32>(std::strlen(argv[3])));
    std::printf("%d %s", found, to);
}
'''

REGISTER_AGAIN_HARNESS = r'''#include <cstdio>
typedef unsigned int u32;
namespace contract { const u32 Engines = 0, Extensions = 4; }
struct Record { u32 page; };
struct Made { void (*register_screen)(); };
struct Slot { bool running; const Made* made; Record record; u32 pool; };
Slot slots[4];
void ownPage() { std::printf("own "); }
// Stock refuses a page it already has: its own (2) here.
int registerPage(u32 k) { return slots[k].record.page == 2 ? 0 : (std::printf("page "), 1); }
int registerRecord(Slot&) { std::printf("record"); return 1; }
#include "section.cpp"
int main() {
    const Made own = {&ownPage}, stock_page = {nullptr};
    slots[0] = {true, &own, {180}};
    slots[1] = {true, &stock_page, {2}};
    slots[2] = {false, nullptr, {181}};
    slots[3] = {false, nullptr, {0}, contract::Extensions};  // has no page
    for (u32 k = 0; k < 4; ++k) { guiReregister(k); std::printf("\n"); }
}
'''

SAMPLE_SCREEN_HARNESS = r'''#include <cstdio>
#include "MachineRecord.hpp"
typedef opxy::u32 u32;
namespace contract { const u32 Engines = 0, Effects = 1; }
#include "ModNumbers.hpp"
struct Slot { bool running; u32 pool; const opxy::platform::MachineRecord* made; const char* id; };
Slot slots[4];
const u32 slot_count = 4;
u32 value(const void* p) { return static_cast<u32>(reinterpret_cast<__UINTPTR_TYPE__>(p)); }
#include "section.cpp"
int is_ready = 1;
int ready() { return 1; }
int screen_ready() { return is_ready; }
int main() {
    opxy::platform::MachineRecord own = {}, stock_page = {};
    own.ready = stock_page.ready = &ready;
    own.screen_ready = &screen_ready;
    own.screen_page = reinterpret_cast<decltype(own.screen_page)>(180);
    slots[0] = {true, contract::Engines, &own, ""};
    slots[1] = {true, contract::Effects, &own, ""};
    slots[2] = {true, contract::Engines, &stock_page, ""};
    slots[3] = {false, contract::Engines, nullptr, ""};  // refused, or not agreed yet
    for (u32 k = 0; k < 5; ++k) std::printf("%u ", sdkLoaderSampleScreen(0x10000 + k));
    is_ready = 0;
    std::printf("%u %u", sdkLoaderSampleScreen(0x10000), sdkLoaderSampleScreen(0));
}
'''

WAV_HARNESS = r'''#include <cstdio>
#include <cstring>
typedef unsigned u32;
namespace opxy { typedef int i32; namespace platform { struct InterruptsMasked { InterruptsMasked() {} }; } }
struct File { long at; };
File files[20];
u32 opened;
// "real" is a file of its own; "k:at" is in the .xymod of slot k.
File* fileOpen(const char* path, const char*) { return std::strcmp(path, "real") ? nullptr : &files[opened++]; }
void fileClose(File*) { --opened; }
bool contentFile(const char* path, u32& k, u32& at, u32& bytes) { return std::sscanf(path, "%u:%u", &k, &at) == 2 && (bytes = 100); }
int seek(void* file, opxy::i32 offset, u32 from) { long& at = static_cast<File*>(file)->at; at = from ? at + offset : offset; return 0; }
File* openAt(u32, u32 at) { File* const f = &files[opened++]; f->at = at; return f; }
template <class F> F* stock(int) { return &seek; }
#define OPXY_STOCK(name) 0
#include "section.cpp"
int main() {
    void* const real = sdkLoaderWavOpen("real", "rb");
    void* const a = sdkLoaderWavOpen("0:1000", "rb");
    void* const b = sdkLoaderWavOpen("1:2000", "rb");
    void* const all[] = {real, a, b};
    for (void* f : all) {
        sdkLoaderWavSeek(f, 44, 0);
        std::printf("%ld ", static_cast<File*>(f)->at);
        sdkLoaderWavSeek(f, 6, 1);
        std::printf("%ld ", static_cast<File*>(f)->at);
    }
    opened = 1;  // a's file, used again for a file of its own
    void* const again = sdkLoaderWavOpen("real", "rb");
    sdkLoaderWavSeek(again, 44, 0);
    std::printf("%d %ld %d ", again == a, static_cast<File*>(again)->at, sdkLoaderWavOpen("none", "rb") == nullptr);
    u32 n = 0;
    for (opened = 3; opened < 20 && sdkLoaderWavOpen("0:8", "rb"); ) ++n;
    std::printf("%u %u", n, opened);
}
'''


BYPASS_HARNESS = r'''#include <cstdio>
#include <opxy/types.hpp>
namespace opxy { namespace platform { void barrier() {} } }
opxy::u32 sdk_drum_send_kit_count, sdk_track_stage_count, sdk_mixer_bypass;
struct { const void *page, *player; } sdk_extension_parts;
opxy::u32 tape;
opxy::u32 sdkTapeNumber() { return tape; }
bool linked = true;
bool extensionsLinked() { return linked; }
#include "section.cpp"
void show() { setMixerBypass(); std::printf("%u ", sdk_mixer_bypass); }
int main() {
    show();
    sdk_track_stage_count = 1; show();
    sdk_drum_send_kit_count = 1; show();
    sdk_track_stage_count = 0; show();
    sdk_drum_send_kit_count = 0; show();
    sdk_extension_parts.page = "page"; show();
    sdk_extension_parts.page = nullptr; sdk_extension_parts.player = "player"; show();
    sdk_extension_parts.player = nullptr; show();
    linked = false; sdk_extension_parts.page = "code"; show();
    tape = 9; show();                             // it takes the stages' calls without a stage row
    tape = 0; show();
}
'''

WAITING_HARNESS = r'''#include <cstdio>
#include <opxy/types.hpp>
typedef opxy::u32 u32; typedef __UINTPTR_TYPE__ Address;
template <class F> F function(const void* p) { return reinterpret_cast<F>(const_cast<void*>(p)); }
struct Slot { bool running; void* (*ownFactory)(Address, u32); };
Slot slots[1];
const u32 slot_count = 1;
#define OPXY_STOCK_AT(name, address) const u32 name = 0x##address
u32 current[16];  // stock's effect numbers
const void* atAddress(u32 at) { return &current[(at - 0x8404cb38) / 4]; }
#include "ModNumbers.hpp"
#include "section.cpp"
struct Echo { const void* const* vtable; u32 send; };
void echo_init(void* self, u32 send) { static_cast<Echo*>(self)->send = send; }
void echo_process(void* self, opxy::i32* left, opxy::i32*, const opxy::i32* parameters) {
    left[0] = parameters[0] + static_cast<opxy::i32>(static_cast<Echo*>(self)->send);
}
const void* const echo_vtable[8] = {nullptr, nullptr, nullptr, nullptr, reinterpret_cast<const void*>(&echo_process),
                                    reinterpret_cast<const void*>(&echo_init), nullptr, nullptr};
void* echo(Address storage, u32) {
    Echo* const o = reinterpret_cast<Echo*>(storage);
    o->vtable = echo_vtable;
    o->send = 0;
    return o;
}
alignas(8) unsigned char storage[480];
int main(int argc, char**) {
    slots[0].ownFactory = &echo;
    // The GUI role can name an effect before this role knows its slots.
    void* const o = waitingEffect(argc > 1 ? kUnknownSlot : 0, reinterpret_cast<Address>(storage));
    current[15] = opxy::platform::kFirstModNumber;
    // As stock's mixer calls it: the vtable is read from the object each block.
    const auto entry = [&](int i) { return (*static_cast<const void* const* const*>(o))[i]; };
    opxy::i32 left[64] = {7}, right[64] = {8}, parameters[8] = {100};
    const auto block = [&] {
        function<void (*)(void*, opxy::i32*, opxy::i32*, const opxy::i32*)>(entry(4))(o, left, right, parameters);
        std::printf("%d %d %d\n", left[0], right[0], entry(4) == echo_vtable[4]);
    };
    function<void (*)(void*, u32)>(entry(5))(o, 15);
    std::printf("%d\n", function<opxy::i32 (*)(void*, const opxy::i32*)>(entry(7))(o, parameters) == 0x7fffffff);
    block();
    slots[0].running = true;
    block();
    block();
}
'''


PLAYER_HARNESS = r'''#include <cstdio>
#include <cstring>
#include "Players.hpp"
#include "MachineRecord.hpp"
using opxy::u32; using opxy::u8; using opxy::platform::Address;
template <class F> F function(const void* p) { return reinterpret_cast<F>(const_cast<void*>(p)); }
const u32 kSlots = 3;
struct Slot {
    u32 number, page; const char* id; char name[16]; bool running; const opxy::platform::MachineRecord* made;
    const opxy::platform::Player* player;
};
Slot slots[kSlots] = {{70, 180, "karplus", "karplus", false, nullptr, nullptr}, {7, 181, "chords", "chords", false, nullptr, nullptr},
                 {9, 182, "gone", "gone", false, nullptr, nullptr}};
const u32 slot_count = 3;
void sdkPlayerBecome(void* object, const opxy::platform::Player* player) {
    *static_cast<const void* const**>(object) = player->vtable;
}
// Two tracks: each one's object, and the State it keeps of a player that left it (its type).
struct Object { const void* const* vtable; alignas(8) unsigned char state[2048]; };
Object objects[2];
alignas(8) unsigned char kept[2][2048];
u32 kept_type[2] = {};
namespace opxy { namespace platform {
void* player_state(void* object) { return static_cast<Object*>(object)->state; }
void* player_object(u32 track, const void* const* vtable) {
    return track < 2 && objects[track].vtable == vtable ? &objects[track] : nullptr;
}
void player_keep_state(void* object, u32 type) {
    const int track = object == &objects[1];
    kept_type[track] = type;
    std::memcpy(kept[track], player_state(object), sizeof kept[track]);
}
const u32 kTracks = 2;
void maestro_reset(void*) {}
void maestro_all_off(void*) { std::printf("all off\n"); }
void track_call(u32 track) { std::printf("stock %u\n", track); }
template <class F> F* stock(Address);
template <> void (*stock<void(void*)>(Address a))(void*) { return a == kMaestroAllOff ? &maestro_all_off : &maestro_reset; }
template <> void (*stock<void(u32)>(Address))(u32) { return &track_call; }
bool player_kept(u32 track, u32 type, const void** state, const i32** words) {
    *words = nullptr;
    *state = track < 2 && type == kept_type[track] ? kept[track] : nullptr;
    return *state != nullptr;
}
void* player_kept_install(u32 track, u32 type) {
    std::printf("install %u %u\n", track, type);
    kept_type[track] = type;
    return std::memset(kept[track], 0, sizeof kept[track]);
}
}}
// The project service's answers: these States are in no track's slot, and it spilled nothing.
u32 sdk_player_state_track(const void*) { return 2; }
const opxy::u8* sdk_player_project_spilled(u32, u32, u32, u32*) { return nullptr; }
#include "entry_points.hpp"
struct EntryPoints {
    EntryPoint<const opxy::platform::Player*()> player;
    EntryPoint<u32(const void*, u8*, u32)> waitingSave;
    EntryPoint<bool(void*, const u8*, u32)> waitingLoad;
};
EntryPoints entries[kSlots];
#include "section.cpp"
u32 own_save(const void* state, opxy::u8* out, u32) { *out = *static_cast<const opxy::u8*>(state); return 1; }
bool own_load(void* state, const opxy::u8* in, u32 size) { *static_cast<opxy::u8*>(state) = in[0]; return size == 3; }
const opxy::platform::PlayerSaved own_saved = {"chords", &own_save, &own_load};
u32 own_press(void*, u32 note, u32, u32, u32 velocity) { return note + velocity; }
u32 own_active(void*) { return 5; }
u32 own_takes(void*) { return 1; }
const void* own_table[16];
opxy::platform::Player own_player = {};
const opxy::platform::Player* own() { return &own_player; }
int ready() { return 1; }
int main() {
    own_table[4] = reinterpret_cast<const void*>(&own_takes);
    own_table[5] = reinterpret_cast<const void*>(&own_press);
    own_table[11] = reinterpret_cast<const void*>(&own_active);
    own_player.vtable = own_table;
    const opxy::platform::PlayerEntry entry = {&own};
    opxy::platform::MachineRecord made = {};
    made.player = &entry;
    WaitingPlayer all[kSlots] = {};
    WaitingPlayer* const rows = all + 1;  // the first slot is no player's
    waiting_players = all;
    for (u32 k = 0; k < kSlots; ++k) {
        entries[k].player.write(&playerAt, k);
        entries[k].waitingSave.write(&waitingSave, k), entries[k].waitingLoad.write(&waitingLoad, k);
    }
    waitForPlayer(1, &ready);
    waitForPlayer(2, &ready);
    for (u32 k = 1; k < kSlots; ++k) {
        const opxy::platform::Player* const p = entries[k].player.at()();
        std::printf("%u %s %u %d ", p->type(), p->name, static_cast<u32>(reinterpret_cast<Address>(p->page)), p->page_ready());
    }
    std::printf("\n");
    objects[0].vtable = rows[0].player.vtable, objects[1].vtable = rows[1].player.vtable;
    const auto entryOf = [&](int k, int i) { return objects[k].vtable[i]; };
    const auto line = [&](int k) {
        const u32 type = entryOf(k, 2) ? function<u32 (*)(void*)>(entryOf(k, 2))(&objects[k]) : 0;
        const u32 active = function<u32 (*)(void*)>(entryOf(k, 11))(&objects[k]);
        const u32 taken = function<u32 (*)(void*, u32, u32, u32, u32)>(entryOf(k, 5))(&objects[k], 60, 0, 0, 100);
        const u32 takes = function<u32 (*)(void*)>(entryOf(k, 4))(&objects[k]);
        std::printf("%u %u %u %u %d\n", type, active, takes, taken, objects[k].vtable == own_table);
    };
    line(0), line(1);
    slots[1].made = &made;
    slots[1].player = made.player->player();  // as placeMachine copies it (placedPlayer)
    slots[1].running = true;
    std::printf("%d\n", entries[1].player.at()() == &own_player);
    line(0), line(1);
    for (u32 i = 0; i < 16; ++i) std::printf("%x ", static_cast<u32>(reinterpret_cast<Address>(rows[1].table[i])));
    // What a project saved for each player: kept as it is for one that is not there, and given to the other's load.
    const opxy::u8 bytes[3] = {5, 6, 7};
    opxy::u8 out[opxy::player::project_state_bytes] = {};
    const opxy::platform::PlayerSaved* const saved = rows[1].player.saved;
    std::printf("\n%s %d", saved->id, saved->load(objects[1].state, bytes, 3));
    std::printf(" %u", saved->save(objects[1].state, out, sizeof out));
    std::printf(" %d %u %d\n", std::memcmp(out, bytes, 3), saved->save(objects[1].state, out, 2),
                saved->load(objects[1].state, out, sizeof out + 1));
    own_player.saved = &own_saved;
    own_player.type_id = reinterpret_cast<const char*>(static_cast<Address>(7));
    rows[0].player.saved->load(objects[0].state, bytes, 3);
    objects[0].vtable = rows[0].player.vtable;
    line(0);  // left to giveSavedStates
    kept_type[1] = 7;
    std::memcpy(kept[1], objects[0].state, sizeof kept[1]);
    giveSavedStates(1);
    std::printf("%u %u %u %u", kept[0][0], kept[0][4], kept[1][0], kept[1][4]);
    std::printf(" %u\n", saved->save(objects[1].state, out, sizeof out));
    kept_type[1] = 0;
    function<void (*)(void*)>(rows[1].table[7])(&objects[1]);  // its reset keeps them for the track
    std::printf("%u %u\n", kept_type[1], kept[1][4]);
    // With a big room's banks it keeps up to its room: what a State holds there, the rest in a bank (a State outside a
    // track's slot: the copy's bank, after the two tracks').
    static opxy::u8 block[3 * 1024], big[3001], back[3001];
    for (u32 i = 0; i < sizeof big; ++i) big[i] = static_cast<opxy::u8>(i * 7);
    rows[1].block = rows[1].banks = block, rows[1].room.bytes = 3000, rows[1].tail = 3000 - 2044;
    const int fits = saved->load(objects[1].state, big, 3000);
    const u32 again = saved->save(objects[1].state, back, sizeof back);
    const int same = std::memcmp(back, big, 3000), banked = std::memcmp(block + 2 * 956, big + 2044, 956);
    const int over = saved->load(objects[1].state, big, 3001);
    std::printf("%d %u %d %d %d %u\n", fits, again, same, banked, over, saved->save(objects[1].state, back, 2999));
}
'''


ROOM_HARNESS = r'''#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include "LoadContract.hpp"
#include "LoadWanted.hpp"
#include "ModNumbers.hpp"
using opxy::u32;
using opxy::u8;
namespace contract = opxy::platform::contract;
namespace opxy { namespace platform { inline void barrier() {} const u32 kFirstModPage = 0x10000; }}
using Address = std::uintptr_t;
namespace {
struct Slot { char id[contract::kIdBytes], name[16]; u32 number, page, counted, countedGui, off; bool placed; };
Slot* slots;
u32 slot_count, planned_count, slot_room, slot_block_bytes, saved_count, left_count, *left_reason;
char (*left_out)[contract::kIdBytes];
contract::Held* saved_numbers;
bool audio_role;
u32 room, refused, heap;  // what the tables may take, the smallest block the heap refuses, and what it gave
bool full;
bool fullMemory() { return full; }
u32 guiBudget() { return 2 * room; }  // they get half
u32 player_rooms_apart, live_count, live[1];
struct SlotRoom { u32 planned, missing, left, saved; };
struct SlotTables { char *records, *extensions; u8* marks; int synths, companions, machines; u32 end; };
// 100 bytes a slot, 60 one that isn't here, 24 an ID left out: more on the GUI processor's.
SlotTables slotsLay(u32 at, const SlotRoom& r, bool gui) {
    static struct { Slot all[2000]; char ids[1000][contract::kIdBytes]; u32 why[1000]; contract::Held numbers[1]; } made[2];
    auto& m = made[!r.planned && r.missing];
    slots = m.all, left_out = m.ids, left_reason = m.why, saved_numbers = m.numbers;
    return {{}, {}, {}, 0, 0, 0, at + (gui ? 100 : 60) * r.planned + 60 * r.missing + 24 * r.left};
}
void* heapKeep(u32 bytes) {
    if (bytes >= refused) return nullptr;
    heap += bytes;
    return reinterpret_cast<void*>(Address(8));
}
u32 alignUp(u32 n, u32) { return n; }
void clear(u32, u32) {}
u32 tableRows(u32 n) { return n; }
void sdk_machine_tables() {}
void tablesStart(int, u32) {}
void companionsStart(int, u32) {}
void machineTablesStart(int, u32, u32) {}
void entriesStart(u32) {}
void startRecords(char*) {}
void sdkExtensionsGrow(char*, u32) {}
u32 sdkExtensionsBuiltIn() { return 0; }
struct { u32 silence, slots; } newest, wants;
void* page_objects;
void* sdk_mod_pages;
u8* sdk_mod_marks;
u32 sdk_mod_page_count, sdk_mod_mark_count;
template <class... T> u32 put(T...) { return 0; }
void emit(u32) {}
u32 packageCrc(const char*) { return 7; }
u32 manifests;
void readManifest(u32 k) { manifests += !std::strcmp(slots[k].id, slots[k].name) && !slots[k].off; }
#include "section.cpp"
}
int main() {
    static contract::Start o;
    static contract::Id enabled[1000];
    static contract::Skip skipped[1];
    o.enabled = enabled, o.skipped = skipped;
    std::strcpy(o.held[0].id, "small"), o.heldCount = 1;
    for (u32 k = 0; k < 1000; ++k) std::snprintf(o.enabled[k].id, sizeof o.enabled[k].id, "m%03u", k);
    std::strcpy(o.skipped[0].id, "m999"), o.skipped[0].crc = 7, o.skippedCount = 1;
    // The mods, the room for the tables and the first block the heap refuses.
    const u32 starts[][3] = {{0, 100000, ~0u}, {600, 100000, ~0u}, {1000, 100000, ~0u}, {1000, 10, ~0u}, {1000, 100000, 60000},
                             {1000, 100000, 9}};
    for (const auto& s : starts)
        for (const bool audio : {true, false}) {
            audio_role = audio, o.enabledCount = s[0], room = s[1], refused = s[2];
            slot_count = planned_count = slot_room = slot_block_bytes = left_count = saved_count = heap = manifests = 0;
            startSlots(o);
            std::printf("%s %u+%u left %u", audio ? "audio" : "gui", slot_count, slot_room - slot_count, left_count);
            if (left_count) std::printf(" %s %u..%s %u", left_out[0], left_reason[0], left_out[left_count - 1], left_reason[left_count - 1]);
            std::printf(" fits %d counts %d%s\n", heap <= room + 8, heap == slot_block_bytes, manifests == slot_count ? "" : " unread");
        }
    refused = ~0u, slot_room = 0, left_count = 1, saved_count = 1;
    o.enabledCount = 1, room = 10;
    startSlots(o);
    missingTake();
    std::printf("asked %d %s %s\n", slot_room == kMissingSlots, left_out[0], saved_numbers[0].id);
    // What a processor's budget holds: a loaded mod, and this processor's tables in standard memory.
    slots[0].placed = true, slots[0].counted = 10, slots[0].countedGui = 20, live_count = 1, player_rooms_apart = 5;
    slot_block_bytes = 1000;
    for (const bool f : {false, true})
        for (const bool audio : {false, true}) full = f, audio_role = audio, std::printf("%u %u ", countedNow(false), countedNow(true));
    std::printf("%u\n", tablesRoom());
}
'''


OWN_HARNESS = r'''#include <cstdio>
typedef unsigned u32;
typedef __UINTPTR_TYPE__ Address;
struct Entry { u32 k; void write(const char*, u32 slot) { k = slot; } };
struct EntryPoints { Entry player, waitingSave, waitingLoad, factory, ready, recordReady, name, format, controlReset, control, controlSave, controlLoad; };
EntryPoints entries[6];
const char playerAt = 0, waitingSave = 0, waitingLoad = 0, factoryOf = 0, readyOf = 0, recordReadyOf = 0, nameOf = 0, formatOf = 0,
           controlResetFor = 0, controlFor = 0, controlSaveFor = 0, controlLoadFor = 0;
const u32 kUnknownSlot = 99;
u32 value(const char* at) { return static_cast<u32>(at - reinterpret_cast<const char*>(entries)); }
void sdkLoaderSync(u32 first, u32 end) {
    std::printf("flushed %u to %u with %u and %u written\n", first, end / static_cast<u32>(sizeof(EntryPoints)), entries[3].controlLoad.k, entries[4].controlLoad.k);
}
#include "section.cpp"
int main() { entriesStart(4); }
'''


MISSING_HARNESS = r'''#include <cstdio>
#include <cstring>
#include "LoadManifest.hpp"
#include "ModNumbers.hpp"
#include "ProjectCompanion.hpp"
using opxy::u32;
namespace contract = opxy::platform::contract;
namespace opxy { namespace platform { inline void barrier() {} }}
namespace {
struct Slot { char id[opxy::platform::kModIdBytes + 1], name[16]; u32 number, page, pool, off, reason, namedAt; bool effect; };
Slot slots[700];
u32 slot_count = 3, slot_room, planned_count = 3, rows, left_count = 1, left_reason[2] = {19};
char left_out[2][contract::kIdBytes] = {"late"};
bool audio_role, status_due;
struct Placed {};
void prepareSlot(u32, Placed&, u32&) {}
int startPage(u32) { return 1; }
void missingTake() { slot_room = sizeof slots / sizeof *slots; }
void addCompanion(const Slot&) { ++rows; }
void addPlayer(u32) {}
struct { char name[32]; } mod_records[sizeof slots / sizeof *slots];
bool packageInstalled(const char* id, const void*) { return !std::strcmp(id, "here"); }
const char* const kWhy[32] = {};
u32 put(u32, const char*) { return 0; }
u32 put(u32, u32) { return 0; }
void emit(u32) {}
contract::Held saved_numbers[2] = {};
const u32 saved_count = 2;
const contract::Fixed kFixedNumbers[] = {{"oldkit", contract::Engines, 45}};
const u32 kTakenNumbers[3][8] = {{1u << 18}};
u32 open_project[256], opened, kept_type;  // what each pattern of the open project names, and a player a track keeps
bool all_kept;  // a track keeps something of each player there is
bool playerKept(u32 type) { return all_kept || type == kept_type; }
#define OPXY_STOCK_AT(name, address) const u32 name = 0x##address
const u32 kOpenProject = 0;
u32 clip_kind, clip[14];  // stock's clipboard
u32 stockWord(u32 at) { return at == kOpenProject ? opened : at == 0x8409fa2c ? clip_kind : 0; }
const void* atAddress(u32 at) { return at == 0x84ffd208 ? clip : open_project; }
template <class Each> void eachPattern(const void*, const Each& each) { for (u32 i = 0; i < 256; ++i) each(i % 16, &open_project[i]); }
template <class Each> void eachNamed(u32, const u32* block, const Each& each) { if (*block - 0x10000 < slot_count) each(*block - 0x10000); }
#include "section.cpp"
void ask(const char* what, u32 number) { std::printf("%s %#x\n", what, number); }
u32 named(u32 pool, const char* id, const char* name = nullptr) {
    return sdkLoaderNumber(pool, id, name);
}
void unlisted(const char* what, u32 number) {
    const u32 here = sdkLoaderUnlisted(contract::Engines, number);
    std::printf("%s %#x %s\n", what, here, slots[here - 0x10000].id);
}
int main(int argc, char**) {
    std::strcpy(slots[0].id, "first"), slots[0].pool = contract::Engines;
    std::strcpy(slots[1].id, "one"), std::strcpy(slots[2].id, "two");
    slots[1].pool = slots[2].pool = contract::Players;
    for (u32 k = 0; k < sizeof slots / sizeof *slots; ++k) slots[k].number = 0x10000 + k;  // as slotsTake gives them
    std::strcpy(saved_numbers[0].id, "karplus"), saved_numbers[0].pool = contract::Engines, saved_numbers[0].number = 36;
    std::strcpy(saved_numbers[1].id, "wrong"), saved_numbers[1].pool = contract::Engines, saved_numbers[1].number = 18;  // stock's
    ask("first", named(contract::Engines, "first"));
    ask("two", named(contract::Players, "two"));
    ask("gone", named(contract::Engines, "gone", "Long Gone"));
    ask("gone", named(contract::Engines, "gone"));
    ask("gone as an effect", named(contract::Effects, "gone"));
    unlisted("state.json", 36);
    unlisted("fixed", 45);
    ask("taken", sdkLoaderUnlisted(contract::Engines, 18));
    ask("not known", sdkLoaderUnlisted(contract::Engines, 77));
    ask("another session's", sdkLoaderUnlisted(contract::Engines, 0x10000));
    named(contract::Players, "here");
    named(contract::Engines, "late");
    const char* const longest = "a-long.mod_id-xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx1";
    ask("long", named(contract::Engines, longest, "A \"long\" name"));
    ask("long", named(contract::Engines, longest));
    for (u32 k = 3; k < 10; ++k)
        std::printf("%u %s, %s, %s\n", slots[k].off, slots[k].id, slots[k].name, mod_records[k].name);
    std::printf("left out %u\n", left_count);
    std::printf("rows %u\n", rows + 3);
    // Project after project, each with as many machines that aren't here as it can name: the open one's and the ones of
    // the one on its way keep their slots, and so do a player a track keeps and what a copied pattern names.
    const u32 most[3] = {144, 32, 136};
    static u32 given[256];
    named(contract::Players, "remembered"), kept_type = named(contract::Players, "remembered");
    clip_kind = argc > 1 ? 3 : 1;
    clip[6] = named(contract::Engines, "copied"), clip[13] = named(contract::Players, "copied too");
    u32 wrong = 0;
    for (u32 project = 0; project < 9; ++project) {
        u32 n = 0;
        for (u32 pool = 0; pool < 3; ++pool)
            for (u32 i = 0; i < most[pool] - (pool == contract::Players); ++i) {
                char id[16];
                std::snprintf(id, sizeof id, "m%u_%u_%u", project, pool, i);
                const u32 number = named(pool, id);
                wrong += number < 0x10000 || slots[number - 0x10000].pool != pool || std::strcmp(slots[number - 0x10000].id, id) != 0 ||
                         std::strcmp(slots[number - 0x10000].name, id) != 0 || std::strcmp(mod_records[number - 0x10000].name, id) != 0;
                for (u32 p = 0; p < 256; ++p) wrong += open_project[p] == number && opened;
                if (n < 256) given[n++] = number;
            }
        missing_loaded = missing_asks;  // LoadEntries.hpp sdkLoaderProject
        for (u32 i = 0; i < n; ++i) for (u32 j = 0; j < i; ++j) wrong += given[i] == given[j];
        const auto still = [](u32 number, const char* id) { return !std::strcmp(slots[number - 0x10000].id, id); };
        wrong += !still(kept_type, "remembered") + !still(clip[6], "copied") + !still(clip[13], "copied too");
        if (project % 3 == 0) std::memcpy(open_project, given, sizeof open_project), opened = 1;  // the others don't open
    }
    std::printf("wrong %u of %u\n", wrong, slot_count);
    // With each still in use, one more gets none, and nobody loses a slot. A project on its way uses those it named too.
    static Slot before[sizeof slots / sizeof *slots];
    all_kept = true;
    std::memcpy(before, slots, sizeof slots);
    ask("none free", named(contract::Players, "one more"));
    all_kept = false, missing_loaded = 0;
    ask("none free", named(contract::Players, "one more"));
    for (u32 k = 0; k < slot_room; ++k) wrong += std::strcmp(before[k].id, slots[k].id) != 0;
    std::printf("moved %u of %u\n", wrong, slot_count);
    audio_role = true;
    ask("audio", named(contract::Engines, "first"));
}
'''

OWNER_HARNESS = r'''#include <cstdio>
#include "ModPages.hpp"
using opxy::u32;
namespace contract { enum { Engines, Effects, Players }; }
int sdkLoaderOwned(u32 page);
namespace {
struct { u32 page; } part{1}, sampler{};
struct { u32 pool; bool running, registered; decltype(part)* made; } slots[] = {
    {contract::Engines, true, true, &part}, {contract::Engines, true, true, &sampler},
    {contract::Effects, false, true, nullptr}, {contract::Engines, false, false, nullptr},
    {contract::Players, false, true, nullptr}, {contract::Engines, false, false, nullptr}};
const u32 slot_count = 6;
const void* pageObject(u32 k) { return k == 5 ? nullptr : &slots[k]; }
}
#include "section.cpp"
int main() {
    for (u32 k = 0; k < 7; ++k) std::printf("%d ", sdkLoaderOwned(opxy::platform::kFirstModPage + k));
}
'''


@unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
class RuntimeMachines(unittest.TestCase):
    """The device's own code, cut from its files (loadable_source.py) and run on the host."""

    def program(self, name, harness):
        folder = Path(self.enterContext(tempfile.TemporaryDirectory()))
        text = ''.join(map(section, name.split(', ')))
        (folder / 'section.cpp').write_text(text, encoding='utf-8')
        (folder / 'h.cpp').write_text(harness, encoding='utf-8')
        platform = xymod.ROOT / 'sdk/platform/opxy-1.2.1'
        done = subprocess.run([HOST_CXX, PORTABLE_STD, '-O1', *platform_files.FLAGS, f'-I{xymod.ROOT / "sdk/include"}',
                               *(f'-I{p}' for p in (platform, *platform.iterdir()) if p.is_dir()),
                               f'-I{xymod.ROOT / "tests/fixtures"}', '-o', str(folder / 'h'),
                               str(folder / 'h.cpp')], capture_output=True, text=True)
        self.assertEqual(done.returncode, 0, done.stderr[:2000])
        return lambda *args: subprocess.run([str(folder / 'h'), *args], check=True, capture_output=True, text=True).stdout

    def test_a_fix_up_takes_the_slots_number_or_page(self):
        lines = [line.split() for line in self.program('fix', FIX_HARNESS)().splitlines()]
        for kind, index, reason, got in lines:
            value = {'0': 62, '1': 186}.get(index)
            if value is None:
                self.assertEqual((reason, got), ('14', '0'))
                continue
            value += 0x10002
            self.assertEqual((reason, int(got, 16)), ('0', {'1': value, '2': value & 0xffff, '3': value >> 16}[kind]))

    @unittest.skipUnless(blackfin_compiler(), 'No Blackfin compiler in local/toolchain (set OPXY_TEST_COMPILER)')
    def test_a_slots_functions_are_the_instructions_that_add_the_slot(self):
        written = [bytes.fromhex(line) for line in self.program('entry point', ENTRY_HARNESS)().split()]
        assembler = blackfin_compiler().with_name('bfin-elf-as' + blackfin_compiler().suffix)
        folder = Path(self.enterContext(tempfile.TemporaryDirectory()))
        for args, code in enumerate(written):
            calls = 'JUMP (P2);' if args < 3 else 'LINK 16; [SP + 12] = R3; CALL (P2); UNLINK; RTS;'
            (folder / 'code.s').write_text(f'R{args}.L = 0x0003; R{args}.H = 0x0001; P2.L = 0x5678; P2.H = 0x1234; {calls}\n', encoding='utf-8')
            subprocess.run([assembler, '-mcpu=bf707', folder / 'code.s', '-o', folder / 'code.o'], check=True)
            data = (folder / 'code.o').read_bytes()
            at, size = next((h[4], h[5]) for _at, h in elf_sections(data) if h[2] & 4)  # the code
            self.assertEqual(code, data[at:at + size][:len(code)])
            self.assertFalse(any(data[at + len(code):at + size]))  # NOPs to the section's end

    def test_the_slots_functions_leave_the_data_cache_before_they_run(self):
        # All of them, the ones past the slots too, and once the last is written.
        self.assertEqual(self.program('own functions', OWN_HARNESS)(), 'flushed 0 to 5 with 3 and 99 written\n')

    def test_a_record_is_read_as_far_as_its_minor_version_goes(self):
        # What follows an older, shorter record or table in its image is not taken for the new fields, which read as
        # zero; one that would pass the image's end is refused, as one past the room is.
        got = dict(line.split(': ') for line in self.program('placed record', RECORD_HARNESS)().splitlines())
        self.assertEqual(got.pop('room'), '1 1 1 1')
        words = {0x100: '1 2 3 4', 0x108: '3 4 5 6', 0x10c: '4 5 6 0', 0x110: '5 6 0 0'}
        fields = {0: 2, 1: 2, 2: 3, 4: 3, 5: 4, 9: 4}
        expected = {}
        for at, whole in words.items():
            for minor, n in fields.items():
                if at + 4 * n <= 0x118:  # else it would pass the image's end
                    expected[f'{at:x} {minor}'] = ' '.join(whole.split()[:n] + ['0'] * (4 - n))
        self.assertEqual(got, expected)

    def test_a_machines_rows_come_and_go_under_every_reader(self):
        # The readers run at each word written: a row is whole or empty, no other row moves, a place is taken again
        # only once it is free, and the count is as low as the last row allows. The last number counts faults.
        run = self.program('machine rows', ROWS_HARNESS)
        self.assertEqual(run('machine').splitlines(), [
            '1 1', 'three join 4: 1 2 3 -1 0', 'the second hides 4: 1 -1 3 -1 0', 'its place is not taken yet 5: 1 -1 3 4 0',
            'free 5: 1 -1 3 4 0', 'back in it 5: 1 2 3 4 0', 'the last one leaves 4: 1 2 3 -1 0',
            'the first leaves 4: -1 2 3 -1 0', 'another takes its place 4: -1 2 3 1 0', 'a hidden one last 4: -1 -1 -1 1 0',
            'then free 2: -1 -1 -1 1 0', 'none 1: -1 -1 -1 -1 0'])
        self.assertEqual(run(), '1 1 1\n')

    def test_a_slot_that_rests_is_silent_to_both_renderers_and_an_active_one_gives_the_parts_voices(self):
        # The part's factory gets the note's track too: kits and sample engines keep it.
        run = self.program('silent voices', VOICES_HARNESS)
        self.assertEqual(run().splitlines(), ['0 0 7 0', '0 0 7 1', '1', '1 5 3', '1 1'])

    def test_entries_join_the_list_they_belong_to(self):
        run = self.program('catalog splice', SPLICE_HARNESS)
        lists = '{"engine_types":[{"a":[1,2]}],"fx_types" : [{"n":"x]"}] ,"seq_types":[]}'
        self.assertEqual(run(lists, '"fx_types"', ',{"n":"echo"}'),
                         '1 ' + lists.replace('"x]"}]', '"x]"},{"n":"echo"}]'))
        self.assertEqual(run(lists, '"engine_types"', ',{}'), '1 ' + lists.replace('[1,2]}]', '[1,2]},{}]'))
        self.assertEqual(run(lists, '"none"', 'abc'), f'0 {lists}   ')

    def test_a_later_screen_initializer_registers_every_record_again(self):
        # Its own page, a stock page (which stock would refuse), a slot not running, and an extension.
        self.assertEqual(self.program('register again', REGISTER_AGAIN_HARNESS)().splitlines(),
                         ['own record', 'record', 'page record', ''])

    def test_the_mixer_bypass_follows_what_comes_and_goes(self):
        # Nothing, a track stage, a kit with sends too, the kit alone, nothing, a Drumline page, Sample Studio, nothing;
        # and nothing in a base without the extensions' runtime, whatever is at its parts' address.
        self.assertEqual(self.program('mixer bypass', BYPASS_HARNESS)().split(), list('21002002212'))

    def test_an_effect_takes_its_send_over_once_activated(self):
        # Until then the send's sound and dry level are left alone; the effect is told its send.
        run = self.program('waiting effect', WAITING_HARNESS)
        for named_early in ((), ('early',)):
            self.assertEqual(run(*named_early).splitlines(), ['1', '7 8 0', '115 8 1', '115 8 1'])

    def test_a_loaded_sample_engines_own_screen_is_known_by_its_number(self):
        self.assertEqual(self.program('slot lookup, sample screen', SAMPLE_SCREEN_HARNESS)(), '180 0 0 0 0 0 0')

    def test_a_sample_in_a_package_is_read_from_where_it_starts(self):
        # A seek from the start counts from there, one from the current place doesn't; past 16 open at once, none opens.
        self.assertEqual(self.program('wav reader', WAV_HARNESS)(), '44 50 1044 1050 2044 2050 1 44 1 14 17')

    def test_a_machine_that_is_not_here_gets_a_slot_while_a_project_needs_it(self):
        run = self.program('slot names, missing slots, missing', MISSING_HARNESS)
        self.assertEqual(run().splitlines(), [
            # Three slots of the start, then one for each ID and kind that is asked for, the same one every time.
            'first 0x10000', 'two 0x10002', 'gone 0x10003', 'gone 0x10003', 'gone as an effect 0x10004',
            # A number nobody lists: one from state.json or of old; the firmware's and stock's own; nobody's.
            'state.json 0x10005 karplus', 'fixed 0x10006 oldkit', 'taken 0', 'not known 0', "another session's 0",
            'long 0x10009', 'long 0x10009',
            # Off is why when its file is here; the start's own reason when it left it out. The project's name is shown when
            # a display takes it. Stock's record holds an ID whole or a dash.
            '1 gone, Long Gone, gone', '1 gone, gone, gone', '1 karplus, karplus, karplus', '1 oldkit, oldkit, oldkit',
            '22 here, here, here', '19 late, late, late', f'1 a-long.mod_id-{"x" * 48}1, a-long.mod_id-x, -',
            'left out 0', 'rows 10',
            # However many projects follow each other: never more slots than two can fill, and none that is needed is taken.
            'wrong 0 of 630', 'none free 0', 'none free 0', 'moved 0 of 630', 'audio 0'])
        self.assertIn('wrong 0', run('sound'))  # a copied sound

    def test_the_page_of_a_machine_that_is_not_here_is_painted_under_stocks_popups(self):
        # A part's page, a sampler's part on stock's page, one that is only off, one that isn't here; not a player's, a
        # page without its object, or nobody's.
        self.assertEqual(self.program('page owner', OWNER_HARNESS)(), '1 0 1 1 0 0 0 ')

    def test_as_many_mods_get_a_slot_as_there_is_memory_for(self):
        lines = self.program('missing slots, heap counts, slot room, plan slots', ROOM_HARNESS)().splitlines()
        most = 'left 646 m354 17..m999 24 fits 1 counts 1'  # why the last one is off anyway stays its reason
        self.assertEqual(lines, [
            # Without a mod nobody pays for the machines projects may name that aren't here.
            'audio 0+0 left 0 fits 1 counts 1', 'gui 0+0 left 0 fits 1 counts 1',
            'audio 600+0 left 0 fits 1 counts 1', 'gui 600+627 left 0 fits 1 counts 1',
            # Both processors keep the same ones when there isn't room for all.
            f'audio 354+0 {most}', f'gui 354+627 {most}',
            # Room for none, or a heap that refuses the block: each is left out.
            'audio 0+0 left 1000 m000 17..m999 24 fits 0 counts 1', 'gui 0+0 left 1000 m000 17..m999 24 fits 0 counts 1',
            f'audio 354+0 {most}', 'gui 0+0 left 1000 m000 17..m999 24 fits 1 counts 1',
            'audio 0+0 left 0 fits 1 counts 1', 'gui 0+0 left 0 fits 1 counts 1',
            # The first missing machine a project names brings their slots; what was left out and saved stays known.
            'asked 1 m000 small',
            '10 1025 1010 25 10 25 10 25 16777216'])

    def test_a_track_waits_for_its_player(self):
        lines = self.program('waiting player', PLAYER_HARNESS)().splitlines()
        # Each player's slot has its row, with its type, name and page, whether or not its file is there.
        self.assertEqual(lines[0], '7 chords 181 1 9 gone 182 1 ')
        # Until it is activated an object is not stepped and tells stock it takes no notes, so that a key's release goes
        # to the instrument as its press did. Then its next call ends the held notes and makes it the player's.
        self.assertEqual(lines[1:3], ['7 0 0 0 0', '9 0 0 0 0'])
        self.assertEqual(lines[3:5], ['1', 'all off'])
        lines.pop(4)
        self.assertEqual(lines[4:6], ['7 5 1 160 1', '9 0 0 0 0'])
        # Its other methods are stock Maestro's, as a built-in player's are.
        named = {}
        for path in ('player/Players.hpp', 'player/player_object.cpp.in'):
            text = (xymod.ROOT / 'sdk/platform/opxy-1.2.1' / path).read_text(encoding='utf-8')
            named.update(re.findall(r'OPXY_STOCK_AT\((kMaestro\w+), ([0-9a-f]{8})\)', text))
        # Bytes a project saved go back as they came, or not at all; an object with some keeps waiting for its load.
        self.assertEqual(lines[7], 'gone 1 3 0 0 0')
        self.assertEqual(lines[8], '7 0 0 0 0')
        # Only for the player that is there: its track's object is removed and built again, and a kept copy loaded.
        self.assertEqual(lines[9:13], ['stock 0', 'install 0 7', 'stock 0', 'install 1 7'])
        self.assertEqual(lines[13:15], ['5 0 5 0 3', '9 5'])
        self.assertEqual(lines[15:], ['1 3000 0 0 0 0'])
        table = lines[6].split()
        for i, name in ((0, '00'), (1, '04'), (6, 'Release'), (8, '20'), (9, '24'),
                        (10, 'AllOff'), (12, '30'), (13, 'Step'), (14, '38'), (15, '3c')):
            self.assertEqual(table[i], named['kMaestro' + name], name)


if __name__ == '__main__':
    unittest.main()
