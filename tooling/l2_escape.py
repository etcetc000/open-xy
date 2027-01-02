"""Whether a constant table's address, loaded by an address pair in a machine's copied code, can escape that code
(the l2_loader capability: a table is copied with a blob only when this proves it cannot).

Why. The loader rewrites the pair (`P1.L = lo; P1.H = hi`) to the table's arena copy. If the code then stores that
register into memory (a voice's or an engine's state, a static), passes it to a call or returns it, the arena address
outlives the copy: after an eviction and reuse of the space a later read goes through a stale address. So a table is
copied only when, from every pair that names it, every use of the loaded address is PROVEN to stay in registers of
the same function and to be used only as the base (or index) of a load. Anything not proven keeps it in DDR.

How. A forward data-flow over the function's control-flow graph, built from the linked module's disassembly
(objdump -d). Every sub-instruction is first CLASSIFIED by an explicit operand model (`classify`): its form (load,
store, push, pop, register operation, control flow, ...), every register it reads and every register it writes,
enumerated from its syntax (each destination of a multi-clause instruction, accumulators written inside an
expression, a post-modified address register, a loop register set by LSETUP, the implicit operands of the few
instructions that have them). Every word of the instruction must be a register, a known mnemonic or a known option;
anything else, and any form the model does not list, is UNKNOWN. Fail closed by construction: an unknown instruction
reached while any taint is live refuses the table, whatever registers it names, so a gap in the model can only cost a
copy, never admit an escape.

Taint starts at the pair's register half, follows every write whose reads include a tainted register, and is killed
by an unconditional full write that reads none. A tainted register may appear only as the base or index of a load or
store, in a register operation (its destinations become tainted) or in a compare (flags are not followed: a flag
cannot carry an address). It ESCAPES, and the table stays in DDR, when a tainted register is: stored (any `[...] =
reg`, pushes included); the base of a store (a write into the table); in R0-R2 at a CALL or a tail jump; in R0/R1 at a
return; the target of an indirect call; moved into SP or a system register; or live at an unknown instruction, or at
the end of a function that falls through its last instruction. The function FAILS CLOSED when it holds an
instruction objdump cannot decode, an indirect jump (`JUMP (Px)`), a jump into the middle of another function, or is
itself entered other than at its start. The one indirect jump followed is a switch's dispatch in a function whose jump
tables the build located (`Code.dispatch`): its successors are every case its tables name, and it is refused as a
tail jump is (the address in R0-R2) and when it jumps through the address itself.

What it cannot see, and why that is safe: values that leave through memory (every store of a tainted register is an
escape, except a spill to the function's own frame under the rules in docs/cpu-capabilities.md); a callee's own saves
of call-preserved registers (the callee restores them; it cannot learn the value other than through R0-R2 or memory,
both refused).
"""
import bisect
import re

# ---------------------------------------------------------------------------------------------------------------------
# The register file. TRACKED registers can hold an address (taint is kept per 16-bit half for the HALVED ones);
# SYSTEM registers must never receive one; FLAGS are single bits (written freely: a flag cannot carry an address).
HALVED_NAMES = [f'R{n}' for n in range(8)] + [f'P{n}' for n in range(6)] + ['FP'] + \
    [f'{k}{n}' for k in 'IMBL' for n in range(4)]
WHOLE_NAMES = ['SP', 'A0', 'A1', 'LC0', 'LC1', 'LT0', 'LT1', 'LB0', 'LB1']
SYSTEM = {'ASTAT', 'RETS', 'RETI', 'RETX', 'RETN', 'RETE', 'SEQSTAT', 'SYSCFG', 'USP', 'CYCLES', 'CYCLES2', 'EMUDAT'}
FLAGS = {'CC', 'AC0', 'AC1', 'AV0', 'AV1', 'AV0S', 'AV1S', 'AZ', 'AN', 'AQ', 'VS', 'AC0_COPY', 'V_COPY'}
REGISTERS = set(HALVED_NAMES) | set(WHOLE_NAMES) | SYSTEM | FLAGS
HALVED = re.compile(r'^([RPIMBL][0-7]|FP)$')
# Words that may appear besides registers: mnemonics and functions (FUNCS) and options in parentheses (OPTIONS).
FUNCS = {'ABS', 'MIN', 'MAX', 'ROT', 'BY', 'PACK', 'EXTRACT', 'DEPOSIT', 'ASHIFT', 'LSHIFT', 'SIGNBITS', 'EXPADJ',
         'ONES', 'ALIGN8', 'ALIGN16', 'ALIGN24', 'BITTST', 'RND', 'RND12', 'RND20'}
OPTIONS = {'X', 'Z', 'S', 'NS', 'IS', 'IU', 'FU', 'T', 'TFU', 'IH', 'ISS2', 'M', 'V', 'R', 'CO', 'SCO', 'ASR', 'ASL',
           'BREV', 'BP', 'LO', 'HI', 'S2RND', 'NO'}
# Functions with operands their syntax does not name: (reads, writes). Instructions not in this table and not listed
# by `classify` are unknown, so a form with a hidden operand cannot pass unseen.
IMPLICIT = {'VIT_MAX': ({'A0'}, {'A0'})}
FUNCS |= set(IMPLICIT)

