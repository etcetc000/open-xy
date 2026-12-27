"""The l2_loader capability (experimental, docs/cpu-capabilities.md#l2_loader): at run time, a machine's audio code
and its small constant tables are copied into on-chip L2 while a track or a send selects the machine, and moved out
again when the space is needed. Nothing is placed at build time and nothing of the module moves.

The arena. Stock keeps a 65,552-byte debug-log ring in on-chip L2 (RING). The capability moves it to the top of the
SDK's DDR reservation (RING_HOME: eight fixed-byte edits, each `Rn = imm32` of the ring's start, RING_SITES), which
stock's own zero fill covers, and the loader uses the freed range [ARENA_START, ARENA_END) as its arena. A build with
the capability needs its module to end below RING_HOME (native.check_module).

What a blob is. The machine's hot set (tooling/l2_hot.py: the functions its audio slots reach by calls, refused by
the same rule, l2_hot.judge): the machine's own linked DDR code, NOT copied at build time. Its records list the DDR
ranges holding those functions (adjacent ones merged into one segment), where each segment goes in the blob, and
halfword patches the loader writes after copying:

- a relative call or long jump (R_BFIN_PCREL24*) from one segment to another: its displacement for the blob's
  layout (inside one segment nothing changes);
- a relative call or long jump out of the blob: its displacement to a veneer the patches write at the blob's end
  (`P2.H = target; P2.L = target; JUMP (P2)`; P2 is free at a call and at a tail jump);
- in a machine file, a long call through a register proven to hold only a call target in the blob
  (_package_calls). Other calls through registers and data words keep naming their DDR originals.

Constant tables. A table of the hot set (at most l2_hot.TABLE_LIMIT bytes) is copied after the code when it holds no
pointer (no relocation inside it), every reference the copied code makes to it is a LUIMM16/HUIMM16 immediate
(`P.L = lo; P.H = hi`, and the like), and tooling/l2_escape.py PROVES, on the linked module's disassembly, that the
address each pair loads stays in registers of its function and is only used to read: those halves are rewritten at
load time to the copy's address (Address records: the loader adds the blob's arena address). Any other reference, or
any pair not proven, keeps the table in DDR, as does a table only code outside the blob reads: those read the DDR
original, the same bytes. A switch's jump table (switch_tables) is the one table with pointers: its words name its
function's cases, and copied, each word naming copied code gets two Address records (low and high half) for the copy.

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
INSTRUMENT, SEND, SHARED = 0, 1, 2
SERVED_KINDS = {'synth': INSTRUMENT, 'drum': INSTRUMENT, 'sample': INSTRUMENT, 'effect': SEND, 'pool': SHARED}
# The loaded synths' shared voice pool (LoadFile.hpp sdk_loaded_vtables): one blob of class SHARED, number
# sdk_loaded_engine_id, which the loader wants while a slot selects a split synth with an L2 blob
# (L2Loader.hpp kShared), so one copy serves every loaded synth.
POOL = type('Pool', (), dict(id='loaded-pool', kind='pool', prefix='sdk_loaded', loadable=False))()


def served(machines, loaded):
    """The machines the loader plans for: these, and the shared pool of a build that can load synths from their
    files (`loaded`), whether or not it names one: a loader base serves the synths installed later."""
    return list(machines) + ([POOL] if loaded else [])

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
# The l2_wide capability (a switch beside l2_loader): L2 above stock's 256 KB. Stock's page tables map none of it and
# have room for no more entries, so its four edits merge each table's two 256 KB boot-ROM entries into one 1 MB entry
# (0x04000000, the same attributes; the ROM is 0x04000000-0x0407FFFF) and give the freed entry to one 256 KB page of
# L2 at WIDE_START, L1-cacheable like stock's own L2 (data: write-back, read/write; instruction: as stock's L2). Both
# boards install the same tables at start-up (cplb_init), so the range is mapped wherever audio runs; the loader uses it
# only after its own check on that board (L2Loader.cpp wide_ready: banks powered, writable, set up, no alias).
WIDE_SERVICE = 'l2_wide'
WIDE_START, WIDE_END = 0x08040000, 0x08080000
# With l2_data, the fixed split of the spare L2 (docs/cpu-capabilities.md#l2_data): code gets 256 KiB in all, less
# 1 KiB so the boundary sits on an 8 KB cache way: the arena's 63 KiB and the wide page's first 192 KiB,
# WIDE_START..CODE_END. The rest of the wide page and the l2_data pages above it are one data range,
# CODE_END..DATA_END (576 KiB). The page mapping is unchanged (WIDE_END): only the loader's code range ends lower.
# Without l2_data the wide range is the whole page, as before (the builder's kits never carry l2_data).
CODE_END = 0x08070000
# A build's loader range: False (the arena alone), True (l2_wide: the whole wide page), DATA (l2_wide with l2_data:
# the wide page up to CODE_END). Every function below that takes `wide` takes one of these.
DATA = 'l2_data'
# The largest blob (with l2_wide: its larger range). Its records hold 32-bit offsets (L2Loader.hpp Segment, Patch,
# Address), so a blob may pass 64 KiB.
BLOB_LIMIT = WIDE_END - WIDE_START


def code_end(wide):
    """The end of the loader's second range for `wide` (True or DATA)."""
    return CODE_END if wide == DATA else WIDE_END


