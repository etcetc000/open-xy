"""Blackfin+ code reading for the hot-code step (tooling/hot_code.py, docs/cpu-capabilities.md).

- View: the memory an os.ldr loads (the last record to load an address wins; fills load their word).
- A Blackfin / Blackfin+ decoder: instruction length and the control-flow class of each instruction.
- Region decode: every instruction reachable from a function entry inside [entry, end).
- Reference scan: every way any loaded byte can name an address in a given set.

Encodings (checked against Ghidra's listing of stock 1.2.1: 487,437 instructions, lengths agree;
multi-issue bundles are one 8-byte unit here):
  16-bit: RTS 0010; RTI/RTX/RTN/RTE 0011-0014; JUMP (Pn) 0050-57; CALL (Pn) 0060-67;
          CALL/JUMP (PC+Pn) 0070-77/0080-87; IF CC JUMP 1000-1fff (pcrel10); JUMP.S 2000-2fff (pcrel12);
          register moves 3000-3fff (LT/LB writes and RETS/RETx reads matter here).
  32-bit: LSETUP e080-e0ff (top pcrel4, bottom pcrel10); JUMP.L e2xx, CALL e3xx (pcrel24).
  64-bit: d8xx absolute load/store, daxx register = imm32, dc00 JUMP.A, de00 CALL.A (all absolute);
          c800-cfff multi-issue bundle (DSP32 + two 16-bit loads/stores; no control flow).
"""
import struct

from .formats import require


# ---------------------------------------------------------------- loaded memory
class View:
    def __init__(self, data, ldr):
        self.raw = bytes(data)
        self.blocks = ldr(self.raw)
        self.recs = [b for b in self.blocks if b['count']]

    def byte(self, a):
        for b in reversed(self.recs):
            if b['target'] <= a < b['target'] + b['count']:
                if b['fill']:
                    return b['argument'].to_bytes(4, 'little')[(a - b['target']) % 4]
                return self.raw[b['offset'] + 16 + a - b['target']]
        return None

    def read(self, a, n):
        for b in reversed(self.recs):
            t, c = b['target'], b['count']
            if t < a + n and a < t + c:
                if t <= a and a + n <= t + c and not b['fill']:
                    return self.raw[b['offset'] + 16 + a - t:b['offset'] + 16 + a - t + n]
                break
        out = [self.byte(a + i) for i in range(n)]
        require(None not in out, 'address %#x not loaded' % a)
        return bytes(out)

    def stored(self):
        """(target, bytes) of every stored record, in file order."""
        return [(b['target'], self.raw[b['offset'] + 16:b['offset'] + 16 + b['count']]) for b in self.recs if not b['fill']]

    def pieces(self, address, size):
        """(file offset, address, length) of the stored records that load [address, address + size): each
        byte loaded by exactly one stored record, no later record overwriting it."""
        out, end = [], address + size
        for index, b in enumerate(self.blocks):
            lo, hi = max(address, b['target']), min(end, b['target'] + b['count'])
            if lo >= hi:
                continue
            if b['fill']:
                require(not out, 'a fill record after a stored one overwrites %#x' % lo)
                continue
            later = [c for c in self.blocks[index + 1:] if c['target'] < hi and lo < c['target'] + c['count']]
            require(not later, 'a later record overwrites %#x' % lo)
            out.append((b['offset'] + 16 + lo - b['target'], lo, hi - lo))
        out.sort(key=lambda p: p[1])
        cursor = address
        for _o, lo, n in out:
            require(lo == cursor, 'range %#x not loaded contiguously' % address)
            cursor += n
        require(cursor == end, 'range %#x..%#x not fully loaded' % (address, end))
        return out


# ---------------------------------------------------------------- stock's memory
# Where stock OS 1.2.1 has its own code and data: SDRAM, and the chip's L2 and L1 memory. L2 below 08010000 has only a
# little code, which nothing outside stock names, and numbers just above 2^27 are common in sound code.
SDRAM = (0x84000000, 0x90000000)
ON_CHIP = ((0x08010000, 0x08040000), (0x11800000, 0x11808000), (0x11900000, 0x11908000), (0x11a00000, 0x11a10000),
           (0x11b00000, 0x11b02000))


