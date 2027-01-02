"""The edits to stock's voice limiter and to its voice recount that every build carries, and the overload relief
behind them (docs/abi-1.2.1.md, "Voice limiter", "Voice recount" and "Overload relief").

The three "is this voice dying?" tests are read from the profile's own bytes and run in a small model of the block
loop: the free test at the start of a block, the render, and the cut at its end. With stock's bytes the model
reproduces the hold (a voice that finished dying is cut again every block and never freed)."""
import os
from pathlib import Path
import re
import subprocess
import tempfile
import unittest

from tooling import platform_files
from tooling.firmware import absolute_target, decode_branch, hook_symbol, patch_active
from tooling.formats import ldr
from tooling.language import PORTABLE_STD
from tooling.pipeline import ROOT, document
from test_sample_services import HOST_CXX

SELECT, COUNT, TAIL = 0x8d51ceac, 0x8d51d066, 0x8d51e442
SIX = {SELECT: 7, COUNT: 2, TAIL: 5}    # the register each site compares with holds 6
STAGE = {SELECT: 5, COUNT: 6, TAIL: 1}  # and this one the voice's envelope stage
HELD, DYING, DEAD = 3, 6, 7
VOICES = 27


def edits():
    profile = document(ROOT / 'profiles/opxy-1.2.1.json')
    return {int(p['address'], 16): p for p in profile['patches']
            if p.get('name', '').startswith('Voice limiter')}


def compare(code, registers):
    """`CC = Rx op Ry` (CCflag, signed register forms) run from its two bytes."""
    word = int.from_bytes(bytes.fromhex(code), 'little')
    operation, y, x = word >> 7 & 7, word >> 3 & 7, word & 7
    assert word >> 11 == 1 and not word & 0x440 and operation < 3, code
    a, b = registers[x], registers[y]
    return (a == b, a < b, a <= b)[operation]


def dying(site, code, stage, gate):
    """What the site's code decides: the compare, and the gate test behind it (not edited)."""
    return compare(code, {SIX[site]: 6, STAGE[site]: stage}) and gate == 0


def play(codes, voices, budget_drop=2, floor=12, blocks=200):
    """Overloaded blocks: (stage, gate, level) voices left sounding after `blocks`, and the kills made."""
    voices, kills = [list(v) for v in voices], 0
    for _ in range(blocks):
        voices = [v for v in voices if not (v[0] == DEAD and v[1] == 0)]    # 8d51b1ec
        for v in voices:
            if v[0] == DYING:
                v[0], v[2] = DEAD, 0                                          # the one-block fade's end
        excess = len(voices) - max(floor, len(voices) - budget_drop)
        excess -= sum(dying(COUNT, codes[COUNT], v[0], v[1]) for v in voices)
        choice = sorted((v for v in voices if not dying(SELECT, codes[SELECT], v[0], v[1])),
                        key=lambda v: (v[1], v[2]))                           # released first, then the quietest
        for v in choice[:max(0, excess)]:
            v[0], v[1], kills = DYING, 0, kills + 1                           # 8d51a998
    return voices, kills


class VoiceLimiter(unittest.TestCase):
    def setUp(self):
        self.edits = edits()
        self.stock = {site: self.edits[site]['before'] for site in SIX}
        self.built = {site: self.edits[site]['after'] for site in SIX}

    def test_every_build_carries_them(self):
        for site in SIX:
            edit = self.edits[site]
            self.assertEqual((edit['kind'], edit['length']), ('limit', 2))
            self.assertTrue(patch_active(edit, set(), True) and patch_active(edit, set(), False))

    def test_a_voice_is_passed_over_only_when_it_is_released_and_dying_or_dead(self):
        for site in SIX:
            for stage in range(8):
                for gate in (0, 1):
                    self.assertEqual(dying(site, self.built[site], stage, gate), stage >= DYING and gate == 0,
                                     (hex(site), stage, gate))
                    self.assertEqual(dying(site, self.stock[site], stage, gate), stage == DYING and gate == 0)

    def test_a_dead_voice_does_not_stop_the_cut(self):
        voices = [(HELD, 1, 1000)] * (VOICES - 2) + [(DYING, 0, 0)] * 2
        left, kills = play(self.built, voices)
        self.assertEqual(len(left), 12)
        self.assertEqual(kills, VOICES - 2 - 12)
        left, kills = play(self.stock, voices)
        self.assertEqual(sum(v[1] for v in left), VOICES - 2, "stock's bytes no longer reproduce the hold")
        self.assertGreater(kills, 100)