RANGE = re.compile(r'\b([RPA])([0-7]):([0-7])\b', re.I)
WORD = re.compile(r'(?<![0-9A-Za-z_])([A-Za-z_][A-Za-z0-9_]*)(\.[A-Za-z])?')
LINE = re.compile(r'^\s*([0-9a-f]{8}):\s+(?:[0-9a-f]{2} )+\s*(.*)$')
FUNC = re.compile(r'^([0-9a-f]{8}) <(.+)>:\s*$')
ADDR = re.compile(r'\b0x([0-9a-f]+)\b')


def parts(name, suffix=''):
    """The taint keys of a register reference: a half (`R0.L`) or both halves for the halved registers, the whole
    register otherwise (`A0.X`, `A0.W` are A0)."""
    name, suffix = name.upper(), suffix.upper()
    if HALVED.match(name):
        if suffix in ('.L', '.H'):
            return {name + suffix}
        if suffix == '.B':
            return {name + '.L'}
        return {name + '.L', name + '.H'}
    return {name}


def expand(names):
    out = set()
    for n in names:
        out |= parts(n)
    return out


CALL_CLOBBERED = expand({'R0', 'R1', 'R2', 'R3', 'P0', 'P1', 'P2', 'I0', 'I1', 'I2', 'I3', 'M0', 'M1', 'M2', 'M3', 'B0',
                         'B1', 'B2', 'B3', 'L0', 'L1', 'L2', 'L3', 'A0', 'A1', 'LC0', 'LC1', 'LT0', 'LT1', 'LB0', 'LB1'})
ARGS = expand({'R0', 'R1', 'R2'})
RESULT = expand({'R0', 'R1'})
SP_KEYS = {'SP'}
FP_KEYS = {'FP.L', 'FP.H'}


class Unknown(Exception):
    pass


def regs(text):
    """Every register a piece of syntax names, as taint keys. Raises Unknown on a word that is neither a register,
    a known function or mnemonic, nor an option."""
    out = set()
    for m in RANGE.finditer(text):
        kind, hi, lo = m.group(1).upper(), int(m.group(2)), int(m.group(3))
        out |= expand({f'{kind}{n}' for n in range(min(hi, lo), max(hi, lo) + 1)})
    text = RANGE.sub(' ', text)
    for m in WORD.finditer(text):
        word, suffix = m.group(1).upper(), (m.group(2) or '')
        if word in REGISTERS:
            out |= parts(word, suffix)
        elif word not in FUNCS and word not in OPTIONS:
            raise Unknown(word)
    return out


def names(text):
    """`regs` for code that only looks (Frame, callee_area): unknown words are ignored there."""
    try:
        return regs(text)
    except Unknown:
        return set()


class Code:
    """The linked module's disassembly: functions (start, end, name) and instructions {address: text}."""

    def __init__(self, text):
        self.insn, self.order, self.funcs = {}, [], []
        current = None
        for line in text.splitlines():
            m = FUNC.match(line)
            if m:
                current = [int(m.group(1), 16), None, m.group(2)]
                self.funcs.append(current)
                continue
            m = LINE.match(line)
            if m and current is not None:
                a = int(m.group(1), 16)
                if not m.group(2).strip():
                    continue      # the second line of a long instruction's bytes (objdump prints no text there)
                self.insn[a] = clean(m.group(2))
                self.order.append(a)
                current[1] = a
        self.order.sort()
        self.funcs = sorted(f for f in self.funcs if f[1] is not None)
        self.starts = {f[0] for f in self.funcs}
        self._first = [f[0] for f in self.funcs]
        self._entered = None
        # A switch's dispatch: function start -> every address its jump tables name (tooling/l2_loader.py dispatch).
        # In such a function an absolute `JUMP (Pn)` goes to one of them or, as an indirect tail jump, out of it.
        self.dispatch = {}

    def function_of(self, address):
        k = bisect.bisect_right(self._first, address) - 1
        if k >= 0 and self.funcs[k][0] <= address <= self.funcs[k][1]:
            return tuple(self.funcs[k])
        return None

    def body(self, start, last):
        return self.order[bisect.bisect_left(self.order, start):bisect.bisect_right(self.order, last)]

    def next_after(self, a):
        k = bisect.bisect_right(self.order, a)
        return self.order[k] if k < len(self.order) else None

    def entered_inside(self):
        """Addresses inside a function (not its start) that a jump in another function targets."""
        if self._entered is None:
            self._entered = set()
            for start, last, _name in self.funcs:
                if last is None:
                    continue
                for a in self.body(start, last):
                    t = jump_target(self.insn[a])
                    if t is not None and not (start <= t <= last) and t not in self.starts:
                        self._entered.add(t)
        return self._entered


def clean(text):
    text = re.sub(r'/\*.*?\*/', '', text)
    text = re.sub(r'<[^>]*>', '', text)
    return text.strip().rstrip(';').strip()


def jump_target(text):
    t = text.upper()
    if ('JUMP' in t or 'CALL' in t) and '(P' not in t.replace(' ', '') and 'LSETUP' not in t:
        m = ADDR.search(text)
        if m and ('JUMP' in t):
            return int(m.group(1), 16)
    return None


