"""Control smoothing (SDK 1.32): opxy::smooth::Word, a control word followed once a block as stock's
synth engines follow their continuous knobs, against a model of the same integer steps and inline on
the device; and the synth voice adapter and browser preview, which smooth a 1.32 synth's continuous
controls before render and leave stepped ones, and older machines, as they were."""
import copy
import os
from pathlib import Path
import random
import subprocess
import tempfile
from types import SimpleNamespace
import unittest

from tooling import machines
from tooling.adapters import generate_voice, generate_voice_preview
from tooling.definitions import ROOT, SMOOTHING, SMOOTHING_SDK, smoothing_shares, validate_definition
from tooling.native import CXX_FLAGS
from machine_fixtures import fixture
from test_divide import blackfin_compiler
from test_sample_services import HOST_CXX

MAXIMUM = 2147483647
SHARES = {'fast': 0x1999999a, 'medium': 0x0ccccccd, 'slow': 0x07ae147b}
SNAP = 1 << 21

# Reads "share target" lines; prints the word each block. "restart" restarts.
PROGRAM = r'''
#include <opxy/smooth.hpp>
#include <cstdio>
#include <cstring>
int main() {
    static opxy::smooth::Word word; // zeroed, as a voice's storage
    char command[16];
    long share, target;
    while (std::scanf("%15s", command) == 1) {
        if (!std::strcmp(command, "restart")) { word.restart(); continue; }
        if (std::sscanf(command, "%ld", &share) != 1 || std::scanf("%ld", &target) != 1) return 1;
        std::printf("%ld\n", static_cast<long>(word.glide(static_cast<opxy::i32>(target),
                                                           static_cast<opxy::i32>(share))));
    }
    return 0;
}
'''

DEVICE = r'''
#include <opxy/smooth.hpp>
opxy::i32 knob(opxy::smooth::Word& word, opxy::i32 target) { return word.glide(target, opxy::smooth::fast); }
'''


def multiply(a, b):
    """q31::multiply: the product shifted down 31, toward minus infinity, held below the maximum."""
    return min((a * b) >> 31, MAXIMUM)


def model(steps):
    value, started, out = 0, False, []
    for step in steps:
        if step == 'restart':
            started = False
            continue
        share, target = step
        if not started:
            value, started = target, True
        else:
            distance = target - value
            value = value + multiply(distance, share) if abs(distance) >= SNAP else target
        out.append(value)
    return out


@unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
class SmoothTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.directory = tempfile.TemporaryDirectory()
        source, cls.program = Path(cls.directory.name) / 'smooth.cpp', Path(cls.directory.name) / 'smooth'
        source.write_text(PROGRAM)
        subprocess.run([HOST_CXX, '-std=c++11', '-O2', '-Wall', '-Werror', '-I', str(ROOT / 'sdk/include'),
                        str(source), '-o', str(cls.program)], check=True)

    @classmethod
    def tearDownClass(cls):
        cls.directory.cleanup()

    def run_steps(self, steps):
        text = ''.join('restart\n' if s == 'restart' else f'{s[0]} {s[1]}\n' for s in steps)
        result = subprocess.run([str(self.program)], input=text, capture_output=True, text=True, check=True)
        return [int(line) for line in result.stdout.split()]

    def test_first_word_and_restart_take_the_word_at_once(self):
        steps = [(SHARES['fast'], 1000), (SHARES['fast'], MAXIMUM), 'restart', (SHARES['fast'], 12345)]
        out = self.run_steps(steps)
        self.assertEqual(out[0], 1000)
        self.assertEqual(out[1], 1000 + multiply(MAXIMUM - 1000, SHARES['fast']))
        self.assertEqual(out[2], 12345)

    def test_a_held_word_is_the_hosts_exactly(self):
        out = self.run_steps([(SHARES['slow'], 777777)] * 5)
        self.assertEqual(out, [777777] * 5)

    def test_a_full_jump_settles_exactly_in_stocks_block_counts(self):
        # The block after a jump from 0 to the top at which the word is the host's exactly: 48, 97
        # and 166 ms.
        for name, blocks in (('fast', 33), ('medium', 67), ('slow', 114)):
            out = self.run_steps([(SHARES[name], 0)] + [(SHARES[name], MAXIMUM)] * 200)
            self.assertEqual(out.index(MAXIMUM), blocks, name)
            self.assertEqual(out[1:], sorted(out[1:]), name)  # no overshoot on the way
            down = self.run_steps([(SHARES[name], MAXIMUM)] + [(SHARES[name], 0)] * 200)
            self.assertEqual(down.index(0), blocks, name)

    def test_random_words_match_the_model(self):
        rng = random.Random(7)
        steps = []
        for _ in range(4000):
            if rng.random() < 0.01:
                steps.append('restart')
                continue
            share = rng.choice(list(SHARES.values()) + [rng.randint(1, MAXIMUM)])
            target = rng.choice([0, MAXIMUM, rng.randint(0, MAXIMUM)])
            steps += [(share, target)] * rng.randint(1, 40)
        self.assertEqual(self.run_steps(steps), model(steps))

    @unittest.skipUnless(blackfin_compiler(), 'No Blackfin compiler in local/toolchain (set OPXY_TEST_COMPILER)')
    def test_device_form_is_inline(self):
        with tempfile.TemporaryDirectory() as directory:
            source, listing = Path(directory) / 'knob.cpp', Path(directory) / 'knob.s'
            source.write_text(DEVICE)
            subprocess.run([str(blackfin_compiler()), *CXX_FLAGS, '-I', str(ROOT / 'sdk/include'), '-S',
                            str(source), '-o', str(listing)], check=True)
            self.assertNotIn('call', listing.read_text())



