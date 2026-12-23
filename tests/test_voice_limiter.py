"""The edits to stock's voice limiter that every build carries (docs/abi-1.2.1.md, "Voice limiter").

The three "is this voice dying?" tests are read from the profile's own bytes and run in a small model of the block
loop: the free test at the start of a block, the render, and the cut at its end. With stock's bytes the model
reproduces the hold (a voice that finished dying is cut again every block and never freed)."""
import unittest

from tooling.firmware import patch_active
from tooling.pipeline import ROOT, document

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


if __name__ == '__main__':
    unittest.main()
