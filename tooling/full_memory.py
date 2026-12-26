"""Full-memory layout for OP-XY 1.2.1: moves stock SDRAM code and data to low SDRAM and
combines the main heap, sample pool and C-library heap into one unified ~220 MiB pool per
processor that starts immediately after the linked Open-XY module (64 KiB aligned).

Every stock SDRAM address in the SDK is a link-time symbol (`stock_<hex>`), so the same
compiled machine objects link for standard, expanded and full memory. This module holds the
Python side of the base-image relocation and profile translation; `builder/core.mjs` carries
its JavaScript twin and `tests/test_full_memory.py` verifies that both agree byte for byte.
"""
import base64
import copy
import functools
import json
import struct
from pathlib import Path

from . import stock_tables
from .formats import header, ldr, mapped_offset, require, sha
from .pipeline import ROOT, read

SERVICE = 'full_memory'
PROFILE = 'profiles/opxy-1.2.1-full-memory.json'
FULL_SCRIPT = 'opxy-1.2.1-full-memory.ld'
UNITS = ('shared_pool', 'shared_pool_hooks')
# Fixed 8-byte slot in the unused 256 KiB gap [0x800c0000, 0x80100000) holding the temporary
# project-conversion buffer pointers while a legacy project is being converted.
CONVERT_SLOT_A = 0x800c0000
CONVERT_SLOT_B = 0x800c0004
# Pinned SHA-256 of profiles/opxy-1.2.1-full-memory.json (shared with builder/core.mjs).
MAP_SHA256 = 'b22be6b02a05ea1a94048205ea66ed44af05f503f9b22505628e83e89319ae44'


def encode_offsets(offsets):
    """Delta-encoded unsigned LEB128 base64 string of sorted non-negative integer offsets."""
    out = bytearray()
    prev = 0
    for value in sorted(offsets):
        require(value >= prev, 'Offsets must be sorted and non-negative')
        delta = value - prev
        prev = value
        while delta >= 0x80:
            out.append((delta & 0x7f) | 0x80)
            delta >>= 7
        out.append(delta)
    return base64.b64encode(bytes(out)).decode('ascii')


def decode_offsets(encoded):
    """Decode an encode_offsets() string back into a sorted list of integer offsets."""
    raw = base64.b64decode(encoded.encode('ascii'))
    out = []
    prev = 0
    shift = 0
    delta = 0
    for byte in raw:
        delta |= (byte & 0x7f) << shift
        if byte & 0x80:
            shift += 7
        else:
            prev += delta
            out.append(prev)
            delta = 0
            shift = 0
    require(shift == 0, 'Truncated varint in full-memory map')
    return out


@functools.lru_cache(maxsize=1)
def load_map():
    """Load and verify the reviewed full-memory relocation map for OP-XY 1.2.1."""
    path = ROOT / PROFILE
    raw = read(path)
    if MAP_SHA256 is not None:
        require(sha(raw) == MAP_SHA256, 'Reviewed full-memory map changed')
    data = json.loads(raw)
    require(data.get('schema') == 1 and data.get('id') == 'opxy-1.2.1', 'Invalid full-memory map')
    return data


def parsed_ranges(full_map):
    """List of (old_lo, old_hi, new_lo) integer tuples from `full_map`."""
    return [(int(lo, 16), int(hi, 16), int(nlo, 16)) for lo, hi, nlo in full_map['ranges']]


def translate_address(ranges, address):
    """Translate a stock virtual address through `ranges`, or leave it unchanged if outside."""
    for lo, hi, nlo in ranges:
        if lo <= address < hi:
            return address - lo + nlo
    return address


def place_for(profile):
    """Address translation function for `profile`: identity unless full-memory is active."""
    fm = profile.get(SERVICE)
    if not fm:
        return lambda address: address
    ranges = parsed_ranges(fm)
    return lambda address: translate_address(ranges, address)


def table_addresses(profile):
    """(effect_records, engine_records, screen_slots) for `profile`."""
    fm = profile.get(SERVICE)
    end = fm['table_end'] if fm else profile['module_base'] + profile['reserved_bytes']
    delta = end - stock_tables.RESERVATION_END
    return (stock_tables.EFFECT_RECORDS + delta,
            stock_tables.ENGINE_RECORDS + delta,
            stock_tables.SCREEN_SLOTS + delta)


def ring_home(profile):
    """The l2_loader debug-log ring home address for `profile`."""
    fm = profile.get(SERVICE)
    if fm:
        return fm['ring_home']
    from . import l2_loader
    return l2_loader.RING_HOME