def split_assign(op):
    """(lhs, operator, rhs) at the first top-level assignment of a sub-op, or None. Compound operators (+=, -=, <<=,
    >>=, >>>=, |=, &=, ^=, *=) keep the destination's taint."""
    depth = 0
    for i, ch in enumerate(op):
        if ch in '[(':
            depth += 1
        elif ch in '])':
            depth -= 1
        elif ch == '=' and depth == 0:
            if i + 1 < len(op) and op[i + 1] == '=':
                return None
            if i > 0 and op[i - 1] in '<>!' and not op[:i].rstrip().endswith(('<<', '>>')):
                return None    # a comparison (<=, >=, !=)
            k = i
            while k > 0 and op[k - 1] in '+-*<>|&^':
                k -= 1
            return op[:k].strip(), op[k:i + 1], op[i + 1:].strip()
    return None


def top_split(text, sep=','):
    """`text` split at `sep` outside brackets and parentheses."""
    out, depth, cur = [], 0, ''
    for ch in text:
        if ch in '[(':
            depth += 1
        elif ch in '])':
            depth -= 1
        if ch == sep and depth == 0:
            out.append(cur)
            cur = ''
        else:
            cur += ch
    out.append(cur)
    return [x.strip() for x in out]


# ---------------------------------------------------------------------------------------------------------------------
# The operand model.

class Op:
    """One classified sub-instruction.
    kind: 'quiet' 'link' 'unlink' 'ret' 'jump' 'ijump' 'call' 'icall' 'reg' 'load' 'store' 'push' 'pop' 'lsetup'
    assigns: [(destination keys, keys read for it, full)]: the destination takes the taint of what it reads; a full
      write that reads no tainted key kills it (partial writes, e.g. A0.L, read the destination too);
    mem: for loads, stores, pushes and pops: {'address': text, 'size': 4/2/1, 'base': keys, 'index': keys,
      'src': keys (stores), 'dst': keys (loads), 'regs': keys (multi-push/pop)}."""

    def __init__(self, kind, assigns=(), mem=None, target=None, reads=()):
        self.kind, self.assigns, self.mem, self.target = kind, list(assigns), mem, target
        self.reads = set(reads)
        for _d, r, _f in self.assigns:
            self.reads |= r
        if mem:
            for k in ('base', 'index', 'src', 'regs'):
                self.reads |= mem.get(k, set()) if k != 'regs' or kind == 'push' else set()

    @property
    def writes(self):
        out = set()
        for d, _r, _f in self.assigns:
            out |= d
        return out


ADDRESS = re.compile(r'^(?P<size>[WB]?)\[\s*(?P<pre>--)?\s*(?P<base>[A-Z][A-Z0-9]*)\s*'
                     r'(?:(?P<post>\+\+|--)\s*(?P<pidx>[A-Z][A-Z0-9]*)?|(?P<sign>[+-])\s*(?P<neg>-)?\s*(?P<off>0X[0-9A-F]+|[0-9]+))?'
                     r'\s*\]\s*(?:\((?P<ext>[ZX])\))?$')


def address(text):
    """A memory operand: (size, base keys, index keys, post-modify assigns, direct (base, offset) or None)."""
    m = ADDRESS.match(text.strip().upper())
    if not m or m.group('base') not in REGISTERS:
        raise Unknown(text)
    base = parts(m.group('base'))
    size = {'': 4, 'W': 2, 'B': 1}[m.group('size')]
    index, writes, direct = set(), [], None
    if m.group('pidx'):
        if m.group('pidx') not in REGISTERS:
            raise Unknown(text)
        index = parts(m.group('pidx'))
        writes.append((base, base | index, True))      # [P1 ++ P2]: P1 becomes P1 + P2
    elif m.group('post') or m.group('pre'):
        writes.append((base, set(base), True))         # [P1++], [--SP]: P1 stays what it was plus a constant
    else:
        off = m.group('off')
        k = 0 if off is None else int(off, 0)
        negative = (m.group('sign') == '-') != bool(m.group('neg'))      # [P3 + -0x4] is [P3 - 0x4]
        direct = (m.group('base'), -k if negative else k)
    return size, base, index, writes, direct


def destination(lhs):
    """(keys, full) of a register destination: a register, a half, a pair (A1:0), or a tuple ((R0, R1))."""
    t = lhs.strip()
    if t.startswith('(') and t.endswith(')') and ',' in t:
        keys = set()
        for x in top_split(t[1:-1]):
            k, _full = destination(x)
            keys |= k
        return keys, True
    m = re.match(r'^([A-Z][A-Z0-9_]*)(\.[LHXWB])?$', t.upper())
    if m:
        name, suffix = m.group(1), m.group(2) or ''
        if name not in REGISTERS:
            raise Unknown(lhs)
        if HALVED.match(name) or suffix == '':
            return parts(name, suffix), True
        return parts(name), False      # part of a whole register (A0.L, A0.X): the rest keeps its value
    if RANGE.match(t) and RANGE.sub('', t).strip() == '':
        return regs(t), True
    raise Unknown(lhs)


