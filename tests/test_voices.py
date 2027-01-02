"""The synth voice adapter: every stock voice index gets an object, whatever the capacity."""
from tooling import platform_files
import copy
import os
from pathlib import Path
import subprocess
import tempfile
from types import SimpleNamespace
import unittest

from tooling import machines
from tooling.adapters import generate_voice
from tooling.definitions import validate_definition
from test_divide import blackfin_compiler
from tooling.native import CXX_FLAGS
from test_sample_services import HOST_CXX
from machine_fixtures import fixture
from tooling.language import PORTABLE_STD

ROOT = Path(__file__).resolve().parents[1]
# A machine whose voices remember their owner and render it (scaled, so a fade shows).
CORE = '''#pragma once
#include <opxy/audio.hpp>
namespace probe_state {
struct Voice { opxy::u32 owner, notes, initialized; };
}
namespace probe {
// The Voice alias adds no ADL namespace. Shared still associates probe with the call.
using Voice = probe_state::Voice;
struct Shared {};
}
'''
ENGINE = '''#include "core.h"
extern int destroyed[257];
namespace probe {
inline void initialize(Voice& voice, Shared&, opxy::u32 owner) { voice.owner = owner; ++voice.initialized; }
inline void start(Voice& voice, Shared&, opxy::u32) { ++voice.notes; }
inline void destroy(Voice&, Shared&, opxy::u32 owner) { ++destroyed[owner]; }
inline void render(Voice& voice, Shared&, opxy::u32 owner, opxy::Output output, opxy::Parameters, opxy::Pitch) {
    for (unsigned i = 0; i < opxy::block_frames; ++i) output[i] = static_cast<opxy::i32>(voice.owner == owner ? owner << 16 : 0);
}
}
'''