# A synth whose render records the four words it gets.
CORE = """#pragma once
#include <opxy/audio.hpp>
namespace probe { struct Voice { opxy::u32 notes; }; struct Shared {}; }
"""
ENGINE = """#include "core.h"
extern opxy::i32 seen[4];
namespace probe {
inline void initialize(Voice&, Shared&, opxy::u32) {}
inline void start(Voice& voice, Shared&, opxy::u32) { ++voice.notes; }
inline void destroy(Voice&, Shared&, opxy::u32) {}
inline void render(Voice&, Shared&, opxy::u32, opxy::Output output, opxy::Parameters parameters, opxy::Pitch) {
    for (unsigned i = 0; i < 4; ++i) seen[i] = parameters[i];
    for (unsigned i = 0; i < opxy::block_frames; ++i) output[i] = 0;
}
}
"""
# Reads lines of "note" (a note starts on voice index 0) or four words (one block renders);
# prints the four words the engine got each block.
DEVICE_DRIVER = r"""#include "voice.cpp"
#include <cstdio>
#include <cstring>
opxy::i32 seen[4];
opxy::u32 sdk_synth_title_slot(opxy::u32, opxy::u32 index) { return index; }
unsigned long long cycles = 1ull << 40;
opxy::u32 sdk_voice_ticks() { return static_cast<opxy::u32>(cycles >> 17); }
typedef int (*Method)(void*);
typedef int (*Render)(void*, opxy::i32*, const opxy::i32*);
int main() {
    void* handle = nullptr;
    char word[16];
    while (std::scanf("%15s", word) == 1) {
        const void* const* table = handle ? *static_cast<const void* const* const*>(handle) : nullptr;
        if (!std::strcmp(word, "note")) {
            handle = probe_factory(0);
            table = *static_cast<const void* const* const*>(handle);
            reinterpret_cast<Method>(const_cast<void*>(table[4]))(handle);
            continue;
        }
        opxy::i32 parameters[8] = {}, output[64];
        long value;
        std::sscanf(word, "%ld", &value);
        parameters[0] = static_cast<opxy::i32>(value);
        for (unsigned i = 1; i < 4; ++i) { if (std::scanf("%ld", &value) != 1) return 1; parameters[i] = static_cast<opxy::i32>(value); }
        reinterpret_cast<Render>(const_cast<void*>(table[2]))(handle, output, parameters);
        cycles += 580352;
        std::printf("%ld %ld %ld %ld\n", (long)seen[0], (long)seen[1], (long)seen[2], (long)seen[3]);
    }
    return 0;
}
"""
# The same driver for the browser preview's exports.
PREVIEW_DRIVER = r"""#include "voice_preview.cpp"
#include <cstdio>
#include <cstring>
opxy::i32 seen[4];
int main() {
    Voice* voice = opxy_voice_state(0);
    char word[16];
    while (std::scanf("%15s", word) == 1) {
        if (!std::strcmp(word, "note")) { opxy_initialize(voice); opxy_start(voice); continue; }
        opxy::i32 parameters[8] = {}, output[64];
        opxy::u32 pitch[64] = {};
        long value;
        std::sscanf(word, "%ld", &value);
        parameters[0] = static_cast<opxy::i32>(value);
        for (unsigned i = 1; i < 4; ++i) { if (std::scanf("%ld", &value) != 1) return 1; parameters[i] = static_cast<opxy::i32>(value); }
        opxy_render(voice, output, parameters, pitch);
        std::printf("%ld %ld %ld %ld\n", (long)seen[0], (long)seen[1], (long)seen[2], (long)seen[3]);
    }
    return 0;
}
"""


def probe_definition():
    """Four controls: continuous at the default rate, continuous at "medium", continuous "off",
    and an enum."""
    definition = copy.deepcopy(fixture('probesynth').definition)
    definition['id'] = 'probe'
    definition['parameters'][1]['smoothing'] = 'medium'
    definition['parameters'][2]['smoothing'] = 'off'
    definition['parameters'][3] = {'id': 'motion', 'label': 'Motion', 'default': 0, 'display': 'enum',
                                   'mapping': {'kind': 'enum', 'labels': ['a', 'b', 'c']}}
    for preset in definition['presets'].values():
        preset['motion'] = 0
    definition['resources'].update(voiceBytes=4, voiceAlignment=4, voiceCapacity=2, sharedBytes=0)
    return validate_definition(definition, 'synth')