def blob_limit(wide):
    """The largest blob a build with `wide` serves."""
    return code_end(wide) - WIDE_START if wide else ARENA_END - ARENA_START
# The largest constant table copied without l2_wide (the 64 KiB arena); with it, l2_hot.TABLE_LIMIT.
TABLE_CAP = 16384
# (address, stock bytes, edited bytes): each an 8-byte (start, data word) entry of DCPLB_TABLE / ICPLB_TABLE.
PAGE_EDITS = ((0x840af328, (0x04000000, 0x00040085), (0x04000000, 0x00050085)),
              (0x840af330, (0x04040000, 0x00040085), (WIDE_START, 0x0004109d)),
              (0x840af3a8, (0x04000000, 0x00043005), (0x04000000, 0x00053005)),
              (0x840af3b0, (0x04040000, 0x00043005), (WIDE_START, 0x00043005)))

# The l2_data capability (docs/cpu-capabilities.md#l2_data; L2Data.hpp): send effects' buffers placed at run time in
# the spare L2's data range (CODE_END..DATA_END, never code), from the top down. Its six edits merge the data
# page table's four 64 MB DDR pages (0x80000000-0x8FFFFFFF, same attributes) into one 256 MB page and give two freed
# entries to the L2 above the wide range, 0x08080000 and 0x080C0000, as 256 KB write-back L1-cacheable data pages;
# stock's last two entries move up one place and the end marker with them (14 entries; cplb_init clears all 16
# registers before it installs the table). The instruction table is untouched: no code runs there. Booted on an OP-XY
# in six local test images on 2026-12-08 (local time).
DATA_SERVICE = 'l2_data'
DATA_START, DATA_END = 0x08080000, 0x08100000
DATA_EDITS = ((0x840af338, (0x80000000, 0x0008109d), (0x80000000, 0x0009109d)),
              (0x840af340, (0x84000000, 0x0008109d), (DATA_START, 0x0004109d)),
              (0x840af348, (0x88000000, 0x0008109d), (DATA_START + 0x40000, 0x0004109d)),
              (0x840af350, (0x8c000000, 0x0008109d), (0x70000000, 0x0001009d)),
              (0x840af358, (0x70000000, 0x0001009d), (0x38000000, 0x0001009d)),
              (0x840af360, (0x38000000, 0x0001009d), (0xffffffff, 0x00000000)))


def data_edits():
    """The l2_data capability's edits (for the profile): [(address, stock bytes, edited bytes)]."""
    return [(at, struct.pack('<II', *before), struct.pack('<II', *after)) for at, before, after in DATA_EDITS]


def arena(wide=False):
    """The loader's ranges: the moved log ring's, and with l2_wide the page above stock's L2."""
    return ARENA + (((WIDE_START, code_end(wide)),) if wide else ())


def wide_edits():
    """The l2_wide capability's edits (for the profile): [(address, stock bytes, edited bytes)]."""
    return [(at, struct.pack('<II', *before), struct.pack('<II', *after)) for at, before, after in PAGE_EDITS]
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
    wide = [p for p in profile['patches'] if p.get('service') == WIDE_SERVICE]
    require([(int(p['address'], 16), bytes.fromhex(p['before']), bytes.fromhex(p['after'])) for p in wide] == wide_edits() and
            all(p['kind'] == 'limit' and p.get('build') is True and p['length'] == 8 for p in wide),
            'Unexpected l2_wide page-table edits')
    data = [p for p in profile['patches'] if p.get('service') == DATA_SERVICE]
    require([(int(p['address'], 16), bytes.fromhex(p['before']), bytes.fromhex(p['after'])) for p in data] in
            ([], data_edits()) and all(p['kind'] == 'limit' and p.get('build') is True and p['length'] == 8 for p in data),
            'Unexpected l2_data page-table edits')
    hooks = sorted((p['address'], p['symbol']) for p in edits if p['kind'] == 'hook')
    require(hooks == [('0x8d50e740', 'sdk_l2_change_hook'), ('0x8d57c9ea', 'sdk_l2_note_hook')] and
            len(edits) == len(moves) + 2, 'Unexpected l2_loader hooks')
    top = profile['module_base'] + profile['reserved_bytes'] - profile['table_bytes']
    require(profile['module_base'] < RING_HOME and RING_HOME + RING_BYTES <= top and
            RING_HOME % 32 == RING[0] % 32, 'The ring\'s home is not inside the module reservation')


