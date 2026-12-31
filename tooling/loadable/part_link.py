"""Open-XY loadable / part_link: a part linked apart from any base, and its relocations as fix-ups."""
from pathlib import Path
import struct

from ..formats import elf32, elf_sections, require
from ..l1_decode import ON_CHIP, loaded_constants
from ..rom_float import ROM_ROUTINES
from .xymod import (
    BASE_IMPORT, BASE_NUMBER, BASE_PART, BASE_REQUEST, CALL, EXPORT_NAMES, EXPORT_SYMBOLS, HIGH, LINE, LOW, MAX_FIXUPS,
    MAX_IMPORTS, SHARED, SYNTHETIC_NUMBERS, VOICES, WORD
)

# A part is linked against no base: every symbol in EXPORT_SYMBOLS gets a unique address
# within CALL reach of SYNTHETIC_LINK_ADDRESS (and + DELTA), so a file's bytes are the same
# whichever base it was built beside.
SYNTHETIC_EXPORT_BASE = 0x8d000100
SYNTHETIC_EXPORT_STRIDE = 0x10
SYNTHETIC_LINK_ADDRESS = 0x8d100000


def synthetic_exports():
    """Distinct, reachable synthetic addresses for every symbol in EXPORT_NAMES."""
    return [SYNTHETIC_EXPORT_BASE + SYNTHETIC_EXPORT_STRIDE * k for k in range(len(EXPORT_NAMES))]


def write_exports_object(directory, tools, execute, exports=None):
    """Assemble a symbols-only object defining every EXPORT_SYMBOLS entry at distinct
    addresses, which every part links against."""
    directory = Path(directory)
    exports = list(synthetic_exports() if exports is None else exports)
    require(len(exports) == len(EXPORT_SYMBOLS) and len(set(exports)) == len(exports),
            'Every export needs its own address')
    source = directory / 'exports.s'
    source.write_text(''.join(f'.globl {symbol}\n.set {symbol}, {addr:#x}\n'
                              for symbol, addr in zip(EXPORT_SYMBOLS, exports)), encoding='utf-8', newline='\n')
    obj = directory / 'exports.o'
    execute([tools['as'], '-mcpu=bf707', '-o', obj, source])
    return obj, exports


REQUEST_SECTIONS = (('.oxl_voices', VOICES), ('.oxl_shared', SHARED))
SLACK = 64  # per object: section alignment the link may add
DELTA = 0x13000  # the second link's distance: changes both halves of every address, and keeps the most alignment
R_LOW, R_HIGH, R_CALL, R_JUMP, R_WORD = 6, 7, 10, 13, 18


class OutsideExports(ValueError):
    """A machine that builds, but whose part needs a routine the export table doesn't have: it can't be a file yet."""


def referenced(data):
    """The symbols an object's relocations name. GCC declares a helper that it then expands in place, which leaves an
    undefined symbol that nothing refers to and no link resolves."""
    headers = [h for _at, h in elf_sections(data)]
    names = set()
    for h in headers:
        if h[1] == 4:
            symtab = headers[h[6]]
            strings = headers[symtab[6]][4]
            for pos in range(h[4], h[4] + h[5], 12):
                at = strings + struct.unpack_from('<I', data, symtab[4] + (struct.unpack_from('<I', data, pos + 4)[0] >> 8) * 16)[0]
                names.add(data[at:data.index(b'\0', at)].decode('ascii'))
    return names


def check_imports(m, bodies, part='audio', numbers=()):
    """A part may import only the export table's routines, and its own `numbers`. It reaches stock through the base alone, so no file holds a
    stock address, and one file serves every base of its interface version."""
    from ..runtime import symbols
    defined, wanted = set(), set()
    for data in bodies:
        own, imports = symbols(data)
        defined |= own
        wanted |= imports & referenced(data)
    outside = sorted(wanted - defined - set(EXPORT_NAMES) - set(numbers))
    if outside:
        raise OutsideExports(f'{m.id}: its {part} part imports {", ".join(outside)}, outside the export table')


