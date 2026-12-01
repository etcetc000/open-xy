"""The l2_loader capability (experimental, docs/cpu-capabilities.md#l2_loader): at run time, a machine's audio code
and its small constant tables are copied into on-chip L2 while a track or a send selects the machine, and moved out
again when the space is needed. Nothing is placed at build time and nothing of the module moves.

The arena. Stock keeps a 65,552-byte debug-log ring in on-chip L2 (RING). The capability moves it to the top of the
SDK's DDR reservation (RING_HOME: eight fixed-byte edits, each `Rn = imm32` of the ring's start, RING_SITES), which
stock's own zero fill covers, and the loader uses the freed range [ARENA_START, ARENA_END) as its arena. A build with
the capability needs its module to end below RING_HOME (native.check_l2_ring).

What a blob is. The machine's hot set (tooling/l2_hot.py: the functions its audio slots reach by calls, refused by
the same rule, l2_hot.judge): the machine's own linked DDR code, NOT copied at build time. Its records list the DDR
ranges holding those functions (adjacent ones merged into one segment), where each segment goes in the blob, and
halfword patches the loader writes after copying:

- a relative call or long jump (R_BFIN_PCREL24*) from one segment to another: its displacement for the blob's
  layout (inside one segment nothing changes);
- a relative call or long jump out of the blob: its displacement to a veneer the patches write at the blob's end
  (`P2.H = target; P2.L = target; JUMP (P2)`; P2 is free at a call and at a tail jump);
- nothing else in the code: data words and calls through a register keep naming the DDR originals (the same code).

Constant tables. A table of the hot set (at most l2_hot.TABLE_LIMIT bytes) is copied after the code when it holds no
pointer (no relocation inside it), every reference the copied code makes to it is a LUIMM16/HUIMM16 immediate
(`P.L = lo; P.H = hi`, and the like), and tooling/l2_escape.py PROVES, on the linked module's disassembly, that the
address each pair loads stays in registers of its function and is only used to read: those halves are rewritten at
load time to the copy's address (Address records: the loader adds the blob's arena address). Any other reference, or
any pair not proven, keeps the table in DDR, as does a table only code outside the blob reads: those read the DDR
original, the same bytes.

Every other patch is independent of where the blob lands, so the loader copies, patches, fixes the table addresses,
flushes and only then re-points the vtable's audio words. The records also give each entry word's address, its DDR
original and the blob offset of the function it names, the machine's number (`<prefix>_engine_id`, or
`<prefix>_fx_id` for an effect) and its slot class (instrument engine or send effect).

The records are computed from the linked module (its map and bytes) and linked LAST, as the module's last
initialised data (RECORDS_SECTION in the last object of the link), so nothing of code or constant data moves when
they grow: native.compile_collection links once with an empty table, computes the records, links again, and checks
that the second link's code and constant data sit where the first link put them and that the records computed again
from the second link are the same.
"""
import re
import struct

from . import l2_escape, l2_hot
from .formats import ldr, mapped_offset, require

SERVICE = 'l2_loader'
TABLE = 'sdk_l2_table'
RECORDS = 'l2_loader_records'          # the generated unit (sdk/l2_loader_records.s, .o)
RECORDS_OBJECT = 'sdk/' + RECORDS + '.o'
RECORDS_SECTION = '.data.l2_loader'
ALIGN = 32                             # a segment keeps its DDR address modulo one cache line
MERGE_GAP = 64                         # DDR segments closer than this are one segment (the gap is copied too)
VENEER = (0xe14a, None, 0xe10a, None, 0x0052)   # P2.H = hi; P2.L = lo; JUMP (P2)
VENEER_BYTES = 10
INSTRUMENT, SEND = 0, 1
SERVED_KINDS = {'synth': INSTRUMENT, 'drum': INSTRUMENT, 'sample': INSTRUMENT, 'effect': SEND}

