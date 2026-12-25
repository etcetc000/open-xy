"""Packages of any kind but a synth (tooling/loadable/, loadable.cpp.in): a machine's part whose entry is its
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

from machine_fixtures import FOLDER, fixture, machine_at
from tooling import native, platform_files
from tooling.language import PORTABLE_STD
from tooling.loadable import budgets, container, eligible, reference_loader, verifier, xymod
from tooling.pipeline import resolve_toolchain
import loadable_source
from test_divide import blackfin_compiler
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

    def test_they_cover_what_a_machine_of_each_kind_declares(self):
        # Every option of a kit, a sample engine, an effect with its own audio on screen, and a player.
        machines = list(map(fixture, ('probekit16', 'probekit21', 'probekit25', 'probekittone', 'probesample',
                                      'probemeter', 'probepads', 'probeplayer')))
        profile = native.config()
        linked = set(native.active_services(profile, native.LOADER_BASE_USERS))
        for m in machines:
            self.assertLessEqual(set(native.active_services(profile, native.service_users([m]))), linked, m.id)
        options = ('padMix', 'trackEnvelope', 'lifecycle', 'projectState')
        self.assertLessEqual(set(native.active_services(profile, options)), linked)
        # The shared drum editor turns across models for a kit loaded later, as for one built in.
        base = native.Collection(inputs={native.LOADABLE_BASE: True})
        self.assertEqual(native.units.sdk_defines(base), native.units.sdk_defines([fixture('probekit25')]))


class EnabledKinds(unittest.TestCase):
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
        with tempfile.TemporaryDirectory() as temporary, mock.patch.dict(xymod.KINDS, kinds):
            root = Path(temporary)
            shutil.copytree(FOLDER / 'probesample', root / 'probesample')
            source = root / 'probesample/sample.cpp'  # it carries its own sample kernel
            source.write_text('#include <opxy/sample_kernel.hpp>\n' + source.read_text(encoding='utf-8') + KERNEL_USER,
                              encoding='utf-8')
            sample = dataclasses.replace(fixture('probesample'), root=root / 'probesample')
            # Its own audio on screen, without stock's output levels: the table holds nothing for those.
            shutil.copytree(FOLDER / 'probemeter', root / 'probemeter')
            source = root / 'probemeter/display.cpp'
            text = source.read_text(encoding='utf-8').replace('(input.levels.output_left >> 27)', '0')
            source.write_text(text.replace('opxy::draw::WithOutputLevels<opxy::draw::EncoderAudioInput>',
                                           'opxy::draw::EncoderAudioInput'), encoding='utf-8')
            source = root / 'probemeter/definition.json'
            definition = json.loads(source.read_text(encoding='utf-8'))
            del definition['resources']['display']['outputLevels']
            source.write_text(json.dumps(definition), encoding='utf-8')
            meter = machine_at(root / 'probemeter')
            machines = [sample, meter, *map(fixture, ('probefx', 'probecurves', 'probekit16', 'probekit25', 'probekittone',
                                               'probepads', 'probeplayer', 'probetones'))]
            index = native.package_machines(root / 'out', *resolve_toolchain(compiler=blackfin_compiler().parents[1]), machines)
            parts = {p['id']: container.unpack((root / 'out' / p['file']).read_bytes()) for p in index['packages']}
            imports = {id: self.imports(next(d for tag, d, _word in part['sections'] if tag == b'MACH'))
                       for id, part in parts.items()}
        self.assertEqual({p['id']: p['kind'] for p in index['packages']}, {m.id: m.kind for m in machines})
        needs = {id: set(part['manifest']['needs']) for id, part in parts.items()}
        self.assertLessEqual({'service.samples', 'service.octaves', 'service.drums'}, needs['probekit16'])
        self.assertLessEqual({'service.samples', 'service.octaves'}, needs['probesample'])
        self.assertLessEqual({'service.players', 'service.octaves', 'service.track_instrument'}, needs['probepads'])
        self.assertIn('service.telemetry', needs['probemeter'])
        # A file needs the service behind each export it uses, but for a kit's tone offsets: 0 without a player giving any.
        for id, part in parts.items():
            used = {xymod.EXPORTS['services'].get(name) for name in imports[id]} - {None}
            missing = {'tone_voices'} if id == 'probekittone' else set()
            self.assertEqual({service for service in used if 'service.' + service not in needs[id]}, missing, id)

    def test_the_builder_reads_the_same_kinds(self):
        text = (xymod.ROOT / 'builder/core.mjs').read_text(encoding='utf-8')
        listed = text.split('export const LOADABLE_KINDS = [')[1].split(']')[0]
        self.assertEqual([kind.strip(" '") for kind in listed.split(',')], list(xymod.KINDS))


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
namespace opxy { namespace platform { void barrier() {} } }
#define TABLE(T, name, count) static T built_##name[2]; const T* name = built_##name; u32 count = 1;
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
TABLE(ControlMachine, sdk_control_machines, sdk_control_machine_count)
u32 runtime_rows = 2;
#include "section.cpp"
alignas(16) u8 room[65536];
template <class T> const T* row(int byte) {
    static T made;
    std::memset(static_cast<void*>(&made), byte, sizeof made);
    return &made;
}
template <class T> void show(const char* name, const T* table, const T* built, u32 count) {
    std::printf("%s %u %d %d\n", name, count, table == built, count > 1 ? *reinterpret_cast<const u8*>(table + 1) : 0);
}
int main(int argc, char**) {
    const u32 more = argc > 1 ? 1 : 0;
    machineTablesStart(room, more);
    MachineRecord m = {};
    m.controls = row<SynthControls>(1);
    m.kit = row<DrumKit>(2);
    m.stage = row<opxy::platform::track_stage::Stage>(3);
    addMachineRows(m);
    std::printf("%d %d\n", machineTableBytes(more) <= sizeof room, machineTableBytes(0) == 0);
#define SHOW(name, count) show(#name, name, built_##name, count);
    SHOW(sdk_synth_controls, sdk_synth_control_count)
    SHOW(sdk_lfo_machines, sdk_lfo_machine_count)
    SHOW(sdk_drum_kits, sdk_drum_kit_count)
    SHOW(sdk_track_stages, sdk_track_stage_count)
    SHOW(sdk_players, sdk_player_count)
    if (!more) return 0;
    // A second machine's kit row, then the first machine's rows taken out again.
    MachineRecord other = {};
    static DrumKit kit;
    std::memset(static_cast<void*>(&kit), 4, sizeof kit);
    other.kit = &kit;
    addMachineRows(other);
    removeMachineRows(m);
    SHOW(sdk_synth_controls, sdk_synth_control_count)
    SHOW(sdk_drum_kits, sdk_drum_kit_count)
    SHOW(sdk_track_stages, sdk_track_stage_count)
}
'''

VOICES_HARNESS = r'''#include <cstdio>
#include <opxy/types.hpp>
typedef opxy::u32 u32;
typedef void* (*Factory)(u32, u32);
typedef int (*Render)(void*, opxy::i32*, const opxy::i32*);
namespace opxy { const u32 block_frames = 64; }
namespace opxy { namespace platform { struct { const void* pointer() const { return nullptr; } } kVoiceDefaultMethod; } }
namespace loaded { struct Machine {}; void* factory(Machine&, u32) { return nullptr; } }
struct Slot { loaded::Machine* active; bool running, effect, kit; Factory ownFactory; };
Slot slots[2] = {{}, {nullptr, false, false, true, nullptr}};
void* waitingEffect(u32, u32 storage) { return reinterpret_cast<void*>(static_cast<__UINTPTR_TYPE__>(storage)); }
const u32 slot_count = 2;
#include "section.cpp"
bool isKit(const Slot& s) { return s.kit; }
u32 asked[2];
void* own(u32 index, u32 track) { asked[0] = index; asked[1] = track; return asked; }
int main() {
    typedef int (*DrumRender)(void*, opxy::i32*, const void*, const void*);
    for (u32 k = 0; k < 2; ++k) {
        void* const voice = factoryOf(k, 5, 3);
        const void* const* const methods = *static_cast<const void* const* const*>(voice);
        opxy::i32 block[65];
        for (opxy::i32& sample : block) sample = 7;
        if (k) reinterpret_cast<DrumRender>(const_cast<void*>(methods[3]))(voice, block, nullptr, nullptr);
        else reinterpret_cast<Render>(const_cast<void*>(methods[2]))(voice, block, nullptr);
        std::printf("%d %d %d %d\n", block[0], block[63], block[64], methods[2] == methods[3]);
    }
    slots[0].effect = true;  // it is asked with a send's storage
    std::printf("%d\n", factoryOf(0, 480, 0) == waitingEffect(0, 480));
    slots[1].running = true;
    slots[1].ownFactory = &own;
    const bool given = factoryOf(1, 5, 3) == asked;
    std::printf("%d %u %u\n", given, asked[0], asked[1]);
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
struct Record { u32 page; };
struct Made { void (*register_screen)(); };
struct Slot { bool running; const Made* made; Record record; };
Slot slots[3];
int screens[3];
void ownPage() { std::printf("own "); }
// Stock refuses a page it already has: its own (2) here.
int sdk_register_screen(Record* r, int*) { return r->page == 2 ? 0 : (std::printf("page "), 1); }
int registerRecord(Slot&) { std::printf("record"); return 1; }
#include "section.cpp"
int main() {
    const Made own = {&ownPage}, stock_page = {nullptr};
    slots[0] = {true, &own, {180}};
    slots[1] = {true, &stock_page, {2}};
    slots[2] = {false, nullptr, {181}};
    for (u32 k = 0; k < 3; ++k) { guiReregister(k); std::printf("\n"); }
}
'''

SAMPLE_SCREEN_HARNESS = r'''#include <cstdio>
#include "MachineRecord.hpp"
typedef opxy::u32 u32;
namespace contract { const u32 PoolEngines = 0, PoolEffects = 1; }
struct Slot { bool running; u32 pool, number; const opxy::platform::MachineRecord* made; };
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
    slots[0] = {true, contract::PoolEffects, 60, &own};  // another pool's number
    slots[1] = {true, contract::PoolEngines, 60, &own};
    slots[2] = {true, contract::PoolEngines, 61, &stock_page};
    slots[3] = {false, contract::PoolEngines, 62, nullptr};  // refused, or not agreed yet
    for (u32 engine = 60; engine < 64; ++engine) std::printf("%u ", sdkLoaderSampleScreen(engine));
    is_ready = 0;
    std::printf("%u", sdkLoaderSampleScreen(60));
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


WAITING_HARNESS = r'''#include <cstdio>
#include <opxy/types.hpp>
typedef opxy::u32 u32; typedef __UINTPTR_TYPE__ Address;
template <class F> F function(const void* p) { return reinterpret_cast<F>(const_cast<void*>(p)); }
struct Slot { bool running; void* (*ownFactory)(Address, u32); };
Slot slots[1];
const u32 slot_count = 1;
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
int main() {
    slots[0].ownFactory = &echo;
    void* const o = waitingEffect(0, reinterpret_cast<Address>(storage));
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


@unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
class RuntimeMachines(unittest.TestCase):
    """The device's own code, cut from its files (loadable_source.py) and run on the host."""

    def program(self, name, harness):
        folder = Path(self.enterContext(tempfile.TemporaryDirectory()))
        (folder / 'section.cpp').write_text(section(name), encoding='utf-8')
        (folder / 'h.cpp').write_text(harness, encoding='utf-8')
        platform = xymod.ROOT / 'sdk/platform/opxy-1.2.1'
        done = subprocess.run([HOST_CXX, PORTABLE_STD, '-O1', *platform_files.FLAGS, f'-I{xymod.ROOT / "sdk/include"}',
                               *(f'-I{p}' for p in (platform, *platform.iterdir()) if p.is_dir()), '-o', str(folder / 'h'),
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

    def test_a_machines_rows_join_the_shared_tables(self):
        run = self.program('machine rows', ROWS_HARNESS)
        self.assertEqual(run('machine').splitlines(), [
            '1 1', 'sdk_synth_controls 2 1 1', 'sdk_lfo_machines 1 1 0', 'sdk_drum_kits 2 0 2', 'sdk_track_stages 2 0 3',
            'sdk_players 1 0 0',
            'sdk_synth_controls 1 1 0', 'sdk_drum_kits 2 0 4', 'sdk_track_stages 1 0 0'])
        # A start with synths alone leaves the tables only machines add to as startup built them.
        self.assertEqual(run().splitlines()[3:], ['sdk_drum_kits 1 1 0', 'sdk_track_stages 1 1 0', 'sdk_players 1 1 0'])

    def test_a_kit_slot_is_silent_to_both_renderers_then_gives_the_parts_voices(self):
        # The part's factory gets the note's track too: kits and sample engines keep it.
        run = self.program('silent voices', VOICES_HARNESS)
        self.assertEqual(run().splitlines(), ['0 0 7 0', '0 0 7 1', '1', '1 5 3'])

    def test_entries_join_the_list_they_belong_to(self):
        run = self.program('catalog splice', SPLICE_HARNESS)
        lists = '{"engine_types":[{"a":[1,2]}],"fx_types" : [{"n":"x]"}] ,"seq_types":[]}'
        self.assertEqual(run(lists, '"fx_types"', ',{"n":"echo"}'),
                         '1 ' + lists.replace('"x]"}]', '"x]"},{"n":"echo"}]'))
        self.assertEqual(run(lists, '"engine_types"', ',{}'), '1 ' + lists.replace('[1,2]}]', '[1,2]},{}]'))
        self.assertEqual(run(lists, '"none"', 'abc'), f'0 {lists}   ')

    def test_a_later_screen_initializer_registers_every_record_again(self):
        # Its own page, a stock page (which stock would refuse), and a slot not running.
        self.assertEqual(self.program('register again', REGISTER_AGAIN_HARNESS)().splitlines(),
                         ['own record', 'record', 'page record'])

    def test_an_effect_takes_its_send_over_once_activated(self):
        # Until then the send's sound and dry level are left alone; the effect is told its send.
        self.assertEqual(self.program('waiting effect', WAITING_HARNESS)().splitlines(), ['1', '7 8 0', '115 8 1', '115 8 1'])

    def test_a_loaded_sample_engines_own_screen_is_known_by_its_number(self):
        self.assertEqual(self.program('sample screen', SAMPLE_SCREEN_HARNESS)(), '180 0 0 0 0')

    def test_a_sample_in_a_package_is_read_from_where_it_starts(self):
        # A seek from the start counts from there, one from the current place doesn't; past 16 open at once, none opens.
        self.assertEqual(self.program('wav reader', WAV_HARNESS)(), '44 50 1044 1050 2044 2050 1 44 1 14 17')


if __name__ == '__main__':
    unittest.main()
