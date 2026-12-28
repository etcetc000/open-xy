"""Open-XY loadable / reference_loader: the runtime's checks and placement of a file, in Python."""
import json
import re
import struct
import zlib

from .descriptors import DESC_HEAD, desc_valid, display_of, power_of_two, renderer_bytes
from .part_link import encode_call
from .xymod import (
    ALIGN, BASE_IMPORT, BASE_NUMBER, BASE_PART, BASE_REQUEST, CALL, CAPABILITIES, CRITICAL, DEVICE, DISPLAY_STATE,
    ENTRIES, FILE_LIMIT, FIXUP, GUI_ENTRIES, HEADER, HIGH, IMPORT, KINDS, LINE, LOW, MAGIC, MANIFEST_LIMIT,
    MANIFEST_SCHEMA, MAX_ALIGN, MAX_FIXUPS, MAX_IMPORTS, MAX_REQUESTS, MAX_SECTIONS, OS, PART, REQUEST, REQUIRED,
    ROLE_AUDIO, ROLE_GUI, ROLE_REQUESTS, SECTION, STANDARDS, SYNTH, WORD, Refused, head_kinds, interface_reason
)

# The runtime's side: the tags it reads and the majors it knows. It checks the whole file's CRC, so not SUMS.
READS = {b'DESC': 1, b'REQS': 1, b'AUDP': 1, b'GUIP': 1, b'L2PL': 1, b'CONT': 1, b'MACH': 1}
# The least a part's entry has: the first of LoadFile.hpp kMachineSizes and kExtensionSizes.
MACHINE_RECORD_BYTES = 104
EXTENSION_RECORD_BYTES = 56
VENEER_BYTES = 10  # P2.H = target; P2.L = target; JUMP (P2): a call out of a part's reach (LoadPart.hpp fix)
AUDIO_TABLE_BYTES = 20  # LoadedVoices.hpp Audio: five entry points
MAX_NEEDS = 32  # as LoadContract.hpp kMaxNeeds
JSON_VALUES, JSON_DEPTH = 2048, 16  # the runtime's parser: values in a file, keys included, and levels below the first


def json_fits(value, depth=0):
    """How many values the runtime's parser counts in a document (every key too), or None past its limits."""
    if depth > JSON_DEPTH:
        return None
    if not isinstance(value, (dict, list)):
        return 1
    inner = [json_fits(v, depth + 1) for v in (value.values() if isinstance(value, dict) else value)]
    if None in inner:
        return None
    count = 1 + sum(inner) + (len(value) if isinstance(value, dict) else 0)
    return count if count <= JSON_VALUES else None


def manifest_reason(text, line_id, code=0):
    """0, or why the loader refuses a package's manifest (LoadFile.hpp checkManifest):
    5 not a module manifest of a version it reads, 6 another major version of the interface, 7 a minor above this one's, 8
    another device, 9 not for this OS, 10 a kind it does not load or not the head's (`code`), 11
    another id, 12 a field out of shape, 21 a need no base offers, 27 an import it does not offer (each with its name)."""
    try:
        from ..contract import distinct, refuse
        m = json.loads(text.decode('utf-8'), object_pairs_hook=distinct, parse_constant=refuse)
    except (ValueError, UnicodeDecodeError, RecursionError):
        return 12, ''
    if json_fits(m) is None:
        return 12, ''
    if not isinstance(m, dict) or m.get('schema') != MANIFEST_SCHEMA or m.get('schema_version') != 1:
        return 5, ''
    if m.get('id') != line_id:
        return 11, ''
    if not isinstance(m.get('kind'), str) or head_kinds().get(code) != m['kind']:
        return 10, ''
    if m.get('device') != DEVICE:
        return 8, ''
    imports = m.get('imports')
    if not isinstance(imports, dict) or not all(isinstance(v, str) for v in imports.values()):
        return 12, ''
    for name in imports:
        if name != IMPORT:
            return 27, name
    # The version as the text has it, as the device reads it: an escaped digit is no version there.
    if not re.fullmatch(r'[0-9]{1,3}\.[0-9]{1,3}', imports.get(IMPORT, '')) or \
            not re.search(rf'"{IMPORT}"\s*:\s*"[0-9]{{1,3}}\.[0-9]{{1,3}}"', text.decode('utf-8', 'replace')):
        return 27, IMPORT
    if reason := interface_reason(imports[IMPORT]):
        return reason, ''
    if 'os' in m and (not isinstance(m['os'], list) or OS not in m['os']):
        return 9, ''
    needs = m.get('needs', [])
    if not isinstance(needs, list) or len(needs) > MAX_NEEDS or not all(isinstance(n, str) for n in needs):
        return 12, ''
    for n in needs:
        if n not in CAPABILITIES:
            return 21, n
    if field := player_room_refused(m, text):
        return 21, field
    name = m.get('name')
    if not isinstance(name, str) or not 1 <= len(name) <= 15 or \
            not all(32 <= ord(c) < 127 and c not in '"\\' for c in name):
        return 12, ''
    return 0, ''