# Stock's debug-log ring (OS 1.2.1): one object in on-chip L2, a FILE* (+0), a 64 KiB text ring indexed & 0xffff (+4)
# and three words (+0x10004..+0x1000c). Its initialiser (8c0cd794), writer (8c0cd7fa) and "close log file"
# (8c0cd7b0) take it as an argument; every instruction that names it loads its start whole, `R0 = imm32` or
# `R1 = imm32` (Blackfin+ 64-bit form: da00/da01, the high and the low half, tail 0), at the eight RING_SITES. Its
# neighbours (two 4-entry arrays at 08024c8c/08024c9c, a 256 x 16-byte queue ending at 08024c80, the object at
# 08034d04) stay out of the arena, which keeps a guard each side. tests/test_l2_loader.py pins the sites and their
# bytes and, with a stock image, scans it for every other immediate naming the ring.
RING = (0x08024cf4, 0x08034d04)
RING_BYTES = RING[1] - RING[0]
# The ring's new home: the top of the module reservation, below stock's relocated tables (0x8d4cc380), keeping the
# ring's address modulo 32. Stock's zero fill of its application heap covers the whole reservation, so the ring is
# zero before any code runs, as it was in L2.
RING_HOME = 0x8d4bc354
RING_SITES = (0x8c0ba0e8, 0x8c0ba1b8, 0x8c0ba90c, 0x8c0ba992, 0x8c0ba9a6, 0x8c0cdc1a, 0x8c0cdc40, 0x8d5aed16)
# The arena: 4 KiB aligned above the ring's start, 256-byte aligned below its end (guards of 0x30c and 0x104 bytes).
ARENA_START, ARENA_END = 0x08025000, 0x08034c00
ARENA = ((ARENA_START, ARENA_END),)
# Stock's CPLB tables as the image installs them (cplb_init, 0x11a0b714): (start, data word) pairs to 0xffffffff.
DCPLB_TABLE, ICPLB_TABLE = 0x840af2f0, 0x840af370
PAGE = {0: 1 << 10, 1: 4 << 10, 2: 16 << 10, 3: 64 << 10, 4: 256 << 10, 5: 1 << 20, 6: 4 << 20, 7: 16 << 20, 8: 64 << 20,
        9: 256 << 20, 10: 1 << 30}

_MAP_ENTRY = re.compile(r'^ (\S+)?\s+0x([0-9a-f]+)\s+0x([0-9a-f]+)\s+(\S.*?)\s*$')
_MAP_NAME = re.compile(r'^ (\S+)\s*$')


# ---------------------------------------------------------------------------------------------------- the ring
def ring_instruction(register, address):
    """`R<register> = imm32` (Blackfin+ 64-bit form) loading `address`."""
    return struct.pack('<4H', 0xda00 | register, address >> 16, address & 0xffff, 0)


def ring_edits(stock_bytes_at):
    """The eight fixed-byte edits that move the ring (for the profile): `stock_bytes_at(address, length)` reads stock."""
    out = []
    for site in RING_SITES:
        before = stock_bytes_at(site, 8)
        opcode, high, low, tail = struct.unpack('<4H', before)
        require(opcode & 0xfffe == 0xda00 and tail == 0 and (high << 16 | low) == RING[0],
                f'{site:#x}: not R0/R1 = the ring\'s start')
        out.append((site, before, ring_instruction(opcode & 1, RING_HOME)))
    return out


def check_profile(profile):
    """The capability's edits in the firmware profile: the eight ring sites, each changing only its immediate from
    the ring's start to RING_HOME, then its two hooks; and the reservation holds the ring's home."""
    edits = [p for p in profile['patches'] if p.get('service') == SERVICE]
    moves = [p for p in edits if p['kind'] == 'limit']
    require([int(p['address'], 16) for p in moves] == list(RING_SITES), 'Unexpected l2_loader ring sites')
    for p in moves:
        before, after = bytes.fromhex(p['before']), bytes.fromhex(p['after'])
        opcode, high, low, tail = struct.unpack('<4H', before)
        require(p['length'] == 8 and p.get('build') is True and opcode & 0xfffe == 0xda00 and tail == 0 and
                (high << 16 | low) == RING[0] and after == ring_instruction(opcode & 1, RING_HOME),
                'An l2_loader ring edit changes more than the ring\'s address')
    hooks = sorted((p['address'], p['symbol']) for p in edits if p['kind'] == 'hook')
    require(hooks == [('0x8d50e740', 'sdk_l2_change_hook'), ('0x8d57c9ea', 'sdk_l2_note_hook')] and
            len(edits) == len(moves) + 2, 'Unexpected l2_loader hooks')
    top = profile['module_base'] + profile['reserved_bytes'] - profile['table_bytes']
    require(profile['module_base'] < RING_HOME and RING_HOME + RING_BYTES <= top and
            RING_HOME % 32 == RING[0] % 32, 'The ring\'s home is not inside the module reservation')