def probe_machine(sdk):
    return SimpleNamespace(kind='synth', definition=probe_definition(), prefix='probe', native_name='probe',
                           identity=dict(engine=5, page=85), sdk=sdk)


def expected_blocks(steps):
    """What the engine gets each block: a note's first block as it is, then words 0 and 1
    smoothed (fast, medium), 2 and 3 raw."""
    words, out, started = [], [], False
    for step in steps:
        if step == 'note':
            started = False
            continue
        if not started:
            words, started = list(step[:2]), True
        else:
            for i, share in enumerate((SMOOTHING['fast'], SMOOTHING['medium'])):
                distance = step[i] - words[i]
                words[i] = words[i] + multiply(distance, share) if abs(distance) >= SNAP else step[i]
        out.append([*words, step[2], step[3]])
    return out


@unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
class AdapterSmoothing(unittest.TestCase):
    STEPS = ['note', (0, 0, 0, 0), *[(MAXIMUM, MAXIMUM, MAXIMUM, 0x55555555)] * 120,
             *[(1 << 30, 3 << 29, 5, 7)] * 3, 'note', (123456, 654321, 9, 0), *[(MAXIMUM, 0, 1, 2)] * 5]

    def run_driver(self, files, driver, steps):
        with tempfile.TemporaryDirectory() as directory:
            folder = Path(directory)
            for name, text in files(folder).items():
                (folder / name).write_text(text, encoding='utf-8')
            (folder / 'test.cpp').write_text(driver, encoding='utf-8')
            binary = folder / ('test.exe' if os.name == 'nt' else 'test')
            command = [HOST_CXX, '-std=c++11', '-O2', '-Wall', '-Werror', '-Wno-unused-function',
                       *('-I' + str(path) for path in (ROOT / 'sdk/include', ROOT / 'sdk/platform/opxy-1.2.1', folder)),
                       str(folder / 'test.cpp'), '-o', str(binary)]
            result = subprocess.run(command, capture_output=True, text=True, timeout=120)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            text = ''.join('note\n' if s == 'note' else ' '.join(map(str, s)) + '\n' for s in steps)
            result = subprocess.run([str(binary)], input=text, capture_output=True, text=True, timeout=60, check=True)
            return [[int(x) for x in line.split()] for line in result.stdout.splitlines()]

    def device(self, sdk):
        def files(folder):
            generate_voice(folder, probe_machine(sdk))
            return {'core.h': CORE, 'engine.cpp': ENGINE}
        return self.run_driver(files, DEVICE_DRIVER, self.STEPS)

    def test_a_132_synths_continuous_controls_glide_on_the_device(self):
        out = self.device(SMOOTHING_SDK)
        self.assertEqual(out, expected_blocks(self.STEPS))
        # A held control is the host's word exactly once settled; a new note starts on its words.
        self.assertEqual(out[120], [MAXIMUM, MAXIMUM, MAXIMUM, 0x55555555])
        self.assertEqual(out[124], [123456, 654321, 9, 0])

    def test_an_older_synth_gets_the_hosts_words(self):
        out = self.device((1, 31))
        self.assertEqual(out, [list(s) for s in self.STEPS if s != 'note'])
        with tempfile.TemporaryDirectory() as directory:
            source = generate_voice(Path(directory), probe_machine((1, 31))).read_text(encoding='utf-8')
        self.assertNotIn('smooth', source)

    def test_the_preview_glides_as_the_device_does(self):
        def files(folder):
            generate_voice_preview(folder, probe_definition(), sdk=SMOOTHING_SDK)
            return {'core.h': CORE, 'engine.cpp': ENGINE}
        self.assertEqual(self.run_driver(files, PREVIEW_DRIVER, self.STEPS), expected_blocks(self.STEPS))


class SmoothingDeclaration(unittest.TestCase):
    def test_shares_follow_the_declared_rates_and_leave_stepped_controls_raw(self):
        self.assertEqual(smoothing_shares(probe_definition(), SMOOTHING_SDK),
                         [SMOOTHING['fast'], SMOOTHING['medium'], 0, 0])
        self.assertIsNone(smoothing_shares(probe_definition(), (1, 31)))
        self.assertEqual(machines.SDK_VERSION, SMOOTHING_SDK)

    def test_stepped_controls_and_unknown_rates_are_refused(self):
        definition = probe_definition()
        definition['parameters'][3]['smoothing'] = 'fast'
        with self.assertRaisesRegex(ValueError, 'never smoothed'):
            validate_definition(definition, 'synth')
        definition = probe_definition()
        definition['parameters'][0]['smoothing'] = 'quick'
        with self.assertRaisesRegex(ValueError, 'smoothing is'):
            validate_definition(definition, 'synth')


if __name__ == '__main__':
    unittest.main()