class SynthVoices(unittest.TestCase):
    def test_sample_engines_take_a_voice_for_every_stock_voice_wrapper(self):
        # Stock passes its 27 voice wrappers' numbers, 0..26, as voice indices.
        definition = copy.deepcopy(fixture('probesample').definition)
        validate_definition(definition, 'sample')
        for capacity in (1, 8, 26):
            definition['resources']['voiceCapacity'] = capacity
            with self.subTest(capacity=capacity), self.assertRaisesRegex(ValueError, '27 or more'):
                validate_definition(definition, 'sample')
        for capacity in (27, 255):
            definition['resources']['voiceCapacity'] = capacity
            validate_definition(definition, 'sample')

    def run_fixture(self, capacity, source, engine=ENGINE, idle=False, compile_error=None, *, v2=False, strike=False, key=False):
        definition = copy.deepcopy(fixture('probesynth').definition)
        definition['id'] = 'probe'
        for i in range(4):
            parameter = copy.deepcopy(definition['parameters'][i])
            parameter.update(id='extra' + str(i), label='Extra ' + str(i), control=i)
            definition['parameters'].append(parameter)
            for preset in definition['presets'].values():
                preset[parameter['id']] = parameter['default']
        definition['resources'].update(voiceBytes=12, voiceAlignment=4, voiceCapacity=capacity, sharedBytes=0)
        validate_definition(definition, 'synth')
        m = SimpleNamespace(kind='synth', definition=definition, prefix='probe', native_name='probe', identity=dict(engine=5, page=85))
        with tempfile.TemporaryDirectory() as directory:
            folder = Path(directory)
            generate_voice(folder, m, idle=idle)
            (folder / 'core.h').write_text(CORE, encoding='utf-8')
            (folder / 'engine.cpp').write_text(engine, encoding='utf-8')
            (folder / 'test.cpp').write_text(source, encoding='utf-8')
            binary = folder / ('test.exe' if os.name == 'nt' else 'test')
            hidden = dict(creationflags=subprocess.CREATE_NO_WINDOW) if os.name == 'nt' else {}
            command = [HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror', '-Wno-unused-function',
                       *(['-DOPXY_SYNTH_VELOCITY=1'] if strike else ()),
                       *(['-DOPXY_SYNTH_NOTE_KEY=1'] if key else ()),
                       *(['-DOPXY_SDK_V2=1'] if v2 else ()),
                       *('-I' + str(path) for path in (ROOT / 'sdk/include', *platform_files.INCLUDES, folder)),
                       str(folder / 'test.cpp')]
            command += ['-fsyntax-only'] if compile_error else ['-o', str(binary)]
            result = subprocess.run(command, capture_output=True, text=True, timeout=120, **hidden)
            if compile_error:
                self.assertNotEqual(result.returncode, 0)
                self.assertIn(compile_error, result.stderr)
                return
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=60, **hidden)
            self.assertEqual(result.returncode, 0, 'fixture step %d failed' % result.returncode)

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
    def test_every_voice_index_has_an_object_and_notes_share_the_capacity(self):
        source = (ROOT / 'tests/fixtures/synth_voice.cpp').read_text(encoding='utf-8')
        # With SDK v2 the global helper trap must still find no hook: only ADL counts.
        for v2 in (False, True):
            with self.subTest(v2=v2):
                self.run_fixture(2, source, v2=v2)

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
    def test_velocity_follows_the_owner_through_restarts_and_waits(self):
        self.run_fixture(1, VELOCITY_DRIVER, VELOCITY_ENGINE, v2=True, strike=True)

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler')
    def test_note_key_survives_waits_and_tracks_the_latest_start(self):
        for strike in (False, True):
            with self.subTest(strike=strike):
                self.run_fixture(1, KEY_DRIVER, KEY_ENGINE, v2=True, strike=strike, key=True)

    @unittest.skipUnless(os.environ.get('OPXY_TEST_STOCK_OS'), 'Stock OS fixture required')
    def test_stock_onset_passes_parent_key_in_r1(self):
        from tooling.formats import ldr, mapped_offset
        data = Path(os.environ['OPXY_TEST_STOCK_OS']).read_bytes()
        # R1 = B[P4+0x50], R2 = B[P4+0x54]; method +16; CALL(P0).
        for address, expected in ((0x8d51b188, 'a1e45000a2e45400'),
                                  (0x8d51b1a4, '00ad'), (0x8d51b1ae, '6000')):
            raw = bytes.fromhex(expected)
            offset = mapped_offset(ldr(data), address, len(raw))
            self.assertEqual(data[offset:offset + len(raw)], raw)

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
    def test_without_opt_in_helpers_named_note_are_ignored(self):
        # Without the opt-in, the matching helper is never called and a near match is unrelated.
        source = (ROOT / 'tests/fixtures/synth_voice.cpp').read_text(encoding='utf-8')
        for word in ('opxy::u32', 'int'):
            with self.subTest(word=word):
                helper = f'void note(Voice&, Shared&, {word}) {{ __builtin_trap(); }}'
                for v2 in (False, True):
                    self.run_fixture(2, source, ENGINE + f'namespace probe {{ {helper} }}\n', v2=v2)

    @unittest.skipUnless(blackfin_compiler(), 'No Blackfin compiler (set OPXY_TEST_COMPILER)')
    def test_blackfin_recognizes_the_same_strike_hook_as_the_host(self):
        # Blackfin GCC 8 can silently drop an overload that the host and WASM compilers find.
        with tempfile.TemporaryDirectory() as directory:
            folder = Path(directory)
            (folder / 'core.h').write_text(CORE, encoding='utf-8')
            source = folder / 'strike.cpp'
            source.write_text(VELOCITY_ENGINE + '''
#include <opxy/synth/VoiceNote.hpp>
static_assert(sdk_voice_hook::declared<probe::Voice, probe::Shared>(), "missing strike hook");
''', encoding='utf-8')
            result = subprocess.run([str(blackfin_compiler()), *CXX_FLAGS, '-DOPXY_SDK_V2=1',
                                     '-I', str(ROOT / 'sdk/include'), '-fsyntax-only', str(source)],
                                    capture_output=True, text=True, timeout=60)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
    def test_mistyped_note_hooks_are_rejected_instead_of_ignored(self):
        for signature in ('void note(Voice&, Shared&, opxy::u8)',
                          'void note(Voice&, Shared&, int)',
                          'void note(Voice, Shared&, opxy::u32)',
                          'void note(Voice&, Shared, opxy::u32)',
                          'void note(const Voice&, Shared&, opxy::u32)',
                          'void note(Voice&, const Shared&, opxy::u32)',
                          'int note(Voice&, Shared&, opxy::u32)',
                          'void note(Voice&, Shared&, opxy::u32&)',
                          'void note(Voice&, Shared&, const opxy::u32&)',
                          'void note(Voice&, Shared&, opxy::u32&&)'):
            with self.subTest(signature=signature):
                engine = ENGINE + f'namespace probe {{ {signature}; }}\n'
                self.run_fixture(1, '#include "voice.cpp"\n', engine, compile_error='note must be void note(',
                                 v2=True, strike=True)

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
    def test_the_pool_never_exceeds_stock_voice_slots_and_a_spare(self):
        # Stock sounds at most 27 notes; a capacity of 256 keeps 28 voices.
        self.run_fixture(256, '''#include "voice.cpp"
int destroyed[257];
opxy::u32 sdk_synth_title_slot(opxy::u32, opxy::u32 index) { return index + 4; }
opxy::u32 sdk_voice_ticks() { return 0; }
int main() { return sizeof(voices) / sizeof(voices[0]) == 28 ? 0 : 1; }
''')
        # A capacity of 1 keeps its voice and the spare.
        self.run_fixture(1, '''#include "voice.cpp"
int destroyed[257];
opxy::u32 sdk_synth_title_slot(opxy::u32, opxy::u32 index) { return index + 4; }
opxy::u32 sdk_voice_ticks() { return 0; }
int main() { return sizeof(voices) / sizeof(voices[0]) == 2 ? 0 : 1; }
''')

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
    def test_a_settled_synth_voice_tells_the_idle_cut_once_under_the_threshold(self):
        self.run_fixture(4, SETTLE_DRIVER, SETTLE_ENGINE, idle=True)

    def test_without_idle_a_settling_engines_adapter_carries_none_of_the_idle_cut(self):
        # Off unless asked: the build's idle capability, not the engine's `settled`, puts the
        # follower, its resets and the per-block peak scan in the adapter.
        m = SimpleNamespace(kind='synth', definition=fixture('probesynth').definition, prefix='probe',
                            native_name='probe', identity=dict(engine=5, page=85))
        with tempfile.TemporaryDirectory() as directory:
            off = generate_voice(Path(directory), m).read_text(encoding='utf-8')
            on = generate_voice(Path(directory), m, idle=True).read_text(encoding='utf-8')
        for name in ('idle_cut', 'settles', 'kSettles', 'sdk_idle', 'follow'):
            self.assertNotIn(name, off)
            self.assertIn(name, on)

    def test_settled_is_asked_only_of_machines_declaring_its_sdk(self):
        # settled() is SDK 1.22 API: an older machine's namespace may define one for its
        # own reasons, and the idle cut must not call it.
        definition = fixture('probesynth').definition
        for sdk, expected in (((1, 21), 'const bool kSettles = false;'),
                              (machines.IDLE_SDK, 'const bool kSettles = sdk_settles::has<Voice, Shared>::value;')):
            for kind in ('synth', 'drum'):
                d = copy.deepcopy(definition)
                if kind == 'drum':
                    d['resources'].update(modelCount=2)
                m = SimpleNamespace(kind=kind, definition=d, prefix='probe', native_name='probe',
                                    identity=dict(engine=5, page=85), sdk=sdk)
                with self.subTest(sdk=sdk, kind=kind), tempfile.TemporaryDirectory() as directory:
                    source = generate_voice(Path(directory), m, idle=True).read_text(encoding='utf-8')
                    self.assertIn(expected, source)
                    self.assertEqual('sdk_settles::query(' in source, sdk >= machines.IDLE_SDK)