# ---------------------------------------------------------------- decoder
def sext(v, bits):
    v &= (1 << bits) - 1
    return v - (1 << bits) if v & (1 << (bits - 1)) else v


def length(h0):
    if h0 & 0xf800 in (0xd800, 0xc800):
        return 8
    if h0 & 0xc000 == 0xc000:
        return 4
    return 2


def loop_bounds(pc, h0, h1):
    """(top, bottom) of the loop setup at pc (h0 in 0xe080..0xe0ff), or None for a form not known here.
    The classic form (rop 0, 1 or 3 with loop_z 0) names both: top pc + 2 * soffset. The Blackfin+ forms
    start the loop at the next instruction, pc + 4: rop 2 (an immediate count, whose high bits fill the
    soffset bits) and rop 1 or 3 with loop_z 1 or 2 (LSETUPZ, LSETUPLEZ). Ghidra's Blackfin sleigh
    (blackfin.sinc, microcosm_additions.sinc); stock 1.2.1 8d518d16 e0c0 100c: top 8d518d1a, bottom 8d518d2e."""
    rop, z = (h0 >> 5) & 3, (h1 >> 10) & 3
    bottom = pc + 2 * (h1 & 0x3ff)
    if rop == 2:
        return pc + 4, bottom
    if z == 0:
        return pc + 2 * (h0 & 0xf), bottom
    if rop in (1, 3) and z in (1, 2):
        return pc + 4, bottom
    return None


def kind(pc, hws):
    """(class, a, b) of the instruction at pc; hws = its first four halfwords."""
    h0 = hws[0]
    n = length(h0)
    if n == 2:
        if h0 == 0x0010: return ('rts', None, None)
        if 0x0011 <= h0 <= 0x0014: return ('ret_other', None, None)
        if h0 in (0x0020, 0x0025) or 0x0090 <= h0 <= 0x00af: return ('excpt', None, None)
        if 0x0050 <= h0 <= 0x0057: return ('jump_ind', None, None)
        if 0x0060 <= h0 <= 0x0067: return ('call_ind', None, None)
        if 0x0070 <= h0 <= 0x0077 or 0x0080 <= h0 <= 0x0087: return ('pcrel_ind', None, None)
        if 0x1000 <= h0 <= 0x1fff: return ('brcc', pc + 2 * sext(h0 & 0x3ff, 10), None)
        if 0x2000 <= h0 <= 0x2fff: return ('jumps', pc + 2 * sext(h0 & 0xfff, 12), None)
        if 0x3000 <= h0 <= 0x3fff:
            gd, gs, d, s = (h0 >> 9) & 7, (h0 >> 6) & 7, (h0 >> 3) & 7, h0 & 7
            if gd == 6 and d in (1, 2, 4, 5): return ('loopreg_write', None, None)
            if gs == 4 and s == 7: return ('rets_read', None, None)
            if gs == 7 and s >= 3: return ('retx_read', None, None)
            if gd == 7 or (gd == 4 and d == 7): return ('sysreg_write', None, None)
        if h0 & 0xff00 in (0xf800, 0xf900): return ('pseudo', None, None)
        return (None, None, None)
    if n == 4:
        h1 = hws[1]
        if 0xe080 <= h0 <= 0xe0ff:
            bounds = loop_bounds(pc, h0, h1)
            return ('lsetup', *bounds) if bounds else ('unknown32', None, None)
        if 0xe000 <= h0 <= 0xe07f: return ('unknown32', None, None)
        if h0 & 0xff00 == 0xe200: return ('jumpl', pc + 2 * sext(((h0 & 0xff) << 16) | h1, 24), None)
        if h0 & 0xff00 == 0xe300: return ('call', pc + 2 * sext(((h0 & 0xff) << 16) | h1, 24), None)
        if h0 & 0xff00 == 0xe100: return ('ldimm', None, None)
        if h0 & 0xf000 == 0xf000: return ('pseudo', None, None)
        if 0xd000 <= h0 <= 0xd7ff: return ('bfp32', None, None)
        return (None, None, None)
    if h0 & 0xf800 == 0xc800: return (None, None, None)
    if h0 == 0xdc00 and hws[3] == 0: return ('jumpa', (hws[1] << 16) | hws[2], None)
    if h0 == 0xde00 and hws[3] == 0: return ('calla', (hws[1] << 16) | hws[2], None)
    if h0 >> 8 in (0xd8, 0xda): return ('imm64', (hws[1] << 16) | hws[2], None)
    return ('unknown64', None, None)


