"""The synth voice adapter (sdk/platform/opxy-1.2.1/voice.cpp.in) played as stock plays chords: overlapping
chords during release tails, stock's steals at the track limit, retriggers of notes still sounding. Every block
stock renders a sounding or releasing note must carry the machine's audio (tests/fixtures/voice_chords.cpp).

The adapter infers a note's end from renders and the cycle clock. Two cases make it free a voice whose note still
sounds: an audio stall that runs the clock past its 60-tick pause before a note-on, and an index rendered twice in
one block. Before the fix such a note rendered silence until its index's next note, whole chords at a time; now
its next render takes a free voice again."""
import copy
import os
from pathlib import Path
import subprocess
import tempfile
from types import SimpleNamespace
import unittest

from tooling.adapters import generate_voice
from tooling.definitions import validate_definition
from test_sample_services import HOST_CXX
from machine_fixtures import fixture

ROOT = Path(__file__).resolve().parents[1]
FIXTURES = ROOT / 'tests/fixtures'
HIDDEN = dict(creationflags=subprocess.CREATE_NO_WINDOW) if os.name == 'nt' else {}
CORE = '''#pragma once
#include <opxy/audio.hpp>
namespace probe {
struct Voice { opxy::u32 owner, notes, renders, releases; };
struct Shared {};
}
'''
# A machine that is never silent: every render writes nonzero words.
ENGINE = '''#include "core.h"
namespace probe {
inline void initialize(Voice& voice, Shared&, opxy::u32 owner) { voice.owner = owner; }
inline void start(Voice& voice, Shared&, opxy::u32) { ++voice.notes; }
inline void destroy(Voice&, Shared&, opxy::u32) {}
@RELEASE@inline void render(Voice& voice, Shared&, opxy::u32, opxy::Output output, opxy::Parameters, opxy::Pitch) {
    ++voice.renders;
    for (unsigned i = 0; i < opxy::block_frames; ++i) output[i] = 0x1000 + static_cast<opxy::i32>(i);
}
}
'''
RELEASE = 'inline void release(Voice& voice, Shared&, opxy::u32) { ++voice.releases; }\n'
MODES = {0: 'stock flow', 1: 'audio stall', 2: 'double render'}


def machine(capacity, release):
    definition = copy.deepcopy(fixture('probesynth').definition)
    definition['id'] = 'probe'
    definition['resources'].update(voiceBytes=16, voiceAlignment=4, voiceCapacity=capacity, sharedBytes=0)
    if release:
        definition['resources']['releaseCallback'] = 1
    validate_definition(definition, 'synth')
    return SimpleNamespace(kind='synth', definition=definition, prefix='probe', native_name='probe',
                           identity=dict(engine=5, page=85))


@unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
class VoiceChords(unittest.TestCase):
    def build(self, folder, capacity, release):
        folder.mkdir()
        generate_voice(folder, machine(capacity, release))
        (folder / 'core.h').write_text(CORE, encoding='utf-8')
        (folder / 'engine.cpp').write_text(ENGINE.replace('@RELEASE@', RELEASE if release else ''), encoding='utf-8')
        binary = folder / ('chords.exe' if os.name == 'nt' else 'chords')
        command = [HOST_CXX, '-std=c++11', '-O2', '-Wall', '-Werror', '-Wno-unused-function',
                   *('-I' + str(path) for path in (ROOT / 'sdk/include', ROOT / 'sdk/platform/opxy-1.2.1', folder)),
                   '-include', str(folder / 'core.h'), str(FIXTURES / 'voice_chords.cpp'), '-o', str(binary)]
        result = subprocess.run(command, capture_output=True, text=True, timeout=180, **HIDDEN)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        return binary

    def play(self, binary, mode, seed, chords, limit, moved):
        result = subprocess.run([str(binary), str(mode), str(seed), str(chords), str(limit), str(moved)],
                                capture_output=True, text=True, timeout=300, **HIDDEN)
        self.assertEqual(result.returncode, 0, result.stderr)
        return [int(word) for word in result.stdout.split()]

    def test_every_sounding_note_is_heard(self):
        # More with OPXY_TEST_VOICE_CHORDS: chords per stream (the PR's proof ran 2,000 x 8 seeds).
        chords = int(os.environ.get('OPXY_TEST_VOICE_CHORDS', '300'))
        with tempfile.TemporaryDirectory() as directory:
            # Capacity 27 (the whole pool) and 8 (one track's notes plus the spare), with and without the
            # release callback. Stock's indices are fixed; on moved indices a pool of 8 starts some notes of a
            # new chord a block or two late, by design (docs/abi-1.2.1.md, "Synth voices"), so only the whole
            # pool plays them.
            for capacity, release, cases in ((27, False, ((8, 0), (4, 1))), (8, True, ((8, 0), (4, 0)))):
                binary = self.build(Path(directory) / f'{capacity}-{int(release)}', capacity, release)
                for mode in MODES:
                    for limit, moved in cases:
                        for seed in (1, 2, 3):
                            with self.subTest(capacity=capacity, release=release, mode=MODES[mode], limit=limit,
                                              moved=moved, seed=seed):
                                notes, silent_notes, silent_blocks, longest = self.play(
                                    binary, mode, seed, chords, limit, moved)
                                self.assertGreater(notes, chords * 2)
                                self.assertEqual((silent_notes, silent_blocks, longest), (0, 0, 0))


if __name__ == '__main__':
    unittest.main()