def ring_limit(profile=None):
    """The highest address a module may reach in a build with the capability (its .bss included),
    or None when the moved ring lives outside (below) the module region."""
    if profile is not None:
        from .full_memory import ring_home
        home = ring_home(profile)
        return home if home >= profile['module_base'] else None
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


def wide_tables(stock):
    """Stock's image with the l2_wide edits made to its page tables (each checked against stock's bytes)."""
    blocks, out = ldr(stock), bytearray(stock)
    for at, before, after in wide_edits():
        offset = mapped_offset(blocks, at, 8)
        require(bytes(out[offset:offset + 8]) == before, f'{at:#x}: not the page-table entry l2_wide edits')
        out[offset:offset + 8] = after
    return bytes(out)


def check_pages(stock, wide=False):
    """The arena as stock's tables map it (with l2_wide, as its edits leave them): every byte in a valid instruction
    page cacheable in L1, and in a valid data page cacheable in L1 (write-back or write-through) that may be read; no
    two entries of a table overlap (an access there would hit both). Returns the pages used. So the loader's flush
    (data lines written back and invalidated, instruction lines invalidated) is what makes a copy visible."""
    image = wide_tables(stock) if wide else stock
    blocks = ldr(image)
    pages = {}
    for name, at in (('data', DCPLB_TABLE), ('instruction', ICPLB_TABLE)):
        entries = page_table(image, blocks, at)
        spans = sorted((s, s + n) for s, n, _w in entries)
        require(all(spans[k][1] <= spans[k + 1][0] for k in range(len(spans) - 1)), f'{name} page table: overlapping pages')
        used = []
        for first, end in arena(wide):
            line = first
            while line < end:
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


class Link:
    """What finalize reads of one link: each placed input section's address and size, each object's relocations
    with their linked targets, the linked bytes and the global symbols. The browser builder's linkKit gives the
    same view of its own link (builder/core.mjs l2Link)."""

    def __init__(self, objects, sections_at, image, final_symbols):
        self.objects, self.at, self.image, self.symbols = objects, sections_at, image, final_symbols

    def section(self, obj, name):
        return self.at.get((obj, name))

    def identity(self, obj):
        """The object's name and content hash, as a verdict's key names it (_site_key): one object name may stand
        for several builds of it (a heap synth's larger layout units, native.layout_objects), and a verdict proven on
        one must never be read for another."""
        o = self.objects.get(obj)
        return None if o is None else f'{obj}@{o.sha256}'

    def placed(self):
        return [(obj, name, at[0], at[1]) for (obj, name), at in self.at.items() if at is not None]

    def relocations(self, obj, name):
        """[(offset, kind, target or None)] of one input section: None when the target is not linked."""
        o = self.objects.get(obj)
        index = [i for i, s in enumerate(o.sections) if s['name'] == name] if o else []
        if len(index) != 1:
            return None
        out = []
        for sec, off, kind, symbol, addend in o.relocs_full:
            if sec != index[0]:
                continue
            s = o.symbols[symbol]
            if o.defined(s['section']):
                at = self.at.get((obj, o.sections[s['section']]['name']))
                target = None if at is None else at[0] + s['value'] + addend
            else:
                found = self.symbols.get(s['name'])
                target = None if found is None else found['value'] + addend
            out.append((off, kind, target))
        return out

    def half(self, address):
        return self.image.half(address)

    def word(self, address):
        return self.image.word(address)

    def symbol(self, name):
        found = self.symbols.get(name)
        return None if found is None else found['value']