# How many instructions after a register's whole value a shift of it still counts as one of that value's (loaded_constants).
NEAR = 8


def loaded_constants(code, base, starts, linked=()):
    """(address of the instruction, value) of each 32-bit constant that `code`, placed at `base`, loads into a register
    (`R0 = 0x...;`, or its two halves in either order, the low one also as a number that fills it, `R0 = n (X);`) or reads or calls at
    (`[0x...]`); and a value shifted from one loaded within NEAR instructions: `R0 = n (X); R0 <<= k;`, and the indexed
    forms `P2 = (P2 + P1) << k;` and `P0 = P2 + (P1 << k);` (the shifted register's value << k, at index 0). `starts`:
    where its functions begin. An instruction with an address of `linked` in it holds what the linker put there, and
    isn't one. A heuristic for code a compiler makes: a value made another way (a multiply, a loop) isn't found."""
    starts, found = sorted({s for s in starts if base <= s < base + len(code)} | {base}), []
    for start, end in zip(starts, [*starts[1:], base + len(code)]):
        # By register: its last two halves, those of a value not whole yet, and its last whole value with when it came.
        halves, waiting, whole, at, count = {}, {}, {}, start, 0
        near = lambda register: whole[register][0] if register in whole and count - whole[register][1] <= NEAR else None

        def filled(register, low, high):  # a number that fills the register: its high half may follow
            halves[register], waiting[register] = {False: low, True: high}, {False: low}
            whole[register] = (high << 16 | low, count)
        while at + 2 <= end:
            h0, = struct.unpack_from('<H', code, at - base)
            n = length(h0)
            if at + n > end:
                break
            count += 1
            words = struct.unpack_from(f'<{n // 2}H', code, at - base)
            given = any(a in linked for a in range(at, at + n))
            if h0 & 0xff00 == 0xe100:
                register, high = h0 & 0x1f, bool(h0 & 0x40)
                if given:  # the linker's
                    halves.pop(register, None)
                    waiting.pop(register, None)
                    whole.pop(register, None)
                elif h0 & 0xa0:  # (X) or (Z): a low half that fills the register, whose high half may follow
                    filled(register, words[1], 0xffff if h0 & 0x20 and words[1] & 0x8000 else 0)
                else:
                    known, new = halves.setdefault(register, {}), waiting.setdefault(register, {})
                    known[high] = new[high] = words[1]
                    # A low half alone may change the value that was there; a high half waits for its low one.
                    if len(new) == 2 or not high and True in known:
                        found.append((at, known[True] << 16 | known[False]))
                        whole[register] = (known[True] << 16 | known[False], count)
                    if len(new) == 2:
                        waiting.pop(register)
            elif h0 & 0xf400 == 0x6000:  # Rd = n (X) or Pd = n, a 7-bit number
                filled((h0 >> 8 & 8) | (h0 & 7), (h0 >> 3 & 0x7f) | (0xff80 if h0 & 0x200 else 0), 0xffff if h0 & 0x200 else 0)
            elif n == 8 and not given and (h0 >> 8 in (0xd8, 0xda) or h0 in (0xdc00, 0xde00)):
                found.append((at, words[1] << 16 | words[2]))
            elif h0 & 0xff00 == 0x4f00 and near(h0 & 7) is not None:  # Rd <<= k
                value = near(h0 & 7) << (h0 >> 3 & 31) & 0xffffffff
                found.append((at, value))
                whole[h0 & 7] = (value, count)
            elif h0 & 0xff80 == 0x4580:  # Pd = (Pd + Ps) << 1 or 2: either may be the base
                for register in {8 + (h0 >> 3 & 7), 8 + (h0 & 7)}:
                    if near(register) is not None:
                        found.append((at, near(register) << (2 if h0 & 0x40 else 1) & 0xffffffff))
            elif h0 & 0xfc00 == 0x5c00 and near(8 + (h0 >> 3 & 7)) is not None:  # Pd = Ps0 + (Ps1 << 1 or 2)
                found.append((at, near(8 + (h0 >> 3 & 7)) << (2 if h0 & 0x200 else 1) & 0xffffffff))
            at += n
    return found


