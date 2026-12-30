"""AMP on Value and Random LFOs: both hand-written module decoders, run instruction by
instruction against stock's documented rules, and the stored word they recognize."""
import random
import re
import unittest

from blackfin_model import MASK, Machine, signed
from tooling.definitions import ROOT

PLATFORM = ROOT / 'sdk/platform/opxy-1.2.1'
AMP = 0x5d80  # lfo_amp::kModule (LfoAmp.hpp)
AMP_WORD = AMP << 16
VOLUME, PITCH, PAN = 3, 4, 5  # stock's destination groups
RETURN = 0x11a0451c  # where the evaluator goes on after its pass check
FILTERS = 0x84042700  # stock's per-track filter numbers


def routine(path, name):
    """One routine's text, its numeric local labels made unique for the model."""
    body = (PLATFORM / path).read_text(encoding='utf-8').split(f'\n{name}:\n')[1].split('.size')[0]
    body = re.sub(r'/\*.*?\*/', ' ', body, flags=re.S)
    lines, seen = [], []
    for line in body.split('\n'):
        match = re.match(r'(\d):', line)
        if match:
            seen.append((len(lines), match.group(1)))
            line = f'L{len(lines)}:' + line[2:]
        lines.append(line)

    def resolve(at, digit, way):
        found = [row for row, d in seen if d == digit and (row > at if way == 'f' else row <= at)]
        return f'L{found[0] if way == "f" else found[-1]}'
    lines = [re.sub(r'\b(JUMP) (\d)([fb])\b', lambda m: f'{m[1]} {resolve(at, m[2], m[3])}', line)
             for at, line in enumerate(lines)]
    return f'{name}:\n' + '\n'.join(lines)


