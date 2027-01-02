"""A loaded synth's voices: the base's voice pool (LoadedVoices.hpp) around a machine
file's callback table (loaded_voice.cpp.in). The pool is the one every built-in synth's adapter
inlines (VoicePool.hpp), so the adapter's own trace runs through it unchanged; and a change to
that glue in the base reaches a loaded synth whose file stays byte for byte the same."""
import copy
import json
from unittest.mock import patch
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
from types import SimpleNamespace
import unittest

from tooling import platform_files
from tooling.adapters import generate_loaded_voice
from tooling.definitions import validate_definition
from tooling.language import PORTABLE_STD
from tooling.loadable import container, descriptors, packing, part_link, reference_loader, xymod
from tooling.native import CXX_FLAGS
from machine_fixtures import fixture
from test_divide import blackfin_compiler
from test_sample_services import HOST_CXX
import test_voices

ROOT = Path(__file__).resolve().parents[1]
LOADED_VOICES = platform_files.PLATFORM / platform_files.relative('LoadedVoices.hpp')
HIDDEN = dict(creationflags=subprocess.CREATE_NO_WINDOW) if os.name == 'nt' else {}

# The base's side on the host, as the runtime builds a slot's machine (LoadFile.hpp
# build_machine), under the names the adapter's trace uses: the factory, the voices and each
# slot's voice.
HARNESS = r'''#pragma once
#include "LoadedVoices.hpp"
#include "core.h"
#include <cstdlib>
namespace loaded = opxy::platform::loaded;
extern "C" const void* const probe_audio[5] __asm__("probe_audio");
extern "C" const opxy::u32 probe_voice_layout[2] __asm__("probe_voice_layout");
typedef loaded::Slot Slot;
static const opxy::u32 host_increments[64] = {};
loaded::Machine* opxy::platform::loaded::byEngine[256];
#define ROW(k) OPXY_LOADED_ROW(k, nullptr)
static loaded::Methods rows[] = {ROW(0), ROW(1), ROW(2), ROW(3), ROW(4), ROW(5), ROW(6), ROW(7)};
static loaded::Machine* host_machine() {
    alignas(64) static unsigned char block[1 << 16];
    static loaded::Machine* machine = nullptr;
    if (!machine) {
        const loaded::Shape shape = {sizeof(probe::Voice), alignof(probe::Voice), probe_voice_layout[0], @CAPACITY@, 0,
                                     probe_voice_layout[1], @LEVEL@};
        if (!loaded::valid(shape) || loaded::blockBytes(shape) > sizeof block) std::abort();
        machine = loaded::build(block, rows, 0, shape, reinterpret_cast<const loaded::Audio*>(probe_audio), false, nullptr,
                                nullptr, host_increments);
        loaded::byEngine[0] = machine;
    }
    return machine;
}
inline void* probe_factory(opxy::u32 index) { return loaded::factory(*host_machine(), index); }
struct HostVoices {
    Slot* begin() const { return host_machine()->pool.voices; }
    Slot* end() const { return begin() + host_machine()->pool.policy.voices; }
} voices;
inline probe::Voice& voice_in(const Slot& slot) { return *static_cast<probe::Voice*>(slot.storage); }
'''


def harness(capacity, level=0):
    return HARNESS.replace('@CAPACITY@', str(capacity)).replace('@LEVEL@', str(level))


# An engine with nothing outside its file: each voice renders its owner, plus the first control.
ENGINE = '''#include "core.h"
namespace probe {
inline void initialize(Voice& voice, Shared&, opxy::u32 owner) { voice.owner = owner; }
inline void start(Voice& voice, Shared&, opxy::u32) { ++voice.notes; }
inline void destroy(Voice&, Shared&, opxy::u32) {}
inline void render(Voice&, Shared&, opxy::u32 owner, opxy::Output output, opxy::Parameters controls, opxy::Pitch) {
    for (unsigned i = 0; i < opxy::block_frames; ++i) output[i] = static_cast<opxy::i32>(owner << 16) + controls[0];
}
}
'''
# One note on stock index 3, one block: the first output word.
DRIVER = r'''#include "voice.cpp"
#include <cstdio>
opxy::u32 sdk_voice_ticks() { return 0; }
int main() {
    void* handle = probe_factory(3);
    typedef int (*Start)(void*, opxy::u32, opxy::u32);
    typedef int (*Render)(void*, opxy::i32*, const opxy::i32*);
    const void* const* table = *static_cast<const void* const* const*>(handle);
    reinterpret_cast<Start>(const_cast<void*>(table[4]))(handle, 60, 127);
    opxy::i32 output[64], controls[8] = {6};
    reinterpret_cast<Render>(const_cast<void*>(table[2]))(handle, output, controls);
    std::printf("%d\n", static_cast<int>(output[0]));
    return 0;
}
'''
# The stand-in for a base fix to the exported glue: the loaded voice's output halved.
STANDIN_AT = '            audio->render(slot.storage, shared, owner, output, parameters, increments);\n'
STANDIN = STANDIN_AT + '            for (u32 i = 0; i < frames; ++i) output[i] /= 2;  // test stand-in\n'


