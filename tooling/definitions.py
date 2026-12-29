"""Strict schema for a machine's definition.json, shared by every kind."""
import json
import math
from pathlib import Path
import re

from .formats import require
from .roles import DRUM_KIT_CONTROLS, PLAYER_LIFECYCLE_OPTIONS, SAMPLE_FLAGS
from . import roles, stock_content
from .hardware import AUX_TRACKS, EFFECT_BUFFER_BYTES, STOCK_TYPES, STOCK_VOICE_LEVEL, TRACK_SAVED_BYTES

ROOT = Path(__file__).resolve().parents[1]


def keys(value, expected, label):
    require(isinstance(value, dict) and set(value) == set(expected), 'Unexpected ' + label + ' fields')


def number(value, low, high, label):
    require(type(value) in (int, float) and low <= value <= high and math.isfinite(value),
            'Invalid ' + label)


def identifier(value):
    require(isinstance(value, str) and re.fullmatch(r'[a-z][a-z0-9_-]{0,31}', value), 'Invalid identifier')


# Symbol namespaces the SDK and firmware glue use; a machine's name prefixes its symbols.
RESERVED_PREFIXES = ('extensions', 'sdk', 'kit', 'stock', 'local')
# A machine's name is also its C++ namespace.
CXX_KEYWORDS = frozenset('''alignas alignof and and_eq asm auto bitand bitor bool break case catch char char16_t
    char32_t class compl const constexpr const_cast continue decltype default delete do double dynamic_cast else
    enum explicit export extern false float for friend goto if inline int long mutable namespace new noexcept not
    not_eq nullptr operator or or_eq private protected public register reinterpret_cast return short signed sizeof
    static static_assert static_cast struct switch template this thread_local throw true try typedef typeid
    typename union unsigned using virtual void volatile wchar_t while xor xor_eq opxy std'''.split())


def stock_name(value):
    """A machine's name: its folder, stock engine type, preset and screen file, and symbol prefix."""
    require(isinstance(value, str) and re.fullmatch(r'[a-z][a-z0-9_]{0,14}', value),
            'Machine names are a lowercase letter, then letters, digits or _, at most 15 characters')
    require(value not in STOCK_TYPES, 'Machine name is a stock engine or effect type: ' + value)
    require(value not in CXX_KEYWORDS, 'Machine name is a C++ keyword or SDK namespace: ' + value)
    require(not any(value == p or value.startswith(p + '_') for p in RESERVED_PREFIXES),
            'Machine name uses a reserved symbol prefix: ' + value)


def label(value):
    require(isinstance(value, str) and re.fullmatch(r'[A-Za-z0-9][A-Za-z0-9 _-]{0,63}', value),
            'Labels must be short plain text')


def control_label(value):
    # The stock parameter page shows control names in lower case, at most eight characters.
    require(isinstance(value, str) and re.fullmatch(r'[A-Za-z0-9][A-Za-z0-9 +]{0,7}', value),
            'Control labels are at most eight letters, digits, spaces or plus signs')


# A synth's own screen: one drawing contract (opxy/draw.hpp); the machine
# declares its frame's budget within these limits.
DISPLAY_FIELDS = ('stateBytes', 'stateAlignment', 'paths', 'points', 'nodes', 'texts', 'palette')
DISPLAY_LIMITS = dict(paths=(0, 4), points=(0, 64), nodes=(1, 512), texts=(0, 32), palette=(1, 16))
# More text slots than these need SDK 1.3 and 1.7 (tooling.machines).
SDK_1_2_TEXTS, SDK_1_6_TEXTS = 4, 16
# Nodes a display could hold before SDK 1.8.
SDK_1_7_NODES = 256
# Extended drawing (SDK 1.20, docs/display.md#extended-drawing): optional display
# keys for synth and effect screens, and from EXTENDED_SCREENS_SDK for a drum kit's screen
# and a note player's own page, each 0 or 1 unless EXTENDED_RANGES says otherwise.
# A display declaring none of them, within DISPLAY_LIMITS, is a plain one: its
# generated code and renderer are those of a display before 1.20.
# A renumber changes this line,
# SDK_VERSION and its history (tooling/machines.py) and the "1.20" text in the docs and fixtures.
EXTENDED_SDK = (1, 20)
# Extended drawing on a drum kit's screen and a note player's own page. It takes the next free
# number when it merges: a renumber changes this line, SDK_VERSION and its history
# (tooling/machines.py) and the "1.28" text in the docs and fixtures.
EXTENDED_SCREENS_SDK = (1, 28)

EXTENDED_KEYS = ('affine', 'fullCanvas', 'rgba', 'cubic', 'openPaths', 'segmentPaths', 'quadratic', 'commands',
                 'countedPaths', *roles.GLYPH_KEYS, 'encoderActivity', *roles.AUDIO_KEYS)
EXTENDED_RANGES = dict(openPaths=0xffffffff, segmentPaths=0xffffffff, commands=128, glyphs=64, glyphDefinitions=16,
                       glyphStart=255, audioWords=256, audioMode=2, audioAccumulators=24)
# The keys SDK 1.27 adds to extended drawing: glyph atlases, a screen's own audio and
# stock's levels. A renumber changes this line, SDK_VERSION and its history
# (tooling/machines.py) and the "1.27" text in the docs and fixtures.
AUDIO_SDK = (1, 27)
AUDIO_SDK_KEYS = roles.GLYPH_KEYS + roles.AUDIO_KEYS
EXTENDED_LIMITS = dict(paths=32, points=256)
# Path storage: coordinate pairs in all, and a counted display's reserved bytes.
EXTENDED_POINTS, COUNTED_PATH_BYTES = 256, 2816
# Analysis storage is allocated from the stock heap at runtime, which also holds
# stock samples. A machine's budget is at most this much, and on the device all
# machines' analyses together hold at most this much (SampleCache.cpp).
ANALYSIS_HEAP_LIMIT = 2 * 1024 * 1024
# The stock sampler page's turns a stockShift entry names, as the SDK's codes
# (SynthControls.hpp): its encoders 1..4 unshifted, then with Shift, then the
# two windows. An empty name keeps Shift's fine turn of the machine's control.
# Shift + encoder 3, the loop crossfade (7), is left out: SampleBlock does not
# carry it, so the engine could not hear it.
STOCK_SHIFT = {'': 0, 'start': 1, 'loopStart': 2, 'loopEnd': 3, 'end': 4,
               'direction': 5, 'tune': 6, 'gain': 8, 'window': 9, 'loopWindow': 10}
# An effect's optional delay memory (SDK 1.2): stock's per-send scratch, at most
# 512 KiB; and transport 1 for the tempo in process (SDK 1.2).
# An effect's display (SDK 1.7): it draws its own page on the sends, as a synth does.
# busShift N (SDK 1.16): its adapter raises the send's audio by N bits, saturating,
# before process and lowers the result by N, rounded, after it (SendBus.hpp).
# tailFrames: how long, in frames, the effect can still sound once its input stops,
# or "unbounded"; the idle capability's send hold (adapters.send_hold) follows it.

# The longest tailFrames a number may give: 2^24 frames, 6.3 minutes.
EFFECT_TAIL_LIMIT = 1 << 24
# The largest busShift: 12 bits (72 dB) lifts a bus 2^-12 under Q31 full scale to it.
EFFECT_BUS_SHIFT = 12
# A synth's track stage (SDK 1.24, tooling/track_stage.py): its TrackState's size and
# alignment, checked against the compiled type, and its tail, as an effect's tailFrames.
TRACK_STAGE_KEYS = ('stateBytes', 'stateAlignment', 'tailFrames')
# Optional (SDK 1.27): audio 1 gives track_process the synth's AudioContext, so the stage
# publishes to its screen's audio snapshots (display audioTransport).
TRACK_STAGE_OPTIONS = ('audio',)
# A drum kit's models in named groups (SDK 1.8), which Shift and the first encoder choose
# (with padMix, which takes Shift's first row, they only title the models);
# chokeSameKey 1 for a note to cut the voices still sounding its track's same key;
# padMix 1 (SDK 1.10) for Shift to turn each key's stock pan and level and its own FX I
# and FX II sends; and padControls (SDK 1.10, with padMix), up to two small fields of
# each key's own on Shift's second row. The drum-kit controls (SDK 1.23), each 0 or 1 and
# asked for on its own, for a kit without padMix: padVolume, each key's level, -30..+20 dB,
# on Shift's third encoder (with modelGroups in place of the choke group); padRandom, each
# key's random, which moves its controls on every hit, on Shift's fourth; ampEnvelope, M2's
# start, attack, hold and decay kept per key and played by the adapter; trackEnvelope (SDK 1.44,
# TRACK_ENVELOPE_SDK; not with ampEnvelope), M2 as the synth ADSR page, the track's amp envelope
# on every voice.