class VoiceRecount(unittest.TestCase):
    RECOUNT = 0x8d51cc4a
    SITES = {0x8d51de08: 'the note-on', 0x8d51cf46: 'the budget cut'}
    AUDIO_TASK = 0x8d51e57a    # the limiter's own call, which nothing that recounts can interrupt

    def test_every_build_routes_both_calls(self):
        found = {int(p['address'], 16): p for p in document(ROOT / 'profiles/opxy-1.2.1.json')['patches']
                 if p.get('symbol') == 'sdk_voice_recount'}
        self.assertEqual(set(found), set(self.SITES))
        for site, hook in found.items():
            self.assertEqual((hook['kind'], hook['call'], hook['length']), ('hook', True, 4))
            self.assertTrue(patch_active(hook, set(), True) and patch_active(hook, set(), False))
            self.assertEqual(hook_symbol(hook, set()), 'sdk_voice_recount')
            self.assertEqual(decode_branch(site, bytes.fromhex(hook['before'])), (self.RECOUNT, True))

    def test_interrupts_are_masked_around_the_call_alone_and_put_back(self):
        source = (ROOT / 'sdk/platform/opxy-1.2.1/runtime/voice_recount.s').read_text(encoding='utf-8')
        body = re.search(r'^sdk_voice_recount:\n(.*?)^\.size', source, re.S | re.M)[1]
        steps = [step.strip() for step in body.replace('\n', ' ').split(';') if step.strip()]
        call = steps.index('CALL (P0)')
        self.assertEqual(steps[call - 1:call + 2], ['CLI R7', 'CALL (P0)', 'STI R7'])
        self.assertIn('P0.L = stock_%08x' % self.RECOUNT, steps)
        self.assertEqual([sum(s.startswith(op) for s in steps) for op in ('CLI', 'STI', 'CALL', 'JUMP', 'RTS')],
                         [1, 1, 1, 0, 1])
        self.assertEqual((steps[0], steps[-2:]), ('[--SP] = R7', ['R7 = [SP++]', 'RTS']))    # R7 is the caller's

    @unittest.skipUnless(os.environ.get('OPXY_TEST_STOCK_OS'), 'Stock OS image not supplied (OPXY_TEST_STOCK_OS)')
    def test_stock_recounts_nowhere_else(self):
        stock, calls = Path(os.environ['OPXY_TEST_STOCK_OS']).read_bytes(), set()
        for block in ldr(stock):
            start, to = block['offset'] + 16, block['target'] - block['offset'] - 16
            for at in range(start, start + block['stored'] - 3, 2):
                if stock[at + 1] == 0xe3 and decode_branch(to + at, stock[at:at + 4])[0] == self.RECOUNT:    # CALL
                    calls.add(to + at)
        self.assertEqual(calls, {*self.SITES, self.AUDIO_TASK})


class OverloadRelief(unittest.TestCase):
    def test_every_build_waits_through_it(self):
        hook, = (p for p in document(ROOT / 'profiles/opxy-1.2.1.json')['patches'] if p['address'] == '0x8d4d247e')
        self.assertTrue(patch_active(hook, set(), True) and patch_active(hook, set(), False))
        self.assertEqual((hook['kind'], hook['call'], hook_symbol(hook, set())), ('hook', True, 'sdk_audio_wait'))
        self.assertEqual(absolute_target(bytes.fromhex(hook['before'])), 0x8c03e6f4)
        source = (ROOT / 'sdk/platform/opxy-1.2.1/runtime/AudioRelief.cpp').read_text(encoding='utf-8')
        self.assertIn('OPXY_STOCK_AT(kTake, 8c03e6f4);', source)

    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
    def test_the_rest_of_the_processor_always_gets_a_turn(self):
        with tempfile.TemporaryDirectory(prefix='audio-relief-') as folder:
            binary = Path(folder) / 'relief.exe'
            result = subprocess.run([HOST_CXX, PORTABLE_STD, '-O2', '-Wall', '-Werror', '-I' + str(ROOT / 'sdk/include'),
                                     *platform_files.FLAGS, str(ROOT / 'tests/fixtures/audio_relief.cpp'), '-o',
                                     str(binary)], capture_output=True, text=True, timeout=120)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=60)
            self.assertEqual((result.returncode, result.stdout.strip()), (0, 'ok'), result.stderr)


if __name__ == '__main__':
    unittest.main()
