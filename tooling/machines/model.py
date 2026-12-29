"""Open-XY machines / model."""
import os
import re
from dataclasses import dataclass
from pathlib import Path

from ..hardware import SAMPLE_BASES
from ..roles import KINDS, implementation_kind


# trackEnvelope kits whose own presets keep the template's release, warned about once a process.
_WARNED_RELEASE = set()

FIELDS = {'schema', 'sdk', 'kind', 'description', 'identity', 'base', 'sources', 'includes', 'icon', 'presetDefaults',
          'presets', 'samples', 'dryParameter', 'dryLevel', 'graphics', 'title', 'modules', 'experimental'}
# Builder card glyph: SVG path data in a 46 x 48 box, drawn as a stroke.
ICON = re.compile(r'[MLHVCSQTAZmlhvcsqtaz][MLHVCSQTAZmlhvcsqtaz0-9 .,-]{0,511}')
# A machine's own presets (machine.json `presets`): <name>.json files the builder
# installs beside its init preset; default.json replaces the generated one.
# builder/core.mjs checks them again. Stock's preset browser lists a folder of any length
# (its scan adds each preset to a growing list, with no count; stock's own factory folders
# hold up to 28): PRESET_COUNT only bounds a kit's size (64 x 16 KiB).
PRESET_NAME = re.compile(r'[a-z0-9][a-z0-9_-]{0,23}')
PRESET_COUNT = 64
PRESET_BYTES = 16 * 1024
# A sample engine's own samples (machine.json `samples`): <name>.wav files, 16-bit PCM at
# 44.1 kHz, mono or stereo, that sdk.py build installs as content/samples/<id>/<name>.wav.
# They live on the OP-XY's storage, outside the module memory; stock loads one into its
# sample memory when a preset pointing at it is loaded, as it loads any sample.
SAMPLE_NAME = re.compile(r'[a-z0-9][a-z0-9_-]{0,23}')
SAMPLE_COUNT = 4
SAMPLE_BYTES = 2 * 1024 * 1024
SAMPLE_RATE = 44100
WAVE_FORMAT_PCM, WAVE_FORMAT_EXTENSIBLE = 1, 0xfffe
# The keys a sampler region holds, as stock saves a sample engine's preset; the first
# three are required.
REGION_REQUIRED = {'sample', 'framecount', 'sample.end'}
REGION_INTEGERS = {'framecount', 'sample.start', 'sample.end', 'loop.start', 'loop.end', 'loop.crossfade',
                   'hikey', 'pitch.keycenter', 'gain', 'tune', 'pan', 'fade.in', 'fade.out'}
REGION_FLAGS = {'loop.onrelease', 'loop.enabled', 'reverse'}
# Saved gain in dB: the stock pad record's signed level byte (platform StockSample.hpp).
REGION_GAIN = (-30, 20)
# Fields whose saved units and range the SDK doesn't record: a preset keeps them at 0,
# as a newly loaded sample has them. pitch.keycenter tunes a region in semitones.
REGION_NEUTRAL = ('tune', 'pan', 'fade.in', 'fade.out', 'loop.crossfade')
# Folders inside a machine that are never its source: version control, caches, tools.
IGNORED = {'.git', '__pycache__', 'node_modules', '.venv', '.opxy'}


def tree(root):
    """Every file under a machine folder, in name order, without walking ignored folders."""
    found = []
    for folder, folders, files in os.walk(root):
        folders[:] = sorted(f for f in folders if f not in IGNORED)
        found += [Path(folder) / name for name in files]
    return sorted(found)