# The SDK of the drum-kit controls and of a kit screen's selected key. A renumber changes
# this line, the 1.23 line of SDK_VERSION's history (tooling/machines.py) and the "1.23" text in the
# docs and fixtures.
KIT_CONTROLS_SDK = (1, 23)
# SDK 1.44: trackEnvelope, the drum-kit control added after the others (above). A renumber
# changes this line, the 1.44 line of SDK_VERSION's history (tooling/machines.py) and the
# "SDK 1.44" text of its docs (docs/api.md) and tests (tests/test_drum_kit_controls.py).
TRACK_ENVELOPE_SDK = (1, 44)
# SDK 1.25: a note player's Controls.instrument (the kind of instrument its track holds); and
# modelEdit, 0 or 1, for a drum kit whose value editor
# (edit_model_parameter) may move the key to another model, as one dial over every model.
# A renumber changes this line, SDK_VERSION and its history (tooling/machines.py) and the
# "1.25" text in the docs and fixtures.
SDK_1_25 = (1, 25)
# SDK 1.31: trackInstrument, 0 or 1, for a note player that reads Controls.instrument, which
# exists only for a player declaring it. A renumber changes this line, SDK_VERSION and its
# history (tooling/machines.py) and the "1.31" text in the docs and fixtures.
TRACK_INSTRUMENT_SDK = (1, 31)
# SDK 1.38: a note player's lifecycle options, each 0 or 1 (the player_lifecycle service,
# docs/machines/player.md#a-players-lifecycle): controlUpdates, update() reads control changes
# with nothing held; lifecycle, all-notes-off clears the chord records, an optional running()
# and State kept per track across a switch to another player and back (menu or pattern); saveShift, the shift row saved with
# the pattern in parameter words 4..7 (a one-page player). A renumber changes this line,
# SDK_VERSION and its history (tooling/machines.py) and the "1.38" text in the docs and tests.
PLAYER_LIFECYCLE_SDK = (1, 38)

# SDK 1.39: shiftButtons, the buttons a note player takes while Shift is held, by name, in
# opxy::player's button order (minus_button, plus_button): their presses on its page count in
# Controls.shift_presses and never reach stock (the player_buttons service,
# docs/machines/player.md#a-players-shift-buttons). A renumber changes this line, SDK_VERSION and its
# history (tooling/machines.py) and the "1.39" text in the docs, the headers and tests.
PLAYER_BUTTONS_SDK = (1, 39)
SHIFT_BUTTONS = ('minus', 'plus')
# SDK 1.41: projectState, 0 or 1, for a note player declaring lifecycle that keeps its own bytes
# with the project (its save and load, opxy/player.hpp; the player_project service,
# docs/machines/player.md#a-players-project-state). 1.40 is unused: the numbering skips it. A
# renumber changes this line, SDK_VERSION and its history (tooling/machines.py) and the "1.41"
# text in the docs, the headers and tests.
PLAYER_PROJECT_STATE_SDK = (1, 41)
# SDK 1.42: a note player declaring lifecycle may define void step(State&) in its State's
# namespace, run once per sequencer step (opxy/player.hpp; tooling/native.py own_unit_defines
# compiles its adapter with OPXY_PLAYER_TIMED_STEP). From this version a player names nothing
# else step at namespace scope, and one without lifecycle defines none (tooling/machines.py
# player_steps). A renumber changes this line, SDK_VERSION and its history (tooling/machines.py)
# and the "1.42" text in the docs, the headers and tests.
PLAYER_TIMED_STEP_SDK = (1, 42)
# SDK 1.44: patternLoop, 0 or 1, for a note player declaring lifecycle that defines
# void loop(State&) in its State's namespace: run on the sequencer before the first sequenced
# note of each new pass through its track's pattern, and of each transport start (the
# player_loops service, docs/machines/player.md#a-players-pattern-loop). A renumber changes this
# line, SDK_VERSION and its history (tooling/machines.py) and the "1.44" text in the docs,
# the headers and tests.
PLAYER_LOOP_SDK = (1, 44)
# SDK 1.44 too: globalState, 0 or 1, for a note player declaring projectState that keeps
# device-wide bytes in user storage (its save_global and load_global, opxy/player.hpp; the
# player_global service, docs/machines/player.md#a-players-global-state).
# SDK 1.44 too: runAfterReset, 0 or 1, for a note player declaring lifecycle that defines
# running(): stock's reset and all-notes-off do not stop it stepping while it stays on its
# track (docs/machines/player.md#a-players-lifecycle).
# SDK 1.44 too: encoderTurns, 0 or 1, for a note player that reads Controls.turns, the wrapping
# detent sums of its page's turns without Shift, which never stop at a control's ends
# (docs/machines/player.md#a-players-encoder-turns).
PLAYER_TURNS_SDK = (1, 44)
# SDK 1.44 too: projectStateBytes, for a note player declaring projectState: the most its save
# may write, 1 to PROJECT_STATE_MOST, in place of the default opxy::player::project_state_bytes
# (1024). Only that player's capacity and the player_project service of a build with it change
# (tooling/native.py project_state_sizes); every other player gets 1024 as before
# (docs/machines/player.md#a-players-project-state).
PROJECT_STATE_DEFAULT = 1024
PROJECT_STATE_MOST = 4096
# SDK 1.46: noteSource, 0 or 1, for a note player whose press reads where its note came from
# (Controls.note_source: the track's pattern, the OP-XY's keyboard, MIDI in or other; the
# player_source service, docs/machines/player.md#a-players-note-source); and tonePitch, 0 or 1, for a
# note player whose plans move a tone's sound by a number of semitones while the instrument
# still chooses the sound by the tone's pitch (Plan.offset; the tone_pitch service,
# docs/machines/player.md#a-players-tone-pitch). A renumber changes these lines, SDK_VERSION and its
# history (tooling/machines.py) and the "1.46" text in the docs, the headers and tests. A drum kit
# may declare tonePitch too (SDK 1.46): it reads each voice's offset (opxy/tone.hpp) for the rates
# it computes from its key; without a declaring player in the build it reads 0 (native.service_fallbacks).
NOTE_SOURCE_SDK = (1, 46)
TONE_PITCH_SDK = (1, 46)
# SDK 1.47: outputGainDb, a number from 0 to OUTPUT_GAIN_MOST, for a synth, drum kit or sample
# engine: dB added to the level stock multiplies each of its voices by after the render, in place
# of stock's own engine level (docs/machines/synth.md#output-gain). A voice's samples stay in the render's
# Q31 format; the gain acts after it, where stock mixes voices far below full scale. The method
# returns STOCK_VOICE_LEVEL x 10^(dB / 20) as a Q31 word, so the most is the gain that takes it to
# unity, 30.1 dB. A machine without the key, or with 0, keeps stock's method and its adapter
# exactly as before. A renumber changes this line, SDK_VERSION and its history
# (tooling/machines.py) and the "1.47" text in the docs and tests.
OUTPUT_GAIN_SDK = (1, 47)
OUTPUT_GAIN_MOST = 30.1


def output_gain(resources):
    """A machine's declared output gain in dB (outputGainDb), 0 when it declares none."""
    return resources.get('outputGainDb', 0)


def output_level(gain):
    """The Q31 engine level an output gain of `gain` dB gives a voice."""
    return min(round(STOCK_VOICE_LEVEL * 10 ** (gain / 20)), 0x7fffffff)