def pool_layout(profile, allocated, hot_bytes=0):
    """Dynamic (pool_base, pool_size) immediately after the linked module (+ optional hot_code home)."""
    fm = profile[SERVICE]
    end = profile['module_base'] + allocated + hot_bytes
    align = fm['pool_align']
    pool_base = (end + align - 1) & ~(align - 1)
    boot_base = fm.get('bootloader_base')
    if boot_base is not None:
        require(pool_base <= boot_base,
                f'Module end {pool_base:#x} reaches the stock bootloader at {boot_base:#x}')
    pool_size = fm['pool_end'] - pool_base
    require(pool_size >= fm['guarantee_bytes'],
            f'Module leaves only {pool_size} bytes for the unified pool '
            f'(need at least {fm["guarantee_bytes"]} bytes for the OS)')
    return pool_base, pool_size


def apply_pool_patches(patches, pool_base, pool_size):
    """Update the dynamic pool_base and pool_size immediates in `patches` (in place on copies)."""
    out = []
    base_seen = 0
    size_seen = 0
    for patch in patches:
        entry = copy.deepcopy(patch)
        if entry.get('pool') == 'base':
            opcode, _ = stock_tables.decode('imm32', bytes.fromhex(entry['after']))
            entry['after'] = _encode_imm32(opcode, pool_base).hex()
            base_seen += 1
        elif entry['kind'] == 'heap':
            opcode, _ = stock_tables.decode('imm32', bytes.fromhex(entry['before']))
            entry['after'] = _encode_imm32(opcode, pool_size).hex()
            size_seen += 1
        out.append(entry)
    require(base_seen == 1 and size_seen == 2, 'Unexpected full-memory pool patches')
    return out


def sized_profile(profile, patch_profile, allocated, hot_bytes=0):
    """Derive build-sized (profile, patch_profile, pool_base, pool_size) for dynamic full memory."""
    if not profile.get(SERVICE):
        return profile, patch_profile, None, None
    pool_base, pool_size = pool_layout(profile, allocated, hot_bytes)
    sized = copy.deepcopy(profile)
    sized[SERVICE]['pool_base'] = pool_base
    sized[SERVICE]['pool_size'] = pool_size
    sized['patches'] = apply_pool_patches(sized['patches'], pool_base, pool_size)
    sized_patch = copy.deepcopy(patch_profile)
    sized_patch[SERVICE]['pool_base'] = pool_base
    sized_patch[SERVICE]['pool_size'] = pool_size
    sized_patch['patches'] = apply_pool_patches(sized_patch['patches'], pool_base, pool_size)
    return sized, sized_patch, pool_base, pool_size


def expand_heap_fill(image, profile, pool_base):
    """If a large full-memory module extends past the 20 MiB stock zero-fill, grow that fill record in place."""
    fm = profile.get(SERVICE)
    if not fm or pool_base is None:
        return image
    fill_target = fm['heap_fill_target']
    needed = pool_base - fill_target
    if needed <= profile['heap_fill_bytes']:
        return image
    blocks = ldr(image)
    matches = [b for b in blocks if b['fill'] and b['target'] == fill_target and b['argument'] == 0]
    require(len(matches) == 1, 'Expected single full-memory zero-fill block')
    blk = matches[0]
    out = bytearray(image)
    out[blk['offset']:blk['offset'] + 16] = header(blk['code'] & 0xffff, fill_target, needed, 0)
    return bytes(out)