def decode(read, pc):
    hws = struct.unpack('<4H', read(pc, 8))
    k, a, b = kind(pc, hws)
    return length(hws[0]), k, a, b, hws


def enc_pcrel24(op, pc, target):
    d = (target - pc) // 2
    require((target - pc) % 2 == 0 and -(1 << 23) <= d < (1 << 23), 'pcrel24 out of range at %#x' % pc)
    return struct.pack('<HH', op | ((d >> 16) & 0xff), d & 0xffff)


def enc_jumps(pc, target):
    d = (target - pc) // 2
    require((target - pc) % 2 == 0 and -2048 <= d < 2048, 'JUMP.S out of range at %#x' % pc)
    return struct.pack('<H', 0x2000 | (d & 0xfff))


def enc_abs(op, target):
    return struct.pack('<4H', op, target >> 16, target & 0xffff, 0)


def jump_absolute(target):
    return enc_abs(0xdc00, target)


# ---------------------------------------------------------------- regions
STOPS = ('rts', 'ret_other', 'jump_ind', 'jumpa', 'pcrel_ind')
UNSAFE = ('ret_other', 'pcrel_ind', 'loopreg_write', 'rets_read', 'retx_read', 'excpt', 'unknown64',
          'unknown32', 'pseudo', 'bfp32', 'sysreg_write')


def region(read, entry, end):
    """Decode every instruction reachable from entry through in-region edges of [entry, end).

    Direct jumps (JUMP.S/JUMP.L) to outside [entry, end) are tail transfers; conditional branches and
    loop ends must stay inside (an error otherwise). Returns dict(ins={pc: (len, kind, a, b, hws)},
    out=[(pc, kind, target)] for every transfer leaving the region (calls included), errors=[...])."""
    ins, out, errors = {}, [], []
    work = [entry]
    while work:
        pc = work.pop()
        while pc not in ins:
            if not (entry <= pc < end):
                errors.append('flow leaves the region at %#x' % pc); break
            n, k, a, b, hws = decode(read, pc)
            if pc + n > end:
                errors.append('instruction at %#x crosses the region end' % pc)
            ins[pc] = (n, k, a, b, hws)
            if k in UNSAFE:
                errors.append('%s at %#x' % (k, pc))
            if k == 'brcc':
                if entry <= a < end: work.append(a)
                else: errors.append('conditional branch leaves the region at %#x' % pc)
            elif k == 'lsetup':
                if not (entry <= a < end and entry <= b < end):
                    errors.append('hardware loop outside the region at %#x' % pc)
            elif k in ('jumps', 'jumpl'):
                if entry <= a < end:
                    pc = a; continue
                out.append((pc, k, a)); break
            elif k in ('call', 'calla', 'call_ind', 'jumpa', 'jump_ind'):
                out.append((pc, k, a))
            if k in STOPS:
                break
            pc += n
    # Constants inside the region that name the region's own code (a PC-dependent data read or address).
    for pc, (n, k, a, b, hws) in ins.items():
        if k == 'imm64' and entry <= a < end:
            errors.append('absolute address %#x into the region at %#x' % (a, pc))
    # LDIMM halves (1110 0001 Z H S reg(5)): .H when H set; .L, (Z) or (X) otherwise. Pair every high
    # half with every low half of the same register in the region (conservative).
    highs, lows = {}, {}
    for pc, (n, k, a, b, hws) in ins.items():
        if k == 'ldimm':
            reg = hws[0] & 0x1f
            (highs if hws[0] & 0xe0 == 0x40 else lows if not hws[0] & 0x40 else {}).setdefault(reg, set()).add(hws[1])
    for reg, hs in highs.items():
        for h in hs:
            for lo in lows.get(reg, ()):
                v = (h << 16) | lo
                if entry <= v < end:
                    errors.append('half-immediate address %#x into the region (register %d)' % (v, reg))
    return dict(ins=ins, out=out, errors=errors)


