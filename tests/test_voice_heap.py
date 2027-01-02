"""Heap voices: a synth whose voice pool exceeds the static limit keeps its voices in an
arena reserved from the stock heap at boot (tooling/voice_heap.py, VoiceHeap.hpp).

Placement follows the declared voice size and capacity alone. The host traces drive the
generated adapter both ways and require the same notes, steals, fades and releases."""
from tooling import platform_files
import copy
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest import mock

from tooling import machines, voice_heap
from tooling.adapters import generate_registration, generate_voice
from tooling.definitions import validate_definition
from tooling.pipeline import ROOT, TOOLCHAIN_HOME
from machine_fixtures import FOLDER, fixture
from test_sample_services import HOST_CXX
import test_synth_release
import test_voices
from tooling.language import PORTABLE_STD

HIDDEN = dict(creationflags=subprocess.CREATE_NO_WINDOW) if os.name == 'nt' else {}
TOOLS = Path(os.environ.get('OPXY_TEST_COMPILER') or ROOT / TOOLCHAIN_HOME) / 'bin'
LIMIT = voice_heap.STATIC_VOICE_LIMIT


def synth(resources, sdk=voice_heap.VOICE_HEAP_SDK, prefix='probe', kind='synth'):
    """A probe synth with these resources, as the adapters read a machine."""
    definition = copy.deepcopy(fixture('probesynth').definition)
    definition['id'] = prefix
    definition['resources'].update(resources)
    validate_definition(definition, 'synth')
    return SimpleNamespace(kind=kind, definition=definition, prefix=prefix, native_name=prefix, id=prefix,
                           identity=dict(engine=5, page=85), display='drawing', sdk=sdk)


# A host heap for the arena: its role answer, a counted lock, and an allocator whose
# block is garbage-filled and one byte past alignment, so the arena must align and zero
# what it gets. HOST_HEAP alone defines it; HEAP_PRELUDE also reserves before main, as
# the audio role's registration does at boot.
HOST_HEAP = '''#include <cstring>
alignas(16) static unsigned char heap_pool[@BYTES@ + 32];
static opxy::u32 heap_requests, heap_requested, heap_locks, heap_unlocks, host_gui;
opxy::u32 stock_gui_role() { return host_gui; }
static opxy::u32 host_exists() { return 1; }
static void host_lock() { ++heap_locks; }
static void host_unlock() { ++heap_unlocks; }
static void* host_allocate(opxy::u32 bytes) {
    ++heap_requests;
    heap_requested = bytes;
    std::memset(heap_pool, 0xa5, sizeof(heap_pool));
    return heap_pool + 1;
}
static const opxy::platform::voice_heap::Heap host_heap = {stock_gui_role, host_exists, host_lock, host_allocate, host_unlock};
'''
HEAP_PRELUDE = HOST_HEAP + '''opxy::u32 heap_reserved = voice_arena.reserve(host_heap);
static Voice& voice_in(const Slot& slot) { return voice_of(slot); }
'''
STATIC_PRELUDE = '''opxy::u32 heap_reserved = 1;
static Voice& voice_in(const Slot& slot) { return const_cast<Slot&>(slot).voice; }
'''


def with_prelude(source, prelude):
    """A trace that includes voice.cpp, given its storage's prelude right after the include."""
    head = '#include "voice.cpp"\n'
    if source.count(head) != 1:
        raise AssertionError('The trace includes voice.cpp once')
    return source.replace(head, head + prelude)