def apply_base(stock, full_map=None):
    """Relocate decrypted stock OS 1.2.1 into the full-memory moved base image (builder/core.mjs
    applyFullMemoryBase). Splits the BSS zero-fill around the freed 11 MiB project-conversion
    buffers, rewrites all audited hilo/u32 references, relocates moved LDR block targets and
    redirects the 20 MiB heap fill to the module reservation's base."""
    full_map = load_map() if full_map is None else full_map
    require(sha(stock) == full_map['stock_sha256'] and len(stock) == full_map['stock_bytes'],
            'Expected exact decrypted stock OP-XY 1.2.1')
    ranges = parsed_ranges(full_map)
    hilo = decode_offsets(full_map['hilo'])
    u32 = decode_offsets(full_map['u32'])
    fill_u32 = {int(a, 16) for a in full_map.get('fill_u32', ())}
    split_lo = int(full_map['split']['address'], 16)
    split_hi = int(full_map['split']['end'], 16)
    heap_fill_old = int(full_map['heap_fill_old'], 16)
    heap_fill_target = full_map['heap_fill_target']

    blocks = ldr(stock)
    patched = bytearray(stock)

    # 1. Patch all audited hilo (2x uint16 big-word order) and u32_le references in place
    # using stock virtual addresses before any block target moves.
    for addr in hilo:
        offset = mapped_offset(blocks, addr, 4)
        hi, lo = struct.unpack_from('<2H', patched, offset)
        old_val = (hi << 16) | lo
        new_val = translate_address(ranges, old_val)
        require(new_val != old_val, f'Unmoved hilo target {old_val:#x} at {addr:#x}')
        struct.pack_into('<2H', patched, offset, (new_val >> 16) & 0xffff, new_val & 0xffff)
    for addr in u32:
        offset = mapped_offset(blocks, addr, 4)
        (old_val,) = struct.unpack_from('<I', patched, offset)
        new_val = translate_address(ranges, old_val)
        require(new_val != old_val, f'Unmoved u32 target {old_val:#x} at {addr:#x}')
        struct.pack_into('<I', patched, offset, new_val)

    # 2. Rebuild LDR stream: split the BSS zero-fill around [split_lo, split_hi), translate
    # moved block targets and pointer-fill arguments, redirect the heap fill to module_base,
    # and recompute headers.
    out = bytearray()
    split_done = False
    heap_done = False
    fill_done = set()
    for index, blk in enumerate(blocks):
        flags = blk['code'] & 0xffff
        target, count, arg = blk['target'], blk['count'], blk['argument']
        is_ignore = bool(flags & 0x0010)
        is_fill = blk['fill']
        payload = bytes(patched[blk['offset'] + 16:blk['offset'] + 16 + blk['stored']])

        if is_fill and target in fill_u32:
            new_arg = translate_address(ranges, arg)
            require(new_arg != arg, f'Unmoved fill argument {arg:#x} at {target:#x}')
            arg = new_arg
            fill_done.add(target)

        if is_fill and count and target <= split_lo and target + count >= split_hi:
            require(not split_done, 'Duplicate split BSS block')
            split_done = True
            pieces = [(target, split_lo - target), (split_hi, (target + count) - split_hi)]
            for pt, pc in pieces:
                nt = translate_address(ranges, pt)
                require(nt != pt, f'Split block target {pt:#x} not moved')
                out.extend(header(flags, nt, pc, arg))
            continue

        if is_fill and count and target == heap_fill_old:
            require(not heap_done, 'Duplicate heap fill block')
            heap_done = True
            out.extend(header(flags, heap_fill_target, count, arg))
            continue

        if not is_ignore and count:
            nt = translate_address(ranges, target)
            if nt != target:
                # Verify whole block stays inside the matching range.
                matched = next((lo, hi, nlo) for lo, hi, nlo in ranges if lo <= target < hi)
                require(target + count <= matched[1], f'LDR block {index} straddles range')
                target = nt

        out.extend(header(flags, target, count, arg))
        if not is_fill:
            out.extend(payload)

    require(split_done and heap_done and fill_done == fill_u32,
            'Expected split BSS, heap fill and pointer fill blocks not found')
    # Update FIRST header's length-bound argument (total_bytes - 16) and checksum.
    first = blocks[0]
    first_flags = first['code'] & 0xffff
    out[:16] = header(first_flags, first['target'], 0, len(out) - 16)
    result = bytes(out)
    if full_map.get('base_sha256'):
        require(sha(result) == full_map['base_sha256'] and len(result) == full_map['base_bytes'],
                'Full-memory moved base image hash mismatch')
    return result


def _translate_bytes(address, data, ranges, hilo_set, u32_set):
    """Apply the base image's hilo/u32 relocations to a stock patch's `before` bytes."""
    buf = bytearray(data)
    end = address + len(buf)
    for pos in range(address, end - 3, 2):
        rel = pos - address
        if pos in hilo_set:
            hi, lo = struct.unpack_from('<2H', buf, rel)
            nv = translate_address(ranges, (hi << 16) | lo)
            struct.pack_into('<2H', buf, rel, (nv >> 16) & 0xffff, nv & 0xffff)
        if pos in u32_set:
            (ov,) = struct.unpack_from('<I', buf, rel)
            nv = translate_address(ranges, ov)
            struct.pack_into('<I', buf, rel, nv)
    return bytes(buf)


def _encode_imm32(opcode, value):
    return struct.pack('<4H', opcode, (value >> 16) & 0xffff, value & 0xffff, 0)


def _translate_patch(patch, ranges, hilo_set, u32_set, split_offset):
    """Translate one stock-addressed patch into its moved-base address, offset and preimage."""
    addr = int(patch['address'], 16)
    off = int(patch['file_offset'], 16)
    before = bytes.fromhex(patch['before'])
    moved_addr = translate_address(ranges, addr)
    moved_off = off + (16 if off > split_offset else 0)
    moved_before = _translate_bytes(addr, before, ranges, hilo_set, u32_set)
    out = copy.deepcopy(patch)
    out['address'] = f'{moved_addr:#x}'
    out['file_offset'] = f'{moved_off:#x}'
    out['before'] = moved_before.hex()
    return out