@dataclass(frozen=True)
class Machine:
    id: str
    kind: str
    name: str
    description: str
    display: str
    sources: tuple
    includes: tuple
    definition: dict
    identity: dict  # its numbers; None where machine.json asks for none, until a layout gives them
    preset_defaults: dict
    root: Path = None
    presets: dict = None  # name -> preset document, from machine.json `presets`
    samples: dict = None  # name -> Sample, from machine.json `samples` (SDK 1.10)
    icon: str = ''
    dry_parameter: int | None = None
    dry_level: int | None = None  # a fixed source dry, Q31 (SDK 1.7)
    requested: dict = None  # the numbers machine.json asks for, when a layout gave others
    grayscale: str | None = None
    grayscale_include: str | None = None  # the grayscale design's own headers (graphics_variant), SDK 1.45
    native: tuple = ()  # its NativeUnits (native/<name>.s), in name order
    sdk: tuple = (1, 0)  # the SDK version machine.json declares, (major, minor)
    modules: tuple = ()
    title: str = None  # the builder's name, machine.json `title` (SDK 1.32); `name` where absent

    experimental: tuple = ()
    # Preserve the manifest spelling for exact catalog checks. Native records use kind.
    manifest_kind: str = None
    # Linked apart and loaded at run time: its place in --loadable, from 1 (tooling/loadable/).
    loadable: int = False
    # The catalog's tag of the release it was fetched at. A folder of one's own has none.
    version: str = None

    @property
    def sample_page(self):
        """The stock page a sample engine forks. One drawing its own screen forks the
        sampler, and its `page` is that screen's, as a synth's is."""
        return SAMPLE_BASES['sampler'] if self.display != 'stock' else self.identity['page']

    # The stock name and the symbol prefix are the machine's name.
    @property
    def native_name(self):
        return self.id

    @property
    def prefix(self):
        return self.id

    def source(self, relative=''):
        """A machine file as the build names it: its absolute path."""
        return self.root.as_posix() + ('/' + relative if relative else '')

    def files(self):
        """Every authored file, keyed as the build's provenance names it."""
        return {'external/' + self.id + '/' + p.relative_to(self.root).as_posix(): p
                for p in tree(self.root) if p.suffix != '.md'}

    def contains(self, path):
        """Whether a path lies inside this machine's folder, where build output must never go."""
        return Path(os.path.abspath(path)).is_relative_to(self.root)


@dataclass(frozen=True)
class Sample:
    path: Path
    frames: int
    channels: int


# A machine's own Blackfin routines (docs/api.md, "Native routines"): native/<name>.s,
# described by native/<name>.json. A firmware build assembles each into the machine;
# every other build runs the C reference its header pairs with it (opxy/native.hpp).
NATIVE = 'native'
NATIVE_NAME = re.compile(r'[a-z][a-z0-9_]{0,31}')
NATIVE_FIELDS = {'symbol', 'stackBytes', 'stateBytes', 'range', 'reference'}
NATIVE_UNITS = 32
NATIVE_SOURCE_BYTES = 256 * 1024
# The most stack one routine may declare: an audio callback runs on stock's stack.
NATIVE_STACK_BYTES = 2048
NATIVE_STATE_BYTES = 64 * 1024
ASSEMBLY_SUFFIXES = ('.s', '.asm', '.sx')


@dataclass(frozen=True)
class NativeUnit:
    name: str          # native/<name>.s
    path: Path
    symbol: str        # its one exported routine, as C names it: <id>_native_...
    stack_bytes: int   # the most stack it takes below its caller's SP, callees aside
    state_bytes: int   # writable .data and .bss it may hold (0: none)
    range: str         # the inputs it supports, for its readers
    reference: str     # the C reference that defines it, for its readers


def by_kind(machines, *kinds):
    return [m for m in machines if m.kind in kinds]


# The kinds in the order a build lists its machines' records (MachineRecord.hpp machine_kind).
RECORD_KINDS = ('synth', 'drum', 'sample', 'effect', 'player')


def record_order(machines):
    """Machines as a build lists their records (sdk_machine_records, tooling/records.py): by kind,
    then ID. Startup registers them, and the shared tables hold their rows, in this order,
    whichever order a collection lists them in."""
    return sorted(machines, key=lambda m: (RECORD_KINDS.index(m.kind), m.id))
