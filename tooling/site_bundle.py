"""Encrypted site bundles (opxy-site-bundle/3): machines a site lists but does not publish, unlocked in the
browser by a file the person owns, then selectable like the site's own machines (docs/catalog.md#encrypted-site-bundles).

A bundle is made against ONE site kit (tooling/browser_kit.py), from a second kit exported the same way from the
site's collection with the bundle's machines added after the site's (`combined`). It carries what the combined kit
has beyond the site's: those machines' kit entries, their objects (and their larger layout units), their on-chip
loader plans and verdicts, and their notices; and what the SDK adds for them alone: service units and arithmetic
runtime members a selection links only with such a machine, the stock addresses they name and the fallbacks for
their entry points. Nothing of the site's may change (its SDK objects, hot-code plan, extensions, profile, its
machines and theirs): the site builds its shared units for the bundle's SDK features (catalog/bundles.json
"features", tooling/machines.py site_features) and reserves its machines' numbers. seal() refuses a bundle whose
splice into the site kit is not exactly the combined kit,
the record of which machines the package linked aside. The builder's splice (builder/site-bundle.mjs spliceBundle) is
splice() here, so a selection with the bundle's machines links as a native build of the combined collection does.

The bundle is one JSON document: a public listing (title, an optional short tag the builder shows on its machines'
cards, the machines' ID, name, title, kind and description, the unlock file's label, optional steps saying how to get
it, the key salt and the wrapped keys, and what the payload relies on in the site kit, requirements()) and the
AES-256-GCM payload. The payload is sealed under a random content key, which the listing carries once for each
accepted unlock file, wrapped (AES-256-GCM) under that file's key: HKDF-SHA-256 of its SHA-256 with the salt and
KEY_INFO. So one bundle opens with any of several files (builds of one file that differ), and the listing holds
nothing derived from a file but the wrapped keys. The listing is the payload's additional data, so a changed listing
(wrapped keys included) fails as a wrong file does. The check on load: the site kit still holds every part the
listing requires, unchanged (unmet()). A later site release that leaves those parts alone lists the same bundle; one
that changes any of them needs the bundle sealed again.

A site whose OS loads machines from files (a loader base, `sdk.py kit --loader-base`) takes a bundle of those files
instead (opxy-site-bundle/4, seal_packages): its payload holds each machine's package index entry and `.xymod` bytes,
which become the site's own packages once unlocked, and with their preview files (opxy-site-bundle/5) and their
grayscale designs' own files (opxy-site-bundle/6) those too,
which the builder then takes from the bundle, never from the site. Nothing of it is linked into the site's OS, so it requires only a
loader that takes its files (unmet_packages), and opens against later site kits without sealing it again.

An ownership check, not DRM: anyone with the unlock file can unlock it, and the unlocked machines are in that
browser's memory. AES-GCM is written here against the standard library only, as the SDK needs no packages; the
browser decrypts with WebCrypto, so every seal is also opened by an independent implementation
(tests/test_site_bundle.py). Sealing runs at about half a megabyte a second.
"""
import argparse
import base64
import copy
import hashlib
import hmac
import itertools
import json
import os
from pathlib import Path
import re
import struct
import sys
import zlib

from . import startup_label
from .formats import require
from .machines import BUNDLE_CATALOG

FORMAT = 'opxy-site-bundle/3'
# A bundle of machine files (loadable packages) in place of objects for the site's kit (seal_packages).
PACKAGES_FORMAT = 'opxy-site-bundle/4'
# Format 4 with each machine's browser preview file beside its file (tooling/package_preview.py). A builder that reads
# only format 4 would ask the site for a bundle machine's preview, so these carry their own number.
PREVIEWS_FORMAT = 'opxy-site-bundle/5'
# One of these whose machines have grayscale designs with their own display code, each in a file of its own
# (tooling/native/loaded.py grayscale_record): a site that reads only format 5 refuses their entries.
GRAYSCALE_FORMAT = 'opxy-site-bundle/6'
FILE_FORMATS = (PACKAGES_FORMAT, PREVIEWS_FORMAT, GRAYSCALE_FORMAT)
# The formats a listing may have: the second sealed the payload under the unlock file's key itself, with no wrapped keys.
FORMATS = ('opxy-site-bundle/2', FORMAT, *FILE_FORMATS)
# The key's HKDF info, unchanged since the first format: a key a browser kept still opens a bundle sealed again with
# the same salt and file (in the third format, the wrapped key sealed to that file).
KEY_INFO = b'opxy-site-bundle/1'
# The most unlock files a bundle accepts (builder/site-bundle.mjs UNLOCK_FILES), and one wrapped key's bytes: its IV,
# the 32-byte content key and the tag.
UNLOCK_FILES = 16
WRAP_BYTES = 12 + 32 + 16
CIPHER = 'AES-256-GCM'
UNLOCK_KIND = 'file-sha256'
# The bundle file, as the builder fetches it (builder/core.mjs BUNDLE_LIMIT), and the unlock file.
MAX_BUNDLE_BYTES = 64 * 1024 * 1024
MAX_UNLOCK_BYTES = 64 * 1024 * 1024
TEXT_LIMITS = dict(title=80, label=160, name=80, description=160, machine_title=40, tag=16, help_step=300)
# The most steps an unlock's optional help lists (builder/site-bundle.mjs HELP_STEPS).
HELP_STEPS = 8
SALT_BYTES = 32
IV_BYTES = 12
# The most machines a listing holds (builder/core.mjs readBundle).
LISTING_MACHINES = 64
# Kit keys a bundle never compares: the bundles the site lists.
UNSIGNED_KEYS = ('bundles',)
# Kit keys a splice changes: everything else is the site's own.
SPLICED_KEYS = ('machines', 'objects', 'layoutObjects', 'graphicsObjects', 'l2', 'notices', 'definitions', 'serviceFallbacks')
# Kit keys the combined kit may differ in without the splice: the machines its own package linked
# (check_browser_kit's reference selection), which a site kit keeps.
IGNORED_KEYS = ('linked',)


def text(value, limit, what, empty=False):
    """Plain listing text, as builder/site-bundle.mjs printable() takes it (tests/fixtures/site_bundle_text.json): no
    control characters, and none outside the Basic Multilingual Plane, which the browser holds as surrogate pairs and
    refuses, so its canonical JSON and its length are the browser's."""
    require(isinstance(value, str) and (empty or value) and len(value) <= limit and
            not any(ord(c) < 0x20 or ord(c) == 0x7f or 0xd800 <= ord(c) <= 0xdfff or ord(c) > 0xffff for c in value),
            f'The bundle {what} must be 1 to {limit} printable characters' if not empty else
            f'The bundle {what} must be at most {limit} printable characters')
    return value


def help_steps(value):
    """An unlock's optional help, as builder/site-bundle.mjs validHelp() takes it (tests/fixtures/site_bundle_help.json):
    1 to 8 steps saying how to get the unlock file, each plain listing text the builder shows as text, never markup."""
    require(isinstance(value, list) and 0 < len(value) <= HELP_STEPS,
            f'The unlock help must be 1 to {HELP_STEPS} steps')
    for step in value:
        text(step, TEXT_LIMITS['help_step'], 'unlock help step')
    return value


# A path inside an unlock folder (generated content): relative, '/'-separated, no empty, '.' or '..' part, at most
# 160 characters of letters, digits, space, '.', '_' and '-' (builder/site-bundle.mjs validPath).
FOLDER_PATH = re.compile(r'^(?!.*(?:^|/)\.{1,2}(?:/|$))[A-Za-z0-9 ._-]+(?:/[A-Za-z0-9 ._-]+)*$')
FOLDER_FILES = 256


def folder_path(value):
    require(isinstance(value, str) and len(value) <= 160 and FOLDER_PATH.fullmatch(value) is not None,
            f'Invalid unlock folder path: {value!r}')
    return value


def valid_wraps(value):
    """A listing's wrapped keys as builder/site-bundle.mjs readBundle takes them: 1 to 16 distinct base64 strings of
    WRAP_BYTES each."""
    try:
        return (isinstance(value, list) and 0 < len(value) <= UNLOCK_FILES and len(set(value)) == len(value) and
                all(isinstance(w, str) and len(base64.b64decode(w, validate=True)) == WRAP_BYTES for w in value))
    except ValueError:
        return False


def valid_unlock(unlock, format=FORMAT):
    """A listing's unlock as builder/site-bundle.mjs readBundle takes it, without raising. `folder`, when present, is
    the path of the unlock file inside the folder the builder asks for (a bundle with generated content), and
    `version`, only beside it, the path of a file in that folder whose text names the unlock file's version, which the
    builder shows when the file opens none of the wrapped keys. The third format has `wraps`, the second none."""
    wrapped = format != FORMATS[0]
    try:
        return (isinstance(unlock, dict) and
                set(unlock) - {'help', 'folder', 'version'} == {'kind', 'label', 'salt', *(['wraps'] if wrapped else [])}
                and unlock['kind'] == UNLOCK_KIND and bool(text(unlock['label'], TEXT_LIMITS['label'], 'label')) and
                isinstance(unlock['salt'], str) and ('help' not in unlock or bool(help_steps(unlock['help']))) and
                ('folder' not in unlock or bool(folder_path(unlock['folder']))) and
                ('version' not in unlock or 'folder' in unlock and bool(folder_path(unlock['version']))) and
                (not wrapped or valid_wraps(unlock['wraps'])))
    except ValueError:
        return False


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
    require(len(sealed) >= 16, 'This file does not unlock these machines.')
    w, tables, mask = _gcm(key, iv)
    data, tag = sealed[:-16], sealed[-16:]
    require(hmac.compare_digest((mask ^ _ghash(tables, aad, data)).to_bytes(16, 'big'), tag),
            'This file does not unlock these machines.')
    return _counter(w, iv, data)