def expression(rhs):
    """(keys read, nested assigns) of an expression; nested assignments `(A0 += x)` and chains (`A1 = A0 = 0`) are
    the extra writes the instruction makes."""
    nested = []
    text = rhs
    while True:
        m = re.search(r'\(\s*(A[01](?:\.[LHXW])?)\s*([-+]?=)', text, re.I)
        if not m:
            break
        depth, end = 0, None
        for i in range(m.start(), len(text)):
            if text[i] == '(':
                depth += 1
            elif text[i] == ')':
                depth -= 1
                if depth == 0:
                    end = i
                    break
        if end is None:
            raise Unknown(rhs)
        inner = text[m.end():end]
        dst, full = destination(m.group(1))
        reads = regs(inner) | (dst if m.group(2) != '=' or not full else set())
        nested.append((dst, reads, full and m.group(2) == '='))
        text = text[:m.start()] + ' ' + m.group(1) + ' ' + text[end + 1:]
    chain = split_assign(text)
    if chain is not None:
        reads, more = expression(chain[2])
        dst, full = destination(chain[0])
        if chain[1] != '=':
            reads |= dst
        nested.append((dst, set(reads), full and chain[1] == '='))
        nested.extend(more)
        return set(reads), nested      # `A1 = A0 = x`: A1 takes x, as A0 does
    if '=' in re.sub(r'(==|<=|>=|!=)', '', text):
        raise Unknown(rhs)
    reads = regs(text)
    for word, (implicit_reads, implicit_writes) in IMPLICIT.items():
        if re.search(rf'\b{word}\b', text, re.I):
            reads |= implicit_reads
            nested.append((set(implicit_writes), set(reads) | implicit_reads, False))
    return reads, nested


def classify(op):
    """The Op for one sub-instruction (no `||`, no `IF CC` prefix), or raise Unknown."""
    u = re.sub(r'\s+', ' ', op.strip().upper())
    if u in ('NOP', 'MNOP', 'SSYNC', 'CSYNC', 'IDLE', ''):
        return Op('quiet')
    if re.match(r'^(RAISE|EXCPT) (0X)?[0-9A-F]+$', u):
        return Op('quiet')
    if re.match(r'^LINK 0X[0-9A-F]+$', u):
        return Op('link', assigns=[(SP_KEYS, SP_KEYS, True), (FP_KEYS, SP_KEYS, True)])
    if u == 'UNLINK':
        return Op('unlink', assigns=[(SP_KEYS, FP_KEYS, True), (FP_KEYS, set(), True)])
    if u in ('RTS', 'RTI', 'RTX', 'RTN', 'RTE'):
        return Op('ret')
    m = re.match(r'^(JUMP|CALL)(\.[SLX])? \(\s*(PC \+ )?(P[0-5])\s*\)$', u)
    if m:
        return Op('ijump' if m.group(1) == 'JUMP' else 'icall', reads=parts(m.group(4)))
    m = re.match(r'^(JUMP|CALL)(\.[SLX])? 0X([0-9A-F]+)(?: \(BP\))?$', u)
    if m:
        return Op('jump' if m.group(1) == 'JUMP' else 'call', target=int(m.group(3), 16))
    m = re.match(r'^LSETUP ?\( ?0X([0-9A-F]+) ?, ?0X([0-9A-F]+) ?\) ?(LC[01])(?: ?= ?(P[0-5]|FP|SP)(?: ?>> ?(?:0X)?1)?)?$', u)
    if m:
        n = m.group(3)[-1]
        counter = parts(m.group(4)) if m.group(4) else {f'LC{n}'}
        return Op('lsetup', assigns=[({f'LC{n}'}, counter, m.group(4) is not None),
                                     ({f'LT{n}'}, set(), True), ({f'LB{n}'}, set(), True)])
    m = re.match(r'^(PREFETCH|FLUSH|FLUSHINV|IFLUSH) (\[.*\])$', u)
    if m:
        _size, base, _index, writes, _direct = address(m.group(2))
        return Op('quiet', assigns=writes, reads=base)
    m = re.match(r'^(CLI|STI) (R[0-7])$', u)
    if m:
        return Op('reg', assigns=[(parts(m.group(2)), set(), True)] if m.group(1) == 'CLI' else [],
                  reads=parts(m.group(2)) if m.group(1) == 'STI' else ())
    m = re.match(r'^(BITSET|BITCLR|BITTGL) ?\( ?(R[0-7]) ?, ?(0X)?[0-9A-F]+ ?\)$', u)
    if m:
        r = parts(m.group(2))
        return Op('reg', assigns=[(r, r, False)])
    m = re.match(r'^(DIVQ|DIVS) ?\( ?(R[0-7]) ?, ?(R[0-7]) ?\)$', u)
    if m:
        r = parts(m.group(2))
        return Op('reg', assigns=[(r, r | parts(m.group(3)), False)])
    # pushes and pops
    m = re.match(r'^\[--SP\] = \((.*)\)$', u)
    if m:
        keys = regs(m.group(1))
        return Op('push', assigns=[(SP_KEYS, SP_KEYS, True)], mem={'regs': keys, 'size': 4})
    m = re.match(r'^\((.*)\) = \[SP\+\+\]$', u)
    if m:
        keys = regs(m.group(1))
        return Op('pop', assigns=[(SP_KEYS, SP_KEYS, True)], mem={'regs': keys, 'size': 4})
    clauses = top_split(op)
    assigns, mem, kind = [], None, 'reg'
    for clause in clauses:
        parts_ = split_assign(clause)
        if parts_ is None:
            raise Unknown(clause)
        lhs, operator, rhs = parts_
        if '[' in lhs:
            if len(clauses) != 1 or operator != '=':
                raise Unknown(clause)
            size, base, index, writes, direct = address(lhs)
            src = regs(rhs)
            if not src or re.search(r'[\[(]', rhs):
                raise Unknown(clause)
            push = lhs.strip().upper().replace(' ', '').startswith('[--SP]')
            return Op('push' if push else 'store', assigns=writes,
                      mem={'address': lhs, 'size': size, 'base': base, 'index': index, 'src': src,
                           'direct': direct, 'regs': src})
        dst, full = destination(lhs)
        if dst <= FLAGS:
            reads, nested = expression(rhs)
            assigns.extend(nested)
            assigns.append((dst, reads, True))
            continue
        if '[' in rhs:
            if len(clauses) != 1 or operator != '=':
                raise Unknown(clause)
            size, base, index, writes, direct = address(re.sub(r'\s*\((Z|X)\)\s*$', '', rhs.strip(), flags=re.I))
            pop = rhs.strip().upper().replace(' ', '') == '[SP++]'
            return Op('pop' if pop else 'load', assigns=writes,
                      mem={'address': rhs, 'size': size, 'base': base, 'index': index, 'dst': dst,
                           'direct': direct, 'full': full, 'regs': dst})
        reads, nested = expression(rhs)
        if operator != '=' or not full:
            reads |= dst
        assigns.extend(nested)
        assigns.append((dst, reads, full and operator == '='))
    return Op(kind, assigns=assigns)