def branch_targets(info):
    """Every address an instruction of the decoded region transfers to (or loops at): relative and
    absolute jumps and calls, conditional branches, loop tops, bottoms and exits."""
    t = set()
    for pc, (n, k, a, b, hws) in info['ins'].items():
        if k in ('brcc', 'jumps', 'jumpl', 'call', 'jumpa', 'calla'):
            t.add(a)
        elif k == 'lsetup':
            t.update((a, b))
            # the instruction after the loop bottom is where the loop exits to
            t.add(b + info['ins'][b][0] if b in info['ins'] else b)
    return t


# ---------------------------------------------------------------- reference scan
def references(view, targets, code_ranges):
    """Every place in the loaded image that could name an address in `targets` (a set): aligned data
    words, 64-bit immediates and LDIMM pairs at any halfword, PC-relative 24-bit transfers at any
    halfword, short branches and loop setups at any halfword of `code_ranges` (conservative: operand
    halfwords count too). Returns [(kind, at, value)]."""
    hits = []
    lo_t, hi_t = min(targets), max(targets)
    for t, d in view.stored():
        n = len(d) // 2
        hw = struct.unpack('<%dH' % n, d[:2 * n])
        code = any(lo < t + len(d) and t < hi for lo, hi in code_ranges)
        for i in range((-t) % 4, len(d) - 3, 4):
            v = struct.unpack_from('<I', d, i)[0]
            if lo_t <= v <= hi_t and v in targets: hits.append(('word', t + i, v))
        for k in range(n):
            a = t + 2 * k
            h0 = hw[k]
            if k + 2 < n and h0 >> 8 in (0xd8, 0xda, 0xdc, 0xde):
                v = (hw[k + 1] << 16) | hw[k + 2]
                if v in targets: hits.append(('imm64', a, v))
            if k + 1 < n and h0 & 0xfe00 == 0xe200:
                v = a + 2 * sext(((h0 & 0xff) << 16) | hw[k + 1], 24)
                if v in targets: hits.append(('pcrel24', a, v))
            if k + 1 < n and h0 & 0xffe0 == 0xe140 and (hw[k + 1] << 16) | 0xffff >= lo_t and hw[k + 1] << 16 <= hi_t:
                reg = h0 & 0x1f
                for j in range(max(0, k - 32), min(n - 1, k + 32)):
                    if hw[j] & 0xff00 == 0xe100 and not hw[j] & 0x40 and hw[j] & 0x1f == reg:
                        v = (hw[k + 1] << 16) | hw[j + 1]
                        if v in targets: hits.append(('ldimm', a, v))
            if code:
                if 0x1000 <= h0 < 0x3000:
                    v = a + 2 * (sext(h0 & 0x3ff, 10) if h0 < 0x2000 else sext(h0 & 0xfff, 12))
                    if v in targets: hits.append(('short', a, v))
                if k + 1 < n and 0xe080 <= h0 <= 0xe0ff:
                    # Every reading of the top (classic and Blackfin+), and the bottom.
                    for v in (a + 2 * (h0 & 0xf), a + 4, a + 2 * (hw[k + 1] & 0x3ff)):
                        if v in targets: hits.append(('lsetup', a, v))
    return hits


