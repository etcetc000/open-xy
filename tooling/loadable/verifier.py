"""Open-XY loadable / verifier: packages checked as files: one, or a folder with its index.json."""
import json
from pathlib import Path

from ..formats import require, sha
from .budgets import ARTWORK_ROOM, artwork_bytes, counted_bytes, counted_gui_bytes
from .container import decode_cont, decode_l2pl, unpack
from .descriptors import display_of
from .packing import preset_params
from .part_link import SYNTHETIC_LINK_ADDRESS, synthetic_exports
from .reference_loader import checked, marks_of, place, place_gui, place_machine
from .xymod import (
    ABI_MAJOR, ABI_MINOR, DEVICE, DISPLAY_REASONS, HAS_GUI_PART, HEADER, IMPORT, OS, STANDARD, SYNTH, SYNTHETIC_NUMBERS
)

INDEX_SCHEMA = 'open-xy.catalog-packages'


def verify_package(data, line_id, *, exports=None, address=None):
    """Verify a format-4 `.xymod` package on the current runtime interface: `checked`,
    `place`, `place_gui`, `CONT` artwork matching `DESC`, and `L2PL` decoding if present."""
    exports = list(synthetic_exports() if exports is None else exports)
    address = SYNTHETIC_LINK_ADDRESS if address is None else address
    end = address + 0x1000000
    _magic, standard, _head, _size, crc, _count, flags, _at, _n, kind = HEADER.unpack_from(data)
    require(standard == STANDARD, f'{line_id}: expected format {STANDARD}, got {standard}')
    checked_info = checked(data, address, end, line_id)
    unpacked = unpack(data)
    interface = f'{ABI_MAJOR}.{ABI_MINOR}'
    require(unpacked['manifest'].get('imports') == {IMPORT: interface},
            f'{line_id}: expected interface {interface}')
    synth = kind == SYNTH
    placed = place(data, address, end, exports, line_id) if synth else \
        place_machine(data, address, end, exports, line_id, SYNTHETIC_NUMBERS)
    drawn = place_gui(data, address, end, exports, line_id) if synth else None
    marks = unpacked['manifest'].get('start_marks')  # none: each start reads the file whole
    require(marks is None or type(marks) is int and marks == marks_of(placed, kind),
            f'{line_id}: start_marks are not those of its machine')
    sections = {tag: body for tag, body, _word in unpacked['sections']}
    if flags & HAS_GUI_PART or b'GUIP' in sections:
        require(drawn['display'] == 'part' and drawn['why'] == 0,
                f'{line_id}: GUI part did not place ({DISPLAY_REASONS.get(drawn["why"], drawn["why"])})')
    display, _why = display_of(checked_info['desc']) if synth else (None, None)
    cont = decode_cont(sections[b'CONT']) if b'CONT' in sections else {}
    if display is not None:
        asset = f"display/{display['asset']}"
        require(asset in cont and len(cont[asset]) > 0,
                f'{line_id}: CONT is missing DESC artwork asset {asset}')
    for path, body in cont.items():
        require(not path.startswith('display/') or artwork_bytes(body) <= ARTWORK_ROOM,
                f'{line_id}: {path} would take more than the {ARTWORK_ROOM >> 10} KiB a page has on the device')
    if not synth:
        require(any(path.startswith('display/') for path in cont) == bool(unpacked['manifest'].get('own_page')),
                f'{line_id}: a machine has artwork exactly when it has a page of its own')
    defaults = unpacked['manifest'].get('default_params')
    require(defaults is None or isinstance(defaults, list) and len(defaults) == 8 and
            all(type(v) is int and 0 <= v <= 32767 for v in defaults), f'{line_id}: invalid default_params')
    # The runtime lists a preset in presets/<id>/ as the mod's without reading it (LoadOverlay.hpp
    # sdk_loader_preset_type), and takes its engine entry from the manifest (read_manifest): each is a JSON object
    # whose "type" is the manifest's name. Only presets/<id>/ and aux_presets/ hold presets.
    name, id = unpacked['manifest'].get('name'), unpacked['manifest'].get('id')
    require(f'presets/{id}/default.json' not in cont or defaults == preset_params(cont, id),
            f'{line_id}: default_params are not those of its default preset')
    for path, body in cont.items():
        require(not path.startswith(('presets/', 'aux_presets/')) or json.dumps(path) == f'"{path}"',
                f'{line_id}: a preset path the manifest cannot give as it is: {path}')  # the runtime lists it from there
        if path.startswith('presets/'):
            require(path.startswith(f'presets/{id}/') and path.count('/') == 2 and path.endswith('.json'),
                    f'{line_id}: a preset outside presets/{id}/: {path}')
            try:
                preset = json.loads(body)
            except ValueError:
                preset = None
            require(isinstance(preset, dict) and preset.get('type') == name,
                    f'{line_id}: {path} must be a preset of type "{name}"')
    expected_content = [{'path': path, 'bytes': len(body)} for path, body in sorted(cont.items())]
    require(unpacked['manifest'].get('content', []) == expected_content,
            f'{line_id}: manifest content list does not match CONT')
    memory = unpacked['manifest'].get('memory', {})
    if 'page' in memory.get('gui', {}):  # a packaged file states what the device counts against each budget
        total = lambda m: m['code'] + m['data'] + m['working'] + m.get('page', 0)
        require(total(memory['audio']) == counted_bytes(data) and total(memory['gui']) == counted_gui_bytes(data),
                f'{line_id}: manifest memory does not match what the device counts')
    if b'L2PL' in sections:
        decode_l2pl(sections[b'L2PL'], placed['at'], exports=exports)
    return dict(id=line_id, format=standard, interface=interface, crc32=f'{crc:08x}',
                sha256=sha(data), bytes=len(data), has_gui_part=bool(flags & HAS_GUI_PART),
                has_l2=b'L2PL' in sections, audio=placed, gui=drawn, content=sorted(cont))


