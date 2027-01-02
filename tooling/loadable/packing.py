"""Open-XY loadable / packing: a machine's or extension's file from its linked parts."""
import json
from pathlib import Path
import struct

from ..formats import require
from .budgets import counted_gui_bytes, memory_of, pool_bytes
from .container import encode_cont, encode_l2pl, encode_part, encode_reqs, manifest, pack, unpack
from .descriptors import artwork, encode_desc
from .interface import stated
from .part_link import link_part
from .reference_loader import checked, place, place_gui, place_machine, place_part
from .xymod import (
    CONTROL_ENTRIES, CONTROL_STATE, DISPLAY_REASONS, DISPLAY_STATE, ENTRIES, EXPORT_NAMES, EXTENSION, GUI_ENTRIES,
    HAS_GUI_PART, KINDS, LINE, ROLE_GUI, ROOT, SHARED, SYNTHETIC_NUMBERS, VOICES
)


def needs(part):
    """The capabilities a machine's file needs for the memory its part asks for (with_content adds the content's)."""
    purposes = {p for p, _n, _a in part['requests']}
    return [name for name, purpose in (('memory.voices', VOICES), ('memory.shared', SHARED)) if purpose in purposes]


def gui_entries(m):
    """The GUI part's entry symbols, in table order."""
    control = track_control_of(m)
    return [f'_{m.prefix}_{e}' for e in GUI_ENTRIES] + \
        [f'{m.prefix}_{e}' for e in CONTROL_ENTRIES[:(4 if control.get('savedBytes') else 2) if control else 0]]


def start_marks(m):
    """What a start marks a machine's number as (DrumMachines.hpp DrumMark), which its manifest states so that the start
    reads no more of its file: a kit (2, with padMix 6), a sample engine on the sampler's page (8, with controls of its
    own 16) or on the drum page (32), else 0. None for a machine whose file each start reads whole: a controller, whose
    row in the track control table comes from its part."""
    from ..adapters import pad_mix, synth_control_row, track_control_row
    if track_control_row(m) is not None:
        return None
    if m.kind == 'drum':
        return 6 if pad_mix(m) else 2
    if m.kind == 'sample':
        return {7: 32, 2: 8 if synth_control_row(m) is None else 16}.get(m.sample_page)
    return 0


def track_control_of(m):
    return m.definition['resources'].get('trackControl') or {}


def preset_params(files, id):
    """The parameters of a package's default preset, which its engine-list entry has too, or None without one."""
    try:
        return json.loads(files[f'presets/{id}/default.json'])['engine']['params']
    except (KeyError, TypeError, ValueError):
        return None


def with_content(data, files):
    """The package with its CONT section replaced by `files` (paths below content/), listed
    in the manifest's `content`, and an engine's `default_params` from its default preset: a start reads no CONT."""
    fields = unpack(data)
    if KINDS[fields['manifest']['kind']].pool == 'engine':
        params = preset_params(files, fields['manifest']['id'])
        fields['manifest'] = {**{k: v for k, v in fields['manifest'].items() if k != 'default_params'},
                              **({} if params is None else {'default_params': params})}
    sections = [s for s in fields.pop('sections') if s[0] != b'CONT'] + ([(b'CONT', encode_cont(files))] if files else [])
    needs = [n for n in fields['manifest'].get('needs', []) if not n.startswith('content.')]
    needs += [need for need, used in (('content.artwork', any(p.startswith('display/') for p in files)),
                                      ('content.presets', any(p.startswith(('presets/', 'aux_presets/')) for p in files)),
                                      ('content.catalog', any(p.startswith('presets/') and p.endswith('/default.json')
                                                              for p in files) or 'default_params' in fields['manifest'])) if used]
    fields['manifest'] = stated(dict(fields['manifest'], needs=needs,
                                     content=[{'path': p, 'bytes': len(d)} for p, d in sorted(files.items())]), sections)
    data = pack(sections=sections, **fields)
    # The load overhead the manifest states: the file's temporary copy and the manifest's values (LoadFile.hpp place).
    for _ in range(3):
        memory = {role: dict(m, load_overhead=len(data) + 16 * 2048)
                  for role, m in fields['manifest'].get('memory', {}).items()}
        # The rest of what its page counts on the GUI processor: the descriptor and further blocks.
        if memory:
            gui = dict(memory.get('gui', dict(code=0, data=0, working=0, load_overhead=len(data) + 16 * 2048)), page=0)
            memory['gui'] = dict(gui, page=counted_gui_bytes(data) - gui['code'] - gui['data'] - gui['working'])
        fields['manifest'] = dict(fields['manifest'], memory=memory)
        data = pack(sections=sections, **fields)
    return data


