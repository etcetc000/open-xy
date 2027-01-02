"""Open-XY loadable / interface: the version of the runtime interface that a file states: the lowest one with all that the
file can use (docs/loadable-standard.md, "The version a file states")."""
import json
import re
import struct

from . import xymod
from .container import l2pl_exports
from .reference_loader import part_head

# What each minor version since 0 has: how many of the exports; the older ones whose service every base links since it
# (`served`); the sections, manifest fields and values of the manifest's `uses` that a file can have since it
# (`package`); and `detectable`, when all it added is those, or a longer table with its size in LoadFile.hpp. The rest is
# for the check of a new version (tooling/loadable_abi.py): `links`, `refuses`, `accepts` and `shown`.
MINORS_FILE = 'sdk/abi/minors.json'
MINORS = json.loads((xymod.ROOT / MINORS_FILE).read_text(encoding='utf-8'))
TABLES_FILE = 'sdk/platform/opxy-1.2.1/loadable/LoadFile.hpp'
# Manifest fields that no base reads: a new one needs no newer base.
FOR_PEOPLE = {'version', 'sdk', 'own_page', 'memory', 'source', 'licence', 'description', 'title', 'how_to'}


def part_imports(part):
    (_image, _bss, _align, _table, _entries, count, *_), _offsets, _image_at, imports_at, _fixups_at = part_head(part, 0)
    return struct.unpack_from(f'<{count}I', part, imports_at)


# How each section names the exports it uses. A file with any other section states the packer's own version.
IMPORTS = {b'AUDP': part_imports, b'GUIP': part_imports, b'MACH': part_imports, b'L2PL': l2pl_exports,
           **dict.fromkeys((b'DESC', b'REQS', b'CONT', b'SRCD'), lambda _data: ())}


def tables_source():
    return (xymod.ROOT / TABLES_FILE).read_text(encoding='utf-8')


def table_lists(kind):
    """The lists of sizes (tooling/loadable_abi.py SIZES) of the tables a base reads from a whole file of this kind."""
    copied = ('placedExtension',) if kind == 'extension' else ('placedMachine', 'placedPlayer')
    text = tables_source()
    return [name for function in copied
            for name in re.findall(r'placedTable\(r, (\w+),', re.search(rf'\b{function}\(TableRoom.*?\n}}', text, re.S)[0])]


def tables_minor(kind):
    """The last minor version that made one of those tables longer. Its file has the longer ones, used or not."""
    text = tables_source()
    return max(int(minor) for name in table_lists(kind)
               if (kind == 'sample' or name != 'kSampleMachineSizes') and  # only samples have a SampleMachine row
               name != 'kRegistrationSizes' and  # only a master processor has one, marked by uses masterControls
               name != 'kExtensionSizes'  # what is new in it is null, and `uses` names it when it is not (extensions.ROOMS)
               for minor in re.findall(r'\{(\d+), ', re.search(rf'\b{name}\[\] = \{{([^;]*)\}};', text)[1]))


def fields(value, at=''):
    """The path of every field in a JSON value: `content`, `content.path`, ..."""
    if isinstance(value, dict):
        for key, inner in value.items():
            yield at + key
            yield from fields(inner, f'{at}{key}.')
    elif isinstance(value, list):
        for inner in value:
            yield from fields(inner, at)


def package_uses(manifest, sections):
    """A file's sections, the manifest fields a base may read and what `uses` lists, as MINORS names them."""
    section = lambda tag, major, minor: f'section {tag.decode("ascii")} {major}.{minor}'
    uses = {section(b'SUMS', *xymod.KNOWN[b'SUMS'][:2])}  # container.pack adds it
    for tag, _data, *word in sections:
        uses.add(section(tag, *((word[0] >> 8 & 255, word[0] & 255) if word else xymod.KNOWN[tag][:2])))
    # This need also identifies the longer hooks table, first understood by 1.14.
    if 'recorder.stereo' in manifest.get('needs', ()):
        uses.add('need recorder.stereo')
    uses.update(f'uses {name}' for name in manifest.get('uses', ()))
    return uses | {f'field {name}' for name in fields({k: v for k, v in manifest.items() if k not in FOR_PEOPLE})}


def lowest_minor(manifest, sections):
    """The lowest minor version whose base has all that the file can use. Not below one that added something a file does
    not show (without `detectable`), and the packer's own when the file has something that no minor version lists. A
    need that identifies a new table also sets a minimum version. Other needs are checked by the base."""
    if any(tag not in IMPORTS for tag, *_ in sections):
        return xymod.ABI_MINOR
    imports = {ordinal for tag, data, *_ in sections for ordinal in IMPORTS[tag](data)}
    exports = 1 + max(imports, default=-1)
    served = {i: {xymod.EXPORT_NAMES.index(name) for name in minor.get('served', ())} for i, minor in enumerate(MINORS)}
    least = max(i for i, minor in enumerate(MINORS) if not i or not minor.get('detectable') or imports & served[i])
    if any(tag == b'MACH' for tag, *_ in sections):
        least = max(least, tables_minor(manifest['kind']))
    uses, listed = package_uses(manifest, sections), set()
    for i, minor in enumerate(MINORS):
        listed.update(minor.get('package', ()))
        if i >= least and exports <= minor['exports'] and uses <= listed:
            return i
    return xymod.ABI_MINOR


def stated(manifest, sections):
    """The manifest with the interface version its file needs."""
    return {**manifest, 'imports': {xymod.IMPORT: f'{xymod.ABI_MAJOR}.{lowest_minor(manifest, sections)}'}}
