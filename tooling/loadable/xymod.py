"""Open-XY loadable / xymod: what the packer and the loader share: the format, the runtime interface, limits and reasons."""
import json
from pathlib import Path
import struct
from typing import NamedTuple

ROOT = Path(__file__).resolve().parents[2]
EXPORTS = json.loads((ROOT / 'sdk/abi/exports.json').read_text(encoding='utf-8'))
ABI_MAJOR, ABI_MINOR = EXPORTS['abi']
EXPORT_NAMES = tuple(EXPORTS['exports'])
# The base symbol each export binds: its own name, or the runtime's definition of it.
EXPORT_SYMBOLS = tuple(EXPORTS['defined_by'].get(name, name) for name in EXPORT_NAMES)
MAGIC, STANDARD = b'XYMD', 4
DEVICE = 'op-xy'


class Kind(NamedTuple):
    """A kind of mod the runtime loads: its code in the package's head (the last word; the machine
    kinds' are MachineRecord.hpp's) and the pool its number is from (tooling/contract.py)."""
    code: int
    pool: str


# A synth's file has parts of its own (DESC, REQS, AUDP, GUIP) around the base's voices and page, unless it uses what
# those can't hold (whole): then, as any other kind's, it holds the whole machine (MACH), and its code has WHOLE set.
SYNTH, WHOLE = 0, 16
KINDS = {'synth': Kind(SYNTH, 'engine'), 'drum': Kind(1, 'engine'),  # by the manifest's `kind`; any other package is
         'sample': Kind(2, 'engine'), 'effect': Kind(3, 'effect'),   # refused (10)
         'player': Kind(4, 'player'),
         'extension': Kind(5, 'extension')}  # no machine: its part's record is an ExtensionRecord, and it has no number


def interface_reason(version):
    """0 when a base of this interface loads a file built for `version` ("major.minor"): the major is the same and the
    minor is not above the base's. Else the REASONS number."""
    major, minor = map(int, version.split('.'))
    return 6 if major != ABI_MAJOR else 7 if minor > ABI_MINOR else 0


def head_kinds():
    """Each kind code a package's head may have -> its manifest `kind`."""
    return {**{kind.code: name for name, kind in KINDS.items()}, SYNTH | WHOLE: 'synth'}


OS = '1.2.1'  # this base's stock OS; a file names one only if it depends on it
IMPORT = 'open-xy'  # the one service table a part imports: the runtime interface (exports.json), "major.minor"
# The package's head (format 4), 32 bytes: magic, format version,
# head bytes, file bytes, CRC-32 (the whole file, this field read as 0), section count, flags,
# the manifest's offset and bytes, its kind's code (KINDS). The first 16 bytes keep their meaning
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
         b'SRCD': (1, 0, False, 0), b'SUMS': (1, 0, False, FOR_GUI), b'L2PL': (1, 1, False, FOR_AUDIO),
         b'MACH': (1, 0, True, FOR_AUDIO | FOR_GUI)}
STANDARDS = (4, 4)  # the format versions this runtime loads, oldest to newest
FILE_LIMIT, MANIFEST_LIMIT, ALIGN = 4 << 20, 16384, 16
MANIFEST_SCHEMA = 'open-xy.module'
# Capabilities a file may list in manifest `needs`: what a base may lack. The services behind the export table are not
# among them: every loader base links those a packaged machine can use (LOADER_BASE_USERS).
# content.*: the base serves what the file's CONT carries (its page's artwork, its presets and aux presets, its
# engine chooser entry from presets/<id>/default.json), so a manager installs nothing below content/; a file
# carrying them needs them (with_content), and an older base refuses it instead of missing them.
CAPABILITIES = ('memory.voices', 'memory.shared', 'content.artwork', 'content.presets', 'content.catalog', 'recorder.stereo')


def offered_capabilities(services):
    """Capabilities of this selection. Capture requires the delivered output queue."""
    return tuple(c for c in CAPABILITIES if c != 'recorder.stereo' or
                 {'loadable', 'multi_lfo', 'aux', 'output_slack'} <= set(services))


# Records carry their size (in the section or the part header) so later minors can append fields.
PART = struct.Struct('<8I')  # image bss align entry-table(=header bytes) entry-count import-count fixup-count fixup-bytes
FIXUP = struct.Struct('<IBBHI')  # offset kind base index addend
REQUEST = struct.Struct('<BBHIII')  # role purpose 0 bytes alignment 0
REQUIRED = (b'DESC', b'REQS', b'AUDP')  # a synth's in parts; any other file's is MACH alone
MAX_SECTIONS, MAX_REQUESTS, ROLE_REQUESTS = 32, 8, 4  # requests in all, and a role's
WORD, LOW, HIGH, CALL = 1, 2, 3, 4  # fix-up kinds
BASE_PART, BASE_IMPORT, BASE_REQUEST, BASE_NUMBER = 0, 1, 2, 3
# What a BASE_NUMBER fix-up's index names: the number the device gave the mod, or its page. The value is an
# absolute symbol's (<prefix>_fx_id), which every part is linked with at one of these stand-in addresses.
GIVEN_NUMBER, GIVEN_PAGE = 0, 1
SYNTHETIC_NUMBERS = (0x8d0f0010, 0x8d0f0020)
ROLE_AUDIO, ROLE_GUI = 1, 2
VOICES, SHARED, DISPLAY_STATE, CONTROL_STATE = 1, 2, 3, 4  # request purposes
HAS_GUI_PART = 1  # header flag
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
                   14: 'bad-fixup', 15: 'reach', 16: 'needs-export', 17: 'no-room', 18: 'failed', 32: 'missing-export'}
