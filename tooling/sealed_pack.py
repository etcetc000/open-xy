"""Sealed machine packs (opxy-sealed-pack/1): a machine pack whose payload is encrypted with a key
derived from a file its user owns, and unlocked in the browser (builder/core.mjs unlockSealedPack).

One stored ZIP entry, sealed.json: a public listing (title, the machines' ID, name, author, kind and
description, the unlock file's label and the key salt), AES-256-GCM's IV and the payload, which
decrypts to the machine pack's machines.zip bytes (tooling/machine_pack.py) exactly as the exporter
wrote them. The key is HKDF-SHA-256 of the unlock file's SHA-256 with the salt and the format as its
info; the listing is the cipher's additional data, so a changed listing fails as a wrong file does.

An ownership check, not DRM: anyone with the unlock file can unlock the pack, and the unlocked
machines are in that browser's memory (docs/catalog.md#sealed-machine-packs).

AES-GCM is written here against the standard library only, as the SDK needs no packages; the
browser decrypts with WebCrypto, so every seal is also opened by an independent implementation
(tests/test_sealed_pack.py). Sealing runs at about half a megabyte a second.
"""
import base64
import hashlib
import hmac
import io
import itertools
import json
import os
from pathlib import Path
import struct
import zipfile

from .formats import require

FORMAT = 'opxy-sealed-pack/1'
CIPHER = 'AES-256-GCM'
UNLOCK_KIND = 'file-sha256'
ENTRY = 'sealed.json'
FILE_NAME = 'sealed-machines.zip'
# The sealed ZIP, as the browser reads a machine ZIP (core.mjs MACHINE_PACK_LIMIT), and the unlock file.
MAX_SEALED_BYTES = 64 * 1024 * 1024
MAX_UNLOCK_BYTES = 64 * 1024 * 1024
# Listing text: a pack machine's name and description as core.mjs checkPackMachine allows them.
TEXT_LIMITS = dict(title=80, label=160, name=80, author=80, description=160, machine_title=40)
SALT_BYTES = 32
# The most machines a sealed listing holds: the builder refuses a longer one (builder/core.mjs readSealedPack).
LISTING_MACHINES = 64
IV_BYTES = 12


def text(value, limit, what, empty=False):
    """Plain listing text: no control characters, so its canonical JSON is the browser's."""
    require(isinstance(value, str) and (empty or value) and len(value) <= limit and
            not any(ord(c) < 0x20 or ord(c) == 0x7f or 0xd800 <= ord(c) <= 0xdfff for c in value),
            f'The sealed pack {what} must be 1 to {limit} printable characters' if not empty else
            f'The sealed pack {what} must be at most {limit} printable characters')
    return value


# AES-256 (FIPS 197), encryption only: GCM uses the block cipher forwards both ways.
def _xtime(a):
    a <<= 1
    return a ^ 0x11b if a & 0x100 else a


def _tables():
    exp, log = [0] * 255, [0] * 256
    x = 1
    for i in range(255):
        exp[i], log[x] = x, i
        x ^= _xtime(x)
    sbox = []
    for a in range(256):
        inverse = exp[(255 - log[a]) % 255] if a else 0
        s = r = inverse
        for _ in range(4):
            r = ((r << 1) | (r >> 7)) & 0xff
            s ^= r
        sbox.append(s ^ 0x63)
    t0 = [(_xtime(s) & 0xff) << 24 | s << 16 | s << 8 | (_xtime(s) & 0xff) ^ s for s in sbox]
    turn = lambda word, n: ((word >> n) | (word << (32 - n))) & 0xffffffff
    return sbox, t0, [turn(w, 8) for w in t0], [turn(w, 16) for w in t0], [turn(w, 24) for w in t0]


_SBOX, _T0, _T1, _T2, _T3 = _tables()


def _sub_word(t):
    s = _SBOX
    return s[t >> 24] << 24 | s[(t >> 16) & 255] << 16 | s[(t >> 8) & 255] << 8 | s[t & 255]


