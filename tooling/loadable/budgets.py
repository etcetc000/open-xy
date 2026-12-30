"""Open-XY loadable / budgets: the memory a mod takes on each processor, and what a start's budgets hold."""
import re
import struct

from .container import decode_cont, section_bytes
from .descriptors import VOICE, desc_record, display_of, renderer_bytes
from .eligible import loaded
from .xymod import HEADER, KINDS, PART, REQUEST, ROLE_AUDIO, ROLE_GUI

# The base's own bytes per loaded synth (LoadedVoices.hpp Machine: its method table and voice
# pool), which the runtime checks (LoadFile.hpp), so the memory figures are exact.
MACHINE_BYTES = 3960


def pool_bytes(voice):
    """The heap block the audio role takes for a synth's pool, voices and shared state, from its
    voice record (LoadedVoices.hpp blockBytes)."""
    voice_bytes, voice_align, _zeroed, capacity, shared, shared_align, _level = voice
    up = lambda value, align: -(-value // align) * align
    voices = min(capacity, 27) + 1
    shared_at = up(up(MACHINE_BYTES, voice_align) + voices * up(voice_bytes, voice_align), shared_align)
    return shared_at + (shared or 4) + max(voice_align, shared_align, 4) - 1


# The audio heap the mods loaded at one time may take in all (LoadSlots.hpp kHeapBudget), each its
# audio part's code, data and working memory (counted_bytes, the manifest's memory.audio);
# one that would pass it is not loaded then (28, 'heap budget').
# Tested on the device with tools/loadable_stress.py (stock takes more for aux tracks and master effects on demand).
HEAP_BUDGET = 5_767_168  # 5.5 MiB; 7.6 MB passed the stress routine
HEAP_BUDGET_REASON = 28
# The GUI processor's heap has its own budget (LoadSlots.hpp kGuiBudget), counted the same way: each loaded
# mod's page (counted_gui_bytes, the manifest's memory.gui). Stock fills that heap itself, so this is what is left of it
# under the stress routine, less a buffer (docs/loadable.md).
# The loader keeps a mod's artwork only while its page shows (LoadGui.hpp showPage), so the budgets count none:
# there is room for one at a time. A page over it would show the generic one, so it isn't packaged.
ARTWORK_ROOM = 640 << 10
GUI_BUDGET = 5_767_168 - ARTWORK_ROOM  # 5.5 MiB in all: leaves headroom for 8-track sample-heavy multisampler/drum projects (~12.3 MiB stock GUI peak of 18 MiB)
# With full memory each processor's budget is this instead (kFullBudget): samples, the OS and loaded synths share
# one heap there. The largest module a build accepts leaves that heap 128 MiB, less the OS's 21 MiB guarantee and
# the 63 MiB stock itself has for samples: 44 MiB. This is well inside that, so no base gives samples less room than
# stock does (tests/test_loadable.py), and about twice what the whole catalog takes on the fuller processor.
FULL_BUDGET = 16 << 20
# What stock keeps on that heap of a page's artwork once parsed, from the SVG's text (artwork_bytes): a fixed
# part, and so much an element, an attribute and a path command. Measured on the device for the 72 pages
# the catalog then held: at or above every one, 18% above in all.
ARTWORK, ARTWORK_ELEMENT, ARTWORK_ATTRIBUTE, ARTWORK_COMMAND = 4096, 256, 16, 32


def machine_gui_bytes(m):
    """Estimated GUI heap bytes stock keeps for a built-in machine's parsed display SVG."""
    if loaded(m):
        return 0
    explicit = getattr(m, 'gui_page_bytes', None)
    if explicit is not None:
        return int(explicit)
    if getattr(m, 'display', 'stock') == 'stock' or not getattr(m, 'root', None):
        return 0
    from .. import native, screen
    svg = screen.compose(
        native.page_artwork(m),
        full_canvas=bool(m.definition['resources'].get('display', {}).get('fullCanvas')),
        kit=m.kind == 'drum')
    return artwork_bytes(svg)


def extension_gui_bytes(e):
    """Estimated GUI heap bytes stock keeps for an extension's display SVG(s)."""
    explicit = getattr(e, 'gui_page_bytes', None)
    if explicit is not None:
        return int(explicit)
    from .. import extensions
    total = 0
    if getattr(e, 'master_processor', None) is not None:
        total += artwork_bytes(extensions.validate_master_artwork(e.root / e.master_processor['artwork']))
    if getattr(e, 'sample_studio', False):
        total += artwork_bytes((e.root / extensions.SAMPLE_STUDIO_ARTWORK).read_bytes())
    return total


def built_in_gui_bytes(machines):
    """Estimated GUI heap bytes stock keeps for all compiled-in machines' and extensions' SVGs."""
    from .. import native
    return (sum(machine_gui_bytes(m) for m in machines) +
            sum(extension_gui_bytes(e) for e in native.extensions_of(machines)))


def counted_bytes(data):
    """The audio heap a package counts against the start's budget (LoadFile.hpp placeFile,
    on both roles): its audio part's image and bss, its audio requests and its voice pool
    block, as the audio role takes them; the manifest's memory.audio code + data + working.
    A machine's part (MACH) counts its image and bss on each role."""
    sections = section_bytes(data)
    if b'MACH' in sections:
        return sum(PART.unpack_from(sections[b'MACH'])[:2])
    image, bss = PART.unpack_from(sections[b'AUDP'])[:2]
    requests, stride = struct.unpack_from('<2I', sections[b'REQS'])
    audio = sum(REQUEST.unpack_from(sections[b'REQS'], 8 + k * stride)[3] for k in range(requests)
                if REQUEST.unpack_from(sections[b'REQS'], 8 + k * stride)[0] == ROLE_AUDIO)
    return image + bss + audio + pool_bytes(desc_record(sections[b'DESC'], 2, VOICE))


def artwork_bytes(svg):
    """What stock keeps on the GUI processor's heap of a page's artwork (LoadFile.hpp svgBytes), from
    the SVG's bytes."""
    elements, attributes, commands, path = 0, 0, 0, None
    for token in re.finditer(rb'="|"|<(?=[A-Za-z])', svg):  # the runtime's scan, a byte at a time
        at = token.start()
        if path is not None:  # inside a `d` attribute, up to the next quote
            if token.group() != b'<':
                commands += len(re.findall(rb'[MmLlHhVvCcSsQqTtAaZz]', svg[path:token.end() - 1]))
                path = None
        elif token.group() == b'<':
            elements += 1
        elif token.group() == b'="':
            attributes += 1
            if at >= 2 and svg[at - 1:at] == b'd' and svg[at - 2:at - 1] in (b' ', b'\t', b'\r', b'\n'):
                path = token.end()
    if path is not None:
        commands += len(re.findall(rb'[MmLlHhVvCcSsQqTtAaZz]', svg[path:]))
    return ARTWORK + ARTWORK_ELEMENT * elements + ARTWORK_ATTRIBUTE * attributes + ARTWORK_COMMAND * commands


def counted_gui_bytes(data):
    """The GUI heap a package counts against the start's GUI budget (LoadFile.hpp placeFile, on both
    roles): its descriptor, its GUI part's image, bss and requests, its renderer and frame; the
    manifest's memory.gui code + data + working + page. An extension's artwork counts too: stock keeps it, and a
    player's big room (LoadRooms.hpp) and Four LFOs' (LoadFile.hpp turnLfosOn): the loader takes it for the slot."""
    sections = section_bytes(data)
    if b'MACH' in sections:
        kept = [body for path, body in sorted(decode_cont(sections[b'CONT']).items()) if path.startswith('display/')] \
            if b'CONT' in sections and HEADER.unpack_from(data)[-1] == KINDS['extension'].code else []
        room = 0
        if HEADER.unpack_from(data)[-1] == KINDS['player'].code:
            from .container import unpack
            from .eligible import room_block_bytes
            player = unpack(data)['manifest'].get('player')
            room = room_block_bytes(player['project_bytes']) if isinstance(player, dict) else 0
        elif HEADER.unpack_from(data)[-1] == KINDS['extension'].code:
            from ..extensions import room_bytes
            from .container import unpack
            room = room_bytes(unpack(data)['manifest'].get('uses', ()))
        return sum(PART.unpack_from(sections[b'MACH'])[:2]) + sum(map(artwork_bytes, kept[:1])) + room
    counted = len(sections[b'DESC'])
    if len(sections.get(b'GUIP', b'')) >= 8:
        counted += sum(PART.unpack_from(sections[b'GUIP'])[:2])
    requests, stride = struct.unpack_from('<2I', sections[b'REQS'])
    counted += sum(REQUEST.unpack_from(sections[b'REQS'], 8 + k * stride)[3] for k in range(requests)
                   if REQUEST.unpack_from(sections[b'REQS'], 8 + k * stride)[0] == ROLE_GUI)
    display, _why = display_of(sections[b'DESC'])
    if display is not None:
        counted += renderer_bytes(display) + display['frame_bytes']
    return counted


def budget_plan(packages, budget=HEAP_BUDGET, gui_budget=None):
    """The start's budgets over `packages` [(id, counted bytes, counted GUI bytes)] in slot order (bytewise
    by ID, as contract.plan): (loaded ids, ids left off for a budget, audio bytes counted, GUI bytes
    counted). `gui_budget` None counts no GUI budget (and the GUI bytes may be left out)."""
    used, gui_used, loaded, over = 0, 0, [], []
    for id, counted, *gui in sorted(packages, key=lambda p: p[0].encode()):
        gui = gui[0] if gui else 0
        if over or counted > budget - used or (gui_budget is not None and gui > gui_budget - gui_used):
            over.append(id)
            continue
        used += counted
        gui_used += gui
        loaded.append(id)
    return loaded, over, used, gui_used


def memory_of(summary):
    """The manifest's memory (the most the mod uses on each processor; a manager shows it,
    the loader allocates exactly what the parts ask): from link_body's summary."""
    audio = dict(code=summary['image_bytes'], data=summary['bss_bytes'] + sum(r['bytes'] for r in summary.get('requests', ())),
                 working=summary.get('pool_bytes', 0), load_overhead=summary['file_bytes'] + 16 * 2048)
    if 'requests' not in summary:  # Both processors place the same whole machine.
        return dict(audio=audio, gui=audio)
    out = dict(audio=audio)
    if 'gui' in summary:
        g = summary['gui']
        out['gui'] = dict(code=g['image_bytes'], data=g['bss_bytes'] + g['state_bytes'], working=g['renderer_bytes'],
                          load_overhead=summary['file_bytes'] + 16 * 2048)
    return out
