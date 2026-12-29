"""Stock data blocks moved from cached DDR into free L1 data memory, exactly: the
`fast_memory` build capability (docs/cpu-capabilities.md#fast_memory).

Stock OS 1.2.1 keeps the audio loop's most accessed data (the BLOCKS below: its bus
buffers and the engine state) in DDR behind a 16 KB data cache; moving them into L1 data
bank B (plain SRAM in stock, never cached) takes their lines out of the cache. A move:

- relocates one block of stock objects by a single delta, so every layout relation
  inside the block (offsets, strides, and alignment up to the block's delta: 16 KiB for
  mix_buses, 1 KiB for engine_state) is preserved;
- rewrites every stock instruction that forms an address inside the block; the
  accepted instruction forms are FORMS and ABS_TAILS below, and the audit behind them
  is docs/abi-1.2.1.md, "Data moves". Each edit changes only the immediate;
- adds one loader zero-fill record for the new range (the old range was zeroed by
  stock's BSS fill; L1 is uninitialised SRAM) after the module, before the loader's
  FINAL record, so it is zero before any code of either board runs;
- leaves the old range unused. SDK code names an address in a block only through a
  link-time symbol (SYMBOLS, sdk/platform/opxy-1.2.1/runtime/Stock.hpp): every link
  defines it, at stock's address without SERVICE and at the moved one with it, so one
  object serves both and a build without SERVICE links the same as one without the capability.

The profile's "data_moves" lists the blocks, its "data_symbols" the symbols and its
"move" edits are exactly the blocks' sites, all of them SERVICE's: a build without it
leaves every site stock and adds no fill. The symbols are every build's, with or without it.
"""
import argparse
import hashlib
import json
import re
import struct
import sys
from pathlib import Path
from typing import NamedTuple

from .formats import ldr, mapped_offset, require

ROOT = Path(__file__).resolve().parents[1]
PROFILE = 'profiles/opxy-1.2.1.json'
CORE = 'builder/core.mjs'
SERVICE = 'fast_memory'
# L1 data bank B above stock's last loaded object (0x1190593c + 0x6c). Stock sets bank
# B up as SRAM (it loads tables up to here, past the bank's optional cache half at
# 0x11904000) and forms no address at or above 0x11905988 other than its address
# classifier's bound 0x11908000 (docs/abi-1.2.1.md "Data moves").
BANK_B_FREE = (0x119059a8, 0x11908000)
# Scratch only. No loader fill or boot writes. Each address names a disjoint
# bank B interval checked alongside the CPU extension's stock data moves.
LFO_DEPTH = 96
LFO_ORIGINALS = 0x119059a8
LFO_TAGS = 0x11907ec0
LFO_DEFINES = (f'-DOPXY_LFO_ORIGINALS={LFO_ORIGINALS:#x}', f'-DOPXY_LFO_TAGS={LFO_TAGS:#x}',
               f'-DOPXY_LFO_DEPTH={LFO_DEPTH}')
FILL_FLAGS = 0x0104   # stock's own zero-fill records: fill, 32-bit
FORMS = {'load': 8, 'store': 8, 'abs': 8}
# Blackfin+ 64-bit absolute data forms `d800 hi lo tail` (opcode 0xd800): the tail halfword selects the access.
# Only tails decoded at an audited site are accepted; 'store' is the first one.
ABS_TAILS = {
    0x0000: 'R0 = [abs]', 0x0002: 'R2 = [abs]',
    0x0200: '[abs] = R0', 0x0202: '[abs] = R2',
    0x0600: 'W [abs] = R0.L', 0x0601: 'W [abs] = R1.L', 0x0e40: 'W [abs] = R0.H',
    0x0c00: 'R0.L = W [abs]', 0x0c01: 'R1.L = W [abs]', 0x0c02: 'R2.L = W [abs]',
}
# Halfword accesses need an even address; the 32-bit ones a multiple of 4.
ABS_ALIGN = {t: (2 if t & 0x0400 or t & 0x0800 else 4) for t in ABS_TAILS}
# Move edits allowed inside tooling.pipeline.PROTECTED (the startup/entry payload in L1): exactly these sites,
# both in stock's DSP callback 11a02864 (docs/abi-1.2.1.md "Data moves").
PROTECTED_SITES = (0x11a02652, 0x11a02b32)