def player_room_refused(m, text=b''):
    """The field of a manifest's `player` (a loaded player's room and extra state, LoadManifest.hpp playerRoom) past
    what a base serves, or None: project_bytes 1 to eligible.PLAYER_ROOM_MOST, extra_bytes 0 to PLAYER_EXTRA_MOST,
    each written as plain digits (the device refuses `-0`, `1e3` and `1.0`; `text` is the manifest as written)."""
    from .eligible import PLAYER_EXTRA_MOST, PLAYER_ROOM_MOST
    if 'player' not in m:
        return None
    player = m['player'] if isinstance(m['player'], dict) else {}
    room, extra = player.get('project_bytes'), player.get('extra_bytes')
    # The literal of each number as written, so `-0` is told from `0`: the player object's own, not a key of the same
    # name elsewhere in the manifest.
    try:
        literal = json.loads(text, parse_int=str, parse_float=str) if text else {}
    except ValueError:
        literal = {}
    written = literal.get('player') if isinstance(literal, dict) and isinstance(literal.get('player'), dict) else {}
    signed = lambda name: isinstance(written.get(name), str) and written[name].startswith('-')
    if type(room) is not int or not 1 <= room <= PLAYER_ROOM_MOST or signed('project_bytes'):
        return 'player.project_bytes'
    if type(extra) is not int or not 0 <= extra <= PLAYER_EXTRA_MOST or signed('extra_bytes'):
        return 'player.extra_bytes'
    return None


