"""Loadable synths, package format 4 (docs/loadable-standard.md, docs/loadable.md).

A build that names synths with `--loadable <id>` leaves them out of the base: each
machine's voice adapter, sources and native routines are linked apart, against the
finished module's symbols, into the audio part of a self-describing machine file (xymod)
`<id>.xymod`, and its display unit into the file's GUI part. The base has no per-machine
code or data for them on either role: at its synth init the audio role reads
`settings.json` and `state.json`, loads each enabled file into a slot and registers the
engine with the held numbers. The GUI role prepares the same slots, registers each from
the file's descriptor and draws its page through the GUI part (loadable.cpp.in).

A part is linked twice, DELTA apart, keeping the link's relocations (`ld -q`). Every
relocation the image holds becomes a fix-up relative to its base: the part itself, a
request block (the voice array and shared state, in sections of their own), or an
import (an SDK routine the runtime's export table binds, sdk/abi/exports.json). Every
byte that differs between the links must be one of them. `place` is the reference
loader; the device's (`load_file` in loadable.cpp.in) follows it check for check.
"""
import json
import math
from pathlib import Path
import re
import struct
import zlib

from . import l2_loader
from .adapters import expand, stock_labels
from .formats import elf32, elf_sections, require, sha

ROOT = Path(__file__).resolve().parents[1]
TEMPLATE = 'loadable/loadable.cpp.in'
EXPORTS = json.loads((ROOT / 'sdk/abi/exports.json').read_text(encoding='utf-8'))
ABI_MAJOR, ABI_MINOR = EXPORTS['abi']
EXPORT_NAMES = tuple(EXPORTS['exports'])
# The base symbol each export binds: its own name, or the runtime's definition of it.
EXPORT_SYMBOLS = tuple(EXPORTS['defined_by'].get(name, name) for name in EXPORT_NAMES)


def export_symbols(services):
    """The base symbol each export binds in a build linking `services`: kit_absent (answers 0)
    for one whose service the base does not link."""
    return tuple('kit_absent' if EXPORTS['services'].get(name, '') not in ('', *services) else symbol
                 for name, symbol in zip(EXPORT_NAMES, EXPORT_SYMBOLS))


# Deterministic synthetic export addresses and link address for standalone `.xymod`
# packaging without a base `module.elf`: every symbol in EXPORT_SYMBOLS gets a unique
# address within CALL reach of SYNTHETIC_LINK_ADDRESS (and + DELTA).
SYNTHETIC_EXPORT_BASE = 0x8d000100
SYNTHETIC_EXPORT_STRIDE = 0x10
SYNTHETIC_LINK_ADDRESS = 0x8d100000
INDEX_SCHEMA = 'open-xy.catalog-packages'


def synthetic_exports():
    """Distinct, reachable synthetic addresses for every symbol in EXPORT_NAMES."""
    return [SYNTHETIC_EXPORT_BASE + SYNTHETIC_EXPORT_STRIDE * k for k in range(len(EXPORT_NAMES))]


def write_exports_object(directory, tools, execute, exports=None):
    """Assemble a symbols-only object defining every EXPORT_SYMBOLS entry at distinct
    addresses, for standalone part links without a base module.elf."""
    directory = Path(directory)
    exports = list(synthetic_exports() if exports is None else exports)
    require(len(exports) == len(EXPORT_SYMBOLS) and len(set(exports)) == len(exports),
            'Every export needs its own address')
    source = directory / 'exports.s'
    source.write_text(''.join(f'.globl {symbol}\n.set {symbol}, {addr:#x}\n'
                              for symbol, addr in zip(EXPORT_SYMBOLS, exports)), encoding='utf-8', newline='\n')
    obj = directory / 'exports.o'
    execute([tools['as'], '-mcpu=bf707', '-o', obj, source])
    return obj, exports
MAGIC, STANDARD = b'XYMD', 4
DEVICE, KIND = 'op-xy', 'synth'
OS = '1.2.1'  # the one stock OS a file built here is for
IMPORT = 'open-xy'  # the one service table a part imports: the runtime interface (exports.json), "major.minor"
# The package's head (format 4), 32 bytes: magic, format version,
# head bytes, file bytes, CRC-32 (the whole file, this field read as 0), section count, flags,
# the manifest's offset and bytes, a reserved zero word. The first 16 bytes keep their meaning
# in every format version.
HEADER = struct.Struct('<4sHHIIHHIII')
SECTION = struct.Struct('<4sIII')  # tag offset bytes version-and-flags
# A section's version and flags word: bits 0-7 minor, 8-15 major, 16 required, 17 read by the
# audio processor, 18 by the GUI processor. A reader refuses a required section it does not
# know, or knows only at a lower major; it skips an optional one.
CRITICAL = 1 << 16
FOR_AUDIO, FOR_GUI = 1 << 17, 1 << 18
# Each tag this format version defines: (major, minor, required, processors).
# GUIP is optional: a runtime that does not read it shows the generic page instead. So is
# L2PL: without it (or without the on-chip loader) the part runs from the heap.
KNOWN = {b'DESC': (1, 5, True, FOR_AUDIO | FOR_GUI), b'REQS': (1, 0, True, FOR_AUDIO | FOR_GUI),
         b'AUDP': (1, 0, True, FOR_AUDIO), b'GUIP': (1, 0, False, FOR_GUI), b'CONT': (1, 0, False, 0),
         b'SRCD': (1, 0, False, 0), b'SUMS': (1, 0, False, FOR_GUI), b'L2PL': (1, 1, False, FOR_AUDIO)}
# The runtime's side: the tags it reads and the majors it knows.
READS = {b'DESC': 1, b'REQS': 1, b'AUDP': 1, b'GUIP': 1, b'SUMS': 1, b'L2PL': 1, b'CONT': 1}
STANDARDS = (4, 4)  # the format versions this runtime loads, oldest to newest
FILE_LIMIT, MANIFEST_LIMIT, ALIGN = 4 << 20, 16384, 16
MANIFEST_SCHEMA = 'open-xy.module'
# Capabilities a file may list in manifest `needs`: what every runtime provides, and a base service a
# machine's part needs, which a base offers when it links it (generate's `services`). The
# reference loader (place, checked) stands for a base offering every one.
# content.*: the base serves what the file's CONT carries (its page's artwork, its presets and aux presets, its
# engine chooser entry from presets/<id>/default.json), so a manager installs nothing below content/; a file
# carrying them needs them (with_content), and an older base refuses it instead of missing them.
CAPABILITIES = ('memory.voices', 'memory.shared', 'content.artwork', 'content.presets', 'content.catalog')
SERVICE = 'service.'  # then a base service's name (native.active_services), such as service.control


def offered(need, services=None):
    """Whether a base linking `services` (None: the reference loader, every one) offers a need."""
    return need in CAPABILITIES or need.startswith(SERVICE) and (services is None or need[len(SERVICE):] in services)
# Records carry their size (in the section or the part header) so later minors can append fields.
PART = struct.Struct('<8I')  # image bss align entry-table(=header bytes) entry-count import-count fixup-count fixup-bytes
FIXUP = struct.Struct('<IBBHI')  # offset kind base index addend
REQUEST = struct.Struct('<BBHIII')  # role purpose 0 bytes alignment 0
DESC_HEAD = struct.Struct('<8I')  # record-flag peak flags hide-pages parameters head-bytes parameter-bytes choices
# DESC 1.2 appends two head words: the display record's offset in DESC and its bytes (0, 0: none).
DESC_TAIL = struct.Struct('<2I')
# DESC 1.3 appends four more: the track control record's offset and bytes, then the Shift
# row record's (0, 0: none); DESC 1.4 two more, the voice record's; DESC 1.5 two more, the
# captions'.
DESC_MORE = struct.Struct('<8I')
# The voice record (DESC 1.4, LoadedVoices.hpp Shape): what the base's voice pool holds for
# the synth's engine: the voice's bytes, alignment and zeroed prefix, the voice capacity, the
# shared state's bytes and alignment, and (DESC 1.5) the Q31 level stock gives each voice
# after its render (outputGainDb, definitions.output_level), 0 for stock's own.
VOICE = struct.Struct('<7I')
# The captions (DESC 1.5): a row per saved slot (the eight parameters, then the eight Shift
# entries), then the 32-bit values some rows use. A row: its style, decimal places, flags
# (1: always show the sign), 0, count and first (choices of DESC's pool, or values after the
# rows), and the unit's text.
CAPTION = struct.Struct('<4B2H8s')
CAPTIONS = 16
# The styles, as the SDK formats a built-in synth's (SynthControls.hpp LegacyStyle for a
# schema 1 definition, opxy::parameters::Caption for schema 2). STOCK leaves the caption to
# stock's own text.
STOCK, CHOICE, DIVISION, RATIO, AMOUNT, NUMBER, VALUE, VALUE_WITH_UNIT = range(8)
ALWAYS_SIGN = 1
SCHEMA_2_STYLES = dict(custom=STOCK, enumLabel=CHOICE, division=DIVISION, stock00to99=NUMBER, value=VALUE,
                       valueWithUnit=VALUE_WITH_UNIT)
# The base's own bytes per loaded synth (LoadedVoices.hpp Machine: its method table and voice
# pool), which the runtime checks (loadable.cpp.in), so the memory figures are exact.
MACHINE_BYTES = 3960