def ring_limit():
    """The highest address a module may reach in a build with the capability (its .bss included)."""
    return RING_HOME


def scan(image, ranges):
    """Every constant in the loaded image naming an address in one of the ranges: aligned data words (W), the
    high/low halfword pairs of 64-bit forms (Q) and .H/.L halves of one register within 8 bytes (S).
    Returns [(kind, address, value)]."""
    hits = []
    inside = lambda v: any(lo <= v < hi for lo, hi in ranges)
    for b in ldr(image):
        if b['fill'] or not b['count']:
            continue
        data, base = image[b['offset'] + 16:b['offset'] + 16 + b['count']], b['target']
        for i in range(0, len(data) - 3, 2):
            lo16, hi16 = struct.unpack_from('<HH', data, i)
            if (base + i) % 4 == 0 and inside(lo16 | hi16 << 16):
                hits.append(('W', base + i, lo16 | hi16 << 16))
            if inside(lo16 << 16 | hi16):
                hits.append(('Q', base + i, lo16 << 16 | hi16))
        for i in range(0, len(data) - 7, 2):
            h0, v0, h1, v1 = struct.unpack_from('<4H', data, i)
            for (a, va), (b2, vb) in (((h0, v0), (h1, v1)), ((h1, v1), (h0, v0))):
                if a & 0xffe0 == 0xe140 and b2 & 0xffe0 == 0xe100 and a & 0x1f == b2 & 0x1f and inside(va << 16 | vb):
                    hits.append(('S', base + i, va << 16 | vb))
    return hits


def page_table(image, blocks, at):
    """Stock's CPLB table at `at`: [(start, size, data word)]."""
    out = []
    while True:
        offset = mapped_offset(blocks, at, 8)
        start, word = struct.unpack_from('<II', image, offset)
        if start == 0xffffffff:
            return out
        require(len(out) < 16, 'CPLB table without its end marker')
        out.append((start, PAGE[(word >> 16) & 15], word))
        at += 8


def check_pages(stock):
    """The arena as stock's tables map it: every byte in a valid instruction page cacheable in L1, and in a valid
    data page cacheable in L1 (write-back or write-through) that may be read. Returns the pages used. So the loader's
    flush (data lines written back and invalidated, instruction lines invalidated) is what makes a copy visible."""
    blocks = ldr(stock)
    pages = {}
    for name, at in (('data', DCPLB_TABLE), ('instruction', ICPLB_TABLE)):
        entries = page_table(stock, blocks, at)
        used = []
        line = ARENA_START
        while line < ARENA_END:
            hit = [e for e in entries if e[0] <= line < e[0] + e[1]]
            require(len(hit) == 1, f'{name} page table: {len(hit)} pages cover {line:#x}')
            start, size, word = hit[0]
            cprops = (word >> 12) & 7
            if name == 'data':
                require(word & 1 and word & 4 and cprops in (1, 3, 5, 7),
                        f'L2 at {line:#x} is not a valid, readable, L1-cacheable data page ({word:#x})')
            else:
                require(word & 1 and word & 4 and cprops & 1,
                        f'L2 at {line:#x} is not a valid, readable, L1-cacheable instruction page ({word:#x})')
            used.append(dict(start=f'{start:#x}', bytes=size, word=f'{word:#010x}'))
            line = start + size
        pages[name] = used
    return pages


# ---------------------------------------------------------------------------------------------- the link's view
def number_symbol(machine):
    return f"{machine.prefix}_{'fx' if machine.kind == 'effect' else 'engine'}_id"


def input_sections(map_text):
    """{(object, input section name): (address, size)} from a GNU ld map (module.map)."""
    out, pending = {}, None
    for line in map_text.splitlines():
        if line.startswith(' *') or line.startswith('*'):
            pending = None
            continue
        named = _MAP_NAME.match(line)
        if named:
            pending = named.group(1)
            continue
        entry = _MAP_ENTRY.match(line)
        if entry:
            name = entry.group(1) or pending
            pending = None
            if name and not name.startswith('*') and int(entry.group(3), 16):
                key = (entry.group(4).replace('\\', '/'), name)
                # A name the map lists twice for one object (.group, a discarded copy) is unusable: None.
                out[key] = None if key in out else (int(entry.group(2), 16), int(entry.group(3), 16))
            continue
        pending = None
    return out