def _expand(key):
    w = list(struct.unpack('>8I', key))
    rcon = 1
    for i in range(8, 60):
        t = w[i - 1]
        if i % 8 == 0:
            t = _sub_word(((t << 8) | (t >> 24)) & 0xffffffff) ^ rcon << 24
            rcon = _xtime(rcon) & 0xff
        elif i % 8 == 4:
            t = _sub_word(t)
        w.append(w[i - 8] ^ t)
    return w


def _encrypt(w, block):
    """One 128-bit block, as an integer, under the expanded key."""
    T0, T1, T2, T3, S = _T0, _T1, _T2, _T3, _SBOX
    s0, s1, s2, s3 = (block >> 96) ^ w[0], (block >> 64) & 0xffffffff ^ w[1], (block >> 32) & 0xffffffff ^ w[2], \
        block & 0xffffffff ^ w[3]
    for k in range(4, 56, 4):
        s0, s1, s2, s3 = (
            T0[s0 >> 24] ^ T1[(s1 >> 16) & 255] ^ T2[(s2 >> 8) & 255] ^ T3[s3 & 255] ^ w[k],
            T0[s1 >> 24] ^ T1[(s2 >> 16) & 255] ^ T2[(s3 >> 8) & 255] ^ T3[s0 & 255] ^ w[k + 1],
            T0[s2 >> 24] ^ T1[(s3 >> 16) & 255] ^ T2[(s0 >> 8) & 255] ^ T3[s1 & 255] ^ w[k + 2],
            T0[s3 >> 24] ^ T1[(s0 >> 16) & 255] ^ T2[(s1 >> 8) & 255] ^ T3[s2 & 255] ^ w[k + 3])
    return ((S[s0 >> 24] << 24 | S[(s1 >> 16) & 255] << 16 | S[(s2 >> 8) & 255] << 8 | S[s3 & 255]) ^ w[56]) << 96 | \
        ((S[s1 >> 24] << 24 | S[(s2 >> 16) & 255] << 16 | S[(s3 >> 8) & 255] << 8 | S[s0 & 255]) ^ w[57]) << 64 | \
        ((S[s2 >> 24] << 24 | S[(s3 >> 16) & 255] << 16 | S[(s0 >> 8) & 255] << 8 | S[s1 & 255]) ^ w[58]) << 32 | \
        ((S[s3 >> 24] << 24 | S[(s0 >> 16) & 255] << 16 | S[(s1 >> 8) & 255] << 8 | S[s2 & 255]) ^ w[59])


def _ghash_tables(h):
    """GHASH multiplication by H as sixteen byte tables (GCM's bit order: the first bit is x^0)."""
    reduce = 0xe1 << 120
    v, basis = h, []
    for _ in range(128):
        basis.append(v)
        v = v >> 1 ^ reduce if v & 1 else v >> 1
    tables = []
    for position in range(16):
        row = [0] * 256
        for bit in range(8):
            mask, value = 0x80 >> bit, basis[8 * position + bit]
            for b in range(256):
                if b & mask:
                    row[b] ^= value
        tables.append(row)
    return tables


def _blocks(data):
    for i in range(0, len(data), 16):
        yield int.from_bytes(data[i:i + 16].ljust(16, b'\0'), 'big')


def _ghash(tables, aad, data):
    t = tables
    y = 0
    for x in itertools.chain(_blocks(aad), _blocks(data), ((len(aad) * 8) << 64 | len(data) * 8,)):
        y ^= x
        y = (t[0][y >> 120] ^ t[1][(y >> 112) & 255] ^ t[2][(y >> 104) & 255] ^ t[3][(y >> 96) & 255] ^
             t[4][(y >> 88) & 255] ^ t[5][(y >> 80) & 255] ^ t[6][(y >> 72) & 255] ^ t[7][(y >> 64) & 255] ^
             t[8][(y >> 56) & 255] ^ t[9][(y >> 48) & 255] ^ t[10][(y >> 40) & 255] ^ t[11][(y >> 32) & 255] ^
             t[12][(y >> 24) & 255] ^ t[13][(y >> 16) & 255] ^ t[14][(y >> 8) & 255] ^ t[15][y & 255])
    return y