# The hook stages a velocity and start latches it for render. A missing, late or
# duplicate hook, or a second initialize on a held voice, changes the trace.
VELOCITY_ENGINE = r'''#include "core.h"
namespace probe {
unsigned initializations, hooks, starts;
inline void initialize(Voice& v, Shared&, opxy::u32 owner) {
    v.owner = owner;
    v.notes = 0;
    ++initializations;
}
inline void note(Voice& v, Shared&, opxy::u32 velocity) {
    ++hooks;
    v.notes = velocity;
}
inline void start(Voice& v, Shared&, opxy::u32 owner) {
    ++starts;
    v.initialized = v.owner == owner ? v.notes : 0;
    v.notes = 0;
}
inline void destroy(Voice&, Shared&, opxy::u32) {}
inline void render(Voice& v, Shared&, opxy::u32, opxy::Output out, opxy::Parameters, opxy::Pitch) {
    for (unsigned i = 0; i < opxy::block_frames; ++i) out[i] = v.initialized << 16;
}
}
'''
KEY_ENGINE = VELOCITY_ENGINE + r'''
namespace probe {
unsigned keys[257], strikes[257];
inline void start(Voice& v, Shared& shared, opxy::u32 owner, opxy::u32 key) {
    keys[owner] = key;
    strikes[owner] = v.notes;
    start(v, shared, owner);
}
}
'''
KEY_DRIVER = r'''#include "voice.cpp"
opxy::u32 sdk_voice_ticks() { return 0; }
opxy::u32 sdk_synth_title_slot(opxy::u32, opxy::u32 index) { return index; }
int main() {
    void* a = probe_factory(0);
    void* b = probe_factory(1);
    void* waiting = probe_factory(255);
    opxy::i32 out[opxy::block_frames], controls[8] = {};
    probe_start(a, 127, 80);
    probe_render(a, out, controls);
    probe_start(b, 60, 90);
    probe_render(b, out, controls);
    if (probe::keys[1] != 127 || probe::keys[2] != 60) return 1;
    probe_start(waiting, 37, 100);
    probe_start(waiting, 42, 33);
    probe_render(waiting, out, controls);
    if (probe::starts != 2) return 2;
    probe_start(b, 0, 82);
    probe_render(a, out, controls);
    probe_render(waiting, out, controls);
    if (probe::keys[256] != 42 || probe::keys[2] != 0) return 3;
#ifdef OPXY_SYNTH_VELOCITY
    if (probe::strikes[256] != 33 || probe::strikes[2] != 82) return 4;
#else
    if (probe::hooks) return 5;
#endif
    probe_start(waiting, 255, 20);
    if (probe::keys[256] != 128) return 6;
    probe_start(waiting, 0, 20);
    if (probe::keys[256] != 0) return 7;
    probe_start(waiting);
    if (probe::keys[256] != 128) return 8;
    return 0;
}
'''

