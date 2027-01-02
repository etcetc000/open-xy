"""Open-XY machines / discovery."""
from dataclasses import replace
import json
import os
import re
import sys
from pathlib import Path
from .. import roles, track_stage, voice_heap
from ..definitions import (
    AUDIO_SDK, AUDIO_SDK_KEYS, DEVICE_IDENTITY_SDK, DRUM_KIT_CONTROLS, EXTENDED_SCREENS_SDK,
    EXTENDED_SDK, KIT_CONTROLS_SDK, NOTE_SOURCE_SDK, OUTPUT_GAIN_SDK, PLAYER_BUTTONS_SDK,
    PLAYER_LIFECYCLE_OPTIONS, PLAYER_LIFECYCLE_SDK, PLAYER_LOOP_SDK, PLAYER_PROJECT_STATE_SDK,
    PLAYER_TIMED_STEP_SDK, PLAYER_TURNS_SDK, ROM_FLOAT_SDK, SDK_1_25, SDK_1_2_TEXTS, SDK_1_6_TEXTS,
    SDK_1_7_NODES, STOCK_VOICES, TONE_PITCH_SDK, TRACK_ENVELOPE_SDK, TRACK_INSTRUMENT_SDK,
    extended_display, paged, shift_parameters, stock_name, synth_shift, validate_definition
)
from ..formats import require
from ..how_to import read_how_to
from ..pipeline import config
from .model import FIELDS, ICON, Machine, SAMPLE_BASES, _WARNED_RELEASE, implementation_kind
from .versions import IDLE_SDK, MACHINE_TITLE_SDK, PLAYER_DRAWING_SDK, require_sdk, sdk_version


def relative_path(value):
    """A path inside a folder, written with forward slashes: no '..' and no root."""
    return (isinstance(value, str) and re.fullmatch(r'[A-Za-z0-9_./-]+', value) is not None and
            '..' not in value.split('/') and not value.startswith('/'))


def _relative(machine_root, value):
    require(relative_path(value), 'Invalid machine path: ' + str(value))
    path = (machine_root / value).resolve()
    require(path.is_relative_to(machine_root.resolve()) and path.exists(), 'Missing machine path: ' + value)
    return value


# A grayscale design's own display headers (SDK 1.45): at most this many files, each this large.
GRAYSCALE_HEADERS = 64
GRAYSCALE_HEADER_BYTES = 4 * 1024 * 1024
GRAYSCALE_HEADER_SUFFIXES = ('.h', '.hpp', '.inc')


def graphics_variant(record):
    """The optional grayscale design machine.json declares, as (artwork path, include folder or None), or
    (None, None): `"graphics": {"grayscale": "<artwork>"}`, or `"graphics": {"grayscale": {"artwork": "<artwork>",
    "include": "<folder>"}}`, whose folder holds the design's own versions of the machine's headers
    (grayscale_headers). A synth (sdk 1.5) or an effect (sdk 1.7) may declare one as before; from SDK 1.45 a drum kit,
    sample engine or note player with its own drawn page may too, and any of them the object form. Those need no
    newer `sdk`: an SDK before 1.45 refuses the declaration, and the machine keeps its own SDK's rules."""
    if 'graphics' not in record:
        return None, None
    kind = implementation_kind(record.get('kind'))
    graphics = record['graphics']
    require(kind in roles.KINDS and isinstance(graphics, dict) and set(graphics) == {'grayscale'},
            'graphics declares exactly one grayscale design, {"grayscale": ...}, on a synth, effect, drum kit, '
            'sample engine or note player with its own drawn page')
    value, include = graphics['grayscale'], None
    if isinstance(value, dict):
        require(set(value) <= {'artwork', 'include'} and 'artwork' in value,
                'graphics.grayscale is a path, or {"artwork": path, "include": folder}')
        value, include = value['artwork'], value.get('include')
        require(include is None or (isinstance(include, str) and relative_path(include) and
                                    include.strip('/') == include and include != '.'),
                'graphics.grayscale.include names a folder inside the machine')
    if kind in ('synth', 'effect'):
        require_sdk(sdk_version(record.get('sdk')), (1, 7) if kind == 'effect' else (1, 5), 'Developer grayscale artwork')
    require(isinstance(value, str) and relative_path(value) and value.endswith('.svg.fragment') and
            value != 'panel.svg.fragment', 'graphics.grayscale names a separate local .svg.fragment file')
    return value, include