# SDK 1.44 too: stateExtraBytes, 1 to STATE_EXTRA_MOST, for a note player declaring projectState
# whose State cannot hold all it keeps: the SDK keeps that many more bytes for it on each
# instrument track, beside State, which opxy::player::state_extra(&state) gives (player.hpp). They
# go where State goes: the player's save on the SDK's copy of State sees the copy's, a kept copy's
# and a restored State's are the track's (docs/machines/player.md#extra-state).
STATE_EXTRA_MOST = 4096
# What a project load stages each track's kept copies in (PlayerLifecycle.cpp kPoolOffset to the
# slot's end, held there by a static_assert), and what each copy takes besides its bytes
# (PlayerProject.cpp KeptRecord; the bytes rounded to 4). machines.check_kept_room holds every
# collection's projectState players at rooms up to the default, at their rooms, within it; a
# player with more stages its own in its own memory.
KEPT_POOL_BYTES = 5024
KEPT_RECORD_BYTES = 44
# The project companion (ProjectCompanion.cpp): the .oxy every reader takes at most, and the
# players' part (song@players.oxy) that holds open-xy.players when it does not fit beside open-xy.locks
# (kCompanionLimit, kPartLimit). machines.check_players_part and native.check_companion_room hold
# a collection's worst case within them, so a save never leaves anything out.
COMPANION_LIMIT = 64 * 1024
PLAYERS_PART_LIMIT = 256 * 1024
# SDK 1.30: deviceIdentity, 0 or 1, for a machine of any kind that reads the device identity
# (opxy/device_identity.hpp, the device_identity service). A renumber changes this line,
# SDK_VERSION and its history (tooling/machines.py) and the "1.30" text in the docs,
# the header, DeviceIdentity.cpp's first line, the UNIT_SERVICES comment in
# tooling/native.py, the fixture (machine.json), tests/test_device_identity.py and
# tests/machine_fixtures.py.
DEVICE_IDENTITY_SDK = (1, 30)
# SDK 1.34: romFloat, 0 or 1, for a machine of any kind whose own single-precision float
# operations and maths functions run in the chip's boot ROM (tooling/rom_float.py, the rom_float
# service). A renumber changes this line, SDK_VERSION and its history (tooling/machines.py), the
# "1.34" text in the docs, the first lines of rom_float.s, rom_float.py, opxy/rom_float.hpp and
# sdk/host/FloatMaths.cpp, preview.py's float_maths comment, tests/test_rom_float.py and the probefloat fixture's
# machine.json.
ROM_FLOAT_SDK = (1, 34)
# Pad controls share 9 bits of stock's pad word +0x14; its sends take 6 more (DrumStorage.hpp).
PAD_CONTROL_FIELDS, PAD_CONTROL_BITS = 2, 9
# Experimental SDK 2 binding to the stock Drumline renderer.
STOCK_VOICES_BOUND = ('drumline',)
# A stock-voice synth's own M2 page (envelopeDisplay, envelope.cpp and
# envelope.svg.fragment): a display like resources.display on artwork of its own,
# whose nodes may borrow a stock element's outline from these loaded assets on the
# user's device, so the build ships none of it.
BORROW_ASSETS = ('dbox', 'dbox_t2')
# Stock display assets a synth's screen may bind by their own element IDs
# instead of its own artwork: the user's device draws them.
STOCK_ARTWORK = ('dbox',)
ARTWORK_ID = re.compile(r'[A-Za-z][A-Za-z0-9_]{0,62}(/[0-9]{1,3}){0,4}')
EFFECT_BUFFER_LIMIT = EFFECT_BUFFER_BYTES
# A synth's optional GUI-side track control (opxy/track_control.hpp): its state.
CONTROL_FIELDS = ('stateBytes', 'stateAlignment')
# Optional: whether only one copy runs, and the data kept with a project.
CONTROL_OPTIONS = ('unique', 'savedBytes', 'aux', 'sharedLfo', 'inputNotes', 'writes', 'pageKeys')
# The most a track control machine keeps with a project (opxy::control::saved_capacity).
SAVED_CAPACITY = TRACK_SAVED_BYTES
DISPLAY_FORMATS = ('ratio', 'percent', 'bipolar', 'duration', 'semitones', 'enum', 'division')
# Every kind's parameters occupy the stock eight-word parameter vector in order.
# A synth's first four fill the four-control page; up to four more are alternates
# (see control_positions). Sample engines and effects use one to eight; an
# effect's after the first four are alternates on the send page. A note player's
# after the first four are its second page (SDK 1.16).
CONTROLS = {'synth': (4, 8), 'drum': (8, 8), 'sample': (1, 8), 'effect': (1, 8), 'master': (1, 8), 'player': (4, 8)}
# The most voices a machine declares; a sample adapter at this capacity is the
# one it has always been (it never refuses an index).
STOCK_VOICES = 256
# Stock's voice manager builds 27 voice wrappers at audio init (8d51c640) and
# gives each its number, 0..26, which its voice start passes to an engine's
# factory as the voice index (8d51adf8, abi-1.2.1.md "Sample engines").
STOCK_VOICE_WRAPPERS = 27
SYNTH_POSITIONS = 4
# An effect's shift row (SDK 1.7) packs its choices into one Q31 word; this many
# combinations keep each one's bucket over a thousand codes wide.
SHIFT_STATES = 1 << 20
# A synth's Shift row (SDK 1.13): up to eight controls, entry i under the engine
# page's page i // 4 at position i % 4, packed four to a track word in 7-bit
# fields (sdk/platform/opxy-1.2.1/synth/SynthShift.hpp). A continuous entry steps
# 0..100; an enum has at most 128 choices.
SYNTH_SHIFT_ENTRIES, SHIFT_AMOUNT_TOP, SHIFT_CHOICES = 8, 100, 128


def control_positions(definition):
    """The synth page position (encoder) that edits each parameter, in parameter order.

    The first four parameters are the positions' own; each later one names the
    position it alternates on with `control`, which an effect may leave out to
    alternate on position i - 4. Pressing an encoder cycles its position through
    its own parameter, then its alternates in parameter order. An absent
    parameter (an empty slot) belongs to no position, None, unless a paged synth
    puts it on one's second page with `control`.
    """
    return [parameter.get('control') if parameter.get('absent') else parameter.get('control', i % SYNTH_POSITIONS)
            for i, parameter in enumerate(definition['parameters'])]


# The stock instrument pages a synth may hide, by their page index (M1 is 0).
HIDDEN_PAGES = {'envelope': 1, 'filter': 2}


def hidden_pages(definition):
    """The stock instrument pages a synth or drum kit hides, as a bitmask of page indices
    (SDK 1.4). A drum kit's M3 is stock's track filter, which runs on its voices
    (DrumFilter.hpp), so no kit hides it unless it says so."""
    return sum(1 << HIDDEN_PAGES[p] for p in set(definition.get('hidePages', ())))


def paged(definition):
    """Whether a press switches the synth's whole page (`"press": "page"`, SDK 1.3)."""
    return definition.get('press') == 'page'


def validate_definition(value, kind, *, sdk=None):
    require(isinstance(value, dict), 'Expected a definition object')
    if value.get('schema') == 2:
        from .definition_v2 import validate
        return validate(value, kind, sdk=sdk)
    return validate_legacy(value, kind, sdk=sdk)