def _counter(w, iv, data):
    prefix = int.from_bytes(iv, 'big') << 32
    out = bytearray(len(data))
    for n, i in enumerate(range(0, len(data), 16)):
        chunk = data[i:i + 16]
        stream = _encrypt(w, prefix | (n + 2) & 0xffffffff).to_bytes(16, 'big')[:len(chunk)]
        out[i:i + len(chunk)] = (int.from_bytes(chunk, 'big') ^ int.from_bytes(stream, 'big')).to_bytes(len(chunk), 'big')
    return bytes(out)


def _gcm(key, iv):
    require(len(key) == 32 and len(iv) == IV_BYTES, 'AES-256-GCM takes a 32-byte key and a 12-byte IV')
    w = _expand(key)
    return w, _ghash_tables(_encrypt(w, 0)), _encrypt(w, int.from_bytes(iv, 'big') << 32 | 1)


def gcm_seal(key, iv, data, aad=b''):
    """AES-256-GCM: ciphertext followed by the 16-byte tag, as WebCrypto returns it."""
    w, tables, mask = _gcm(key, iv)
    sealed = _counter(w, iv, data)
    return sealed + (mask ^ _ghash(tables, aad, sealed)).to_bytes(16, 'big')


def gcm_open(key, iv, sealed, aad=b''):
    """The plaintext, or ValueError when the tag does not match (a wrong key or changed bytes)."""
    require(len(sealed) >= 16, 'This file does not unlock the pack.')
    w, tables, mask = _gcm(key, iv)
    data, tag = sealed[:-16], sealed[-16:]
    require(hmac.compare_digest((mask ^ _ghash(tables, aad, data)).to_bytes(16, 'big'), tag),
            'This file does not unlock the pack.')
    return _counter(w, iv, data)