def compare(op):
    """A compare or flag operation without an assignment (`CC = R0 < R1` has one): BITTST forms. Op or None."""
    u = op.strip().upper()
    if re.match(r'^CC ?= ?!?BITTST', u):
        return Op('reg', assigns=[({'CC'}, names(op) - {'CC'}, True)])
    return None


def instruction(text):
    """[(Op, conditional)] for every sub-instruction of an objdump line; raises Unknown."""
    out = []
    for op in [o.strip() for o in text.split('||')]:
        conditional = False
        m = re.match(r'^IF\s+!?CC\s+(.*)$', op, re.I)
        if m:
            conditional, op = True, m.group(1)
        c = compare(op)
        out.append((c if c is not None else classify(op), conditional))
    return out


# ---------------------------------------------------------------------------------------------------------------------
# The frame and the spill rules.

class Frame:
    """What the analysis knows of a function's own stack frame (the spill rules, docs/cpu-capabilities.md l2_loader):
    - link: its LINK size (an FP-relative slot is SP + link + offset), None without a LINK, -1 with two;
    - fp_general: FP is written other than by LINK/UNLINK (FP is then an ordinary register, never a frame base);
    - formed: rule (b) fails: an address of its own frame (a register computed from SP, or from FP as frame pointer)
      is stored anywhere (into the frame too), passed to a call, returned, or meets an instruction not classified;
    - through: the instructions whose memory operand's base is such a frame address (a load there while a spill is
      live may read the spill back: rule c)."""

    def __init__(self, code, start, last, follow=True):
        self.link, self.fp_general, self.formed, self.through = None, False, False, set()
        self.following_frame = not follow     # the plain frame used while following frame addresses (rule b)
        sites = []
        for a in code.body(start, last):
            try:
                ops = instruction(code.insn[a])
            except Unknown:
                if names(code.insn[a]) & (SP_KEYS | FP_KEYS) and follow:
                    self.formed = f'{a:#x}: an unclassified instruction names SP or FP: {code.insn[a]}'
                continue
            for o, _conditional in ops:
                if o.kind == 'link':
                    m = re.search(r'0X([0-9A-F]+)', code.insn[a].upper())
                    self.link = int(m.group(1), 16) if self.link is None else -1
                    continue
                if o.kind == 'unlink':
                    continue
                for dst, reads, _full in o.assigns:
                    if dst & FP_KEYS:
                        self.fp_general = True
                if o.kind == 'reg':
                    for dst, reads, _full in o.assigns:
                        if dst - FLAGS and not dst & SP_KEYS:
                            sites.append((a, reads, dst))
        if not follow:
            return
        bases = SP_KEYS | (set() if self.fp_general else FP_KEYS)
        # FP written as an ordinary register (FP = SP + k) holds a frame address too: followed like any other.
        sites = [x for x in sites if self.fp_general or not x[2] & FP_KEYS]
        plain = Frame(code, start, last, follow=False)
        plain.fp_general = self.fp_general
        plain.link = self.link
        for a, reads, writes in sites:
            if reads & bases:
                reason = flow(code, (start, last), a, writes, plain)
                if reason:
                    self.formed = self.formed or reason
                    return
        self.through = plain.through

    def slot(self, direct):
        """The SP-relative byte offset of a direct frame operand (base, offset), or None."""
        if direct is None:
            return None
        base, k = direct
        if base == 'SP':
            return k if k >= 0 else None
        if base != 'FP' or self.fp_general or self.link is None or self.link < 0 or k >= 0:
            return None
        return self.link + k      # FP = SP + the LINK size, after the LINK


