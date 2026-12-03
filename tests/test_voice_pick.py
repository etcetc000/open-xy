"""The synth voice adapter, which from adapters.FREE_FIRST_CAPACITY takes a free voice before acquire's scan,
chooses what the plain scan chose: every engine callback (which voice, which owner), the adapter's whole shared
state after every call (voices, handles, block count) and every rendered word of the adapter
(sdk/platform/opxy-1.2.1/voice.cpp.in) equal those of the adapter without that step
(tests/fixtures/voice_scan.cpp.in), on seeded random call streams: stock-like play on fixed and moving voice
indices with releases, restarts, takes and clock pauses, and calls in any order (tests/fixtures/voice_pick.cpp).
Capacities 1 to 256, with and without the release callback. Below that capacity the adapter's source is the
plain scan's, and on the pinned Blackfin compiler no synth fixture's render loops change at any capacity."""
from concurrent.futures import ThreadPoolExecutor
import copy
import os
import re
from pathlib import Path
import subprocess
import tempfile
from types import SimpleNamespace
import unittest
from unittest import mock

from tooling import adapters, native
from tooling.adapters import generate_voice
from tooling.definitions import validate_definition
from test_sample_services import HOST_CXX
from machine_fixtures import FOLDER, fixture
import off_path_code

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
@RELEASE@inline void render(Voice& voice, Shared&, opxy::u32 owner, opxy::Output output, opxy::Parameters,
                           opxy::Pitch) {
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
        command = [HOST_CXX, '-std=c++11', '-O2', '-Wall', '-Werror', '-Wno-unused-function',
                   *('-I' + str(path) for path in (ROOT / 'sdk/include', ROOT / 'sdk/platform/opxy-1.2.1', folder)),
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
                        if first is not None:
                            self.fail(f'first differing segment: {first}: {a[first]} against {b[first]}')
                        self.assertGreater(int(a[-1].split()[3]), 1000)  # the streams called the engine
                        stale += int(a[-1].split()[4])
        # Taking a free voice first, and stopping the scan at the first ended voice, skip checks of owned
        # voices: whether an ended note frees one (the hashes above), and forgetting a stale waiting note. At
        # no call of any stream did any voice hold one: the last counted block's sweep forgot it first.
        self.assertEqual(stale, 0)

    def test_below_the_capacity_the_source_is_the_plain_scan_s(self):
        with tempfile.TemporaryDirectory() as directory:
            for capacity in range(1, 2 * adapters.FREE_FIRST_CAPACITY):
                for release in (False, True):
                    m = machine(capacity, release)
                    case = Path(directory) / f'{capacity}-{int(release)}'
                    (case / 'new').mkdir(parents=True)
                    (case / 'old').mkdir()
                    new = generate_voice(case / 'new', m).read_text(encoding='utf-8')
                    with mock.patch.object(adapters, 'expand', reference_expand):
                        old = generate_voice(case / 'old', m).read_text(encoding='utf-8')
                    with self.subTest(capacity=capacity, release=release):
                        self.assertEqual(new == old, capacity < adapters.FREE_FIRST_CAPACITY)


def render_loops(assembly, prefix):
    """The instruction count of each hardware loop (LSETUP body) in `<prefix>_render`."""
    lines = assembly.splitlines()
    start = lines.index(f'_{prefix}_render:')
    end = next(i for i in range(start + 1, len(lines)) if lines[i].strip().startswith(f'.size\t_{prefix}_render'))
    body = lines[start:end]
    counts = []
    for line in body:
        m = re.search(r'LSETUP \((\.L\d+), (\.L\d+)\)', line)
        if m:
            first = body.index(m.group(1) + ':')
            last = body.index(m.group(2) + ':')
            counts.append(sum(1 for x in body[first:last + 2]
                              if x.startswith('\t') and not x.strip().startswith(('.', '//'))))
    return counts


@unittest.skipUnless(off_path_code.toolchain(), 'No Blackfin toolchain')
class VoiceCode(unittest.TestCase):
    """What the pinned Blackfin compiler makes of the template for every synth fixture, against the reference:
    below adapters.FREE_FIRST_CAPACITY the same assembly, and from it as many hardware loops in the render, none
    longer than the reference's (the free-voice step must not lengthen an engine's inner loop)."""
    def generate(self, folder, name, capacity, reference):
        m = fixture(name)
        m.definition['resources']['voiceCapacity'] = capacity
        folder.mkdir(parents=True)
        if reference:
            with mock.patch.object(adapters, 'expand', reference_expand):
                return m, generate_voice(folder, m)
        return m, generate_voice(folder, m)

    def assembly(self, m, source):
        compiler = off_path_code.toolchain() / 'bin' / ('bfin-elf-g++.exe' if os.name == 'nt' else 'bfin-elf-g++')
        out = Path(source).with_suffix('.s')
        result = subprocess.run([str(compiler), *native.CXX_FLAGS, *('-I' + str(ROOT / p) for p in native.includes(m)),
                                 '-S', str(source), '-o', str(out)], capture_output=True, text=True, timeout=300,
                                cwd=ROOT, **HIDDEN)
        self.assertEqual(result.returncode, 0, result.stderr[-2000:])
        return '\n'.join(line for line in out.read_text(encoding='utf-8').splitlines()
                         if not line.lstrip().startswith(('.file', '.ident')))

    def test_small_pools_compile_as_before_and_no_render_loop_grows(self):
        names = sorted(f.name for f in FOLDER.iterdir() if (f / 'definition.json').is_file()
                       and fixture(f.name).kind == 'synth')
        self.assertTrue(names)
        first = adapters.FREE_FIRST_CAPACITY
        with tempfile.TemporaryDirectory() as directory:
            cases = []
            for name in names:
                for capacity in sorted({1, first - 1, first, 16, 27}):
                    folder = Path(directory) / f'{name}-{capacity}'
                    cases.append((name, capacity, self.generate(folder / 'new', name, capacity, False),
                                  self.generate(folder / 'old', name, capacity, True)))
            with ThreadPoolExecutor(max_workers=4) as pool:
                built = list(pool.map(lambda c: (self.assembly(*c[2]), self.assembly(*c[3])), cases))
        for (name, capacity, (m, _), _), (new, old) in zip(cases, built):
            with self.subTest(machine=name, capacity=capacity):
                if capacity < first:
                    self.assertEqual(new, old)
                else:
                    mine, theirs = render_loops(new, m.prefix), render_loops(old, m.prefix)
                    self.assertEqual(len(mine), len(theirs), f'render loops {mine} against {theirs}')
                    for a, b in zip(mine, theirs):
                        self.assertLessEqual(a, b, f'render loops {mine} against {theirs}')


if __name__ == '__main__':
    unittest.main()