def checked(data, at, end, line_id, copy_room=True):
    """The checks both roles make on a file before placing anything (LoadFile.hpp
    place): the sections this runtime reads, by tag, the top of the room below the file's
    scratch copy at the area's top (`end`; with copy_room=False, as the audio role streams
    the file, `end` itself), the name and the requests
    [(role, purpose, bytes, alignment)]. Raises Refused."""
    if len(data) < HEADER.size:
        raise Refused(2)
    (magic, standard, head_bytes, size, crc, count, _flags, manifest_at, manifest_bytes,
     kind) = HEADER.unpack_from(data)
    if magic != MAGIC or head_bytes != HEADER.size:
        raise Refused(2)
    if size != len(data) or size % 4 or size > FILE_LIMIT:
        raise Refused(3)
    if copy_room and (size > end or (end - size) & ~31 < at):
        raise Refused(17)
    limit = (end - size) & ~31 if copy_room else end
    if zlib.crc32(data[:12] + bytes(4) + data[16:]) != crc:
        raise Refused(4)
    if not STANDARDS[0] <= standard <= STANDARDS[1]:
        raise Refused(5)
    table_end = HEADER.size + SECTION.size * count
    if count > MAX_SECTIONS or table_end > size or manifest_bytes > MANIFEST_LIMIT or manifest_at % ALIGN or \
            manifest_at < table_end or manifest_at + manifest_bytes > size:
        raise Refused(12)
    reason, need = manifest_reason(data[manifest_at:manifest_at + manifest_bytes], line_id, code=kind)
    if reason:
        raise Refused(reason)
    found, spans = {}, [(manifest_at, manifest_at + manifest_bytes)]
    for k in range(count):
        tag, offset, length, word = SECTION.unpack_from(data, HEADER.size + k * SECTION.size)
        if offset % ALIGN or offset < table_end or offset > size or length > size - offset or tag in found or \
                any(length and s_ < e and offset < e and s_ < offset + length for s_, e in spans):
            raise Refused(12)
        spans.append((offset, offset + length))
        found[tag] = None
        if tag not in READS or (word >> 8 & 255) > READS[tag]:
            if word & CRITICAL:
                raise Refused(20)
            continue  # skipped: not this runtime's, or a newer major it may ignore
        found[tag] = data[offset:offset + length]
    if any(found.get(tag) is None for tag in (REQUIRED if kind == SYNTH else (b'MACH',))):
        raise Refused(12)
    part_head(found[b'AUDP' if kind == SYNTH else b'MACH'], 1)
    name = json.loads(data[manifest_at:manifest_at + manifest_bytes])['name']
    if kind != SYNTH:
        return dict(sections=found, limit=limit, name=name, desc=b'', requests=[])
    desc, reqs, _audp = (found[tag] for tag in REQUIRED)
    if len(desc) < DESC_HEAD.size or DESC_HEAD.unpack_from(desc)[0] > 1 or not desc_valid(desc):
        raise Refused(12)
    requests, stride = struct.unpack_from('<2I', reqs) if len(reqs) >= 8 else (MAX_REQUESTS + 1, 0)
    if requests > MAX_REQUESTS or stride < REQUEST.size or stride % 4 or stride > 256 or len(reqs) < 8 + stride * requests:
        raise Refused(12)
    blocks = []
    for k in range(requests):
        role, purpose, _zero, bytes_, alignment, _zero2 = REQUEST.unpack_from(reqs, 8 + k * stride)
        if role not in (ROLE_AUDIO, ROLE_GUI) or not 1 <= purpose <= 4 or not power_of_two(alignment, 4, MAX_ALIGN) or \
                bytes_ >= 1 << 28:
            raise Refused(12)
        blocks.append((role, purpose, bytes_, alignment))
        if sum(1 for b in blocks if b[0] == role) > ROLE_REQUESTS:
            raise Refused(12)
    return dict(sections=found, limit=limit, name=name, desc=desc, requests=blocks)


def place(data, at, end, exports, line_id):
    """The reference loader, audio role: the file's audio part placed at the first address
    from `at` aligned as it and its blocks ask, its request blocks after it, then its veneers,
    all below `end`. Returns at, image, bss, blocks [(address, bytes, purpose)], entries
    (addresses), end (of the blocks), veneers, name, record_flag. Raises Refused."""
    f = checked(data, at, end, line_id, copy_room=False)
    blocks = [(p, n, a) for role, p, n, a in f['requests'] if role == ROLE_AUDIO]
    placed = place_part(f['sections'][b'AUDP'], at, end, exports, blocks, len(ENTRIES))
    table = placed['entries'][0] - placed['at']  # its callback table: words, all in the image
    if table % 4 or table + AUDIO_TABLE_BYTES > len(placed['image']):
        raise Refused(13)
    return dict(placed, name=f['name'], record_flag=DESC_HEAD.unpack_from(f['desc'])[0])


def place_machine(data, at, end, exports, line_id, numbers):
    """The reference loader for a whole machine, on either role: the machine's part (MACH)
    placed at the first address from `at`, with the `numbers` the device gave it (its number,
    its page); its entry is its MachineRecord. As place, without blocks."""
    f = checked(data, at, end, line_id, copy_room=False)
    placed = place_part(f['sections'][b'MACH'], at, end, exports, [], 1, numbers)
    code = KINDS['extension'].code if 'extension' in KINDS else 0
    extension = code if HEADER.unpack_from(data)[-1] == code else 0
    if placed['entries'][0] + (EXTENSION_RECORD_BYTES if extension else MACHINE_RECORD_BYTES) > placed['at'] + len(placed['image']):
        raise Refused(13)
    if extension:  # and is the package's own (loadable/LoadExtensions.hpp holdExtension)
        record = placed['entries'][0] - placed['at']
        kind, name = struct.unpack_from('<2I', placed['image'], record)
        if kind != extension or not placed['image'][max(0, name - placed['at']):].startswith(line_id.encode('ascii') + b'\0'):
            raise Refused(13)
    return dict(placed, name=f['name'])


