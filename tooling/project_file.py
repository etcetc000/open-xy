"""Project files: the `.openxy` file that holds a whole project, the reference reader and writer.

An ordinary ZIP file with stock's own data, the list of the mods it uses and one part for each other
kind of data. The format is in docs/project-file.md; the firmware's reader and writer are
sdk/platform/opxy-1.2.1/project/ProjectZipReader.hpp and ProjectZipWriter.hpp."""
from collections import Counter, namedtuple
import io
import json
import re
import struct
import zipfile
import zlib

from .formats import require
from .machines import reject_constant
from .projects import SECTION_NAME, canonical_json

SCHEMA = 'open-xy.project'
SCHEMA_VERSION = 1
PROJECT = 'project.xy'
MANIFEST = 'openxy.json'
KINDS = ('engine', 'effect', 'player')
LEAST_NUMBER = {'engine': 0, 'effect': 0, 'player': 6}   # players below are stock's
MOST_NUMBER = 0x7fffffff
MOD_ID = re.compile(r'[a-z][a-z0-9_.-]{0,62}')
TEXTS, TEXT_BYTES = ('name', 'version'), 64   # a mod's name and version, and the most each takes in UTF-8
LOCAL_MARK, ENTRY_MARK, END_MARK = b'PK\x03\x04', b'PK\x01\x02', b'PK\x05\x06'
LOCAL, ENTRY, END = struct.Struct('<4s5H3I2H'), struct.Struct('<4s6H3I5H2I'), struct.Struct('<4s4H2IH')

# `parts` are documents by section name, `left_out` the names of those that are there but not read.
Project = namedtuple('Project', 'data mods parts left_out')
Entry = namedtuple('Entry', 'flags method crc stored bytes data')


class NewerProject(ValueError):
    """The project was saved by a newer Open-XY, in a form this reader doesn't know."""


def part_name(section):
    return f'parts/{section}.json'


def pack(entries):
    """The ZIP file of (name, bytes) pairs, byte for byte as the firmware writes them."""
    file = io.BytesIO()
    with zipfile.ZipFile(file, 'w', zipfile.ZIP_STORED) as archive:
        for name, data in entries:
            info = zipfile.ZipInfo(name)   # dated 1980-01-01
            info.create_system = 3         # Unix, so that the permissions count
            info.external_attr = 0o100644 << 16
            archive.writestr(info, data)
    return file.getvalue()


def write(data, mods=(), parts=None, written_by=None):
    """The project file for stock's `data`, the mods it uses and its parts by section name."""
    manifest = {'schema': SCHEMA, 'schema_version': SCHEMA_VERSION, 'mods': sorted(mods, key=lambda mod: (mod['id'], kinds_of(mod)))}
    if written_by is not None:
        require(isinstance(written_by, str), 'written_by: not a string')
        manifest['written_by'] = written_by
    check_manifest(manifest)
    for mod in mods:
        require(shortened(mod) == mod, f"{mod['id']}: a name or version that isn't a string of at most {TEXT_BYTES} bytes")
    for section, part in (parts or {}).items():
        check_part(section, part)
    return pack([(PROJECT, data), *((part_name(section), canonical_json(part)) for section, part in sorted((parts or {}).items())),
                 (MANIFEST, canonical_json(manifest))])


def directory(raw):
    """Every entry by name, a list for a name used more than once; the data isn't checked yet."""
    require(len(raw) >= END.size, 'the project file is cut short')
    mark, _, _, _, count, size, start, comment = END.unpack_from(raw, len(raw) - END.size)
    require(mark == END_MARK and not comment and start + size == len(raw) - END.size,
            'the project file is cut short or has something behind its end')
    at, entries = start, {}
    for _ in range(count):
        require(at + ENTRY.size <= start + size, 'the directory is damaged')
        mark, _, _, flags, method, _, _, crc, stored, length, name, extra, note, _, _, _, header = ENTRY.unpack_from(raw, at)
        behind = at + ENTRY.size + name + extra + note
        require(mark == ENTRY_MARK and behind <= start + size, 'the directory is damaged')
        name = raw[at + ENTRY.size:at + ENTRY.size + name]
        # ZIP has no checksum over the directory. A damaged name would look like an unknown entry, so it
        # is compared with the one in front of the data.
        require(header + LOCAL.size <= len(raw), f'{name}: outside the file')
        mark, *_, local_name, local_extra = LOCAL.unpack_from(raw, header)
        data = header + LOCAL.size + local_name + local_extra
        require(mark == LOCAL_MARK and raw[header + LOCAL.size:header + LOCAL.size + local_name] == name,
                f'{name}: damaged')
        entries.setdefault(name, []).append(Entry(flags, method, crc, stored, length, data))
        at = behind
    require(at == start + size, 'the directory is damaged')
    return entries