VELOCITY_DRIVER = r'''#include "voice.cpp"
opxy::u32 sdk_voice_ticks() { return 0; }
opxy::u32 sdk_synth_title_slot(opxy::u32, opxy::u32 index) { return index; }
void play(void* handle, opxy::u32 velocity) {
    const void* const* table = *static_cast<const void* const* const*>(handle);
    using Start = int (*)(void*, opxy::u32, opxy::u32);
    reinterpret_cast<Start>(const_cast<void*>(table[4]))(handle, 60, velocity);
}
opxy::i32 heard(void* handle) {
    opxy::i32 out[opxy::block_frames], controls[8] = {};
    probe_render(handle, out, controls);
    for (auto sample : out) if (sample != out[0]) return -1;
    return out[0] >> 16;
}
int main() {
    void* a = probe_factory(0);
    void* b = probe_factory(1);
    void* waiting = probe_factory(255);
    play(a, 1);
    if (heard(a) != 1) return 1;
    play(a, 45);
    if (heard(a) != 45 || probe::initializations != 1) return 2;
    play(b, 127);
    if (heard(b) != 127) return 3;
    play(waiting, 100);
    play(waiting, 40);
    if (heard(waiting) != 0 || probe::hooks != 3) return 4;
    // Both slots are busy. The pending velocity must survive a different onset.
    play(b, 82);
    if (heard(a) != -1 || heard(waiting) != 40 || heard(b) != 82) return 5;
    void* cancelled = probe_factory(7);
    play(cancelled, 76);
    probe_destroy(cancelled);
    if (heard(cancelled) != 0 || probe::hooks != 5 || probe::starts != 5) return 6;
    probe_start(waiting);
    if (heard(waiting) != 127) return 7;
    play(waiting, 0);
    if (heard(waiting) != 1) return 8;
    play(waiting, 257);
    if (heard(waiting) != 127 || probe::hooks != 8 || probe::starts != 8) return 9;
    waiting = probe_factory(255);
    play(waiting, 2);
    if (heard(waiting) != 2 || probe::initializations != 4 || probe::hooks != 9 || probe::starts != 9) return 10;
    return 0;
}
'''