def verify_package_index(directory, *, exports=None, address=None):
    """Verify `<directory>/index.json` and every `.xymod` file it lists."""
    directory = Path(directory)
    index = json.loads((directory / 'index.json').read_text(encoding='utf-8'))
    interface = f'{ABI_MAJOR}.{ABI_MINOR}'
    require(index.get('schema') == INDEX_SCHEMA and index.get('schema_version') == 1,
            'Unsupported catalog packages index')
    require(index.get('device') == DEVICE and index.get('os') == OS and
            index.get('format') == STANDARD and index.get('interface') == interface and
            index.get('imports') == {IMPORT: interface},
            'Catalog packages index header does not match this runtime')
    packages = index.get('packages')
    require(isinstance(packages, list) and packages, 'Catalog packages index lists no packages')
    seen = set()
    results = []
    for entry in packages:
        pid = entry['id']
        require(pid not in seen, f'Duplicate package ID in index: {pid}')
        seen.add(pid)
        path = directory / entry['file']
        require(path.is_file(), f'Missing package file: {path}')
        data = path.read_bytes()
        info = verify_package(data, pid, exports=exports, address=address)
        require(entry['bytes'] == info['bytes'] and entry['sha256'] == info['sha256'] and
                entry['crc32'] == info['crc32'] and entry['format'] == STANDARD and
                entry['interface'] == interface and entry['imports'] == {IMPORT: interface},
                f'{pid}: index metadata does not match {entry["file"]}')
        results.append(info)
    return index, results


def main(argv=None):
    import argparse
    parser = argparse.ArgumentParser(prog='python -m tooling.loadable',
                                     description='Verify standalone .xymod packages and their index.json.')
    sub = parser.add_subparsers(dest='command', required=True)
    verifying = sub.add_parser('verify', help='verify every .xymod package listed in <dir>/index.json')
    verifying.add_argument('directory', type=Path, help='folder holding <id>.xymod files and index.json')
    args = parser.parse_args(argv)
    index, results = verify_package_index(args.directory)
    print(f"PASS: verified {len(results)} packages (format {index['format']}, interface {index['interface']}) "
          f"in {args.directory}")
    return 0