def walk(read, start, span=0x4000):
    """Recursive decode from a function entry, following conditional branches and direct jumps within
    +-span, stopping at returns and indirect or absolute jumps. {pc: length}."""
    seen = {}
    work = [start]
    while work:
        pc = work.pop()
        while pc not in seen and abs(pc - start) < span:
            n, k, a, b, _ = decode(read, pc)
            seen[pc] = n
            if k == 'brcc' and abs(a - start) < span:
                work.append(a)
            if k in ('jumps', 'jumpl') and abs(a - start) < span:
                pc = a; continue
            if k in STOPS or k in ('jumps', 'jumpl'):
                break
            pc += n
    return seen


def constants(read, start, span=0x4000):
    """Every address the code reachable from `start` (walk) names: LDIMM .H/.L pairs of one register within
    16 bytes of each other (as code builds an address), 64-bit immediates and absolute or long transfers. A half
    pairs only with a half of the other kind that no load of the same half of that register overwrites between
    them: `P2.L = a; P2.H = b; ...; P2.L = c; P2.H = d` names b:a, b:c and d:c, never d:a, which the code
    cannot hold (and which, as a SDK symbol's low half moves with the build's layout, could land anywhere)."""
    highs, lows, out = [], [], set()
    for pc in walk(read, start, span):
        n, k, a, b, hws = decode(read, pc)
        if k == 'ldimm':
            if hws[0] & 0xe0 == 0x40:
                highs.append((pc, hws[0] & 0x1f, hws[1]))
            elif not hws[0] & 0x40:
                lows.append((pc, hws[0] & 0x1f, hws[1]))
        elif k in ('imm64', 'jumpa', 'calla', 'jumpl', 'call', 'jumps') and a is not None:
            out.add(a)
    def between(loads, reg, a, b):
        return any(r == reg and min(a, b) < pc < max(a, b) for pc, r, _v in loads)
    for ph, reg, h in highs:
        out.update((h << 16) | lo for pl, r, lo in lows if r == reg and abs(pl - ph) <= 16 and
                   not between(lows, reg, pl, ph) and not between(highs, reg, pl, ph))
    return out


def operand_hit(read, at, witness):
    """True when decoding from `witness` (a function entry) puts the halfword at `at` inside a longer
    instruction, never at an instruction start: a branch pattern there is an operand, not a branch."""
    seen = walk(read, witness)
    if at in seen:
        return False
    return any(pc < at < pc + n for pc, n in seen.items())