class Placement(unittest.TestCase):
    def test_the_pool_of_min_capacity_27_plus_a_spare_decides(self):
        # 8 voices of 16384 bytes are exactly the limit: static. Four more bytes a voice: heap.
        self.assertEqual(voice_heap.pool_bytes(synth(dict(voiceBytes=16384, voiceCapacity=7)).definition['resources']), LIMIT)
        self.assertFalse(voice_heap.on_heap(synth(dict(voiceBytes=16384, voiceCapacity=7))))
        self.assertTrue(voice_heap.on_heap(synth(dict(voiceBytes=16388, voiceCapacity=7))))
        # Capacities above 27 keep 28 voices.
        for capacity in (27, 100, 256):
            m = synth(dict(voiceBytes=4096, voiceCapacity=capacity))
            self.assertEqual(voice_heap.pool_bytes(m.definition['resources']), 4096 * 28)
            self.assertFalse(voice_heap.on_heap(m))
        self.assertTrue(voice_heap.on_heap(synth(dict(voiceBytes=4684, voiceCapacity=256))))
        self.assertEqual(voice_heap.arena_bytes(synth(dict(voiceBytes=16400, voiceAlignment=16, voiceCapacity=7))),
                         16400 * 8 + 15)

    def test_only_synths_declaring_the_heap_version_move(self):
        resources = dict(voiceBytes=65536, voiceCapacity=8)
        self.assertTrue(voice_heap.on_heap(synth(resources)))
        # An older machine builds as it always has, in module memory.
        self.assertFalse(voice_heap.on_heap(synth(resources, sdk=(1, 17))))
        self.assertFalse(voice_heap.on_heap(synth(resources, kind='drum')))
        self.assertGreaterEqual(machines.SDK_VERSION, voice_heap.VOICE_HEAP_SDK)

    def test_the_fixture_probes(self):
        self.assertTrue(voice_heap.on_heap(fixture('voiceheap')))
        self.assertGreater(voice_heap.pool_bytes(fixture('voiceheap').definition['resources']), LIMIT)
        for name in ('probesynth', 'probesources'):
            self.assertFalse(voice_heap.on_heap(fixture(name)))

    def test_a_static_synth_keeps_its_adapter_text(self):
        with tempfile.TemporaryDirectory() as folder:
            for resources in (dict(voiceBytes=16384, voiceCapacity=7), dict(voiceBytes=65536, voiceCapacity=8, releaseCallback=1)):
                for sdk in ((1, 17), voice_heap.VOICE_HEAP_SDK):
                    m = synth(resources, sdk=sdk)
                    if voice_heap.on_heap(m):
                        continue
                    voice = generate_voice(folder, m).read_text(encoding='utf-8')
                    registration = generate_registration(folder, m).read_text(encoding='utf-8')
                    self.assertIn('struct Slot : opxy::platform::pool::SlotBase { Voice voice; ', voice)
                    self.assertIn('probe::render(slot->voice,', voice)
                    self.assertIn('opxy::platform::zero_voice(slot.voice);', voice)
                    for marker in ('voice_heap', 'voice_arena', 'voice_of'):
                        self.assertNotIn(marker, voice + registration)
                    self.assertIn('int probe_register() { return sdk_register_engine(&record); }', registration)

    def test_a_heap_synth_reserves_as_it_registers(self):
        with tempfile.TemporaryDirectory() as folder:
            m = synth(dict(voiceBytes=65536, voiceCapacity=8, releaseCallback=1))
            voice = generate_voice(folder, m).read_text(encoding='utf-8')
            registration = generate_registration(folder, m).read_text(encoding='utf-8')
        self.assertIn('struct Slot : opxy::platform::pool::SlotBase {  };', voice)
        self.assertNotIn('slot.voice', voice)
        self.assertNotIn('slot->voice', voice)
        self.assertIn('== %d, "Heap voice arena' % (65536 * 9 + 3), voice)
        self.assertIn('return voice_arena.voices != nullptr; }', voice)
        self.assertIn('opxy::platform::zero_voice(voice_of(slot));', voice)
        self.assertIn('return voice_arena.reserve(opxy::platform::voice_heap::kStockHeap); }', voice)
        self.assertNotIn('@', voice)
        self.assertIn('probe::release(voice_of(slot), shared, owner);', voice)
        self.assertIn('int probe_register() { return (probe_voice_heap_reserve(), sdk_register_engine(&record)); }',
                      registration)


class Layouts(unittest.TestCase):
    """The builder's experimental larger layout keeps every synth's voices in module memory."""
    def test_the_larger_memory_layout_places_every_pool_in_module_memory(self):
        heap, small = synth(dict(voiceBytes=65536, voiceCapacity=8)), synth(dict(voiceBytes=1024, voiceCapacity=8))
        older = synth(dict(voiceBytes=65536, voiceCapacity=8), sdk=(1, 17))
        self.assertEqual([voice_heap.on_heap(m, voice_heap.EXPANDED) for m in (heap, small, older)], [False] * 3)
        self.assertEqual([voice_heap.on_heap(m, voice_heap.STANDARD) for m in (heap, small, older)], [True, False, False])
        # Only a synth the standard layout puts on the heap moves, so only it has units for the larger layout.
        self.assertEqual([voice_heap.moves(m) for m in (heap, small, older)], [True, False, False])
        self.assertTrue(voice_heap.moves(fixture('voiceheap')))
        with self.assertRaisesRegex(ValueError, 'Unknown memory layout'):
            voice_heap.on_heap(heap, 'large')

    def test_its_units_are_the_static_ones_and_standard_is_unchanged(self):
        m = synth(dict(voiceBytes=65536, voiceCapacity=8, releaseCallback=1))
        with tempfile.TemporaryDirectory() as folder:
            text = lambda generate, **kw: generate(folder, m, **kw).read_text(encoding='utf-8')
            voice, registration = text(generate_voice), text(generate_registration)
            # The default is the standard layout: the heap arena, as before.
            self.assertEqual(voice, text(generate_voice, memory=voice_heap.STANDARD))
            self.assertEqual(registration, text(generate_registration, memory=voice_heap.STANDARD))
            self.assertIn('voice_arena.reserve', voice)
            expanded = text(generate_voice, memory=voice_heap.EXPANDED), text(generate_registration, memory=voice_heap.EXPANDED)
            # The larger layout's units are the static adapter's, word for word.
            with mock.patch.object(voice_heap, 'STATIC_VOICE_LIMIT', 1 << 30):
                self.assertFalse(voice_heap.on_heap(m))
                self.assertEqual(expanded, (text(generate_voice), text(generate_registration)))
        self.assertIn('struct Slot : opxy::platform::pool::SlotBase { Voice voice; ', expanded[0])
        for marker in ('voice_heap', 'voice_arena', 'voice_of'):
            self.assertNotIn(marker, ''.join(expanded))