def callee_area(code, target):
    """Bytes at the caller's SP that a direct callee owns (its 12-byte argument home area and its stack arguments):
    read from the callee's own [FP + k] accesses (k >= 8 is the caller's frame) after its LINK; None when that cannot
    be read: any load relative to SP (its offsets would need the callee's SP depth, which is not tracked: with or
    without a LINK); an access through FP without a LINK (FP is then the caller's); an address formed from SP or FP;
    an instruction not classified."""
    f = code.function_of(target)
    if f is None or f[0] != target:
        return None
    area, link, fp_access = 12, False, False
    for a in code.body(f[0], f[1]):
        text = code.insn[a]
        try:
            ops = instruction(text)
        except Unknown:
            return None
        for o, _conditional in ops:
            if o.kind == 'link':
                link = True
            if o.kind in ('load', 'store') and o.mem['direct'] is not None:
                base, k = o.mem['direct']
                if base == 'FP':
                    fp_access = True
                if base == 'FP' and k >= 8:
                    area = max(area, k - 8 + 4)
                if base == 'SP' and o.kind == 'load':
                    return None
            if o.kind in ('load', 'store') and o.mem['direct'] is None and o.mem['base'] & (SP_KEYS | FP_KEYS):
                if o.kind == 'load' or not (o.mem['base'] & SP_KEYS):
                    return None
            if o.kind == 'reg':
                for dst, reads, _full in o.assigns:
                    if reads & (SP_KEYS | FP_KEYS) and dst - FLAGS - SP_KEYS - FP_KEYS:
                        return None
    if fp_access and not link:
        return None
    return area


# ---------------------------------------------------------------------------------------------------------------------
# The transfer function and the flow.

def slots_hit(out, k, size):
    """Tainted stack slots ('S:j', 4 bytes at SP + j) that bytes [k, k + size) overlap."""
    return {x for x in out if x.startswith('S:') and x != 'S:?' and int(x[2:]) < k + size and k < int(x[2:]) + 4}


def step(text, tainted, ctx, at=None):
    """The taint after one instruction, or a reason string (the address escapes or the code is not classified).
    Taint holds register keys and stack slots ('S:k', k bytes above SP; 'S:?' once SP moved after a spill). Every
    read uses the taint from before the instruction (parallel issue); the writes of all sub-ops then apply."""
    start, last, starts, frame, code, stack, returns = ctx
    t = text.upper()
    if not t or 'ILLEGAL' in t or t.startswith('.WORD') or t.startswith('.BYTE'):
        return 'an instruction objdump cannot decode'
    try:
        ops = instruction(text)
    except Unknown as e:
        return f'unclassified instruction (not in the operand model: {e}) while the address is live: {text}'
    adds, kills = set(), set()
    slots = {x for x in tainted if x.startswith('S:')}
    sp_moved = False
    for o, conditional in ops:
        if o.kind == 'ijump':
            if start not in code.dispatch or re.search(r'\(\s*PC\b', t):
                return 'an indirect jump'
            # A switch's dispatch (its targets are the flow's successors), or an indirect tail jump: refused as a
            # tail jump is, and never through the address itself.
            if o.reads & tainted:
                return f'an indirect jump through a tainted register: {text}'
            if tainted & ARGS:
                return f'in an argument register at an indirect jump: {sorted(tainted & ARGS)}'
            if tainted & RESULT:
                return f'in a result register at an indirect jump: {sorted(tainted & RESULT)}'
            continue
        if o.kind == 'icall' and o.reads & tainted:
            return f'an indirect call through a tainted register: {text}'
        if o.kind in ('call', 'icall'):
            if tainted & ARGS:
                # A direct call's callee may take the address as an argument when its own flow proves it stays
                # there: only read through, never stored, passed on unproven or returned (callee_keeps).
                # Not for a frame address (rule b): a callee could read a spill through it, which no flow follows.
                reason, back = callee_keeps(code, o.target, tainted & ARGS, stack) \
                    if o.kind == 'call' and not frame.following_frame else ('not followed', set())
                if reason:
                    return f'in an argument register at a call: {sorted(tainted & ARGS)} ({reason})'
                adds |= back          # the result register halves the callee may return it in
            if slots:
                if o.kind == 'icall' or 'S:?' in slots:
                    return 'a spilled copy live at a call whose argument area is unknown'
                area = callee_area(code, o.target)
                if area is None:
                    return "a spilled copy live at a call whose callee's argument area cannot be read"
                low = min(int(x[2:]) for x in slots)
                if low < area:
                    return f"a spilled copy at SP+{low} inside the callee's argument area ({area} bytes)"
            kills |= CALL_CLOBBERED
            continue
        if o.kind == 'ret':
            if tainted & RESULT:
                if returns is None:
                    return f'in a result register at a return: {sorted(tainted & RESULT)}'
                returns |= tainted & RESULT   # a followed callee: its caller goes on following them
            continue
        if o.kind == 'jump':
            target = o.target
            if not (start <= target <= last):
                if target not in starts:
                    return 'a jump into the middle of another function'
                if tainted & ARGS:
                    return f'in an argument register at a tail jump: {sorted(tainted & ARGS)}'
                if tainted & RESULT:
                    return f'in a result register at a tail jump: {sorted(tainted & RESULT)}'
            continue
        mem = o.mem
        if o.kind == 'push' and mem['regs'] & tainted:
            return f'stored: {text}'
        if o.kind == 'store':
            src, base = mem['src'] & tainted, (mem['base'] | mem['index']) & tainted
            k = frame.slot(mem['direct'])
            if base and not frame.following_frame:
                return f'stored: {text}'          # a write through the table's address
            if base and at is not None:
                frame.through.add(at)             # following a frame address: a store into the frame through it
            if src:
                if frame.following_frame:
                    return f'stored: {text} (a frame address stored)'
                if k is None:
                    return f'stored: {text}'
                if frame.formed:
                    return f'stored: {text} (a spill, but rule b fails: {frame.formed})'
                adds.add(f'S:{k}')
            elif k is not None and not conditional and mem['size'] == 4:
                kills.add(f'S:{k}')
        if o.kind in ('load', 'pop'):
            dst = mem['regs']
            base = (mem.get('base', set()) | mem.get('index', set())) & tainted
            if base and frame.following_frame and at is not None:
                frame.through.add(at)
            k = frame.slot(mem.get('direct'))
            stack = o.kind == 'pop' or bool(mem['base'] & SP_KEYS) or \
                (not frame.fp_general and bool(mem['base'] & FP_KEYS))
            live = {x for x in tainted if x.startswith('S:')}
            reload = False
            if live:
                if 'S:?' in live and (stack or at in frame.through):
                    reload = True
                elif k is not None and slots_hit(live, k, mem['size']):
                    reload = True                 # rule c, and a half or byte of a spilled slot
                elif k is None and stack:
                    reload = True                 # [SP++], a post-modified frame pointer
                elif at is not None and at in frame.through:
                    reload = True                 # through a register the function formed from SP or FP
            if reload:
                adds |= dst
            elif not conditional and mem.get('full', True):
                kills |= dst
        for dst, reads, full in o.assigns:
            if reads & tainted:
                if dst & (SYSTEM | SP_KEYS) - FLAGS:
                    return f'moved into SP or a system register: {text}'
                adds |= dst - FLAGS
            elif full and not conditional:
                kills |= dst - FLAGS
            if dst & SP_KEYS:
                sp_moved = True
    out = (set(tainted) - kills) | adds
    if sp_moved:
        spilled = {x for x in out if x.startswith('S:')}
        if spilled:
            out = (out - spilled) | {'S:?'}       # the offsets no longer hold: every later stack load re-taints
    return out