def validate_legacy(value, kind, *, sdk=None):
    role = kind
    kind = roles.check_role(value, role, sdk)
    optional = tuple(k for k in ('press', 'hidePages', 'shift') if k in value)
    keys(value, ('schema', 'id', 'name', 'parameters', 'presets', 'resources', *optional), 'definition')
    require(type(value['schema']) is int and value['schema'] == 1, 'Unknown definition schema')
    if kind == 'master': identifier(value['id'])
    else:
        stock_name(value['id'])
        # A machine's ID names files the build installs beside stock's own content. An
        # extension's master processor installs nothing under its ID; its artwork file is
        # checked where the build installs it (tooling.native.prepare_assets).
        stock_content.check_identity(value['id'])
    label(value['name'])
    resources = value['resources']
    require(all(type(v) is int for k, v in resources.items() if k not in ('display', 'modelGroups', 'trackControl', 'stockShift', 'padControls',
                                                                   'tailFrames', 'trackStage', 'shiftButtons', 'outputGainDb', 'stockVoice', 'envelopeDisplay')),
            'Numeric resource requirements must be integers')
    if kind == 'player':
        require(resources.get('trackInstrument', 0) in (0, 1), 'trackInstrument must be 0 or 1')
        for flag in PLAYER_LIFECYCLE_OPTIONS:
            require(resources.get(flag, 0) in (0, 1), flag + ' must be 0 or 1')
        require(resources.get('projectState', 0) in (0, 1), 'projectState must be 0 or 1')
        require(not resources.get('projectState') or resources.get('lifecycle') == 1,
                'projectState needs lifecycle: the project\'s bytes reach the player when it is built for the project')
        if 'projectStateBytes' in resources:
            require(1 <= resources['projectStateBytes'] <= PROJECT_STATE_MOST,
                    'projectStateBytes must be 1 to %d' % PROJECT_STATE_MOST)
            require(resources.get('projectState') == 1,
                    'projectStateBytes needs projectState: it is the room of the bytes save writes')
        if 'stateExtraBytes' in resources:
            require(1 <= resources['stateExtraBytes'] <= STATE_EXTRA_MOST,
                    'stateExtraBytes must be 1 to %d' % STATE_EXTRA_MOST)
            require(resources.get('projectState') == 1,
                    'stateExtraBytes needs projectState: the extra bytes are saved through save and load')
            # save_global and load_global run on a State outside any track's slot, where
            # state_extra gives the save's copy of other bytes, not that State's.
            require(not resources.get('globalState'),
                    'stateExtraBytes cannot be declared with globalState: save_global would see '
                    'another State\'s extra bytes')
        require(resources.get('patternLoop', 0) in (0, 1), 'patternLoop must be 0 or 1')
        require(resources.get('runAfterReset', 0) in (0, 1), 'runAfterReset must be 0 or 1')
        require(not resources.get('runAfterReset') or resources.get('lifecycle') == 1,
                'runAfterReset needs lifecycle: running() decides whether the player keeps stepping')
        require(resources.get('globalState', 0) in (0, 1), 'globalState must be 0 or 1')
        require(resources.get('encoderTurns', 0) in (0, 1), 'encoderTurns must be 0 or 1')
        require(resources.get('noteSource', 0) in (0, 1), 'noteSource must be 0 or 1')
        require(resources.get('tonePitch', 0) in (0, 1), 'tonePitch must be 0 or 1')
        require(not resources.get('globalState') or resources.get('projectState') == 1,
                'globalState needs projectState: the device-wide bytes are copied as the project\'s are')
        require(not resources.get('patternLoop') or resources.get('lifecycle') == 1,
                'patternLoop needs lifecycle: loop() changes State as a press does')
        if resources.get('saveShift'):
            require(value.get('shift') and not paged(value),
                    'saveShift needs a shift row ("shift") on a one-page player: it keeps the row in parameter words 4..7')
        if 'shiftButtons' in resources:
            buttons = resources['shiftButtons']
            require(isinstance(buttons, list) and buttons and all(b in SHIFT_BUTTONS for b in buttons) and
                    len(set(buttons)) == len(buttons),
                    'shiftButtons lists the buttons a player takes with Shift, each once: ' + ', '.join(SHIFT_BUTTONS))
    require(resources.get('deviceIdentity', 0) in (0, 1), 'deviceIdentity must be 0 or 1')
    require(resources.get('deviceSeed', 0) in (0, 1), 'deviceSeed must be 0 or 1')
    require(not (resources.get('deviceSeed') and resources.get('deviceIdentity')),
            'Choose deviceSeed for local variation or deviceIdentity for the raw identifier')
    require(resources.get('romFloat', 0) in (0, 1), 'romFloat must be 0 or 1')
    if 'outputGainDb' in resources:
        gain = resources['outputGainDb']
        require(type(gain) in (int, float) and math.isfinite(gain) and 0 <= gain <= OUTPUT_GAIN_MOST,
                'outputGainDb is a number of dB from 0 to %s' % OUTPUT_GAIN_MOST)
    if kind == 'synth':
        for flag in ('transport', 'stereoOutput', 'releaseCallback'):
            require(resources.get(flag, 0) in (0, 1), flag + ' must be 0 or 1')
        if 'trackStage' in resources:
            validate_track_stage(resources['trackStage'])
            require(not resources['trackStage'].get('audio') or resources.get('display', {}).get('audioTransport'),
                    'trackStage audio needs the display to declare audioTransport')
    if 'voiceCapacity' in resources:
        require(1 <= resources['voiceCapacity'] <= 256, 'Voice capacity must be 1..256')
    # A sample engine's voice is bound to its sample when created, so it needs a
    # voice for every index stock passes: the numbers of its voice wrappers.
    if kind == 'sample':
        require(resources['voiceCapacity'] >= STOCK_VOICE_WRAPPERS,
                f'A sample engine needs voiceCapacity {STOCK_VOICE_WRAPPERS} or more: stock passes its '
                f"{STOCK_VOICE_WRAPPERS} voice wrappers' numbers as voice indices")
    if kind == 'sample':
        heap = resources.get('sampleAnalysis', 0)
        require(type(heap) is int and (heap == 0 or (4096 <= heap <= ANALYSIS_HEAP_LIMIT and heap % 4 == 0)),
                'sampleAnalysis is 0 or the analysis heap budget in bytes, up to %d' % ANALYSIS_HEAP_LIMIT)
        for flag in SAMPLE_FLAGS:
            require(resources.get(flag, 0) in (0, 1), flag + ' must be 0 or 1')
        require(resources.get('padSettings', 0) or not resources.get('drumControls', 0),
                'drumControls edits pad settings: it needs padSettings')
        require(resources.get('drumControls', 0) or not resources.get('sliceTiming', 0),
                'sliceTiming needs drumControls')
        require(resources.get('drumControls', 0) or not resources.get('extraShiftPresses', 0),
                'extraShiftPresses needs drumControls')
        mask = resources.get('padReleaseMask', 0)
        require(type(mask) is int and 0 <= mask <= 15, 'padReleaseMask is a four-bit integer')
        require(not mask or resources.get('drumControls', 0), 'padReleaseMask needs drumControls')
        if 'stockShift' in resources:
            validate_stock_shift(resources)
    if kind == 'effect' and 'bufferBytes' in resources:
        size = resources['bufferBytes']
        require(4 <= size <= EFFECT_BUFFER_LIMIT and size % 4 == 0,
                'bufferBytes is whole words, at most %d: the per-send scratch memory stock gives an effect'
                % EFFECT_BUFFER_LIMIT)
    if kind == 'effect':
        require(resources.get('transport', 0) in (0, 1), 'transport must be 0 or 1')
        require(0 <= resources.get('busShift', 0) <= EFFECT_BUS_SHIFT, 'busShift is 0..%d bits' % EFFECT_BUS_SHIFT)
        if 'tailFrames' in resources:
            tail = resources['tailFrames']
            require(tail == 'unbounded' or (type(tail) is int and 0 <= tail <= EFFECT_TAIL_LIMIT),
                    'tailFrames is a whole number of frames, at most %d, or "unbounded"' % EFFECT_TAIL_LIMIT)
    if 'display' in resources:
        validate_display(resources['display'], role)
    if kind in ('synth', 'drum'):
        validate_synth_resources(resources)
    if kind == 'drum':
        require(2 <= resources['modelCount'] <= 64, 'A drum kit has 2..64 models')
        require(resources.get('chokeSameKey', 0) in (0, 1), 'chokeSameKey must be 0 or 1')
        require(resources.get('tonePitch', 0) in (0, 1), 'tonePitch must be 0 or 1')
        require(resources.get('padMix', 0) in (0, 1), 'padMix must be 0 or 1')
        if 'padControls' in resources:
            fields = resources['padControls']
            require(resources.get('padMix', 0) == 1, 'padControls needs padMix')
            require(isinstance(fields, list) and 1 <= len(fields) <= PAD_CONTROL_FIELDS,
                    'padControls lists 1..%d fields' % PAD_CONTROL_FIELDS)
            for field in fields:
                require(isinstance(field, dict) and set(field) <= {'label', 'bits', 'signed'} and {'label', 'bits'} <= set(field),
                        'A pad control has a label, bits and optionally signed')
                require(isinstance(field['label'], str) and re.fullmatch(r'[A-Za-z0-9][A-Za-z0-9 -]{0,7}', field['label']),
                        'A pad control label is at most eight letters, digits, spaces or hyphens')
                # The display's draw::Input::pad holds each value in a signed byte.
                require(type(field.get('signed', False)) is bool, 'A pad control is signed or not')
                if field.get('signed'):
                    require(type(field['bits']) is int and 2 <= field['bits'] <= 8, 'A signed pad control has 2..8 bits')
                else:
                    require(type(field['bits']) is int and 1 <= field['bits'] <= 7, 'An unsigned pad control has 1..7 bits')
            require(sum(f['bits'] for f in fields) <= PAD_CONTROL_BITS,
                    'Pad controls share at most %d bits' % PAD_CONTROL_BITS)
        require(resources.get('parameterEdit', 0) in (0, 1), 'parameterEdit must be 0 or 1')
        require(resources.get('modelEdit', 0) in (0, 1), 'modelEdit must be 0 or 1')
        # modelEdit's callback edits every control parameterEdit's would: a kit declares one of them.
        require(not (resources.get('modelEdit', 0) and resources.get('parameterEdit', 0)),
                "modelEdit's edit_model_parameter takes parameterEdit's place: declare one")
        for flag in DRUM_KIT_CONTROLS:
            require(resources.get(flag, 0) in (0, 1), flag + ' must be 0 or 1')
        # padMix's Shift row already holds each key's level and its pad word the kit's pad
        # controls and sends: the drum-kit controls are for a kit without it.
        require(not (resources.get('padMix', 0) and any(resources.get(k, 0) for k in DRUM_KIT_CONTROLS)),
                'padVolume, padRandom, ampEnvelope and trackEnvelope are for a kit without padMix')
        # Both are M2: the drum page's per-key values or the synth page's track envelope.
        require(not (resources.get('ampEnvelope', 0) and resources.get('trackEnvelope', 0)),
                'ampEnvelope and trackEnvelope are both M2: declare one')
        if 'modelGroups' in resources:
            groups = resources['modelGroups']
            require(isinstance(groups, list) and 2 <= len(groups) <= 16, 'modelGroups lists 2..16 groups')
            for group in groups:
                keys(group, ('label', 'count'), 'model group')
                # Shown in a cell, as a model's name is: eight characters, a hyphen allowed (P-I).
                require(isinstance(group['label'], str) and re.fullmatch(r'[A-Za-z0-9][A-Za-z0-9 -]{0,7}', group['label']),
                        'A model group label is at most eight letters, digits, spaces or hyphens')
                require(type(group['count']) is int and group['count'] >= 1, 'A model group holds at least one model')
            require(sum(g['count'] for g in groups) == resources['modelCount'],
                    "modelGroups' counts add up to modelCount")
    parameters = value['parameters']
    low, high = CONTROLS[kind]
    require(isinstance(parameters, list) and low <= len(parameters) <= high,
            f'Control count outside {low}..{high} for this kind')
    names = set()
    for i, parameter in enumerate(parameters):
        alternate = kind in ('synth', 'drum', 'effect', 'master') and i >= SYNTH_POSITIONS
        require(kind in ('synth', 'player') or not (isinstance(parameter, dict) and 'absent' in parameter),
                'Only a synth or a note player leaves a slot absent')
        validate_at(parameter, f'/parameters/{i}', alternate, required=kind in ('synth', 'drum'))
        require(parameter['id'] not in names, 'Duplicate parameter identity')
        names.add(parameter['id'])
    if kind == 'drum':
        require(sorted(p['control'] for p in parameters[4:]) == [0, 1, 2, 3],
                'A drum kit has one alternate per encoder')
    if any('pressStep' in p or 'toggle' in p for p in parameters) or 'artwork' in resources.get('display', {}):
        require('stockVoice' in resources, 'Stock artwork and press controls require stockVoice')
    if 'stockVoice' in resources:
        require(resources.get('releaseCallback') == 1 and not resources.get('stereoOutput'),
                'stockVoice needs a mono synth with releaseCallback')
        require(not value.get('shift') and 'outputGainDb' not in resources and not resources.get('trackStage'),
                'stockVoice uses the envelope words and the stock engine level, without Shift controls or a track stage')
        require(len(value['id']) <= 11 or 'envelopeDisplay' not in resources, 'Leave room for the _env asset suffix')
    # A toggle flips by press and holds no turn; it comes last, so no LFO reaches it.
    toggles = [i for i, p in enumerate(parameters) if isinstance(p, dict) and p.get('toggle')]
    require(not toggles or (kind == 'synth' and 'press' not in value and
                            toggles == list(range(len(parameters) - len(toggles), len(parameters))) and
                            all(sum(p.get('control') == parameters[i]['control'] for p in parameters[SYNTH_POSITIONS:]) == 1
                                for i in toggles)),
            'A toggle belongs to a four-control synth, last in its parameters, one per position')
    # A press step moves its own position's enum: no alternate or toggle shares that press.
    stepped = [i for i, p in enumerate(parameters[:SYNTH_POSITIONS]) if isinstance(p, dict) and 'pressStep' in p]
    require(not stepped or (kind == 'synth' and 'press' not in value and
                            not any(isinstance(p, dict) and p.get('control') in stepped for p in parameters[SYNTH_POSITIONS:])),
            "A press step belongs to a four-control synth's position with no alternate")
    # Two pages share positions with no alternate; no duplicate saved parameters.
    require(paged(value) or not any(p.get('absent') and 'control' in p for p in parameters),
            'Only a paged synth puts an absent slot on a position')
    # A note player of four parameters whose presses are only its own clicks (SDK 1.16):
    # encoder 4's press no longer runs stock's toggle of the fourth control.
    if value.get('press') == 'click':
        require(kind == 'player' and len(parameters) <= SYNTH_POSITIONS,
                '"press": "click" is for a note player of up to four parameters')
    elif 'press' in value:
        alternates = [p for p in control_positions(value)[SYNTH_POSITIONS:] if p is not None]
        require(kind in ('synth', 'effect', 'player') and value['press'] == 'page' and 5 <= len(parameters) <= 8 and
                alternates and len(set(alternates)) == len(alternates),
                '"press": "page" needs five to eight synth, effect or player parameters and at most one alternate per position; '
                'a drum kit declares no "press": its paging is built in')
    # A player's encoders have no alternates of their own: a press shows its second four.
    require(kind != 'player' or len(parameters) <= SYNTH_POSITIONS or paged(value),
            'A note player with more than four parameters pages them: "press": "page"')
    if 'shift' in value:
        validate_shift(value['shift'], kind, set(names), value)
    # Stock instrument pages a synth or drum kit hides: M2 (envelope) and M3 (filter).
    if 'hidePages' in value:
        pages = value['hidePages']
        require(isinstance(pages, list) and pages and len(set(pages)) == len(pages) and
                all(p in HIDDEN_PAGES for p in pages), '"hidePages" lists "envelope" and/or "filter" for a synth or drum kit')
    require(isinstance(value['presets'], dict) and len(value['presets']) <= 64, 'Invalid presets')
    present = {p['id'] for p in parameters if not p.get('absent')}
    # A synth's Shift row entries are optional in a preset (their defaults otherwise).
    row = {p['id'] for p in synth_shift(value) if not p.get('absent')} if kind == 'synth' else set()
    for name, preset in value['presets'].items():
        label(name); keys(preset, present | (row & set(preset) if isinstance(preset, dict) else set()), 'preset')
        for default in preset.values(): number(default, 0, 1, 'preset value')
    return value