def room(objects, object_memory):
    """A part's room (bytes, whole cache lines): what its objects' bytes place in memory, request
    blocks included, with slack for section alignment and, before a section aligned to more than a
    cache line, a gap of up to its alignment."""
    size = sum(sum(object_memory(data)) + SLACK + sum(
        align for _at, (_name, _kind, flags, _address, _offset, _size, _link, _info, align, _entry) in elf_sections(data)
        if flags & 2 and align > LINE) for data in objects)
    return -(-size // LINE) * LINE


SCRIPT = '''/* One loadable part, linked at {address:#x} (tooling/loadable/). */
OUTPUT_ARCH(bfin)
MEMORY {{ PLACE (rwx) : ORIGIN = {address:#x}, LENGTH = {room:#x} }}
SECTIONS {{
  .text : {{ *(.text .text.*) }} > PLACE
  __loadable_code_end = .;
  .rodata : ALIGN(4) {{ *(.rodata .rodata.* .data.rel.ro .data.rel.ro.*) }} > PLACE
  .data : ALIGN(4) {{ *(.data .data.* .sdata .sdata.*) }} > PLACE
  __loadable_image_end = .;
  .bss (NOLOAD) : ALIGN(4) {{ *(.bss .bss.[!~]* .sbss .sbss.* COMMON) }} > PLACE
  __loadable_end = .;
  .oxl_voices (NOLOAD) : ALIGN(4) {{ *(.bss.~oxl_voices) }} > PLACE
  .oxl_shared (NOLOAD) : ALIGN(4) {{ *(.bss.~oxl_shared) }} > PLACE
  .init_array : {{ *(.init_array .init_array.* .ctors .ctors.*) }}
  .fini_array : {{ *(.fini_array .fini_array.* .dtors .dtors.*) }}
  /DISCARD/ : {{ *(.comment .note* .eh_frame .eh_frame_hdr .gcc_except_table) }}
  ASSERT(SIZEOF(.init_array) == 0, "Static constructors are not run by the loader")
  ASSERT(SIZEOF(.fini_array) == 0, "Static destructors are not supported")
}}
'''
IMAGE_SECTIONS = ('.text', '.rodata', '.data')


def link_at(directory, tools, execute, name, objects, symbols_elf, address, room, keep_relocations=False, defines=None):
    """Link the body objects at `address`, with the absolute symbols of `defines`; the ELF's path."""
    directory = Path(directory)
    stem = f'{name}.{address:x}'
    script = directory / f'{stem}.ld'
    script.write_text(SCRIPT.format(address=address, room=room), encoding='utf-8')
    elf = directory / f'{stem}{".q" if keep_relocations else ""}.elf'
    execute([tools['ld'], *(['-q'] if keep_relocations else []), '-T', script, f'-Map={elf}.map',
             '--just-symbols', symbols_elf, '-o', elf,
             # An export the runtime defines itself under another name (sdk/abi/exports.json defined_by).
             *(f'--defsym={name}={symbol}' for name, symbol in zip(EXPORT_NAMES, EXPORT_SYMBOLS) if name != symbol),
             *(f'--defsym={symbol}={value:#x}' for symbol, value in (defines or {}).items()),
             *(Path(o) for o in objects)])
    return elf


def image_of(elf, address):
    """(image bytes, bss bytes, alignment, symbols) of a body linked at `address`."""
    data = Path(elf).read_bytes()
    sections, symbols = elf32(data)
    end, stop = symbols['__loadable_image_end']['value'], symbols['__loadable_end']['value']
    require(address <= end <= stop, 'Loadable image bounds out of order')
    image = bytearray(end - address)
    for section in IMAGE_SECTIONS:
        s = sections.get(section)
        if s and s['size']:
            require(address <= s['address'] and s['address'] + s['size'] <= end, 'Loadable section outside its image')
            image[s['address'] - address:s['address'] - address + s['size']] = s['data']
    align = max([h[8] for _at, h in elf_sections(data) if h[2] & 2 and h[5]] + [4])
    return bytes(image), stop - end, align, symbols


def data_places(elf, address, size):
    """The data symbols of a part's image of `size` bytes linked at `address` (link_at's ELF): [name, image offset,
    bytes] of each OBJECT symbol in an allocated, initialized, non-executable section, local ones included, which a
    site bundle may leave out (tooling/site_bundle.py leave_out_packages)."""
    data = Path(elf).read_bytes()
    headers = [h for _at, h in elf_sections(data)]
    out = []
    for table in (h for h in headers if h[1] == 2):
        strings = headers[table[6]][4]
        for pos in range(table[4], table[4] + table[5], 16):
            name_at, value, length, info, _other, index = struct.unpack_from('<IIIBBH', data, pos)
            if info & 15 != 1 or not length or not 0 < index < len(headers):
                continue
            kind, flags = headers[index][1:3]
            if kind == 1 and flags & 2 and not flags & 4 and address <= value and value + length <= address + size:
                name = data[strings + name_at:data.index(b'\0', strings + name_at)].decode('ascii')
                out.append([name, value - address, length])
    return sorted(out, key=lambda p: (p[1], p[0]))


def relocations(elf):
    """(address, kind, value, symbol, addend) of each relocation `ld -q` kept against the image's sections."""
    data = Path(elf).read_bytes()
    headers = [h for _at, h in elf_sections(data)]
    names = data[headers[struct.unpack_from('<H', data, 50)[0]][4]:]
    text = lambda table, at: table[at:table.index(b'\0', at)].decode('ascii')
    result = []
    for h in headers:
        if h[1] != 4 or not h[5]:
            continue
        target = headers[h[7]]
        if text(names, target[0]) not in IMAGE_SECTIONS:
            continue
        symtab = headers[h[6]]
        strings = data[headers[symtab[6]][4]:]
        require(h[9] == 12 and h[5] % 12 == 0 and symtab[1] == 2, 'Invalid loadable relocation table')
        for pos in range(h[4], h[4] + h[5], 12):
            offset, info, addend = struct.unpack_from('<IIi', data, pos)
            name, value = struct.unpack_from('<2I', data, symtab[4] + (info >> 8) * 16)
            result.append((offset, info & 255, (value + addend) & 0xffffffff, text(strings, name), addend & 0xffffffff))
    return result


def check_addresses(name, linked, address, symbols, relocated):
    """Refuse a part whose code holds an address in the chip's memory or of its boot ROM's routines as a number. Another OS has other things there, and no
    base can correct a number inside a file: an import (sdk/abi/exports.json) is the base's to bind. `relocated`: where
    the linker put an address. Data is not read: a table of a sound holds any number."""
    functions = {s['value']: n for n, s in sorted(symbols.items(), reverse=True) if s.get('type') == 2}
    code = linked[:max(0, symbols['__loadable_code_end']['value'] - address)]
    for at, value in loaded_constants(code, address, functions, relocated):
        if any(low <= value < high for low, high in (*ON_CHIP, ROM_ROUTINES)):
            start = max((f for f in functions if f <= at), default=None)
            place = f'{functions[start]}+{at - start:#x}' if start is not None else f'{at - address:#x}'
            memory, instead = (
                ('boot ROM', 'a machine reaches the ROM\'s float routines with romFloat (docs/api.md)')
                if ROM_ROUTINES[0] <= value < ROM_ROUTINES[1] else
                ('memory', f'SDK code names stock\'s memory by its symbol (OPXY_STOCK({value:08x}), listed in sdk/abi/exports.json)'))
            raise ValueError(
                f'{name}: {place} holds the number {value:#010x}, an address in the chip\'s {memory}. A file must work on every '
                f'base of its interface: {instead}. If it is a number of the sound, add 0x10000 to it')


def call_target(image, offset, at):
    """Where the 32-bit CALL or JUMP.L at image[offset] (placed at `at`) goes, or None."""
    first, low = struct.unpack_from('<HH', image, offset)
    if first & 0xff00 not in (0xe200, 0xe300):
        return None
    field = (first & 0xff) << 16 | low
    field -= 1 << 24 if field & 1 << 23 else 0
    return (at + offset + 2 * field) & 0xffffffff


def encode_call(image, offset, at, target):
    """Rewrite the CALL/JUMP.L at image[offset] (placed at `at`) for `target`; False when it
    is not one or `target` is beyond its reach (signed 24-bit half-words: -16 MiB to
    +16 MiB - 2)."""
    first = struct.unpack_from('<H', image, offset)[0]
    distance = (target - (at + offset)) & 0xffffffff
    distance -= 1 << 32 if distance & 1 << 31 else 0
    if first & 0xff00 not in (0xe200, 0xe300) or distance & 1 or not -(1 << 24) <= distance < 1 << 24:
        return False
    field = (distance >> 1) & 0xffffff
    struct.pack_into('<HH', image, offset, first & 0xff00 | field >> 16, field & 0xffff)
    return True


def section_headers(elf):
    """{name: section header tuple} of an ELF file."""
    data = Path(elf).read_bytes()
    headers = [h for _at, h in elf_sections(data)]
    names = data[headers[struct.unpack_from('<H', data, 50)[0]][4]:]
    return {names[h[0]:names.index(b'\0', h[0])].decode('ascii'): h for h in headers}


def request_blocks(elf):
    """[(purpose, start, bytes, alignment)] of the request sections a part links, in order."""
    headers = section_headers(elf)
    return [(purpose, headers[name][3], headers[name][5], max(4, headers[name][8]))
            for name, purpose in REQUEST_SECTIONS if name in headers and headers[name][5]]


def link_part(directory, tools, execute, name, objects, symbols_elf, address, room, entries, numbers=None):
    """The audio part: its image with every fix-up site cleared, its fix-ups (offset, kind,
    base, index, addend), imports (ordinals), request blocks (purpose, bytes, alignment) and
    entry offsets; with the image and blocks as linked at `address`. An import is known by its
    symbol, so a part may reach past one (stock's data) into its neighbour's addresses. `numbers`:
    the machine's number symbols, each GIVEN_NUMBER or GIVEN_PAGE where the device gives it, or a constant (a stock page) as
    a tuple of one."""
    given = {symbol: which for symbol, which in (numbers or {}).items() if type(which) is int}
    constant = set(numbers or {}) - set(given)
    defines = {symbol: SYNTHETIC_NUMBERS[which] if type(which) is int else which[0] for symbol, which in (numbers or {}).items()}
    first = link_at(directory, tools, execute, name, objects, symbols_elf, address, room, keep_relocations=True, defines=defines)
    linked_elf = link_at(directory, tools, execute, name, objects, symbols_elf, address, room, defines=defines)
    moved_elf = link_at(directory, tools, execute, name, objects, symbols_elf, address + DELTA, room, defines=defines)
    linked, bss, align, symbols = image_of(linked_elf, address)
    moved, bss2, align2, _ = image_of(moved_elf, address + DELTA)
    blocks, blocks2 = request_blocks(linked_elf), request_blocks(moved_elf)
    require(len(moved) == len(linked) and bss2 == bss and align2 == align and
            [(p, s + DELTA, n, a) for p, s, n, a in blocks] == blocks2, f'{name}: layout depends on the address')
    ordinals = {symbol: ordinal for ordinal, symbol in enumerate(EXPORT_NAMES)}
    stop = address + len(linked) + bss
    image, covered, fixups, imports = bytearray(linked), set(), [], []
    placed = relocations(first)
    check_addresses(name, linked, address, symbols, {site for site, *_ in placed})
    for site, kind, value, symbol, past in placed:
        call = kind in (R_CALL, R_JUMP)
        offset = site - address - (2 if call else 0)  # a call's relocation names its second half-word
        width = 2 if kind in (R_LOW, R_HIGH) else 4
        if not 0 <= offset <= len(image) - width:
            continue
        changed = linked[offset:offset + width] != moved[offset:offset + width]
        if kind not in (R_WORD, R_LOW, R_HIGH, R_CALL, R_JUMP):
            require(not changed and symbol not in ordinals and symbol not in given,
                    f'{name}: relocation kind {kind} at {offset:#x} depends on the address')
            continue
        if call and address <= value < address + len(linked):
            continue  # a branch within the part
        if symbol in constant:
            continue
        block = next((k for k, (_p, start, size, _a) in enumerate(blocks) if start <= value <= start + size), None)
        if symbol in ordinals:
            if ordinals[symbol] not in imports:
                imports.append(ordinals[symbol])
            base, index, addend = BASE_IMPORT, imports.index(ordinals[symbol]), past
        elif symbol in given:
            base, index, addend = BASE_NUMBER, given[symbol], past
        elif address <= value <= stop:
            base, index, addend = BASE_PART, 0, value - address
        elif block is not None:
            base, index, addend = BASE_REQUEST, block, value - blocks[block][1]
        else:
            raise ValueError(f'{name}: the address {value:#x} at {offset:#x} is outside the part, its requests '
                             'and the export table')
        require(not covered & set(range(offset, offset + width)), f'{name}: overlapping fix-ups at {offset:#x}')
        covered.update(range(offset, offset + width))
        if kind == R_WORD:
            require(struct.unpack_from('<I', linked, offset)[0] == value, f'{name}: unexpected address word at {offset:#x}')
            struct.pack_into('<I', image, offset, 0)
            fixups.append((offset, WORD, base, index, addend))
        elif kind in (R_LOW, R_HIGH):
            half = struct.unpack_from('<H', linked, offset)[0]
            require(half == (value & 0xffff if kind == R_LOW else value >> 16) and offset % 2 == 0,
                    f'{name}: unexpected address half at {offset:#x}')
            struct.pack_into('<H', image, offset, 0)
            fixups.append((offset, LOW if kind == R_LOW else HIGH, base, index, addend))
        else:
            require(call_target(linked, offset, address) == value and offset % 2 == 0, f'{name}: unexpected call at {offset:#x}')
            struct.pack_into('<HH', image, offset, struct.unpack_from('<H', linked, offset)[0] & 0xff00, 0)
            fixups.append((offset, CALL, base, index, addend))
    stray = [i for i in range(len(image)) if linked[i] != moved[i] and i not in covered]
    require(not stray, f'{name}: {len(stray)} bytes depend on the address without a fix-up (first {stray[:1]})')
    require(len(fixups) <= MAX_FIXUPS, f'{name}: too many fix-ups')
    require(len(imports) <= MAX_IMPORTS, f'{name}: too many imports')
    offsets = [symbols[e]['value'] - address for e in entries]
    require(all(0 <= o < len(linked) and o % 2 == 0 for o in offsets), f'{name}: an entry outside its image')
    return dict(image=bytes(image), linked=linked, address=address, bss=bss, align=max(align, LINE), symbols=symbols,
                fixups=fixups,
                imports=imports, requests=[(p, n, a) for p, _s, n, a in blocks], block_starts=[s for _p, s, _n, _a in blocks],
                entries=offsets)