def gui_requests(m):
    """The GUI part's request blocks: its display state (resources.display.stateBytes), then
    with track control its states: a copy per track (16, aux tracks included), or one for a
    unique machine, each rounded up to its alignment."""
    display = m.definition['resources']['display']
    blocks = [(DISPLAY_STATE, display['stateBytes'], display['stateAlignment'])]
    control = m.definition['resources'].get('trackControl') if m.kind == 'synth' else None
    if control:
        align = control['stateAlignment']
        stride = -(-control['stateBytes'] // align) * align
        blocks.append((CONTROL_STATE, (1 if control.get('unique') else 16) * stride, align))
    return blocks


def voice_record(m, part):
    """The descriptor's voice record (VOICE) for a synth's linked audio part: its declared
    voice and shared sizes, capacity and output gain, and what its voice unit computes from the compiled
    types (loaded_voice.cpp.in voice_layout): the voice's zeroed prefix and the shared
    state's alignment."""
    from ..definitions import output_gain, output_level
    resources = m.definition['resources']
    gain = output_gain(resources)
    symbol = part['symbols'].get(f'{m.prefix}_voice_layout')
    require(symbol is not None, f'{m.id}: its audio part has no voice layout')
    zeroed, shared_align = struct.unpack_from('<2I', part['linked'], symbol['value'] - part['address'])
    return (resources['voiceBytes'], resources['voiceAlignment'], zeroed, resources['voiceCapacity'],
            resources['sharedBytes'], shared_align, output_level(gain) if gain else 0)


def _licence_name(text):
    """Short licence identifier from a LICENSE file's text, or its first printable line."""
    head = '\n'.join(text.splitlines()[:10])
    lower = head.lower()
    if 'mit license' in lower or 'permission is hereby granted, free of charge' in text.lower():
        return 'MIT'
    if 'apache license' in lower and '2.0' in lower:
        return 'Apache-2.0'
    if 'bsd 3-clause' in lower:
        return 'BSD-3-Clause'
    if 'bsd 2-clause' in lower:
        return 'BSD-2-Clause'
    if 'isc license' in lower:
        return 'ISC'
    if 'gnu general public license' in lower:
        return 'GPL-3.0' if 'version 3' in lower else 'GPL-2.0' if 'version 2' in lower else 'GPL'
    if 'mozilla public license' in lower and '2.0' in lower:
        return 'MPL-2.0'
    if 'the unlicense' in lower:
        return 'Unlicense'
    if 'zero-clause bsd' in lower or '0bsd' in lower:
        return '0BSD'
    for line in text.splitlines():
        clean = line.strip()
        if clean:
            return clean[:80]
    return ''


def machine_licence(m):
    """Short licence label from a machine's folder or enclosing repository root, or ''."""
    root = getattr(m, 'root', None)
    if root is None:
        return ''
    cur = Path(root).resolve()
    while True:
        for name in ('LICENSE', 'LICENCE', 'LICENSE.txt', 'LICENSE.md'):
            path = cur / name
            if path.is_file():
                return _licence_name(path.read_text(encoding='utf-8', errors='replace'))
        if (cur / '.git').exists() or cur == cur.parent or cur == ROOT.resolve():
            return ''
        cur = cur.parent


def package_metadata(m, metadata=None):
    """The manifest's fields for people, from the machine unless `metadata` (its catalog entry's) says."""
    meta = metadata or {}
    sdk = getattr(m, 'sdk', None)
    description = meta['description'] if 'description' in meta and meta['description'] is not None else (getattr(m, 'description', '') or '')
    return dict(version=str(meta.get('version') or getattr(m, 'version', '') or '0.0.0'),
                sdk='.'.join(map(str, sdk)) if isinstance(sdk, tuple) else str(sdk or ''),
                source=str(meta.get('source') or ''),
                licence=str(meta.get('licence') if 'licence' in meta and meta['licence'] is not None else machine_licence(m)),
                description=str(description), **({'how_to': m.how_to} if getattr(m, 'how_to', '') else {}))


def start_facts(m):
    """The manifest's field for the start (start_marks), or none."""
    marks = start_marks(m)
    return {} if marks is None else {'start_marks': marks}


def pack_machine(m, part, gui=None, l2=None, voice=None, memory=None, metadata=None):
    """A machine's package from its linked audio part and, when given, its GUI part and its
    on-chip-loader blob (L2PL, encode_l2pl) (CONT added by the package). `voice`: the voice
    record, else the linked part's (voice_record)."""
    strike = 'synthVelocity' in getattr(m, 'experimental', ())
    required = needs(part)
    if strike:
        required.append('synth.velocity')
    sections = [(b'DESC', encode_desc(m.definition, strike=strike, artwork=artwork(m) if gui else None,
                                      voice=voice or voice_record(m, part))),
                # The GUI part's own blocks first (a display drawing on the voice unit links its voice
                # array and shared state), in its link's order, which its fix-ups index; then the display state.
                (b'REQS', encode_reqs(part['requests'], gui=[*gui['requests'], *gui_requests(m)] if gui else ())),
                *([(b'GUIP', encode_part(gui))] if gui else []),
                (b'AUDP', encode_part(part)), *([(b'L2PL', l2)] if l2 else [])]
    head = manifest(m.id, m.native_name, needs=required, own_page=bool(gui), memory=memory,
                    **package_metadata(m, metadata), **start_facts(m))
    return pack(stated(head, sections), sections, flags=HAS_GUI_PART if gui else 0)


def pack_mach(m, part, l2=None, memory=None, metadata=None):
    """The package of a whole machine from its linked part (link_body) and, when
    given, its on-chip-loader blob (CONT added by the package). A machine without an init preset states
    its catalog defaults in the manifest; an extension, which has no values, its title where that is too long for a name."""
    from ..adapters import catalog_defaults
    from ..roles import preset_kind
    from .eligible import player_room, unseen_services
    if m.kind == 'extension':
        own_page = m.master_processor is not None or m.sample_studio
        uses = unseen_services(m)
        more = {**({} if m.title == m.native_name else {'title': m.title}), **({'uses': uses} if uses else {})}
    else:
        own_page = m.display != 'stock'
        room, uses = player_room(m), unseen_services(m)
        more = {**start_facts(m), **({} if preset_kind(m) else {'default_params': catalog_defaults(m.definition)}),
                **({'player': room} if room else {}), **({'uses': uses} if uses else {})}
    required = needs(part)
    if m.kind == 'extension' and 'mix_recorder' in getattr(m, 'claims', ()):
        required.append('recorder.stereo')
    if m.kind == 'player' and m.definition['resources'].get('heldRootUpdates'):
        # Older bases do not clear these keys when rebuilding a track.
        required.append('player.heldRoots')
    head = manifest(m.id, m.native_name, m.kind, needs=required, own_page=own_page, memory=memory,
                    **package_metadata(m, metadata), **more)
    sections = [(b'MACH', encode_part(part)), *([(b'L2PL', l2)] if l2 else [])]
    return pack(stated(head, sections), sections)


def without_gui(data, id=None, name=None):
    """The package without its GUI part (head flag cleared), optionally under another id and
    display name: what a runtime that does not read GUIP sees; a test package for the
    generic page."""
    fields = unpack(data)
    sections = [s for s in fields.pop('sections') if s[0] != b'GUIP']
    fields['manifest'] = dict(fields['manifest'], id=id or fields['manifest']['id'], name=name or fields['manifest']['name'])
    return pack(sections=sections, **dict(fields, flags=fields['flags'] & ~HAS_GUI_PART))


def link_body(directory, tools, execute, m, objects, address, room, exports, symbols_elf, *,
              gui_objects=(), gui_room=0, numbers=None, l2=None, metadata=None):
    """Link, package and independently place a whole machine (number symbols supplied)
    or a synth in parts. Return the file, the linked audio image and the compile summary."""
    directory = Path(directory)
    whole = numbers is not None
    entries = [f'{m.prefix}_record'] if whole else [f'{m.prefix}_{e}' for e in ENTRIES]
    part = link_part(directory, tools, execute, f'{m.id}.loadable', [directory / o for o in objects],
                     symbols_elf, address, room, entries, numbers)
    require(not whole or not (part['requests'] or gui_objects), f'{m.id}: whole machines have no separate blocks')
    gui = link_part(directory, tools, execute, f'{m.id}.gui', [directory / o for o in gui_objects],
                    symbols_elf, address, gui_room, gui_entries(m)) if gui_objects else None
    blob, l2_report = l2(f'{m.id}.loadable.{address:x}', address) if l2 else (None, None)
    l2_bytes = None
    if blob is not None:
        try:
            l2_bytes = encode_l2pl(blob, address, len(part['image']), exports=exports)
        except ValueError as error:
            l2_report = dict(reason=str(error))
    voice = None if whole else voice_record(m, part)

    def package(memory=None):
        if whole:
            return pack_mach(m, part, l2_bytes, memory=memory, metadata=metadata)
        return pack_machine(m, part, gui, l2_bytes, voice=voice, memory=memory, metadata=metadata)

    data = package()
    end = address + room + len(data) + 2 * LINE
    placed = (place_machine(data, address, end, exports, m.id, SYNTHETIC_NUMBERS) if whole else
              place(data, address, end, exports, m.id))
    require(placed['at'] == address and placed['image'] == part['linked'] and
            [b[0] for b in placed['blocks']] == part['block_starts'], f'{m.id}: placing the file does not reproduce the link')
    summary = dict(image_bytes=len(part['image']), bss_bytes=part['bss'], align=part['align'],
                   imports=[EXPORT_NAMES[i] for i in part['imports']], file_bytes=len(data),
                   fixups=len(part['fixups']), used_bytes=placed['end'] - address)
    if not whole:
        summary.update(requests=[dict(purpose=p, bytes=n, align=a) for p, n, a in part['requests']],
                       pool_bytes=pool_bytes(voice))
    if l2_report:
        summary['l2'] = l2_report
    if gui:
        f = checked(data, address, address + 0x1000000, m.id)
        blocks = [(p, n, a) for role, p, n, a in f['requests'] if role == ROLE_GUI]
        shown = place_part(f['sections'][b'GUIP'], address, address + 0x1000000, exports, blocks, len(GUI_ENTRIES))
        require(shown['at'] == address and shown['image'] == gui['linked'],
                f'{m.id}: placing the GUI part does not reproduce its link')
        drawn = place_gui(data, address, address + 0x1000000, exports, m.id)
        require(drawn['display'] == 'part', f'{m.id}: the GUI role would not draw its GUI part '
                f'({DISPLAY_REASONS.get(drawn["why"])})')
        summary['gui'] = dict(image_bytes=len(gui['image']), bss_bytes=gui['bss'], align=gui['align'],
                              imports=[EXPORT_NAMES[i] for i in gui['imports']], fixups=len(gui['fixups']),
                              state_bytes=gui_requests(m)[0][1], renderer_bytes=drawn['renderer'][1],
                              used_bytes=drawn['gui_bytes'], desc_bytes=len(f['desc']))
    # The manifest states the memory it takes on each processor (the file's own bytes as the load overhead), and a
    # player's big room the GUI processor's loader takes for its slot.
    memory = memory_of(summary)
    from ..extensions import room_bytes
    from .eligible import player_room, room_block_bytes
    if whole and (room := player_room(m)) and room_block_bytes(room['project_bytes']):
        gui = memory['gui']
        memory['gui'] = {**gui, 'working': gui['working'] + room_block_bytes(room['project_bytes'])}
    if m.kind == 'extension' and (taken := room_bytes(m.capabilities)):  # and an extension's (LoadFile.hpp turnLfosOn)
        gui = memory['gui']
        memory['gui'] = {**gui, 'working': gui['working'] + taken}
    data = package(memory)
    summary['file_bytes'] = len(data)
    (directory / f'{m.id}{EXTENSION}').write_bytes(data)
    return data, part['linked'], summary