def validate_shift(shift, kind, names, definition=None):
    if kind == 'synth':
        return validate_synth_shift(shift, names, definition)
    # An effect's shift row: one to four enum controls that Shift and the send
    # page's encoders choose, packed into one send-track word (SynthControls.cpp).
    # A player's (SDK 1.16): one to four enums of 2..255 choices, each kept in its
    # own word beside the player's State (Players.cpp), so no packing limit. As in
    # a synth's Shift row, entry i sits under page i / 4, encoder i % 4, so a paged
    # player's ("press": "page") holds up to eight.
    most = 2 * SYNTH_POSITIONS if kind == 'player' and paged(definition or {}) else SYNTH_POSITIONS
    require(kind in ('effect', 'player') and isinstance(shift, list) and 1 <= len(shift) <= most,
            'An effect\'s or player\'s shift row holds one to four controls, a paged player\'s one to eight')
    count = 1
    for i, parameter in enumerate(shift):
        validate_at(parameter, f'/shift/{i}')
        require(parameter['mapping']['kind'] == 'enum', 'A shift-row control is an enum')
        require(kind != 'player' or len(parameter['mapping']['labels']) <= 255,
                'A player\'s shift-row control has at most 255 choices')
        require(parameter['id'] not in names, 'Duplicate parameter identity')
        names.add(parameter['id'])
        count *= len(parameter['mapping']['labels'])
    require(kind == 'player' or count <= SHIFT_STATES,
            'A shift row holds at most %d combinations of its choices' % SHIFT_STATES)