def full_profile(profile, full_map=None):
    """Derive the full-memory profile from the reviewed stock profile (builder/core.mjs fullProfile)."""
    full_map = load_map() if full_map is None else full_map
    require(profile['stock_sha256'] == full_map['stock_sha256'], 'Full-memory map does not match profile')
    ranges = parsed_ranges(full_map)
    hilo_set = set(decode_offsets(full_map['hilo']))
    u32_set = set(decode_offsets(full_map['u32']))
    split_offset = int(full_map['split']['offset'], 16)

    derived = copy.deepcopy(profile)
    derived.pop('experimental_memory', None)
    derived['stock_sha256'] = full_map['base_sha256']
    derived['stock_bytes'] = full_map['base_bytes']
    derived['stock_records'] = profile['stock_records'] + 1
    derived['module_base'] = full_map['module_base']
    derived['reserved_bytes'] = full_map['reserved_bytes']
    derived['table_bytes'] = 0  # relocated stock tables live below module_base at [table_end - 16 KiB, table_end)
    derived['heap_fill_base'] = full_map['heap_fill_target']
    derived['heap_fill_bytes'] = profile['heap_fill_bytes']
    derived[SERVICE] = dict(
        stock_sha256=full_map['stock_sha256'],
        stock_bytes=full_map['stock_bytes'],
        base_sha256=full_map['base_sha256'],
        base_bytes=full_map['base_bytes'],
        ranges=full_map['ranges'],
        split_offset=split_offset,
        table_end=full_map['table_end'],
        heap_fill_target=full_map['heap_fill_target'],
        pool_align=full_map['pool_align'],
        pool_end=full_map['pool_end'],
        guarantee_bytes=full_map['guarantee_bytes'],
        bootloader_base=full_map['bootloader_base'],
        ring_home=full_map['ring_home'],
    )
    derived.setdefault('services', {})[SERVICE] = [SERVICE]

    default_pool_size = full_map['pool_end'] - full_map['module_base']
    table_delta = full_map['table_end'] - stock_tables.RESERVATION_END
    relocated_tables = {stock_tables.EFFECT_RECORDS, stock_tables.ENGINE_RECORDS, stock_tables.SCREEN_SLOTS}
    new_ring_home = full_map['ring_home']

    patches = []
    for patch in profile['patches']:
        moved = _translate_patch(patch, ranges, hilo_set, u32_set, split_offset)
        if patch['kind'] == 'heap':
            opcode, _ = stock_tables.decode('imm32', bytes.fromhex(patch['before']))
            moved['after'] = _encode_imm32(opcode, default_pool_size).hex()
        elif patch['kind'] == 'table' and patch['length'] == 8:
            opcode, value = stock_tables.decode('imm32', bytes.fromhex(patch['after']))
            if value in relocated_tables:
                moved['after'] = _encode_imm32(opcode, value + table_delta).hex()
        elif patch['kind'] == 'limit' and patch.get('service') == 'l2_loader' and patch.get('build') is True:
            opcode, _ = stock_tables.decode('imm32', bytes.fromhex(patch['before']))
            moved['after'] = _encode_imm32(opcode, new_ring_home).hex()
        patches.append(moved)

    for patch in full_map['patches']:
        patches.append(_translate_patch(patch, ranges, hilo_set, u32_set, split_offset))

    derived['patches'] = patches

    # Translate data_symbols, data_moves and hot_code facts through ranges.
    if 'data_symbols' in derived:
        derived['data_symbols'] = {
            name: f'{translate_address(ranges, int(addr, 16)):#x}'
            for name, addr in derived['data_symbols'].items()
        }
    if 'data_moves' in derived:
        derived['data_moves'] = [
            {**entry, 'address': f'{translate_address(ranges, int(entry["address"], 16)):#x}'}
            for entry in derived['data_moves']
        ]
    if 'hot_code' in derived:
        hc = derived['hot_code']
        hc['method_slot'] = f'{translate_address(ranges, int(hc["method_slot"], 16)):#x}'
        hc['jump_table'] = f'{translate_address(ranges, int(hc["jump_table"], 16)):#x}'
        hc['stock_code'] = [
            [f'{translate_address(ranges, int(lo, 16)):#x}',
             f'{translate_address(ranges, int(lo, 16)) + (int(hi, 16) - int(lo, 16)):#x}']
            for lo, hi in hc['stock_code']
        ]
    return derived


def base_image(stock, profile):
    """The base image a build patches: `stock` for standard/expanded, or the moved base image for full."""
    if not profile.get(SERVICE):
        return stock
    return apply_base(stock)