class Block(NamedTuple):
    """Stock objects [start, end) moved to `to`; `sites` are the (address, form)
    of every instruction that forms an address in the block."""
    name: str
    start: int
    end: int
    to: int
    sites: tuple

    @property
    def delta(self):
        return self.to - self.start

    def moved(self, address):
        return address + self.delta if self.start <= address < self.end else address


# The mix bus block: 8 x 0x18 and 16 x 0x18 filter objects (constructed by
# stock's static constructors at 8d51271e/8d512736), track meters and ramps,
# 2 x 8 x 8-byte objects (8d512756/8d51276e), the effect scratch L/R
# (84ca9f40/84caa040) and the FX I, FX II, aux, tape and master-chain buses of
# 128 words (84caa140..84caad3c). The 8 x 0x8020 objects at 84c69aa4 end
# exactly at 84ca9ba4 (one is read at 84ca9ba0); the parameter object at
# 84caad40 starts the next block. Moved to 0x11905ba4: delta 0x733a4000 keeps
# every address mod 16 KiB, leaves 508 bytes free below it.
MIX_BUSES = Block('mix_buses', 0x84ca9ba4, 0x84caad40, 0x11905ba4, (
    (0x8d50452e, 'load'), (0x8d504540, 'load'), (0x8d50e520, 'store'), (0x8d50e53a, 'store'),
    (0x8d50e686, 'load'), (0x8d50e6ba, 'load'), (0x8d50e7e0, 'load'), (0x8d50e804, 'load'),
    (0x8d50e83a, 'load'), (0x8d50e92a, 'load'), (0x8d50e96c, 'load'), (0x8d50f5de, 'load'),
    (0x8d50f5e6, 'load'), (0x8d50f698, 'load'), (0x8d50f6b0, 'load'), (0x8d50f8a0, 'load'),
    (0x8d50f8a8, 'load'), (0x8d50fab0, 'load'), (0x8d50fc14, 'load'), (0x8d50fc1e, 'load'),
    (0x8d50fce4, 'load'), (0x8d510034, 'load'), (0x8d51003c, 'load'), (0x8d51005c, 'load'),
    (0x8d510276, 'load'), (0x8d51028e, 'load'), (0x8d5107a0, 'load'), (0x8d5107ec, 'load'),
    (0x8d5107fe, 'load'), (0x8d51080c, 'load'), (0x8d51081a, 'load'), (0x8d5109c2, 'load'),
    (0x8d5109ca, 'load'), (0x8d5109d2, 'load'), (0x8d5109da, 'load'), (0x8d5109f6, 'load'),
    (0x8d511040, 'load'), (0x8d511054, 'load'), (0x8d511096, 'load'), (0x8d51109e, 'load'),
    (0x8d5110da, 'load'), (0x8d5110ea, 'load'), (0x8d511696, 'load'), (0x8d51179e, 'load'),
    (0x8d5118fe, 'load'), (0x8d511a10, 'load'), (0x8d511b40, 'load'), (0x8d511b4e, 'load'),
    (0x8d511b70, 'load'), (0x8d511b78, 'load'), (0x8d511c98, 'load'), (0x8d511ca0, 'load'),
    (0x8d51271e, 'load'), (0x8d512736, 'load'), (0x8d512756, 'load'), (0x8d51276e, 'load'),
))

