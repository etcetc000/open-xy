"""The hot set of a machine, for the l2_loader capability (docs/cpu-capabilities.md#l2_loader): the functions its
audio entries reach by direct calls and tail jumps, and the small constant tables those functions address.

The audio entries are the slots of the machine's generated vtable that stock calls every block (AUDIO_VTABLES; the
audio stack bound in tooling/native.py reads the same slots). From them the graph follows:

- in a GCC-compiled unit (one whose assembly the build kept, `<object>.s`), each function as a block of that
  assembly: its direct calls and tail jumps (`CALL f`, `JUMP.L f`), its absolute calls (`Pn.H = f; Pn.L = f;
  CALL (Pn)`, the compiler's long call) and the tables it names by an address pair or a data word;
- in a hand-written or prebuilt object (a native routine, the arithmetic runtime), the whole object, followed by its
  relative calls' relocations.

A node that cannot be copied exactly (a hook's entry point, which stock enters by a relative branch; a function whose
labels are used outside its body; one that does not end in a return or a jump; an object with writable data; a table
over TABLE_LIMIT bytes) ends the walk there: a call to it is a call out of the hot set. `judge` refuses a machine
whose call out cannot take a veneer (from a fixed object, or by a short or conditional jump); a call out of a compiled
function, inside a loop too, goes through one. A function holding a switch's jump table (_CASE) is copied with its
table.

Nothing here changes a byte of the build: tooling/l2_loader.py reads the result to describe a machine's blob.
"""
import copy
import hashlib
import re
import threading
import struct
from pathlib import Path

from . import runtime
from .formats import elf_sections, require

# The largest constant table a plan takes (tooling/l2_loader.py finalize copies one over TABLE_CAP only with l2_wide).
TABLE_LIMIT = 49152
# The audio entries of a machine by kind: its generated vtable and the slots stock calls each block
# (native.audio_stack_bounds reads the same table).
AUDIO_VTABLES = {'effect': ('_{}_fx_vtable', (0x10,)), 'player': ('_{}_player_vtable', (0x14, 0x18, 0x1c, 0x28, 0x34)),
                 'drum': ('_{}_vtable', (12,))}
DEFAULT_VTABLE = ('_{}_vtable', (8,))
# LoadedVoices.hpp Methods: one 11-word row for each release/stereo/gain combination.
# All eight render words point to the same function in the shared pool blob.
POOL_VTABLES = ('sdk_loaded_vtables', tuple(4 * (11 * k + 2) for k in range(8)))
AUDIO_VTABLES['pool'] = POOL_VTABLES
CALLS = (9, 10, 13, 14)        # R_BFIN_PCREL24_JUMP_X, PCREL24, PCREL24_JUMP_L, PCREL24_CALL_X
SHORT = (1, 3, 4, 8, 19)       # PCREL5M2, PCREL10, PCREL12_JUMP, PCREL12_JUMP_S, PCREL11: never across sections
ADDRESS = (6, 7, 18)           # LUIMM16, HUIMM16, BYTE4_DATA
SHF_WRITE, SHF_ALLOC, SHF_EXEC = 1, 2, 4

NAME = r'[A-Za-z_.$][\w.$]*'