def marks_of(placed, kind):
    """The marks of a placed machine's record (LoadActivate.hpp marksOf), which its manifest's `start_marks` repeats: a
    kit's, a sample engine's, or 0 for any other kind."""
    word = lambda address: struct.unpack_from('<I', placed['image'], address - placed['at'])[0]
    record = placed['entries'][0]
    if kind == KINDS['drum'].code:
        return 6 if word(word(record + 60) + 40) else 2  # MachineRecord::drum, DrumMachine::pad_mix
    if kind == KINDS['sample'].code:  # MachineRecord::sample and controls, SampleMachine::page
        # The two bytes after page hold the Shift and release options.
        page = struct.unpack_from('<H', placed['image'], word(record + 36) + 4 - placed['at'])[0]
        return {7: 32, 2: 16 if word(record + 40) else 8}.get(page, 0)
    return 0


def place_gui(data, at, end, exports, line_id):
    """The reference loader, GUI role: the descriptor copied at `at` (4-aligned); then, when
    the file has a GUI part the runtime can draw (display record, budget, display state),
    the part at the next address aligned as it asks, its GUI request blocks, and the run-time
    renderer (renderer_bytes, then the frame). Returns desc_at, display ('part' or
    'generic'), why (DISPLAY_REASONS), part (place_part's result, or None), state (its
    address), renderer (address, bytes), gui_bytes (part to renderer end) and end. Raises
    Refused when the file itself is refused (the machine's failure page)."""
    f = checked(data, at, end, line_id)
    desc_at = -(-at // 4) * 4
    desc_end = desc_at + len(f['desc'])
    if desc_end > f['limit']:
        raise Refused(17)
    result = dict(desc_at=desc_at, display='generic', why=0, part=None, state=None, renderer=None, gui_bytes=0,
                  end=desc_end)
    display, why = display_of(f['desc'])
    if f['sections'].get(b'GUIP') is None:
        why = 1
    blocks = [(p, n, a) for role, p, n, a in f['requests'] if role == ROLE_GUI]
    if not why and DISPLAY_STATE not in [p for p, _n, _a in blocks]:
        why = 4
    if not why:
        try:
            part = place_part(f['sections'][b'GUIP'], desc_end, f['limit'], exports, blocks, len(GUI_ENTRIES))
            renderer = -(-part['end'] // 4) * 4
            size = renderer_bytes(display) + display['frame_bytes']
            if renderer + size > f['limit']:
                raise Refused(17)
        except Refused as error:
            why = error.reason
    if why:
        return dict(result, why=why)
    state = next(a for a, _n, p in part['blocks'] if p == DISPLAY_STATE)
    return dict(result, display='part', part=part, state=state, renderer=(renderer, size),
                gui_bytes=renderer + size - part['at'], end=renderer + size)


def part_head(part, entries_needed):
    """A part's head (LoadPart.hpp partHead): its fields, its entry offsets and where its image, imports and fix-ups
    start. Raises Refused (13)."""
    if len(part) < PART.size:
        raise Refused(13)
    head = image_bytes, bss, align, entry_table, entry_count, import_count, fixup_count, fixup_bytes = PART.unpack_from(part)
    images_at = entry_table + 4 * entry_count
    imports_at = images_at + image_bytes + (-image_bytes % 4)
    fixups_at = imports_at + 4 * import_count
    if not power_of_two(align, LINE, MAX_ALIGN) or entry_table < PART.size or entry_table % 4 or entry_table > 256 or \
            not entries_needed <= entry_count <= 8 or not image_bytes or image_bytes >= 1 << 24 or bss >= 1 << 28 or \
            fixup_count > MAX_FIXUPS or import_count > MAX_IMPORTS or fixup_bytes < FIXUP.size or fixup_bytes % 4 or \
            fixup_bytes > 64 or fixups_at + fixup_bytes * fixup_count != len(part):
        raise Refused(13)
    entries = struct.unpack_from(f'<{entry_count}I', part, entry_table)
    if any(e >= image_bytes or e & 1 for e in entries):
        raise Refused(13)
    return head, entries, images_at, imports_at, fixups_at


def place_part(part, at, limit, exports, blocks, entries_needed, numbers=()):
    """A part (AUDP or GUIP) at the first address from `at` aligned as it asks, its request
    blocks [(purpose, bytes, alignment)] after it, all below `limit`; fix-ups applied.
    Returns at, image, bss, blocks [(address, bytes, purpose)], entries (addresses), end. An export that is None is one
    the base leaves out (bound to kit_missing). Raises Refused (13-17, or 32 for an import of such an export), at the
    first import that is out of the table or left out, as the device checks them in order."""
    ((image_bytes, bss, align, _table, _count, import_count, fixup_count, fixup_bytes), entries, images_at, imports_at,
     fixups_at) = part_head(part, entries_needed)
    imports = struct.unpack_from(f'<{import_count}I', part, imports_at)
    for i in imports:
        if i >= len(exports):
            raise Refused(16)
        if exports[i] is None:
            raise Refused(32)
    align = max([align] + [a for _p, _n, a in blocks])
    start = -(-at // align) * align
    cursor, placed = start + image_bytes + bss, []
    for purpose, bytes_, alignment in blocks:
        address = -(-cursor // alignment) * alignment
        placed.append((address, bytes_, purpose))
        cursor = address + bytes_
        if cursor - start >= 1 << 30:
            raise Refused(13)
    calls_out = sum(1 for k in range(fixup_count)
                    if FIXUP.unpack_from(part, fixups_at + k * fixup_bytes)[1:3] == (CALL, BASE_IMPORT))
    veneer_at = -(-cursor // 4) * 4
    if veneer_at + VENEER_BYTES * calls_out > limit:
        raise Refused(17)
    image = bytearray(part[images_at:images_at + image_bytes])
    veneers = bytearray()
    for k in range(fixup_count):
        offset, kind_, base, index, addend = FIXUP.unpack_from(part, fixups_at + k * fixup_bytes)
        width = 4 if kind_ in (WORD, CALL) else 2
        if kind_ not in (WORD, LOW, HIGH, CALL) or offset + width > image_bytes or (kind_ != WORD and offset & 1):
            raise Refused(14)
        if base == BASE_PART and addend <= image_bytes + bss:
            value = start + addend
        elif base == BASE_IMPORT and index < import_count:
            value = exports[imports[index]] + addend
        elif base == BASE_REQUEST and index < len(placed) and addend <= placed[index][1]:
            value = placed[index][0] + addend
        elif base == BASE_NUMBER and index < len(numbers):
            value = numbers[index] + addend
        else:
            raise Refused(14)
        value &= 0xffffffff
        if kind_ == WORD:
            struct.pack_into('<I', image, offset, value)
        elif kind_ == LOW:
            struct.pack_into('<H', image, offset, value & 0xffff)
        elif kind_ == HIGH:
            struct.pack_into('<H', image, offset, value >> 16)
        else:
            if struct.unpack_from('<H', image, offset)[0] & 0xff00 not in (0xe200, 0xe300):
                raise Refused(14)
            if not encode_call(image, offset, start, value):
                if base != BASE_IMPORT:
                    raise Refused(15)
                # Beyond a call's reach from where the heap put the part: through a veneer.
                here = veneer_at + len(veneers)
                veneers += struct.pack('<5H', 0xe14a, value >> 16, 0xe10a, value & 0xffff, 0x0052)
                encode_call(image, offset, start, here)
    return dict(at=start, image=bytes(image), bss=bss, blocks=placed, entries=[start + e for e in entries], end=cursor,
                veneers=bytes(veneers))