# An engine that plays a level the driver sets and settles when the driver says.
SETTLE_ENGINE = ENGINE.replace('extern int destroyed[257];', 'extern int destroyed[257];\nextern opxy::i32 level;\nextern bool calm;', 1).replace(
    'output[i] = static_cast<opxy::i32>(voice.owner == owner ? owner << 16 : 0);',
    'output[i] = voice.owner == owner ? level : 0;', 1).replace(
    'inline void render(', 'inline bool settled(const Voice&, const Shared&) { return calm; }\ninline void render(', 1)
assert 'return calm;' in SETTLE_ENGINE and 'level : 0' in SETTLE_ENGINE
SETTLE_DRIVER = r"""#include "voice.cpp"
int destroyed[257];
opxy::i32 level = 1 << 28;
bool calm;
const void* registered_methods;
int (*ask)(void*);
opxy::u32 sdk_synth_title_slot(opxy::u32, opxy::u32 index) { return index + 4; }
opxy::u32 sdk_voice_ticks() { return 0; }
extern "C" opxy::i32 sdk_idle_floor() { return 67908514; }  // -30 dB
extern "C" bool sdk_idle_register(const void* methods, int (*settled)(void*)) {
    registered_methods = methods;
    ask = settled;
    return true;
}
typedef int (*Start)(void*, opxy::u32, opxy::u32);
typedef int (*Render)(void*, opxy::i32*, const opxy::i32*);
const opxy::i32 parameters[8] = {};
int main() {
    void* h = probe_factory(3);
    const void* const* table = *static_cast<const void* const* const*>(h);
    reinterpret_cast<Start>(const_cast<void*>(table[4]))(h, 60, 127);
    opxy::i32 out[opxy::block_frames];
    if (ask) return 2;  // nothing registered before a render
    reinterpret_cast<Render>(const_cast<void*>(table[2]))(h, out, parameters);
    if (registered_methods != probe_vtable || !ask || ask(h)) return 3;
    // Quiet but not settled (a dip, a sustained note): never.
    level = 1000;
    for (int b = 0; b < 40; ++b) reinterpret_cast<Render>(const_cast<void*>(table[2]))(h, out, parameters);
    if (ask(h)) return 4;
    // Settled and quiet: after 8 blocks.
    calm = true;
    for (int b = 0; b < 7; ++b) reinterpret_cast<Render>(const_cast<void*>(table[2]))(h, out, parameters);
    if (ask(h)) return 5;
    reinterpret_cast<Render>(const_cast<void*>(table[2]))(h, out, parameters);
    if (!ask(h)) return 6;
    // A note again in place: its own peak, its own count.
    reinterpret_cast<Start>(const_cast<void*>(table[4]))(h, 60, 127);
    if (ask(h)) return 7;
    reinterpret_cast<Render>(const_cast<void*>(table[2]))(h, out, parameters);
    if (ask(h)) return 8;
    return 0;
}
"""

if __name__ == '__main__':
    unittest.main()