def validate_synth_shift(shift, names, definition):
    # A synth's Shift row (SDK 1.13): one to eight controls, each under the page and
    # position its index names (i // 4, i % 4), which Shift and that encoder turn.
    require(isinstance(shift, list) and 1 <= len(shift) <= SYNTH_SHIFT_ENTRIES,
            "A synth's Shift row holds one to eight controls")
    for i, parameter in enumerate(shift):
        # An absent entry keeps later ones under their positions; it names no position itself.
        require(not (isinstance(parameter, dict) and 'control' in parameter),
                "A Shift row control's position is its place in the row: entry i sits under page i // 4, encoder i % 4")
        validate_at(parameter, f'/shift/{i}')
        mapping = parameter['mapping']
        require(mapping['kind'] != 'enum' or len(mapping['labels']) <= SHIFT_CHOICES,
                'A Shift row enum has at most %d choices' % SHIFT_CHOICES)
        require(parameter['display'] != 'division', 'A Shift row control is an amount or an enum, not a division')
        require(parameter['id'] not in names, 'Duplicate parameter identity')
        names.add(parameter['id'])
    require(any(not p.get('absent') for p in shift), "A synth's Shift row holds at least one control")
    parameters = definition['parameters']
    # Its pages are the engine page's: one of four controls, or a paged synth's two.
    require(paged(definition) or len(parameters) == SYNTH_POSITIONS,
            'A Shift row sits under the engine page: a synth with four controls, or "press": "page"')
    require(len(shift) <= SYNTH_POSITIONS or paged(definition),
            'Shift row entries 5..8 sit under the second page: they need "press": "page"')
    # Words 36 and 37 of the instrument track hold it; an aux track's words are untraced.
    require('trackControl' not in definition['resources'],
            'A Shift row is for instrument tracks: a track control machine cannot have one')


def shift_choices(parameter):
    """A Shift row entry's SynthShift::choices: its choice count, 0 for an amount, 1 when absent."""
    if parameter.get('absent'):
        return 1
    return len(parameter['mapping']['labels']) if parameter['mapping']['kind'] == 'enum' else 0


def shift_field(parameter, value):
    """The 7-bit field a Shift row entry stores for a normalized value: an amount's
    0..100, or the choice an enum's value selects, as control_choice reads it."""
    choices = shift_choices(parameter)
    if choices == 1:
        return 0
    if choices:
        return min(choices - 1, ((math.floor(value * 0x7fffffff + 0.5) >> 16) * choices) >> 15)
    return min(SHIFT_AMOUNT_TOP, math.floor(value * SHIFT_AMOUNT_TOP + 0.5))


def shift_q31(parameter, field):
    """The Q31 word a Shift row entry's field plays (SynthShift.hpp q31)."""
    choices = shift_choices(parameter)
    if choices == 1:
        return 0
    if choices:
        bucket = 0x7fffffff // choices
        return min(field, choices - 1) * bucket + bucket // 2
    field = min(field, SHIFT_AMOUNT_TOP)
    return 0x7fffffff if field == SHIFT_AMOUNT_TOP else field * 21474836 + (field * 47 + 50) // 100


def shift_words(definition, values=None):
    """A synth's parameters 8..15 as render receives them: each Shift row entry's
    word at its default (or at `values[id]`, normalized), 0 beyond the row."""
    shift = synth_shift(definition)
    words = [shift_q31(p, shift_field(p, (values or {}).get(p['id'], p['default']))) for p in shift]
    return words + [0] * (SYNTH_SHIFT_ENTRIES - len(words)) if shift else []


def shift_preset_params(definition, values=None):
    """The four `params` of the region that keeps a synth's Shift row in a preset: the
    eight 7-bit fields of the row at its defaults (or at `values[id]`, normalized), first
    entry lowest, 15 bits a word, as stock's preset writer exports a Drumline key's four
    parameter words (sdk/platform/opxy-1.2.1/drum/DrumStorage.hpp drum_pack, model 0). The
    region names `"model": "fm slap"`; see docs/machines/synth.md#a-synths-shift-row."""
    shift = synth_shift(definition)
    fields = [shift_field(p, (values or {}).get(p['id'], p['default'])) for p in shift]
    fields += [0] * (SYNTH_SHIFT_ENTRIES - len(fields))
    bits = sum(field << (7 * i) for i, field in enumerate(fields))
    return [bits >> (15 * w) & 0x7fff for w in range(4)]


def device_identity(definition):
    """Whether a machine reads the device identity (resources.deviceIdentity, SDK 1.30)."""
    return definition['resources'].get('deviceIdentity', 0) == 1


def synth_shift(definition):
    """A synth's Shift row (SDK 1.13), or none. An effect's shift row is shift_parameters."""
    return definition.get('shift', []) if 'voiceBytes' in definition['resources'] else []


def validate_stock_shift(resources):
    names = resources['stockShift']
    require(isinstance(names, list) and 1 <= len(names) <= SYNTH_POSITIONS and all(type(n) is str for n in names),
            'stockShift lists, for encoders 1..4 in order, what Shift and that encoder edit: at most four names')
    require('crossfade' not in names,
            "stockShift can't name crossfade: SampleBlock doesn't carry stock's loop crossfade, so the engine couldn't hear it")
    unknown = [n for n in names if n not in STOCK_SHIFT]
    require(not unknown, "stockShift names %s; it takes %s, or '' for the machine's own fine turn"
            % (', '.join(map(json.dumps, unknown)), ', '.join(n for n in STOCK_SHIFT if n)))
    named = [n for n in names if n]
    require(named, 'stockShift names no stock control: leave it out instead')
    require(len(set(named)) == len(named), 'stockShift names a stock control twice')
    require('display' in resources,
            "stockShift gives Shift on a sample engine's own screen to the stock sampler page: it needs resources.display")


def stock_shift_codes(definition):
    """The SDK's code for each encoder's Shift turn on a sample engine's own screen."""
    names = definition.get('resources', {}).get('stockShift', [])
    return [STOCK_SHIFT[n] for n in names] + [0] * (SYNTH_POSITIONS - len(names))


def shift_parameters(definition):
    """An effect's shift-row controls (SDK 1.7), or none; a synth's Shift row is synth_shift."""
    return [] if 'voiceBytes' in definition['resources'] else definition.get('shift', [])