def hkdf(ikm, salt, info, length=32):
    """HKDF-SHA-256 (RFC 5869), as WebCrypto derives it."""
    prk = hmac.new(salt, ikm, hashlib.sha256).digest()
    out, block = b'', b''
    for n in range(1, -(-length // 32) + 1):
        block = hmac.new(prk, block + info + bytes([n]), hashlib.sha256).digest()
        out += block
    return out[:length]


def read_salt(text):
    """A salt given as base64 (an earlier pack's unlock.salt), 16 to 64 bytes as the browser reads it."""
    try:
        salt = base64.b64decode(text, validate=True)
    except ValueError:
        salt = b''
    require(16 <= len(salt) <= 64, 'The seal salt must be base64 of 16 to 64 bytes, as an earlier pack\'s unlock.salt')
    return salt


def read_unlock(path):
    """The unlock file's bytes, for key() only."""
    path = Path(path)
    require(path.is_file() and 0 < path.stat().st_size <= MAX_UNLOCK_BYTES,
            f'The unlock file must be a file of 1 byte to 64 MiB: {path}')
    return path.read_bytes()


def key(unlock, salt):
    """The pack key from the unlock file's bytes: only their SHA-256 is used, and never stored."""
    require(0 < len(unlock) <= MAX_UNLOCK_BYTES, 'The unlock file must hold 1 byte to 64 MiB')
    return hkdf(hashlib.sha256(unlock).digest(), salt, FORMAT.encode('ascii'))


def header(title, machines, label, salt):
    """The public listing, which the cipher authenticates."""
    return dict(format=FORMAT, title=title, machines=machines,
                unlock=dict(kind=UNLOCK_KIND, label=label, salt=base64.b64encode(salt).decode('ascii')), cipher=CIPHER)


def additional_data(listing):
    """The listing's canonical JSON (sorted keys, no spaces), as core.mjs sealedHeader writes it."""
    return json.dumps(listing, sort_keys=True, separators=(',', ':'), ensure_ascii=False).encode('utf-8')


def archive(name, data):
    """One stored entry, as the browser reads it (core.mjs readMachinePack): no compression or extras."""
    buffer = io.BytesIO()
    with zipfile.ZipFile(buffer, 'w', compression=zipfile.ZIP_STORED) as out:
        out.writestr(zipfile.ZipInfo(name, date_time=(1980, 1, 1, 0, 0, 0)), data)
    return buffer.getvalue()


def entry(data, name):
    """The single stored entry of an archive() ZIP."""
    with zipfile.ZipFile(io.BytesIO(data)) as source:
        infos = source.infolist()
        require(len(infos) == 1 and infos[0].filename == name and infos[0].compress_type == zipfile.ZIP_STORED,
                f'Expected one stored {name} entry')
        return source.read(name)


def listing_size(count):
    """A sealed listing's machine count, which the builder bounds (builder/core.mjs readSealedPack)."""
    require(0 < count <= LISTING_MACHINES,
            f'A sealed pack lists 1 to {LISTING_MACHINES} machines; this one has {count}. Split it into several packs.')


def listed(m, author):
    """One machine as the listing shows it: its builder title (SDK 1.32) too, where it has one."""
    row = dict(id=m['id'], name=text(m['name'], TEXT_LIMITS['name'], 'machine name'), author=author, kind=m['kind'],
               description=text(m['description'], TEXT_LIMITS['description'], 'machine description', empty=True))
    if 'title' in m:
        row['title'] = text(m['title'], TEXT_LIMITS['machine_title'], 'machine title')
    return row


def listing(pack, author=''):
    """The pack's machines as the sealed listing shows them before unlocking."""
    text(author, TEXT_LIMITS['author'], 'author', empty=True)
    listing_size(len(pack['machines']))
    return [listed(m, author) for m in pack['machines']]


def seal(pack_zip, unlock, label, title=None, author='', salt=None, iv=None):
    """A machine pack's machines.zip bytes sealed to the unlock file's bytes: the sealed ZIP's bytes.
    `salt` and `iv` are random unless given (tests)."""
    pack = json.loads(entry(pack_zip, 'machines.json'))
    machines = listing(pack, author)
    title = ', '.join(m['name'] for m in machines)[:TEXT_LIMITS['title']] if title is None else title
    text(title, TEXT_LIMITS['title'], 'title')
    text(label, TEXT_LIMITS['label'], 'label')
    salt = os.urandom(SALT_BYTES) if salt is None else salt
    iv = os.urandom(IV_BYTES) if iv is None else iv
    public = header(title, machines, label, salt)
    payload = gcm_seal(key(unlock, salt), iv, pack_zip, additional_data(public))
    document = dict(public, iv=base64.b64encode(iv).decode('ascii'), payload=base64.b64encode(payload).decode('ascii'))
    data = archive(ENTRY, json.dumps(document, separators=(',', ':'), ensure_ascii=False).encode('utf-8'))
    require(len(data) <= MAX_SEALED_BYTES, 'Sealed machine pack exceeds 64 MiB')
    return data


def unseal(sealed_zip, unlock):
    """The machines.zip bytes a sealed ZIP holds, or ValueError for a wrong unlock file or changed bytes."""
    document = json.loads(entry(sealed_zip, ENTRY))
    require(set(document) == {'format', 'title', 'machines', 'unlock', 'cipher', 'iv', 'payload'} and
            document['format'] == FORMAT and document['cipher'] == CIPHER and
            document['unlock'].get('kind') == UNLOCK_KIND, 'Unsupported sealed machine pack')
    public = {k: document[k] for k in ('format', 'title', 'machines', 'unlock', 'cipher')}
    salt = base64.b64decode(document['unlock']['salt'], validate=True)
    return gcm_open(key(unlock, salt), base64.b64decode(document['iv'], validate=True),
                    base64.b64decode(document['payload'], validate=True), additional_data(public))