def graphics_path(record):
    """The optional grayscale artwork path (graphics_variant)."""
    return graphics_variant(record)[0]


def grayscale_headers(root, include):
    """A grayscale design's own headers: {path relative to the machine: file}. The include folder mirrors the
    machine's folder: each file in it, at its path below the folder, takes the place of the machine's header at
    that path when the grayscale build compiles (tooling.native.graphics_objects). Only headers, each replacing
    one the machine has outside the folder; sources, definition.json, presets and resources stay shared."""
    root = Path(root)
    folder = root / include
    require(folder.resolve() == folder.absolute() and folder.is_dir(),
            'Missing or redirected grayscale header folder: ' + include)
    files = {}
    for path in sorted(folder.rglob('*')):
        if path.is_dir():
            continue
        relative = path.relative_to(folder).as_posix()
        target = root / relative
        require(path.resolve() == path.absolute() and path.suffix in GRAYSCALE_HEADER_SUFFIXES and
                0 < path.stat().st_size <= GRAYSCALE_HEADER_BYTES,
                f'{include}/{relative}: a grayscale header is a .h, .hpp or .inc file of at most '
                f'{GRAYSCALE_HEADER_BYTES // (1024 * 1024)} MiB')
        require(not target.resolve().is_relative_to(folder.resolve()) and target.is_file() and
                target.resolve() == target.absolute(),
                f'{include}/{relative} replaces no header of the machine: put it at the path of the header it replaces')
        files[relative] = path
    require(0 < len(files) <= GRAYSCALE_HEADERS,
            f'{include}: a grayscale header folder holds 1 to {GRAYSCALE_HEADERS} headers')
    return files


WINDOWS = os.name == 'nt'


def long_path(path):
    """An absolute path with any Windows 8.3 short names written out in full.

    Hosted Windows runners give TEMP as C:\\Users\\RUNNER~1\\..., which
    resolve() spells C:\\Users\\runneradmin\\..., so the redirect checks that
    compare a path with its resolution refused every folder made there. Unlike
    resolve(), GetLongPathNameW follows no link or junction, so those checks
    still catch a real redirect. Elsewhere this is os.path.abspath.
    """
    from . import WINDOWS
    path = os.path.abspath(path)
    if WINDOWS:
        import ctypes
        expand = ctypes.windll.kernel32.GetLongPathNameW
        size = expand(path, None, 0)  # 0 when the path doesn't exist yet: keep it as given
        if size:
            buffer = ctypes.create_unicode_buffer(size)
            if expand(path, buffer, size):
                path = buffer.value
    return Path(path)