class Evaluator(Machine):
    """The shared model with the forms these two routines add. A jump through a pointer or
    a return leaves the routine; `left` says how."""

    def execute(self, pc):
        s, g, st, m = self.program[pc], self.get, self.set, re.fullmatch
        number = r'(-?(?:0x[0-9a-fA-F]+|\d+))'
        if (x := m(r'JUMP \((P[0-5])\)', s)):
            self.left = g(x[1])
            return 'left'
        if s == 'UNLINK':
            self.unlinked = True
            return None
        if s == 'RTS':
            self.left = 'return'
            return 'left'
        if (x := m(r'(P[0-5])\.(L|H) = stock_([0-9a-f]{8})', s)):
            part = int(x[3], 16)
            value = g(x[1])
            st(x[1], value & 0xffff0000 | part & 0xffff if x[2] == 'L' else value & 0xffff | part & 0xffff0000)
            return None
        if (x := m(rf'(P[0-5]) = {number}', s)):
            st(x[1], int(x[2], 0))
            return None
        if (x := m(r'(P[0-5]) = (P[0-5]) \+ \((P[0-5]) << 2\)', s)):
            st(x[1], g(x[2]) + (g(x[3]) << 2))
            return None
        if (x := m(rf'(R[0-7]) = (B|)\[(SP|FP) \+ {number}\](?: \(Z\))?', s)):
            st(x[1], self.load(g(x[3]) + int(x[4], 0), 1 if x[2] else 4))
            return None
        if (x := m(rf'(P[0-5]) = \[SP \+ {number}\]', s)):
            st(x[1], self.load(g('SP') + int(x[2], 0), 4))
            return None
        if (x := m(rf'\[(SP|FP) \+ {number}\] = (R[0-7])', s)):
            self.store(g(x[1]) + int(x[2], 0), 4, g(x[3]))
            return None
        if (x := m(r'(R[0-7]) = (R[0-7]) >>> (\d+)', s)):
            st(x[1], signed(g(x[2])) >> int(x[3]))
            return None
        if (x := m(r'(R[0-7]) >>>= (\d+)', s)):
            st(x[1], signed(g(x[1])) >> int(x[2]))
            return None
        if (x := m(r'(R[0-7]) = EXTRACT \((R[0-7]), (R[0-7])\.L\) \((X|Z)\)', s)):
            length, at = g(x[3]) & 0x1f, g(x[3]) >> 8 & 0x1f
            value = g(x[2]) >> at & (1 << length) - 1
            if x[4] == 'X' and value >> length - 1:
                value -= 1 << length
            st(x[1], value)
            return None
        if (x := m(rf'CC = (R[0-7]) (==|<) (R[0-7]|{number})( \(IU\))?', s)) and x[3] != '0':
            a = g(x[1])
            b = g(x[3]) if x[3].startswith('R') else int(x[3], 0) & MASK
            if not x[5]:
                a, b = signed(a), signed(b)
            self.cc = int(a == b if x[2] == '==' else a < b)
            return None
        if (x := m(r'(R[0-7]) = CC', s)):
            st(x[1], self.cc)
            return None
        if (x := m(r'(R[0-7]) = MIN \((R[0-7]), (R[0-7])\)', s)):
            st(x[1], min(signed(g(x[2])), signed(g(x[3]))))
            return None
        if (x := m(rf'(R[0-7]|SP) \+= {number}', s)):
            st(x[1], g(x[1]) + int(x[2], 0))
            return None
        if (x := m(r'(R[0-7]) = (P[0-5])', s)):
            st(x[1], g(x[2]))
            return None
        if (x := m(rf'(R[0-7]) = \[(P[0-5]) \+ {number}\]', s)):
            st(x[1], self.load(g(x[2]) + int(x[3], 0), 4))
            return None
        if (x := m(r'(R[0-7]) = \[(P[0-5])\+\+\]', s)):
            st(x[1], self.load(g(x[2]), 4))
            st(x[2], g(x[2]) + 4)
            return None
        if (x := m(r'(R[0-7]) = (R[0-7]) \* (R[0-7]) \(T\)', s)):
            st(x[1], signed(g(x[2])) * signed(g(x[3])) >> 31)
            return None
        if s == 'LINK 0':
            self.linked = True
            return None
        if (x := m(r'CALL (\w+)', s)):
            # A compiled function: it keeps the callee-saved registers and clobbers the rest.
            self.called = (x[1], [g(f'R{i}') for i in range(3)], g('SP'))
            self.compiled(*self.called[1])
            for name in ('R0', 'R1', 'R2', 'R3', 'P0', 'P1', 'P2'):
                st(name, 0xdeadbeef)
            self.cc = 1
            return None
        return super().execute(pc)

    def load(self, address, size):
        if FILTERS <= address < FILTERS + 64:
            return self.filters[(address - FILTERS) // 4]
        return super().load(address, size)

    def run(self, label, **registers):
        for index, name in enumerate(self.reg):
            self.set(name, 0xa5a50000 + index)
        for name, value in registers.items():
            self.set(name, value)
        self.unlinked, self.left, self.cc = False, None, 0
        self.linked, self.called = False, None
        pc = self.labels[label]
        for _ in range(100):
            target = self.execute(pc)
            if target == 'left':
                return self
            pc = pc + 1 if target is None else target
        raise AssertionError('step limit')


def field(word):
    """Stock's 9-bit signed field: the word's top three bits and its sign's copies."""
    return signed(word) >> 29


def module(kind, p60, p68, p6c, destination):
    """Group and voice flag (None: left alone) by stock's rules, with AMP on the types that share
    Value's and Random's module list."""
    if kind in (0, 6):
        return VOLUME, None
    if kind == 3:
        group = field(p68)
        return (field(p6c) + 3 if group == 3 else group), int(field(p60) == 2)
    if p68 >> 16 == AMP:
        return (VOLUME, PITCH, PAN, PAN)[destination >> 29 & 3], None
    x = (signed(p68) >> 8) * 6
    return x >> 24, int(not x & 0x800000)


def render_pass(group, slot, engine, voice, filter_number):
    """Stock's second helper, 8d504a50."""
    if group >= 3:
        return 1
    if group == 0 and slot == 3 and engine in (6, 0x20, 0x12):
        return 2
    if group == 2 and (engine in (3, 4) or filter_number == 0x12):
        return 4
    return 0 if voice else 2


def centres(count):
    step = 0x7fffffff // count
    return [step * at + step // 2 for at in range(count)]


def cases():
    """Every module entry and slot of the types, AMP with every slot, its neighbours, and random words."""
    rng = random.Random(1)
    slots = [0, 0x10000000, 0x30000000, 0x3fffffff, 0x40000000, 0x50000000, 0x70000000, 0x7fffffff]
    modules = [*centres(4), *centres(6), *centres(8), *centres(12), 0, 0x7fffffff,
               AMP_WORD, AMP_WORD | 0xffff, AMP_WORD - 1, AMP_WORD + 0x10000]
    for kind in range(9):
        for p68 in modules:
            for slot in slots:
                yield kind, rng.choice(slots), p68, slot, rng.choice([slot, rng.choice(slots)])
        for _ in range(500):
            yield (kind, *(rng.randrange(1 << 32) for _ in range(4)))


class AmpModule(unittest.TestCase):
    def test_every_copy_recognizes_the_same_word(self):
        header = (PLATFORM / 'synth/LfoAmp.hpp').read_text(encoding='utf-8')
        self.assertIn(f'constexpr u32 kModule = {AMP:#x};', header)
        for path, name in (('synth/lfo_hooks.s', 'sdk_lfo_group'), ('runtime/floor_hooks.s', 'sdk_lfo_pass')):
            self.assertEqual(routine(path, name).count(f'{AMP:#x} (X)'), 1, name)

    def test_stock_never_stores_the_word_and_reads_it_as_filter_per_note(self):
        # Clicks store the centres of 6 buckets, turns those of 12, step locks their upper half.
        for word in centres(6) + centres(12):
            self.assertNotEqual(word >> 16, AMP)
        # Every value a 7-bit controller can scale to, by the usual roundings.
        for value in range(128):
            for word in (value << 24, value * 0x7fffffff // 127, value << 24 | value << 17 | value << 10):
                self.assertNotEqual(word >> 16, AMP)
        for low in (0, 1, 0xffff):
            x = (AMP_WORD + low >> 8) * 6
            self.assertEqual((x >> 24, x >> 23 & 1), (2, 0))

    def test_the_decode_hook_adds_amp_and_otherwise_continues_in_stock(self):
        machine = Evaluator(routine('synth/lfo_hooks.s', 'sdk_lfo_group'))
        seen = set()
        for kind, p60, p68, p6c, destination in cases():
            if kind in (0, 3, 6):
                continue  # stock's other branches never reach the hook
            with self.subTest(kind=kind, module=hex(p68), destination=hex(destination)):
                before = dict(R2=p68, R3=signed(p6c) & MASK, R7=destination, P1=0x1000)
                machine.run('sdk_lfo_group', R0=kind, **before)
                for name, value in before.items():
                    self.assertEqual(machine.get(name), value, name)
                if p68 >> 16 == AMP:
                    group = module(kind, p60, p68, p6c, destination)[0]
                    self.assertEqual((machine.left, machine.unlinked, machine.get('R0')), ('return', True, group))
                    seen.add(group)
                else:
                    # The displaced instruction, then the one after it.
                    self.assertEqual((machine.left, machine.unlinked), (0x8d504b26, False))
                    self.assertEqual(machine.get('R1'), signed(p68) >> 8 & MASK)
        self.assertEqual(seen, {VOLUME, PITCH, PAN})

    def test_the_cpu_extensions_pass_check_decodes_every_type_as_stock_and_amp(self):
        machine = Evaluator(routine('runtime/floor_hooks.s', 'sdk_lfo_pass'))
        rng = random.Random(2)
        amp = 0
        for kind, p60, p68, p6c, destination in cases():
            engine, track = rng.choice([0, 2, 3, 4, 6, 0x12, 0x20, 44]), rng.randrange(8)
            machine.filters = [rng.choice([0, 1, 0x12]) for _ in range(16)]
            sp = machine.base + 0x100
            fp = sp + 0x38  # the evaluator's flag byte is both [SP+0x40] and [FP+8]
            for offset, value in ((0xc, p6c), (0x10, fp + 8), (0x34, 0x1509), (0x40, 0)):
                machine.store(sp + offset, 4, value)
            machine.store(fp + 0x10, 4, engine)
            machine.run('sdk_lfo_pass', R0=kind, R1=p60, R2=p68, R4=track, R7=destination, SP=sp, FP=fp)
            group, voice = module(kind, p60, p68, p6c, destination)
            expected = render_pass(group, field(destination), engine, voice or 0, machine.filters[track])
            with self.subTest(kind=kind, module=hex(p68), destination=hex(destination), engine=engine):
                self.assertEqual(machine.left, RETURN)
                self.assertEqual(signed(machine.get('R0')), expected)
                self.assertEqual(signed(machine.get('R1')), group)
                self.assertEqual(signed(machine.load(fp + 0x10, 4)), group)
                self.assertEqual([machine.load(sp + at, 4) for at in (0xc, 0x10, 0x14)], [engine, voice or 0, track])
                self.assertEqual((machine.get('R7'), machine.get('R4')), (0x1509, track))
            if kind not in (0, 3, 6) and p68 >> 16 == AMP:
                self.assertEqual(expected, 1)  # after each voice's audio buffers are filled
                amp += 1
        self.assertGreater(amp, 50)

    def test_pitch_completes_a_value_block_and_replays_the_displaced_instruction(self):
        machine = Evaluator(routine('synth/lfo_hooks.s', 'sdk_lfo_pitch'))
        rng = random.Random(3)
        for kind in range(9):
            for _ in range(50):
                samples = machine.base + 0x200
                state, words, sp = machine.base + 0x40, machine.base + 0x80, machine.base + 0x800
                block = [rng.randrange(1 << 32) for _ in range(64)]
                for at, value in enumerate(block):
                    machine.store(samples + 4 * at, 4, value)
                phase, shape, amount = (rng.randrange(1 << 32) for _ in range(3))
                machine.store(state + 4, 4, phase)
                machine.store(words + 0x70, 4, shape)
                machine.compiled = lambda to, *_: machine.store(to + 4, 4, 0x1234567)
                # As at 11a0439a: stock has read the first sample and stepped P5 past it.
                machine.run('sdk_lfo_pitch', R0=block[0], R3=kind, R6=5, R7=amount,
                            P0=state, P4=words, P5=samples + 4, SP=sp)
                value = kind == 1
                self.assertEqual(machine.called, ('sdk_lfo_fill', [samples, phase, shape], sp - 12) if value else None)
                self.assertEqual((machine.linked, machine.unlinked, machine.left), (value, value, 'return'))
                self.assertEqual(machine.get('R1'), signed(amount) * signed(block[0]) >> 31 & MASK)
                self.assertEqual(machine.get('R0'), 0x1234567 if value else block[1])
                self.assertEqual([machine.get(name) for name in ('R6', 'R7', 'P4', 'P5', 'SP')],
                                 [5, amount, words, samples + 8, sp])


if __name__ == '__main__':
    unittest.main()