# The engine-state block: stock globals between the 16 x 480-byte effect slots (84c66b9c, ending at 84c6899c) and
# the 8 x 0x8020 objects at 84c69aa4 (its first word is read at 84c69aa4 and stays): a GUI word (84c6899c), the
# audio loop's track and tape-track state (84c689bc..), the engine object (84c696fc, the audio loop's first
# argument, with the tempo words 84c69824..84c69836), the tape machine (84c6992c) and the object at 84c69a30.
# All of it is zeroed by stock's BSS fill record. 137 sites: every raw constant into the range decodes as the
# immediate of an 8-byte form (115 'load', 22 'abs'). Moved to 0x11906d9c, after the buses: the delta keeps every
# address mod 1 KiB; 92 bytes of bank B stay free between the blocks and 348 above (508 more below mix_buses).
ENGINE_STATE = Block('engine_state', 0x84c6899c, 0x84c69aa4, 0x11906d9c, (
    (0x11a02652, 'load'), (0x11a02b32, 'load'), (0x8d4d6958, 'load'), (0x8d4d6970, 'load'),
    (0x8d4d69ce, 'load'), (0x8d50124a, 'abs'), (0x8d503038, 'load'), (0x8d50304c, 'abs'),
    (0x8d503060, 'abs'), (0x8d504fe8, 'load'), (0x8d507584, 'load'), (0x8d50e8a8, 'load'),
    (0x8d50e8d2, 'load'), (0x8d50e9f2, 'load'), (0x8d50ec7a, 'load'), (0x8d50ecb6, 'abs'),
    (0x8d50ecd0, 'abs'), (0x8d50ed40, 'abs'), (0x8d50ed5a, 'abs'), (0x8d50ed70, 'abs'),
    (0x8d50ed84, 'abs'), (0x8d50edaa, 'abs'), (0x8d50edc8, 'abs'), (0x8d50edfe, 'abs'),
    (0x8d50ee10, 'load'), (0x8d50ee2e, 'abs'), (0x8d50ee40, 'load'), (0x8d50ee58, 'abs'),
    (0x8d50ee60, 'load'), (0x8d50ef1e, 'load'), (0x8d50efe0, 'load'), (0x8d50eff6, 'load'),
    (0x8d50f0d2, 'load'), (0x8d50f0e8, 'load'), (0x8d50f0f6, 'load'), (0x8d50f110, 'load'),
    (0x8d50f124, 'load'), (0x8d50f130, 'load'), (0x8d50f150, 'load'), (0x8d50f162, 'load'),
    (0x8d50f178, 'load'), (0x8d50f18c, 'load'), (0x8d50f1a0, 'load'), (0x8d50f1b8, 'load'),
    (0x8d50f2e6, 'load'), (0x8d50f5b6, 'load'), (0x8d50f5f4, 'load'), (0x8d50f60a, 'load'),
    (0x8d50f6d0, 'load'), (0x8d50f894, 'load'), (0x8d50f8d8, 'load'), (0x8d50f8f8, 'load'),
    (0x8d50f91e, 'load'), (0x8d50f92e, 'load'), (0x8d50fab8, 'load'), (0x8d50fae0, 'load'),
    (0x8d50faec, 'load'), (0x8d50faf6, 'load'), (0x8d50fb4e, 'load'), (0x8d50fb5e, 'load'),
    (0x8d50fd30, 'load'), (0x8d50fd4e, 'load'), (0x8d50fd58, 'load'), (0x8d50fd78, 'load'),
    (0x8d50fd96, 'load'), (0x8d50fdb0, 'load'), (0x8d50fdec, 'load'), (0x8d50fe3a, 'load'),
    (0x8d510130, 'load'), (0x8d510140, 'load'), (0x8d510166, 'load'), (0x8d510176, 'load'),
    (0x8d51032a, 'load'), (0x8d510338, 'load'), (0x8d510348, 'load'), (0x8d510360, 'load'),
    (0x8d51039e, 'load'), (0x8d5103f2, 'load'), (0x8d5105c8, 'load'), (0x8d5105f6, 'load'),
    (0x8d51063a, 'load'), (0x8d510678, 'load'), (0x8d510688, 'load'), (0x8d5106c4, 'load'),
    (0x8d5106d6, 'abs'), (0x8d510734, 'abs'), (0x8d51093a, 'load'), (0x8d510994, 'load'),
    (0x8d51099c, 'load'), (0x8d5109b2, 'load'), (0x8d510c4a, 'load'), (0x8d511cac, 'load'),
    (0x8d511ec6, 'load'), (0x8d511eec, 'abs'), (0x8d511f28, 'abs'), (0x8d512452, 'load'),
    (0x8d51246c, 'load'), (0x8d5124d0, 'load'), (0x8d5124fe, 'load'), (0x8d512558, 'load'),
    (0x8d512596, 'load'), (0x8d5125ae, 'load'), (0x8d5125d8, 'load'), (0x8d5125e8, 'load'),
    (0x8d5125f0, 'load'), (0x8d5125f8, 'load'), (0x8d512600, 'load'), (0x8d51267e, 'load'),
    (0x8d5126a8, 'load'), (0x8d5126b4, 'load'), (0x8d5126c0, 'load'), (0x8d5126d4, 'load'),
    (0x8d51279c, 'load'), (0x8d537ba6, 'abs'), (0x8d537bcc, 'abs'), (0x8d537bfe, 'abs'),
    (0x8d537c4e, 'abs'), (0x8d57cbe0, 'load'), (0x8d5b1276, 'load'), (0x8d5b12c6, 'load'),
    (0x8d5b12ee, 'load'), (0x8d5b131c, 'load'), (0x8d5b133a, 'load'), (0x8d5b135a, 'load'),
    (0x8d5b1386, 'load'), (0x8d5b13ae, 'load'), (0x8d5b13c8, 'load'), (0x8d5b13fa, 'load'),
    (0x8d5b140e, 'load'), (0x8d5b141e, 'load'), (0x8d5b1456, 'load'), (0x8d5b1470, 'load'),
    (0x8d5b14be, 'load'), (0x8d5b14d8, 'load'), (0x8d5b14f6, 'load'), (0x8d5b1530, 'load'),
    (0x8d5b1ab8, 'load'),
))