def machine_at(root, identity=None):
    """The machine in a folder; its definition names it."""
    from . import (
        check_player_steps, defines_running, read_native, read_presets, read_samples,
        reads_device_identity, reads_sample_overview, reads_track_instrument, requested_numbers,
        sample_path
    )
    root = long_path(root)
    path = root / 'machine.json'
    require(path.is_file() and path.resolve() == path.absolute() and root.resolve() == root,
            'Unknown or redirected machine: ' + str(identity or root))
    value = json.loads(path.read_text(encoding='utf-8'))
    from ..local_platform import declarations
    declarations(root, value)
    if identity is None:
        source = root / 'definition.json'
        try:
            named = json.loads(source.read_text(encoding='utf-8'))
        except json.JSONDecodeError as error:
            raise ValueError(f'{source}:{error.lineno}: /: {error.msg}. Fix the JSON syntax') from error
        identity = named.get('id') if isinstance(named, dict) else None
        stock_name(identity)
    require(isinstance(value, dict) and value.get('schema') == 1 and
            set(value) <= FIELDS | {'platformExtensions'},
            'Unexpected machine.json fields: ' + identity)
    version = sdk_version(value.get('sdk'))
    declared = roles.manifest(value, version)
    from ..definition_v2 import read as read_definition
    definition = read_definition(root / 'definition.json', declared, sdk=version)
    kind = implementation_kind(declared)
    if kind == 'drum':
        require_sdk(version, (1, 8), 'A synthesis drum kit')
    require(isinstance(value.get('description'), str) and 0 < len(value['description']) <= 160,
            'Machine needs a short description')
    sources = tuple(_relative(root, s) for s in value.get('sources', ()))
    includes = tuple(_relative(root, s) for s in value.get('includes', ()))
    require(all(s.endswith(('.cc', '.cpp')) for s in sources), 'Extra sources must be C++ translation units')
    icon = value.get('icon', '')
    require(icon == '' or isinstance(icon, str) and ICON.fullmatch(icon), 'icon is SVG path data')
    if kind == 'drum' and any(definition['resources'].get(k) for k in ('padMix', 'padControls')):
        # One gate for a kit's per-key mixer: pan, level, pad controls and sends.
        require_sdk(version, (1, 10), "A drum kit's per-key mixer (padMix, padControls)")
    # trackEnvelope's own gate first: its 1.44 is the version such a kit needs.
    # The declaration itself, even as 0, as the other 1.44 options.
    if kind == 'drum' and 'trackEnvelope' in definition['resources']:
        require_sdk(version, TRACK_ENVELOPE_SDK, "A drum kit's track envelope (trackEnvelope)")
    if kind == 'drum' and any(definition['resources'].get(k) for k in DRUM_KIT_CONTROLS):
        require_sdk(version, KIT_CONTROLS_SDK, 'The drum-kit controls (padVolume, padRandom, ampEnvelope; trackEnvelope from 1.44)')
    if definition['resources'].get('parameterEdit'):
        require_sdk(version, (1, 21), 'Per-model drum value editing (parameterEdit)')
    if definition['resources'].get('modelEdit'):
        require_sdk(version, SDK_1_25, 'Drum value editing across models (modelEdit)')
    # A player's lifecycle options (SDK 1.38): the declarations themselves, even as 0.
    if kind == 'player' and any(k in definition['resources'] for k in PLAYER_LIFECYCLE_OPTIONS):
        require_sdk(version, PLAYER_LIFECYCLE_SDK, "A note player's lifecycle (controlUpdates, lifecycle, saveShift)")
    # running() keeps a player stepping only with lifecycle: without it the SDK would never ask.
    require(kind != 'player' or definition['resources'].get('lifecycle', 0) == 1 or not defines_running(root),
            'A note player defining running(const State&) declares resources.lifecycle (SDK %d.%d)' % PLAYER_LIFECYCLE_SDK)
    # step() (SDK 1.42) runs only in its one form, only with lifecycle; before 1.42 the SDK never calls
    # it, so a player's own step is its own business there.
    timed_step = (kind == 'player' and version >= PLAYER_TIMED_STEP_SDK and
                  check_player_steps(root, definition['id'], definition['resources'].get('lifecycle', 0) == 1))
    from .features import machine_features
    experimental = machine_features(value, version, definition, timed_step)
    # A player's Shift buttons (SDK 1.39): the declaration itself.
    if kind == 'player' and 'shiftButtons' in definition['resources']:
        require_sdk(version, PLAYER_BUTTONS_SDK, "A note player's Shift buttons (shiftButtons)")
    # A player's device-wide state (SDK 1.44): the declaration itself, even as 0.
    if kind == 'player' and 'globalState' in definition['resources']:
        require_sdk(version, PLAYER_LOOP_SDK, "A note player's device-wide state (globalState)")
    # A player that keeps running after a reset (SDK 1.44): the declaration itself, even as 0.
    if kind == 'player' and 'playerUiClock' in definition['resources']:
        require_sdk(version, (2, 1), "A player's UI clock (playerUiClock)")
    if kind == 'player' and 'heldRootUpdates' in definition['resources']:
        require_sdk(version, (2, 0), "A player's heldRootUpdates")
    if kind == 'player' and 'runAfterReset' in definition['resources']:
        require_sdk(version, PLAYER_LOOP_SDK, "A note player that keeps running after a reset (runAfterReset)")
        require(not definition['resources'].get('runAfterReset') or defines_running(root),
                'runAfterReset needs running(const State&): it is what keeps the player stepping')
    # A player's note source and tone pitch (SDK 1.46): the declaration itself, even as 0.
    if kind == 'player' and 'noteSource' in definition['resources']:
        require_sdk(version, NOTE_SOURCE_SDK, "A note player's note source (noteSource)")
    if kind in ('player', 'drum') and 'tonePitch' in definition['resources']:
        require_sdk(version, TONE_PITCH_SDK, "A note player's or drum kit's tone pitch (tonePitch)")
    # A player's encoder turns (SDK 1.44): the declaration itself, even as 0.
    if kind == 'player' and 'encoderTurns' in definition['resources']:
        require_sdk(version, PLAYER_TURNS_SDK, "A note player's encoder turns (encoderTurns)")
    # A player's project state room (SDK 1.44): the declaration itself.
    if kind == 'player' and 'projectStateBytes' in definition['resources']:
        require_sdk(version, PLAYER_TURNS_SDK, "A note player's project state room (projectStateBytes)")
    if kind == 'player' and 'stateExtraBytes' in definition['resources']:
        require_sdk(version, PLAYER_TURNS_SDK, "A note player's extra state (stateExtraBytes)")
    # A player's pattern loop (SDK 1.44): the declaration itself, even as 0.
    if kind == 'player' and 'patternLoop' in definition['resources']:
        require_sdk(version, PLAYER_LOOP_SDK, "A note player's pattern loop (patternLoop)")
    # A player's project state (SDK 1.41): the declaration itself, even as 0.
    if kind == 'player' and 'projectState' in definition['resources']:
        require_sdk(version, PLAYER_PROJECT_STATE_SDK, "A note player's project state (projectState)")
    # The declaration itself, even as 0, needs 1.31.
    if 'trackInstrument' in definition['resources']:
        require_sdk(version, TRACK_INSTRUMENT_SDK, "A note player's track instrument (trackInstrument)")
    # Only a set flag needs 1.12: an explicit 0 is the mono, callback-free default.
    if kind == 'synth' and any(definition['resources'].get(k) for k in ('stereoOutput', 'releaseCallback')):
        require_sdk(version, (1, 12), 'Stereo synth output and voice release callbacks (stereoOutput, releaseCallback)')
    if 'padReleaseMask' in definition['resources']:
        require_sdk(version, (2, 0), 'Pad encoder release events (padReleaseMask)')
    if 'extraShiftPresses' in definition['resources']:
        require_sdk(version, (2, 0), 'Extra sample encoder presses (extraShiftPresses)')
    if definition['resources'].get('sliceTiming'):
        require_sdk(version, (1, 7), 'A sample slicing clock (sliceTiming)')
    if 'bufferBytes' in definition['resources']:
        require_sdk(version, (1, 2), 'An effect buffer (bufferBytes)')
    if kind == 'synth' and 'transport' in definition['resources']:
        require_sdk(version, (2, 0), 'Synth transport')
    elif definition['resources'].get('transport'):
        require_sdk(version, (1, 2), "An effect's tempo (transport)")
    if definition['resources'].get('busShift'):
        require_sdk(version, (1, 16), "An effect's bus shift (busShift)")
    if 'tailFrames' in definition['resources']:
        require_sdk(version, IDLE_SDK, "An effect's declared tail (tailFrames)")
    if 'trackStage' in definition['resources']:
        require_sdk(version, track_stage.TRACK_STAGE_SDK, "A synth's track stage (trackStage)")
        if 'audio' in definition['resources']['trackStage']:
            require_sdk(version, AUDIO_SDK, "A track stage's audio snapshots (trackStage audio)")
    if 'deviceIdentity' in definition['resources']:
        require_sdk(version, DEVICE_IDENTITY_SDK, 'The device identity (deviceIdentity)')
    if 'romFloat' in definition['resources']:
        require_sdk(version, ROM_FLOAT_SDK, 'ROM float (romFloat)')
    # The declaration itself, even as 0, needs 1.47.
    if 'outputGainDb' in definition['resources']:
        require_sdk(version, OUTPUT_GAIN_SDK, 'An output gain (outputGainDb)')
    if any(p['display'] == 'division' for p in definition['parameters']):
        require_sdk(version, (1, 2), 'A division control')
    if kind == 'sample' and definition['resources']['voiceCapacity'] < STOCK_VOICES:
        require_sdk(version, (1, 17), 'A sample engine with fewer than 256 voices (voiceCapacity)')
    if kind == 'sample' and 'display' in definition['resources']:
        require_sdk(version, (1, 8), "A sample engine's own screen (resources.display)")
    if 'stockShift' in definition['resources']:
        require_sdk(version, (1, 10), "Shift for the stock sampler page's controls (stockShift)")
    if paged(definition):
        require_sdk(version, (1, 3), 'A press that switches the page ("press": "page")')
        if len(definition['parameters']) < 8:
            require_sdk(version, (1, 4), 'A partially filled second page')
    if 'hidePages' in definition:
        require_sdk(version, (1, 9), 'Hidden stock pages ("hidePages")')
    if kind == 'effect' and paged(definition):
        require_sdk(version, (1, 7), 'An effect whose press switches the page ("press": "page")')
    if kind == 'player' and paged(definition):
        require_sdk(version, (1, 16), 'A note player whose press switches the page ("press": "page")')
    if kind == 'player' and definition.get('press') == 'click':
        require_sdk(version, (1, 16), 'A note player whose presses are only its clicks ("press": "click")')
    if shift_parameters(definition) and kind == 'player':
        require_sdk(version, (1, 16), 'A player\'s shift row ("shift")')
    if shift_parameters(definition):
        require_sdk(version, (1, 7), 'An effect\'s shift row ("shift")')
    if synth_shift(definition):
        require_sdk(version, (1, 13), 'A synth\'s Shift row ("shift")')
    if definition['resources'].get('display', {}).get('largeTexts'):
        require_sdk(version, (2, 1), 'Large note player text budget (largeTexts)')
    if kind == 'synth' and definition['resources']['display']['texts'] > SDK_1_2_TEXTS:
        require_sdk(version, (1, 3), 'More than %d display text slots' % SDK_1_2_TEXTS)
    if 'display' in definition['resources'] and definition['resources']['display']['texts'] > SDK_1_6_TEXTS:
        require_sdk(version, (1, 7), 'More than %d display text slots' % SDK_1_6_TEXTS)
    if 'display' in definition['resources'] and extended_display(definition['resources']['display']):
        require_sdk(version, EXTENDED_SDK, 'Extended drawing (docs/display.md#extended-drawing)')
        if kind in ('drum', 'player'):
            require_sdk(version, EXTENDED_SCREENS_SDK, "Extended drawing on a drum kit's screen or a note player's page")
    if any(k in definition['resources'].get('display', {}) for k in AUDIO_SDK_KEYS):
        require_sdk(version, AUDIO_SDK, "Glyph atlases, a screen's own audio and output levels (docs/display.md)")
    if definition['resources'].get('display', {}).get('nodes', 0) > SDK_1_7_NODES:
        require_sdk(version, (1, 8), 'More than %d display nodes' % SDK_1_7_NODES)
    require(definition['id'] == identity, 'Machine directory and definition identity disagree')
    grayscale, grayscale_include = graphics_variant(value)
    require(not grayscale or kind == 'synth' or 'display' in definition['resources'],
            'Grayscale artwork on an effect, drum kit, sample engine or note player needs its own drawn page '
            '(resources.display)')
    # After the feature checks, which name the SDK version each feature needs.
    requested = requested_numbers(config()['identities'], kind, value, version,
                                  'drawing' if 'display' in definition['resources'] else 'stock')
    dry_parameter = None
    if 'dryParameter' in value:
        require(kind == 'effect' and isinstance(value['dryParameter'], str),
                'dryParameter names a normalized control on an effect')
        matches = [i for i, p in enumerate(definition['parameters']) if p['id'] == value['dryParameter']]
        require(len(matches) == 1, 'dryParameter must name a declared control')
        dry_parameter = matches[0]
        require(definition['parameters'][dry_parameter]['mapping'] ==
                dict(kind='linear', minimum=0, maximum=1), 'dryParameter must map linearly from 0 to 1')
    # A fixed source dry instead: 0 takes a sent track's dry wholly into the
    # effect at full send, as an effect inline would.
    dry_level = None
    if 'dryLevel' in value:
        require_sdk(version, (1, 7), 'A fixed source dry ("dryLevel")')
        level = value['dryLevel']
        require(kind == 'effect' and 'dryParameter' not in value and type(level) in (int, float) and 0 <= level <= 1,
                'dryLevel is a number from 0 to 1 on an effect without dryParameter')
        dry_level = round(level * 0x7fffffff)
    # A synth or drum kit draws its own screen, and so may an effect (SDK 1.7), a sample
    # engine (SDK 1.8) or a note player (SDK 1.26); other sample engines and effects use
    # a stock page, and other players the SDK's dot page.
    drawn = kind in ('synth', 'drum') or 'display' in definition['resources']
    display = 'drawing' if drawn else 'player' if kind == 'player' else 'stock'
    if version[0] == 2 and display == 'player':
        require(definition.get('schema') == 2, 'SDK 2.x player captions require schema 2 descriptors')
    if kind == 'effect' and display == 'drawing':
        require_sdk(version, (1, 7), "An effect's own page (resources.display)")
    if kind == 'player' and display == 'drawing':
        require_sdk(version, PLAYER_DRAWING_SDK, "A note player's own drawn page (resources.display)")
        require((root / 'display.cpp').is_file() and (root / 'display.h').is_file(),
                'A player that draws its own page supplies display.h and display.cpp')
    if reads_sample_overview(root):
        require_sdk(version, (1, 8), 'A sample overview (opxy/sample_overview.hpp)')
        require(kind == 'sample' and display == 'drawing', "Only a sample engine's own screen reads a sample overview")
    if reads_sample_overview(root, 'synth_shift'):
        require_sdk(version, (1, 13), "A synth's Shift row on its display (opxy/synth_shift.hpp)")
        require(synth_shift(definition), 'Only a synth with a Shift row ("shift") reads opxy/synth_shift.hpp')
    if reads_sample_overview(root, 'control_interaction'):
        require_sdk(version, EXTENDED_SDK, 'The last control touched (opxy/control_interaction.hpp)')
        require(kind == 'synth', "Only a synth's own screen reads opxy/control_interaction.hpp")
    # From SDK 1.31 Controls.instrument exists only for a player declaring it (opxy/player.hpp); a
    # player declaring SDK 1.25 to 1.30 has it as before (adapters.player_instrument).
    require(kind != 'player' or version < TRACK_INSTRUMENT_SDK or definition['resources'].get('trackInstrument', 0) == 1 or
            not reads_track_instrument(root),
            "A note player reading its track's instrument (Controls.instrument) declares resources.trackInstrument "
            '(SDK %d.%d)' % TRACK_INSTRUMENT_SDK)
    if reads_sample_overview(root, 'sample_kernel'):
        require_sdk(version, (1, 17), 'The sample kernel (opxy/sample_kernel.hpp)')
    if reads_sample_overview(root, 'system/DeviceSeed'):
        require(definition['resources'].get('deviceSeed') == 1,
                'A machine using opxy/system/DeviceSeed.hpp must declare deviceSeed')
    # Only a firmware with a machine declaring it links the identity's device code.
    if reads_sample_overview(root, 'device_identity') or reads_device_identity(root):
        require(definition['resources'].get('deviceIdentity', 0) == 1,
                'A machine that includes opxy/device_identity.hpp declares "deviceIdentity": 1 in its resources')
    native = read_native(root, identity)
    # The native plan compiles extra translation units only into synths.
    if kind not in ('synth', 'drum'):
        require(not sources and not includes,
                'Sample engines, effects and players compile one sample.cpp, fx.cpp or player.cpp '
                '(and an effect or a drawing player its display.cpp)')
    # Pad settings live in the stock drum page's pad records, whose fade the SDK then owns.
    if kind == 'sample' and definition['resources'].get('padSettings', 0):
        require(requested['page'] == SAMPLE_BASES['drumSampler'],
                'Pad settings and drum controls need the drum sampler base ("base": "drumSampler")')
    if 'trackControl' in definition['resources']:
        require_sdk(version, (1, 9), 'Track control (trackControl)')
        if definition['resources']['trackControl'].get('inputNotes'):
            require_sdk(version, (1, 37), 'Track control live input (inputNotes)')
        require((root / 'control.cpp').is_file(), 'A synth with track control supplies control.cpp')
    defaults = value.get('presetDefaults', {})
    require(isinstance(defaults, dict) and set(defaults) <= {'amp', 'volume'}, 'Invalid preset defaults')
    require('volume' not in defaults or (type(defaults['volume']) is int and 0 <= defaults['volume'] <= 32767),
            'Invalid preset volume default')
    amp = defaults.get('amp', {})
    require(isinstance(amp, dict) and set(amp) <= {'attack', 'decay', 'release', 'sustain'} and
            all(type(v) is int and 0 <= v <= 32767 for v in amp.values()), 'Invalid preset amp defaults')
    # A trackEnvelope kit's init preset is its envelope: the shared template's release (32767, the page's shortest)
    # would cut every hit at note-off, so the kit names its release (0 lets hits play out).
    require(not (kind == 'drum' and definition['resources'].get('trackEnvelope')) or 'release' in amp,
            'A trackEnvelope kit sets presetDefaults.amp.release (0: a note-off lets each hit play out)')
    samples = None
    if 'samples' in value:
        require_sdk(version, (1, 10), "A sample engine's own samples (samples)")
        # The sampler plays one sample on every key. The drum sampler's 24 pad regions also
        # save a play mode and a choke group, which these checks don't cover yet.
        require(kind == 'sample' and value.get('base') == 'sampler' and isinstance(value['samples'], str),
                'samples names the sample folder of a sample engine forking the sampler ("base": "sampler")')
        samples = read_samples(root, value['samples'])
    presets = None
    if 'presets' in value:
        require_sdk(version, (1, 3), "A machine's own presets")
        require(isinstance(value['presets'], str), 'presets names an instrument preset folder')
        presets = read_presets(root, value['presets'], identity, samples, shift=bool(synth_shift(definition)), kind=kind,
                               pad_mix=kind == 'drum' and bool(definition['resources'].get('padMix', 0)))
        if kind == 'drum' and any(preset['regions'] for preset in presets.values()):
            require_sdk(version, (1, 21), 'Sample-free drum-kit preset records')
        if kind == 'drum' and definition['resources'].get('trackEnvelope'):
            # Allowed (a kit may want note-offs to cut), but rarely meant: the template's release.
            cutting = sorted(name for name, preset in presets.items()
                             if preset.get('envelope', {}).get('amp', {}).get('release') == 32767)
            if cutting and (identity, tuple(cutting)) not in _WARNED_RELEASE:
                _WARNED_RELEASE.add((identity, tuple(cutting)))   # once a process per kit and set of such presets
                print(f'{identity}: preset(s) {", ".join(cutting)} keep amp release 32767, the shortest: with trackEnvelope '
                      'every hit is cut at its note-off (0 lets hits play out)', file=sys.stderr)
    if samples:
        # Every sample is there for a preset: one no preset loads only takes up the player's storage.
        loaded = {region['sample'] for preset in (presets or {}).values() for region in preset['regions']}
        unused = [name for name in samples if sample_path(identity, name) not in loaded]
        require(not unused, 'Each of a machine\'s own samples is loaded by one of its presets ("presets"); '
                'none loads ' + ', '.join(unused))
    if grayscale:
        path = root / grayscale
        from ..svg_safety import ARTWORK_LIMIT
        require(path.resolve() == path and path.is_file() and 0 < path.stat().st_size <= ARTWORK_LIMIT,
                'Missing, redirected or oversized grayscale artwork: ' + grayscale)
        if grayscale_include:
            grayscale_headers(root, grayscale_include)
    title = value.get('title', definition['name'])
    if 'title' in value:
        require_sdk(version, MACHINE_TITLE_SDK, 'A builder title (title)')
        require(isinstance(title, str) and 0 < len(title) <= 40 and title == title.strip() and title.isprintable(),
                'title is the builder\'s name for the machine: 1 to 40 printable characters, no surrounding spaces')
    result = Machine(id=identity, kind=kind, name=definition['name'], description=value['description'],
                   display=display, sources=sources, includes=includes,
                   definition=definition,
                   identity=requested, preset_defaults=defaults,
                   root=root, icon=icon, dry_parameter=dry_parameter, dry_level=dry_level, presets=presets, samples=samples,
                   grayscale=grayscale, grayscale_include=grayscale_include, native=native, sdk=version,
                   title=title, experimental=experimental, manifest_kind=declared, how_to=read_how_to(root))
    if 'modules' in value:
        from .. import machine_modules
        from ..native import own_unit_defines
        # Capture the SDK contract before adding the module namespace bindings.
        contract = own_unit_defines(result) if version[0] == 2 else ()
        modules = machine_modules.read(root, value['modules'], sources, sdk_defines=contract)
        result = replace(result, modules=modules)
    if grayscale:
        from ..native import validate_panel
        validate_panel(result)
    return result