_SECTION = re.compile(r'^\s*\.(section|pushsection)\s+([^,\s;]+)(.*)$')
_TYPE = re.compile(r'^\s*\.type\s+(' + NAME + r')\s*,\s*(STT_FUNC|@function|STT_OBJECT|@object)\s*;?\s*$')
_SIZE = re.compile(r'^\s*\.size\s+(' + NAME + r')\s*,\s*(.+?)\s*;?\s*$')
_LABEL = re.compile(r'^\s*(' + NAME + r'):(?!:)(.*)$')
_NUMERIC_LABEL = re.compile(r'^\d+:')
_GLOBAL = re.compile(r'^\s*\.(global|globl|weak)\s+(' + NAME + r')\s*;?\s*$')
_ALIGN = re.compile(r'^\s*\.(?:p2)?align\s+(\d+)')
_XFER = re.compile(r'^(\s*)((?:if\s+!?cc\s+)?(?:call|jump(?:\.[lsx])?))\s+(' + NAME + r')(\s*(?:\(bp\))?\s*;.*)$', re.I)
_LONG = re.compile(r'^\s*\.(?:long|4byte|int|word)\s+(' + NAME + r')\s*(?:[+-]\s*\d+)?\s*;?\s*$')
_HALF = re.compile(r'\.[HhLl]\s*=\s*(' + NAME + r')')
_LSETUP = re.compile(r'^\s*lsetup\s*\(\s*(' + NAME + r')\s*,\s*(' + NAME + r')\s*\)', re.I)
# A switch's jump table, as GCC emits it inside the function's body: a section change to .rodata, alignment, one .L
# label, a word per case naming a .L label of the function (`.dd .L12;`), and the change back to the function's own
# section. The table is a constant table of the function (machine_plan locates it by its relocations; the loader
# points its words at the copy, tooling/l2_loader.py finalize); anything else in the excursion keeps the function in
# DDR, as before.
_CASE = re.compile(r'^\s*\.(?:dd|long|4byte|int|word)\s+(\.L[\w.$]*)\s*;?\s*$')
_TOKEN = re.compile(r'(?<![\w.$])(' + NAME + r')')
# An absolute call: `Pn.H = f; Pn.L = f; ... call (Pn);` (the compiler's long call), and any other call
# through a register (an indirect call: its target is not known from the text).
_ICALL = re.compile(r'^\s*(call|jump)\s*\(\s*(P[0-5])\s*\)\s*;', re.I)
_HALFSET = re.compile(r'^\s*(P[0-5])\.([HhLl])\s*=\s*(' + NAME + r')\s*;')
DATA = re.compile(r'^\s*\.(long|4byte|int|word|short|2byte|hword|byte|zero|skip|space|string|ascii|asciz)\b')
WIDTH = {'long': 4, '4byte': 4, 'int': 4, 'word': 4, 'short': 2, '2byte': 2, 'hword': 2, 'byte': 1}
ENDS = ('rts', 'rti', 'jump', 'jump.l', 'jump.s', 'jump.x', 'raise')




# The audio part of a loaded synth in parts holds no method table: the base's voice pool calls
# its callback table (loaded_voice.cpp.in), whose render word (+12) stock's every block reaches.
LOADED_VTABLE = ('{}_audio', (12,))


def audio_vtable(m):
    from .loadable.eligible import in_parts
    return LOADED_VTABLE if in_parts(m) else AUDIO_VTABLES.get(m.kind, DEFAULT_VTABLE)