BLOCKS = {b.name: b for b in (MIX_BUSES, ENGINE_STATE)}
# The link-time symbols SDK code names block data through (Stock.hpp; assembly uses the two
# blocks' own with an offset), each at a stock address inside a block.
SYMBOLS = {
    'stock_mix_buses': MIX_BUSES.start,
    'stock_engine_state': ENGINE_STATE.start,
    'stock_audio_engine': 0x84c696fc,
    'stock_dry_words': 0x84c69700,
    'stock_audio_tempo': 0x84c69824,
    'stock_fx1_bus': 0x84caa140,
    'stock_fx2_bus': 0x84caa340,
    # The l2_loader capability's read of stock's voice wrappers (sdk/platform/opxy-1.2.1/runtime/L2Loader.cpp).
    'stock_voice_wrappers': 0x84c69838,
}


def decode(form, raw):
    """(opcode halfwords, imm32) of a Blackfin+ 64-bit absolute form."""
    require(len(raw) == FORMS[form], 'Unexpected instruction size')
    opcode, high, low, tail = struct.unpack('<4H', raw)
    if form == 'load':     # Dreg/Preg/Ireg = imm32
        require(opcode & 0xffc0 == 0xda00 and tail == 0, 'Expected a 32-bit immediate load')
    elif form == 'store':  # [imm32] = R0
        require(opcode == 0xd800 and tail == 0x0200, 'Expected a 32-bit absolute store')
    else:                  # one of the audited absolute loads/stores
        require(opcode == 0xd800 and tail in ABS_TAILS, 'Expected an audited absolute load/store')
        require((high << 16 | low) % ABS_ALIGN[tail] == 0, 'Misaligned absolute access')
    return (opcode, tail), high << 16 | low


def encode(form, opcode, value):
    return struct.pack('<4H', opcode[0], value >> 16, value & 0xffff, opcode[1])


def record(block):
    """A block as the profile's "data_moves" lists it (the browser builder reads it)."""
    return dict(name=block.name, address=f'{block.start:#x}', to=f'{block.to:#x}', bytes=block.end - block.start,
                service=SERVICE)


def enabled(profile):
    from .full_memory import place_for
    place = place_for(profile)
    moves = profile.get('data_moves', [])
    result = []
    require(isinstance(moves, list) and len({m.get('name') for m in moves if isinstance(m, dict)}) == len(moves),
            'Unknown, altered or repeated data move')
    for m in moves:
        require(isinstance(m, dict) and m.get('name') in BLOCKS, 'Unknown, altered or repeated data move')
        b = BLOCKS[m['name']]
        start = place(b.start)
        shifted = Block(b.name, start, start + (b.end - b.start), b.to, b.sites) if start != b.start else b
        require(m == record(shifted), 'Unknown, altered or repeated data move')
        result.append(shifted)
    return result


def check_blocks(blocks):
    spans = [(b.to, b.to + b.end - b.start) for b in blocks]
    spans.extend(((LFO_ORIGINALS, LFO_ORIGINALS + 4 * LFO_DEPTH), (LFO_TAGS, LFO_TAGS + 2 * LFO_DEPTH)))
    spans.sort()
    require(all(BANK_B_FREE[0] <= lo and hi <= BANK_B_FREE[1] for lo, hi in spans) and
            all(a[1] <= b[0] for a, b in zip(spans, spans[1:])), 'Data move outside free bank B or overlapping')
    for b in blocks:
        require(b.delta % 32 == 0 and b.start < b.end and b.start % 4 == 0 and b.end % 4 == 0,
                'A data move keeps 32-byte alignment and word bounds')


def edits(profile):
    return [p for p in profile['patches'] if p['kind'] == 'move']


