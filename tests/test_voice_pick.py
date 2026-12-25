"""The synth voice adapter, taking the lowest free voice in one step, sweeping at a counted block only the voices
it could free (none when every owned voice rendered since the last one and no note waits) and leaving a render that
holds its voice the waiting steps, chooses what the full scan and sweep chose: every engine callback (which voice,
which owner), the adapter's whole shared state after every call (voices, handles, block count) and every rendered
word of the adapter (sdk/platform/opxy-1.2.1/audio/voice.cpp.in) equal those of the adapter
without that step (tests/fixtures/voice_scan.cpp.in), on seeded random call streams: stock-like play on fixed and
moving voice indices with releases, restarts, takes and clock pauses, and calls in any order
(tests/fixtures/voice_pick.cpp). Capacities 1 to 256, with and without the release callback."""
from tooling import platform_files
import copy
import os
from pathlib import Path
import subprocess
import tempfile
from types import SimpleNamespace
import unittest
from unittest import mock

from tooling import adapters
from tooling.adapters import generate_voice
from tooling.definitions import validate_definition
from test_sample_services import HOST_CXX
from machine_fixtures import fixture
from tooling.language import PORTABLE_STD

ROOT = Path(__file__).resolve().parents[1]
FIXTURES = ROOT / 'tests/fixtures'
HIDDEN = dict(creationflags=subprocess.CREATE_NO_WINDOW) if os.name == 'nt' else {}
CORE = '''#pragma once
#include <opxy/audio.hpp>
void trace(unsigned what, const void* voice, opxy::u32 owner);
namespace probe {
struct Voice { opxy::u32 owner, notes, renders, releases; };
struct Shared {};
}
'''
# A machine whose every callback is traced and whose output words tell its voice's history.
ENGINE = '''#include "core.h"
namespace probe {
inline void initialize(Voice& voice, Shared&, opxy::u32 owner) { voice.owner = owner; trace(1, &voice, owner); }
inline void start(Voice& voice, Shared&, opxy::u32 owner) { ++voice.notes; trace(2, &voice, owner); }
inline void destroy(Voice& voice, Shared&, opxy::u32 owner) { trace(3, &voice, owner); }
@RELEASE@inline void render(Voice& voice, Shared&, opxy::u32 owner, opxy::Output output, opxy::Parameters, opxy::Pitch) {
    trace(4, &voice, owner);
    ++voice.renders;
    for (unsigned i = 0; i < opxy::block_frames; ++i)
        output[i] = static_cast<opxy::i32>((voice.owner << 20) ^ (voice.notes << 12) ^ (voice.renders << 4) ^ i) << 2;
}
}
'''
RELEASE = ('inline void release(Voice& voice, Shared&, opxy::u32 owner) { ++voice.releases; '
           'trace(5, &voice, owner); }\n')


def machine(capacity, release):
    definition = copy.deepcopy(fixture('probesynth').definition)
    definition['id'] = 'probe'
    definition['resources'].update(voiceBytes=16, voiceAlignment=4, voiceCapacity=capacity, sharedBytes=0)
    if release:
        definition['resources']['releaseCallback'] = 1
    validate_definition(definition, 'synth')
    return SimpleNamespace(kind='synth', definition=definition, prefix='probe', native_name='probe',
                           identity=dict(engine=5, page=85))


def reference_expand(template, values, destination, **kwargs):
    """adapters.expand, with the synth adapter's template taken from the reference copy."""
    if template == 'voice.cpp.in':
        # The reference keeps the adapter's release handling in its own text, as the template had it
        # before the pool moved into VoicePool.hpp (static voices, machine `probe`).
        release = values['RELEASE_METHOD'] == 'probe_release'
        values = dict(values, VOICE_START_GUARD='', RELEASE_STATE=', released' if release else '',
                      RELEASE_CLEAR='    handle->released = 0;' if release else '',
                      RELEASE_PENDING='    if (handle->released) probe::release(slot.voice, shared, id);' if release else '',
                      RELEASE_FUNCTION='''int probe_release(void* self) {
    Handle* handle = static_cast<Handle*>(self);
    if (Slot* slot = held(handle))
        probe::release(slot->voice, shared, slot->owner);
    handle->released = 1;
    return 0;
}
''' if release else '')
        return EXPAND('voice_scan.cpp.in', values, destination, root=FIXTURES)
    return EXPAND(template, values, destination, **kwargs)