def validate_synth_resources(resources):
    # Sizes are bounded by the shared module memory, checked when the collection links.
    require(4 <= resources['voiceBytes'] and resources['voiceBytes'] % 4 == 0,
            'Voice state must occupy at least one whole word')
    require(resources['voiceAlignment'] in (4, 8, 16) and
            resources['voiceBytes'] % resources['voiceAlignment'] == 0, 'Unsupported voice alignment')
    require(0 <= resources['sharedBytes'] and resources['sharedBytes'] % 4 == 0,
            'Shared state must occupy whole words')
    require(0 < resources['outputPeakQ31'] <= 0x7fffffff, 'Invalid oscillator output headroom')
    require(resources.get('stockVoice', STOCK_VOICES_BOUND[0]) in STOCK_VOICES_BOUND,
            'stockVoice names a stock engine the SDK binds: ' + ', '.join(STOCK_VOICES_BOUND))
    if 'envelopeDisplay' in resources:
        require('stockVoice' in resources, 'envelopeDisplay is the M2 page of a synth running stock voices (stockVoice)')
        validate_envelope_display(resources['envelopeDisplay'])
    if 'trackControl' in resources:
        control = resources['trackControl']
        present = tuple(k for k in CONTROL_OPTIONS if isinstance(control, dict) and k in control)
        keys(control, CONTROL_FIELDS + present, 'trackControl')
        require(type(control['stateBytes']) is int and type(control['stateAlignment']) is int and
                4 <= control['stateBytes'] and control['stateAlignment'] in (4, 8, 16) and
                control['stateBytes'] % control['stateAlignment'] == 0,
                'Track control state must occupy aligned whole words')
        require('savedBytes' not in control or type(control['savedBytes']) is int and
                1 <= control['savedBytes'] <= SAVED_CAPACITY,
                f'Track control saves 1 to {SAVED_CAPACITY} bytes with a project')
        require(type(control.get('unique', False)) is bool, 'Track control unique must be true or false')
        require(type(control.get('sharedLfo', False)) is bool, 'Track control sharedLfo must be true or false')
        require(type(control.get('inputNotes', False)) is bool, 'Track control inputNotes must be true or false')
        require(type(control.get('pageKeys', False)) is bool, 'Track control pageKeys must be true or false')
        require('savedBytes' not in control or control.get('unique') is True,
                'A track control machine that keeps data with projects must be unique')
        # Track control runs on aux tracks only, so a machine that steers other
        # tracks never takes an instrument track's place.
        require('aux' in control, 'Track control runs on an aux track: list it in trackControl.aux (' +
                ', '.join(map(str, AUX_TRACKS)) + ')')
        aux = control['aux']
        require(type(aux) is list and aux and all(type(t) is int for t in aux) and len(set(aux)) == len(aux) and
                set(aux) <= set(AUX_TRACKS),
                'Track control aux lists the aux tracks to take over: ' + ', '.join(map(str, AUX_TRACKS)))
        require(control.get('unique') is True, 'A track control machine that takes over aux tracks must be unique')


def validate_track_stage(stage):
    """A synth's trackStage: TrackState in whole words aligned to 4 or 8, its tail in
    frames (at most 2^24) or "unbounded", and optionally audio, 0 or 1."""
    require(isinstance(stage, dict) and set(TRACK_STAGE_KEYS) <= set(stage) <= set(TRACK_STAGE_KEYS + TRACK_STAGE_OPTIONS),
            'Unexpected trackStage fields')
    require(type(stage.get('audio', 0)) is int and stage.get('audio', 0) in (0, 1), 'trackStage audio is 0 or 1')
    size, alignment, tail = stage['stateBytes'], stage['stateAlignment'], stage['tailFrames']
    require(type(size) is int and type(alignment) is int and 4 <= size and alignment in (4, 8) and
            size % alignment == 0, 'Track stage state must occupy whole words, aligned to 4 or 8 bytes')
    require(tail == 'unbounded' or (type(tail) is int and 0 <= tail <= EFFECT_TAIL_LIMIT),
            'trackStage tailFrames is a whole number of frames, at most %d, or "unbounded"' % EFFECT_TAIL_LIMIT)


def extended_display(display):
    """Whether a display uses extended drawing: an extended key, or more paths or points than a plain one."""
    return (any(k in display for k in EXTENDED_KEYS) or
            any(display.get(k, 0) > DISPLAY_LIMITS[k][1] for k in EXTENDED_LIMITS))


def validate_display(display, kind=None):
    require(not (isinstance(display, dict) and 'kind' in display),
            'This display uses a contract from before SDK 1.0: see docs/migration/v1-to-v2.md')
    optional = tuple(k for k in EXTENDED_KEYS if isinstance(display, dict) and k in display)
    artwork = ('artwork',) if kind == 'synth' and isinstance(display, dict) and 'artwork' in display else ()
    keys(display, (*DISPLAY_FIELDS, *optional, *artwork), 'display')
    for name in optional:
        high = EXTENDED_RANGES.get(name, 1)
        require(type(display[name]) is int and 0 <= display[name] <= high, 'Display %s must be 0..%d' % (name, high))
    extended = extended_display(display)
    require(not extended or (kind in roles.KINDS and roles.ROLES[kind].extended),
            'Extended drawing is for synth, controller, effect, drum kit and note player screens')
    require(not (extended and artwork), 'Stock artwork (display.artwork) draws with the plain renderer, not extended drawing')
    for name, (low, high) in DISPLAY_LIMITS.items():
        high = EXTENDED_LIMITS.get(name, high) if extended else high
        low = 0 if name == 'palette' and display.get('affine') else low
        require(type(display[name]) is int and low <= display[name] <= high,
                'Display %s must be %d..%d' % (name, low, high))
    if extended:
        validate_extended(display, kind)
    else:
        require((display['points'] >= 2) == (display['paths'] > 0),
                'Paths have 2..64 points; a display without paths declares 0 points')
    require(display['paths'] <= display['nodes'], 'Each path is also a node')
    require(type(display['stateBytes']) is int and type(display['stateAlignment']) is int and
            4 <= display['stateBytes'] and display['stateAlignment'] in (4, 8, 16) and
            display['stateBytes'] % display['stateAlignment'] == 0,
            'Display state must occupy aligned whole words')
    if 'artwork' in display:
        artwork = display['artwork']
        keys(artwork, ('stock', 'ids'), 'display artwork')
        require(artwork['stock'] in STOCK_ARTWORK, 'artwork.stock names a stock display asset: ' +
                ', '.join(STOCK_ARTWORK))
        ids = artwork['ids']
        require(isinstance(ids, list) and len(ids) == display['nodes'] + display['texts'] + display['palette'] and
                all(isinstance(i, str) and ARTWORK_ID.fullmatch(i) for i in ids) and len(set(ids)) == len(ids),
                'artwork.ids names the stock elements of every node, text slot and palette entry, once each')
        require(display['paths'] == 0, 'Stock artwork outlines are not reshaped: declare 0 paths')


def validate_envelope_display(display):
    """A display on the machine's own artwork, whose `borrow` entries copy a stock
    element's outline into a node at run time: {"node", "from", "id"}, and an optional
    "origin": [x, y], the point of the stock element's coordinates that becomes the
    node's origin."""
    require(isinstance(display, dict) and 'artwork' not in display, 'envelopeDisplay draws on its own artwork')
    borrow = display.get('borrow', [])
    validate_display({k: v for k, v in display.items() if k != 'borrow'}, 'synth')
    require(not extended_display(display), 'envelopeDisplay draws with the plain renderer, not extended drawing')
    require(isinstance(borrow, list) and len(borrow) <= min(32, display['nodes']), 'envelopeDisplay borrow is a list of nodes')
    nodes = []
    for entry in borrow:
        require(isinstance(entry, dict), "Expected an envelopeDisplay borrow object")
        keys(entry, ('node', 'from', 'id', *(('origin',) if 'origin' in entry else ())), 'envelopeDisplay borrow entry')
        if 'origin' in entry:
            origin = entry['origin']
            require(isinstance(origin, list) and len(origin) == 2 and
                    all(type(v) in (int, float) and not isinstance(v, bool) and -480 <= v <= 480 for v in origin),
                    'borrow.origin is [x, y] in the stock element\'s coordinates, each -480..480')
        require(type(entry['node']) is int and display['paths'] <= entry['node'] < display['nodes'],
                'A borrowed outline goes to a node after the mutable paths')
        require(entry['from'] in BORROW_ASSETS, 'borrow.from names a stock display asset: ' + ', '.join(BORROW_ASSETS))
        require(isinstance(entry['id'], str) and ARTWORK_ID.fullmatch(entry['id']) is not None,
                'borrow.id names a stock element, as artwork.ids do')
        nodes.append(entry['node'])
    require(len(set(nodes)) == len(nodes), 'Each node borrows one outline')