def symbol_record():
    return {name: f'{address:#x}' for name, address in SYMBOLS.items()}


def check_profile(profile):
    """The profile's move edits are exactly the enabled blocks' audited sites, in order,
    each changing only an immediate in the block by the block's delta; its symbols are SYMBOLS."""
    blocks = enabled(profile)
    check_blocks(blocks)
    expected = [(b, site, form) for b in blocks for site, form in b.sites]
    found = edits(profile)
    require(len(found) == len(expected), 'Unexpected data-move edit count')
    require(not blocks or profile['services'].get(SERVICE) == [SERVICE], 'Expected the fast_memory service')
    # Every build defines the symbols (stock's addresses without SERVICE), so the profile always lists them.
    require(profile.get('data_symbols') == symbol_record() and
            all(any(b.start <= a < b.end for b in BLOCKS.values()) for a in SYMBOLS.values()), 'Unexpected data symbols')
    for patch, (block, site, form) in zip(found, expected):
        require(int(patch['address'], 16) == site and patch['length'] == FORMS[form] and patch.get('move') == block.name
                and patch.get('service') == SERVICE, 'Unexpected data-move edit site')
        opcode, value = decode(form, bytes.fromhex(patch['before']))
        require(block.start <= value < block.end, 'Data-move preimage outside its block')
        require(decode(form, bytes.fromhex(patch['after'])) == (opcode, value + block.delta),
                'Data-move edit must change only the immediate, by the block delta')


def fill_records(profile):
    """(target, bytes) of each loader zero-fill record the enabled moves add."""
    return [(b.to, b.end - b.start) for b in enabled(profile)]


def build_fills(profile, services):
    """The fill records a build adds after its module: the moves' fills exactly when the build
    has SERVICE, none otherwise (the old ranges stay zeroed by stock's own BSS fill)."""
    return fill_records(profile) if SERVICE in services else []


def symbols(profile, services):
    """The data symbols' values in a link with these services: where each stock address lives
    (moved only with SERVICE). Every link defines them, so SDK objects never change with it."""
    blocks = enabled(profile) if SERVICE in services else []

    def place(address):
        for b in blocks:
            address = b.moved(address)
        return address
    return {name: place(int(address, 16)) for name, address in profile.get('data_symbols', {}).items()}


def stock_with_moves(stock, profile):
    """Stock's bytes with the enabled moves' edits."""
    data = bytearray(stock)
    for p in edits(profile):
        at = int(p['file_offset'], 16)
        require(data[at:at + p['length']].hex() == p['before'], 'Data-move preimage mismatch')
        data[at:at + p['length']] = bytes.fromhex(p['after'])
    return bytes(data)


def scan(image, ranges):
    """Every constant in the loaded image pointing into one of the ranges: aligned
    data words (W), hi/lo halfword pairs of 64-bit forms (Q) and .H/.L halves of
    one register within 8 bytes (S). Returns [(kind, address, value)]."""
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


SOURCE_SUFFIXES = ('.cpp', '.hpp', '.h', '.in', '.inc', '.s', '.S')
# An integer literal in C, C++ or Blackfin assembly: any base, C++14 digit separators, any u/l suffix.
LITERAL = r"(?<![\w.'])(?:0[xX][0-9a-fA-F](?:'?[0-9a-fA-F])*|0[bB][01](?:'?[01])*|[0-9](?:'?[0-9])*)[uUlL]*(?![\w.'])"
# A constant expression: literals joined by + - | ^ * << (base plus offset, or a high half shifted, or
# multiplied by 0x10000, and or-ed, xor-ed or added to a low half), with parentheses. Evaluated whole, so
# 0x84ca9ba0 + 0x5a0 is seen as 0x84caa140.
EXPRESSION = re.compile(r'[(\s]*' + LITERAL + r'(?:[)\s]*(?:\+|-|\||\^|\*|<<)[(\s]*' + LITERAL + r')*[)\s]*')


def literal_value(text):
    """The value of one integer literal as LITERAL matches it (separators and suffixes dropped)."""
    t = text.replace("'", '').rstrip('uUlL')
    if t[:2] in ('0x', '0X'):
        return int(t[2:], 16)
    if t[:2] in ('0b', '0B'):
        return int(t[2:], 2)
    if len(t) > 1 and t[0] == '0':
        return int(t, 8) if set(t) <= set('01234567') else None   # 08: not a C literal
    return int(t)


