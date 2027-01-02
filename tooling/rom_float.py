"""ROM float (SDK 1.34, docs/api.md#rom-float): a machine declaring "romFloat": 1 has its
single-precision float operations and four maths functions served by the chip's boot ROM.

The build renames the references in that machine's own objects (rename_imports) to the
entries of sdk/platform/blackfin/rom_float.s, which jump to the ROM addresses the profile's
boot_rom record gives (check_profile). Other machines' objects, and every build without such
a machine, are unchanged: their float operations stay libgcc's, and they have no libm.
The browser builder links the renamed objects the native build made, with the same unit and
the same addresses (its kit's definitions). The browser preview uses wasm's float and links
sdk/host/FloatMaths.cpp for the functions; host builds use the host's float and <math.h>.
"""
import re
import struct

from .formats import elf_sections, require

KEY = 'romFloat'
SERVICE = 'rom_float'
UNIT = 'rom_float'
SOURCE = 'sdk/platform/blackfin/rom_float.s'
# The routines, by the C names the compiler calls (the float helpers) or a machine calls (the
# maths functions), in the unit's order.
OPERATIONS = ('__addsf3', '__subsf3', '__mulsf3', '__divsf3', '__floatsisf', '__floatunsisf',
              '__fixsfsi', '__fixunssfsi')
FUNCTIONS = ('sqrtf', 'sinf', 'logf', 'log10f')
ROUTINES = OPERATIONS + FUNCTIONS
# The routines lie in the boot ROM's first 256 KiB page, [0x04000000, 0x04040000), of the
# two read-only 256 KiB pages stock maps there.
ROM_PAGE_START, ROM_PAGE_END = 0x04000000, 0x04040000
# The part of it that holds them. A sound's numbers are common near the page's start (2^26), not here.
ROM_ROUTINES = (0x0401a000, 0x04022000)


def stem(name):
    return name.lstrip('_')


def entry(name):
    """The unit's entry for a routine: what a declaring machine's references become."""
    return 'opxy_rom_' + stem(name)


def address_symbol(name):
    """The absolute symbol the link defines as a routine's ROM address."""
    return 'opxy_boot_rom_' + stem(name)


# A machine object's ELF name for each routine (C names take a leading underscore) -> its entry.
RENAMES = {'_' + name: entry(name) for name in ROUTINES}


def declares(definition):
    """Whether a machine asks for ROM float (resources.romFloat, SDK 1.34)."""
    return definition['resources'].get(KEY, 0) == 1


def users(machines):
    return [m for m in machines if declares(m.definition)]


def check_profile(profile):
    """The profile's boot_rom record: one even address inside the ROM for each routine, its
    vendor name and its measured stack, and the rom_float service used by romFloat alone."""
    record = profile.get('boot_rom')
    require(isinstance(record, dict) and set(record) == {'chip', 'revisions', 'map', 'routines'} and
            isinstance(record['chip'], str) and isinstance(record['map'], str) and
            isinstance(record['revisions'], list) and all(isinstance(r, str) for r in record['revisions']) and
            isinstance(record['routines'], dict) and tuple(record['routines']) == ROUTINES,
            'The profile has no boot_rom record for every ROM float routine')
    addresses = []
    for name, routine in record['routines'].items():
        require(isinstance(routine, dict) and set(routine) == {'address', 'vendor', 'stack_bytes'} and
                isinstance(routine['address'], str) and re.fullmatch(r'0x[0-9a-f]{8}', routine['address']) and
                isinstance(routine['vendor'], str) and
                type(routine['stack_bytes']) is int and 0 <= routine['stack_bytes'] <= 256 and
                routine['stack_bytes'] % 4 == 0, f'Invalid boot_rom routine {name}')
        address = int(routine['address'], 16)
        require(ROM_PAGE_START <= address < ROM_PAGE_END and address % 2 == 0, f'{name}: not a ROM address')
        addresses.append(address)
    require(len(set(addresses)) == len(addresses), 'Two ROM float routines share an address')
    require(profile['services'].get(SERVICE) == [KEY], 'Expected the rom_float service, used by romFloat')


def definitions(profile):
    """The ROM addresses a build with a declaring machine links (address_symbol -> address)."""
    return {address_symbol(name): int(routine['address'], 16)
            for name, routine in profile['boot_rom']['routines'].items()}


def stack_bytes(profile):
    """Each entry's stack, as the audio stack bound counts it: its routine's measured depth."""
    return {entry(name): routine['stack_bytes'] for name, routine in profile['boot_rom']['routines'].items()}


def rename_imports(data):
    """A machine object whose undefined references to the routines name their entries instead.

    The object keeps every section's bytes and index; its symbol table's string table is copied
    to the end of the file with the entries' names appended, and only those undefined symbols'
    name offsets change. An object that defines one of the routines itself is refused: its
    calls would no longer reach its own definition."""
    sections = elf_sections(data)
    tables = [(at, h) for at, h in sections if h[1] == 2]
    require(len(tables) == 1, 'Expected one object symbol table')
    _at, table = tables[0]
    strings_at, strings = sections[table[6]]
    require(strings[1] == 3 and strings[4] + strings[5] <= len(data), 'Invalid object string table')
    text = data[strings[4]:strings[4] + strings[5]]
    renamed = []
    for symbol in range(table[4], table[4] + table[5], 16):
        offset, _value, _size, info, _other, section = struct.unpack_from('<IIIBBH', data, symbol)
        end = text.find(b'\0', offset)
        require(offset < len(text) and end >= offset, 'Object symbol name outside string table')
        name = text[offset:end].decode('latin-1')  # any bytes; only ASCII names match
        if name in RENAMES and info >> 4 in (1, 2):
            require(not section, f'The object defines {name[1:]} itself, which ROM float replaces')
            renamed.append((symbol, RENAMES[name]))
    if not renamed:
        return data
    out = bytearray(data)
    added, offsets = bytearray(), {}
    for name in sorted({target for _symbol, target in renamed}):
        offsets[name] = len(text) + len(added)
        added += name.encode('ascii') + b'\0'
    for symbol, target in renamed:
        struct.pack_into('<I', out, symbol, offsets[target])
    struct.pack_into('<II', out, strings_at + 16, len(out), len(text) + len(added))
    return bytes(out + text + added)


def require_declared(output):
    """A link that failed on one of the maths functions says how to get them, rather than with
    ld's undefined-reference message alone: no build has a maths library without romFloat."""
    missing = [name for name in FUNCTIONS
               if re.search(r"undefined (?:reference to|symbol) [`']_?%s'" % name, output or '')]
    require(not missing, f"{', '.join(missing)}: only a machine declaring \"romFloat\": 1 in its resources has "
                         "these, from its C++ (docs/api.md#rom-float; native routines and extensions cannot); a build has no maths library otherwise")