def standin_glue(folder):
    """A folder holding LoadedVoices.hpp with the stand-in, to put before the platform's."""
    text = LOADED_VOICES.read_text(encoding='utf-8')
    assert text.count(STANDIN_AT) == 1
    folder = Path(folder)
    folder.mkdir(parents=True, exist_ok=True)
    (folder / 'LoadedVoices.hpp').write_text(text.replace(STANDIN_AT, STANDIN), encoding='utf-8')
    return folder


def probe(capacity):
    definition = copy.deepcopy(fixture('probesynth').definition)
    definition['id'] = 'probe'
    definition['resources'].update(voiceBytes=12, voiceAlignment=4, voiceCapacity=capacity, sharedBytes=0)
    validate_definition(definition, 'synth')
    return SimpleNamespace(id='probe', kind='synth', definition=definition, prefix='probe', native_name='probe',
                           loadable=1)


def run(command, **kwargs):
    return subprocess.run([str(c) for c in command], capture_output=True, text=True, timeout=120, **HIDDEN, **kwargs)


class LoadedVoices(unittest.TestCase):
    def host_build(self, folder, sources, includes=(), v2=False, strike=False):
        binary = folder / ('test.exe' if os.name == 'nt' else 'test')
        result = run([HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror', '-Wno-unused-function',
                      *(['-DOPXY_SYNTH_VELOCITY=1'] if strike else ()),
                      *(['-DOPXY_SDK_V2=1'] if v2 else ()),
                      *('-I' + str(p) for p in (*includes, ROOT / 'sdk/include', *platform_files.INCLUDES, folder)), *sources, '-o', binary])
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        return binary

    def stub(self, folder, m, engine, core=test_voices.CORE):
        """The file's voice unit, as stub.cpp beside its engine."""
        (folder / 'core.h').write_text(core, encoding='utf-8')
        (folder / 'engine.cpp').write_text(engine, encoding='utf-8')
        generate_loaded_voice(folder, m).rename(folder / 'stub.cpp')
        return folder / 'stub.cpp'

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
    def test_loaded_strikes_keep_the_owner_through_waits_and_restarts(self):
        with tempfile.TemporaryDirectory() as directory:
            folder = Path(directory)
            stub = self.stub(folder, probe(1), test_voices.VELOCITY_ENGINE)
            bridge = harness(1).replace('nullptr, host_increments);', 'nullptr, host_increments, true);')
            bridge += """
namespace probe { extern unsigned initializations, hooks, starts; }
inline int probe_render(void* h, opxy::i32* out, const opxy::i32* controls) { return loaded::render(h, out, controls); }
inline int probe_destroy(void* h) { return loaded::destroy(h); }
inline int probe_start(void* h) { return loaded::start(h, 60, 127); }
"""
            (folder / 'voice.cpp').write_text(bridge, encoding='utf-8')
            driver = folder / 'driver.cpp'
            driver.write_text(test_voices.VELOCITY_DRIVER, encoding='utf-8')
            result = run([self.host_build(folder, [driver, stub], v2=True, strike=True)])
            self.assertEqual(result.returncode, 0, 'loaded velocity step %d failed' % result.returncode)

    def test_note_key_keeps_its_adapter_without_changing_the_split_start_entry(self):
        from tooling.loadable import eligible
        m = probe(1)
        for strike in ((), ('synthVelocity',)):
            m.experimental = strike + ('synthNoteKey',)
            self.assertTrue(eligible.whole(m))
            self.assertFalse(eligible.in_parts(m))

    def test_strike_requires_a_compatible_loader_only_when_requested(self):
        for enabled in (False, True):
            m = probe(1)
            m.experimental = ('synthVelocity',) if enabled else ()
            with patch.object(packing, 'encode_part', return_value=b''), \
                 patch.object(packing, 'stated', side_effect=lambda head, sections: head), \
                 patch.object(packing, 'pack', side_effect=lambda head, sections, **kw: (head, dict(sections))):
                header, sections = packing.pack_machine(m, {'requests': []}, voice=(12, 4, 12, 1, 0, 1, 0))
            self.assertEqual(bool(descriptors.DESC_HEAD.unpack_from(sections[b'DESC'])[2] & 16), enabled)
            raw = json.dumps(header).encode()
            self.assertEqual(reference_loader.manifest_reason(raw, m.id), (0, ''))
            old = tuple(c for c in xymod.CAPABILITIES if c != 'synth.velocity')
            with patch.object(reference_loader, 'CAPABILITIES', old):
                self.assertEqual(reference_loader.manifest_reason(raw, m.id),
                                 (21, 'synth.velocity') if enabled else (0, ''))

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
    def test_the_adapter_trace_runs_through_the_base_pool(self):
        # The built-in adapter's trace (steals, fades, waits, long random runs), unchanged but for
        # its parameter names, which the base takes from the descriptor, and each voice's place.
        trace = (ROOT / 'tests/fixtures/synth_voice.cpp').read_text(encoding='utf-8')
        names = trace[trace.index('    const char* labels[]'):trace.index('    // Every stock index gets an object')]
        for old, new in ((names, ''), ('slot.voice.initialized', 'voice_in(slot).initialized')):
            self.assertEqual(trace.count(old), 1)
            trace = trace.replace(old, new)
        for capacity, source in ((2, trace), (256, '''#include "voice.cpp"
int destroyed[257];
opxy::u32 sdk_voice_ticks() { return 0; }
int main() { return host_machine()->pool.policy.voices == 28 ? 0 : 1; }
''')):
            with self.subTest(capacity=capacity), tempfile.TemporaryDirectory() as directory:
                folder = Path(directory)
                stub = self.stub(folder, probe(capacity), test_voices.ENGINE)
                (folder / 'voice.cpp').write_text(harness(capacity), encoding='utf-8')
                (folder / 'test.cpp').write_text(source, encoding='utf-8')
                for v2 in (False, True):
                    with self.subTest(v2=v2):
                        result = run([self.host_build(folder, [folder / 'test.cpp', stub], v2=v2)])
                        self.assertEqual(result.returncode, 0, 'trace step %d failed' % result.returncode)

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
    def test_a_base_change_reaches_a_loaded_synth_without_a_rebuild(self):
        # One build of the synth's voice unit, linked with two bases that differ only in a stand-in
        # in the exported glue: the unit's bytes are the same either way, its sound is not.
        with tempfile.TemporaryDirectory() as directory:
            folder = Path(directory)
            stub = self.stub(folder, probe(2), ENGINE)
            standin = standin_glue(folder / 'standin')
            objects = []
            for includes in ((), (standin,)):
                obj = folder / f'stub{len(objects)}.o'
                result = run([HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror', '-c',
                              *('-I' + str(p) for p in (*includes, ROOT / 'sdk/include', *platform_files.INCLUDES, folder)), stub, '-o', obj])
                self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                objects.append(obj.read_bytes())
            self.assertEqual(objects[0], objects[1])
            (folder / 'voice.cpp').write_text(harness(2), encoding='utf-8')
            (folder / 'driver.cpp').write_text(DRIVER, encoding='utf-8')
            heard = []
            for includes in ((), (standin,)):
                result = run([self.host_build(folder, [folder / 'driver.cpp', folder / 'stub0.o'], includes)])
                self.assertEqual(result.returncode, 0, result.stderr)
                heard.append(int(result.stdout))
            self.assertEqual(heard, [(4 << 16) + 6, ((4 << 16) + 6) // 2])

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
    def test_shared_methods_keep_each_engines_voice_and_level(self):
        # Reusing stock voice index 255 on another machine must leave each handle bound to its own pool.
        source = r'''#include "voice.cpp"
opxy::u32 sdk_voice_ticks() { return 0; }
int main() {
    alignas(64) static unsigned char blocks[16][16384];
    loaded::Audio audio[16] = {};
    void* handles[16];
    for (unsigned i = 0; i < 16; ++i) {
        const auto slot = static_cast<opxy::u8>(255 - i);
        const loaded::Shape shape = {12, 4, 12, 2, 0, 1, i & 4 ? i + 1 : 0};
        audio[i] = *reinterpret_cast<const loaded::Audio*>(probe_audio);
        if (i & 1) audio[i].release = audio[i].destroy;
        auto* m = loaded::build(blocks[i], rows, slot, shape, &audio[i], i & 2, nullptr, nullptr, host_increments);
        loaded::byEngine[slot] = m;
        handles[i] = loaded::factory(*m, 255);
        if (!handles[i] || loaded::factory(*m, 256)) return 1;
    }
    for (unsigned i = 0; i < 16; ++i) {
        auto* h = loaded::handleOf(handles[i]);
        if (h->vtable != rows[i % 8] || &loaded::machineOf(h) != loaded::byEngine[255 - i]) return 2;
        if (loaded::level(h) != (i & 4 ? static_cast<int>(i + 1) : 0)) return 3;
        if ((h->vtable[7] == reinterpret_cast<const void*>(&loaded::release)) != bool(i & 1)) return 4;
        if ((h->vtable[8] == reinterpret_cast<const void*>(&loaded::stereo)) != bool(i & 2)) return 5;
        if (bool(h->vtable[10]) != bool(i & 4)) return 6;
    }
    return 0;
}
'''
        with tempfile.TemporaryDirectory() as directory:
            folder = Path(directory)
            stub = self.stub(folder, probe(2), ENGINE)
            (folder / 'voice.cpp').write_text(harness(2), encoding='utf-8')
            (folder / 'driver.cpp').write_text(source, encoding='utf-8')
            result = run([self.host_build(folder, [folder / 'driver.cpp', stub])])
            self.assertEqual(result.returncode, 0, result.stderr)

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
    def test_the_output_level_is_stock_s_unless_the_file_gives_one(self):
        # A row's level method stays stock's default (null here) for a synth without outputGainDb;
        # with one, stock's call gets the voice record's level.
        source = '''#include "voice.cpp"
#include <cstdio>
opxy::u32 sdk_voice_ticks() { return 0; }
int main() {
    void* handle = probe_factory(3);
    const void* const* table = *static_cast<const void* const* const*>(handle);
    typedef opxy::i32 (*Level)(void*);
    const void* const level = table[loaded::kRowLevel];
    std::printf("%d", level ? static_cast<int>(reinterpret_cast<Level>(const_cast<void*>(level))(handle)) : -1);
    return 0;
}
'''
        for level, heard in ((0, '-1'), (0x1fecc094, str(0x1fecc094))):
            with self.subTest(level=level), tempfile.TemporaryDirectory() as directory:
                folder = Path(directory)
                stub = self.stub(folder, probe(2), ENGINE)
                (folder / 'voice.cpp').write_text(harness(2, level), encoding='utf-8')
                (folder / 'driver.cpp').write_text(source, encoding='utf-8')
                result = run([self.host_build(folder, [folder / 'driver.cpp', stub])])
                self.assertEqual((result.returncode, result.stdout), (0, heard), result.stderr)

    @unittest.skipUnless(blackfin_compiler(), 'No Blackfin compiler in local/toolchain (set OPXY_TEST_COMPILER)')
    def test_the_machine_file_holds_none_of_the_glue(self):
        # The machine file itself, built twice for the device against the two bases: byte for byte
        # the same, and the reference loader places it.
        bin_ = blackfin_compiler().parent
        tools = {'ld': bin_ / 'bfin-elf-ld', 'as': bin_ / 'bfin-elf-as'}
        exports = [0x8d000100 + 0x10 * k for k in range(len(xymod.EXPORT_NAMES))]
        execute = lambda args: subprocess.check_output([str(a) for a in args], stderr=subprocess.STDOUT, text=True,
                                                       timeout=120, **HIDDEN)
        with tempfile.TemporaryDirectory() as directory:
            folder = Path(directory)
            m = probe(2)
            stub = self.stub(folder, m, ENGINE)
            symbols = folder / 'exports.s'
            symbols.write_text(''.join(f'.globl {s}\n.set {s}, {a:#x}\n' for s, a in
                                       zip(xymod.EXPORT_SYMBOLS, exports)), encoding='utf-8')
            execute([tools['as'], '-mcpu=bf707', '-o', folder / 'exports.o', symbols])
            files = []
            for k, includes in enumerate(((), (standin_glue(folder / 'standin'),))):
                obj, assembly = folder / f'stub{k}.o', folder / f'stub{k}.s'
                execute([blackfin_compiler(), *CXX_FLAGS, *('-I' + str(p) for p in (*includes, ROOT / 'sdk/include',
                                                                                 *platform_files.INCLUDES, folder)),
                         '-S', stub, '-o', assembly])
                execute([tools['as'], '-mcpu=bf707', '-o', obj, assembly])
                part = part_link.link_part(folder, tools, execute, f'probe{k}', [obj], folder / 'exports.o', 0x8d110000, 0x10000,
                                           [f'{m.prefix}_{e}' for e in xymod.ENTRIES])
                voice = packing.voice_record(m, part)
                self.assertEqual(voice, (12, 4, 12, 2, 0, 1, 0))
                files.append(container.pack(container.manifest('probe', 'Probe', own_page=False),
                                            [(b'DESC', descriptors.encode_desc(m.definition, voice=voice)),
                                             (b'REQS', container.encode_reqs(part['requests'])), (b'AUDP', container.encode_part(part))]))
            self.assertEqual(files[0], files[1])
            placed = reference_loader.place(files[0], 0x8d110000, 0x8d200000, exports, 'probe')
            self.assertEqual(len(placed['entries']), 1)  # its callback table


if __name__ == '__main__':
    unittest.main()