EXTENSION = '.xymod'
# The file of a machine's grayscale design with its own display headers, beside its own.
GRAYSCALE = '.grayscale' + EXTENSION
# The most mods one start plans (LoadSlots.hpp kSlots): one entry point of each kind per
# slot in the base, every slot's state on the heap. 144 is above the 143 page numbers an
# empty base leaves free, so page and engine numbers, and the heap budget, are what limit a
# start, never this.
SLOTS = 144
LINE = 32  # cache line: every part starts on one
MAX_FIXUPS, MAX_IMPORTS = 16384, 128  # a part's (LoadSlots.hpp kMaxFixups, kMaxImports)
MAX_ALIGN = 4096
DEFAULT_ROOT = '/yaffs2'  # the contract's files go in <root>/open-xy (tooling/contract.py)
# Why a file was refused (the device logs the number; docs/loadable.md).
REASONS = {1: 'no file', 2: 'bad header', 3: 'bad length', 4: 'CRC mismatch', 5: 'standard version',
           6: 'interface major differs', 7: 'interface minor above this base\'s', 8: 'other device', 9: 'other stock OS', 10: 'kind not supported',
           11: 'ID mismatch', 12: 'bad sections', 13: 'bad part', 14: 'bad fix-up', 15: 'call out of range',
           16: 'bad import', 17: 'no room', 18: 'number refused', 19: 'no free slot', 20: 'unknown critical section',
           21: 'missing capability', 22: 'turned off', 23: 'processors disagree', 24: 'skipped after a crash',
           25: 'no modules this start', 26: 'no number', 27: 'missing import', 28: 'heap budget', 29: 'conflict',
           30: 'stock code differs', 31: 'file changed', 32: 'export not in this base'}
# The status files' name for each reason (logs/status-*.json "why"; 21, 27, 29 and 32 add ":<name>").
WHY = {1: 'not-installed', 2: 'damaged', 3: 'damaged', 4: 'damaged', 5: 'needs-newer-open-xy',
       6: 'interface-major-differs', 7: 'needs-newer-open-xy', 8: 'other-device', 9: 'other-os',
       10: 'kind-not-supported', 11: 'wrong-file-name', 12: 'damaged', 13: 'damaged', 14: 'damaged', 15: 'damaged',
       16: 'damaged', 17: 'no-room', 18: 'number-taken', 19: 'no-free-slot', 20: 'needs-newer-open-xy',
       21: 'missing-capability', 22: 'not-enabled', 23: 'processors-disagree', 24: 'crashed', 25: 'no-modules',
       26: 'no-number', 27: 'missing-import', 28: 'heap-budget', 29: 'conflict', 30: 'stock-code-differs', 31: 'file-changed',
       32: 'missing-export'}

# What a machine's page says when it did not load (the standard's required behaviour):
# "<id>: <message>", from the GUI role's own reason or the audio role's telemetry word.
MESSAGES = {1: 'not installed', 2: 'damaged file', 3: 'damaged file', 4: 'damaged file', 5: 'for another Open-XY',
            6: 'for another Open-XY', 7: 'needs a newer Open-XY', 8: 'not for the OP-XY', 9: 'for another OS',
            10: 'kind not supported', 11: 'wrong file name', 12: 'damaged file', 13: 'damaged file', 14: 'damaged file',
            15: 'damaged file', 16: 'damaged file', 17: 'does not fit in memory', 18: 'engine number taken',
            19: 'too many machines', 20: 'needs a newer Open-XY', 21: 'needs a newer Open-XY', 22: 'turned off',
            23: 'processors disagree', 24: 'skipped after a crash', 25: 'modules off this start',
            26: 'has no number', 27: 'needs a newer Open-XY', 28: 'over the memory budget', 29: 'blocked by',  # then the other extension's ID
            30: 'OS code differs', 31: 'restart to use it', 32: 'not in this Open-XY'}


def failure_message(id, reason):
    return f'{id}: {MESSAGES.get(reason, "did not load")}'


class Refused(ValueError):
    def __init__(self, reason):
        super().__init__(f'{reason}: {REASONS[reason]}')
        self.reason = reason