def validate_extended(display, kind):
    """The extended keys' combinations (draw.hpp ExtendedFrame, RgbaFrame and GlyphFrame)."""
    def get(key):
        return display.get(key, 0)
    roles.check_display(display, kind)
    paths, points, commands = display['paths'], display['points'], get('commands')
    if get('quadratic'):
        require(get('affine') and paths > 0 and points == 0 and commands >= 2 and
                not (get('cubic') or get('openPaths') or get('segmentPaths') or get('countedPaths')),
                'Quadratic paths need affine, paths, points 0, commands 2..128 and no other path option')
    else:
        require(not commands, 'commands needs quadratic paths')
        require((points >= 2) == (paths > 0), 'Paths have 2..256 points; a display without paths declares 0 points')
    if get('countedPaths'):
        require(get('affine') and paths > 0 and not get('cubic'), 'Counted paths need affine polylines')
        require(paths * (8 + 8 * points) <= COUNTED_PATH_BYTES,
                'Counted paths reserve at most %d bytes: paths * (8 + 8 * points)' % COUNTED_PATH_BYTES)
    else:
        require(paths * (2 * commands if get('quadratic') else points) <= EXTENDED_POINTS,
                'Paths hold at most %d coordinate pairs in all' % EXTENDED_POINTS)
    opened, segments = get('openPaths'), get('segmentPaths')
    require(opened < 1 << paths and segments < 1 << paths and not opened & segments,
            'openPaths and segmentPaths name declared paths, never the same one')
    require(not get('cubic') or paths > 0 and points == 4 and not (opened or segments),
            'Cubic paths have four points and no topology mask')
    require(not get('rgba') or get('affine') and display['palette'] == 0, 'rgba needs affine and palette 0')
    require(get('affine') or display['palette'] >= 1, 'Display palette must be 1..16 without affine')
    if get('glyphs'):
        require(get('affine') and 1 <= get('glyphDefinitions') and paths <= get('glyphStart') and
                get('glyphStart') + 2 * get('glyphs') <= display['nodes'],
                'Glyphs need affine, 1..16 glyphDefinitions and two nodes each from glyphStart, after the paths')
    else:
        require(not get('glyphDefinitions') and not get('glyphStart'), 'glyphDefinitions and glyphStart need glyphs')
    if get('audioTransport'):
        words, mode = get('audioWords'), display.get('audioMode')
        require(words > 0 and mode is not None, 'audioTransport needs audioWords and audioMode')
        require(mode != 1 or words == 1, 'audioMode 1 (one packed accumulator) needs audioWords 1')
        require(mode != 2 or 1 <= display.get('audioAccumulators', 1) < words,
                'audioMode 2 needs 1..24 audioAccumulators, fewer than audioWords')
        require('audioAccumulators' not in display or mode == 2, 'audioAccumulators needs audioMode 2')
        require(not get('audioReset') or mode != 1, 'audioReset needs audioMode 0 or 2')
    else:
        # A snapshot exists on the device only through the transport: without it a screen
        # would work in every preview and stay blank on hardware.
        require(not any(k in display for k in ('audioWords', 'audioMode', 'audioReset', 'audioAccumulators')),
                'audioWords, audioMode, audioReset and audioAccumulators need audioTransport')


def validate_at(parameter, path, alternate=False, required=True):
    from .definition_v2 import diagnostic
    try:
        validate_parameter(parameter, alternate, required)
    except ValueError as error:
        raise diagnostic(path, str(error)) from error


def validate_parameter(parameter, alternate=False, required=True):
    if isinstance(parameter, dict) and parameter.get('absent') is not None:
        # An empty slot that keeps later parameters at their indices: no label, no
        # position, no presets; its encoder shows nothing and turns nothing. A
        # paged synth's may name the position whose second page it blanks.
        keys(parameter, ('id', 'label', 'default', 'mapping', 'display', 'absent',
                         *(('control',) if alternate and 'control' in parameter else ())), 'absent parameter')
        if 'control' in parameter:
            require(type(parameter['control']) is int and 0 <= parameter['control'] < SYNTH_POSITIONS,
                    'An alternate parameter names its control position 0..3')
        require(parameter['absent'] is True and parameter['label'] == '' and parameter['default'] == 0 and
                parameter['mapping'] == {'kind': 'linear', 'minimum': 0, 'maximum': 1} and parameter['display'] == 'percent',
                'An absent parameter is {"absent": true, "label": "", "default": 0, linear 0..1, percent}')
        identifier(parameter['id'])
        return
    # A synth's or effect's parameters after the first four are alternates of one
    # control position, which a synth's must name.
    named = alternate and (required or 'control' in parameter)
    toggle = alternate and named and 'toggle' in parameter
    press_step = not alternate and required and 'pressStep' in parameter
    keys(parameter, ('id', 'label', 'default', 'mapping', 'display', *(('control',) if named else ()),
                     *(('toggle',) if toggle else ()), *(('pressStep',) if press_step else ())), 'parameter')
    if press_step:
        labels = parameter['mapping'].get('labels', ())
        require(parameter['display'] == 'enum' and type(parameter['pressStep']) is int and
                1 <= parameter['pressStep'] < len(labels) <= 255,
                'A press step is {"pressStep": n} on an enum, n from 1 to its choices less one')
    if toggle:
        require(parameter['toggle'] is True and parameter['display'] == 'enum' and
                len(parameter['mapping'].get('labels', ())) == 2 and parameter['default'] in (0, 1),
                'A toggle is {"toggle": true} on a two-choice enum defaulting to 0 or 1')
    if named:
        require(type(parameter['control']) is int and 0 <= parameter['control'] < SYNTH_POSITIONS,
                'An alternate parameter names its control position 0..3')
    identifier(parameter['id']); control_label(parameter['label'])
    number(parameter['default'], 0, 1, 'normalized default')
    require(parameter['display'] in DISPLAY_FORMATS, 'Unsupported display format')
    require(parameter['display'] != 'division' or parameter['mapping'] == {'kind': 'linear', 'minimum': 0, 'maximum': 1},
            'A division control maps linearly from 0 to 1')
    mapping = parameter['mapping']
    require(isinstance(mapping, dict), 'Invalid mapping')
    kind = mapping.get('kind')
    require((parameter['display'] == 'enum') == (kind == 'enum'), 'Enum mapping/display must agree')
    if kind == 'enum':
        keys(mapping, ('kind', 'labels'), 'enum mapping')
        labels = mapping['labels']
        require(isinstance(labels, list) and 2 <= len(labels) <= 256 and
                all(isinstance(s, str) and re.fullmatch(r'[A-Za-z0-9 .:*+_-]{1,15}', s) for s in labels) and
                len(set(labels)) == len(labels) and parameter['display'] == 'enum', 'Invalid enum labels')
    elif kind == 'linear':
        keys(mapping, ('kind', 'minimum', 'maximum'), 'linear mapping')
        number(mapping['minimum'], -1e9, 1e9, 'mapping minimum')
        number(mapping['maximum'], -1e9, 1e9, 'mapping maximum')
        require(mapping['minimum'] < mapping['maximum'], 'Linear mapping must increase')
    elif kind == 'anchors':
        # Two anchors are a linear mapping; declare those as linear.
        keys(mapping, ('kind', 'values'), 'anchor mapping')
        anchors = mapping['values']
        require(isinstance(anchors, list) and 3 <= len(anchors) <= 256, 'Anchors need 3..256 values; use linear for two')
        for anchor in anchors: number(anchor, -1e9, 1e9, 'anchor')
        require(all(a < b for a, b in zip(anchors, anchors[1:])), 'Anchors must increase')
    elif kind == 'power':
        keys(mapping, ('kind', 'maximum', 'exponent'), 'power mapping')
        number(mapping['maximum'], 0, 1e9, 'mapping maximum')
        number(mapping['exponent'], 0.01, 32, 'mapping exponent')
        require(mapping['exponent'] != 1, 'A power mapping with exponent 1 is linear')
    elif kind == 'exponential':
        keys(mapping, ('kind', 'minimum', 'maximum'), 'exponential mapping')
        number(mapping['minimum'], 1e-9, 1e9, 'mapping minimum')
        number(mapping['maximum'], mapping['minimum'], 1e9, 'mapping maximum')
    else:
        raise ValueError('Unsupported mapping kind')