class Budget(unittest.TestCase):
    def machine(self, name, **resources):
        m = fixture(name)
        m.definition['resources'].update(resources)
        return m

    def test_heap_voices_have_their_own_megabyte(self):
        self.assertEqual(voice_heap.VOICE_HEAP_LIMIT, 1024 * 1024)
        heap = self.machine('voiceheap')
        # Apart from the analysis allowance: both may be full at once.
        voice_heap.check_budget([heap, fixture('probesynth'), self.machine('probesample', sampleAnalysis=2 * 1024 * 1024)])
        # 1 MiB of voices exactly (+ 3 bytes of alignment slack) is refused; 4 bytes a voice less fits.
        fits = self.machine('voiceheap', voiceCapacity=27, voiceBytes=37448)
        self.assertLessEqual(voice_heap.arena_bytes(fits), voice_heap.VOICE_HEAP_LIMIT)
        voice_heap.check_budget([fits])
        over = self.machine('voiceheap', voiceCapacity=27, voiceBytes=37452)
        with self.assertRaisesRegex(ValueError, r'Heap voices \(voiceheap: 1048659 bytes\) exceed the 1048576 bytes'):
            voice_heap.check_budget([over])

    def test_the_megabyte_counts_every_heap_synth(self):
        many = [self.machine('voiceheap') for _ in range(7)]
        voice_heap.check_budget(many)  # 7 x 147,567 bytes
        with self.assertRaisesRegex(ValueError, r'exceed the 1048576 bytes'):
            voice_heap.check_budget(many + [self.machine('voiceheap')])

    def test_a_collection_with_heap_voices_checks_its_budget(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder) / 'voiceheap'
            shutil.copytree(FOLDER / 'voiceheap', root)
            definition = json.loads((root / 'definition.json').read_text(encoding='utf-8'))
            machines.collection([{'path': str(root)}])
            definition['resources'].update(voiceCapacity=200, voiceBytes=40012)
            (root / 'definition.json').write_text(json.dumps(definition), encoding='utf-8')
            core = (root / 'core.h').read_text(encoding='utf-8').replace('kEchoFrames = 4096', 'kEchoFrames = 10000')
            (root / 'core.h').write_text(core, encoding='utf-8')
            with self.assertRaisesRegex(ValueError, 'exceed the 1048576 bytes of stock heap'):
                machines.collection([{'path': str(root)}])

    def test_synths_a_build_loads_from_files_take_none_of_it(self):
        # Two pools of 560,336 bytes: together over the megabyte built in, nothing of it loaded (voice_heap.on_heap).
        with tempfile.TemporaryDirectory() as folder:
            entries = []
            for id in ('bigheapa', 'bigheapb'):
                root = Path(folder) / id
                shutil.copytree(FOLDER / 'voiceheap', root)
                for path in root.iterdir():
                    path.write_text(path.read_text(encoding='utf-8').replace('voiceheap', id), encoding='utf-8')
                definition = json.loads((root / 'definition.json').read_text(encoding='utf-8'))
                definition['resources'].update(voiceCapacity=27, voiceBytes=20012)
                (root / 'definition.json').write_text(json.dumps(definition), encoding='utf-8')
                core = (root / 'core.h').read_text(encoding='utf-8').replace('kEchoFrames = 4096', 'kEchoFrames = 5000')
                (root / 'core.h').write_text(core, encoding='utf-8')
                entries.append({'path': str(root)})
            with self.assertRaisesRegex(ValueError, r'Heap voices \(bigheapa, bigheapb: '):
                machines.collection(entries)
            self.assertEqual([m.id for m in machines.collection(entries, loadable=('bigheapa',))], ['bigheapa', 'bigheapb'])
            from tooling import native
            self.assertEqual([m.id for m in native.configuration(entries, loadable=('bigheapa', 'bigheapb'))[1]],
                             ['bigheapa', 'bigheapb'])


@unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
class HostTraces(unittest.TestCase):
    def build(self, m, core, engine, source, heap, prelude=None, idle=False):
        """Generates m's adapter with its voices on the heap or in module memory (and the
        idle capability's pieces if idle), compiles source beside it and returns the
        program's output."""
        limit = 0 if heap else 1 << 30
        with mock.patch.object(voice_heap, 'STATIC_VOICE_LIMIT', limit), tempfile.TemporaryDirectory() as directory:
            folder = Path(directory)
            self.assertEqual(voice_heap.on_heap(m), heap)
            generate_voice(folder, m, idle=idle)
            if prelude is None:
                prelude = HEAP_PRELUDE.replace('@BYTES@', str(voice_heap.arena_bytes(m))) if heap else STATIC_PRELUDE
            (folder / 'core.h').write_text(core, encoding='utf-8')
            (folder / 'engine.cpp').write_text(engine, encoding='utf-8')
            (folder / 'test.cpp').write_text(with_prelude(source, prelude), encoding='utf-8')
            binary = folder / ('test.exe' if os.name == 'nt' else 'test')
            command = [HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror', '-Wno-unused-function',
                       *('-I' + str(path) for path in (ROOT / 'sdk/include', *platform_files.INCLUDES, folder)),
                       str(folder / 'test.cpp'), '-o', str(binary)]
            result = subprocess.run(command, capture_output=True, text=True, timeout=120, **HIDDEN)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=120, **HIDDEN)
            self.assertEqual(result.returncode, 0, 'trace step %d failed' % result.returncode)
            return result.stdout

    def test_steals_fades_and_releases_trace_as_with_static_voices(self):
        # The adapter's own trace (synth_voice.cpp: steals, fades, waits, long random runs).
        trace = (ROOT / 'tests/fixtures/synth_voice.cpp').read_text(encoding='utf-8')
        old = 'total += slot.voice.initialized;'
        self.assertEqual(trace.count(old), 1)
        trace = trace.replace(old, 'total += voice_in(slot).initialized;')
        definition = copy.deepcopy(fixture('probesynth').definition)
        definition['id'] = 'probe'
        for i in range(4):
            parameter = copy.deepcopy(definition['parameters'][i])
            parameter.update(id='extra' + str(i), label='Extra ' + str(i), control=i)
            definition['parameters'].append(parameter)
            for preset in definition['presets'].values():
                preset[parameter['id']] = parameter['default']
        definition['resources'].update(voiceBytes=12, voiceAlignment=4, voiceCapacity=2, sharedBytes=0)
        validate_definition(definition, 'synth')
        m = SimpleNamespace(kind='synth', definition=definition, prefix='probe', native_name='probe',
                            identity=dict(engine=5, page=85), sdk=voice_heap.VOICE_HEAP_SDK)
        for heap in (False, True):
            with self.subTest(heap=heap):
                self.build(m, test_voices.CORE, test_voices.ENGINE, trace, heap)
        # The release callback's lifecycle (test_synth_release), voices read through voice_in.
        native, count = re.subn(r'(sdk_pool\.held\(static_cast<Handle\*>\(h\)\)|started)->voice\.', r'voice_in(*\1).',
                                test_synth_release.NATIVE)
        self.assertEqual(count, 4)
        release = synth(dict(voiceBytes=16, voiceAlignment=4, voiceCapacity=1, sharedBytes=12, releaseCallback=1))
        for heap in (False, True):
            with self.subTest(release=True, heap=heap):
                self.build(release, test_synth_release.CORE, test_synth_release.ENGINE, native, heap)

    def test_the_idle_cut_follows_a_heap_voice_as_a_static_one(self):
        # The idle capability's follower asks the engine's settled() of the held voice,
        # wherever it lives (test_voices' settle trace, both ways).
        m = synth(dict(voiceBytes=12, voiceAlignment=4, voiceCapacity=4, sharedBytes=0), sdk=machines.IDLE_SDK)
        with mock.patch.object(voice_heap, 'STATIC_VOICE_LIMIT', 0), tempfile.TemporaryDirectory() as folder:
            voice = generate_voice(folder, m, idle=True).read_text(encoding='utf-8')
        self.assertIn('sdk_settles::query(voice_of(*slot), shared)', voice)
        self.assertNotIn('slot->voice', voice)
        for heap in (False, True):
            with self.subTest(heap=heap):
                self.build(m, test_voices.CORE, test_voices.SETTLE_ENGINE, test_voices.SETTLE_DRIVER, heap, idle=True)

    ARENA = r'''#include "voice.cpp"
int destroyed[257];
opxy::u32 sdk_synth_title_slot(opxy::u32, opxy::u32 index) { return index; }
opxy::u32 sdk_voice_ticks() { return 0; }
int main() {
    // Boot reserved once: the voices plus room to align, aligned and zeroed over garbage.
    if (heap_reserved != 1 || probe_voice_heap_status() != 1 || heap_requests != 1) return 1;
    if (heap_locks != 1 || heap_unlocks != 1) return 8;
    if (heap_requested != sizeof(Voice) * kVoices + alignof(Voice) - 1) return 2;
    if (reinterpret_cast<unsigned char*>(voice_arena.voices) != heap_pool + 16) return 3;
    for (unsigned i = 0; i < sizeof(Voice) * kVoices; ++i)
        if (heap_pool[16 + i]) return 4;
    if (heap_pool[16 + sizeof(Voice) * kVoices] != 0xa5) return 5;
    // A second reservation keeps the first.
    if (voice_arena.reserve(host_heap) != 1 || heap_requests != 1) return 6;
    // Each slot's voice is its own, in order.
    for (unsigned i = 0; i < kVoices; ++i)
        if (&voice_of(voices[i]) != voice_arena.voices + i) return 7;
    return 0;
}
'''

    def test_the_arena_is_reserved_once_aligned_and_zeroed(self):
        core = test_voices.CORE.replace('struct Voice {', 'struct alignas(16) Voice {').replace(
            'opxy::u32 owner, notes, initialized;', 'opxy::u32 owner, notes, initialized, pad;')
        m = synth(dict(voiceBytes=16, voiceAlignment=16, voiceCapacity=2, sharedBytes=0))
        self.build(m, core, test_voices.ENGINE, self.ARENA, True)

    ROLES = r'''#include "voice.cpp"
int destroyed[257];
opxy::u32 sdk_synth_title_slot(opxy::u32, opxy::u32 index) { return index; }
opxy::u32 sdk_voice_ticks() { return 0; }
int main() {
    // Registering on the GUI role reserves nothing and takes no lock, however often.
    host_gui = 1;
    for (int i = 0; i < 3; ++i)
        if (voice_arena.reserve(host_heap) != 0 || heap_locks || heap_requests || voice_arena.voices) return 1;
    // The first registration on the audio role reserves, once.
    host_gui = 0;
    if (voice_arena.reserve(host_heap) != 1 || heap_requests != 1 || heap_locks != 1 || heap_unlocks != 1) return 2;
    // Later registrations on either role keep it, without the lock.
    for (opxy::u32 i = 0; i < 4; ++i) {
        host_gui = i % 2;
        if (voice_arena.reserve(host_heap) != 1 || heap_requests != 1 || heap_locks != 1) return 3;
    }
    return 0;
}
'''

    RACE = r'''#include "voice.cpp"
int destroyed[257];
opxy::u32 sdk_synth_title_slot(opxy::u32, opxy::u32 index) { return index; }
opxy::u32 sdk_voice_ticks() { return 0; }
static unsigned interleaved;
// Taking the lock, this caller finds the other caller has reserved in between.
static void racing_lock() {
    if (interleaved++ == 0) {
        voice_arena.reserve(host_heap);
    }
    ++heap_locks;
}
int main() {
    const opxy::platform::voice_heap::Heap racing = {stock_gui_role, host_exists, racing_lock, host_allocate, host_unlock};
    // The status is checked again under the lock: one allocation for two callers.
    if (voice_arena.reserve(racing) != 1 || heap_requests != 1 || heap_locks != 2 || heap_unlocks != 2) return 1;
    return 0;
}
'''

    UNCREATED = r'''#include "voice.cpp"
int destroyed[257];
opxy::u32 sdk_synth_title_slot(opxy::u32, opxy::u32 index) { return index; }
opxy::u32 sdk_voice_ticks() { return 0; }
static opxy::u32 absent() { return 0; }
int main() {
    // Before stock creates its heap (a zero mutex word), the arena is refused without
    // taking the lock or allocating, and never asked again.
    const opxy::platform::voice_heap::Heap uncreated = {stock_gui_role, absent, host_lock, host_allocate, host_unlock};
    if (voice_arena.reserve(uncreated) != 2 || heap_locks || heap_requests || voice_arena.voices) return 1;
    if (voice_arena.reserve(host_heap) != 2 || heap_locks || heap_requests) return 2;
    return 0;
}
'''

    def test_only_the_first_audio_role_registration_reserves(self):
        m = synth(dict(voiceBytes=12, voiceAlignment=4, voiceCapacity=2, sharedBytes=0))
        prelude = HOST_HEAP.replace('@BYTES@', str(voice_heap.arena_bytes(m)))
        for source in (self.ROLES, self.RACE, self.UNCREATED):
            with self.subTest(source=source[source.index('int main'):][:40]):
                self.build(m, test_voices.CORE, test_voices.ENGINE, source, True, prelude=prelude)

    REFUSED = r'''#include "voice.cpp"
int destroyed[257];
opxy::u32 sdk_synth_title_slot(opxy::u32, opxy::u32 index) { return index; }
opxy::u32 ticks = 1000;
opxy::u32 sdk_voice_ticks() { return ticks; }
static unsigned refusals;
opxy::u32 stock_gui_role() { return 0; }
static opxy::u32 exists() { return 1; }
static void nothing() {}
static void* refuse(opxy::u32) { ++refusals; return nullptr; }
static const opxy::platform::voice_heap::Heap refusing = {stock_gui_role, exists, nothing, refuse, nothing};
typedef int (*Method)(void*);
typedef int (*Render)(void*, opxy::i32*, const opxy::i32*);
static int method(void* handle, unsigned entry) {
    const void* const* table = *static_cast<const void* const* const*>(handle);
    if (entry == 4) {
        using Start = int (*)(void*, opxy::u32, opxy::u32);
        return reinterpret_cast<Start>(const_cast<void*>(table[entry]))(handle, 60, 127);
    }
    return reinterpret_cast<Method>(const_cast<void*>(table[entry]))(handle);
}
// Notes on many indices, rendered for blocks: every output word silent, no voice owned.
static int silent_run(unsigned seed) {
    opxy::i32 output[64], parameters[8] = {};
    void* handle[256];
    for (unsigned n = 0; n < 400; ++n) {
        seed = seed * 1103515245u + 12345u;
        const unsigned index = (seed >> 8) % 256;
        handle[index] = probe_factory(index);
        if (method(handle[index], 4)) return 1;
        for (unsigned b = 0; b < 3; ++b) {
            for (opxy::i32& word : output) word = -7;
            const void* const* table = *static_cast<const void* const* const*>(handle[index]);
            reinterpret_cast<Render>(const_cast<void*>(table[2]))(handle[index], output, parameters);
            for (opxy::i32 word : output) if (word) return 2;
            ticks += 5;
        }
        if (n % 7 == 0) method(handle[index], 0);
    }
    for (const Slot& slot : voices) if (slot.owner) return 3;
    for (int count : destroyed) if (count) return 4;
    return 0;
}
int main() {
    // Before boot reserves, nothing sounds and no note takes a voice.
    if (probe_voice_heap_status() != 0) return 10;
    if (int failed = silent_run(1)) return 10 + failed;
    // The heap refuses: the status says so, and it is never asked again.
    if (voice_arena.reserve(refusing) != 2 || probe_voice_heap_status() != 2 || voice_arena.voices) return 20;
    if (voice_arena.reserve(refusing) != 2 || refusals != 1) return 21;
    if (int failed = silent_run(2)) return 30 + failed;
    return 0;
}
'''

    def test_a_refused_arena_leaves_the_synth_silent_with_a_status(self):
        m = synth(dict(voiceBytes=12, voiceAlignment=4, voiceCapacity=2, sharedBytes=0))
        # No reservation before main: the trace plays as before boot reserves, then as the heap refused.
        self.build(m, test_voices.CORE, test_voices.ENGINE, self.REFUSED, True, prelude='')

    AUDIO = r'''#include "voice.cpp"
#include <cstdio>
opxy::u32 sdk_synth_title_slot(opxy::u32, opxy::u32 index) { return index; }
unsigned long long cycles = 1ull << 40;
opxy::u32 sdk_voice_ticks() { return static_cast<opxy::u32>(cycles >> 17); }
typedef int (*Start)(void*, opxy::u32, opxy::u32);
typedef int (*Render)(void*, opxy::i32*, const opxy::i32*);
int main() {
    if (heap_reserved != 1) return 1;
    // Twelve notes sound at a time over nine voices: notes end, take free voices and steal.
    const opxy::i32 parameters[8] = {0x30000000, 0x50000000, 0x7fffffff, 0x20000000};
    void* handle[256];
    unsigned sounding[12], count = 0, next = 0;
    unsigned long long sum = 0;
    for (unsigned block = 0; block < 600; ++block) {
        if (block % 5 == 0) {
            const unsigned index = (next++ * 37 + 11) % 256;
            if (count == 12) { for (unsigned i = 1; i < count; ++i) sounding[i - 1] = sounding[i]; --count; }
            sounding[count++] = index;
            handle[index] = voiceheap_factory(index);
            const void* const* table = *static_cast<const void* const* const*>(handle[index]);
            reinterpret_cast<Start>(const_cast<void*>(table[4]))(handle[index], 60, 127);
        }
        for (unsigned i = 0; i < count; ++i) {
            opxy::i32 output[64];
            void* h = handle[sounding[i]];
            const void* const* table = *static_cast<const void* const* const*>(h);
            reinterpret_cast<Render>(const_cast<void*>(table[2]))(h, output, parameters);
            for (opxy::i32 word : output) { std::printf("%ld\n", static_cast<long>(word)); sum += word < 0 ? -word : word; }
        }
        cycles += 580352;
    }
    return sum ? 0 : 2;
}
'''

    def test_the_probe_sounds_the_same_from_the_heap(self):
        # The voiceheap probe, static and heap, renders the same words for the same notes.
        m = fixture('voiceheap')
        engine = (FOLDER / 'voiceheap/engine.cpp').read_text(encoding='utf-8')
        # The host has no stock pitch buffer: a fixed increment stands in for it.
        self.assertEqual(engine.count('pitch[i]'), 1)
        engine = engine.replace('pitch[i]', '0x0147ae14u')
        core = (FOLDER / 'voiceheap/core.h').read_text(encoding='utf-8')
        outputs = [self.build(m, core, engine, self.AUDIO, heap) for heap in (False, True)]
        self.assertGreater(len(outputs[0]), 100000)
        self.assertEqual(outputs[0], outputs[1])