def read_collection(path=None, extra=(), extensions=()):
    """A collection file's entries, resolved: each machine's absolute folder
    ({"path": ...}) and each extension's ({"extension": ...}), relative to the
    file. Machine folders in `extra` and extension folders in `extensions` follow.

    A collection may also name a file a build capability reads (COLLECTION_INPUTS,
    docs/cpu-capabilities.md): {"hot_code": "<plan>"}, relative to it, which the build
    reads only with that capability on."""
    entries = []
    if path is not None:
        path = Path(path)
        value = json.loads(path.read_text(encoding='utf-8'))
        require(isinstance(value, dict) and {'schema', 'machines'} <= set(value) <=
                {'schema', 'machines', 'extensions', *COLLECTION_INPUTS}
                and value['schema'] == 1 and isinstance(value['machines'], list) and
                isinstance(value.get('extensions', []), list), 'Unsupported collection file: ' + str(path))
        for kind, key in (('machines', 'path'), ('extensions', 'extension')):
            for entry in value.get(kind, []):
                require(isinstance(entry, dict) and set(entry) == {'path'} and isinstance(entry['path'], str),
                        'Collection entries are {"path": ...}, the SDK\'s own extensions (extensions/cpu) included')
                entries.append({key: str((path.parent / entry['path']).resolve())})
        for key in COLLECTION_INPUTS:
            if key in value:
                require(isinstance(value[key], str) and (path.parent / value[key]).is_file(),
                        f'A collection names its {key} file beside it: {value[key]}')
                entries.append({key: str((path.parent / value[key]).resolve())})
    return (entries + [{'path': str(Path(folder).resolve())} for folder in extra] +
            [{'extension': str(Path(folder).resolve())} for folder in extensions])