def hkdf(ikm, salt, info, length=32):
    """HKDF-SHA-256 (RFC 5869), as WebCrypto derives it."""
    prk = hmac.new(salt, ikm, hashlib.sha256).digest()
    out, block = b'', b''
    for n in range(1, -(-length // 32) + 1):
        block = hmac.new(prk, block + info + bytes([n]), hashlib.sha256).digest()
        out += block
    return out[:length]


def read_salt(value):
    """A salt given as base64 (an earlier bundle's unlock.salt), 16 to 64 bytes as the browser reads it."""
    try:
        salt = base64.b64decode(value, validate=True)
    except ValueError:
        salt = b''
    require(16 <= len(salt) <= 64, "The salt must be base64 of 16 to 64 bytes, as an earlier bundle's unlock.salt")
    return salt


def read_unlock(path):
    """The unlock file's bytes, for key() only."""
    path = Path(path)
    require(path.is_file() and 0 < path.stat().st_size <= MAX_UNLOCK_BYTES,
            f'The unlock file must be a file of 1 byte to 64 MiB: {path}')
    return path.read_bytes()


def key(unlock, salt):
    """An unlock file's key from its bytes: only their SHA-256 is used, and never stored. It opens the wrapped key
    sealed to that file (the second format: the payload itself)."""
    require(0 < len(unlock) <= MAX_UNLOCK_BYTES, 'The unlock file must hold 1 byte to 64 MiB')
    return hkdf(hashlib.sha256(unlock).digest(), salt, KEY_INFO)


def wrap(file_key, content_key, iv):
    """The content key sealed under one unlock file's key, as the listing carries it: base64 of the IV, then the
    AES-256-GCM ciphertext and tag (no additional data: the payload's covers the whole listing)."""
    return base64.b64encode(iv + gcm_seal(file_key, iv, content_key)).decode('ascii')


def unwrap(file_key, wraps):
    """The content key the first of these wrapped keys that opens under this file's key holds, else ValueError."""
    for value in wraps:
        data = base64.b64decode(value, validate=True)
        try:
            return gcm_open(file_key, data[:IV_BYTES], data[IV_BYTES:])
        except ValueError:
            continue
    raise ValueError('This file does not unlock these machines.')


def canonical(value):
    """Canonical JSON (sorted keys, no spaces), as builder/core.mjs canonicalJson writes it."""
    return json.dumps(value, sort_keys=True, separators=(',', ':'), ensure_ascii=False).encode('utf-8')


def traits(machines):
    """The kinds and features of these machines, which turn profile services on (builder/core.mjs activeServices)."""
    return {t for m in machines for t in [m.get('kind'), *m.get('features', [])]}


def alternatives(kit, names):
    """The objects builder settings link in place of these SDK objects (builder/core.mjs linkKit): each unit
    capability's object for each of its values (kit.unitSources) and each switch's (kit.switchUnits), by where the kit
    lists it, to its SHA-256."""
    out = {}
    for capability, values in (kit.get('unitSources') or {}).items():
        for value, entries in values.items():
            for o in entries:
                if o['name'] in names:
                    out[f'units/{capability}/{value}/{o["name"]}'] = o['sha256']
    for capability, entries in (kit.get('switchUnits') or {}).items():
        for o in entries:
            if o['name'] in names:
                out[f'switch/{capability}/{o["name"]}'] = o['sha256']
    return out


def symbol_names(objects):
    """Every global name these kit objects define or import."""
    return {n for o in objects for names in object_names(base64.b64decode(o['bytes'])) for n in names}


# SDK objects no bundle relies on: the boot label, whose texts are the release version (tooling/startup_label.py), and
# which only the stock startup hook and the SDK's own project files use.
UNBOUND = (startup_label.OBJECT,)


def requirements(site, payload):
    """What a bundle's payload relies on in the site kit, which its listing names and the builder checks before
    unlocking (builder/site-bundle.mjs unmet), so that a site kit meeting them takes the splice exactly as the one it
    was sealed against:

    - the kit format, the profile (the ABI, the stock OS and its addresses, the services) and the fixed numbers;
    - by SHA-256, every SDK object but the arithmetic runtime members and the boot label (every unit may be linked
      beside a bundle machine, and many read every selected machine's records), the runtime members a name these or
      the bundle's objects import resolves to, at any depth, and every object a builder setting links in place of
      one of them;
    - the stock addresses and service fallbacks those names resolve to, and the numbers reserved for its machines;
    - absent: what the bundle adds and the splice refuses to find in the site (its machines' IDs and prefixes, its
      objects' names, its units' services and the kinds or features that turn them on, the names its runtime
      members define and its stock addresses, fallbacks and on-chip loader keys); its runtime members, each of which
      the site may hold byte for byte instead.

    Anything else of the site's (its machines, new SDK objects, its version, settings that rebuild no SDK object) may
    change and the bundle still splices and links. Adding or updating an extension, turning on a new service or
    offering hot code rebuilds required units (the collection units, the startup unit, every unit with hot code), so
    such a release refuses the bundle until it is sealed again."""
    profile = site.get('profileSource')
    require(isinstance(profile, str), 'The site kit carries no profile')
    sdk = [o for o in site['objects'] if o.get('owner') is None]
    machines = payload['machines']
    require(all(isinstance(m.get('prefix'), str) and m['prefix'] for m in machines),
            'Every bundle machine needs its prefix')
    symbols = {o['name']: object_names(base64.b64decode(o['bytes'])) for o in sdk}
    kept = {o['name'] for o in sdk if o.get('runtime') is not True and o['name'] not in UNBOUND}
    shared = [e['object'] for e in payload.get('shared', [])]
    carried = [*payload['objects'], *payload.get('layoutObjects', []), *payload.get('graphicsObjects', []), *shared]
    own, pending = set(), []
    for o in carried:
        defined, imported = object_names(base64.b64decode(o['bytes']))
        own |= defined
        pending += imported
    for name in kept:
        pending += symbols[name][1]
    definers = {}
    for name, (defined, _imported) in symbols.items():
        for symbol in defined:
            definers.setdefault(symbol, []).append(name)
    stock, fallbacks, seen = {}, {}, set()
    while pending:
        symbol = pending.pop()
        if symbol in seen or symbol in own:
            continue
        seen.add(symbol)
        for name in definers.get(symbol, []):
            if name not in kept and name not in UNBOUND:
                kept.add(name)
                pending += symbols[name][1]
        if symbol in site.get('definitions', {}):
            stock[symbol] = site['definitions'][symbol]
        for service, entries in site.get('serviceFallbacks', {}).items():
            if symbol in entries:
                fallbacks.setdefault(service, {})[symbol] = entries[symbol]
                pending.append(entries[symbol])
    from .machines import reserved_name
    names = {reserved_name(m['id']) for m in machines}
    reserved = {r['machine']: r['numbers'] for r in site.get('reserved', []) if r['machine'] in names}
    units = [o for o in shared if o.get('runtime') is not True]
    services = site.get('profile', {}).get('services', {})
    absent = dict(
        ids=sorted(m['id'] for m in machines), prefixes=sorted({m['prefix'] for m in machines}),
        objects=sorted(o['name'] for o in [*payload['objects'], *units]),
        services=sorted({o['service'] for o in units}),
        traits=sorted({u for o in units for u in services.get(o['service'], [])}),
        names=sorted(set(payload.get('definitions', {}))),
        fallbacks={s: sorted(e) for s, e in payload.get('serviceFallbacks', {}).items()})
    if 'l2' in payload:
        absent['l2'] = {part: sorted(keys) for part, keys in payload['l2'].items()}
    runtime = {o['name']: dict(sha256=o['sha256'], names=sorted(object_names(base64.b64decode(o['bytes']))[0]))
               for o in shared if o.get('runtime') is True}
    requires = dict(kit=site['format'], profile=hashlib.sha256(base64.b64decode(profile)).hexdigest(),
                    fixed=site.get('fixed', {}), objects={o['name']: o['sha256'] for o in sdk if o['name'] in kept},
                    alternatives=alternatives(site, kept), definitions=stock, serviceFallbacks=fallbacks,
                    reserved=reserved, absent=absent, runtime=runtime)
    require(valid_requirements(requires), 'Unsupported site kit numbers')
    return requires


REQUIRED_KEYS = ('absent', 'alternatives', 'definitions', 'fixed', 'kit', 'objects', 'profile', 'reserved', 'runtime',
                 'serviceFallbacks')
# Numbers a listing holds (stock addresses and machine numbers): integers the browser holds exactly.
SAFE = 2 ** 53 - 1


def valid_requirements(value):
    """A listing's requirements as builder/site-bundle.mjs readBundle takes them, without raising."""
    plain = lambda v: isinstance(v, dict)
    digest = lambda v: isinstance(v, str) and re.fullmatch(r'[0-9a-f]{64}', v) is not None
    number = lambda v: type(v) is int and -SAFE <= v <= SAFE
    numbers = lambda v: plain(v) and all(number(n) for n in v.values())
    strings = lambda v: isinstance(v, list) and all(isinstance(s, str) for s in v)
    try:
        absent = value['absent']
        return (plain(value) and sorted(value) == list(REQUIRED_KEYS) and isinstance(value['kit'], str) and
                digest(value['profile']) and plain(value['fixed']) and all(numbers(v) for v in value['fixed'].values())
                and plain(value['objects']) and all(digest(v) for v in value['objects'].values()) and
                plain(value['alternatives']) and all(digest(v) for v in value['alternatives'].values()) and
                numbers(value['definitions']) and
                plain(value['serviceFallbacks']) and all(plain(e) and all(isinstance(v, str) for v in e.values())
                                                         for e in value['serviceFallbacks'].values()) and
                plain(value['reserved']) and all(numbers(n) for n in value['reserved'].values()) and
                plain(absent) and set(absent) - {'l2'} == {'ids', 'prefixes', 'objects', 'services', 'traits', 'names',
                                                          'fallbacks'} and
                all(strings(absent[k]) for k in ('ids', 'prefixes', 'objects', 'services', 'traits', 'names')) and
                plain(absent['fallbacks']) and all(strings(v) for v in absent['fallbacks'].values()) and
                ('l2' not in absent or plain(absent['l2']) and all(strings(v) for v in absent['l2'].values())) and
                plain(value['runtime']) and all(plain(r) and sorted(r) == ['names', 'sha256'] and digest(r['sha256']) and
                                                strings(r['names']) for r in value['runtime'].values()))
    except (TypeError, KeyError):
        return False


def unmet(kit, requires):
    """The first part of the site kit a bundle requires that it lacks, holds changed or should not hold (a name),
    else None: the builder's check before unlocking (builder/site-bundle.mjs unmet). A site kit that meets them all
    takes the bundle's splice (tests/test_site_bundle.py). A bundle of packages has its own (unmet_packages)."""
    if 'interface' in requires:
        return unmet_packages(kit, requires)
    if kit.get('format') != requires['kit']:
        return 'format'
    source = kit.get('profileSource')
    if not isinstance(source, str) or hashlib.sha256(base64.b64decode(source)).hexdigest() != requires['profile']:
        return 'profile'
    if kit.get('fixed', {}) != requires['fixed']:
        return 'fixed'
    objects = {o['name']: o for o in kit['objects']}
    for name, digest in requires['objects'].items():
        if objects.get(name, {}).get('owner', '') is not None or objects[name].get('sha256') != digest:
            return name
    if alternatives(kit, set(requires['objects'])) != requires['alternatives']:
        return 'alternatives'
    for name, value in requires['definitions'].items():
        if kit.get('definitions', {}).get(name) != value:
            return name
    had = kit.get('serviceFallbacks', {})
    for service, entries in requires['serviceFallbacks'].items():
        for name, value in entries.items():
            if had.get(service, {}).get(name) != value:
                return name
    reserved = {r['machine']: r['numbers'] for r in kit.get('reserved', [])}
    for machine, numbers in requires['reserved'].items():
        if reserved.get(machine) != numbers:
            return machine
    # What the splice refuses to find (splice): the bundle's machines, objects, units and what turns them on.
    absent = requires['absent']
    for p in (kit.get('packages') or {}).get('packages', []):
        if p['id'] in absent['ids']:
            return p['id']
    for m in kit['machines']:
        if m['id'] in absent['ids'] or m.get('prefix') in absent['prefixes']:
            return m['id']
    for name in absent['objects']:
        if name in objects:
            return name
    for o in kit['objects']:
        if o.get('service') in absent['services']:
            return o['name']
    for t in traits(kit['machines']) & set(absent['traits']):
        return t
    for service, names in absent['fallbacks'].items():
        for name in names:
            if name in had.get(service, {}):
                return name
    if 'l2' in absent:
        if not isinstance(kit.get('l2'), dict):
            return 'l2'
        for part, keys in absent['l2'].items():
            for name in keys:
                if name in kit['l2'].get(part, {}):
                    return name
    # A runtime member the site holds byte for byte is the bundle's; any other must be new to it.
    fresh = {name: r for name, r in requires['runtime'].items()
             if not (objects.get(name, {}).get('runtime') is True and objects[name].get('sha256') == r['sha256'])}
    for name in fresh:
        if name in objects:
            return name
    taken = None
    for name in [*absent['names'], *(n for r in fresh.values() for n in r['names'])]:
        if taken is None:
            taken = set(kit.get('definitions', {})) | {k for e in had.values() for k in e} | symbol_names(kit['objects'])
        if name in taken:
            return name
    return None


def listed(m):
    """One machine as the listing shows it before unlocking."""
    # The public listing carries the role. The sealed payload keeps the native record kind.
    kind = 'controller' if m['kind'] == 'synth' and 'auxTrack' in m.get('features', ()) else m['kind']
    row = dict(id=m['id'], name=text(m['name'], TEXT_LIMITS['name'], 'machine name'), kind=kind,
               description=text(m['description'], TEXT_LIMITS['description'], 'machine description', empty=True))
    if 'title' in m:
        row['title'] = text(m['title'], TEXT_LIMITS['machine_title'], 'machine title')
    return row


def first_shared(objects):
    """Where a kit's SDK objects start: machine objects come first, in collection order (tooling/native.py plan)."""
    return next((i for i, o in enumerate(objects) if o.get('owner') is None), len(objects))


def object_names(data):
    """The global symbols one kit object defines and those it imports, as builder/core.mjs readObject reads them
    (and with its bounds)."""
    from .runtime import symbols
    require(52 <= len(data) <= 1024 * 1024, 'Object size outside bounds')
    return symbols(data)


def splice(site, payload):
    """The site kit with a bundle's machines (its decrypted payload), as builder/site-bundle.mjs spliceBundle makes
    it, refusing what it refuses with the same messages (tests/fixtures/site_bundle_splices.json): anything that
    would replace or shadow the site's own parts, so a selection of site machines alone links as before."""
    if 'packages' in payload:
        return splice_packages(site, payload)
    require('generated' not in payload, "This bundle's generated content has not been made: unlock it with its folder.")
    kit = copy.deepcopy(site)
    machines = payload['machines']
    ids = {m['id'] for m in machines}
    require(all(x['id'] != m['id'] and x.get('prefix') != m.get('prefix') for m in machines for x in kit['machines']),
            "A bundle machine is already one of this site's machines.")
    require(not ids & {p['id'] for p in (kit.get('packages') or {}).get('packages', [])},
            "A bundle machine is already one of this site's loadable synths.")
    require(all(type(m.get('guiPageBytes', 0)) is int and 0 <= m.get('guiPageBytes', 0) < 1 << 53 for m in machines),
            'Unsupported site bundle machines')
    names = {o['name'] for o in kit['objects']}

    def owned(o):
        return (isinstance(o, dict) and o.get('owner') in ids and isinstance(o.get('name'), str) and
                o['name'].startswith(o['owner'] + '/') and not {'service', 'extension', 'runtime'} & set(o))
    require(all(owned(o) for o in payload['objects']) and
            all(any(o['owner'] == i for o in payload['objects']) for i in ids) and
            all(o['name'] not in names for o in payload['objects']), 'Unsupported site bundle objects')
    at = first_shared(kit['objects'])
    kit['machines'] = kit['machines'] + machines
    kit['objects'] = kit['objects'][:at] + payload['objects'] + kit['objects'][at:]
    kit['notices'] = kit['notices'] + payload['notices']
    if 'layoutObjects' in payload:
        require(isinstance(payload['layoutObjects'], list) and all(owned(o) for o in payload['layoutObjects']),
                'Unsupported site bundle objects')
        expanded = (kit.get('layoutObjects') or {}).get('expanded', [])
        kit['layoutObjects'] = dict(expanded=expanded + payload['layoutObjects'])
    if 'graphicsObjects' in payload:
        # A grayscale design's own display units (SDK 1.45), each in place of one of the bundle's own objects.
        require(isinstance(payload['graphicsObjects'], list) and all(owned(o) for o in payload['graphicsObjects']),
                'Unsupported site bundle objects')
        grayscale = (kit.get('graphicsObjects') or {}).get('grayscale', [])
        kit['graphicsObjects'] = dict(grayscale=grayscale + payload['graphicsObjects'])
    if 'l2' in payload:
        require(isinstance(kit.get('l2'), dict),
                'This bundle carries on-chip loader plans, which this site does not.')
        parts = ('plans', 'left', 'verdicts')
        l2 = payload['l2']
        require(isinstance(l2, dict) and set(l2) <= set(parts) and all(isinstance(l2[p], dict) for p in l2) and
                all(k in ids for p in ('plans', 'left') for k in l2.get(p, {})) and
                all(k not in kit['l2'].get(p, {}) for p in parts for k in l2.get(p, {})),
                'Unsupported site bundle plans')
        kit['l2'] = {p: dict(kit['l2'].get(p, {}), **l2.get(p, {})) for p in parts}

    # The SDK's additions for these machines (see spliceBundle): service units for services only bundle machines
    # turn on, arithmetic runtime members, each after every machine's objects; the stock addresses they name and the
    # fallbacks for their services' entry points. A member's globals and a stock address name nothing the site
    # already names (taken).
    def fallback_names(fallbacks):
        return {k for entries in (fallbacks if isinstance(fallbacks, dict) else {}).values()
                for k in (entries if isinstance(entries, dict) else {})}
    taken = []

    def site_names():
        if not taken:
            found = set(kit.get('definitions', {}))
            found |= fallback_names(kit.get('serviceFallbacks')) | fallback_names(payload.get('serviceFallbacks'))
            for o in site['objects']:
                found.update(*object_names(base64.b64decode(o['bytes'])))
            taken.append(found)
        return taken[0]

    def additive(o):
        if o.get('runtime') is True:
            return ('service' not in o and o['name'].startswith('sdk/runtime/') and
                    not object_names(base64.b64decode(o['bytes']))[0] & site_names())
        users = kit.get('profile', {}).get('services', {}).get(o.get('service'))
        return ('runtime' not in o and isinstance(o.get('service'), str) and
                isinstance(users, list) and bool(users) and
                # One of the bundle's machines uses it and none of the site's (a service several
                # features share, such as a kit's two envelopes, may have users neither declares).
                any(u in traits(machines) for u in users) and not any(u in traits(site['machines']) for u in users) and
                all(x.get('service') != o['service'] for x in site['objects']))

    if 'shared' in payload:
        # Each at its place among the SDK's objects (counted from the first), or after them all where this site has
        # fewer. A runtime member the site already holds byte for byte is the site's.
        shared, objects = payload['shared'], kit['objects']
        held = {(o['name'], o.get('sha256')) for o in site['objects'] if o.get('runtime') is True}
        if isinstance(shared, list):
            shared = [e for e in shared if not (isinstance(e, dict) and isinstance(e.get('object'), dict) and
                                                e['object'].get('runtime') is True and
                                                (e['object'].get('name'), e['object'].get('sha256')) in held)]
        first = first_shared(objects)
        require(isinstance(shared, list) and all(
            isinstance(e, dict) and set(e) == {'at', 'object'} and type(e['at']) is int and e['at'] >= 0 and
            (i == 0 or e['at'] > shared[i - 1]['at']) and isinstance(e['object'], dict) and
            'owner' in e['object'] and e['object']['owner'] is None and isinstance(e['object'].get('name'), str) and
            e['object']['name'].startswith('sdk/') and 'extension' not in e['object'] and
            isinstance(e['object'].get('bytes'), str) and additive(e['object']) and
            all(o['name'] != e['object']['name'] for o in objects)
            for i, e in enumerate(shared)), 'Unsupported site bundle objects')
        kit['objects'] = list(objects)
        for entry in shared:
            kit['objects'].insert(min(first + entry['at'], len(kit['objects'])), entry['object'])
    if 'definitions' in payload:
        definitions = payload['definitions']
        require(isinstance(definitions, dict) and all(
            type(v) is int and k not in site_names() for k, v in definitions.items()),
            'Unsupported site bundle definitions')
        kit['definitions'] = dict(kit.get('definitions', {}), **definitions)
    if 'serviceFallbacks' in payload:
        had = kit.get('serviceFallbacks', {})
        fallbacks = payload['serviceFallbacks']
        require(isinstance(fallbacks, dict) and all(
            isinstance(entries, dict) and
            all(isinstance(v, str) and k not in had.get(service, {}) for k, v in entries.items())
            for service, entries in fallbacks.items()), 'Unsupported site bundle fallbacks')
        kit['serviceFallbacks'] = {**had, **{service: {**had.get(service, {}), **entries}
                                             for service, entries in fallbacks.items()}}
    return kit


def differences(a, b, path=''):
    """Where two JSON values differ, for a refusal (at most a few)."""
    if isinstance(a, dict) and isinstance(b, dict):
        out = [path + '/' + k for k in sorted(set(a) ^ set(b))]
        for k in sorted(set(a) & set(b)):
            out += differences(a[k], b[k], path + '/' + k)
        return out
    if isinstance(a, list) and isinstance(b, list) and len(a) == len(b):
        return [d for i, (x, y) in enumerate(zip(a, b)) for d in differences(x, y, f'{path}[{i}]')]
    return [] if a == b else [path or '/']


def carve(site, combined):
    """The payload a bundle carries: what the combined kit has beyond the site kit, for the machines it adds after
    the site's. Refused unless splice(site, payload) is the combined kit (IGNORED_KEYS and UNSIGNED_KEYS aside)."""
    for kit in (site, combined):
        require('platformExtensions' not in kit and
                all('platformExtensions' not in item for item in (*kit['machines'], *kit.get('extensions', []))),
                'Local platform extensions cannot be sealed in a site bundle')
    count = len(site['machines'])
    ids = [m['id'] for m in combined['machines'][count:]]
    require(ids, 'The combined kit adds no machines to the site kit')
    require(len(ids) <= LISTING_MACHINES, f'A bundle holds 1 to {LISTING_MACHINES} machines; this one has {len(ids)}')
    owned = set(ids)
    payload = dict(machines=combined['machines'][count:],
                   objects=[o for o in combined['objects'] if o.get('owner') in owned],
                   notices=combined['notices'][len(site['notices']):])
    moved = [o for o in (combined.get('layoutObjects') or {}).get('expanded', []) if o.get('owner') in owned]
    if moved:
        payload['layoutObjects'] = moved
    looks = [o for o in (combined.get('graphicsObjects') or {}).get('grayscale', []) if o.get('owner') in owned]
    if looks:
        payload['graphicsObjects'] = looks
    if 'l2' in combined:
        extra = {part: {k: v for k, v in combined['l2'].get(part, {}).items() if k not in site.get('l2', {}).get(part, {})}
                 for part in ('plans', 'left', 'verdicts')}
        if any(extra.values()):
            payload['l2'] = extra
    # Additions to the SDK's part, never changes: service units and runtime members the site kit lacks, stock
    # addresses and fallbacks it does not name.
    names = {o['name'] for o in site['objects']}
    added = [(i, o) for i, o in enumerate(combined['objects']) if o.get('owner') is None and o['name'] not in names]
    other = [o['name'] for _i, o in added if not (o.get('service') or o.get('runtime'))]
    require(not other, 'The combined kit adds SDK objects a bundle cannot carry (neither a service unit nor a '
                       'runtime member): ' + ', '.join(other))
    first = first_shared(combined['objects'])
    shared = [dict(at=i - first, object=o) for i, o in added]
    if shared:
        payload['shared'] = shared
    definitions = {k: v for k, v in combined.get('definitions', {}).items() if k not in site.get('definitions', {})}
    if definitions:
        payload['definitions'] = definitions
    had = site.get('serviceFallbacks', {})
    fallbacks = {service: {k: v for k, v in entries.items() if k not in had.get(service, {})}
                 for service, entries in combined.get('serviceFallbacks', {}).items()}
    fallbacks = {service: entries for service, entries in fallbacks.items() if entries}
    if fallbacks:
        payload['serviceFallbacks'] = fallbacks
    drop = lambda kit: {k: v for k, v in kit.items() if k not in UNSIGNED_KEYS + IGNORED_KEYS}
    wrong = differences(drop(splice(site, payload)), drop(combined))
    require(not wrong, "The combined kit is not the site kit with these machines added; it differs at " +
            ', '.join(wrong[:12]) + (f' and {len(wrong) - 12} more' if len(wrong) > 12 else '') +
            ". Export it from the site's collection, extensions and settings with the machines after the site's.")
    return payload


# Generated content (docs/catalog.md#generated-content): parts of the payload a bundle leaves out and has made again at
# unlock, in the browser, by a generator its payload carries, from files in a folder the person chooses. The parts are
# data symbols of its machines' objects (their bytes zeroed; also wherever the same bytes sit in a machine's preview
# Wasm) and whole fields of its machine entries (artwork, presets). Each part keeps its SHA-256, and each object its own,
# so the builder links only what was sealed, byte for byte, or refuses.
GENERATED_FIELDS = ('artwork', 'presets', 'grayscaleArtwork')
GENERATOR_BYTES = 4 * 1024 * 1024
# What the builder reads from an unlock folder (builder/site-bundle.mjs readFolder): each file and all together.
FOLDER_FILE_BYTES = 64 * 1024 * 1024
FOLDER_BYTES = 256 * 1024 * 1024
# The integers a generated field may hold: those the browser reads exactly (Number.isSafeInteger).
SAFE_INTEGER = 2 ** 53 - 1
# The smallest symbol whose bytes are also looked for in a preview Wasm.
PREVIEW_MINIMUM = 8


def field_digest(value):
    """SHA-256 of a generated machine field as canonical JSON (builder/site-bundle.mjs fieldDigest)."""
    def walk(v):
        require(v is None or isinstance(v, (str, bool, dict, list)) or type(v) is int and abs(v) <= SAFE_INTEGER,
                'A generated field holds only strings, integers (within 2^53 - 1), booleans, null, lists and objects')
        for x in (v.values() if isinstance(v, dict) else v if isinstance(v, list) else ()):
            walk(x)
    walk(value)
    return hashlib.sha256(canonical(value)).hexdigest()


def data_symbols(data):
    """The data symbols of one object: (name, file offset, size) for each OBJECT symbol of an allocated, initialized,
    non-executable section, and whether a relocation writes into its bytes."""
    from .formats import elf_sections
    headers = [h for _at, h in elf_sections(data)]
    tables = [h for h in headers if h[1] == 2]
    require(len(tables) == 1, 'Expected one object symbol table')
    table = tables[0]
    strings = headers[table[6]]
    text_ = data[strings[4]:strings[4] + strings[5]]
    relocated = {}
    for h in headers:
        if h[1] == 4:
            for at in range(h[4], h[4] + h[5], 12):
                offset, info = struct.unpack_from('<II', data, at)
                size = 4 if info & 255 == 18 else 2
                start = offset - 2 if info & 255 in (10, 13) else offset
                relocated.setdefault(h[7], []).append((start, offset + size))
    out = []
    for at in range(table[4], table[4] + table[5], 16):
        name_at, value, size, info, _other, section = struct.unpack_from('<IIIBBH', data, at)
        if info & 15 != 1 or not size or not 0 < section < len(headers):
            continue
        h = headers[section]
        if h[1] != 1 or not h[2] & 2 or h[2] & 4 or value + size > h[5]:
            continue
        name = text_[name_at:text_.find(b'\0', name_at)].decode('ascii')
        moved = any(a < value + size and value < b for a, b in relocated.get(section, []))
        out.append((name, h[4] + value, size, moved))
    return out


def read_folder(folder, paths):
    """The files of a folder at these paths, matched case-insensitively as the builder matches them."""
    folder = Path(folder)
    out = {}
    for path in paths:
        at = folder
        for part in path.split('/'):
            found = [c for c in at.iterdir() if c.name.lower() == part.lower()] if at.is_dir() else []
            require(len(found) == 1, f'{path} is not in {folder}' if not found else f'{path} is in {folder} twice')
            at = found[0]
        require(at.is_file(), f'{path} in {folder} is not a file')
        out[path] = at.read_bytes()
    return out


def pinned(spec, ids, files, keys=('data', 'grayscaleData', 'fields'), fields=GENERATED_FIELDS):
    """A generated-content spec checked against the machines `ids` it may name and the folder's `files` the generator
    reads (path -> bytes, or a list of the bytes each accepted folder holds there): its data, grayscale data and field
    rules, and the payload's 'generated' entry so far: the generator and the files' SHA-256, each path's distinct
    digests, sorted."""
    require(isinstance(spec, dict) and set(spec) <= {'generator', 'key', 'files', *keys} and
            isinstance(spec.get('generator'), str) and 0 < len(spec['generator'].encode('utf-8')) <= GENERATOR_BYTES,
            'A generated-content spec needs its generator (an ES module, at most 4 MiB) and nothing unknown')
    data_rules = spec.get('data', {})
    # A grayscale design's own units (graphicsObjects, SDK 1.45) keep their bytes in the payload unless grayscaleData
    # names their symbols too: the generator then makes those as the grayscale look's.
    grey_rules = spec.get('grayscaleData', {})
    field_rules = spec.get('fields', {})
    require(isinstance(data_rules, dict) and isinstance(grey_rules, dict) and isinstance(field_rules, dict) and
            set(data_rules) | set(grey_rules) | set(field_rules) <= set(ids),
            'A generated-content spec names a machine the bundle lacks')
    require(all(isinstance(v, list) and all(f in fields for f in v) for v in field_rules.values()),
            'Generated fields are ' + ', '.join(fields))
    paths = list(files)
    require(0 < len(paths) <= FOLDER_FILES and len({p.lower() for p in paths}) == len(paths),
            f'A generator reads 1 to {FOLDER_FILES} files, each once')
    files = {p: v if isinstance(v, list) else [v] for p, v in files.items()}
    for path in paths:
        folder_path(path)
        require(0 < len(files[path]) <= UNLOCK_FILES and all(isinstance(b, bytes) for b in files[path]),
                f'{path}: 1 to {UNLOCK_FILES} accepted files')
        require(all(len(b) <= FOLDER_FILE_BYTES for b in files[path]), f'{path} is over 64 MiB, more than the builder reads')
    require(sum(max(len(b) for b in v) for v in files.values()) <= FOLDER_BYTES,
            'The files a generator reads are over 256 MiB together')
    return data_rules, grey_rules, field_rules, dict(
        generator=spec['generator'], files={p: sorted({hashlib.sha256(b).hexdigest() for b in files[p]}) for p in sorted(paths)})


def leave_out(payload, spec, files):
    """The payload with the spec's parts left out and its 'generated' entry; `files` are the folder's files the
    generator reads, whose SHA-256 the payload pins (pinned)."""
    data_rules, grey_rules, field_rules, generated = pinned(spec, [m['id'] for m in payload['machines']], files)
    payload = copy.deepcopy(payload)
    generated.update(data=[], previews=[], fields=[])
    found, matched = {}, set()
    for part in ('objects', 'layoutObjects', 'graphicsObjects'):
        # A grayscale design's own units (SDK 1.45) may hold other bytes under a symbol's name: the generator makes
        # them as that look's (builder/site-bundle.mjs makeGenerated).
        look = 'grayscale' if part == 'graphicsObjects' else ''
        for o in payload.get(part, []):
            rules = [re.compile(r) for r in (grey_rules if look else data_rules).get(o['owner'], [])]
            if not rules:
                continue
            original = base64.b64decode(o['bytes'])
            data = bytearray(original)
            # Parts are read from the object as sealed, and may not overlap (an alias, or a struct and its member):
            # the builder fills each place only while it still holds zeros.
            taken = []
            for name, offset, size, moved in data_symbols(original):
                if not any(r.fullmatch(name) for r in rules):
                    continue
                matched.update((look, o['owner'], r.pattern) for r in rules if r.fullmatch(name))
                require(not moved, f'{o["name"]}: a relocation writes into {name}, so it cannot be generated')
                clash = next((n for n, a, b in taken if a < offset + size and offset < b), None)
                require(clash is None, f'{o["name"]}: {name} overlaps {clash}; generate one of them only')
                taken.append((name, offset, offset + size))
                part_bytes = original[offset:offset + size]
                digest = hashlib.sha256(part_bytes).hexdigest()
                require(found.setdefault((look, o['owner'], name), part_bytes) == part_bytes,
                        f'{name} differs between {o["owner"]} objects')
                generated['data'].append(dict(list=part, object=o['name'], machine=o['owner'], symbol=name,
                                              offset=offset, size=size, sha256=digest))
                data[offset:offset + size] = bytes(size)
            o['bytes'] = base64.b64encode(bytes(data)).decode('ascii')
    for machine, patterns in data_rules.items():
        require(any(m == machine for look, m, _ in found if not look), f'No data symbol of {machine} matches {patterns}')
        for pattern in patterns:
            require(('', machine, pattern) in matched, f'No data symbol of {machine} matches {pattern!r}')
    for machine, patterns in grey_rules.items():
        require(any(m == machine for look, m, _ in found if look),
                f'No data symbol of {machine}\'s grayscale design units matches {patterns}')
        for pattern in patterns:
            require(('grayscale', machine, pattern) in matched,
                    f'No data symbol of {machine}\'s grayscale design units matches {pattern!r}')
    # A part cut from a machine's own units must not ship in its grayscale design's units, sealed as they are: a design
    # unit holding the same bytes (its headers recompiled that data) names the symbol in grayscaleData, so it is cut
    # there too. Parts shorter than a preview's search, or all zeros, say nothing.
    for o in payload.get('graphicsObjects', []):
        unit = base64.b64decode(o['bytes'])
        for (look, machine, name), part_bytes in found.items():
            require(look or machine != o['owner'] or len(part_bytes) < PREVIEW_MINIMUM or not any(part_bytes) or
                    part_bytes not in unit,
                    f'{o["name"]}: its grayscale design unit still holds the bytes of {name}, which the bundle generates; '
                    'name the symbol in grayscaleData so they are cut there too')
    for m in payload['machines']:
        # Its preview, and its grayscale design's own (preview.grayscale, SDK 1.45), which may hold that look's parts.
        own = m.get('preview')
        designed = own.get('grayscale') if isinstance(own, dict) else None
        for target, preview in (('', own), ('grayscale', designed)):
            if isinstance(preview, dict) and isinstance(preview.get('wasm'), str):
                original = base64.b64decode(preview['wasm'])
                wasm = bytearray(original)
                taken = []
                # Longest first: a symbol whose bytes begin or continue a longer one's (one table extending another)
                # is found again inside that one's place, which brings those bytes back with it.
                for (look, machine, name), part_bytes in sorted(found.items(), key=lambda item: (-len(item[1]), item[0])):
                    if (look and not target) or machine != m['id'] or len(part_bytes) < PREVIEW_MINIMUM or not any(part_bytes):
                        continue
                    at = original.find(part_bytes)
                    while at >= 0:
                        end = at + len(part_bytes)
                        if any(a <= at and end <= b and (a, b) != (at, end) for _n, a, b in taken):
                            at = original.find(part_bytes, at + 1)
                            continue
                        # Symbols with the same bytes may share one place (the compiler merged them): both are recorded
                        # and the builder fills it once. A place that only partly overlaps another cannot be filled.
                        clash = next((n for n, a, b in taken if a < end and at < b and
                                      (a, b) != (at, end)), None)
                        require(clash is None, f"{m['id']}'s preview: the bytes of {name} overlap those of {clash}; "
                                               'generate one of them only')
                        taken.append((name, at, end))
                        generated['previews'].append(dict(machine=machine, symbol=name, offset=at, size=len(part_bytes),
                                                          sha256=hashlib.sha256(part_bytes).hexdigest(),
                                                          **({'look': look} if look else {}),
                                                          **({'preview': target} if target else {})))
                        wasm[at:end] = bytes(len(part_bytes))
                        at = original.find(part_bytes, end)
                preview['wasm'] = base64.b64encode(bytes(wasm)).decode('ascii')
        for field in field_rules.get(m['id'], []):
            require(field in m, f'{m["id"]} has no {field} to generate')
            generated['fields'].append(dict(machine=m['id'], field=field, sha256=field_digest(m.pop(field))))
    payload['generated'] = generated
    return payload


def generated_spec(path, folders, unlocks):
    """A generated-content spec file (JSON: generator, key, files, data, fields; the generator's path relative to it)
    with its generator's source, the files it names (path -> the bytes each folder holds there) and the unlock file's
    path in the folder. `folders` holds one folder (or a list, one per accepted unlock file) and `unlocks` the unlock
    files' bytes (or one's): each folder's key file is one of them, and each is some folder's key file."""
    path = Path(path)
    spec = load(path)
    require(isinstance(spec, dict) and isinstance(spec.get('generator'), str) and isinstance(spec.get('key'), str) and
            isinstance(spec.get('files'), list), 'A generated-content spec names its generator, key and files')
    folders = folders if isinstance(folders, (list, tuple)) else [folders]
    unlocks = unlocks if isinstance(unlocks, (list, tuple)) else [unlocks]
    key_path = folder_path(spec['key'])
    files, keys = {}, []
    for folder in folders:
        read = read_folder(folder, [key_path, *spec['files']])
        require(read[key_path] in unlocks, f'{key_path} in {folder} is not ' +
                ('the unlock file' if len(unlocks) == 1 else 'one of the unlock files'))
        keys.append(read[key_path])
        if key_path not in spec['files']:   # the generator reads the unlock file only when the spec lists it
            del read[key_path]
        for name, data in read.items():
            if data not in files.setdefault(name, []):
                files[name].append(data)
    require(all(u in keys for u in unlocks), f'Every unlock file must be the {key_path} of one of the folders')
    files = {name: v[0] if len(v) == 1 else v for name, v in files.items()}
    return dict(spec, generator=(path.parent / spec['generator']).read_text(encoding='utf-8')), key_path, files


def header(requires, title, machines, label, salt, wraps, tag=None, help=None, folder=None, version=None, format=FORMAT):
    """The public listing, which the cipher authenticates, with the wrapped content keys. A tag, the unlock's help
    and, for generated content, the unlock file's path in the folder and the path of the file naming its version,
    when given, are part of it."""
    require(version is None or folder is not None, 'An unlock version file is a path in the unlock folder')
    return dict(format=format, requires=requires, title=title, machines=machines,
                unlock=dict(kind=UNLOCK_KIND, label=label, salt=base64.b64encode(salt).decode('ascii'), wraps=list(wraps),
                            **({} if help is None else dict(help=list(help))),
                            **({} if folder is None else dict(folder=folder_path(folder))),
                            **({} if version is None else dict(version=folder_path(version)))), cipher=CIPHER,
                **({} if tag is None else dict(tag=tag)))


def bundle_tag(entry, listing):
    """The short tag the builder shows on a bundle's machines (builder/site-bundle.mjs bundleTag): the catalog entry's
    tag, else the listing's, else the listing's title."""
    return entry.get('tag') or listing.get('tag') or listing['title']


def unlock_files(unlock):
    """The unlock file's bytes, or each of a list of them (builds of one file: any one unlocks the bundle)."""
    unlocks = list(unlock) if isinstance(unlock, (list, tuple)) else [unlock]
    require(0 < len(unlocks) <= UNLOCK_FILES, f'A bundle takes 1 to {UNLOCK_FILES} unlock files')
    require(len({hashlib.sha256(u).digest() for u in unlocks}) == len(unlocks), 'An unlock file is given twice')
    return unlocks


def seal(site, combined, unlock, label, title=None, salt=None, iv=None, tag=None, help=None, generated=None,
         version=None, content_key=None, wrap_ivs=None):
    """A bundle (its JSON bytes) of what `combined` adds to the site kit `site`, sealed to the unlock file's bytes, or
    to each of a list of them (builds of one file: any one unlocks it). `tag` is the optional short tag its listing
    gives its machines, `help` the optional steps the builder shows for getting the unlock file. `generated`, when
    given, is (spec, the unlock file's path in the folder, the folder's files the generator reads): the parts it names
    are left out of the payload (leave_out). `version`, with generated content, is the path of a file in the folder
    naming the unlock file's version, which the builder shows when the file is none of these. `salt`, `iv`, the
    content key and the wrapped keys' IVs are random unless given (tests)."""
    unlocks = unlock_files(unlock)
    payload = carve(site, combined)
    folder = None
    if generated is not None:
        spec, folder, files = generated
        payload = leave_out(payload, spec, files)
    return sealed(payload, [listed(m) for m in payload['machines']], requirements(site, payload), unlocks, label,
                  title=title, salt=salt, iv=iv, tag=tag, help=help, version=version, content_key=content_key,
                  wrap_ivs=wrap_ivs, folder=folder)


def sealed(payload, machines, requires, unlocks, label, title=None, salt=None, iv=None, tag=None, help=None, version=None,
           content_key=None, wrap_ivs=None, folder=None, format=FORMAT):
    """The bundle's JSON bytes: its listing (header) and the payload sealed under a content key wrapped for each
    unlock file."""
    title = ', '.join(m['name'] for m in machines)[:TEXT_LIMITS['title']] if title is None else title
    text(title, TEXT_LIMITS['title'], 'title')
    text(label, TEXT_LIMITS['label'], 'label')
    if tag is not None:
        text(tag, TEXT_LIMITS['tag'], 'tag')
    if help is not None:
        help_steps(help)
    salt = os.urandom(SALT_BYTES) if salt is None else salt
    iv = os.urandom(IV_BYTES) if iv is None else iv
    content_key = os.urandom(32) if content_key is None else content_key
    wrap_ivs = [os.urandom(IV_BYTES) for _ in unlocks] if wrap_ivs is None else wrap_ivs
    require(len(content_key) == 32 and len(wrap_ivs) == len(unlocks), 'A 32-byte content key and one IV per unlock file')
    # Sorted: their order says nothing of which file each is sealed to.
    wraps = sorted(wrap(key(u, salt), content_key, w) for u, w in zip(unlocks, wrap_ivs))
    public = header(requires, title, machines, label, salt, wraps, tag, help, folder, version, format)
    sealed_ = gcm_seal(content_key, iv, canonical(payload), canonical(public))
    data = json.dumps(dict(public, iv=base64.b64encode(iv).decode('ascii'), payload=base64.b64encode(sealed_).decode('ascii')),
                      separators=(',', ':'), ensure_ascii=False).encode('utf-8')
    require(len(data) <= MAX_BUNDLE_BYTES, 'The bundle exceeds 64 MiB')
    return data


def listing(data):
    """A bundle's public listing, as builder/site-bundle.mjs readBundle takes it, with its IV and sealed payload."""
    document = json.loads(data)
    require(isinstance(document, dict) and
            set(document) - {'tag'} == {'format', 'requires', 'title', 'machines', 'unlock', 'cipher', 'iv', 'payload'}
            and document['format'] in FORMATS and document['cipher'] == CIPHER and
            valid_unlock(document['unlock'], document['format']) and
            (valid_package_requirements if document['format'] in FILE_FORMATS else valid_requirements)(document['requires']),
            'Unsupported site bundle')
    return document


def unseal(data, unlock):
    """A bundle's listing and payload, or ValueError for a wrong unlock file or changed bytes."""
    document = listing(data)
    public = {k: v for k, v in document.items() if k not in ('iv', 'payload')}
    salt = base64.b64decode(document['unlock']['salt'], validate=True)
    file_key = key(unlock, salt)
    content_key = unwrap(file_key, document['unlock']['wraps']) if 'wraps' in document['unlock'] else file_key
    plain = gcm_open(content_key, base64.b64decode(document['iv'], validate=True),
                     base64.b64decode(document['payload'], validate=True), canonical(public))
    return public, json.loads(plain)


def catalog_entry(data, url, release):
    """The catalog/bundles.json entry that lists a bundle for one site release."""
    require(BUNDLE_URL.match(url) is not None and RELEASE.match(release) is not None,
            'A bundle is published at bundles/<name>.json for a release such as 0.0.8')
    return dict(url=url, sha256=hashlib.sha256(data).hexdigest(), release=release)


def valid_tag(value):
    """A tag as text() takes it, without raising."""
    try:
        return bool(text(value, TEXT_LIMITS['tag'], 'tag'))
    except ValueError:
        return False


BUNDLE_URL = re.compile(r'^bundles/[A-Za-z0-9][A-Za-z0-9_-]{0,63}\.json$')
RELEASE = re.compile(r'^\d+\.\d+\.\d+$')
MAX_LISTED = 16


def release_bundles(version, path=None):
    """The bundles catalog/bundles.json lists for this site release, as its kit lists them (kit.bundles), at most 16."""
    path = Path(path or BUNDLE_CATALOG)
    if not path.exists():
        return []
    value = json.loads(path.read_text(encoding='utf-8'))
    require(isinstance(value, dict) and value.get('schema') == 1 and set(value) <= {'schema', 'features', 'reserved', 'bundles'} and
            isinstance(value.get('bundles', []), list), 'Unsupported bundle catalog: ' + str(path))
    for b in value.get('bundles', []):
        # An optional tag names the bundle on its machines' cards in place of the one its listing carries.
        require(isinstance(b, dict) and set(b) - {'tag'} == {'url', 'sha256', 'release'} and isinstance(b['url'], str) and
                BUNDLE_URL.match(b['url']) and isinstance(b['sha256'], str) and re.fullmatch(r'[0-9a-f]{64}', b['sha256'])
                and isinstance(b['release'], str) and RELEASE.match(b['release']) and
                ('tag' not in b or valid_tag(b['tag'])), 'Invalid bundle entry: ' + json.dumps(b))
    listed_ = [dict(url=b['url'], sha256=b['sha256'], **({'tag': b['tag']} if 'tag' in b else {}))
               for b in value.get('bundles', []) if b['release'] == version]
    require(len(listed_) <= MAX_LISTED, f'A site release lists at most {MAX_LISTED} bundles')
    require(len({b['url'] for b in listed_}) == len(listed_), 'A bundle is listed twice for one release')
    return listed_


def reservations(site_machines, bundle_machines, reserved=None):
    """Numbers to reserve for a bundle's machines (catalog/bundles.json "reserved"): for each, in ID order, the
    highest free number of each pool it takes, never held by a fixed number, an earlier reservation or the site's
    collection numbered whole, nor one number_layout keeps back (the overlay page, engines among the effect
    numbers). A machine that keeps a stock page (an effect on the FX page, a sample engine on its sampler's) keeps
    it. The numbers are new to every layout the site's collection makes; whether some earlier layout gave one out
    is the site's to know."""
    from .machines import (FIXED_NUMBERS, assign_numbers, check_reserved, number_pools, occupied, reserved_name,
                           site_reserved)
    from .pipeline import config
    rules = config()['identities']
    reserved = site_reserved() if reserved is None else reserved
    _numbered, numbers = assign_numbers(list(site_machines), reserved=reserved)
    held = {key for identity in [*FIXED_NUMBERS.values(), *(r['numbers'] for r in reserved), *numbers.values()]
            for key in occupied(rules, identity)}
    pools = number_pools(rules)
    kept_back = lambda slot, n: (slot == 'page' and n == rules['pages'] - 1) or (slot == 'engine' and n in rules['effects'])
    keys = lambda slot, n: [(slot, n)] + ([('engine', n)] if slot == 'effect' else [])
    out = []
    for m in sorted(bundle_machines, key=lambda m: m.id):
        require(reserved_name(m.id) not in {r['machine'] for r in reserved}, f'{m.id} already has reserved numbers')
        slot = 'player' if m.kind == 'player' else 'effect' if m.kind == 'effect' else 'engine'
        # The numbers it asks for (only machines before SDK 1.5 ask for any), and a stock page it keeps.
        identity = {slot: m.identity.get(slot), 'page': m.identity.get('page')}
        for name in (slot, 'page'):
            if identity[name] is not None:
                require(not any(k in held for k in keys(name, identity[name])) or name == 'page' and
                        identity['page'] in rules['sample_pages'] + [rules['effect_page']],
                        f'{m.id} asks for {name} {identity[name]}, which is already held')
                continue
            n = next((n for n in reversed(pools[name]) if not kept_back(name, n) and
                      not any(k in held for k in keys(name, n))), None)
            require(n is not None, f'No free {name} number left to reserve for {m.id}')
            identity[name] = n
            held.update(keys(name, n))
        held.update(occupied(rules, identity))
        out.append(dict(machine=reserved_name(m.id), numbers=identity))
    return check_reserved(rules, out)


# ---- Bundles of machine files (opxy-site-bundle/4, docs/catalog.md#bundles-of-machine-files): the payload holds
# loadable packages, each its package index entry (tooling/native/loaded.py package_record) without `content`, which is
# its file's manifest's, and its `.xymod` bytes. After unlock they are the site's own packages (builder/site-bundle.mjs
# splicePackages); nothing is linked into the OS, so a bundle needs no exact site kit: only one whose loader takes
# each file.
PACKAGE_REQUIRED = ('device', 'format', 'ids', 'interface', 'needs', 'reserved')
# The fields generated content may make for a package, and the parts of its file each puts back.
PACKAGE_FIELDS = ('artwork', 'presets', 'grayscaleArtwork')
# Those only a machine's preview file holds (format 5).
PREVIEW_FIELDS = ('grayscaleArtwork',)
# Index entry fields a payload leaves out: those its file gives once whole (content, crc32), and where it came from
# (source, and origin, which says whose of the catalog's it is).
FILE_FIELDS = ('content', 'crc32', 'source', 'origin')
# The fewest bytes a file may leave out in all (package_holes).
SMALLEST_SOURCE = 16


def interface_refused(base, stated):
    """Whether a loader of interface `base` refuses a file of interface `stated` ("major.minor", builder/core.mjs
    interfaceRefusal): another major, or a minor above the base's."""
    (major, minor), (asked, least) = (map(int, v.split('.')) for v in (base, stated))
    return asked != major or least > minor


def package_requirements(site, index):
    """What a bundle of packages (index.json `index`) requires of a site kit, which its listing names: a loader for
    this device and package format whose interface takes every file and that offers every capability a file needs,
    the numbers the site reserves for its machines, and none of its IDs already the site's (unmet_packages)."""
    from .machines import reserved_name
    entries = index['packages']
    majors = {e['interface'].split('.')[0] for e in entries}
    require(len(majors) == 1, 'The packages of a bundle are built for one interface major')
    interface = max((e['interface'] for e in entries), key=lambda v: int(v.split('.')[1]))
    names = {reserved_name(e['id']) for e in entries}
    return dict(device=index['device'], format=index['format'], ids=sorted(e['id'] for e in entries),
                interface=interface, needs=sorted({n for e in entries for n in e['needs']}),
                reserved={r['machine']: r['numbers'] for r in site.get('reserved', []) if r['machine'] in names})


def valid_package_requirements(value):
    """A format-4 listing's requirements as builder/site-bundle.mjs readBundle takes them, without raising."""
    strings = lambda v: isinstance(v, list) and all(isinstance(s, str) for s in v)
    try:
        return (isinstance(value, dict) and sorted(value) == list(PACKAGE_REQUIRED) and isinstance(value['device'], str)
                and type(value['format']) is int and isinstance(value['interface'], str) and
                re.fullmatch(r'\d+\.\d+', value['interface']) is not None and strings(value['ids']) and
                strings(value['needs']) and isinstance(value['reserved'], dict) and
                all(isinstance(n, dict) and all(type(v) is int and abs(v) <= SAFE for v in n.values())
                    for n in value['reserved'].values()))
    except (TypeError, KeyError):
        return False


def unmet_packages(kit, requires):
    """The first thing a site kit lacks for a bundle of packages, else None (builder/site-bundle.mjs unmet)."""
    loader = kit.get('loader')
    if not isinstance(loader, dict):
        return 'loader'
    for key in ('device', 'format'):
        if loader.get(key) != requires[key]:
            return key
    if not isinstance(loader.get('interface'), str) or interface_refused(loader['interface'], requires['interface']):
        return 'interface'
    for need in requires['needs']:
        if need not in loader.get('capabilities', []):
            return need
    reserved = {r['machine']: r['numbers'] for r in kit.get('reserved', [])}
    for machine, numbers in requires['reserved'].items():
        if reserved.get(machine) != numbers:
            return machine
    taken = {*(m['id'] for m in kit['machines']), *(e['id'] for e in kit.get('extensions', [])),
             *(p['id'] for p in (kit.get('packages') or {}).get('packages', [])), *kit.get('fixed', {})}
    return next((i for i in requires['ids'] if i in taken), None)


def package_sections(data):
    """{tag: (offset, bytes)} of a package's sections."""
    from .loadable.xymod import HEADER, SECTION
    return {tag: (offset, length) for tag, offset, length, _word in
            (SECTION.unpack_from(data, HEADER.size + k * SECTION.size) for k in range(HEADER.unpack_from(data)[5]))}


def part_image(data, at):
    """Where a part section at `at` keeps its image in the file, its length, and the image ranges its fix-ups write."""
    from .loadable.xymod import FIXUP, HIGH, LOW, PART
    image, _bss, _align, header, entries, imports, fixups, stride = PART.unpack_from(data, at)
    image_at = at + header + 4 * entries
    rows = image_at + -(-image // 4) * 4 + 4 * imports
    written = []
    for k in range(fixups):
        offset, kind = FIXUP.unpack_from(data, rows + k * stride)[:2]
        written.append((offset, offset + (2 if kind in (LOW, HIGH) else 4)))
    return image_at, image, written


def cont_places(data, at):
    """{path: (path offset, path bytes, data offset, bytes)} of a CONT section at `at` (container.encode_cont)."""
    out, pos = {}, at + 4
    for _ in range(struct.unpack_from('<I', data, at)[0]):
        length = struct.unpack_from('<H', data, pos)[0]
        path_at = pos + 2
        pos = path_at + length + (-(2 + length) % 4)
        size = struct.unpack_from('<I', data, pos)[0]
        out[data[path_at:path_at + length].decode('utf-8')] = (path_at, length, pos + 4, size)
        pos += 4 + size + (-size % 4)
    return out


def preset_order(machine, names):
    """A machine's own presets in their files' order in CONT, by path (container.encode_cont)."""
    return sorted(names, key=lambda n: f'presets/{machine}/{n}.json')


def field_bytes(machine, value, place):
    """The bytes a place of a generated field holds in a package's file, as the packer wrote them
    (tooling/native/loaded.py machine_content, loadable/packing.py with_content), from the field's value
    (builder/site-bundle.mjs fieldBytes): the artwork's fragment; a preset's file, name, or the default preset's
    parameters as the manifest lists them."""
    if place['field'] in ('artwork', 'grayscaleArtwork'):
        require(isinstance(value, str), 'Generated artwork is text')
        return value.encode('utf-8')
    require(isinstance(value, dict), 'Generated presets are an object of presets by name')
    if place['part'] == 'params':
        return json.dumps(value['default']['engine']['params'], separators=(', ', ': ')).encode('utf-8')
    name = preset_order(machine, value)[place['preset']]
    return name.encode('utf-8') if place['part'] == 'name' else (json.dumps(value[name], indent=2) + '\n').encode('utf-8')


def browser_differs(value):
    """Whether a browser would write a JSON value's text otherwise (builder/site-bundle.mjs pythonJson): a number that
    is not an integer, or an object key it orders first (an array index)."""
    if isinstance(value, dict):
        return any(re.fullmatch(r'0|[1-9][0-9]{0,9}', k) and int(k) < 2 ** 32 - 1 for k in value) or \
            any(browser_differs(v) for v in value.values())
    return isinstance(value, float) or isinstance(value, list) and any(browser_differs(v) for v in value)


def package_holes(entry, data, data_rules, fields, places):
    """The places of a package's file a bundle leaves out: [(offset, size, source, bytes)], `source` naming what the
    generator makes there ({'symbol'}, {'field': 'artwork'}, {'field': 'presets', 'preset', 'part'}). `places` is the
    packer's seal_places record of this file."""
    machine = entry['id']
    require(isinstance(places, dict) and places.get('sha256') == entry['sha256'],
            f'{machine}: no places record of this file (package it with places, tooling/native/loaded.py seal_places)')
    sections = package_sections(data)
    holes = []
    for tag, symbols in places['symbols'].items() if data_rules else ():
        image_at, image, written = part_image(data, sections[tag.encode()][0])
        for name, offset, size in symbols:
            if not any(r.fullmatch(name) for r in data_rules):
                continue
            require(offset + size <= image, f'{machine}: {name} is outside its part')
            require(not any(a < offset + size and offset < b for a, b in written),
                    f'{machine}: a fix-up writes into {name}, so it cannot be generated')
            holes.append((image_at + offset, size, dict(symbol=name)))
    # A table in code or on-chip memory, or one without a size, is not in the record: its rule must not seal it in the clear.
    for rule in data_rules:
        require(any(rule.fullmatch(h[2]['symbol']) for h in holes),
                f'{machine}: no data symbol in its places record matches {rule.pattern!r} (a table in code or on-chip '
                'memory, or one without a size, cannot be generated)')
    manifest_at, manifest_bytes = struct.unpack_from('<2I', data, 20)  # the head's manifest offset and bytes
    text = data[manifest_at:manifest_at + manifest_bytes]
    cont = cont_places(data, sections[b'CONT'][0]) if b'CONT' in sections else {}
    if 'artwork' in fields:
        art = places.get('artwork')
        require(art and art['path'] in cont and art['offset'] + art['size'] <= cont[art['path']][3],
                f'{machine} has no artwork to generate')
        holes.append((cont[art['path']][2] + art['offset'], art['size'], dict(field='artwork')))
    if 'presets' in fields:
        names = places.get('presets') or []
        # The record's presets are the file's own: all but a default the packer made (seal_places made_default).
        found = sorted(path[len(f'presets/{machine}/'):-len('.json')] for path in cont if path.startswith(f'presets/{machine}/'))
        made = places.get('made_default') is True
        require(names and sorted(names) == [n for n in found if not (made and n == 'default')] and
                (not made or 'default' in found),
                f'{machine}: its places record does not list the presets its file holds ({", ".join(found) or "none"})')
        require(not any(path.startswith('aux_presets/') for path in cont),
                f'{machine} has aux presets, which generated presets do not cover')
        stem = len(f'presets/{machine}/')
        for k, name in enumerate(preset_order(machine, names)):
            path = f'presets/{machine}/{name}.json'
            require(path in cont, f'{machine}: {path} is not in its file')
            path_at, _length, at, size = cont[path]
            require(not browser_differs(json.loads(data[at:at + size])),
                    f'{machine}: {path} holds a fraction or an integer key, which a browser writes otherwise, so it '
                    'cannot be generated')
            listed = b'"path": ' + json.dumps(path).encode('utf-8')
            require(text.count(listed) == 1, f'{machine}: its manifest does not list {path} once')
            source = dict(field='presets', preset=k)
            holes += [(at, size, dict(source, part='file')), (path_at + stem, len(name), dict(source, part='name')),
                      (manifest_at + text.index(listed) + len(b'"path": "') + stem, len(name), dict(source, part='name'))]
        key = b'"default_params": '
        if 'default' in names and key in text:  # the default preset's parameters, which the manifest repeats
            require(text.count(key) == 1, f'{machine}: its manifest repeats default_params')
            start = text.index(key) + len(key)
            holes.append((manifest_at + start, text.index(b']', start) + 1 - start, dict(field='presets', part='params')))
    for field in fields:
        require(any(h[2].get('field') == field for h in holes), f'{machine}: nothing of its {field} is in its file')
    holes = [(at, size, source, data[at:at + size]) for at, size, source in holes]
    # The file's SHA-256 is all there is to check a guess against, and only of every part at once: it gives a few bytes away.
    total = sum(len(part) for part in {part for _, _, _, part in holes})
    require(not holes or total >= SMALLEST_SOURCE, f'{machine} would leave out only {total} bytes, which can be guessed; '
                                                   f'leave out at least {SMALLEST_SOURCE}')
    return holes


def checksum_places(data, holes):
    """The CRC-32s of a package's file that its holes change, as places the builder computes once the holes are filled:
    the SUMS word of each section holding a hole, then the head's (container.pack)."""
    sections = package_sections(data)
    sums = sections[b'SUMS'][0]
    out = []
    for k in range(struct.unpack_from('<I', data, sums)[0]):
        tag = data[sums + 4 + 8 * k:sums + 8 + 8 * k]
        at, length = sections[tag]
        if any(a < at + length and at < b for a, b in holes):
            out.append((sums + 8 + 8 * k, dict(checksum=tag.decode('ascii'))))
    return out + [(12, dict(checksum='file'))]


def fill_checksums(data, places):
    """Compute a filled file's checksum places (checksum_places), in their order, into `data` (a bytearray)."""
    sections = package_sections(data)
    for place in sorted(places, key=lambda e: e['checksum'] == 'file'):  # the head's last: it covers the others
        if place['checksum'] == 'file':
            struct.pack_into('<I', data, 12, zlib.crc32(data))  # the field itself still zeros
        else:
            at, length = sections[place['checksum'].encode('ascii')]
            struct.pack_into('<I', data, place['offset'], zlib.crc32(data[at:at + length]))


# The look a place names in a grayscale design's own file and preview file.
GRAYSCALE_LOOK = 'grayscale'


def grayscale_holes(machine, entry, data, rules, fields, record, own, notes):
    """The places of the file of a machine's grayscale design (`data`) that hold what its own file leaves out (`own`,
    package_holes): each data symbol with the bytes it has there, and its presets. The design's artwork and the parts
    its display code changes are its own: the folder does not make them, so they stay in the sealed payload, the parts
    a rule names listed in `notes`. The rest of its own file's parts, of at least 8 bytes, are found by their bytes."""
    require(isinstance(record, dict) and record.get('sha256') == entry['sha256'],
            f'{machine}: no places record of its grayscale design\'s file (package it with places)')
    parts = {json.dumps(source, sort_keys=True): (source, part) for _at, _size, source, part in own}
    made = {source['symbol']: part for source, part in parts.values() if 'symbol' in source}
    sections, holes, changed = package_sections(data), [], set()
    for tag, symbols in record['symbols'].items():
        image_at, image, written = part_image(data, sections[tag.encode()][0])
        for name, offset, size in symbols:
            if not any(r.fullmatch(name) for r in rules):
                continue
            at = image_at + offset
            if data[at:at + size] != made.get(name) or offset + size > image or any(a < offset + size and offset < b for a, b in written):
                changed.add(name)
                continue
            holes.append((at, size, dict(symbol=name), made[name]))
    if changed:
        notes.append(f'{machine}: its grayscale design\'s file keeps the parts its display code changes: {", ".join(sorted(changed))}')
    if 'presets' in fields:
        holes += package_holes(dict(entry, id=machine), data, [], ['presets'], record)
        require(all(parts.get(json.dumps(source, sort_keys=True), (None, None))[1] == part
                    for _at, _size, source, part in holes if source.get('field') == 'presets'),
                f'{machine}: its grayscale design\'s file holds other presets than its own')
    seen = {json.dumps(source, sort_keys=True) for _at, _size, source, _part in holes}
    # Too short to look for by its bytes, and not where the record says: it may still be there.
    short = sorted(name for name, part in made.items() if len(part) < PREVIEW_MINIMUM and any(part) and
                   name not in changed and json.dumps(dict(symbol=name), sort_keys=True) not in seen)
    if short:
        notes.append(f'{machine}: its grayscale design\'s file may keep parts too short to find: {", ".join(short)}')
    holes += [(at, len(part), source, part) for key, (source, part) in parts.items()
              if key not in seen and len(part) >= PREVIEW_MINIMUM and any(part) and (at := data.find(part)) >= 0]
    total = sum(len(part) for part in {part for _at, _size, _source, part in holes})
    require(not holes or total >= SMALLEST_SOURCE, f'{machine}: its grayscale design\'s file would leave out only {total} '
                                                   f'bytes, which can be guessed; leave out at least {SMALLEST_SOURCE}')
    return holes


def cut_file(machine, p, holes):
    """Zero the `holes` of the file `p` holds (a payload package, or its grayscale design's), the same bytes elsewhere in
    it and the checksums they change; returns their places."""
    original, taken = base64.b64decode(p['bytes']), []
    # Longest first: a part whose bytes sit inside a longer one's place comes back with it.
    for at, size, source, part in sorted(holes, key=lambda h: (-h[1], h[0])):
        found = [at] if size < PREVIEW_MINIMUM or not any(part) else []
        pos = original.find(part) if not found else -1
        while pos >= 0:
            found.append(pos)
            pos = original.find(part, pos + 1)
        for pos in found:
            end = pos + size
            if any(a <= pos and end <= b for a, b, _s in taken):
                continue
            clash = next((s for a, b, s in taken if a < end and pos < b), None)
            require(clash is None, f'{machine}: the bytes of {source} overlap those of {clash}; generate one of them only')
            taken.append((pos, end, source))
    data, out = bytearray(original), []
    for pos, source in checksum_places(original, [(a, b) for a, b, _s in taken]) if taken else ():
        clash = next((s for a, b, s in taken if a < pos + 4 and pos < b), None)
        require(clash is None, f'{machine}: the bytes of {clash} cover a checksum of its file; generate another part')
        taken.append((pos, pos + 4, source))
    for pos, end, source in sorted(taken, key=lambda t: t[0]):
        data[pos:end] = bytes(end - pos)
        out.append(dict(machine=machine, offset=pos, size=end - pos, **source))
    p['bytes'] = base64.b64encode(bytes(data)).decode('ascii')
    return out


def cut_preview(machine, p, holes, fields, record, notes):
    """The same of the preview file `p` holds (preview_holes); returns its places."""
    text = base64.b64decode(p['preview'])
    whole, cut, places = preview_holes(machine, text, holes, fields, record, notes)
    if whole != text:  # sealed without its module: the builder makes this file
        p['entry']['preview'] = dict(p['entry']['preview'], bytes=len(whole), sha256=sha_hex(whole))
    p['preview'] = base64.b64encode(cut).decode('ascii')
    return places


def leave_out_packages(payload, spec, files, places, notes=None):
    """A format-4 payload with the spec's parts of its files left out (zeroed) and its 'generated' entry: the generator,
    the folder files' SHA-256 (pinned) and each left-out place: machine, file offset and size, and what the generator
    makes there. The same bytes found anywhere else in the file (at least 8, not all zeros) are left out there too.
    Nothing records a part's own digest: the index entry's SHA-256 of the whole file is what the builder checks. A
    grayscale design's own file and preview (`grayscale`) leave out the same parts (grayscale_holes), their places
    naming its `look`; a named part the design changes is not one the folder makes, so it stays, named in `notes`."""
    ids = [p['entry']['id'] for p in payload['packages']]
    notes = [] if notes is None else notes
    data_rules, _grey, field_rules, generated = pinned(spec, ids, files, ('data', 'fields'), PACKAGE_FIELDS)
    payload, generated['places'] = copy.deepcopy(payload), []
    for p in payload['packages']:
        machine = p['entry']['id']
        rules, fields = [re.compile(r) for r in data_rules.get(machine, [])], field_rules.get(machine, [])
        if not rules and not fields:
            continue
        original = base64.b64decode(p['bytes'])
        own = [f for f in fields if f not in PREVIEW_FIELDS]
        holes, kept = package_holes(p['entry'], original, rules, own, places.get(machine)) if rules or own else [], {}
        for _at, _size, source, part in holes:
            key = json.dumps(source, sort_keys=True)
            require(kept.setdefault(key, part) == part, f'{machine}: {source.get("symbol")} differs between its parts')
        generated['places'] += cut_file(machine, p, holes)
        if 'preview' in p:
            generated['places'] += cut_preview(machine, p, holes, fields, places[machine], notes)
        else:
            require(not set(fields) & set(PREVIEW_FIELDS), f'{machine} has no preview file to generate its grayscale design in')
        if 'grayscale' in p:
            grey, record = p['grayscale'], places.get(machine + '.grayscale')
            holes = grayscale_holes(machine, grey['entry'], base64.b64decode(grey['bytes']), rules, own, record, holes, notes)
            more = cut_file(machine, grey, holes)
            if 'preview' in grey:
                more += cut_preview(machine, grey, holes, [f for f in own if f != 'artwork'], record, notes)
            generated['places'] += [dict(place, look=GRAYSCALE_LOOK) for place in more]
    for machine in set(data_rules) | set(field_rules):
        require(any(e['machine'] == machine for e in generated['places']), f'Nothing of {machine} is generated')
    payload['generated'] = generated
    return payload


# Where a preview file's module sits in its text, as the packer writes it (compact JSON, the module first in `preview`).
PREVIEW_WASM = b'"preview":{"wasm":"'
PREVIEW_WASM_DIGEST = b'","sha256":"'
PREVIEW_ARTWORK_DIGEST = b'"asset_sha256":"'
PREVIEW_GRAYSCALE_DIGEST = b'"grayscale_sha256":"'


def preview_wasm(text):
    """(start, end) of the base64 of a preview file's module in its text, or None for one without."""
    require(text.count(PREVIEW_WASM) <= 1, 'A preview file holds one module at most')
    if PREVIEW_WASM not in text:
        return None
    start = text.index(PREVIEW_WASM) + len(PREVIEW_WASM)
    return start, text.index(b'"', start)


def json_text(text):
    """A string's bytes as a preview file's JSON holds it (Python's json.dumps, ASCII), without its quotes."""
    return json.dumps(text)[1:-1].encode('ascii')


def artwork_digest(artwork, cut):
    """The SHA-256 a preview's graphics give of the artwork file: of the artwork, without the `cut` [start, length] a
    paged player's header takes (tooling/native/loaded.py seal_places digest_cut)."""
    data = artwork if cut is None else artwork[:cut[0]] + artwork[cut[0] + cut[1]:]
    return hashlib.sha256(data).hexdigest().encode('ascii')


def find_places(original, parts, taken, what):
    """Add to `taken` [(start, end, source)] every place in `original` holding one of `parts` [(source, bytes)], longest
    first (a part inside a longer one's place comes back with it); refuse a place partly over another."""
    for source, part in sorted(parts, key=lambda item: -len(item[1])):
        pos = original.find(part)
        while pos >= 0:
            end = pos + len(part)
            if not any(a <= pos and end <= b for a, b, _s in taken):
                clash = next((s for a, b, s in taken if a < end and pos < b), None)
                require(clash is None, f'{what}: the bytes of {source} overlap those of {clash}; generate one of them only')
                taken.append((pos, end, source))
            pos = original.find(part, pos + 1)


def sha_hex(data):
    return hashlib.sha256(data).hexdigest()


def preview_holes(machine, text, holes, fields, record, notes):
    """A machine's preview file (`text`) with what its package's `holes` and its preview-only fields leave out left out of
    it too: (the file the builder makes, it with the places zeroed, the places). Each part of 8 bytes or more, not all
    zeros, wherever its bytes are in the module, and in the text as JSON holds it; the artwork (it must be the file's)
    and grayscale design there; then the module's SHA-256, the artwork's and the design's, which give them away, as
    places the builder computes. Every data part must be found whole in the module, or the preview is sealed without it
    (its picture still shows) and the machine and parts are named in `notes`. Text places are offsets in the file
    (`file` 'preview'), module places offsets in the module (`file` 'preview.wasm')."""
    from .package_preview import SCHEMA
    document = json.loads(text)
    require(isinstance(document, dict) and document.get('schema') == SCHEMA and document.get('id') == machine and
            json.dumps(document, separators=(',', ':')).encode('ascii') == text,
            f'{machine}: its preview file is not one the packer wrote')
    parts = {json.dumps(source, sort_keys=True): (source, part) for _at, _size, source, part in holes}
    parts = [v for v in parts.values() if len(v[1]) >= PREVIEW_MINIMUM and any(v[1])]
    module = preview_wasm(text)
    wasm = base64.b64decode(text[module[0]:module[1]], validate=True) if module else b''
    # A data part the module holds otherwise (split, folded into code, another type) cannot be found: no module then.
    unfound = [source['symbol'] for source, part in parts if 'symbol' in source and part not in wasm]
    if module and unfound:
        notes.append(f'{machine}: its preview is sealed without its playable module (its picture still shows): '
                     f'{", ".join(sorted(unfound))} not found whole in it')
        document.pop('preview')
        text = json.dumps(document, separators=(',', ':')).encode('ascii')
        module, wasm = None, b''
    if 'artwork' in fields:
        artwork = next(part for source, part in parts if source.get('field') == 'artwork')
        require(document['artwork'].encode('utf-8') == artwork, f"{machine}: its preview's artwork is not its file's")
    design = document.get('grayscaleArtwork')
    if design is not None and 'artwork' in fields:
        require('grayscaleArtwork' in fields, f'{machine}: its preview holds a grayscale design of its artwork, which the '
                                              'unlock folder must make too (fields grayscaleArtwork)')
    # A design with its own display code isn't in the preview, only its SHA-256, which would confirm a guess at it.
    require('artwork' not in fields or design is not None or
            'grayscale_sha256' not in document.get('preview', {}).get('graphics', {}),
            f"{machine}: its preview states the SHA-256 of a grayscale design it doesn't hold, which the unlock folder "
            'cannot make')
    if 'grayscaleArtwork' in fields:
        require(isinstance(design, str) and design, f'{machine} has no grayscale design in its preview to generate')
        parts.append((dict(field='grayscaleArtwork'), design.encode('utf-8')))
    # In the text, outside the module: a field's text as JSON writes it, a symbol's bytes as they are.
    shown = [(source, json_text(part.decode('utf-8')) if 'field' in source else part) for source, part in parts]
    taken = [(*module, 'its module')] if module else []
    find_places(text, shown, taken, f"{machine}'s preview")
    text_places = [t for t in taken if t[2] != 'its module']
    wasm_places = []
    find_places(wasm, parts, wasm_places, f"{machine}'s preview module")
    total = sum(b - a for a, b, _s in text_places + wasm_places)
    require(not total or total >= SMALLEST_SOURCE, f"{machine}'s preview would leave out only {total} bytes, which can be "
                                                    f'guessed; leave out at least {SMALLEST_SOURCE}')
    sums = []

    def digest(key, value, source):
        if key not in text:
            return
        require(text.count(key) == 1, f"{machine}: its preview gives a digest twice")
        at = text.index(key) + len(key)
        require(text[at:at + 64] == value, f"{machine}: its preview's {source['checksum']} digest is not of what it "
                                           'names (package it again with places)')
        sums.append((at, at + 64, source))

    if wasm_places:
        at = module[1] + len(PREVIEW_WASM_DIGEST)
        require(text[module[1]:at] == PREVIEW_WASM_DIGEST and text[at:at + 64] == sha_hex(wasm).encode(),
                f"{machine}: its preview's module digest is not where the packer writes it")
        sums.append((at, at + 64, dict(checksum='wasm')))
    if 'artwork' in fields:
        cut = record.get('artwork', {}).get('digest_cut')
        digest(PREVIEW_ARTWORK_DIGEST, artwork_digest(artwork, cut), dict(checksum='artwork', **({'cut': cut} if cut else {})))
    if 'grayscaleArtwork' in fields:
        digest(PREVIEW_GRAYSCALE_DIGEST, sha_hex(design.encode('utf-8')).encode(), dict(checksum='grayscaleArtwork'))
    for a, b, source in sums:
        clash = next((s for c, d, s in text_places if c < b and a < d), None)
        require(clash is None, f"{machine}: the bytes of {clash} cover a digest in its preview; generate another part")
    out = bytearray(text)
    filled = bytearray(wasm)
    for a, b, _source in wasm_places:
        filled[a:b] = bytes(b - a)
    if module:
        out[module[0]:module[1]] = base64.b64encode(bytes(filled))
    for a, b, _source in text_places + sums:
        out[a:b] = bytes(b - a)
    places = [dict(machine=machine, file='preview', offset=a, size=b - a, **source)
              for a, b, source in sorted(text_places + sums, key=lambda t: t[0])]
    places += [dict(machine=machine, file='preview.wasm', offset=a, size=b - a, **source)
               for a, b, source in sorted(wasm_places, key=lambda t: t[0])]
    return text, bytes(out), places


def fill_preview(machine, text, places, made):
    """A preview file put back (preview_holes): its text places, its module's, then its digests."""
    out = bytearray(text)

    def part(place, shown):
        if 'symbol' in place:
            return made['data'][machine][place['symbol']]
        value = field_bytes(machine, made['fields'][machine][place['field']], place)
        return json_text(value.decode('utf-8')) if shown else value

    def put(data, place, value):
        at, size = place['offset'], place['size']
        require(len(value) == size and not any(data[at:at + size]), 'Unsupported site bundle')
        data[at:at + size] = value

    for place in places:
        if place['file'] == 'preview' and 'checksum' not in place:
            put(out, place, part(place, True))
    module = preview_wasm(bytes(out))
    wasm = bytearray(base64.b64decode(bytes(out[module[0]:module[1]]))) if module else bytearray()
    for place in places:
        if place['file'] == 'preview.wasm':
            put(wasm, place, part(place, False))
    if module:
        out[module[0]:module[1]] = base64.b64encode(bytes(wasm))
    for place in places:
        if place.get('checksum') == 'wasm':
            put(out, place, hashlib.sha256(wasm).hexdigest().encode('ascii'))
        elif place.get('checksum') == 'artwork':
            artwork = made['fields'][machine]['artwork'].encode('utf-8')
            put(out, place, artwork_digest(artwork, place.get('cut')))
        elif place.get('checksum') == 'grayscaleArtwork':
            put(out, place, sha_hex(made['fields'][machine]['grayscaleArtwork'].encode('utf-8')).encode('ascii'))
    return bytes(out)


def carved(directory, entry):
    """One file an index lists and its preview file (verified with the index), as a payload holds them."""
    held = lambda name: base64.b64encode((directory / name).read_bytes()).decode('ascii')
    return dict(entry={k: v for k, v in entry.items() if k not in FILE_FIELDS}, bytes=held(entry['file']),
                **({'preview': held(entry['preview']['file'])} if 'preview' in entry else {}))


def carve_packages(directory):
    """The packages of a folder (index.json and its files, verified) as a format-4 payload, and the index."""
    from .loadable import container, verifier
    directory = Path(directory)
    index, _verified = verifier.verify_package_index(directory)
    entries = index['packages']
    require(len(entries) <= LISTING_MACHINES, f'A bundle holds 1 to {LISTING_MACHINES} machines; this one has {len(entries)}')
    require(all(e['kind'] != 'extension' for e in entries), 'A bundle carries machines, not extensions')
    packages = []
    for e in entries:
        data = (directory / e['file']).read_bytes()
        require(e.get('content') == container.unpack(data)['manifest']['content'],
                f"{e['id']}: its index entry's content is not its file's")
        packages.append(carved(directory, {k: v for k, v in e.items() if k != 'grayscale'}))
        if 'grayscale' in e:
            packages[-1]['grayscale'] = carved(directory, e['grayscale'])
    return dict(packages=packages), index


def seal_packages(site, directory, unlock, label, places=None, notes=None, **options):
    """A format-4 bundle (its JSON bytes) of the packages in `directory`, format 5 when they have preview files and 6 when
    one has a grayscale design's own file, for sites like `site` (which takes it: unmet_packages): seal()'s options, with `generated` as there and `places` each
    machine's seal_places record. What the seal had to leave out to keep generated content out (a preview's module) is
    added to `notes`, a list, or else printed."""
    told = notes
    notes = [] if notes is None else notes
    unlocks = unlock_files(unlock)
    payload, index = carve_packages(directory)
    requires = package_requirements(site, index)
    missing = unmet_packages(site, requires)
    require(missing is None, f'This site kit does not take these packages ({missing})')
    generated = options.pop('generated', None)
    folder = None
    if generated is not None:
        spec, folder, files = generated
        payload = leave_out_packages(payload, spec, files, places or {}, notes)
        if told is None:
            for note in notes:
                print('NOTE: ' + note, file=sys.stderr)
    format = GRAYSCALE_FORMAT if any('grayscale' in p for p in payload['packages']) else PREVIEWS_FORMAT if any('preview' in p for p in payload['packages']) else PACKAGES_FORMAT
    return sealed(payload, [listed(p['entry']) for p in payload['packages']], requires, unlocks, label,
                  folder=folder, format=format, **options)


def file_fields(data):
    """The index entry fields a whole file gives (FILE_FIELDS but source and origin): its content list and its CRC-32."""
    from .loadable import container
    return dict(content=container.unpack(data)['manifest']['content'], crc32=f"{struct.unpack_from('<I', data, 12)[0]:08x}")


def splice_packages(site, payload):
    """The site kit with a filled format-4 payload's packages added to its own (builder/site-bundle.mjs
    splicePackages): each entry with its file's manifest's `content`."""
    from .loadable import container
    require('generated' not in payload, "This bundle's generated content has not been made: unlock it with its folder.")
    loader = site.get('loader')
    require(isinstance(loader, dict), "This bundle's machines load from files, which this site's OS does not.")
    ids = {p['entry']['id'] for p in payload['packages']}
    require(not ids & {m['id'] for m in [*site['machines'], *site.get('extensions', [])]},
            "A bundle machine is already one of this site's machines.")
    index = site.get('packages') or dict(schema='open-xy.catalog-packages', schema_version=1, device=loader['device'],
                                          format=loader['format'], interface=loader['interface'],
                                          imports={'open-xy': loader['interface']}, packages=[])
    require(not ids & {p['id'] for p in index['packages']}, "A bundle machine is already one of this site's loadable synths.")
    def finished(p):  # a listed preview is the bundle's, which the site does not serve (builder/core.mjs previewListing)
        return dict(p['entry'], **file_fields(base64.b64decode(p['bytes'])),
                    **({'preview': dict(p['entry']['preview'], bundled=True)} if 'preview' in p['entry'] else {}))
    entries = [dict(finished(p), **({'grayscale': finished(p['grayscale'])} if 'grayscale' in p else {}))
               for p in payload['packages']]
    return dict(site, packages=dict(index, packages=[*index['packages'], *entries]))


def sealed_files(payload):
    """Every file a payload of packages holds: (machine, look, the package or its grayscale design's)."""
    for p in payload['packages']:
        yield p['entry']['id'], None, p
        if 'grayscale' in p:
            yield p['entry']['id'], GRAYSCALE_LOOK, p['grayscale']


def fill_packages(payload, made):
    """The format-4 payload with its generated parts put back from what the generator `made` ({data: {machine:
    {symbol: bytes}}, fields: {machine: {field: value}}}), each file's SHA-256 checked against its entry's
    (builder/site-bundle.mjs makeGenerated and fillGenerated)."""
    payload = copy.deepcopy(payload)
    places = payload.pop('generated')['places']
    for machine, look, p in sealed_files(payload):
        data = bytearray(base64.b64decode(p['bytes']))
        mine = [e for e in places if e['machine'] == machine and e.get('look') == look and 'file' not in e]
        for place in (e for e in mine if 'checksum' not in e):
            part = (made['data'][machine][place['symbol']] if 'symbol' in place else
                    field_bytes(machine, made['fields'][machine][place['field']], place))
            at, size = place['offset'], place['size']
            require(len(part) == size and not any(data[at:at + size]), 'Unsupported site bundle')
            data[at:at + size] = part
        fill_checksums(data, [e for e in mine if 'checksum' in e])
        require(hashlib.sha256(data).hexdigest() == p['entry']['sha256'],
                f'This folder’s files did not make what these machines were sealed with ({machine}). Nothing was unlocked.')
        p['bytes'] = base64.b64encode(bytes(data)).decode('ascii')
        shown = [e for e in places if e['machine'] == machine and e.get('look') == look and 'file' in e]
        if shown:
            preview = fill_preview(machine, base64.b64decode(p['preview']), shown, made)
            require(hashlib.sha256(preview).hexdigest() == p['entry']['preview']['sha256'],
                    f'This folder’s files did not make what these machines were sealed with ({machine}). Nothing was unlocked.')
            p['preview'] = base64.b64encode(preview).decode('ascii')
    return payload


def generated_forms(payload, originals, previews=None):
    """What a format-4 or 5 payload's generated content is, from the original files (ID -> bytes) and preview files
    (ID -> bytes, for a grayscale design): (label, bytes) of each left-out part as it was, a field's also as a preview
    file's JSON writes it, and of each generated preset's integers in document order as int16 (where they fit), int32
    and float32, little-endian."""
    def integers(value):
        if type(value) is int:
            yield value
        for inner in value.values() if isinstance(value, dict) else value if isinstance(value, list) else ():
            yield from integers(inner)
    out = []
    for place in payload['generated']['places']:
        if 'checksum' in place or 'file' in place or 'look' in place:  # a preview's, or a grayscale file's, hold the same
            continue
        part = originals[place['machine']][place['offset']:place['offset'] + place['size']]
        label = f"{place['machine']} {place.get('symbol') or place['field']} at {place['offset']}"
        out.append((label, part))
        if 'field' in place:
            out.append((label + ' as JSON', json_text(part.decode('utf-8'))))
        if place.get('part') == 'file':
            values = list(integers(json.loads(part)))
            if all(-2 ** 15 <= v < 2 ** 15 for v in values):
                out.append((label + ' int16', struct.pack(f'<{len(values)}h', *values)))
            if all(-2 ** 31 <= v < 2 ** 31 for v in values):
                out.append((label + ' int32', struct.pack(f'<{len(values)}i', *values)))
            out.append((label + ' float32', struct.pack(f'<{len(values)}f', *values)))
    for machine in sorted({e['machine'] for e in payload['generated']['places'] if e.get('field') == 'grayscaleArtwork'}):
        design = json.loads((previews or {})[machine])['grayscaleArtwork']
        out += [(f'{machine} grayscaleArtwork', design.encode('utf-8')), (f'{machine} grayscaleArtwork as JSON', json_text(design))]
    return out


def leftovers(payload, originals, run=8, previews=None, keep=None):
    """Every run of `run` or more bytes of a format-4 or 5 payload's generated content (generated_forms) still in it:
    in each sealed file, preview file and preview module, and in the rest of the payload's JSON. [(what, offset in it, bytes, where, offset there)]. Runs of
    one repeated byte value say nothing and are not reported, nor with `keep` runs shorter than that; the longest come
    first. A good seal still shows short runs of what every preset and page has (keys, quotes, attribute names)."""
    rest = copy.deepcopy(payload)
    for _machine, _look, p in sealed_files(rest):
        p.pop('bytes')
        p.pop('preview', None)
    named = [(machine + ('.' + look if look else ''), p) for machine, look, p in sealed_files(payload)]
    hay = [(f"{name}.xymod as sealed", base64.b64decode(p['bytes'])) for name, p in named]
    for name, p in named:
        if 'preview' in p:
            text = base64.b64decode(p['preview'])
            hay.append((f"{name}.preview.json as sealed", text))
            module = preview_wasm(text)
            if module:
                hay.append((f"{name}'s preview module as sealed", base64.b64decode(text[module[0]:module[1]])))
    hay.append(('payload JSON', canonical(rest)))
    found, forms = [], generated_forms(payload, originals, previews)
    for where, haystack in hay:
        windows = {}
        for at in range(len(haystack) - run + 1):
            windows.setdefault(haystack[at:at + run], at)
        for what, blob in forms:
            at = 0
            while at <= len(blob) - run:
                window = blob[at:at + run]
                if window not in windows or len(set(window)) == 1:
                    at += 1
                    continue
                there, end = windows[window], at + run
                while end < len(blob) and there + end - at < len(haystack) and haystack[there + end - at] == blob[end]:
                    end += 1
                if end - at >= (keep or run):
                    found.append((what, at, end - at, where, there))
                at = end
        del windows
    return sorted(found, key=lambda f: -f[2])


def load(path):
    return json.loads(Path(path).read_text(encoding='utf-8'))


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    commands = parser.add_subparsers(dest='command', required=True)
    sealing = commands.add_parser('seal', help="seal what a combined kit adds to a site kit, or machine files")
    sealing.add_argument('--site', required=True, type=Path, help="the site's kit.json")
    sealing.add_argument('--combined', type=Path,
                         help="kit.json exported from the site's collection with the bundle's machines after its own")
    sealing.add_argument('--packages', type=Path,
                         help="in place of --combined, for a site whose OS loads machines from files: a folder of "
                              "verified .xymod packages with its index.json (with --generated, each machine's "
                              "<id>.places.json beside its file)")
    sealing.add_argument('--unlock', required=True, type=Path, action='append',
                         help='a file that unlocks it, read and never copied (repeat for each build of the file it '
                              f'accepts, at most {UNLOCK_FILES})')
    sealing.add_argument('--label', required=True, help='what the unlock file is, as the builder asks for it (may name the accepted version)')
    sealing.add_argument('--title', help="the bundle's title (default: its machines' names)")
    sealing.add_argument('--tag', help=f"a short tag (at most {TEXT_LIMITS['tag']} characters) the builder shows on its "
                                       "machines' cards (default: the title)")
    sealing.add_argument('--help-step', action='append', dest='help_steps', metavar='STEP',
                         help=f"one step of how to get the unlock file, which the builder shows beside it (repeat, in "
                              f"order: at most {HELP_STEPS} of {TEXT_LIMITS['help_step']} characters; https:// URLs become "
                              f"links)")
    sealing.add_argument('--generated', type=Path, metavar='SPEC',
                         help='a generated-content spec (JSON): parts of the machines the builder makes again at unlock '
                              'from files in a folder, with the generator it runs (docs/catalog.md#generated-content)')
    sealing.add_argument('--folder', type=Path, action='append',
                         help='with --generated: a folder holding an unlock file and every file the generator reads '
                              '(one per --unlock)')
    sealing.add_argument('--unlock-version', metavar='PATH',
                         help="with --generated: the path in the folder of a file naming the unlock file's version, "
                              'which the builder shows when a folder holds a build it does not accept')
    sealing.add_argument('--salt', help="an earlier bundle's unlock salt, so browsers that unlocked it open this one too")
    sealing.add_argument('--name', required=True, help='the file name it is published under: bundles/<name>.json')
    sealing.add_argument('--out', required=True, type=Path, help='the folder to write <name>.json into')
    checking = commands.add_parser('check', help='whether a site kit still holds what a bundle requires')
    checking.add_argument('--site', required=True, type=Path, help="the site's kit.json")
    checking.add_argument('--bundle', required=True, type=Path, help='the bundle file')
    looking = commands.add_parser('leftovers', help="where a sealed bundle of machine files still holds its generated "
                                                    "content (run privately: it reads the original files)")
    looking.add_argument('--bundle', required=True, type=Path, help='the bundle file')
    looking.add_argument('--unlock', required=True, type=Path, help='a file that unlocks it')
    looking.add_argument('--packages', required=True, type=Path, help='the folder of the original files it was sealed from')
    reserving = commands.add_parser('reserve', help="numbers to reserve for a bundle's machines")
    reserving.add_argument('--collection', required=True, type=Path, help="the site's collection file")
    reserving.add_argument('--machine', action='append', required=True, type=Path, help="a bundle machine's folder")
    args = parser.parse_args(argv)
    if args.command == 'check':
        try:
            requires = listing(args.bundle.read_bytes())['requires']
            site = load(args.site)
        except (ValueError, OSError) as error:
            parser.exit(1, 'ERROR: ' + str(error) + '\n')
        try:
            require(isinstance(site, dict), 'not a kit')
            missing = unmet(site, requires)
        except (ValueError, KeyError, TypeError, AttributeError) as error:
            parser.exit(1, f'ERROR: Unsupported site kit: {args.site} ({type(error).__name__}: {error})\n')
        if missing is not None:
            parser.exit(1, 'This site kit changed what the bundle relies on, or already holds what it adds '
                           f'({missing}): seal it again.\n')
        print('This site kit holds everything the bundle relies on: list it for this release too.')
        return
    if args.command == 'leftovers':
        try:
            _public, payload = unseal(args.bundle.read_bytes(), read_unlock(args.unlock))
            require('generated' in payload and 'packages' in payload, 'Not a bundle of machine files with generated content')
            originals = {p['entry']['id']: (args.packages / p['entry']['file']).read_bytes() for p in payload['packages']}
            previews = {p['entry']['id']: (args.packages / p['entry']['preview']['file']).read_bytes()
                        for p in payload['packages'] if 'preview' in p}
            found = leftovers(payload, originals, previews=previews)
        except (ValueError, OSError) as error:
            parser.exit(1, 'ERROR: ' + str(error) + '\n')
        for what, at, length, where, there in found:
            print(f'{what} (+{at}): {length} bytes in {where} at {there}')
        print(f'{len(found)} runs of 8 or more bytes of generated content found' if found else
              'No run of 8 or more bytes of generated content is left in the bundle.')
        parser.exit(1 if found else 0)
    if args.command == 'reserve':
        from .machines import collection, machine_at, read_collection
        try:
            site = collection(read_collection(args.collection))
            entries = reservations(site, [machine_at(path) for path in args.machine])
        except (ValueError, OSError) as error:
            parser.exit(1, 'ERROR: ' + str(error) + '\n')
        print('Add to catalog/bundles.json "reserved":')
        print(json.dumps(entries, indent=2))
        return
    try:
        require(args.name.replace('-', '').replace('_', '').isalnum() and len(args.name) <= 64, 'Invalid bundle name')
        require((args.combined is None) != (args.packages is None), 'Give --combined or --packages')
        site = load(args.site)
        require((args.generated is None) == (args.folder is None), '--generated and --folder go together')
        require(args.folder is None or len(args.folder) == len(args.unlock), 'Give one --folder per --unlock')
        require(args.unlock_version is None or args.generated is not None, '--unlock-version goes with --generated')
        unlocks = [read_unlock(path) for path in args.unlock]
        generated = None if args.generated is None else generated_spec(args.generated, args.folder, unlocks)
        options = dict(title=args.title, salt=None if args.salt is None else read_salt(args.salt), tag=args.tag,
                       help=args.help_steps, generated=generated, version=args.unlock_version)
        if args.packages is None:
            data = seal(site, load(args.combined), unlocks, args.label, **options)
        else:
            places = {path.name[:-len('.places.json')]: load(path) for path in args.packages.glob('*.places.json')}
            data = seal_packages(site, args.packages, unlocks, args.label, places, **options)
        args.out.mkdir(parents=True, exist_ok=True)
        (args.out / (args.name + '.json')).write_bytes(data)
        entry = catalog_entry(data, f'bundles/{args.name}.json', site['version'])
    except (ValueError, OSError) as error:
        parser.exit(1, 'ERROR: ' + str(error) + '\n')
    print('Site bundle: ' + str(args.out / (args.name + '.json')))
    print('List it in catalog/bundles.json "bundles": ' + json.dumps(entry))


if __name__ == '__main__':
    main(sys.argv[1:])