def pool_bytes(voice):
    """The heap block the audio role takes for a synth's pool, voices and shared state, from its
    voice record (LoadedVoices.hpp blockBytes)."""
    voice_bytes, voice_align, _zeroed, capacity, shared, shared_align, _level = voice
    up = lambda value, align: -(-value // align) * align
    voices = min(capacity, 27) + 1
    shared_at = up(up(MACHINE_BYTES, voice_align) + voices * up(voice_bytes, voice_align), shared_align)
    return shared_at + (shared or 4) + max(voice_align, shared_align, 4) - 1
# Track control (DESC 1.3): saved bytes, the aux tracks it may take over (a bit per track
# index), flags (CONTROL_FLAGS), the eight controls' defaults on an aux track (Q15 << 16);
# then (DESC 1.4) the control state's bytes and alignment, which the base holds a copy of per
# track (one for a unique machine) in the GUI request CONTROL_STATE.
CONTROL = struct.Struct('<3I8i2I')
CONTROL_UNIQUE, CONTROL_SHARED_LFO, CONTROL_INPUT_NOTES = 1, 2, 4
# A synth's Shift row (DESC 1.3, SynthControls.hpp SynthShift): count, each control's
# choices and default field, then eight 16-byte titles.
SHIFT = struct.Struct('<B8B8B3x128s')
# The display record (DESC 1.2): what the GUI role's run-time renderer needs to draw a GUI
# part's frames on the machine's own artwork: record bytes, the display budget (paths,
# points, nodes, texts, palette), flags, the frame's bytes (draw::Frame, from the budget),
# the artwork ID stem (IDs <stem>_node_<i>, <stem>_text_<i>, <stem>_palette_<i>) and the
# artwork's file name in content/display/, each NUL-terminated.
DISPLAY = struct.Struct('<8I32s32s')
DISPLAY_LIMITS = dict(paths=(0, 4), points=(0, 64), nodes=(1, 512), texts=(0, 32), palette=(1, 16))  # the SDK's
PERCENT_SENDS = 1  # display flag: pad[2..3] as percent + 1 (SDK 1.15)
AFFINE, COUNTED, QUADRATIC, FULL_CANVAS = 2, 4, 8, 16
DISPLAY_FLAGS = {'affine': AFFINE, 'countedPaths': COUNTED, 'quadratic': QUADRATIC, 'fullCanvas': FULL_CANVAS}
ARTWORK_ID = re.compile(r'[a-z][a-z0-9_]{0,30}')
LABEL = 16
# DESC 1.1: per parameter its label, then the GUI role's control data (the synth control and
# LFO rows a built-in machine's record gives): the slot an encoder press moves to, the
# enum's step count, the LFO strip position and flags. The pool of choices (16-byte labels)
# follows the records. Head flags: 1 stereo, 2 release callback, 4 press, 8 paged.
PARAMETER = struct.Struct('<16sBBBB')  # label next steps lfo flags
CONTINUOUS, ABSENT = 1, 2  # parameter flags
REQUIRED = (b'DESC', b'REQS', b'AUDP')
MAX_SECTIONS, MAX_REQUESTS, ROLE_REQUESTS = 32, 8, 4  # requests in all, and a role's
WORD, LOW, HIGH, CALL = 1, 2, 3, 4  # fix-up kinds
BASE_PART, BASE_IMPORT, BASE_REQUEST = 0, 1, 2
ROLE_AUDIO, ROLE_GUI = 1, 2
VOICES, SHARED, DISPLAY_STATE, CONTROL_STATE = 1, 2, 3, 4  # request purposes
HAS_GUI_PART = 1  # header flag
REQUEST_SECTIONS = (('.oxl_voices', VOICES), ('.oxl_shared', SHARED))
# The audio part's entry table: its callback table (LoadedVoices.hpp Audio:
# initialize, start, destroy, render, release); the base holds the voice pool, method table
# and storage.
ENTRIES = ('audio',)
# The GUI part's display callbacks (adapters.generate_loaded_display): reset(state) and
# render(state, input, frame). The base clears the frame's path keys on a reset and checks
# each frame before applying it.
GUI_ENTRIES = ('display_reset', 'display_render')
# Then, for a synth with track control, its callbacks on the state the base passes
# (adapters.generate_loaded_control): reset and control, and save and load when it keeps
# data with projects.
CONTROL_ENTRIES = ('control_reset', 'control', 'control_save', 'control_load')
# Why the GUI role drew a loaded machine's generic page instead of its GUI part (the log's
# `display=generic reason=`); 13-17 are the part's placement refusals (REASONS).
DISPLAY_REASONS = {0: 'ok', 1: 'no-part', 2: 'no-display', 3: 'budget', 4: 'no-state', 5: 'no-artwork', 13: 'bad-part',
                   14: 'bad-fixup', 15: 'reach', 16: 'needs-export', 17: 'no-room', 18: 'failed'}
EXTENSION = '.xymod'
GENERIC_ASSET = 'xymod.svg'  # the generic page's artwork's name (generic_page), served from the base, never installed
# The most mods one start plans (loadable.cpp.in kSlots): one entry point of each kind per
# slot in the base, every slot's state on the heap. 144 is above the 143 page numbers an
# empty base leaves free, so page and engine numbers, and the heap budget, are what limit a
# start, never this.
SLOTS = 144
# The audio heap a start's mods may take in all (loadable.cpp.in kHeapBudget), each its
# audio part's code, data and working memory (counted_bytes, the manifest's memory.audio),
# in slot order; the first one past it and every one after stay off (28, 'heap budget').
# Tested on the device with tools/loadable_stress.py (stock takes more for aux tracks and master effects on demand).
HEAP_BUDGET = 5_767_168  # 5.5 MiB: all 73 catalog synths (5,458,356) fit; 7.6 MB passed the stress routine
HEAP_BUDGET_REASON = 28
# The GUI processor's heap has its own budget (loadable.cpp.in kGuiBudget), counted the same way and at the
# same time: each mod's page (counted_gui_bytes, the manifest's memory.gui) in slot order; a mod past either
# budget, and every one after it, stays off. Stock fills that heap itself, so this is what is left of it
# under the stress routine, less a buffer (docs/loadable.md).
GUI_BUDGET = 5_767_168  # 5.5 MiB: leaves headroom for 8-track sample-heavy multisampler/drum projects (~12.3 MiB stock GUI peak of 18 MiB)
# With full memory each processor's budget is this instead (kFullBudget): samples, the OS and loaded synths share
# one heap there. The largest module a build accepts leaves that heap 128 MiB, less the OS's 21 MiB guarantee and
# the 63 MiB stock itself has for samples: 44 MiB. This is well inside that, so no base gives samples less room than
# stock does (tests/test_loadable.py), and about twice what the whole catalog takes on the fuller processor.
FULL_BUDGET = 16 << 20
# What stock keeps on that heap of a page's artwork once parsed, from the SVG's text (artwork_bytes): a fixed
# part, and so much an element, an attribute and a path command. Measured on the device for the 72 pages
# the catalog then held: at or above every one, 18% above in all. A file without artwork shows the generic page.
ARTWORK, ARTWORK_ELEMENT, ARTWORK_ATTRIBUTE, ARTWORK_COMMAND, GENERIC_ARTWORK = 4096, 256, 16, 32, 9216
ID = re.compile(r'[a-z][a-z0-9_]{0,14}')
LINE = 32  # cache line: every part starts on one
VENEER_BYTES = 10  # P2.H = target; P2.L = target; JUMP (P2): a call out of a part's reach (loadable.cpp.in fix)
SLACK = 64  # per object: section alignment the link may add
MAX_FIXUPS = 16384
MAX_ALIGN = 4096
DELTA = 0x12340  # the second link's distance: changes both halves of every address
DEFAULT_ROOT = '/yaffs2'  # the contract's files go in <root>/open-xy (tooling/contract.py)
FOLDER = 'open-xy'
R_LOW, R_HIGH, R_CALL, R_JUMP, R_WORD = 6, 7, 10, 13, 18
# Why a file was refused (the device logs the number; docs/loadable.md).
REASONS = {1: 'no file', 2: 'bad header', 3: 'bad length', 4: 'CRC mismatch', 5: 'standard version',
           6: 'interface major differs', 7: 'interface minor differs', 8: 'other device', 9: 'other stock OS', 10: 'kind not supported',
           11: 'ID mismatch', 12: 'bad sections', 13: 'bad part', 14: 'bad fix-up', 15: 'call out of range',
           16: 'bad import', 17: 'no room', 18: 'number refused', 19: 'no free slot', 20: 'unknown critical section',
           21: 'missing capability', 22: 'turned off', 23: 'processors disagree', 24: 'skipped after a crash',
           25: 'no modules this start', 26: 'no number', 27: 'missing import', 28: 'heap budget'}
# The status files' name for each reason (logs/status-*.json "why"; 21 and 27 add ":<name>").
WHY = {1: 'not-installed', 2: 'damaged', 3: 'damaged', 4: 'damaged', 5: 'needs-newer-open-xy',
       6: 'interface-major-differs', 7: 'interface-minor-differs', 8: 'other-device', 9: 'other-os',
       10: 'not-a-synth', 11: 'wrong-file-name', 12: 'damaged', 13: 'damaged', 14: 'damaged', 15: 'damaged',
       16: 'damaged', 17: 'no-room', 18: 'number-taken', 19: 'no-free-slot', 20: 'needs-newer-open-xy',
       21: 'missing-capability', 22: 'not-enabled', 23: 'processors-disagree', 24: 'crashed', 25: 'no-modules',
       26: 'no-number', 27: 'missing-import', 28: 'heap-budget'}


# What a machine's page says when it did not load (the standard's required behaviour):
# "<id>: <message>", from the GUI role's own reason or the audio role's telemetry word.
MESSAGES = {1: 'not installed', 2: 'damaged file', 3: 'damaged file', 4: 'damaged file', 5: 'for another Open-XY',
            6: 'for another Open-XY', 7: 'needs a newer Open-XY', 8: 'not for the OP-XY', 9: 'for another OS',
            10: 'not a synth', 11: 'wrong file name', 12: 'damaged file', 13: 'damaged file', 14: 'damaged file',
            15: 'damaged file', 16: 'damaged file', 17: 'does not fit in memory', 18: 'engine number taken',
            19: 'too many machines', 20: 'needs a newer Open-XY', 21: 'needs a newer Open-XY', 22: 'turned off',
            23: 'processors disagree', 24: 'skipped after a crash', 25: 'modules off this start',
            26: 'has no number', 27: 'needs a newer Open-XY', 28: 'over the memory budget'}


def failure_message(id, reason):
    return f'{id}: {MESSAGES.get(reason, "did not load")}'


# The generic page (xymod.svg, embedded in the base: loadable.cpp.in kGenericPage), shared by every loaded machine without a
# GUI part: the SDK's four-control header, then the machine's name, its status line (a
# failure message, else empty) and one row per parameter, "<label> <value>", in two columns.
PAGE_TEXTS = ('xymod_name', 'xymod_status', *(f'xymod_row_{i}' for i in range(8)))


def page_layout():
    """(id, x, y, size) per text of the generic page."""
    rows = [(f'xymod_row_{i}', 10 + 240 * (i // 4), 120 + 26 * (i % 4), 16) for i in range(8)]
    return [('xymod_name', 10, 58, 30), ('xymod_status', 10, 88, 18), *rows]


def generic_page():
    from .screen import TEMPLATE as HEADER
    body = ''.join(f'  <text id="{id}" transform="matrix(1 0 0 1 {x} {y})" fill="#CBCBCB" '
                   f'font-family="UniversNextPro-Light" font-size="{size}px">-</text>\n' for id, x, y, size in page_layout())
    text = HEADER.read_text(encoding='utf-8')
    require(text.rstrip().endswith('</svg>'), 'Screen template')
    return (text.rstrip()[:-len('</svg>')] + body + '</svg>\n').encode('utf-8')


class Refused(ValueError):
    def __init__(self, reason):
        super().__init__(f'{reason}: {REASONS[reason]}')
        self.reason = reason


def loaded(m):
    """Its place in --loadable (from 1) for a machine linked apart, else False; None, or a
    machine record without the field, is never loadable."""
    return getattr(m, 'loadable', False)


def is_body(m, step):
    """A loadable machine's objects that make its audio part instead of the base."""
    return loaded(m) and (step == 'voice' or step.startswith(('source:', 'native:', 'module:')))


def is_gui_part(m, step):
    """A loadable machine's object that makes its GUI part: its display unit."""
    return loaded(m) and step in ('display', 'control')


def draws_part(m):
    """Whether a loadable machine's page is its own GUI part: a display the runtime's renderer
    draws. A machine with an unsupported authored display is refused by check_machines."""
    display = m.definition['resources'].get('display')
    return bool(display) and not unsupported_display(display)


def unsupported_display(display):
    from .definitions import EXTENDED_KEYS, extended_display
    if not extended_display(display):
        return ()
    unsupported = set(EXTENDED_KEYS) - DISPLAY_FLAGS.keys() - {'commands'}
    keys = tuple(sorted(key for key in unsupported if display.get(key)))
    return keys or (() if display.get('affine') else ('non-affine extended paths',))


def in_file(m, step):
    """A loadable machine's objects that go into its file, either part, never the base."""
    return is_body(m, step) or is_gui_part(m, step)


def disqualified(m):
    """Why a machine cannot be loadable, or None. Shared state is a request block; a
    service the base calls into per machine (track control, a Shift row, hidden pages, a
    track stage, its own audio on screen, the device identity, the boot ROM's floating
    point) is not yet, nor are voices in the stock heap (tooling/voice_heap.py), which a load
    could not give back."""
    from . import audio_telemetry, rom_float, track_stage, voice_heap
    from .definitions import device_identity
    if m.kind != 'synth':
        return 'not a synth'
    definition = m.definition
    if definition.get('hidePages'):
        return 'hidden pages (a page service)'
    if track_stage.track_stage(m) is not None:
        return 'a track stage (resources.trackStage)'
    if audio_telemetry.users([m]):
        return 'its own audio on screen (the audio transport service)'
    if device_identity(definition):
        return 'the device identity (deviceIdentity)'
    if definition['resources'].get('deviceSeed'):
        return 'a device seed (deviceSeed, read from the device identity)'
    if rom_float.declares(definition):
        return "the boot ROM's floating point (romFloat)"
    if 'voiceBytes' in definition['resources'] and voice_heap.on_heap(m):
        return 'voices in the stock heap (a pool above the static limit)'
    return None


def check_imports(m, bodies, part='audio'):
    """A part may import only the export table's routines. It reaches stock through the base alone, so no file holds a
    stock address, and one file serves every base of its interface version."""
    from .runtime import symbols
    defined, wanted = set(), set()
    for data in bodies:
        own, imports = symbols(data)
        defined |= own
        wanted |= imports
    outside = sorted(wanted - defined - set(EXPORT_NAMES))
    require(not outside, f'{m.id}: its {part} part imports {", ".join(outside)}, outside the export table')


def check_machine(m):
    """Check one loadable machine's eligibility and authored display support."""
    reason = disqualified(m)
    require(reason is None, f'{m.id}: cannot be loadable: {reason}')
    display = m.definition['resources'].get('display')
    unsupported = unsupported_display(display) if display else ()
    require(not unsupported, f'{m.id}: loadable display does not support {", ".join(unsupported)}')


def check_machines(machines, *, limit=SLOTS):
    chosen = [m for m in machines if loaded(m)]
    if limit is not None:
        require(len(chosen) <= limit, f'At most {limit} loadable machines')
    for m in chosen:
        check_machine(m)


def gui_objects(compiled, units, m):
    """A loadable machine's GUI part, in link order: its display unit, then each of its own
    source objects that defines something the part imports, until none does. Built in,
    the display shares one image with the engine on each role: weave's display runs the
    engine to draw it, butterfly's reads its tables (in its voice unit, which holds its
    sources). The GUI role gets its own copy, as each role has of a built-in machine.
    `compiled`: each unit's object bytes by name, before inline definitions are folded, so an
    inline function the display has itself never brings the voice unit in."""
    from .runtime import symbols
    mine = [(name, step) for name, owner, step in units if owner is m]
    chosen = [name for name, step in mine if is_gui_part(m, step)]
    pool = [name for name, step in mine if is_body(m, step)]
    if not chosen:
        return []
    table = {name: symbols(compiled[name]) for name in chosen + pool}
    defined = set().union(*(table[name][0] for name in chosen))
    wanted = set().union(*(table[name][1] for name in chosen))
    while True:
        more = [name for name in pool if name not in chosen and table[name][0] & (wanted - defined)]
        if not more:
            return [name for name, _step in mine if name in chosen + more]
        for name in more:
            chosen.append(name)
            defined |= table[name][0]
            wanted |= table[name][1]


def room(objects, object_memory):
    """A part's room (bytes, whole cache lines): what its objects' bytes place in memory, request
    blocks included, with slack for section alignment."""
    size = sum(sum(object_memory(data)) + SLACK for data in objects)
    return -(-size // LINE) * LINE


def folder_of(root):
    require(root.startswith(('/yaffs2', '/fat32')) and '"' not in root and '\\' not in root and
            not root.endswith('/') and len(root) <= 80, 'The loadable root must be an absolute /yaffs2 or /fat32 path '
            'of at most 80 characters, without a trailing /')
    return f'{root}/{FOLDER}'


RECORDS_OBJECT = 'sdk/loadable_records.o'
# Byte sizes of one searched-table row across all four tables on 32-bit Blackfin
# (SynthControls 56 + LfoMachine 20 + ControlMachine 80 + CompanionMachine 16), plus the
# trailing empty CompanionMachine row (loadable.cpp.in tables_start static_assert).
LOADER_ROW_BYTES = 172
COMPANION_ROW_BYTES = 16


def records_space_bytes(built):
    """(rows, bytes) of the searched tables' rows `built` built-in machines hold, with the
    trailing companion row: the runtime adds a row per slot in its slot block (slots_take)."""
    rows = built + 1
    return rows, rows * LOADER_ROW_BYTES + COMPANION_ROW_BYTES


def offered_capabilities(services):
    """Capability strings this base offers in manifest checks and status files."""
    return [*CAPABILITIES, *(SERVICE + s for s in sorted(services))]


def bitmask_words(numbers):
    """Eight 32-bit little-endian words covering numbers 0..255."""
    return [sum(1 << (n % 32) for n in numbers if n // 32 == w) for w in range(8)]


def base_numbers(machines, *, rules=None, fixed=None, reserved=None):
    """(engine pool, page pool, engines never given, pages never given) for a base: the
    builder's pools (contract.pools), every number the base's built-in machines hold, the
    fixed machines' and the site's reserved ones. The loader gives a new mod numbers from
    these, as the builder would (contract.assign)."""
    from . import contract
    from .machines import FIXED_NUMBERS, occupied, site_reserved
    from .pipeline import config
    rules = config()['identities'] if rules is None else rules
    fixed = FIXED_NUMBERS if fixed is None else fixed
    reserved = site_reserved() if reserved is None else reserved
    engine_pool, page_pool, engines, pages = contract.pools(rules)
    identities = [*fixed.values(), *(r['numbers'] for r in reserved),
                  *(m.identity for m in machines if not loaded(m) and getattr(m, 'identity', None))]
    for identity in identities:
        for slot, n in occupied(rules, identity):
            (pages if slot == 'page' else engines if slot == 'engine' else set()).add(n)
    return engine_pool, page_pool, engines, pages


def machine_gui_bytes(m):
    """Estimated GUI heap bytes stock keeps for a built-in machine's parsed display SVG."""
    if loaded(m):
        return 0
    explicit = getattr(m, 'gui_page_bytes', None)
    if explicit is not None:
        return int(explicit)
    if getattr(m, 'display', 'stock') == 'stock' or not getattr(m, 'root', None):
        return 0
    from . import native, screen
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
    from . import extensions
    total = 0
    if getattr(e, 'master_processor', None) is not None:
        total += artwork_bytes(extensions.validate_master_artwork(e.root / e.master_processor['artwork']))
    if getattr(e, 'sample_studio', False):
        total += artwork_bytes((e.root / extensions.SAMPLE_STUDIO_ARTWORK).read_bytes())
    return total


def built_in_gui_bytes(machines):
    """Estimated GUI heap bytes stock keeps for all compiled-in machines' and extensions' SVGs."""
    from . import native
    return (sum(machine_gui_bytes(m) for m in machines) +
            sum(extension_gui_bytes(e) for e in native.extensions_of(machines)))


def records_assembly(machines, *, services=(), l2=False, rules=None, fixed=None, reserved=None):
    """loadable_records.s: the base-specific loader records (L2 flag, occupied engine/page
    bitmasks, the built-in machines' searched-table rows and their bytes, built-in GUI SVG
    heap bytes, export bindings, and offered capability strings). builder/core.mjs
    loaderRecordsObject writes the exact same ELF32 object."""
    require(type(l2) is bool, 'l2 must be a boolean')
    built = sum(1 for m in machines if not loaded(m))
    rows, space = records_space_bytes(built)
    built_gui = built_in_gui_bytes(machines)
    _ep, _pp, taken_engines, taken_pages = base_numbers(machines, rules=rules, fixed=fixed, reserved=reserved)
    exports = export_symbols(services)
    offers = offered_capabilities(services)
    for cap in offers:
        require(cap.isascii() and '"' not in cap and '\\' not in cap and '\n' not in cap,
                f'Invalid capability name: {cap!r}')
    lines = [
        '/* Generated: base-specific loader records (tooling/loadable.py records_assembly). */',
        '.section .rodata',
        '.p2align 2',
        '.global sdk_loader_l2',
        'sdk_loader_l2:',
        f'    .long {1 if l2 else 0}',
        '.global sdk_loader_taken_engines',
        'sdk_loader_taken_engines:',
        *(f'    .long {word:#010x}' for word in bitmask_words(taken_engines)),
        '.global sdk_loader_taken_pages',
        'sdk_loader_taken_pages:',
        *(f'    .long {word:#010x}' for word in bitmask_words(taken_pages)),
        '.global sdk_loader_table_rows',
        'sdk_loader_table_rows:',
        f'    .long {rows}',
        '.global sdk_loader_table_space_bytes',
        'sdk_loader_table_space_bytes:',
        f'    .long {space}',
        '.global sdk_loader_capability_count',
        'sdk_loader_capability_count:',
        f'    .long {len(offers)}',
        '.global sdk_loader_built_in_gui_bytes',
        'sdk_loader_built_in_gui_bytes:',
        f'    .long {built_gui}',
        '.global sdk_loader_exports',
        'sdk_loader_exports:',
        *(f'    .long {symbol}' for symbol in exports),
        '.global sdk_loader_capabilities',
        'sdk_loader_capabilities:',
        *(f'    .long .Lcap_{i}' for i in range(len(offers))),
    ]
    for i, cap in enumerate(offers):
        lines.append(f'.Lcap_{i}:')
        lines.append(f'    .asciz "{cap}"')
    lines.append('')
    return '\n'.join(lines)


def generate(directory, machines=(), root=DEFAULT_ROOT, preload=False, disagree=None, l2=False, services=(),
             heap_budget=None):
    """loadable.cpp: the shared startup loader runtime (index, slots, loader, generic page and
    searched-table migration). Base-specific values (L2 flag, occupied engine/page bitmasks,
    export bindings, offered capabilities, and searched-table row budget/space) are linked
    separately via sdk/loadable_records.o (records_assembly), so this object is invariant across
    built-in machine and extension selections. `preload` (--loadable-preload) has the GUI role
    place every enabled machine's audio part as well, for the benchmark. `disagree`
    (--loadable-disagree, development) is a machine ID the GUI role reports with a wrong CRC.
    `heap_budget` (--loadable-heap-budget, development: a stress test past it) replaces HEAP_BUDGET,
    GUI_BUDGET and FULL_BUDGET."""
    require(type(preload) is bool and type(l2) is bool, 'Preload and l2 must be booleans')
    require(heap_budget is None or type(heap_budget) is int and 0 <= heap_budget < 1 << 32,
            'The heap budget must be a byte count')
    audio, gui, full = (HEAP_BUDGET, GUI_BUDGET, FULL_BUDGET) if heap_budget is None else (heap_budget,) * 3
    require(disagree is None or isinstance(disagree, str) and ID.fullmatch(disagree), 'Invalid machine ID to disagree on')
    folder = folder_of(root)
    engine_pool, page_pool, _taken_engines, _taken_pages = base_numbers(())
    words = lambda numbers: ', '.join(str(n) for n in numbers)
    values = dict(FOLDER=folder, ABI_MAJOR=ABI_MAJOR, ABI_MINOR=ABI_MINOR, EXPORT_COUNT=len(EXPORT_NAMES),
                  MACHINE_BYTES=MACHINE_BYTES, ENGINE_POOL=words(engine_pool), PAGE_POOL=words(page_pool),
                  OS=OS, IMPORT=IMPORT, SLOTS=SLOTS, HEAP_BUDGET=f'{audio}u',
                  GUI_BUDGET=f'{gui}u', FULL_BUDGET=f'{full}u',
                  SLOT_REFS=', '.join(f'&f<{k}>' for k in range(SLOTS)), SLOT_ROWS=', '.join(['OXL_ROW'] * SLOTS),
                  PRELOAD='true' if preload else 'false', DISAGREE=disagree or '',
                  ASSET=GENERIC_ASSET, GENERIC_PAGE=', '.join(map(str, generic_page())),
                  MESSAGES=', '.join('"' + MESSAGES.get(r, 'did not load') + '"' for r in range(32)),
                  WHY=', '.join('"' + WHY.get(r, 'refused') + '"' for r in range(32)),
                  DISPLAY_REASONS=', '.join('"' + DISPLAY_REASONS.get(r, str(r)) + '"' for r in range(32)))
    return expand(TEMPLATE, values, Path(directory) / 'loadable.cpp')


SCRIPT = '''/* One loadable part, linked at {address:#x} (tooling/loadable.py). */
OUTPUT_ARCH(bfin)
MEMORY {{ PLACE (rwx) : ORIGIN = {address:#x}, LENGTH = {room:#x} }}
SECTIONS {{
  .text : {{ *(.text .text.*) }} > PLACE
  .rodata : ALIGN(4) {{ *(.rodata .rodata.* .data.rel.ro .data.rel.ro.*) }} > PLACE
  .data : ALIGN(4) {{ *(.data .data.* .sdata .sdata.*) }} > PLACE
  __loadable_image_end = .;
  .bss (NOLOAD) : ALIGN(4) {{ *(.bss .bss.[!~]* .sbss .sbss.* COMMON) }} > PLACE
  __loadable_end = .;
  .oxl_voices (NOLOAD) : ALIGN(4) {{ *(.bss.~oxl_voices) }} > PLACE
  .oxl_shared (NOLOAD) : ALIGN(4) {{ *(.bss.~oxl_shared) }} > PLACE
  .init_array : {{ *(.init_array .init_array.* .ctors .ctors.*) }}
  .fini_array : {{ *(.fini_array .fini_array.* .dtors .dtors.*) }}
  /DISCARD/ : {{ *(.comment .note* .eh_frame .eh_frame_hdr .gcc_except_table) }}
  ASSERT(SIZEOF(.init_array) == 0, "Static constructors are not run by the loader")
  ASSERT(SIZEOF(.fini_array) == 0, "Static destructors are not supported")
}}
'''
IMAGE_SECTIONS = ('.text', '.rodata', '.data')


def link_at(directory, tools, execute, name, objects, symbols_elf, address, room, keep_relocations=False):
    """Link the body objects at `address`; the ELF's path."""
    directory = Path(directory)
    stem = f'{name}.{address:x}'
    script = directory / f'{stem}.ld'
    script.write_text(SCRIPT.format(address=address, room=room), encoding='utf-8')
    elf = directory / f'{stem}{".q" if keep_relocations else ""}.elf'
    execute([tools['ld'], *(['-q'] if keep_relocations else []), '-T', script, f'-Map={elf}.map',
             '--just-symbols', symbols_elf, '-o', elf,
             # An export the runtime defines itself under another name (sdk/abi/exports.json defined_by).
             *(f'--defsym={name}={symbol}' for name, symbol in zip(EXPORT_NAMES, EXPORT_SYMBOLS) if name != symbol),
             *(Path(o) for o in objects)])
    return elf


def image_of(elf, address):
    """(image bytes, bss bytes, alignment, symbols) of a body linked at `address`."""
    data = Path(elf).read_bytes()
    sections, symbols = elf32(data)
    end, stop = symbols['__loadable_image_end']['value'], symbols['__loadable_end']['value']
    require(address <= end <= stop, 'Loadable image bounds out of order')
    image = bytearray(end - address)
    for section in IMAGE_SECTIONS:
        s = sections.get(section)
        if s and s['size']:
            require(address <= s['address'] and s['address'] + s['size'] <= end, 'Loadable section outside its image')
            image[s['address'] - address:s['address'] - address + s['size']] = s['data']
    align = max([h[8] for _at, h in elf_sections(data) if h[2] & 2 and h[5]] + [4])
    return bytes(image), stop - end, align, symbols


def relocations(elf):
    """(address, kind, value) of each relocation `ld -q` kept against the image's sections."""
    data = Path(elf).read_bytes()
    headers = [h for _at, h in elf_sections(data)]
    names = data[headers[struct.unpack_from('<H', data, 50)[0]][4]:]
    result = []
    for h in headers:
        if h[1] != 4 or not h[5]:
            continue
        target = headers[h[7]]
        name = names[target[0]:names.index(b'\0', target[0])].decode('ascii')
        if name not in IMAGE_SECTIONS:
            continue
        symtab = headers[h[6]]
        require(h[9] == 12 and h[5] % 12 == 0 and symtab[1] == 2, 'Invalid loadable relocation table')
        for pos in range(h[4], h[4] + h[5], 12):
            offset, info, addend = struct.unpack_from('<IIi', data, pos)
            value, = struct.unpack_from('<I', data, symtab[4] + (info >> 8) * 16 + 4)
            result.append((offset, info & 255, (value + addend) & 0xffffffff))
    return result


def call_target(image, offset, at):
    """Where the 32-bit CALL or JUMP.L at image[offset] (placed at `at`) goes, or None."""
    first, low = struct.unpack_from('<HH', image, offset)
    if first & 0xff00 not in (0xe200, 0xe300):
        return None
    field = (first & 0xff) << 16 | low
    field -= 1 << 24 if field & 1 << 23 else 0
    return (at + offset + 2 * field) & 0xffffffff


def encode_call(image, offset, at, target):
    """Rewrite the CALL/JUMP.L at image[offset] (placed at `at`) for `target`; False when it
    is not one or `target` is beyond its reach (signed 24-bit half-words: -16 MiB to
    +16 MiB - 2)."""
    first = struct.unpack_from('<H', image, offset)[0]
    distance = (target - (at + offset)) & 0xffffffff
    distance -= 1 << 32 if distance & 1 << 31 else 0
    if first & 0xff00 not in (0xe200, 0xe300) or distance & 1 or not -(1 << 24) <= distance < 1 << 24:
        return False
    field = (distance >> 1) & 0xffffff
    struct.pack_into('<HH', image, offset, first & 0xff00 | field >> 16, field & 0xffff)
    return True


def section_headers(elf):
    """{name: section header tuple} of an ELF file."""
    data = Path(elf).read_bytes()
    headers = [h for _at, h in elf_sections(data)]
    names = data[headers[struct.unpack_from('<H', data, 50)[0]][4]:]
    return {names[h[0]:names.index(b'\0', h[0])].decode('ascii'): h for h in headers}


def request_blocks(elf):
    """[(purpose, start, bytes, alignment)] of the request sections a part links, in order."""
    headers = section_headers(elf)
    return [(purpose, headers[name][3], headers[name][5], max(4, headers[name][8]))
            for name, purpose in REQUEST_SECTIONS if name in headers and headers[name][5]]


def link_part(directory, tools, execute, name, objects, symbols_elf, address, room, exports, entries):
    """The audio part: its image with every fix-up site cleared, its fix-ups (offset, kind,
    base, index, addend), imports (ordinals), request blocks (purpose, bytes, alignment) and
    entry offsets; with the image and blocks as linked at `address`. `exports`: the base's
    address of each export, by ordinal."""
    first = link_at(directory, tools, execute, name, objects, symbols_elf, address, room, keep_relocations=True)
    linked_elf = link_at(directory, tools, execute, name, objects, symbols_elf, address, room)
    moved_elf = link_at(directory, tools, execute, name, objects, symbols_elf, address + DELTA, room)
    linked, bss, align, symbols = image_of(linked_elf, address)
    moved, bss2, align2, _ = image_of(moved_elf, address + DELTA)
    blocks, blocks2 = request_blocks(linked_elf), request_blocks(moved_elf)
    require(len(moved) == len(linked) and bss2 == bss and align2 == align and
            [(p, s + DELTA, n, a) for p, s, n, a in blocks] == blocks2, f'{name}: layout depends on the address')
    by_address = {value: ordinal for ordinal, value in enumerate(exports)}
    stop = address + len(linked) + bss
    image, covered, fixups, imports = bytearray(linked), set(), [], []
    for site, kind, value in relocations(first):
        call = kind in (R_CALL, R_JUMP)
        offset = site - address - (2 if call else 0)  # a call's relocation names its second half-word
        width = 2 if kind in (R_LOW, R_HIGH) else 4
        if not 0 <= offset <= len(image) - width:
            continue
        changed = linked[offset:offset + width] != moved[offset:offset + width]
        if kind not in (R_WORD, R_LOW, R_HIGH, R_CALL, R_JUMP):
            require(not changed, f'{name}: relocation kind {kind} at {offset:#x} depends on the address')
            continue
        if call and address <= value < address + len(linked):
            continue  # a branch within the part
        block = next((k for k, (_p, start, size, _a) in enumerate(blocks) if start <= value <= start + size), None)
        if address <= value <= stop:
            base, index, addend = BASE_PART, 0, value - address
        elif block is not None:
            base, index, addend = BASE_REQUEST, block, value - blocks[block][1]
        elif value in by_address:
            if by_address[value] not in imports:
                imports.append(by_address[value])
            base, index, addend = BASE_IMPORT, imports.index(by_address[value]), 0
        else:
            raise ValueError(f'{name}: the address {value:#x} at {offset:#x} is outside the part, its requests '
                             'and the export table')
        require(not covered & set(range(offset, offset + width)), f'{name}: overlapping fix-ups at {offset:#x}')
        covered.update(range(offset, offset + width))
        if kind == R_WORD:
            require(struct.unpack_from('<I', linked, offset)[0] == value, f'{name}: unexpected address word at {offset:#x}')
            struct.pack_into('<I', image, offset, 0)
            fixups.append((offset, WORD, base, index, addend))
        elif kind in (R_LOW, R_HIGH):
            half = struct.unpack_from('<H', linked, offset)[0]
            require(half == (value & 0xffff if kind == R_LOW else value >> 16) and offset % 2 == 0,
                    f'{name}: unexpected address half at {offset:#x}')
            struct.pack_into('<H', image, offset, 0)
            fixups.append((offset, LOW if kind == R_LOW else HIGH, base, index, addend))
        else:
            require(call_target(linked, offset, address) == value and offset % 2 == 0, f'{name}: unexpected call at {offset:#x}')
            struct.pack_into('<HH', image, offset, struct.unpack_from('<H', linked, offset)[0] & 0xff00, 0)
            fixups.append((offset, CALL, base, index, addend))
    stray = [i for i in range(len(image)) if linked[i] != moved[i] and i not in covered]
    require(not stray, f'{name}: {len(stray)} bytes depend on the address without a fix-up (first {stray[:1]})')
    require(len(fixups) <= MAX_FIXUPS, f'{name}: too many fix-ups')
    offsets = [symbols[e]['value'] - address for e in entries]
    require(all(0 <= o < len(linked) and o % 2 == 0 for o in offsets), f'{name}: an entry outside its image')
    return dict(image=bytes(image), linked=linked, address=address, bss=bss, align=max(align, LINE), symbols=symbols,
                fixups=fixups,
                imports=imports, requests=[(p, n, a) for p, _s, n, a in blocks], block_starts=[s for _p, s, _n, _a in blocks],
                entries=offsets)


def pad4(data):
    return data + bytes(-len(data) % 4)


def encode_desc(definition, record_flag=0, artwork=None, voice=None):
    """DESC: the record's flag, the output peak, flags (1 stereo, 2 release callback, 4 press,
    8 paged), the hidden-pages mask, where its records are, then a PARAMETER record per
    parameter, the pool of enum choices, (with `artwork`, (ID stem, file name, flags), and a
    display in the definition) the display record, the track control and Shift row records,
    the voice record and the captions. The values are those a built-in machine's record gives
    the synth control and LFO tables (adapters.synth_control_row and lfo_row)."""
    from .adapters import control_cycles, enum_steps
    from .definitions import control_positions, hidden_pages, paged
    resources, parameters = definition['resources'], definition['parameters']
    flags = (1 if resources.get('stereoOutput') else 0) | (2 if resources.get('releaseCallback') else 0) | \
        (4 if definition.get('press') else 0) | (8 if paged(definition) else 0)
    mask = hidden_pages(definition)
    following = control_cycles(definition) or list(range(8))
    lfo = [(i if position is None else position) % 4 for i, position in enumerate(control_positions(definition))]
    records = b''
    for i, p in enumerate(parameters):
        flag = ABSENT if p.get('absent') else CONTINUOUS if p['mapping']['kind'] != 'enum' else 0
        records += PARAMETER.pack(p['label'].lower().encode('utf-8')[:LABEL - 1], following[i], enum_steps(p), lfo[i], flag)
    captions, pool = encode_captions(definition)
    head = DESC_HEAD.size + DESC_TAIL.size + DESC_MORE.size
    body = records + b''.join(pool)
    display = encode_display(resources['display'], *artwork) if artwork and resources.get('display') else b''
    control, shift = encode_control(definition), encode_shift(definition)
    voice = VOICE.pack(*voice) if voice else b''
    voice_at = head + len(body) + len(display) + len(control) + len(shift)
    at = head + len(body) + len(display)
    return DESC_HEAD.pack(record_flag, resources.get('outputPeakQ31', 0) & 0xffffffff, flags, mask, len(parameters),
                          head, PARAMETER.size, len(pool)) + \
        DESC_TAIL.pack(head + len(body) if display else 0, len(display)) + \
        DESC_MORE.pack(at if control else 0, len(control), at + len(control) if shift else 0, len(shift),
                       voice_at if voice else 0, len(voice), voice_at + len(voice), len(captions)) + \
        body + display + control + shift + voice + captions


def encode_captions(definition):
    """(the captions, the pool of choice labels they index) of a synth's saved slots: what
    adapters.captions gives a built-in one's formatter, as data the base formats from."""
    from .definitions import synth_shift
    from .parameters import SUFFIX
    slots = list(definition['parameters'])
    slots += [None] * (8 - len(slots)) + list(synth_shift(definition) or [])
    slots += [None] * (CAPTIONS - len(slots))
    rows, values, pool = b'', [], []
    for p in slots:
        style, count, first, places, sign, suffix = STOCK, 0, 0, 0, 0, ''
        if p and not p.get('absent'):
            mapping = p['mapping']
            if definition.get('schema') == 2:
                style = SCHEMA_2_STYLES[p['caption']]
                if style in (VALUE, VALUE_WITH_UNIT):
                    count, first, places = len(p['samples']), len(values), p['precision']
                    sign, suffix = p['sign'] == 'always', SUFFIX[p['unit']] if style == VALUE_WITH_UNIT else ''
                    values += p['samples']
            elif mapping['kind'] == 'enum':
                style = CHOICE
            elif p.get('display') == 'division':
                style = DIVISION
            elif p.get('display') == 'ratio' and mapping['kind'] == 'anchors' and \
                    0 <= mapping['values'][0] < mapping['values'][-1] <= 1000:
                style, count, first = RATIO, len(mapping['values']), len(values)
                values += [math.floor(v * 10 + 0.5) for v in mapping['values']]
            else:
                style = AMOUNT
            if style == CHOICE:
                count, first = len(mapping['labels']), len(pool)
                pool += [c.encode('utf-8')[:LABEL - 1].ljust(LABEL, b'\0') for c in mapping['labels']]
        rows += CAPTION.pack(style, places, ALWAYS_SIGN if sign else 0, 0, count, first, suffix.encode('ascii'))
    require(len(pool) <= 4096, 'Too many enum choices for DESC')
    return rows + struct.pack(f'<{len(values)}i', *values), pool


def captions_valid(desc):
    """DESC 1.5's captions, as the device checks them (loadable.cpp.in captions_valid): a
    known style in every row, its choices in the pool or its values after the rows, and the
    unit's text ended."""
    rows, size = captions_at(desc)
    if not size:
        return False
    choices, values = DESC_HEAD.unpack_from(desc)[7], (size - CAPTIONS * CAPTION.size) // 4
    for i in range(CAPTIONS):
        style, places, _flags, _zero, count, first, suffix = CAPTION.unpack_from(desc, rows + CAPTION.size * i)
        room = choices if style == CHOICE else values
        if style > VALUE_WITH_UNIT or places > 9 or suffix[-1] or \
                style in (CHOICE, RATIO, VALUE, VALUE_WITH_UNIT) and \
                (count < (1 if style == CHOICE else 2) or first + count > room):
            return False
    return True


def captions_at(desc):
    """(offset, bytes) of DESC's captions, or (0, 0)."""
    if desc_record(desc, 3, struct.Struct(f'{CAPTIONS * CAPTION.size}s')) is None:
        return 0, 0
    return struct.unpack_from('<2I', desc, DESC_HEAD.size + DESC_TAIL.size + 8 * 3)


def encode_control(definition):
    """The track control record (CONTROL), or nothing (adapters.track_control_row's fields)."""
    from .adapters import catalog_defaults
    control = definition['resources'].get('trackControl')
    if not control:
        return b''
    flags = (CONTROL_UNIQUE if control.get('unique') else 0) | (CONTROL_SHARED_LFO if control.get('sharedLfo') else 0) | \
        (CONTROL_INPUT_NOTES if control.get('inputNotes') else 0)
    aux = sum(1 << (t - 1) for t in control.get('aux', ()))
    return CONTROL.pack(control.get('savedBytes', 0), aux, flags, *(d << 16 for d in catalog_defaults(definition)),
                        control['stateBytes'], control['stateAlignment'])


def encode_shift(definition):
    """The Shift row record (SHIFT), or nothing (adapters.synth_control_row's SynthShift)."""
    from .adapters import shift_row_tables
    from .definitions import synth_shift
    shift = synth_shift(definition)
    if not shift:
        return b''
    tables = shift_row_tables(definition)
    titles = b''.join(('' if p.get('absent') else p['label'].lower()).encode('utf-8')[:LABEL - 1].ljust(LABEL, b'\0')
                      for p in shift).ljust(8 * LABEL, b'\0')
    return SHIFT.pack(tables['count'], *map(int, tables['choices'].split(', ')),
                      *map(int, tables['defaults'].split(', ')), titles)


def frame_bytes(budget):
    """The bytes of draw::Frame for a display budget (adapters.drawing_layout)."""
    from .adapters import drawing_layout
    return drawing_layout(budget)['FRAME_BYTES']


def renderer_bytes(budget):
    """The GUI role's run-time renderer for one part page, beside the frame: per node its
    leaf, per text slot its leaf and applied characters, per palette entry its IDs, per
    path its validated geometry and applied key (loadable.cpp.in PartPage)."""
    visibility = (budget['nodes'] + 3) & ~3 if budget.get('affine') else 0
    return 4 * budget['nodes'] + visibility + 28 * budget['texts'] + 4 * budget['palette'] + 8 * budget['paths']


def encode_display(budget, stem, asset, flags=0):
    require(ARTWORK_ID.fullmatch(stem) and re.fullmatch(r'[A-Za-z0-9_.-]{1,27}\.svg', asset), 'Bad display artwork names')
    flags |= sum(mask for key, mask in DISPLAY_FLAGS.items() if budget.get(key))
    path_units = budget['commands'] if flags & QUADRATIC else budget['points']
    return DISPLAY.pack(DISPLAY.size, budget['paths'], path_units, budget['nodes'], budget['texts'], budget['palette'],
                        flags, frame_bytes(budget),
                        stem.encode('ascii'), asset.encode('ascii'))


def display_budget(counts, flags):
    paths, units, nodes, texts, palette = counts
    if flags & ~(PERCENT_SENDS | AFFINE | COUNTED | QUADRATIC | FULL_CANVAS):
        return None
    affine, counted, quadratic = (bool(flags & bit) for bit in (AFFINE, COUNTED, QUADRATIC))
    if (not 1 <= nodes <= 512 or paths > nodes or texts > 32 or not (0 if affine else 1) <= palette <= 16
            or (units >= 2 if paths else units != 0) != bool(paths)
            or (counted or quadratic or flags & FULL_CANVAS) and not affine or counted and quadratic):
        return None
    if affine:
        if (paths > 32 or units > 256 or (counted or quadratic) and not paths
                or quadratic and (units > 128 or paths * units * 2 > 256)
                or counted and paths * (8 + 8 * units) > 2816
                or not counted and not quadratic and paths * units > 256):
            return None
    elif paths > 4 or units > 64:
        return None
    budget = dict(paths=paths, points=0 if quadratic else units, nodes=nodes, texts=texts, palette=palette)
    budget.update({key: 1 for key, bit in DISPLAY_FLAGS.items() if flags & bit})
    if quadratic:
        budget['commands'] = units
    return budget


def display_of(desc):
    """(display record as a dict, 0), or (None, the DISPLAY_REASONS code): the checks the GUI
    role makes before it places a GUI part (loadable.cpp.in display_record)."""
    head = DESC_HEAD.unpack_from(desc)[5]
    at, size = DESC_TAIL.unpack_from(desc, DESC_HEAD.size) if head >= DESC_HEAD.size + DESC_TAIL.size else (0, 0)
    if not size:
        return None, 2
    if at % 4 or at < head or size < DISPLAY.size or at > len(desc) or size > len(desc) - at:
        return None, 2
    record, *counts, flags, frame, stem, asset = DISPLAY.unpack_from(desc, at)
    stem, asset = stem.split(b'\0', 1)[0], asset.split(b'\0', 1)[0]
    if record < DISPLAY.size or record % 4 or not stem or not asset or not ARTWORK_ID.fullmatch(stem.decode('latin-1')) or \
            len(asset) > 31:
        return None, 2
    budget = display_budget(counts, flags)
    if budget is None or frame != frame_bytes(budget):
        return None, 3
    return dict(budget, flags=flags, frame_bytes=frame, stem=stem.decode('ascii'), asset=asset.decode('latin-1')), 0


def decode_desc(data):
    """DESC as the GUI role reads it: a dict of the head and each parameter's record."""
    flag, peak, flags, mask, count, head, stride, choices = DESC_HEAD.unpack_from(data)
    require(head >= DESC_HEAD.size and stride >= PARAMETER.size and count <= 8 and
            head + stride * count + LABEL * choices <= len(data), 'Bad DESC')
    pool = [data[head + stride * count + LABEL * k:][:LABEL].rstrip(b'\0').decode('utf-8') for k in range(choices)]
    parameters = []
    for i in range(count):
        label, following, steps, lfo, pflags = PARAMETER.unpack_from(data, head + stride * i)
        require(following < 8 and lfo < 4, 'Bad DESC parameter')
        parameters.append(dict(label=label.rstrip(b'\0').decode('utf-8'), next=following, steps=steps, lfo=lfo,
                               flags=pflags))
    rows, size = captions_at(data)
    require(not size or captions_valid(data), 'Bad DESC captions')
    values = struct.unpack_from(f'<{(size - CAPTIONS * CAPTION.size) // 4}i', data, rows + CAPTIONS * CAPTION.size) if size else ()
    captions = []
    for i in range(CAPTIONS if size else 0):
        style, places, sign, _zero, n, first, suffix = CAPTION.unpack_from(data, rows + CAPTION.size * i)
        captions.append(dict(style=style, places=places, sign=sign, suffix=suffix.rstrip(b'\0').decode('ascii'),
                             choices=pool[first:first + n] if style == CHOICE else [],
                             values=list(values[first:first + n]) if style != CHOICE else []))
    return dict(record_flag=flag, peak=peak, flags=flags, hide_pages=mask, parameters=parameters,
                display=display_of(data)[0], control=desc_record(data, 0, CONTROL), shift=desc_record(data, 1, SHIFT),
                voice=desc_record(data, 2, VOICE), captions=captions)


def desc_record(data, which, record):
    """DESC's track control (0) or Shift row (1) record (1.3), voice record (2, 1.4) or
    captions (3, 1.5), unpacked, or None, with the checks the runtime makes (loadable.cpp.in desc_record)."""
    head = DESC_HEAD.unpack_from(data)[5]
    if head < DESC_HEAD.size + DESC_TAIL.size + 8 * (which + 1):
        return None
    at, size = struct.unpack_from('<2I', data, DESC_HEAD.size + DESC_TAIL.size + 8 * which)
    if not at or size < record.size or at % 4 or at < head or at > len(data) or size > len(data) - at:
        return None
    return record.unpack_from(data, at)


def encode_reqs(requests, role=ROLE_AUDIO, gui=()):
    """REQS: `requests` for `role`, then `gui`'s for the GUI role, each (purpose, bytes, alignment)."""
    rows = [(role, *r) for r in requests] + [(ROLE_GUI, *r) for r in gui]
    return struct.pack('<2I', len(rows), REQUEST.size) + b''.join(REQUEST.pack(r, p, 0, n, a, 0) for r, p, n, a in rows)


def needs(m, part):
    """The capabilities a machine's file needs (NEED): request memory, and the base services
    it uses (native.service_users: track control, aux tracks, the Shift row's drums and locks)."""
    from .native import active_services, config, service_users
    purposes = {p for p, _n, _a in part['requests']}
    memory = [name for name, purpose in (('memory.voices', VOICES), ('memory.shared', SHARED)) if purpose in purposes]
    services = active_services(config(), service_users([m]))
    return memory + [SERVICE + s for s in sorted(services)]


def gui_entries(m):
    """The GUI part's entry symbols, in table order."""
    control = track_control_of(m)
    return [f'_{m.prefix}_{e}' for e in GUI_ENTRIES] + \
        [f'{m.prefix}_{e}' for e in CONTROL_ENTRIES[:(4 if control.get('savedBytes') else 2) if control else 0]]


def track_control_of(m):
    return m.definition['resources'].get('trackControl') or {}


def encode_part(part):
    image = part['image']
    return PART.pack(len(image), part['bss'], part['align'], PART.size, len(part['entries']), len(part['imports']),
                     len(part['fixups']), FIXUP.size) + struct.pack(f'<{len(part["entries"])}I', *part['entries']) + pad4(image) + \
        struct.pack(f'<{len(part["imports"])}I', *part['imports']) + b''.join(FIXUP.pack(*f) for f in part['fixups'])


def encode_cont(files):
    """CONT: {path below content/: bytes}, which the runtime serves to stock from the file (loadable.cpp.in cont)."""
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


def manifest(id, name, version='0.0.0', sdk='', needs=(), own_page=True, memory=None, content=(), source='',
             licence='', description='', **more):
    """A package's manifest (format 4): what a manager shows and the
    loader checks (id, kind, imports, device, os, needs; name for the record)."""
    value = dict(schema=MANIFEST_SCHEMA, schema_version=1, id=id, name=name, version=version, kind=KIND, sdk=sdk,
                 imports={IMPORT: f'{ABI_MAJOR}.{ABI_MINOR}'}, device=DEVICE, os=[OS], needs=list(needs),
                 own_page=own_page, memory=memory or {}, content=list(content), source=source, licence=licence,
                 description=description)
    value.update(more)
    return value


def pack(manifest, sections, flags=0, standard=STANDARD):
    """A format-4 package: head, section table, the manifest (UTF-8 JSON), SUMS (each other
    section's CRC-32, for the GUI role, which reads only gui_prefix), then the sections, each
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
    head = HEADER.pack(MAGIC, standard, HEADER.size, 0, 0, len(sections), flags, manifest_at, len(text), 0)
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
    _magic, standard, _head, _size, _crc, count, flags, manifest_at, manifest_bytes, _zero = HEADER.unpack_from(data)
    sections = []
    for k in range(count):
        tag, offset, length, word = SECTION.unpack_from(data, HEADER.size + k * SECTION.size)
        if tag != b'SUMS':
            sections.append((tag, data[offset:offset + length], word))
    return dict(manifest=json.loads(data[manifest_at:manifest_at + manifest_bytes]), flags=flags, standard=standard,
                sections=sections)


def with_content(data, files):
    """The package with its CONT section replaced by `files` (paths below content/), listed
    in the manifest's `content`."""
    fields = unpack(data)
    sections = [s for s in fields.pop('sections') if s[0] != b'CONT'] + ([(b'CONT', encode_cont(files))] if files else [])
    needs = [n for n in fields['manifest'].get('needs', []) if not n.startswith('content.')]
    needs += [need for need, used in (('content.artwork', any(p.startswith('display/') for p in files)),
                                      ('content.presets', any(p.startswith(('presets/', 'aux_presets/')) for p in files)),
                                      ('content.catalog', any(p.startswith('presets/') and p.endswith('/default.json')
                                                              for p in files))) if used]
    fields['manifest'] = dict(fields['manifest'], needs=needs,
                              content=[{'path': p, 'bytes': len(d)} for p, d in sorted(files.items())])
    data = pack(sections=sections, **fields)
    # The load overhead the manifest states: the file's temporary copy and the manifest's values (loadable.cpp.in place).
    for _ in range(3):
        memory = {role: dict(m, load_overhead=len(data) + 16 * 2048)
                  for role, m in fields['manifest'].get('memory', {}).items()}
        # The rest of what its page counts on the GUI processor: the descriptor, further blocks and the artwork.
        if memory:
            gui = dict(memory.get('gui', dict(code=0, data=0, working=0, load_overhead=len(data) + 16 * 2048)), page=0)
            memory['gui'] = dict(gui, page=counted_gui_bytes(data) - gui['code'] - gui['data'] - gui['working'])
        fields['manifest'] = dict(fields['manifest'], memory=memory)
        data = pack(sections=sections, **fields)
    return data


def power_of_two(value, low, high):
    return low <= value <= high and not value & (value - 1)


def desc_valid(desc):
    """DESC 1.1's checks, as the device makes them (loadable.cpp.in place)."""
    _flag, _peak, _flags, _mask, count, head, stride, choices = DESC_HEAD.unpack_from(desc)
    if count > 8 or head < 32 or head % 4 or head > 256 or stride < PARAMETER.size or stride % 4 or stride > 256 or \
            choices > 4096 or head + stride * count + LABEL * choices > len(desc):
        return False
    for i in range(count):
        r = desc[head + stride * i:]
        if r[15] or r[16] > 7 or r[18] > 3:
            return False
    return all(desc[head + stride * count + LABEL * c + 15] == 0 for c in range(choices)) and \
        voice_valid(desc) and captions_valid(desc)


def voice_valid(desc):
    """DESC 1.4's voice record, as the device checks it (LoadedVoices.hpp valid): present,
    alignments powers of two up to 4 KiB, a voice of whole words with its zeroed prefix
    inside it, a capacity of 1-256, a Q31 level."""
    record = desc_record(desc, 2, VOICE)
    if record is None:
        return False
    voice, voice_align, zeroed, capacity, shared, shared_align, level = record
    return power_of_two(voice_align, 1, MAX_ALIGN) and power_of_two(shared_align, 1, MAX_ALIGN) and \
        0 < voice < 1 << 20 and voice % 4 == 0 and zeroed <= voice and 1 <= capacity <= 256 and shared < 1 << 24 and \
        level <= 0x7fffffff


GUI_READS = (b'SUMS', b'DESC', b'REQS', b'GUIP')  # what the GUI role reads of a package, with its manifest


def gui_prefix(data):
    """The bytes of a package the GUI role reads (loadable.cpp.in place): the head, the
    section table, the manifest and everything up to the end of the last GUI_READS section."""
    count, _flags, manifest_at, manifest_bytes = struct.unpack_from('<HHII', data, 16)
    end = max(HEADER.size + SECTION.size * count, manifest_at + manifest_bytes)
    for k in range(count):
        tag, offset, length, _word = SECTION.unpack_from(data, HEADER.size + k * SECTION.size)
        if tag in GUI_READS:
            end = max(end, offset + length)
    return data[:end]


def manifest_reason(text, line_id, services=None):
    """0, or why the loader refuses a package's manifest (loadable.cpp.in check_manifest):
    5 not a module manifest of a version it reads, 6/7 the interface's major/minor differs, 8
    another device, 9 not for this OS, 10 not a synth, 11 another id, 12 a field out of
    shape, 21 a need this base does not offer, 27 an import it does not offer (each with its name)."""
    try:
        from .contract import distinct, refuse
        m = json.loads(text.decode('utf-8'), object_pairs_hook=distinct, parse_constant=refuse)
    except (ValueError, UnicodeDecodeError, RecursionError):
        return 12, ''
    if not isinstance(m, dict) or m.get('schema') != MANIFEST_SCHEMA or m.get('schema_version') != 1:
        return 5, ''
    if m.get('id') != line_id:
        return 11, ''
    if m.get('kind') != KIND:
        return 10, ''
    if m.get('device') != DEVICE:
        return 8, ''
    if not isinstance(m.get('os'), list) or OS not in m['os']:
        return 9, ''
    imports = m.get('imports')
    if not isinstance(imports, dict) or not all(isinstance(v, str) for v in imports.values()):
        return 12, ''
    for name in imports:
        if name != IMPORT:
            return 27, name
    version = re.fullmatch(r'([0-9]{1,3})\.([0-9]{1,3})', imports.get(IMPORT, ''))
    if not version:
        return 27, IMPORT
    if int(version[1]) != ABI_MAJOR:
        return 6, ''
    if int(version[2]) != ABI_MINOR:
        return 7, ''
    needs = m.get('needs', [])
    if not isinstance(needs, list) or len(needs) > 16 or not all(isinstance(n, str) for n in needs):
        return 12, ''
    for n in needs:
        if not offered(n, services):
            return 21, n
    name = m.get('name')
    if not isinstance(name, str) or not 1 <= len(name) <= 15 or \
            not all(32 <= ord(c) < 127 and c not in '"\\' for c in name):
        return 12, ''
    return 0, ''


def checked(data, at, end, line_id, crc_checked=True, copy_room=True):
    """The checks both roles make on a file before placing anything (loadable.cpp.in
    place): the sections this runtime reads, by tag, the top of the room below the file's
    scratch copy at the area's top (`end`; with copy_room=False, as the audio role streams
    the file, `end` itself), the stock-OS field, the name and the requests
    [(role, purpose, bytes, alignment)]. The GUI role reads only gui_prefix, so it checks
    each section it reads against SUMS (when present) instead of the whole file's CRC
    (crc_checked=False). Raises Refused."""
    if len(data) < HEADER.size:
        raise Refused(2)
    (magic, standard, head_bytes, size, crc, count, _flags, manifest_at, manifest_bytes,
     _zero) = HEADER.unpack_from(data)
    if magic != MAGIC or head_bytes != HEADER.size:
        raise Refused(2)
    if size != len(data) or size % 4 or size > FILE_LIMIT:
        raise Refused(3)
    if copy_room and (size > end or (end - size) & ~31 < at):
        raise Refused(17)
    limit = (end - size) & ~31 if copy_room else end
    if crc_checked and zlib.crc32(data[:12] + bytes(4) + data[16:]) != crc:
        raise Refused(4)
    if not STANDARDS[0] <= standard <= STANDARDS[1]:
        raise Refused(5)
    table_end = HEADER.size + SECTION.size * count
    if count > MAX_SECTIONS or table_end > size or manifest_bytes > MANIFEST_LIMIT or manifest_at % ALIGN or \
            manifest_at < table_end or manifest_at + manifest_bytes > size:
        raise Refused(12)
    reason, need = manifest_reason(data[manifest_at:manifest_at + manifest_bytes], line_id)
    if reason:
        raise Refused(reason)
    found, spans = {}, [(manifest_at, manifest_at + manifest_bytes)]
    for k in range(count):
        tag, offset, length, word = SECTION.unpack_from(data, HEADER.size + k * SECTION.size)
        if offset % ALIGN or offset < table_end or offset > size or length > size - offset or tag in found or \
                any(offset < e and s_ < offset + length for s_, e in spans):
            raise Refused(12)
        spans.append((offset, offset + length))
        found[tag] = None
        if tag not in READS or (word >> 8 & 255) > READS[tag]:
            if word & CRITICAL:
                raise Refused(20)
            continue  # skipped: not this runtime's, or a newer major it may ignore
        found[tag] = data[offset:offset + length]
    if any(found.get(tag) is None for tag in REQUIRED):
        raise Refused(12)
    if not crc_checked and found.get(b'SUMS') is not None:  # the GUI role: each section it reads
        sums = found[b'SUMS']
        n = struct.unpack_from('<I', sums)[0] if len(sums) >= 4 else MAX_SECTIONS + 1
        if n > MAX_SECTIONS or 4 + 8 * n > len(sums):
            raise Refused(12)
        listed = dict(struct.unpack_from('<4sI', sums, 4 + 8 * k) for k in range(n))
        for tag in GUI_READS[1:]:
            if found.get(tag) is not None and listed.get(tag) != zlib.crc32(found[tag]):
                raise Refused(4)
    name = json.loads(data[manifest_at:manifest_at + manifest_bytes])['name']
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


def counted_bytes(data):
    """The audio heap a package counts against the start's budget (loadable.cpp.in place_file,
    on both roles): its audio part's image and bss, its audio requests and its voice pool
    block, as the audio role takes them; the manifest's memory.audio code + data + working."""
    _magic, _standard, _head, _size, _crc, count, _flags, _m_at, _m_bytes, _zero = HEADER.unpack_from(data)
    sections = {}
    for k in range(count):
        tag, offset, length, _word = SECTION.unpack_from(data, HEADER.size + k * SECTION.size)
        sections[tag] = data[offset:offset + length]
    image, bss = PART.unpack_from(sections[b'AUDP'])[:2]
    requests, stride = struct.unpack_from('<2I', sections[b'REQS'])
    audio = sum(REQUEST.unpack_from(sections[b'REQS'], 8 + k * stride)[3] for k in range(requests)
                if REQUEST.unpack_from(sections[b'REQS'], 8 + k * stride)[0] == ROLE_AUDIO)
    return image + bss + audio + pool_bytes(desc_record(sections[b'DESC'], 2, VOICE))


def artwork_bytes(svg):
    """What stock keeps on the GUI processor's heap of a page's artwork (loadable.cpp.in svg_bytes), from
    the SVG's bytes; None is the generic page."""
    if svg is None:
        return GENERIC_ARTWORK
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
    """The GUI heap a package counts against the start's GUI budget (loadable.cpp.in place_file, on both
    roles): its descriptor, its GUI part's image, bss and requests, its renderer and frame, and its
    artwork as stock keeps it (artwork_bytes); the manifest's memory.gui code + data + working + page."""
    _magic, _standard, _head, _size, _crc, count, _flags, _m_at, _m_bytes, _zero = HEADER.unpack_from(data)
    sections = {}
    for k in range(count):
        tag, offset, length, _word = SECTION.unpack_from(data, HEADER.size + k * SECTION.size)
        sections[tag] = data[offset:offset + length]
    cont = decode_cont(sections[b'CONT']) if b'CONT' in sections else {}
    art = next((body for path, body in sorted(cont.items()) if path.startswith('display/')), None)
    counted = len(sections[b'DESC']) + artwork_bytes(art)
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


def place(data, at, end, exports, line_id):
    """The reference loader, audio role: the file's audio part placed at the first address
    from `at` aligned as it and its blocks ask, its request blocks after it, then its veneers,
    all below `end`. Returns at, image, bss, blocks [(address, bytes, purpose)], entries
    (addresses), end (of the blocks), veneers, name, record_flag. Raises Refused."""
    f = checked(data, at, end, line_id, copy_room=False)
    blocks = [(p, n, a) for role, p, n, a in f['requests'] if role == ROLE_AUDIO]
    placed = place_part(f['sections'][b'AUDP'], at, end, exports, blocks, len(ENTRIES))
    return dict(placed, name=f['name'], record_flag=DESC_HEAD.unpack_from(f['desc'])[0])


def place_gui(data, at, end, exports, line_id):
    """The reference loader, GUI role: the descriptor copied at `at` (4-aligned); then, when
    the file has a GUI part the runtime can draw (display record, budget, display state),
    the part at the next address aligned as it asks, its GUI request blocks, and the run-time
    renderer (renderer_bytes, then the frame). Returns desc_at, display ('part' or
    'generic'), why (DISPLAY_REASONS), part (place_part's result, or None), state (its
    address), renderer (address, bytes), gui_bytes (part to renderer end) and end. Raises
    Refused when the file itself is refused (the machine's failure page). It reads only
    gui_prefix: SUMS stands in for the whole file's CRC."""
    f = checked(data, at, end, line_id, crc_checked=False)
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


def place_part(part, at, limit, exports, blocks, entries_needed):
    """A part (AUDP or GUIP) at the first address from `at` aligned as it asks, its request
    blocks [(purpose, bytes, alignment)] after it, all below `limit`; fix-ups applied.
    Returns at, image, bss, blocks [(address, bytes, purpose)], entries (addresses), end.
    Raises Refused (13-17)."""
    if len(part) < PART.size:
        raise Refused(13)
    image_bytes, bss, align, entry_table, entry_count, import_count, fixup_count, fixup_bytes = PART.unpack_from(part)
    images_at = entry_table + 4 * entry_count
    imports_at = images_at + image_bytes + (-image_bytes % 4)
    fixups_at = imports_at + 4 * import_count
    if not power_of_two(align, LINE, MAX_ALIGN) or entry_table < PART.size or entry_table % 4 or entry_table > 256 or \
            not entries_needed <= entry_count <= 8 or not image_bytes or image_bytes >= 1 << 24 or bss >= 1 << 28 or \
            fixup_count > MAX_FIXUPS or import_count > 64 or fixup_bytes < FIXUP.size or fixup_bytes % 4 or \
            fixup_bytes > 64 or fixups_at + fixup_bytes * fixup_count != len(part):
        raise Refused(13)
    entries = struct.unpack_from(f'<{entry_count}I', part, entry_table)
    if any(e >= image_bytes or e & 1 for e in entries):
        raise Refused(13)
    imports = struct.unpack_from(f'<{import_count}I', part, imports_at)
    if any(i >= len(exports) for i in imports):
        raise Refused(16)
    align = max([align] + [a for _p, _n, a in blocks])
    start = -(-at // align) * align
    cursor, placed = start + image_bytes + bss, []
    for purpose, bytes_, alignment in blocks:
        address = -(-cursor // alignment) * alignment
        placed.append((address, bytes_, purpose))
        cursor = address + bytes_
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


def artwork(m):
    """A machine's display record names: its artwork ID stem, its artwork file and flags
    (generate_screen's Machine, for a synth)."""
    return m.prefix, f'{m.native_name}.svg', PERCENT_SENDS if getattr(m, 'sdk', (1, 0)) >= (1, 15) else 0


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


def decode_l2pl(data, at, exports=None):
    """The blob record L2PL resolves to for a part placed at `at` (and against `exports` for
    export veneer halves), as the device does (loadable.cpp.in l2_prepare), in finalize's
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


def voice_record(m, part):
    """The descriptor's voice record (VOICE) for a synth's linked audio part: its declared
    voice and shared sizes, capacity and output gain, and what its voice unit computes from the compiled
    types (loaded_voice.cpp.in voice_layout): the voice's zeroed prefix and the shared
    state's alignment."""
    from .definitions import output_gain, output_level
    resources = m.definition['resources']
    gain = output_gain(resources)
    symbol = part['symbols'].get(f'{m.prefix}_voice_layout')
    require(symbol is not None, f'{m.id}: its audio part has no voice layout')
    zeroed, shared_align = struct.unpack_from('<2I', part['linked'], symbol['value'] - part['address'])
    return (resources['voiceBytes'], resources['voiceAlignment'], zeroed, resources['voiceCapacity'],
            resources['sharedBytes'], shared_align, output_level(gain) if gain else 0)


def memory_of(summary):
    """The manifest's memory (the most the mod uses on each processor; a manager shows it,
    the loader allocates exactly what the parts ask): from link_body's summary."""
    audio = dict(code=summary['image_bytes'], data=summary['bss_bytes'] + sum(r['bytes'] for r in summary['requests']),
                 working=summary['pool_bytes'], load_overhead=summary['file_bytes'] + 16 * 2048)
    out = dict(audio=audio)
    if 'gui' in summary:
        g = summary['gui']
        out['gui'] = dict(code=g['image_bytes'], data=g['bss_bytes'] + g['state_bytes'], working=g['renderer_bytes'],
                          load_overhead=summary['file_bytes'] + 16 * 2048)
    return out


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


def pack_machine(m, part, gui=None, l2=None, voice=None, memory=None, metadata=None):
    """A machine's package from its linked audio part and, when given, its GUI part and its
    on-chip-loader blob (L2PL, encode_l2pl) (CONT added by the package). `voice`: the voice
    record, else the linked part's (voice_record)."""
    sections = [(b'DESC', encode_desc(m.definition, artwork=artwork(m) if gui else None,
                                      voice=voice or voice_record(m, part))),
                # The GUI part's own blocks first (a display drawing on the voice unit links its voice
                # array and shared state), in its link's order, which its fix-ups index; then the display state.
                (b'REQS', encode_reqs(part['requests'], gui=[*gui['requests'], *gui_requests(m)] if gui else ())),
                *([(b'GUIP', encode_part(gui))] if gui else []),
                (b'AUDP', encode_part(part)), *([(b'L2PL', l2)] if l2 else [])]
    meta = metadata or {}
    sdk = getattr(m, 'sdk', None)
    description = meta['description'] if 'description' in meta and meta['description'] is not None else (getattr(m, 'description', '') or '')
    head = manifest(m.id, m.native_name,
                    version=str(meta.get('version') or getattr(m, 'version', '') or '0.0.0'),
                    sdk='.'.join(map(str, sdk)) if isinstance(sdk, tuple) else str(sdk or ''),
                    needs=needs(m, part), own_page=bool(gui), memory=memory,
                    source=str(meta.get('source') or ''),
                    licence=str(meta.get('licence') if 'licence' in meta and meta['licence'] is not None else machine_licence(m)),
                    description=str(description))
    return pack(head, sections, flags=HAS_GUI_PART if gui else 0)


def without_gui(data, id=None, name=None):
    """The package without its GUI part (head flag cleared), optionally under another id and
    display name: what a runtime that does not read GUIP sees; a test package for the
    generic page."""
    fields = unpack(data)
    sections = [s for s in fields.pop('sections') if s[0] != b'GUIP']
    fields['manifest'] = dict(fields['manifest'], id=id or fields['manifest']['id'], name=name or fields['manifest']['name'])
    return pack(sections=sections, **dict(fields, flags=fields['flags'] & ~HAS_GUI_PART))


def verify_package(data, line_id, *, exports=None, address=None):
    """Verify a format-4 `.xymod` package on the current runtime interface: `checked`,
    `place`, `place_gui`, `CONT` artwork matching `DESC`, and `L2PL` decoding if present."""
    exports = list(synthetic_exports() if exports is None else exports)
    address = SYNTHETIC_LINK_ADDRESS if address is None else address
    end = address + 0x1000000
    _magic, standard, _head, _size, crc, _count, flags, _at, _n, _zero = HEADER.unpack_from(data)
    require(standard == STANDARD, f'{line_id}: expected format {STANDARD}, got {standard}')
    checked_info = checked(data, address, end, line_id)
    unpacked = unpack(data)
    interface = f'{ABI_MAJOR}.{ABI_MINOR}'
    require(unpacked['manifest'].get('imports') == {IMPORT: interface},
            f'{line_id}: expected interface {interface}')
    placed = place(data, address, end, exports, line_id)
    drawn = place_gui(data, address, end, exports, line_id)
    sections = {tag: body for tag, body, _word in unpacked['sections']}
    if flags & HAS_GUI_PART or b'GUIP' in sections:
        require(drawn['display'] == 'part' and drawn['why'] == 0,
                f'{line_id}: GUI part did not place ({DISPLAY_REASONS.get(drawn["why"], drawn["why"])})')
    display, _why = display_of(checked_info['desc'])
    cont = decode_cont(sections[b'CONT']) if b'CONT' in sections else {}
    if display is not None:
        asset = f"display/{display['asset']}"
        require(asset in cont and len(cont[asset]) > 0,
                f'{line_id}: CONT is missing DESC artwork asset {asset}')
    # The runtime lists a preset in presets/<id>/ as the mod's without reading it (loadable.cpp.in
    # sdk_loader_preset_type), and names its engine entry from default.json: each is a JSON object whose
    # "type" is the manifest's name. Only presets/<id>/ and aux_presets/ hold presets.
    name, id = unpacked['manifest'].get('name'), unpacked['manifest'].get('id')
    for path, body in cont.items():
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


def link_body(directory, tools, execute, m, objects, address, room, exports, gui_objects=(), gui_room=0, l2=None,
              symbols_elf=None, metadata=None):
    """The machine's file, linked against `symbols_elf` (module.elf by default): its audio
    part from `objects` and, from `gui_objects`, its GUI part (the display unit); a summary;
    its audio image as linked at `address` (for the stack bound). Checks that the reference
    loader placing each part at `address` reproduces its link there, blocks included. `l2`,
    when given, makes the part's on-chip-loader blob from its link: l2(name of the part's
    link, address) gives a blob record (tooling/l2_loader.py finalize) and its report."""
    directory = Path(directory)
    symbols_path = Path(symbols_elf) if symbols_elf is not None else directory / 'module.elf'
    part = link_part(directory, tools, execute, f'{m.id}.loadable', [directory / o for o in objects],
                     symbols_path, address, room, exports, [f'{m.prefix}_{e}' for e in ENTRIES])
    gui = link_part(directory, tools, execute, f'{m.id}.gui', [directory / o for o in gui_objects],
                    symbols_path, address, gui_room, exports,
                    gui_entries(m)) if gui_objects else None
    blob, l2_report = l2(f'{m.id}.loadable.{address:x}', address) if l2 else (None, None)
    l2_bytes = None
    if blob is not None:
        try:
            l2_bytes = encode_l2pl(blob, address, len(part['image']), exports=exports)
        except ValueError as error:
            l2_report = dict(reason=str(error))
    data = pack_machine(m, part, gui, l2_bytes, metadata=metadata)
    placed = place(data, address, address + room + len(data) + 2 * LINE, exports, m.id)
    require(placed['at'] == address and placed['image'] == part['linked'] and
            [b[0] for b in placed['blocks']] == part['block_starts'], f'{m.id}: placing the file does not reproduce the link')
    summary = dict(image_bytes=len(part['image']), bss_bytes=part['bss'], align=part['align'],
                   requests=[dict(purpose=p, bytes=n, align=a) for p, n, a in part['requests']],
                   imports=[EXPORT_NAMES[i] for i in part['imports']], file_bytes=len(data),
                   fixups=len(part['fixups']), used_bytes=placed['end'] - address,
                   pool_bytes=pool_bytes(voice_record(m, part)))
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
    # The manifest states the memory it takes on each processor (the file's own bytes as the load overhead).
    data = pack_machine(m, part, gui, l2_bytes, memory=memory_of(summary), metadata=metadata)
    summary['file_bytes'] = len(data)
    (directory / f'{m.id}{EXTENSION}').write_bytes(data)
    return data, part['linked'], summary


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


if __name__ == '__main__':
    raise SystemExit(main())