EXPAND = adapters.expand


@unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
class VoicePick(unittest.TestCase):
    def build(self, folder, m, release, reference):
        folder.mkdir()
        if reference:
            with mock.patch.object(adapters, 'expand', reference_expand):
                generate_voice(folder, m)
        else:
            generate_voice(folder, m)
        (folder / 'core.h').write_text(CORE, encoding='utf-8')
        (folder / 'engine.cpp').write_text(ENGINE.replace('@RELEASE@', RELEASE if release else ''), encoding='utf-8')
        binary = folder / ('pick.exe' if os.name == 'nt' else 'pick')
        command = [HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror', '-Wno-unused-function',
                   *('-I' + str(path) for path in (ROOT / 'sdk/include', *platform_files.INCLUDES, folder)),
                   *(('-DOPXY_REFERENCE_POOL',) if reference else ()),
                   '-include', str(folder / 'core.h'), str(FIXTURES / 'voice_pick.cpp'), '-o', str(binary)]
        result = subprocess.run(command, capture_output=True, text=True, timeout=180, **HIDDEN)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        return binary

    def streams(self, binary, segments, seed):
        result = subprocess.run([str(binary), str(segments), str(seed)], capture_output=True, text=True,
                                timeout=300, **HIDDEN)
        self.assertEqual(result.returncode, 0, result.stderr)
        return result.stdout.splitlines()

    def test_every_stream_makes_the_same_calls_and_words_as_the_full_scan(self):
        # More with OPXY_TEST_VOICE_PICK_SEGMENTS and OPXY_TEST_VOICE_PICK_SEEDS: the PR's
        # proof ran 2,000 segments x 20 seeds for each capacity and release case.
        segments = int(os.environ.get('OPXY_TEST_VOICE_PICK_SEGMENTS', '200'))
        seeds = range(1, 1 + int(os.environ.get('OPXY_TEST_VOICE_PICK_SEEDS', '3')))
        stale = 0
        with tempfile.TemporaryDirectory() as directory:
            for capacity, release in ((1, False), (2, True), (4, False), (8, True), (16, False), (26, True),
                                      (27, False), (256, True)):
                m = machine(capacity, release)
                case = Path(directory) / f'{capacity}-{int(release)}'
                case.mkdir()
                new = self.build(case / 'pick', m, release, False)
                old = self.build(case / 'scan', m, release, True)
                for seed in seeds:
                    with self.subTest(capacity=capacity, release=release, seed=seed):
                        a, b = self.streams(old, segments, seed), self.streams(new, segments, seed)
                        self.assertEqual(len(a), segments)
                        first = next((i for i, (x, y) in enumerate(zip(a, b)) if x != y), None)
                        self.assertIsNone(first, f'first differing segment: {first}: {a[first] if first is not None else ""} '
                                                 f'against {b[first] if first is not None else ""}')
                        self.assertGreater(int(a[-1].split()[3]), 1000)  # the streams called the engine
                        stale += int(a[-1].split()[4])
        # Taking a free voice first (in one step) skips the scan's questions to the owned voices below the lowest free one: whether
        # an ended note frees one (the hashes above), and forgetting a stale waiting note. At no call of any stream
        # did such a voice hold one: the last counted block's sweep has always forgotten it first.
        self.assertEqual(stale, 0)

    def test_the_pool_s_shortcuts_are_in_the_template_only(self):
        # The new template takes the lowest free voice in one step, sweeps at a counted block only the voices it
        # could free, and leaves a render that holds its voice the waiting steps; the reference does none of these.
        # The pool every synth adapter shares (VoicePool.hpp), which the template includes.
        text = (ROOT / 'sdk/platform/opxy-1.2.1/audio/VoicePool.hpp').read_text(encoding='utf-8')
        reference = (FIXTURES / 'voice_scan.cpp.in').read_text(encoding='utf-8')
        for line in ('    if (const u32 freeBits = ~ownedBits & (0xffffffffu >> (32 - count))) {\n',
                     '        } else if (const u32 quiet = ownedBits & ~renderedBits) {\n',
                     '    if (__builtin_expect(!held(handle) && (handle->slot | handle->wants), 0)) {\n'):
            self.assertIn(line, text)
            self.assertNotIn(line, reference)


if __name__ == '__main__':
    unittest.main()