def machine_plan(program, machine, nodes, where):
    """The link-independent part of one machine's blob: its hot set's code sections, the constant tables it may copy
    and its vtable's audio slots, as (plan, None), or (None, reason). Every name is an (object, input section) pair,
    so the native build and a browser kit (which carries the plans, tooling/browser_kit.py) read the same plan."""
    code = set()
    for node in sorted(nodes):
        if node[0] == 'T':
            continue
        o = program.objects[node[1]]
        if node[0] == 'O':
            indices = [i for i, s in enumerate(o.sections) if l2_hot.is_text(s) and s['size']]
        else:
            name = program.block(node).name
            indices = sorted({s['section'] for s in o.symbols if s['name'] == name and o.defined(s['section'])})
            if len(indices) != 1 or not l2_hot.is_text(o.sections[indices[0]]):
                return None, f'{name}: not one code section'
        code.update((node[1], o.sections[i]['name']) for i in indices)
    if not code:
        return None, 'no code'
    tables = []
    for node in sorted(nodes):
        if node[0] != 'T':
            continue
        o = program.objects[node[1]]
        b = program.block(node)
        found = [s for s in o.symbols if s['name'] == b.name and o.defined(s['section'])]
        if len(found) != 1 or not b.size:
            continue
        i, value = found[0]['section'], found[0]['value']
        if not l2_hot.is_table(o.sections[i]) or value + b.size > o.sections[i]['size']:
            continue
        if any(sec == i and value <= off < value + b.size for sec, off, _k, _s, _a in o.relocs_full):
            continue          # it holds an address: it stays in DDR
        tables.append([node[1], o.sections[i]['name'], value, b.size, b.name])
    # A switch's jump tables (l2_hot._CASE): constant tables of words naming the function's own code. Copied like any
    # table (its address pair proven, l2_escape dispatch), their words then name the copy (finalize). The plan's
    # optional `switches` lists, per function, the indices of its jump tables in `tables` (dispatch reads it).
    groups = []
    for node in sorted(nodes):
        if node[0] != 'F' or not program.block(node).switches:
            continue
        found = switch_tables(program, node)
        if found is None:
            continue          # not located: the tables stay in DDR, and the copy's dispatch enters the DDR original
        name = program.block(node).name
        mine = [[node[1], section, value, size, f'{name} jump table {k}'] for k, (section, value, size) in enumerate(found)]
        tables += mine
        groups.append(mine)
    obj, slots = where
    o = program.objects[obj]
    vtable = l2_hot.audio_vtable(machine)[0].format(machine.prefix)
    found = [s for s in o.symbols if s['name'] == vtable and o.defined(s['section'])]
    if len(found) != 1:
        return None, f'{vtable}: not one definition'
    if not slots:
        return None, 'no audio entry'
    plan = dict(owner=machine.id, cls=SERVED_KINDS[machine.kind], number=number_symbol(machine),
                code=sorted([list(k) for k in code]), tables=sorted(tables),
                vtable=[obj, o.sections[found[0]['section']]['name'], found[0]['value'], vtable],
                slots=sorted(slots))
    if groups:
        plan['switches'] = sorted(sorted(plan['tables'].index(t) for t in group) for group in groups)
    return plan, None


