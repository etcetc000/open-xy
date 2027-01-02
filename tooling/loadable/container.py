"""Open-XY loadable / container: a package's bytes: its head, manifest and sections, written and read."""
import json
import struct
import zlib

from .. import l2_loader
from ..formats import require
from .xymod import (
    ABI_MAJOR, ABI_MINOR, ALIGN, DEVICE, FIXUP, HEADER, IMPORT, KINDS, KNOWN, MAGIC, MANIFEST_LIMIT, MANIFEST_SCHEMA,
    PART, REQUEST, ROLE_AUDIO, ROLE_GUI, SECTION, STANDARD, WHOLE
)


def pad4(data):
    return data + bytes(-len(data) % 4)


def encode_reqs(requests, role=ROLE_AUDIO, gui=()):
    """REQS: `requests` for `role`, then `gui`'s for the GUI role, each (purpose, bytes, alignment)."""
    rows = [(role, *r) for r in requests] + [(ROLE_GUI, *r) for r in gui]
    return struct.pack('<2I', len(rows), REQUEST.size) + b''.join(REQUEST.pack(r, p, 0, n, a, 0) for r, p, n, a in rows)


def encode_part(part):
    image = part['image']
    return PART.pack(len(image), part['bss'], part['align'], PART.size, len(part['entries']), len(part['imports']),
                     len(part['fixups']), FIXUP.size) + struct.pack(f'<{len(part["entries"])}I', *part['entries']) + pad4(image) + \
        struct.pack(f'<{len(part["imports"])}I', *part['imports']) + b''.join(FIXUP.pack(*f) for f in part['fixups'])


def encode_cont(files):
    """CONT: {path below content/: bytes}, which the runtime serves to stock from the file (LoadContent.hpp cont)."""
    out = struct.pack('<I', len(files))
    for path, data in sorted(files.items()):
        raw = path.encode('utf-8')
        out += pad4(struct.pack('<H', len(raw)) + raw) + struct.pack('<I', len(data)) + pad4(data)
    return out


def decode_cont(data):
    files, at = {}, 4
    for _ in range(struct.unpack_from('<I', data)[0]):
        length = struct.unpack_from('<H', data, at)[0]
        path = data[at + 2:at + 2 + length].decode('utf-8')
        at += 2 + length + (-(2 + length) % 4)
        size = struct.unpack_from('<I', data, at)[0]
        files[path], at = data[at + 4:at + 4 + size], at + 4 + size + (-size % 4)
    return files


def manifest(id, name, kind='synth', version='0.0.0', sdk='', needs=(), own_page=True, memory=None, content=(), source='',
             licence='', description='', **more):
    """A package's manifest (format 4): what a manager shows and the
    loader checks (id, kind, imports, device, needs; name for the record). `os`, a list, is only
    for a file that depends on one stock OS: a base with another refuses it. No file built here has one. `imports` is
    the packer's own version until interface.py stated() gives the one the file needs."""
    value = dict(schema=MANIFEST_SCHEMA, schema_version=1, id=id, name=name, version=version, kind=kind, sdk=sdk,
                 imports={IMPORT: f'{ABI_MAJOR}.{ABI_MINOR}'}, device=DEVICE, needs=list(needs),
                 own_page=own_page, memory=memory or {}, content=list(content), source=source, licence=licence,
                 description=description)
    value.update(more)
    return value