def terminal(text):
    """True when control never falls through the instruction (a return or an unconditional jump)."""
    u = text.upper().strip()
    if u.startswith('IF '):
        return False
    return u.startswith(('RTS', 'RTI', 'RTX', 'RTN', 'RTE')) or re.match(r'^JUMP\b', u) is not None


def successors(code, a, start, last):
    text = code.insn[a].upper()
    body_next = code.next_after(a)
    nxt = body_next if body_next is not None and body_next <= last else None
    outs = []
    t = jump_target(code.insn[a])
    if start in code.dispatch and re.match(r'^JUMP(\.[SLX])?\s*\(\s*P[0-5]\s*\)', text):
        return sorted(x for x in code.dispatch[start] if start <= x <= last)
    if terminal(text):
        if t is not None and start <= t <= last:
            outs.append(t)
        return outs
    if t is not None and start <= t <= last:
        outs.append(t)
    if nxt is not None:
        outs.append(nxt)
    return outs


def loop_edges(code, start, last):
    """Hardware loops: an edge from each LSETUP's last instruction back to its first."""
    edges = {}
    for a in code.body(start, last):
        text = code.insn[a]
        if text.upper().startswith('LSETUP'):
            m = ADDR.findall(text)
            if len(m) >= 2:
                first, end = int(m[0], 16), int(m[1], 16)
                if start <= first <= last and start <= end <= last:
                    edges.setdefault(end, []).append(first)
    return edges


def call_pair(code, high, reg):
    """Return the low instruction of a long call only if the pair is used solely for calls.

    Stay in one straight-line block. A scratch register dies at the call or tail jump.
    Follow a saved register across repeated calls until its stack restore.
    """
    function = code.function_of(high)
    if not function or not code.insn.get(high, '').startswith(reg + '.H = '):
        return None
    start, last, _ = function
    keys, low, called = parts(reg), None, False
    scratch = keys <= CALL_CLOBBERED
    loops = loop_edges(code, start, last)
    targets = code.entered_inside() | code.dispatch.get(start, set())
    targets.update(jump_target(code.insn[a]) for a in code.body(start, last))
    targets.update(a for row in loops.values() for a in row)
    at = high
    while at < last and at not in loops:
        at = code.next_after(at)
        if at in targets:
            break
        text = code.insn[at]
        if low is None and text.startswith(reg + '.L = '):
            low = at
            continue
        if low and text in (f'CALL ({reg})', f'JUMP ({reg})'):
            if scratch:
                return low
            if text.startswith('JUMP'):
                break
            called = True
            continue
        try:
            for op, conditional in instruction(text):
                if conditional or op.kind in ('jump', 'ijump', 'ret', 'lsetup') or op.reads & keys:
                    return None
                if op.kind in ('call', 'icall') and scratch:
                    return None
                if op.kind == 'pop' and keys <= op.mem['regs']:
                    return low if called else None
                if keys & (op.writes | (op.mem or {}).get('dst', set())):
                    return None
        except Unknown:
            break
    return None