# Files a collection names for a build capability: the hot-code plan (tooling/hot_code.py,
# docs/cpu-capabilities.md#hot_code).
COLLECTION_INPUTS = ('hot_code',)


def collection(entries=None, layout=None, *, allow_empty=False, loadable=()):
    """Machines in firmware order, with their numbers in the layout: the order sets
    startup, catalog and link layout, never numbers. Entries come from read_collection.
    `loadable`: the IDs the build loads from files, whose voices never take the stock heap."""
    from . import assign_numbers, check_kept_room, check_players_part
    entries = entries or []
    require(allow_empty or any('path' in e or 'extension' in e for e in entries),
            'Collection needs machines or extensions: pass --machine <folder>, --extension <folder>, '
            'or --collection local/catalog/collection.json after python sdk.py catalog fetch')
    machines = [machine_at(e['path']) for e in entries if 'path' in e]
    identities = [m.id for m in machines]
    require(len(set(identities)) == len(identities), 'Collection needs distinct machines')
    machines, _numbers = assign_numbers(machines, layout)
    engines = [m.identity['engine'] for m in machines if 'engine' in m.identity]
    effects = [m.identity['effect'] for m in machines if 'effect' in m.identity]
    pages = [m.identity['page'] for m in machines if m.display != 'stock']
    require(len(set(engines)) == len(engines) and len(set(effects)) == len(effects) and len(set(pages)) == len(pages),
            'Conflicting engine, effect or page ID')
    # Heap voices are reserved at boot, so their budget is checked here. Sample analyses
    # come and go: the device shares one allowance among them (SampleCache.cpp).
    voice_heap.check_budget([m for m in machines if m.id not in loadable])
    check_kept_room(machines)
    check_players_part(machines)
    return machines