def loaded_memory(view, lo, size):
    """(memory, loaded) of [lo, lo + size) as the loader leaves it: stored records and fills alike, the last record
    to load an address winning; `loaded` marks the bytes some record loads."""
    memory, loaded = bytearray(size), bytearray(size)
    for b in view.recs:
        a, c = max(lo, b['target']), min(lo + size, b['target'] + b['count'])
        if a >= c:
            continue
        if b['fill']:
            word = b['argument'].to_bytes(4, 'little')
            skew = (a - b['target']) % 4
            memory[a - lo:c - lo] = ((word[skew:] + word[:skew]) * ((c - a) // 4 + 1))[:c - a]
        else:
            memory[a - lo:c - lo] = view.raw[b['offset'] + 16 + a - b['target']:b['offset'] + 16 + c - b['target']]
        loaded[a - lo:c - lo] = bytes([1]) * (c - a)
    return memory, loaded


def shift_built(guarded):
    """{(form, imm16)} of every 16-bit immediate load whose value, shifted left by 1 to 31 bits, lands in
    `guarded` ([lo, hi)): the compiler builds an address with low zero bits as `Rx = imm16 (Z); Rx <<= n`
    (0x11a06000 = 36099 (Z) << 13). form 'Z' zero-extends, 'X' sign-extends; the `.L` form leaves the high half,
    so it is listed under both readings. Derived from the range, not a constant."""
    lo, hi = guarded
    out = set()
    for n in range(1, 32):
        width = 32 - n                # (value << n) mod 2**32 keeps the value's low `width` bits
        for t in range((lo + (1 << n) - 1) >> n << n, hi, 1 << n):
            m = t >> n                # the value's low `width` bits must be m
            for imm in range(m & ((1 << min(width, 16)) - 1), 0x10000, 1 << min(width, 16)):
                for form, value in (('Z', imm), ('X', imm | 0xffff0000 if imm & 0x8000 else imm)):
                    if (value << n) & 0xffffffff == t:
                        out.add((form, imm))
    return out


def page_low_loads(view, lo, hi, guarded):
    """Every low-half immediate load (1110 0001 Z 0 S reg(5), imm16: `Rx = imm16 (Z)`, `Rx = imm16 (X)` or
    `Rx.L = imm16`) at any 2-byte-aligned address of [lo, hi) of the loaded memory (as page_high_halves reads it)
    whose immediate, shifted left by 1 to 31 bits, lands in `guarded` (shift_built): the compiler's other way to
    build a constant address, which no high half and no 64-bit immediate shows. Every such load is refused
    wherever it lies, with no look for the shift (a register can be shifted anywhere). Returns
    [(at, register, value it shifts into the range, form)]."""
    built = shift_built(guarded)
    if not built:
        return []
    imms = {imm for _f, imm in built}
    lo &= ~1
    size = hi + 2 - lo
    memory, loaded = loaded_memory(view, lo, size)
    out = []
    at = memory.find(0xe1, 1)
    while at != -1:
        if at % 2 and at + 3 <= size and not memory[at - 1] & 0x40 and all(loaded[at - 1:at + 3]) and at - 1 < hi - lo:
            imm = memory[at + 1] | memory[at + 2] << 8
            h0 = memory[at - 1]
            # Z (bit 7) zero-extends, S (bit 5) sign-extends, neither is `.L` (either reading).
            forms = ('Z',) if h0 & 0x80 else ('X',) if h0 & 0x20 else ('Z', 'X')
            match = [f for f in forms if (f, imm) in built] if imm in imms else []
            if match:
                value = imm | 0xffff0000 if match[0] == 'X' and imm & 0x8000 else imm
                into = [(value << n) & 0xffffffff for n in range(1, 32) if guarded[0] <= (value << n) & 0xffffffff < guarded[1]]
                name = '(Z)' if h0 & 0x80 else '(X)' if h0 & 0x20 else '.L'
                out.append((lo + at - 1, h0 & 0x1f, into[0], name))
        at = memory.find(0xe1, at + 1)
    return out


def page_high_halves(view, lo, hi, pages):
    """Every high-half immediate load (1110 0001 0 1 0 reg(5), imm16) of a page in `pages` (address >> 16) at any
    2-byte-aligned address of [lo, hi) of the loaded memory: stored records and fills alike, the last record to
    load an address winning, as the loader does; a pattern's second halfword may lie just past `hi`. Code,
    operands and data all count: a halfword pair is read wherever it lies. Returns [(at, register, page)]."""
    lo &= ~1
    size = hi + 2 - lo
    memory, loaded = loaded_memory(view, lo, size)
    out = []
    at = memory.find(0xe1, 1)
    while at != -1:
        # The pattern's first halfword is at the even address before `at` (0xe1 is its high byte).
        if at % 2 and at + 3 <= size and memory[at - 1] & 0xe0 == 0x40 and all(loaded[at - 1:at + 3]):
            page = memory[at + 1] | memory[at + 2] << 8
            if page in pages and at - 1 < hi - lo:
                out.append((lo + at - 1, memory[at - 1] & 0x1f, page))
        at = memory.find(0xe1, at + 1)
    return out