def switch_tables(program, node):
    """A compiled function's jump tables in its object, [(section name, offset, bytes)] in offset order, or None when
    they cannot all be located: each starts where an address pair of the function points into a .rodata section, and
    runs over the consecutive data words (R_BFIN_BYTE4_DATA) naming the function's own code; their number and lengths
    must be those its assembly shows."""
    o = program.objects[node[1]]
    b = program.block(node)
    found = [s for s in o.symbols if s['name'] == b.name and o.defined(s['section'])]
    if len(found) != 1 or not b.size:
        return None
    code, start = found[0]['section'], found[0]['value']
    named = {t[2] for t in b.switches}
    words = {}
    for sec, off, kind, symbol, addend in o.relocs_full:
        s = o.symbols[symbol]
        if kind == 18 and s['section'] == code and start <= s['value'] + addend < start + b.size:
            words[(sec, off)] = True
    tables = set()
    for sec, off, kind, symbol, addend in o.relocs_full:
        if sec != code or not start <= off < start + b.size or kind not in (6, 7):
            continue
        s = o.symbols[symbol]
        if s['type'] != 3 or not o.defined(s['section']):
            continue              # an address pair naming a symbol, not a place in a section
        i = s['section']
        if o.sections[i]['name'] not in named or not l2_hot.is_table(o.sections[i]):
            continue
        at, n = s['value'] + addend, 0
        while (i, at + 4 * n) in words:
            n += 1
        if n:
            tables.add((o.sections[i]['name'], at, 4 * n))
    tables = sorted(tables, key=lambda t: (t[1], t[0]))
    if sorted(t[2] // 4 for t in tables) != sorted(len(t[1]) for t in b.switches):
        return None
    return tables


def dispatch(plan, link, code):
    """Tell the escape proof where each of the plan's switch dispatches may go (l2_escape.Code.dispatch): for each
    function with jump tables (the plan's `switches`), every word of all of them, as linked. The parser checked that the function forms no
    address of its own code labels otherwise (l2_hot), so an indirect jump in it reaches one of these or leaves it."""
    for group in plan.get('switches', []):
        targets = set()
        for obj, name, value, size, _label in (plan['tables'][k] for k in group):
            at = link.section(obj, name)
            if at is None:
                targets = set()
                break
            targets.update(link.word(at[0] + value + j) for j in range(0, size, 4))
        f = code.function_of(min(targets)) if targets else None
        if f is not None and all(f[0] <= t <= f[1] for t in targets):
            code.dispatch.setdefault(f[0], set()).update(targets)


def _site_key(link, obj, name, offset):
    """A table pair's verdict key: the object's identity in `link` (Link.identity: its name and content hash), its
    input section and the relocation's offset in it; None for an object the link does not know (no verdict)."""
    identity = link.identity(obj)
    return None if identity is None else f'{identity}|{name}|{offset}'


def _table_refs(plan, link):
    """Each address-pair relocation in the plan's own code that names one of its tables: [(key, site, table)]."""
    spans = []
    for k, (obj, name, value, size, _n) in enumerate(plan['tables']):
        at = link.section(obj, name)
        if at is not None:
            spans.append((at[0] + value, at[0] + value + size, k))
    out = []
    for obj, name in plan['code']:
        at, relocs = link.section(obj, name), link.relocations(obj, name)
        if at is None or relocs is None:
            continue
        for off, kind, target in relocs:
            k = next((k for lo, hi, k in spans if target is not None and lo <= target < hi), None)
            if k is not None and kind in (6, 7):
                out.append((_site_key(link, obj, name, off), at[0] + off, k))
    return out


def verdicts(plan, link, code):
    """Whether the address each of the plan's table pairs loads may escape its function (tooling/l2_escape.py, on
    the linked module's disassembly `code`): {site key: '' (proven) or the reason}. A pair's verdict does not
    depend on where the link put the code, so a kit carries those of its export's links; it does depend on the
    object's bytes, so its key names them (_site_key)."""
    dispatch(plan, link, code)
    return {key: (l2_escape.escapes(code, site) or '') for key, site, _k in _table_refs(plan, link)}


def finalize(plan, proven, link, capacity, table_cap=TABLE_CAP):
    """One machine's blob record from its plan, its table verdicts and a link, or (None, reason). The browser
    builder's l2Finalize (builder/core.mjs) is the same function; tests/test_l2_loader.py compares them."""
    segments = []
    for obj, name in plan['code']:
        at = link.section(obj, name)
        if at is None:
            return None, f'{obj} {name}: not in the link'
        segments.append((at[0], at[1], obj, name))
    segments.sort()
    runs, code_bytes = layout([(a, n, o, s) for a, n, o, s in segments])
    # Every input section a merged segment covers, the gaps' too (another function's code copied with it, never
    # entered from the copy): its relative branches are patched as well, so every copied byte stays exact.
    covered = set(segments)
    for obj, name, address, size in link.placed():
        if not any(start < address + size and address < end for start, end, _off in runs):
            continue
        if not any(start <= address and address + size <= end for start, end, _off in runs):
            return None, f'{obj} {name}: straddles a segment edge'
        covered.add((address, size, obj, name))
    tables = []
    for obj, name, value, size, label in plan['tables']:
        at = link.section(obj, name)
        tables.append(None if at is None else (at[0] + value, size, obj, label))
    # Over the cap (TABLE_CAP without l2_wide): kept in DDR, as a table the plan does not take. So is a table at an odd
    # address or of an odd size (bytes, say): the loader copies halfwords (L2Loader.cpp copy).
    over = {k for k, t in enumerate(tables) if t and t[1] > table_cap}
    odd = {k for k, t in enumerate(tables) if t and (t[0] | t[1]) & 1}

    def table_of(target):
        return next((k for k, t in enumerate(tables) if t and target is not None and t[0] <= target < t[0] + t[1]), None)
    own = {tuple(c) for c in plan['code']}
    refs = {k: [] for k in range(len(tables))}     # table -> [(site, high, target, key)]
    kept = set()                                   # tables referenced otherwise: they stay in DDR
    patches, veneers = [], set()
    for address, size, obj, name in sorted(covered):
        relocs = link.relocations(obj, name)
        if relocs is None:
            return None, f'{obj} {name}: copied with the blob but not one known section'
        for off, kind, target in relocs:
            if target is None:
                return None, f'{obj}: a relocation in {name} names nothing linked'
            site = address + off
            k = table_of(target)
            if k is not None:
                if k in over or k in odd:
                    kept.add(k)
                elif (obj, name) in own and kind in (6, 7) and \
                        link.half(site) == (target >> 16 if kind == 7 else target & 0xffff):
                    refs[k].append((site, kind == 7, target, _site_key(link, obj, name, off)))
                else:
                    kept.add(k)
                continue
            if kind in l2_hot.SHORT:
                if not (address <= target < address + size):
                    return None, f'{obj}: a short relative branch leaves its section'
                continue
            if kind not in l2_hot.CALLS:
                continue      # absolute: keeps naming DDR
            instruction = site - 2
            h0, h1 = link.half(instruction), link.half(instruction + 2)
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
    # (the verdicts); with any pair not proven, or without a verdict, it stays in DDR, with the first reason found.
    escaped = {}
    for k in range(len(tables)):
        if k in kept or not refs[k]:
            continue
        for site, _high, _target, key in sorted(refs[k]):
            why = proven.get(key, 'no verdict for it')
            if why:
                escaped[k] = f'its address may escape the copied code ({site - 2:#x}: {why})'
                kept.add(k)
                break
    live = [t if t else (0, 0, '', '') for t in tables]
    placed, full = place_tables(live, [k for k in range(len(tables)) if tables[k] and k not in kept and refs[k]],
                                veneer_start + VENEER_BYTES * len(veneers), capacity)
    end = max([veneer_start + VENEER_BYTES * len(veneers)] + [at + tables[k][1] for k, at in placed])
    copied, addresses = [], []
    for k, offset in placed:
        start, size, obj, label = tables[k]
        copied.append((start, size, offset, obj, label))
        for site, high, target, _key in refs[k]:
            addresses.append((blob_offset(runs, site), int(high), offset + target - start))
        # A word of the table naming the copied code (a switch's case): it names the copy instead. Any other word
        # keeps naming DDR (the same bytes).
        at = link.section(obj, plan['tables'][k][1])
        for off, kind, target in link.relocations(obj, plan['tables'][k][1]) or []:
            word = at[0] + off
            there = blob_offset(runs, target) if target is not None else None
            if kind == 18 and start <= word < start + size and there is not None and link.word(word) == target:
                addresses += [(offset + word - start, 0, there), (offset + word - start + 2, 1, there)]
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
    obj, name, value, vtable = plan['vtable']
    at = link.section(obj, name)
    if at is None:
        return None, f'{vtable}: its section is not in the link'
    entries = []
    for slot in plan['slots']:
        word = at[0] + value + slot
        original = link.word(word)
        offset = blob_offset(runs, original)
        if offset is None:
            return None, f'{vtable}+{slot:#x} names {original:#x}, outside the blob'
        entries.append((word, original, offset))
    number = link.symbol(plan['number'])
    if number is None:
        return None, plan['number'] + ' is not in the linked module'
    if total > capacity:
        return None, f'{total} bytes: larger than the arena ({capacity})'
    relative = sum(1 for p in patches if not isinstance(p[2], tuple))
    record = dict(owner=plan['owner'], number=number, cls=plan['cls'], bytes=total,
                  code_bytes=code_bytes, segments=[(s, e - s, off) for s, e, off in runs] +
                  [(s, n, off) for s, n, off, _o, _name in copied], entries=entries,
                  patches=sorted(halves), addresses=sorted(addresses), veneers=len(veneers), relative_patches=relative,
                  tables=[dict(name=label, object=obj, address=s, bytes=n, offset=off) for s, n, off, obj, label in copied],
                  tables_kept=[dict(name=plan['tables'][k][4], object=plan['tables'][k][0], bytes=plan['tables'][k][3],
                                    reason=escaped[k] if k in escaped
                                    else f'over {table_cap} bytes' if k in over
                                    else 'not on halfwords (the loader copies halfwords)' if k in odd
                                    else 'referenced other than by an address pair' if k in kept
                                    else 'the blob would not fit the arena' if k in full
                                    else 'not referenced by the copied code')
                               for k in range(len(tables)) if k in kept or k in full or not refs[k]])
    return record, None


def plans(program, machines, *, stage=None):
    """Return ({owner: plan}, refusals). A single-machine package can request a stage root."""
    roots, where = l2_hot.entries(program, machines)
    found, left = {}, []
    for m in machines:
        if m.kind not in SERVED_KINDS:
            continue
        nodes = roots.get(m.id)
        if not nodes:
            left.append(dict(owner=m.id, reason='no audio entry found'))
            continue
        if stage:
            node = program.resolve(where[m.id][0], stage)
            if not node or node[0] != 'F' or program.problem(node):
                left.append(dict(owner=m.id, reason='no copyable track stage'))
                continue
            nodes.add(node)
        hot, out = l2_hot.hot_set(program, nodes)
        reason = l2_hot.judge(program, m.id, hot, out)
        plan_, reason = (None, reason) if reason else machine_plan(program, m, hot, where[m.id])
        if reason:
            left.append(dict(owner=m.id, reason=reason))
        else:
            found[m.id] = plan_
    return found, left


def loop_calls(program, machines):
    """{owner: [[function, target]]}: each machine's calls out of its hot set made inside a loop (each a veneer),
    for the compile report only (l2_hot.loop_calls_out); not part of a plan."""
    roots, _where = l2_hot.entries(program, machines)
    out = {}
    for m in machines:
        if m.kind in SERVED_KINDS and roots.get(m.id):
            looped = l2_hot.loop_calls_out(program, l2_hot.hot_set(program, roots[m.id])[1])
            if looped:
                out[m.id] = [list(x) for x in looped]
    return out


def _package_calls(plan, blob, link, code, compiled, runs):
    """Point proven long calls at the same blob's code, using ordinary L2 address records."""
    from .loadable.container import L2PL_LIMITS
    addresses = blob['addresses']
    for obj, section in plan['code']:
        if obj not in compiled:
            continue  # Hand-written routines need not use GCC's scratch registers.
        start, size = link.section(obj, section)
        pairs = {(start + off, kind): target for off, kind, target in link.relocations(obj, section)}
        for (site, kind), target in pairs.items():
            if kind != 7 or target not in code.starts or len(addresses) + 2 > L2PL_LIMITS['addresses']:
                continue
            dest = blob_offset(runs, target)
            if dest is None or not start + 2 <= site < start + size - 2:
                continue
            reg = link.half(site - 2) - 0xe148  # Pn.H = imm16
            if not 0 <= reg <= 5 or link.half(site) != target >> 16:
                continue
            low = l2_escape.call_pair(code, site - 2, f'P{reg}')
            if (low is None or low + 4 > start + size or pairs.get((low + 2, 6)) != target or
                    link.half(low) != 0xe108 + reg or link.half(low + 2) != target & 0xffff):
                continue
            addresses.extend(((blob_offset(runs, site), 1, dest), (blob_offset(runs, low + 2), 0, dest)))


def finalize_package(plan, proven, link, code, compiled, stage=None):
    """Add a stage only when both entries fit the portable arena. Otherwise the
    caller retries the original voice plan, which may use the wide arena."""
    blob, reason = finalize(plan, proven, link, blob_limit(False))
    if not blob and not stage:
        blob, reason = finalize(plan, proven, link, BLOB_LIMIT)
    if not blob:
        return None, reason
    runs = [(a, a + n, o) for a, n, o in blob['segments'] if o < blob['code_bytes']]
    if stage:
        word, original = map(link.symbol, stage)
        offset = blob_offset(runs, original) if original in code.starts else None
        if offset is None or not word or word % 4 or link.word(word) != original:
            return None, 'unresolved track stage entry'
        blob['entries'].append((word, original, offset))
    _package_calls(plan, blob, link, code, compiled, runs)
    return blob, None


def finalize_all(found, left, proven, link, order, wide=False):
    """The records for the machines `order` names, in that order: (blobs, left). The loader serves the selected
    machines in slot order (L2Loader.hpp)."""
    blobs, left = [], [dict(x) for x in left if x['owner'] in order]
    for owner in order:
        if owner not in found:
            continue
        record, reason = (finalize(found[owner], proven, link, blob_limit(wide), l2_hot.TABLE_LIMIT) if wide else
                          finalize(found[owner], proven, link, ARENA_END - ARENA_START))
        if reason:
            left.append(dict(owner=owner, reason=reason))
        else:
            blobs.append(record)
    left.sort(key=lambda x: order.index(x['owner']))
    numbers = [(b['cls'], b['number']) for b in blobs]
    require(len(set(numbers)) == len(numbers), 'Two blobs for one machine number')
    return blobs, left


def records_data(blobs, at, wide=False):
    """The records as the bytes the link places at `at` (records_text, assembled and relocated): the browser
    builder writes the same bytes (builder/core.mjs l2Records)."""
    check_split(wide)
    out = bytearray()
    put = lambda fmt, *v: out.extend(struct.pack('<' + fmt, *v))
    put('I', len(blobs))
    for origin, end in arena(wide):
        put('II', origin, end - origin)
    head = len(out) + 4 * len(blobs)
    bodies, offset = [], head
    for b in blobs:
        n = 44 + 12 * len(b['segments']) + 12 * len(b['entries']) + 8 * len(b['patches']) + 12 * len(b['addresses'])
        bodies.append(offset)
        offset += n
    for offset in bodies:
        put('I', at + offset)
    for b, offset in zip(blobs, bodies):
        seg = offset + 44
        ent = seg + 12 * len(b['segments'])
        pat = ent + 12 * len(b['entries'])
        adr = pat + 8 * len(b['patches'])
        put('11I', b['number'], b['cls'], b['bytes'], len(b['segments']), at + seg, len(b['entries']), at + ent,
            len(b['patches']), at + pat, len(b['addresses']), at + adr)
        for s, n, off in b['segments']:
            put('III', s, n, off)
        for w, o, off in b['entries']:
            put('III', w, o, off)
        for off, value in b['patches']:
            put('II', off, value)
        for off, high, target in b['addresses']:
            put('III', off, high, target)
    require(len(out) == records_bytes(blobs, wide), 'Records size')
    return bytes(out)


def records_bytes(blobs, wide=False):
    head = 4 + 8 * len(arena(wide)) + 4 * len(blobs)
    return head + sum(44 + 12 * len(b['segments']) + 12 * len(b['entries']) + 8 * len(b['patches']) +
                      12 * len(b['addresses']) for b in blobs)


def check_split(wide):
    """An l2_data build's code ranges end at or below CODE_END, where its buffers start (L2Data.hpp kFloor; the
    device refuses data placement otherwise, L2Loader.hpp data_split_ok)."""
    require(wide != DATA or all(end <= CODE_END for _start, end in arena(wide)),
            f'l2_data: the loader\'s code range passes {CODE_END:#x}, where the effect buffers start')


def records_text(blobs, wide=False):
    """The records unit: the table the loader reads (L2Loader.hpp Table, Blob, Segment, Entry, Patch, Address)."""
    check_split(wide)
    nl = chr(10)
    lines = [f"/* Generated by tooling/l2_loader.py: the l2_loader capability's records ({len(blobs)} blobs). */",
             f'.section {RECORDS_SECTION},"aw",@progbits', '.align 4', f'.global {TABLE}', f'.type {TABLE}, STT_OBJECT',
             f'{TABLE}:', f'    .long {len(blobs)}']
    for origin, end in arena(wide):
        lines.append(f'    .long {origin:#x}, {end - origin}')
    lines += [f'    .long .Lblob{k}' for k in range(len(blobs))]
    for k, b in enumerate(blobs):
        lines += [f'.Lblob{k}:    /* {b["owner"]} */',
                  f'    .long {b["number"]}, {b["cls"]}, {b["bytes"]}, {len(b["segments"])}, .Lseg{k}, '
                  f'{len(b["entries"])}, .Lent{k}, {len(b["patches"])}, .Lpat{k}, {len(b["addresses"])}, .Ladr{k}']
        lines.append(f'.Lseg{k}:')
        # The records' own bound: the build's range with l2_wide; without it the format's (BLOB_LIMIT, as before
        # l2_data), since finalize already capped such a blob at the arena.
        limit = blob_limit(wide) if wide else BLOB_LIMIT
        require(all(0 <= off and off + n <= limit for _s, n, off in b['segments']),
                f"{b['owner']}: a segment ends past the largest blob ({limit} bytes)")
        lines += [f'    .long {s:#x}, {n}, {off}' for s, n, off in b['segments']]
        lines.append(f'.Lent{k}:')
        lines += [f'    .long {w:#x}, {o:#x}, {off}' for w, o, off in b['entries']]
        lines.append(f'.Lpat{k}:')
        lines += [f'    .long {off}, {value:#x}' for off, value in b['patches']]
        lines.append(f'.Ladr{k}:')
        lines += [f'    .long {off}, {high}, {target}' for off, high, target in b['addresses']]
    lines.append(f'.size {TABLE}, .-{TABLE}')
    return nl.join(lines) + nl


def apply(segments_bytes, blob_record, at=0):
    """What the loader writes into the arena for a blob (the host model of L2Loader.hpp's load): the segments'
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


def report(blobs, left, records_size, address, wide=False, ring=None):
    return dict(format='opxy-l2-loader/1', arena=[[f'{a:#x}', f'{b:#x}'] for a, b in arena(wide)],
                ring_home=f'{(RING_HOME if ring is None else ring):#x}', records_address=f'{address:#x}', records_bytes=records_size,
                blobs=[dict(owner=b['owner'], number=b['number'], cls=b['cls'], bytes=b['bytes'],
                            code_bytes=b['code_bytes'], segments=len(b['segments']), entries=len(b['entries']),
                            relative_patches=b['relative_patches'], veneers=b['veneers'],
                            addresses=len(b['addresses']), tables=b['tables'], tables_kept=b['tables_kept'],
                            tables_copied_bytes=sum(t['bytes'] for t in b['tables']),
                            tables_kept_bytes=sum(t['bytes'] for t in b['tables_kept']),
                            **({'loop_calls_out': b['loop_calls_out']} if b.get('loop_calls_out') else {}))
                       for b in blobs],
                left=left)