def expression_value(text):
    """A constant expression as EXPRESSION matches it, evaluated as unsigned 32-bit; None if it is not one
    (unbalanced parentheses of the surrounding code are trimmed first)."""
    import ast
    source = re.sub(LITERAL, lambda m: str(literal_value(m.group(0))), text).strip()
    while source.count('(') > source.count(')') and source.startswith('('):
        source = source[1:].strip()
    while source.count(')') > source.count('(') and source.endswith(')'):
        source = source[:-1].strip()
    try:
        tree = ast.parse(source, mode='eval')
    except SyntaxError:
        return None
    allowed = (ast.Expression, ast.BinOp, ast.Constant, ast.Add, ast.Sub, ast.BitOr, ast.BitXor, ast.Mult, ast.LShift)
    if not all(isinstance(n, allowed) for n in ast.walk(tree)):
        return None
    return eval(compile(tree, '<expression>', 'eval')) & 0xffffffff


def raw_references(root=ROOT, blocks=None, named=True):
    """(file, line, text) of every place SDK source (sdk/) names an address inside a block
    other than through the data symbols: such a reference keeps reading the old range in a
    build with fast_memory. Found: an integer literal of any form (hex, decimal, octal,
    binary, digit separators, any u/l suffix) whose value is in a block; a constant
    expression of literals joined by + - | ^ * << whose value is in a block (a base plus an
    offset, a shifted high half or-ed with a low half); a block's high half shifted left by
    16 or multiplied by 0x10000 in C; a literal under unary minus or ~ whose result is in a
    block; and a `.H =` half, in any base or negative, that is a block's high half (in
    assembly, and in C and C++ inline assembly). Comments are not read.
    This is a heuristic for the literal forms above, not a proof: the rule is that block
    data is named only through the data symbols. Forms it does not find (none is in the
    tree): an address made at run time from a variable; in assembly, a high half built by a
    shift (R0 = 0x84ca (Z); R0 <<= 16), a `.H =` half written as an expression
    (P0.H = 0x84ca0000 >> 16) and data words holding the halves (.long 0xa140, 0x84ca); in C,
    a suffix on a shift count (0x84caU << 16U), the multiplication commuted (0x10000 * 0x84ca)
    and unary minus on a parenthesised literal (-(0x7b355ec0)).
    With `named`, an address named by its stock symbol (stock_<hex>, OPXY_STOCK(<hex>),
    runtime/StockSymbol.hpp) is one too: it keeps stock's address as well. `blocks` are any ranges with a
    start and an end (tests/test_stock_symbols.py scans all of stock's memory)."""
    blocks = list(BLOCKS.values()) if blocks is None else blocks
    inside = lambda v: v is not None and any(b.start <= v < b.end for b in blocks)
    high = lambda h: h is not None and any(b.start >> 16 <= h <= (b.end - 1) >> 16 for b in blocks)
    found = []
    for path in sorted((root / 'sdk').rglob('*')):
        rel = path.relative_to(root).as_posix()
        if not path.is_file() or path.suffix not in SOURCE_SUFFIXES:
            continue
        text = path.read_text(encoding='utf-8', errors='replace')
        # Comments are blanked (line count kept): they may name stock addresses freely.
        code = re.sub(r'//[^\n]*|/\*.*?\*/', lambda m: re.sub(r'[^\n]', ' ', m.group(0)), text, flags=re.S)
        line = lambda at: code.count('\n', 0, at) + 1
        assembly = path.suffix in ('.s', '.S', '.inc') or rel.endswith('.s.in')
        seen = set()

        def report(at, what):
            if (rel, line(at)) not in seen:
                seen.add((rel, line(at)))
                found.append((rel, line(at), what))

        for m in EXPRESSION.finditer(code):
            body = m.group(0).strip()
            if not body:
                continue
            at = m.start() + m.group(0).index(body)
            literals = list(re.finditer(LITERAL, body))
            if len(literals) > 1 and inside(expression_value(body)):
                report(at, body)
                continue
            hit = next((x for x in literals if inside(literal_value(x.group(0)))), None)
            if hit is not None:
                report(at + hit.start(), hit.group(0))
            elif not assembly and literals and high(literal_value(literals[0].group(0))) and \
                    re.match(r'[(\s]*' + LITERAL + r'[)\s]*(?:<<\s*16|\*\s*(?:0[xX]0*10000|65536)[uUlL]*)(?![\w.])', body):
                report(at, body)
        if not assembly:
            # A literal under unary minus or ~ (after an operator, a bracket or the start of a line).
            for m in re.finditer(r'(?:^|(?<=[=(,\[{;:?!&|^+*/%<>]))\s*([-~])\s*(' + LITERAL + ')', code, re.M):
                v = literal_value(m.group(2))
                if v is not None and inside((-v if m.group(1) == '-' else ~v) & 0xffffffff):
                    report(m.start(1), m.group(0).strip())
        # A `.H =` half, positive or negative: in assembly, and in inline assembly in C and C++.
        for m in re.finditer(r'\.[Hh]\s*=\s*(-?)\s*(' + LITERAL + ')', code):
            v = literal_value(m.group(2))
            if v is not None and high((-v if m.group(1) else v) & 0xffff):
                report(m.start(), m.group(0))
        if named:
            for m in re.finditer(r'(?<![\w.])(?:stock_|OPXY_STOCK\(\s*|OPXY_STOCK_AT\(\s*\w+\s*,\s*)([0-9a-f]{8})(?!\w)', code):
                if inside(int(m.group(1), 16)):
                    report(m.start(), m.group(0))
    return found