def flow(code, function, origin, seed, frame, stack=(), entry=False, returns=None):
    """The forward data-flow from the instruction at `origin` (taint `seed` after it; with `entry`, before it) over
    the function's control flow: None when nothing escapes, else the reason. `stack`: the callers being followed
    (callee_keeps); `returns`, when given, collects the result register halves that hold the address at a return
    instead of refusing them (a followed callee's caller then goes on following them)."""
    start, last = function
    loops = loop_edges(code, start, last)
    ctx = (start, last, code.starts, frame, code, stack, returns)
    state, work, first = {}, [(origin, set(seed) if entry else None)], not entry
    while work:
        a, incoming = work.pop()
        if first:
            out, first = set(seed), False
        else:
            before = state.get(a)
            merged = set(incoming) | (before or set())
            if before is not None and merged == before:
                continue
            state[a] = merged
            out = step(code.insn[a], merged, ctx, a)
            if isinstance(out, str):
                return f'{a:#x}: {out}'
            if a == origin:
                out = out | set(seed)      # the origin again (a loop around it)
        if not out:
            continue
        if a == last and not terminal(code.insn[a]):
            return f'{a:#x}: the function falls through its last instruction with the address live'
        for b in successors(code, a, start, last) + loops.get(a, []):
            work.append((b, out))
    return None


# How many calls deep an address is followed into callees (callee_keeps); deeper, or a cycle, keeps the table in DDR.
CALLEE_DEPTH = 4


def checked(code, start, last):
    """Why a function cannot be analysed (entered inside, undecodable, an indirect jump), or None."""
    for a in code.body(start, last):
        if a != start and a in code.entered_inside():
            return 'its function is entered other than at its start'
        u = code.insn[a].upper()
        if 'ILLEGAL' in u or u.startswith('.WORD'):
            return 'an instruction objdump cannot decode'
        m = re.search(r'\bJUMP(\.[SLX])?\s*\(\s*(PC\s*\+\s*)?P[0-5]\s*\)', u)
        if m and (m.group(2) or start not in code.dispatch):
            return 'an indirect jump in its function'
    return None


def frame_of(code, start, last):
    # Kept on the disassembly itself, so they go with it: a kit's many links never accumulate.
    frames = code.__dict__.setdefault('_frames', {})
    if start not in frames:
        frames[start] = Frame(code, start, last)
    return frames[start]


def callee_keeps(code, target, keys, stack):
    """(None, the result register halves it may return the address in) when a direct callee entered with the address
    in the argument register halves `keys` is proven, by the same flow from its first instruction, to keep it: used
    only as a load base in its registers (or spilled under the frame rules), never stored or passed on unproven; a
    copy left in R0 or R1 at its return goes back to the caller, which goes on following it. The address then never
    outlives the caller's own proof: the loader evicts a blob only while its machine does not run. Else (the reason,
    None). A cycle of calls, or calls deeper than CALLEE_DEPTH, fail closed."""
    f = code.function_of(target) if target is not None else None
    if f is None or f[0] != target:
        return 'a callee that is no whole function', None
    if target in stack or len(stack) >= CALLEE_DEPTH:
        return 'callees followed too deep or in a cycle', None
    start, last, _name = f
    reason = checked(code, start, last)
    if reason:
        return f'callee {target:#x}: {reason}', None
    back = set()
    reason = flow(code, (start, last), start, keys, frame_of(code, start, last), stack + (target,), entry=True,
                  returns=back)
    return (f'callee {target:#x}: {reason}', None) if reason else (None, back)


def escapes(code, site):
    """None when the address an address pair at `site` (the pair's halfword address) loads is proven to stay a load
    base inside its function, else the reason it may escape."""
    instruction_at = site - 2
    if instruction_at not in code.insn:
        return 'the address pair is not at an instruction objdump decoded'
    f = code.function_of(instruction_at)
    if f is None:
        return 'the address pair is in no function'
    start, last, _name = f
    reason = checked(code, start, last)
    if reason:
        return reason
    pair = code.insn[instruction_at].split('||')[0]
    m = re.match(r'^\s*([RPIMBL][0-7]|FP)\.([LH])\s*=', pair, re.I) or \
        re.match(r'^\s*([RPIMBL][0-7]|FP)\s*=\s*-?0x[0-9a-f]+\s*\(([ZX])\)\s*$', pair, re.I)
    if not m:
        return 'the address pair does not write a register half'
    # `X = imm (Z)` writes the low half (and clears the high one, which the pair's other half then writes).
    seed = {m.group(1).upper() + '.' + ('L' if m.group(2).upper() in ('Z', 'X') else m.group(2).upper())}
    return flow(code, (start, last), instruction_at, seed, frame_of(code, start, last), (start,))