# ---------------------------------------------------------------------------------------------- the objects
class Object:
    """One relocatable object: sections, symbols, relocations, COMDAT members."""

    def __init__(self, name, data, rewritable):
        self.name, self.rewritable = name, rewritable
        self.sha256 = hashlib.sha256(data).hexdigest()   # its identity: one name may have variants (l2_loader.Link)
        headers = [h for _at, h in elf_sections(data)]
        names_index = struct.unpack_from('<H', data, 50)[0]
        contents = lambda h: data[h[4]:h[4] + h[5]] if h[1] != 8 else b''
        strings = contents(headers[names_index])
        text = lambda tab, i: tab[i:tab.index(b'\0', i)].decode('ascii', 'replace')
        self.sections = [dict(name=text(strings, h[0]), type=h[1], flags=h[2], size=h[5], align=max(1, h[8]))
                         for h in headers]
        self.symbols, self.comdat = [], set()
        relocs = []
        for i, h in enumerate(headers):
            if h[1] == 2:  # SHT_SYMTAB
                names = contents(headers[h[6]])
                body = contents(h)
                for pos in range(0, h[5], 16):
                    index, value, size, info, _other, shndx = struct.unpack_from('<IIIBBH', body, pos)
                    self.symbols.append(dict(name=text(names, index), value=value, size=size, bind=info >> 4,
                                             type=info & 15, section=shndx))
            elif h[1] == 17:  # SHT_GROUP: flag word, then member section indices
                body = contents(h)
                self.comdat.update(struct.unpack_from('<%dI' % (len(body) // 4 - 1), body, 4))
            elif h[1] == 4:  # SHT_RELA
                relocs.append((h[7], contents(h)))
        self.relocs = []   # (section, offset, type, symbol index)
        self.relocs_full = []   # the same with the addend (tooling/l2_loader.py)
        for target, body in relocs:
            for pos in range(0, len(body), 12):
                offset, info, addend = struct.unpack_from('<IIi', body, pos)
                self.relocs.append((target, offset, info & 0xff, info >> 8))
                self.relocs_full.append((target, offset, info & 0xff, info >> 8, addend))

    def defined(self, shndx):
        return 0 < shndx < len(self.sections)


def read_objects(directory, names, rewritable):
    return {name: Object(name, (Path(directory) / name).read_bytes(), name in rewritable) for name in names}


def is_text(sec):
    return sec['flags'] & SHF_ALLOC and sec['flags'] & SHF_EXEC and sec['type'] == 1


def is_table(sec):
    return sec['flags'] & SHF_ALLOC and not sec['flags'] & (SHF_WRITE | SHF_EXEC) and sec['type'] == 1



def _code(line):
    return line.split('/*')[0].split('//')[0].strip()


class Block:
    """A function or a table of a GCC unit's assembly: lines [label, end] (end inclusive), its section."""

    def __init__(self, name, kind, start, section, align):
        self.name, self.kind, self.start, self.section, self.align = name, kind, start, section, align
        self.end = None
        self.size = None            # bytes (from the object's symbol table, filled in later)
        self.bind = 'local'
        self.problem = None         # why it cannot be copied
        self.calls = []             # (line index, instruction, target name)
        self.refs = set()           # names addressed (.H/.L pairs, .long words)
        self.labels = set()         # .L labels defined inside
        self.abscalls = []          # (line, 'call.abs'|'jump.abs', target, (half lines)): Pn = &target; call (Pn)
        self.indirect = []          # (line, instruction): a call or jump through a register of unknown value
        self.switches = []          # (label, [entry labels], section): its switch jump tables (_CASE)


class Unit:
    """One GCC unit's assembly, parsed into blocks."""

    def __init__(self, obj, text):
        self.obj, self.lines = obj, text.split('\n')
        self.blocks = {}
        self._parse()

    def _parse(self):
        lines = self.lines
        current, previous, stack = '.text', '.text', []
        types, binds, sizes = {}, {}, {}
        func = None
        align = 4
        data = None
        switch = None               # a jump table being read inside `func`: [label, entries, section, line]
        for i, line in enumerate(lines):
            code = _code(line)
            m = _SECTION.match(line)
            bare = code.rstrip(';')
            switched = False
            if m:
                if m.group(1) == 'pushsection':
                    stack.append((current, previous))
                previous, current = current, m.group(2)
                switched = True
            elif bare in ('.text', '.data', '.bss'):
                previous, current = current, bare
                switched = True
            elif bare == '.popsection':
                require(stack, f'{self.obj}: .popsection without .pushsection')
                current, previous = stack.pop()
                switched = True
            elif bare == '.previous':
                current, previous = previous, current
                switched = True
            elif re.match(r'^\s*\.subsection\b', line):
                require(False, f'{self.obj}: .subsection in its assembly (not copied)')
            if data is not None and (switched or _GLOBAL.match(line) or _TYPE.match(line) or _SIZE.match(line) or
                                     (_LABEL.match(line) and not _LABEL.match(line).group(1).startswith('.L')) or
                                     re.match(r'^\s*\.(local|comm|lcomm|align|p2align)\b', line)):
                data.end = i - 1
                data = None
            if func is not None and switch is not None and not switched:
                lab = _LABEL.match(line)
                case = _CASE.match(code)
                if not code or _ALIGN.match(line):
                    continue
                if lab and lab.group(1).startswith('.L') and not lab.group(2).strip() and switch[0] is None:
                    switch[0] = lab.group(1)
                    func.labels.add(lab.group(1))
                    continue
                if case and switch[0] is not None:
                    switch[1].append(case.group(1))
                    continue
                func.problem = func.problem or 'switches section inside its body'
                switch = None
            if func is not None:
                if switched:
                    if switch is None and current.startswith('.rodata') and not current.startswith('.rodata.str') \
                            and not func.problem:
                        switch = [None, [], current, i]
                        continue
                    if switch is not None and current == func.section and switch[0] and switch[1]:
                        func.switches.append((switch[0], switch[1], switch[2]))
                        switch = None
                        continue
                    func.problem = func.problem or 'switches section inside its body'
                    switch = None
                s = _SIZE.match(line)
                if s and s.group(1) == func.name:
                    func.end = i
                    func = None
                    switch = None
                    continue
                t = _TYPE.match(line)
                lab = _LABEL.match(line)
                if (t and t.group(2) in ('STT_FUNC', '@function') and t.group(1) != func.name) or \
                        (lab and not lab.group(1).startswith('.L') and types.get(lab.group(1)) == 'func'):
                    func.end = i - 1
                    func.problem = func.problem or 'no .size'
                    func = None
            g = _GLOBAL.match(line)
            if g:
                binds[g.group(2)] = 'weak' if g.group(1) == 'weak' else 'global'
            t = _TYPE.match(line)
            if t:
                types[t.group(1)] = 'func' if t.group(2) in ('STT_FUNC', '@function') else 'table'
            s = _SIZE.match(line)
            if s and s.group(2).strip().isdigit():
                sizes[s.group(1)] = int(s.group(2))
            a = _ALIGN.match(line)
            if a:
                align = int(a.group(1))
            lab = _LABEL.match(line)
            if lab and func is None and data is None and not lab.group(1).startswith('.L'):
                name = lab.group(1)
                if types.get(name) == 'func' and current.startswith('.text'):
                    func = self.blocks[name] = Block(name, 'func', i, current, max(align, 4))
                elif types.get(name) == 'table' and current.startswith('.rodata'):
                    data = self.blocks[name] = Block(name, 'table', i, current, max(align, 1))
                align = 4 if func is not None else 1
                continue
            if func is not None:
                if lab and lab.group(1).startswith('.L'):
                    func.labels.add(lab.group(1))
                x = _XFER.match(line)
                if x:
                    func.calls.append((i, x.group(2).lower(), x.group(3)))
                for h in _HALF.finditer(code):
                    func.refs.add(h.group(1))
                lg = _LONG.match(line)
                if lg:
                    func.refs.add(lg.group(1))
            elif data is not None:
                if code and not DATA.match(code) and not _LABEL.match(line):
                    if code.startswith('.') and not code.startswith('.L'):
                        # Another directive (.ident, .file, ...): the table ended on the line before.
                        data.end = i - 1
                        data = None
                        continue
                    data.problem = data.problem or 'holds something other than data'
                lg = _LONG.match(line)
                if lg:
                    data.refs.add(lg.group(1))
        if func is not None:
            func.end = len(lines) - 1
            func.problem = func.problem or 'no .size'
        if data is not None:
            data.end = len(lines) - 1
        for name, b in self.blocks.items():
            b.bind = binds.get(name, 'local')
            if b.kind == 'table':
                b.size = sizes.get(name)
                if b.size is None:
                    b.problem = b.problem or 'no size'
                if 'aMS' in self._flags(b) or b.section.startswith('.rodata.str'):
                    b.problem = b.problem or 'mergeable strings'
        for b in self.blocks.values():
            if b.kind == 'func' and b.end is not None:
                self._absolute(b)
        # A function's own .L labels used outside its body (a jump table elsewhere) keep the copy from being exact.
        for b in self.blocks.values():
            if b.kind != 'func' or b.problem:
                continue
            inside = range(b.start, b.end + 1)
            if b.labels:
                pattern = re.compile(r'(?<![\w.$])(' + '|'.join(re.escape(x) for x in b.labels) + r')(?![\w.$])')
                for j, line in enumerate(self.lines):
                    if j not in inside and pattern.search(line):
                        b.problem = 'a label of its body is used outside it'
                        break
            if b.problem is None and b.switches:
                # Its code labels are reached only through its own jump tables: no code label's address is formed
                # in the body (a computed goto), and every case names a code label of this function.
                tables = {t[0] for t in b.switches}
                code_labels = b.labels - tables
                if b.refs & code_labels:
                    b.problem = 'a code label of its body is addressed'
                if any(e not in code_labels for t in b.switches for e in t[1]):
                    b.problem = b.problem or 'a jump table names a label outside its body'
            if b.problem is None and b.end is not None:
                # The copy must not fall through into whatever follows it: its last instruction returns or jumps.
                last = [_code(self.lines[j]) for j in inside if _code(self.lines[j]) and not _code(self.lines[j]).startswith('.')
                        and not _LABEL.match(self.lines[j]) and not _NUMERIC_LABEL.match(_code(self.lines[j]))]
                if not last or not last[-1].lower().startswith(ENDS):
                    b.problem = 'does not end in a return or jump'

    def _absolute(self, b):
        """Calls through a P register in a function: absolute when both halves of the register were set to one
        symbol earlier in the body, in straight order, with no other write to the register in between; indirect
        otherwise."""
        for k in range(b.start, b.end + 1):
            ic = _ICALL.match(_code(self.lines[k]))
            if not ic:
                continue
            reg, halves, target = ic.group(2).upper(), {}, None
            write = re.compile(r'(?<![\w.])' + reg + r'(\.[HhLl])?\s*(=|\+=|-=)|(?<![\w.])' + reg + r'\s*(\+\+|--)|--\s*' + reg + r'\b', re.I)
            for j in range(k - 1, b.start, -1):
                code = _code(self.lines[j])
                if _LABEL.match(self.lines[j]) or _NUMERIC_LABEL.match(code):
                    break            # a branch target: the register may come from elsewhere
                hs = _HALFSET.match(code)
                if hs and hs.group(1).upper() == reg:
                    half = hs.group(2).upper()
                    if half in halves or (target is not None and hs.group(3) != target):
                        break
                    halves[half], target = j, hs.group(3)
                    if len(halves) == 2:
                        break
                    continue
                if write.search(code):
                    break
            kind = ic.group(1).lower()
            if len(halves) == 2 and not target.startswith('.L'):
                b.abscalls.append((k, kind + '.abs', target, tuple(sorted(halves.values()))))
            else:
                b.indirect.append((k, kind))

    def _flags(self, block):
        line = self.lines[block.start]
        for j in range(block.start, -1, -1):
            m = _SECTION.match(self.lines[j])
            if m:
                return m.group(3)
        return ''

    def loops(self, block):
        """Line ranges of the loops in a function: hardware loops (LSETUP start .. end label) and backward
        branches (a label .. a later jump to it)."""
        where = {}
        for j in range(block.start, block.end + 1):
            lab = _LABEL.match(self.lines[j])
            if lab:
                where[lab.group(1)] = j
        spans = []
        for j in range(block.start, block.end + 1):
            ls = _LSETUP.match(self.lines[j])
            if ls and ls.group(1) in where and ls.group(2) in where:
                spans.append((where[ls.group(1)], where[ls.group(2)] + 1))
            x = _XFER.match(self.lines[j])
            if x and x.group(3) in where and where[x.group(3)] <= j:
                spans.append((where[x.group(3)], j))
        return spans


# Parsed units by name and assembly text: a build parses the same units for each link it plans, and the parse is
# the same every time. Each use gets its own copy (Program fills in sizes and problems). Bounded: past the limit the
# oldest parse goes first.
_PARSED = {}
_PARSED_LIMIT = 4096
_PARSED_LOCK = threading.Lock()


def parsed_unit(obj, text):
    key = (obj, hashlib.sha256(text.encode('utf-8')).digest())
    with _PARSED_LOCK:
        unit = _PARSED.get(key)
    if unit is None:
        unit = Unit(obj, text)
        with _PARSED_LOCK:
            _PARSED[key] = unit
            while len(_PARSED) > _PARSED_LIMIT:
                del _PARSED[next(iter(_PARSED))]
    return copy.deepcopy(unit)


# ------------------------------------------------------------------------------------------------- the graph
class Program:
    """Every unit of a link as nodes: ('F'|'T', unit, name) for a GCC unit's function or table, ('O', object) for
    a hand-written or prebuilt object (copied whole)."""

    def __init__(self, objects, assembly_of, pinned=(), hooked=()):
        self.objects = objects
        self.units = {name: parsed_unit(name, Path(path).read_text(encoding='utf-8'))
                      for name, path in assembly_of.items() if name in objects}
        self.pinned, self.hooked = set(pinned), set(hooked)
        self.globals = {}
        for u in self.units.values():
            o = objects[u.obj]
            symsize = {s['name']: s['size'] for s in o.symbols if s['name'] and o.defined(s['section'])}
            for b in u.blocks.values():
                if b.kind == 'func':
                    b.size = symsize.get(b.name)
                    if b.size is None:
                        b.problem = b.problem or 'no symbol size'
                if b.bind in ('global', 'weak'):
                    self.globals.setdefault(b.name, []).append(('F' if b.kind == 'func' else 'T', u.obj, b.name))
        self.fixed = [name for name in objects if name not in self.units]
        for name in self.fixed:
            o = objects[name]
            for s in o.symbols:
                if s['name'] and s['bind'] in (1, 2) and o.defined(s['section']):
                    self.globals.setdefault(s['name'], []).append(('O', name, None))

    def resolve(self, unit, name):
        u = self.units.get(unit)
        if u is not None and name in u.blocks:
            b = u.blocks[name]
            return ('F' if b.kind == 'func' else 'T', unit, name)
        found = self.globals.get(name, [])
        if len(found) == 1:
            return found[0]
        # A weak (inline) function defined in several units: any copy is the same code.
        weak = [n for n in found if n[0] == 'F' and self.units[n[1]].blocks[n[2]].bind == 'weak']
        return weak[0] if weak and len(weak) == len(found) else None

    def block(self, node):
        return self.units[node[1]].blocks[node[2]]

    def size(self, node):
        if node[0] == 'O':
            o = self.objects[node[1]]
            return sum(-(-s['size'] // s['align']) * s['align'] for s in o.sections
                       if is_text(s) or is_table(s))
        b = self.block(node)
        return -(-b.size // b.align) * b.align + (b.align - 1 if b.kind == 'table' else 0)

    def problem(self, node):
        """Why the node cannot be copied, or None."""
        if node[0] == 'O':
            o = self.objects[node[1]]
            if node[1] in self.pinned:
                return 'patched after the link (pinned)'
            if any(s['flags'] & SHF_ALLOC and s['flags'] & SHF_WRITE and s['size'] for s in o.sections):
                return 'has writable data'
            if any(s['name'] in self.hooked for s in o.symbols if s['name'] and o.defined(s['section'])):
                return 'stock enters it by a relative branch (a hook)'
            return None
        b = self.block(node)
        if b.name in self.hooked:
            return 'stock enters it by a relative branch (a hook)'
        if node[1] in self.pinned:
            return 'patched after the link (pinned)'
        if b.kind == 'table' and (b.size or 0) > TABLE_LIMIT:
            return f'table over {TABLE_LIMIT} bytes'
        return b.problem

    def edges(self, node):
        """(calls, tables): nodes a node calls or jumps to (None for an unresolved symbol), and tables it
        addresses. For a fixed object: its relative calls' targets."""
        calls, tables = [], set()
        if node[0] == 'O':
            o = self.objects[node[1]]
            for _sec, _off, kind, symbol in o.relocs:
                s = o.symbols[symbol]
                if kind in CALLS and not o.defined(s['section']):
                    calls.append((None, 'call', s['name'], self.resolve(None, s['name'])))
            return calls, tables
        b = self.block(node)
        for line, instruction, target in b.calls:
            if target.startswith('.L'):
                continue
            calls.append((line, instruction, target, self.resolve(node[1], target)))
        for line, instruction, target, _halves in b.abscalls:
            calls.append((line, instruction, target, self.resolve(node[1], target)))
        for ref in b.refs:
            if ref.startswith('.L'):
                continue
            n = self.resolve(node[1], ref)
            if n is not None and n[0] == 'T':
                tables.add(n)
        return calls, tables


def entries(program, machines):
    """Owner -> its audio entry function nodes (the vtable slots stock calls every block), and the vtable's
    location ((unit, name), {slot offset: target name})."""
    found, where = {}, {}
    for m in machines:
        name, slots = audio_vtable(m)
        name = name.format(m.prefix)
        units = [u for u in program.units.values() if name in u.blocks]
        if len(units) != 1:
            continue
        u = units[0]
        b = u.blocks[name]
        offsets, offset = {}, 0
        for j in range(b.start + 1, (b.end or b.start) + 1):
            code = _code(u.lines[j])
            d = DATA.match(code)
            if not d:
                continue
            kind = d.group(1)
            if kind in WIDTH:
                lg = _LONG.match(u.lines[j])
                if WIDTH[kind] == 4 and lg:
                    offsets[offset] = (j, lg.group(1))
                offset += WIDTH[kind] * max(1, len(code.split(',')))
            elif kind in ('zero', 'skip', 'space'):
                offset += int(code.split()[1].rstrip(';').split(',')[0], 0)
            else:
                offset = None
                break
        if offset is None:
            continue
        nodes = set()
        for slot in slots:
            if slot in offsets:
                n = program.resolve(u.obj, offsets[slot][1])
                if n is not None and n[0] == 'F':
                    nodes.add(n)
        found[m.id] = nodes
        where[m.id] = (u.obj, {slot: offsets[slot] for slot in slots if slot in offsets})
    return found, where


def hot_set(program, roots):
    """The nodes reached from roots by calls (and the tables they address), and the calls that leave the set
    unresolved or to a node that cannot be copied: [(node, line, instruction, target)]. A compiler arithmetic helper
    (runtime.PREFIX) that calls out itself, as a file's 64-bit division calls the base's 32-bit one, can have no
    veneer: it stays in DDR, and its callers reach it as any other routine there."""
    stay = set()
    while True:
        seen, out = _reached(program, roots, stay)
        stranded = {n for n, _line, _instruction, _target in out if n[0] == 'O' and runtime.PREFIX in n[1]}
        if not stranded:
            return seen, out
        stay |= stranded


def _reached(program, roots, stay):
    """hot_set, without the nodes in `stay`."""
    seen, todo, out = set(), list(roots), []
    while todo:
        n = todo.pop()
        if n in seen:
            continue
        seen.add(n)
        calls, tables = program.edges(n)
        for line, instruction, target, to in calls:
            if to is None or to in stay or program.problem(to) is not None:
                out.append((n, line, instruction, target))
            else:
                todo.append(to)
        for t in tables:
            if program.problem(t) is None:
                seen.add(t)
    return seen, out


ABSOLUTE = ('call.abs', 'jump.abs')


def loop_calls_out(program, out):
    """The calls out of a hot set made inside a loop of their function: [(function, target)]. Each goes through a
    veneer (three instructions, 3 cycles on the BF707 Functional-Sim, more per call than from DDR) to a callee that
    runs from DDR (docs/cpu-capabilities.md#l2_loader)."""
    found = []
    for n, line, _instruction, target in out:
        if n[0] == 'F' and any(lo <= line <= hi for lo, hi in program.units[n[1]].loops(program.block(n))):
            found.append((n[2], target))
    return sorted(set(found))


def judge(program, owner, nodes, out):
    """Why an owner's hot set cannot be copied (None if it can): a node that cannot be copied is never in `nodes`
    (hot_set leaves it as an outgoing call); a fixed object's call out has no veneer; a short or conditional jump out
    cannot reach one. A call or long jump out of a compiled function is a long call through a veneer (P2 is free at a
    call and at a tail jump), inside a loop too: the callee runs from DDR, as without the capability, and the rest of
    the machine from the copy (loop_calls_out lists those for the report)."""
    for n, line, instruction, target in out:
        if n[0] == 'O':
            return f'{n[1]} calls {target} outside the copy (no veneer in a fixed object)'
        if instruction not in ('call', 'jump.l') + ABSOLUTE:
            return f'{n[2]} reaches {target} by a short or conditional jump'
    for n in nodes:
        if n[0] == 'F':
            # A short or conditional jump to another function is only exact when both are copied.
            for line, instruction, target, to in program.edges(n)[0]:
                if instruction not in ('call', 'jump.l') + ABSOLUTE and to is not None and to not in nodes:
                    return f'{n[2]} jumps short to {target}'
    return None