def write_profile(profile):
    data = json.dumps(profile, indent=2, ensure_ascii=False) + '\n'
    (ROOT / PROFILE).write_text(data, encoding='utf-8', newline='\n')
    digest = hashlib.sha256(data.encode('utf-8')).hexdigest()
    core = (ROOT / CORE).read_text(encoding='utf-8')
    core, n = re.subn(r"^export const PROFILE_SHA256 = '[0-9a-f]{64}';$", f"export const PROFILE_SHA256 = '{digest}';", core,
                      flags=re.MULTILINE)
    require(n == 1, 'Missing reviewed profile digest')
    (ROOT / CORE).write_text(core, encoding='utf-8', newline='\n')


def enable(stock, names):
    """Rewrite the profile's move edits, "data_moves" and "data_symbols" for these blocks."""
    profile = json.loads((ROOT / PROFILE).read_text(encoding='utf-8'))
    blocks = [BLOCKS[n] for n in names]
    check_blocks(blocks)
    records = ldr(stock)
    patches = [p for p in profile['patches'] if p['kind'] != 'move']
    for b in blocks:
        for site, form in b.sites:
            n = FORMS[form]
            offset = mapped_offset(records, site, n)
            before = stock[offset:offset + n]
            opcode, value = decode(form, before)
            require(b.start <= value < b.end, f'{site:#x} does not form an address in {b.name}')
            patches.append(dict(kind='move', name=f'{b.name}: {value:#010x} -> {value + b.delta:#010x}',
                                address=f'{site:#x}', file_offset=f'{offset:#x}', length=n, before=before.hex(),
                                after=encode(form, opcode, value + b.delta).hex(), move=b.name, service=SERVICE))
    profile['patches'] = patches
    profile['data_symbols'] = symbol_record()
    if names:
        profile['data_moves'] = [record(b) for b in blocks]
        profile['services'].setdefault(SERVICE, [SERVICE])
    else:
        profile.pop('data_moves', None)
        profile['services'].pop(SERVICE, None)
    write_profile(profile)


def main(argv=None):
    ap = argparse.ArgumentParser(prog='python -m tooling.data_moves', description=__doc__.split('\n')[0])
    sub = ap.add_subparsers(dest='command', required=True)
    on = sub.add_parser('enable', help='rewrite the profile for exactly these blocks (none: stock layout)')
    on.add_argument('--stock-os', type=Path, required=True)
    on.add_argument('blocks', nargs='*', choices=sorted(BLOCKS))
    sc = sub.add_parser('scan', help='constants in an os.ldr pointing into the enabled blocks\' old ranges')
    sc.add_argument('--image', type=Path, required=True)
    a = ap.parse_args(argv)
    if a.command == 'enable':
        enable(a.stock_os.read_bytes(), a.blocks)
        print('enabled:', ' '.join(a.blocks) or '(none)')
    else:
        profile = json.loads((ROOT / PROFILE).read_text(encoding='utf-8'))
        hits = scan(a.image.read_bytes(), [(b.start, b.end) for b in enabled(profile)])
        for kind, at, value in hits:
            print(f'{kind} {at:08x} {value:08x}')
        print(len(hits), 'hits')
        return 1 if hits else 0


if __name__ == '__main__':
    sys.exit(main())