def pack(manifest, sections, flags=0, standard=STANDARD):
    """A format-4 package: head, section table, the manifest (UTF-8 JSON), SUMS (each other
    section's CRC-32, for a reader of some sections only), then the sections, each
    on a 16-byte boundary; the CRC-32 last."""
    sections = [s for s in sections if s[0] != b'SUMS']
    sections = [(b'SUMS', encode_sums(sections)), *sections]
    text = json.dumps(manifest, separators=(', ', ': ')).encode('utf-8')
    require(len(text) <= MANIFEST_LIMIT, 'The manifest is over 16 KiB')
    align = lambda n: -(-n // ALIGN) * ALIGN
    manifest_at = align(HEADER.size + SECTION.size * len(sections))
    at = align(manifest_at + len(text))
    rows, body = b'', b''
    for tag, data, *word in sections:
        major, minor, critical, roles = KNOWN.get(tag, (1, 0, False, 0))
        rows += SECTION.pack(tag, at + len(body), len(data), word[0] if word else major << 8 | minor | critical << 16 | roles)
        body += data + bytes(-len(data) % ALIGN)
    head = HEADER.pack(MAGIC, standard, HEADER.size, 0, 0, len(sections), flags, manifest_at, len(text),
                       (KINDS[manifest['kind']].code if manifest['kind'] in KINDS else 0) |
                       (WHOLE if manifest['kind'] == 'synth' and any(s[0] == b'MACH' for s in sections) else 0))
    data = bytearray(head + rows + bytes(manifest_at - HEADER.size - len(rows)) + text +
                     bytes(at - manifest_at - len(text)) + body)
    struct.pack_into('<I', data, 8, len(data))
    struct.pack_into('<I', data, 12, zlib.crc32(data))
    return bytes(data)


def encode_sums(sections):
    """SUMS 1.0: a count, then per section its tag and the CRC-32 of its bytes."""
    return struct.pack('<I', len(sections)) + b''.join(struct.pack('<4sI', t, zlib.crc32(d)) for t, d, *_ in sections)


def unpack(data):
    """A well-formed package's manifest, flags and sections [(tag, bytes, word)] (SUMS,
    which pack derives, left out)."""
    _magic, standard, _head, _size, _crc, count, flags, manifest_at, manifest_bytes, _kind = HEADER.unpack_from(data)
    sections = []
    for k in range(count):
        tag, offset, length, word = SECTION.unpack_from(data, HEADER.size + k * SECTION.size)
        if tag != b'SUMS':
            sections.append((tag, data[offset:offset + length], word))
    return dict(manifest=json.loads(data[manifest_at:manifest_at + manifest_bytes]), flags=flags, standard=standard,
                sections=sections)


def section_bytes(data):
    """{tag: bytes} of a package's sections."""
    count = HEADER.unpack_from(data)[5]
    rows = [SECTION.unpack_from(data, HEADER.size + k * SECTION.size) for k in range(count)]
    return {tag: data[offset:offset + length] for tag, offset, length, _word in rows}


# L2PL 1.1 (the audio part's on-chip-loader blob): blob bytes, then the counts of segments,
# entries, patches, table addresses and part halves; then those rows, 32-bit words each,
# optionally followed by an export-halves count and (blob offset, high, export ordinal) rows.
L2PL = struct.Struct('<6I')
L2PL_LIMITS = dict(segments=64, entries=16, patches=4096, addresses=1024)  # L2Loader.hpp kMax*


def encode_l2pl(blob, address, image_bytes, exports=None):
    """L2PL 1.1 from a blob record (tooling/l2_loader.py finalize) of the part's own link at
    `address`, every address in it made relocatable, for the part placed anywhere against
    any base on the same runtime interface: segments (part offset of the source, bytes, blob
    offset), entries (part offsets of the vtable word and of the function it names, blob
    offset), patches (blob offset, halfword) and table addresses (blob offset, high, blob
    target) as finalize gives them, part halves (blob offset, high, part offset) for veneers
    jumping into the part's DDR code, and — when `exports` is given and a veneer targets one
    — a trailing count and export halves (blob offset, high, export ordinal) resolved at
    load time through kExports[ordinal]."""
    inside = lambda a, n: address <= a and a + n <= address + image_bytes
    require(all(inside(s, n) for s, n, _o in blob['segments']), 'L2PL: a segment outside the part')
    require(all(inside(w, 4) and inside(o, 2) for w, o, _x in blob['entries']), 'L2PL: an entry outside the part')
    by_address = {addr: ordinal for ordinal, addr in enumerate(exports)} if exports is not None else None
    first = -(-blob['code_bytes'] // 4) * 4   # finalize's veneers: after the code, P2.H, hi, P2.L, lo, JUMP (P2)
    patches, halves, export_halves = dict(blob['patches']), [], []
    for n in range(blob['veneers']):
        at = first + l2_loader.VENEER_BYTES * n
        target = patches[at + 2] << 16 | patches[at + 6]
        require(patches[at] == l2_loader.VENEER[0] and patches[at + 4] == l2_loader.VENEER[2], 'L2PL: not a veneer')
        if inside(target, 2):
            halves += [(at + 2, 1, target - address), (at + 6, 0, target - address)]
            del patches[at + 2], patches[at + 6]
        elif by_address is not None:
            require(target in by_address, f'L2PL: veneer target {target:#x} is outside the part and export table')
            ordinal = by_address[target]
            export_halves += [(at + 2, 1, ordinal), (at + 6, 0, ordinal)]
            del patches[at + 2], patches[at + 6]
    rows = dict(segments=[(s - address, n, o) for s, n, o in blob['segments']],
                entries=[(w - address, o - address, x) for w, o, x in blob['entries']],
                patches=sorted(patches.items()), addresses=list(blob['addresses']))
    require(all(len(rows[k]) <= n for k, n in L2PL_LIMITS.items()) and
            len(rows['patches']) + len(halves) + len(export_halves) <= L2PL_LIMITS['patches'],
            'L2PL: over the loader\'s limits')
    out = L2PL.pack(blob['bytes'], *(len(rows[k]) for k in ('segments', 'entries', 'patches', 'addresses')), len(halves))
    for k in ('segments', 'entries', 'patches', 'addresses'):
        out += b''.join(struct.pack(f'<{len(r)}I', *r) for r in rows[k])
    out += b''.join(struct.pack('<3I', *h) for h in halves)
    if export_halves:
        out += struct.pack('<I', len(export_halves)) + b''.join(struct.pack('<3I', *h) for h in export_halves)
    return out


def l2pl_exports(data):
    """The ordinals of the exports that an L2PL's veneers jump to: its rows after the part halves."""
    _bytes, segments, entries, patches, addresses, halves = L2PL.unpack_from(data)
    at = L2PL.size + 4 * (3 * (segments + entries + addresses + halves) + 2 * patches)
    count = struct.unpack_from('<I', data, at)[0] if at < len(data) else 0
    return tuple(struct.unpack_from('<3I', data, at + 4 + 12 * i)[2] for i in range(count))


def decode_l2pl(data, at, exports=None):
    """The blob record L2PL resolves to for a part placed at `at` (and against `exports` for
    export veneer halves), as the device does (LoadOnChip.hpp l2Prepare), in finalize's
    shape: bytes, segments, entries, patches (part and export halves included, sorted) and
    addresses."""
    require(len(data) >= L2PL.size, 'L2PL: truncated header')
    total, *counts = L2PL.unpack_from(data)
    segments_n, entries_n, patches_n, addresses_n, halves_n = counts
    require(segments_n <= L2PL_LIMITS['segments'] and entries_n <= L2PL_LIMITS['entries'] and
            addresses_n <= L2PL_LIMITS['addresses'] and patches_n <= L2PL_LIMITS['patches'] and
            halves_n <= L2PL_LIMITS['patches'] - patches_n, 'L2PL: over the loader\'s limits')
    rows, offset = [], L2PL.size
    for count, width in zip(counts, (3, 3, 2, 3, 3)):
        end = offset + 4 * width * count
        require(end <= len(data), 'L2PL: truncated section')
        rows.append([struct.unpack_from(f'<{width}I', data, offset + 4 * width * i) for i in range(count)])
        offset = end
    export_halves = []
    if offset < len(data):
        require(len(data) - offset >= 4, 'L2PL: truncated export veneer count')
        export_n = struct.unpack_from('<I', data, offset)[0]
        offset += 4
        require(export_n <= L2PL_LIMITS['patches'] - patches_n - halves_n and
                len(data) - offset == 12 * export_n, 'L2PL: bad export veneer table length')
        export_halves = [struct.unpack_from('<3I', data, offset + 12 * i) for i in range(export_n)]
        offset += 12 * export_n
    require(offset == len(data), 'L2PL: its length is not its rows\'')
    segments, entries, patches, addresses, halves = rows
    require(all(high <= 1 for _o, high, _p in halves), 'L2PL: bad part veneer half selector')
    patches = list(patches) + [(o, (at + p) >> 16 if high else (at + p) & 0xffff) for o, high, p in halves]
    if export_halves:
        require(exports is not None, 'L2PL: export veneer halves require an export table')
        for o, high, ordinal in export_halves:
            require(high <= 1 and ordinal < len(exports), f'L2PL: export ordinal {ordinal} out of range')
            target = exports[ordinal]
            patches.append((o, target >> 16 if high else target & 0xffff))
    return dict(bytes=total, segments=[(at + s, n, o) for s, n, o in segments],
                entries=[(at + w, at + o, x) for w, o, x in entries], patches=sorted(patches), addresses=addresses)