class Image:
    """The linked module's allocated bytes by address (module.elf)."""

    def __init__(self, sections):
        self.parts = [(s['address'], bytes(s['data'])) for s in sections.values()
                      if s['flags'] & l2_hot.SHF_ALLOC and s['type'] == 1 and s['size']]

    def read(self, address, size):
        for at, data in self.parts:
            if at <= address and address + size <= at + len(data):
                return data[address - at:address - at + size]
        raise ValueError(f'No linked bytes at {address:#x}')

    def half(self, address):
        return struct.unpack('<H', self.read(address, 2))[0]

    def word(self, address):
        return struct.unpack('<I', self.read(address, 4))[0]


def tables_of(program, nodes, sections_at):
    """The hot set's constant tables that hold no pointer: [(address, size, object, name)]."""
    out = []
    for node in sorted(nodes):
        if node[0] != 'T':
            continue
        o = program.objects[node[1]]
        b = program.block(node)
        found = [s for s in o.symbols if s['name'] == b.name and o.defined(s['section'])]
        if len(found) != 1 or not b.size:
            continue
        i, value = found[0]['section'], found[0]['value']
        if not l2_hot.is_table(o.sections[i]):
            continue
        at = sections_at.get((node[1], o.sections[i]['name']))
        if at is None or value + b.size > at[1]:
            continue
        if any(sec == i and value <= off < value + b.size for sec, off, _k, _s, _a in o.relocs_full):
            continue          # it holds an address: it stays in DDR
        out.append((at[0] + value, b.size, node[1], b.name))
    return out


def segments_of(program, nodes, sections_at):
    """The input sections holding a hot set's code: [(address, size, object, section index)], or a reason."""
    out = []
    for node in sorted(nodes):
        if node[0] == 'T':
            continue          # tables: tables_of
        o = program.objects[node[1]]
        if node[0] == 'O':
            indices = [i for i, s in enumerate(o.sections) if l2_hot.is_text(s) and s['size']]
        else:
            name = program.block(node).name
            indices = sorted({s['section'] for s in o.symbols if s['name'] == name and o.defined(s['section'])})
            if len(indices) != 1 or not l2_hot.is_text(o.sections[indices[0]]):
                return None, f'{name}: not one code section'
        for i in indices:
            key = (node[1], o.sections[i]['name'])
            if sections_at.get(key) is None:
                return None, f'{key[0]} {key[1]}: not in the link map, or listed twice'
            address, size = sections_at[key]
            require(size == o.sections[i]['size'], 'Map and object disagree: ' + ' '.join(key))
            out.append((address, size, node[1], i))
    return sorted(set(out)), None