@unittest.skipUnless((TOOLS / ('bfin-elf-g++' + ('.exe' if os.name == 'nt' else ''))).is_file(),
                     'No Blackfin toolchain in local/toolchain (python sdk.py toolchain fetch, or set OPXY_TEST_COMPILER)')
class NativeLink(unittest.TestCase):
    def test_two_heap_synths_link_beside_a_static_one(self):
        with tempfile.TemporaryDirectory(prefix='voice-heap-') as folder:
            second = Path(folder) / 'voiceheapb'
            shutil.copytree(FOLDER / 'voiceheap', second)
            for name in ('definition.json', 'core.h', 'engine.cpp', 'display.h', 'display.cpp', 'panel.svg.fragment'):
                path = second / name
                text = path.read_text(encoding='utf-8').replace('voiceheap', 'voiceheapb')
                path.write_text(text.replace('"Voice Heap"', '"Voice Heap B"'), encoding='utf-8')
            out = Path(folder) / 'module'
            result = subprocess.run([sys.executable, str(ROOT / 'sdk.py'), 'compile', '--machine', str(FOLDER / 'probesynth'),
                                     '--machine', str(FOLDER / 'voiceheap'), '--machine', str(second),
                                     '--toolchain', str(TOOLS), '--compiler', str(TOOLS.parent), '--out', str(out)],
                                    capture_output=True, text=True, timeout=1200, cwd=ROOT, **HIDDEN)
            self.assertEqual(result.returncode, 0, result.stdout[-4000:] + result.stderr[-4000:])
            report = json.loads((out / 'compile-report.json').read_text(encoding='utf-8'))
            pool = voice_heap.pool_bytes(fixture('voiceheap').definition['resources'])
            self.assertEqual(report['heap_voices'], {'voiceheap': pool + 3, 'voiceheapb': pool + 3})
            self.assertIn('Heap voices, reserved from the stock heap at boot: voiceheap 144.1 KiB', result.stdout)
            for name in ('voiceheap', 'voiceheapb'):
                with self.subTest(machine=name):
                    # Module memory holds the bookkeeping and handles, not the voices.
                    self.assertLess(report['memory'][name]['state_bytes'], pool // 10)
            objdump = TOOLS / ('bfin-elf-objdump' + ('.exe' if os.name == 'nt' else ''))
            symbols = subprocess.run([str(objdump), '-t', str(out / 'module.elf')], capture_output=True, text=True,
                                     **HIDDEN).stdout
            for name in ('voiceheap', 'voiceheapb'):
                self.assertRegex(symbols, rf'(?m) g +F \.text\s+\S+ _?{name}_voice_heap_reserve$')
            self.assertNotIn('probesynth_voice_heap', symbols)


    def test_the_larger_memory_layout_builds_its_voices_into_module_memory(self):
        # native.layout_objects: the heap synth's voice and registration units, rebuilt for the standard
        # layout to the compiled objects and built again with the voices as module state.
        from tooling import native
        from tooling.pipeline import tool_paths
        with tempfile.TemporaryDirectory(prefix='voice-layout-') as folder:
            out = Path(folder) / 'module'
            result = subprocess.run([sys.executable, str(ROOT / 'sdk.py'), 'compile', '--machine', str(FOLDER / 'probesynth'),
                                     '--machine', str(FOLDER / 'voiceheap'), '--toolchain', str(TOOLS),
                                     '--compiler', str(TOOLS.parent), '--out', str(out)],
                                    capture_output=True, text=True, timeout=1200, cwd=ROOT, **HIDDEN)
            self.assertEqual(result.returncode, 0, result.stdout[-4000:] + result.stderr[-4000:])
            report = json.loads((out / 'compile-report.json').read_text(encoding='utf-8'))
            profile, machines_, _definitions = native.configuration(
                [{'path': str(FOLDER / 'probesynth')}, {'path': str(FOLDER / 'voiceheap')}])
            self.assertIn('experimental_memory', profile)
            objects = {name: (out / name).read_bytes() for name in report['objects']}
            built = native.layout_objects(Path(folder) / 'layout', tool_paths(TOOLS), TOOLS.parent, profile, machines_,
                                          objects, report.get('benchmark_sweep', False))
            self.assertEqual(sorted(built), ['voiceheap/registration.o', 'voiceheap/voice.o'])
            # Another build's object for the standard layout is refused: the rebuild must match.
            changed = dict(objects, **{'voiceheap/voice.o': objects['voiceheap/voice.o'] + b'x'})
            with self.assertRaisesRegex(ValueError, 'differs from the native build'):
                native.layout_objects(Path(folder) / 'again', tool_paths(TOOLS), TOOLS.parent, profile, machines_, changed,
                                      report.get('benchmark_sweep', False))
            objdump = TOOLS / ('bfin-elf-objdump' + ('.exe' if os.name == 'nt' else ''))
            def listing(data, *flags):
                path = Path(folder) / 'probe.o'
                path.write_bytes(data)
                return subprocess.run([str(objdump), *flags, str(path)], capture_output=True, text=True, **HIDDEN).stdout
            pool = voice_heap.pool_bytes(fixture('voiceheap').definition['resources'])
            bss = lambda data: sum(int(line.split()[2], 16) for line in listing(data, '-h').splitlines()
                                   if len(line.split()) > 2 and line.split()[1].startswith('.bss'))
            # The voices are module state with the larger layout, and nothing reserves heap.
            self.assertGreaterEqual(bss(built['voiceheap/voice.o']), pool)
            self.assertLess(bss(objects['voiceheap/voice.o']), pool // 10)
            for name, data in built.items():
                self.assertNotIn('voice_heap', listing(data, '-t'), name)
            # A collection without heap voices, or a profile without the layout, builds none.
            self.assertEqual(native.layout_objects(Path(folder) / 'none', tool_paths(TOOLS), TOOLS.parent, profile,
                                                   machines_[:1], objects), {})
            plain = {k: v for k, v in profile.items() if k != 'experimental_memory'}
            self.assertEqual(native.layout_objects(Path(folder) / 'none2', tool_paths(TOOLS), TOOLS.parent, plain,
                                                   machines_, objects), {})

    def test_sdk_py_builds_the_larger_memory_layout_with_the_builders_units(self):
        # sdk.py compile --memory expanded keeps a heap synth's voices in module memory, compiling its voice and
        # registration units exactly as a browser kit carries them for the builder's larger-memory option
        # (native.layout_objects, builder/core.mjs memoryKit); every other object is the standard build's.
        from tooling import native
        from tooling.pipeline import tool_paths
        machines_ = (FOLDER / 'probesynth', FOLDER / 'voiceheap')
        with tempfile.TemporaryDirectory(prefix='voice-expanded-') as folder:
            def compile_(name, *memory):
                out = Path(folder) / name
                result = subprocess.run([sys.executable, str(ROOT / 'sdk.py'), 'compile', *memory,
                                         *(a for m in machines_ for a in ('--machine', str(m))), '--toolchain', str(TOOLS),
                                         '--compiler', str(TOOLS.parent), '--out', str(out)],
                                        capture_output=True, text=True, timeout=1200, cwd=ROOT, **HIDDEN)
                self.assertEqual(result.returncode, 0, result.stdout[-4000:] + result.stderr[-4000:])
                return out, result.stdout, json.loads((out / 'compile-report.json').read_text(encoding='utf-8'))
            standard, _out, before = compile_('standard')
            expanded, stdout, report = compile_('expanded', '--memory', 'expanded')
            pool = voice_heap.pool_bytes(fixture('voiceheap').definition['resources'])
            # Standard memory is unchanged: the voices stay on the heap.
            self.assertNotIn('module_memory', before)
            self.assertEqual(before['heap_voices'], {'voiceheap': pool + 3})
            self.assertLess(before['memory']['voiceheap']['state_bytes'], pool // 10)
            # With the larger layout they are module state, and nothing reserves stock heap.
            self.assertEqual(report['module_memory'], 'expanded')
            self.assertNotIn('heap_voices', report)
            self.assertNotIn('Heap voices, reserved from the stock heap', stdout)
            self.assertGreaterEqual(report['memory']['voiceheap']['state_bytes'], pool)
            objdump = TOOLS / ('bfin-elf-objdump' + ('.exe' if os.name == 'nt' else ''))
            symbols = subprocess.run([str(objdump), '-t', str(expanded / 'module.elf')], capture_output=True, text=True,
                                     **HIDDEN).stdout
            self.assertNotIn('voice_heap', symbols)
            # The moved units are the kit's larger-layout units; every other object is the standard build's.
            profile, collection, _definitions = native.configuration([{'path': str(m)} for m in machines_])
            objects = {name: (standard / name).read_bytes() for name in before['objects']}
            built = native.layout_objects(Path(folder) / 'layout', tool_paths(TOOLS), TOOLS.parent, profile, collection,
                                          objects, before.get('benchmark_sweep', False))
            self.assertEqual(sorted(report['objects']), sorted(before['objects']))
            for name in report['objects']:
                with self.subTest(object=name):
                    self.assertEqual((expanded / name).read_bytes(), built.get(name, objects[name]))

    def layout_matches_the_native_builds(self, folder, machines_, hot_plan=None):
        """sdk.py compile of probesynth and `machines_` (heap synth folders) at both layouts, with hot_code
        offered when `hot_plan` is given: native.layout_objects takes the standard build's objects back and
        gives sdk.py compile --memory expanded's. Returns both builds' objects by layout."""
        from test_hot_code import settings_extension
        from tooling import native
        from tooling.machines import read_collection
        from tooling.pipeline import tool_paths
        data = {'schema': 1, 'machines': [{'path': str(m)} for m in (FOLDER / 'probesynth', *machines_)]}
        if hot_plan is not None:
            data['extensions'] = [{'path': str(settings_extension(self, ['hot_code']))}]
            (Path(folder) / 'plan.json').write_text(json.dumps(hot_plan), encoding='utf-8')
            data['hot_code'] = 'plan.json'
        collection = Path(folder) / 'collection.json'
        collection.write_text(json.dumps(data), encoding='utf-8')
        builds = {}
        for memory in ('standard', 'expanded'):
            out = Path(folder) / memory
            result = subprocess.run([sys.executable, str(ROOT / 'sdk.py'), 'compile', '--collection', str(collection),
                                     '--memory', memory, '--toolchain', str(TOOLS), '--compiler', str(TOOLS.parent),
                                     '--out', str(out)], capture_output=True, text=True, timeout=1200, cwd=ROOT, **HIDDEN)
            self.assertEqual(result.returncode, 0, result.stdout[-4000:] + result.stderr[-4000:])
            report = json.loads((out / 'compile-report.json').read_text(encoding='utf-8'))
            builds[memory] = {name: (out / name).read_bytes() for name in report['objects']}
        profile, collection_, _definitions = native.configuration(read_collection(collection))
        self.assertEqual(native.hot_code_offered(collection_, profile), hot_plan is not None)
        built = native.layout_objects(Path(folder) / 'layout', tool_paths(TOOLS), TOOLS.parent, profile, collection_,
                                      builds['standard'], report.get('benchmark_sweep', False))
        self.assertEqual(sorted(built), sorted(f'{Path(m).name}/{s}.o' for m in machines_ for s in voice_heap.PLACED_STEPS))
        for name, data in built.items():
            with self.subTest(object=name):
                self.assertEqual(data, builds['expanded'][name])
        return builds

    def heap_synth_copy(self, folder, name, resources=None, engine=''):
        """The voiceheap fixture as machine `name`, its resources updated with `resources` and `engine`
        appended to its engine."""
        copy_ = Path(folder) / name
        shutil.copytree(FOLDER / 'voiceheap', copy_)
        for file in ('definition.json', 'core.h', 'engine.cpp', 'display.h', 'display.cpp', 'panel.svg.fragment'):
            path = copy_ / file
            path.write_text(path.read_text(encoding='utf-8').replace('voiceheap', name), encoding='utf-8')
        if resources:
            data = json.loads((copy_ / 'definition.json').read_text(encoding='utf-8'))
            data['resources'].update(resources)
            (copy_ / 'definition.json').write_text(json.dumps(data), encoding='utf-8')
        with (copy_ / 'engine.cpp').open('a', encoding='utf-8') as f:
            f.write(engine)
        return copy_

    def test_the_larger_memory_layout_rebuilds_a_collection_offering_hot_code(self):
        # A collection offering hot_code compiles each machine's own units with one section per function, its
        # listed hot functions' renamed (native.compile_machine_cxx): the larger layout's rebuild does too, or a
        # kit of the collection is refused.
        from test_hot_code import PLAN
        from tooling import native
        hot = 'voiceheaph_hot_probe'
        with tempfile.TemporaryDirectory(prefix='voice-layout-hot-') as folder:
            synth = self.heap_synth_copy(folder, 'voiceheaph',
                                         engine=f'\nextern "C" int {hot}(int x) {{ return x * 3 + 1; }}\n')
            (synth / native.HOT_FUNCTIONS).write_text(json.dumps({'schema': 1, 'functions': [hot]}), encoding='utf-8')
            builds = self.layout_matches_the_native_builds(folder, [synth], PLAN)
            objdump = TOOLS / ('bfin-elf-objdump' + ('.exe' if os.name == 'nt' else ''))
            probe = Path(folder) / 'probe.o'
            for memory, objects in builds.items():
                probe.write_bytes(objects['voiceheaph/voice.o'])
                headers = subprocess.run([str(objdump), '-h', str(probe)], capture_output=True, text=True,
                                         **HIDDEN).stdout
                self.assertIn(native.HOT_SECTION + hot, headers, memory)

    def test_the_larger_memory_layout_rebuilds_a_rom_float_heap_synth(self):
        # A romFloat machine's objects call the ROM's float entries (native.finish_machine_object): the larger
        # layout's rebuilt ones do too.
        with tempfile.TemporaryDirectory(prefix='voice-layout-float-') as folder:
            synth = self.heap_synth_copy(folder, 'voiceheapf', {'romFloat': 1}, (
                '\nextern "C" int voiceheapf_scale(int x) { return static_cast<int>(static_cast<float>(x) * 0.5f); }\n'))
            (synth / 'machine.json').write_text(json.dumps({'schema': 1, 'sdk': '1.34', 'kind': 'synth',
                                                            'description': 'Test: a heap synth with ROM float.'}),
                                                encoding='utf-8')
            builds = self.layout_matches_the_native_builds(folder, [synth])
            for memory, objects in builds.items():
                self.assertIn(b'opxy_rom_mulsf3', objects['voiceheapf/voice.o'], memory)


if __name__ == '__main__':
    unittest.main()