def contents(raw, entries, name):
    """The checked data of an entry, or None when there is none."""
    found = entries.get(name.encode(), [])
    if not found:
        return None
    require(len(found) == 1, f'{name}: there twice')
    entry, = found
    require(not entry.flags & 1 and not entry.method and entry.stored == entry.bytes, f'{name}: compressed or encrypted')
    data = raw[entry.data:entry.data + entry.bytes]
    require(zlib.crc32(data) == entry.crc, f'{name}: damaged')
    return data


def document(data, name):
    try:
        value = json.loads(data.decode('utf-8'), parse_constant=reject_constant)
    except (ValueError, RecursionError) as error:
        raise ValueError(f'{name}: not JSON') from error
    require(isinstance(value, dict), f'{name}: not an object')
    return value


def version_of(value, key, name):
    require(type(value.get(key)) is int and value[key] >= 1, f'{name}: needs a positive integer {key}')
    return value[key]


def kinds_of(mod):
    return [kind for kind in KINDS if kind in mod]


def shortened(mod):
    """A mod as a reader takes it: without a name or version that isn't a string, and one that is too long is cut
    between two characters."""
    def cut(text):
        text = text[:TEXT_BYTES]
        while len(text.encode(errors='surrogatepass')) > TEXT_BYTES:
            text = text[:-1]
        return text
    return {key: cut(value) if key in TEXTS else value for key, value in mod.items()
            if key not in TEXTS or isinstance(value, str)}


def check_manifest(value):
    """The mods openxy.json lists."""
    require(value.get('schema') == SCHEMA, f'{MANIFEST}: not {SCHEMA}')
    if version_of(value, 'schema_version', MANIFEST) > SCHEMA_VERSION:
        raise NewerProject('the project was saved by a newer Open-XY')
    mods = value.get('mods')
    require(isinstance(mods, list) and all(isinstance(mod, dict) for mod in mods), f'{MANIFEST}: needs a list of mods')
    numbers, ids = Counter(), Counter()
    for mod in mods:
        require(isinstance(mod.get('id'), str) and MOD_ID.fullmatch(mod['id']), f'{MANIFEST}: a mod without a valid id')
        kinds = kinds_of(mod)
        require(len(kinds) <= 1, f"{mod['id']}: more than one of {', '.join(KINDS)}")
        for kind in kinds:
            require(type(mod[kind]) is int and LEAST_NUMBER[kind] <= mod[kind] <= MOST_NUMBER, f"{mod['id']}: invalid {kind}")
            numbers[kind, mod[kind]] += 1
        ids[mod['id'], *kinds] += 1
    require(all(times == 1 for times in numbers.values()), f'{MANIFEST}: two mods with one number')
    require(all(times == 1 for times in ids.values()), f'{MANIFEST}: a mod twice')
    return mods


def check_part(section, value):
    require(SECTION_NAME.fullmatch(section), f'invalid section name {section!r}: use owner.name')
    return version_of(value, 'version', part_name(section))


def read(raw, known=None):
    """The project in a file's bytes. ValueError means that it isn't opened and the file is left alone;
    NewerProject, that a newer Open-XY can. `known` gives the newest version the reader knows of each part
    it wants; without it, every part is read. The rest is ignored, unchecked, but parts are named in `left_out`."""
    entries = directory(raw)
    manifest = contents(raw, entries, MANIFEST)
    require(manifest is not None, f'{MANIFEST} is missing')
    mods = [shortened(mod) for mod in check_manifest(document(manifest, MANIFEST))]
    data = contents(raw, entries, PROJECT)
    require(data is not None, f'{PROJECT} is missing')
    names = [name.decode('utf-8', 'replace') for name in entries]
    sections = [name[6:-5] for name in names if name.startswith('parts/') and name.endswith('.json')]
    if known is None:
        known = {section: None for section in sections}
    parts, left_out = {}, []
    for section in sorted(sections):
        part = contents(raw, entries, part_name(section)) if section in known else None
        try:
            require(part is not None, f'{section}: unknown')
            part = document(part, part_name(section))
            version = check_part(section, part)
            require(known[section] is None or version <= known[section], f'{section}: from a newer Open-XY')
            parts[section] = part
        except ValueError:
            left_out.append(section)
    return Project(data, mods, parts, left_out)