def layout(segments):
    """Merge DDR-adjacent segments and give each merged segment its blob offset (keeping its address modulo ALIGN).
    Returns [(DDR start, DDR end, blob offset)] and the code bytes."""
    merged = []
    for address, size, _o, _i in segments:
        if merged and address - merged[-1][1] <= MERGE_GAP:
            merged[-1][1] = max(merged[-1][1], address + size)
        else:
            merged.append([address, address + size])
    out, offset = [], 0
    for start, end in merged:
        offset = -(-offset // ALIGN) * ALIGN + start % ALIGN
        out.append((start, end, offset))
        offset += end - start
    return out, offset


def blob_offset(runs, address):
    for start, end, offset in runs:
        if start <= address < end:
            return offset + address - start
    return None


def pcrel24(half0, displacement):
    """A CALL / JUMP.L instruction's two halfwords with a new displacement (bytes, even)."""
    span = (displacement >> 1) & 0xffffff
    return (half0 & 0xff00) | span >> 16, span & 0xffff


def place_tables(tables, candidates, offset, capacity):
    """Offsets for the copied tables after `offset`, each keeping its DDR address modulo one cache line:
    [(index, offset)], and the set of candidates left in DDR. All of them in address order when the blob (rounded to
    a cache line) then fits `capacity`, the arena (or capacity is None); otherwise smallest first, each only while it
    still fits, so a machine whose code fits is never left out because of its tables."""
    def lay(order):
        at, out, left = offset, [], set()
        for k in order:
            start, size = tables[k][0], tables[k][1]
            here = -(-at // ALIGN) * ALIGN + start % ALIGN
            if capacity is not None and -(-(here + size) // ALIGN) * ALIGN > capacity:
                left.add(k)
                continue
            out.append((k, here))
            at = here + size
        return out, left
    placed, left = lay(list(candidates))
    if not left:
        return placed, left
    return lay(sorted(candidates, key=lambda k: (tables[k][1], k)))


def blob(program, machine, nodes, sections_at, image, final_symbols, where, capacity=None, code=None):
    """One machine's blob record, or (None, reason). `capacity`: the arena's bytes; tables are copied only while the
    blob still fits it (smallest first), so a machine whose code fits never loses its blob to its tables. `code`:
    the linked module's disassembly (l2_escape.Code); without it no table is copied."""
    segments, reason = segments_of(program, nodes, sections_at)
    if reason:
        return None, reason
    if not segments:
        return None, 'no code'
    runs, code_bytes = layout(segments)
    # Every input section a merged segment covers, the gaps' too (another function's code copied with it, never
    # entered from the copy): its relative branches are patched as well, so every copied byte stays exact.
    covered = set(segments)
    for (obj, name), at in sections_at.items():
        if at is None or not any(start < at[0] + at[1] and at[0] < end for start, end, _off in runs):
            continue
        o = program.objects.get(obj)
        index = [i for i, s in enumerate(o.sections) if s['name'] == name] if o else []
        if len(index) != 1:
            return None, f'{obj} {name}: copied with the blob but not one known section'
        if not any(start <= at[0] and at[0] + at[1] <= end for start, end, _off in runs):
            return None, f'{obj} {name}: straddles a segment edge'
        covered.add((at[0], at[1], obj, index[0]))
    tables = tables_of(program, nodes, sections_at)

    def table_of(target):
        return next((k for k, (a, n, _o, _name) in enumerate(tables) if a <= target < a + n), None)
    refs = {k: [] for k in range(len(tables))}     # table -> [(site, high, target)]
    kept = set()                                   # tables referenced otherwise: they stay in DDR
    patches, veneers = [], set()
    for address, _size, obj, i in sorted(covered):
        o = program.objects[obj]
        for sec, off, kind, symbol, addend in o.relocs_full:
            if sec != i:
                continue
            s = o.symbols[symbol]
            if o.defined(s['section']):
                at = sections_at.get((obj, o.sections[s['section']]['name']))
                if at is None:
                    return None, f'{obj}: relocation into an unlinked section {o.sections[s["section"]]["name"]}'
                target = at[0] + s['value'] + addend
            else:
                if s['name'] not in final_symbols:
                    return None, f'{obj}: {s["name"]} is not in the linked module'
                target = final_symbols[s['name']]['value'] + addend
            site = address + off
            k = table_of(target)
            if k is not None:
                if kind in (6, 7) and image.half(site) == (target >> 16 if kind == 7 else target & 0xffff):
                    refs[k].append((site, kind == 7, target))
                else:
                    kept.add(k)
                continue
            if kind in l2_hot.SHORT:
                if not (address <= target < address + o.sections[i]['size']):
                    return None, f'{obj}: a short relative branch leaves its section'
                continue
            if kind not in l2_hot.CALLS:
                continue      # absolute: keeps naming DDR
            instruction = site - 2
            h0, h1 = image.half(instruction), image.half(instruction + 2)
            require(h0 & 0xfe00 == 0xe200, f'{obj}: no CALL/JUMP.L at {instruction:#x}')
            span = (h0 & 0xff) << 16 | h1
            span -= (span & 0x800000) << 1
            require(instruction + 2 * span == target, f'{obj}: relocation and linked bytes disagree at {instruction:#x}')
            here, there = blob_offset(runs, instruction), blob_offset(runs, target)
            if there is None:
                veneers.add(target)
                patches.append((here, h0, ('veneer', target)))
            elif there - here != target - instruction:
                patches.append((here, h0, there - here))
    veneer_start = -(-code_bytes // 4) * 4
    veneer_at = {t: veneer_start + VENEER_BYTES * n for n, t in enumerate(sorted(veneers))}
    # A table is copied only when every address pair naming it is PROVEN to leave its loaded address a load base
    # inside its function (tooling/l2_escape.py, on the linked module's disassembly `code`); without the
    # disassembly, or with any pair not proven, it stays in DDR, with the first reason found.
    escaped = {}
    for k in range(len(tables)):
        if k in kept or not refs[k]:
            continue
        for site, _high, _target in sorted(refs[k]):
            why = 'no disassembly to prove it' if code is None else l2_escape.escapes(code, site)
            if why:
                escaped[k] = f'its address may escape the copied code ({site - 2:#x}: {why})'
                kept.add(k)
                break
    # The copied tables after the veneers (place_tables).
    placed, full = place_tables(tables, [k for k in range(len(tables)) if k not in kept and refs[k]],
                                veneer_start + VENEER_BYTES * len(veneers), capacity)
    end = max([veneer_start + VENEER_BYTES * len(veneers)] + [at + tables[k][1] for k, at in placed])
    copied, addresses = [], []
    for k, offset in placed:
        start, size, obj, name = tables[k]
        copied.append((start, size, offset, obj, name))
        for site, high, target in refs[k]:
            addresses.append((blob_offset(runs, site), int(high), offset + target - start))
    halves = []
    for here, h0, what in patches:
        displacement = veneer_at[what[1]] - here if isinstance(what, tuple) else what
        a, b = pcrel24(h0, displacement)
        halves += [(here, a), (here + 2, b)]
    for target, at in veneer_at.items():
        for n, h in enumerate(VENEER):
            halves.append((at + 2 * n, h if h is not None else (target >> 16 if n == 1 else target & 0xffff)))
    total = -(-end // ALIGN) * ALIGN
    require(len({h[0] for h in halves} | {a[0] for a in addresses}) == len(halves) + len(addresses),
            'Overlapping patches')
    # The entry words: the vtable's audio slots, each naming a function of the blob.
    obj, slots = where
    o = program.objects[obj]
    vtable = l2_hot.audio_vtable(machine.kind)[0].format(machine.prefix)
    found = [s for s in o.symbols if s['name'] == vtable and o.defined(s['section'])]
    if len(found) != 1:
        return None, f'{vtable}: not one definition'
    at = sections_at.get((obj, o.sections[found[0]['section']]['name']))
    if at is None:
        return None, f'{vtable}: its section is not in the link map, or listed twice'
    table_at = at[0] + found[0]['value']
    entries = []
    for slot in sorted(slots):
        word = table_at + slot
        original = image.word(word)
        offset = blob_offset(runs, original)
        if offset is None:
            return None, f'{vtable}+{slot:#x} names {original:#x}, outside the blob'
        entries.append((word, original, offset))
    if not entries:
        return None, 'no audio entry'
    number = final_symbols.get(number_symbol(machine))
    if number is None:
        return None, number_symbol(machine) + ' is not in the linked module'
    relative = sum(1 for p in patches if not isinstance(p[2], tuple))
    record = dict(owner=machine.id, number=number['value'], cls=SERVED_KINDS[machine.kind], bytes=total,
                  code_bytes=code_bytes, segments=[(s, e - s, off) for s, e, off in runs] +
                  [(s, n, off) for s, n, off, _o, _name in copied], entries=entries,
                  patches=sorted(halves), addresses=sorted(addresses), veneers=len(veneers), relative_patches=relative,
                  tables=[dict(name=name, object=obj, address=s, bytes=n, offset=off) for s, n, off, obj, name in copied],
                  tables_kept=[dict(name=tables[k][3], object=tables[k][2], bytes=tables[k][1],
                                    reason=escaped[k] if k in escaped
                                    else 'referenced other than by an address pair' if k in kept
                                    else 'the blob would not fit the arena' if k in full
                                    else 'not referenced by the copied code')
                               for k in range(len(tables)) if k in kept or k in full or not refs[k]])
    return record, None


def plan(program, machines, sections_at, image, final_symbols, code=None):
    """Every served machine's blob, or why it has none: (blobs, left). The loader serves them smallest first when
    the arena is short (each record's saving and rank are 0: no machine declares what its blob saves)."""
    roots, where = l2_hot.entries(program, machines)
    capacity = ARENA_END - ARENA_START
    blobs, left = [], []
    for m in machines:
        if m.kind not in SERVED_KINDS:
            continue
        nodes = roots.get(m.id)
        if not nodes:
            left.append(dict(owner=m.id, reason='no audio entry found'))
            continue
        hot, out = l2_hot.hot_set(program, nodes)
        reason = l2_hot.judge(program, m.id, hot, out)
        record = None
        if reason is None:
            record, reason = blob(program, m, hot, sections_at, image, final_symbols, where[m.id], capacity, code)
        if record is not None and record['bytes'] > capacity:
            reason = f"{record['bytes']} bytes: larger than the arena ({capacity})"
        if reason is not None:
            left.append(dict(owner=m.id, reason=reason))
            continue
        record.update(saving=0, rank=0, info=0)
        blobs.append(record)
    numbers = [(b['cls'], b['number']) for b in blobs]
    require(len(set(numbers)) == len(numbers), 'Two blobs for one machine number')
    return blobs, left


def records_bytes(blobs):
    head = 4 + 8 * len(ARENA) + 4 * len(blobs)
    return head + sum(56 + 8 * len(b['segments']) + 12 * len(b['entries']) + 4 * len(b['patches']) +
                      8 * len(b['addresses']) for b in blobs)


def records_text(blobs):
    """The records unit: the table the loader reads (l2_loader.hpp Table, Blob, Segment, Entry, Patch, Address)."""
    nl = chr(10)
    lines = [f"/* Generated by tooling/l2_loader.py: the l2_loader capability's records ({len(blobs)} blobs). */",
             f'.section {RECORDS_SECTION},"aw",@progbits', '.align 4', f'.global {TABLE}', f'.type {TABLE}, STT_OBJECT',
             f'{TABLE}:', f'    .long {len(blobs)}']
    for origin, end in ARENA:
        lines.append(f'    .long {origin:#x}, {end - origin}')
    lines += [f'    .long .Lblob{k}' for k in range(len(blobs))]
    for k, b in enumerate(blobs):
        lines += [f'.Lblob{k}:    /* {b["owner"]} */',
                  f'    .long {b["number"]}, {b["cls"]}, {b["bytes"]}, {len(b["segments"])}, .Lseg{k}, '
                  f'{len(b["entries"])}, .Lent{k}, {len(b["patches"])}, .Lpat{k}, {len(b["addresses"])}, .Ladr{k}, '
                  f'{b.get("saving", 0)}, {b.get("rank", 0)}, {b.get("info", 0)}']
        lines.append(f'.Lseg{k}:')
        require(all(0 <= n <= 0xffff and 0 <= off <= 0xffff for _s, n, off in b['segments']),
                f"{b['owner']}: a segment's length or offset does not fit 16 bits (l2_loader.hpp Segment)")
        lines += [f'    .long {s:#x}{nl}    .short {n}, {off}' for s, n, off in b['segments']]
        lines.append(f'.Lent{k}:')
        lines += [f'    .long {w:#x}, {o:#x}, {off}' for w, o, off in b['entries']]
        lines.append(f'.Lpat{k}:')
        lines += [f'    .short {off}, {value:#x}' for off, value in b['patches']]
        lines += ['.align 4', f'.Ladr{k}:']
        for off, high, target in b['addresses']:
            lines += [f'    .short {off}, {high}', f'    .long {target}']
    lines.append(f'.size {TABLE}, .-{TABLE}')
    return nl.join(lines) + nl


def apply(segments_bytes, blob_record, at=0):
    """What the loader writes into the arena for a blob (the host model of l2_loader.hpp's load): the segments'
    linked bytes at their offsets, then the patches, then the table addresses for arena address `at`.
    `segments_bytes`: [bytes] per segment."""
    out = bytearray(blob_record['bytes'])
    for (_start, size, offset), data in zip(blob_record['segments'], segments_bytes):
        require(len(data) == size, 'Segment size')
        out[offset:offset + size] = data
    for offset, value in blob_record['patches']:
        struct.pack_into('<H', out, offset, value)
    for offset, high, target in blob_record.get('addresses', ()):
        v = at + target
        struct.pack_into('<H', out, offset, v >> 16 if high else v & 0xffff)
    return bytes(out)


def report(blobs, left, records_size, address):
    return dict(format='opxy-l2-loader/1', arena=[[f'{a:#x}', f'{b:#x}'] for a, b in ARENA],
                ring_home=f'{RING_HOME:#x}', records_address=f'{address:#x}', records_bytes=records_size,
                blobs=[dict(owner=b['owner'], number=b['number'], cls=b['cls'], bytes=b['bytes'],
                            code_bytes=b['code_bytes'], segments=len(b['segments']), entries=len(b['entries']),
                            relative_patches=b['relative_patches'], veneers=b['veneers'],
                            addresses=len(b['addresses']), tables=b['tables'], tables_kept=b['tables_kept'],
                            tables_copied_bytes=sum(t['bytes'] for t in b['tables']),
                            tables_kept_bytes=sum(t['bytes'] for t in b['tables_kept']))
                       for b in blobs],
                left=left)
