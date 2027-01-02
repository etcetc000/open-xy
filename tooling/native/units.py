"""Open-XY native / units."""
from pathlib import Path
from .. import (
    benchmark, data_moves, extensions, full_memory, hot_code, l2_loader, platform_files, roles, rom_float,
    startup_label
)
from ..adapters import (
    generate_registration_stock, generate_screen_order, kit_tone_pitch, model_edit, player_buttons,
    player_global_state, player_instrument, player_lifecycle, player_note_source,
    player_pattern_loop, player_project_bytes, player_project_state, player_run_after_reset,
    player_state_extra, player_tone_pitch, player_turns, track_control
)
from ..definitions import PLAYER_TIMED_STEP_SDK, shift_parameters
from ..firmware import active_services
from ..formats import require
from ..loadable import eligible, loader_source
from ..machines import site_features
from ..pipeline import ROOT, config, execute, read
from ..startup import generate as generate_startup
from .settings import (
    KERNEL_ASM, RUNTIME_ASM, RUNTIME_CXX, TEMPLATES, collection_inputs, extensions_of, loaded_modules,
    linked_extensions
)


# Build capabilities that choose an SDK unit's source (the registry's "units", docs/cpu-capabilities.md):
# in a build that selects the capability, the unit compiles from the file named here; in every other, from
# its plain source (RUNTIME_ASM, RUNTIME_CXX). The object keeps its name
# and its place in the link order. fast_helpers: the hand-written fill and copy (memory) and the divide
# steps (divide); the plain files are public's, and the host and browser preview never use these.
UNIT_SOURCES = {'fast_helpers': {'divide': 'sdk/platform/blackfin/divide_fast.s',
                                 'memory': 'sdk/platform/blackfin/MemoryFast.cpp'}}


def check_unit_sources():
    """UNIT_SOURCES names exactly the registry's unit capabilities and their units, each an SDK unit with
    a plain source (PLAIN_SOURCES) and an existing file."""
    from . import UNIT_SOURCES
    require({name: set(units) for name, units in extensions.unit_capabilities().items()} ==
            {name: set(units) for name, units in UNIT_SOURCES.items()} and
            all(unit in SDK_UNITS and unit in PLAIN_SOURCES and (ROOT / source).is_file() for units in UNIT_SOURCES.values()
                for unit, source in units.items()), 'The unit capabilities and their sources differ')


def unit_sources(machines, profile):
    """SDK unit -> the source a unit capability chooses for it in this build: only those whose
    capability the build selects (none otherwise)."""
    from . import UNIT_SOURCES, active_services, service_users
    services = active_services(profile, service_users(machines))
    return {unit: source for name, units in UNIT_SOURCES.items() if name in services for unit, source in units.items()}


# The plain source of each SDK unit a unit capability can choose another source for.
PLAIN_SOURCES = {'divide': RUNTIME_ASM, 'memory': RUNTIME_CXX}


def hot_code_on(machines, profile):
    """Whether a build runs the hot_code step and places its audio code (docs/cpu-capabilities.md#hot_code):
    an extension selects the capability and the collection names its plan (hot_code_offered)."""
    return hot_code_offered(machines, profile)


# The SDK's own CPU extension (extensions/cpu): it always builds hot code with the SDK's shipped plan (configuration).
CPU_EXTENSION = 'cpu'


def shipped_hot_code_plan(profile):
    """The SDK's own hot-code plan for this firmware (profiles/<firmware>-hot-code.json, as tooling/catalog.py
    HOT_CODE_PLAN names it for 1.2.1), or None when the SDK ships none for it: the cpu extension, and a collection
    that selects hot_code and names no plan, build with it (configuration)."""
    path = ROOT / 'profiles' / (profile['id'] + '-hot-code.json')
    return path if path.is_file() else None


def hot_code_offered(machines, profile):
    """Whether a collection offers hot_code: an extension selects the capability and the collection names its
    plan. Such a collection compiles every unit for it (HOT_CODE_DEFINE, HOT_CODE_ASM, -ffunction-sections for
    machines' own units), so one set of objects serves the builds with and without it (a browser kit links both);
    only the relink that places audio code and the step after the link run with it. Every other collection
    compiles as without the capability."""
    from . import active_services, service_users
    return (hot_code.SERVICE in active_services(profile, service_users(machines)) and
            hot_code.SERVICE in collection_inputs(machines))


def sdk_unit_defines(profile, machines):
    """The defines every SDK unit of a build compiles with (machines' own units take none of them): with
    HOT_CODE_DEFINE last in a collection offering hot_code (hot_code_offered), so a kit's objects are built as the
    native build's are."""
    # The drum-kit controls' calls: in a collection with such a kit, or a site that declares them (site_features).
    from . import active_services, service_users
    kit = 'kit_controls' in active_services(profile, service_users(machines)) or 'kit_controls' in site_features()
    defines = (KIT_CONTROLS_DEFINE,) if kit else ()
    from ..machines.features import RESIDENT_SERVICES, preset_namespace
    requested = set()
    for machine in machines:
        features = set(getattr(machine, 'experimental', ())).intersection(RESIDENT_SERVICES)
        if features:
            require(not eligible.loaded(machine), 'Controller services require a built-in controller')
            requested.update(features)
    if 'instrumentScreen' in requested:
        defines += ('-DOPXY_INSTRUMENT_SCREEN=1',)
    if 'instrumentInput' in requested:
        defines += ('-DOPXY_INSTRUMENT_INPUT=1',)
    resident = [m for m in machines if 'presetStorage' in getattr(m, 'experimental', ())]
    if resident:
        entries = ''.join(f"X({m.id},{len(preset_namespace(m.id))})" for m in resident)
        defines += ('-DOPXY_PRESET_STORAGE=1', '-DOPXY_RESIDENT_PRESETS(X)=' + entries)
    if 'performanceSources' in requested:
        hooks = [p.get('symbol') for p in profile.get('patches', ()) if p.get('service') == 'aux_performance']
        require(len(hooks) == 2 and set(hooks) == {'sdk_aux_midi_control', 'sdk_aux_pitch_contact'} and
                'performanceSources' in profile.get('services', {}).get('aux_performance', ()),
                'performanceSources requires the MIDI and pitch pad dispatch pair')
        defines += ('-DOPXY_PERFORMANCE_SOURCES=1', '-DOPXY_PERFORMANCE_MIDI=1', '-DOPXY_PERFORMANCE_PAD=1')
    if 'guardedEdits' in requested:
        defines += ('-DOPXY_GUARDED_EDITS=1',)
    if 'instrumentMapping' in requested:
        defines += ('-DOPXY_INSTRUMENT_MAPPING=1',)
    return (defines + sdk_defines(machines) + ((MASTER_SHARED_DEFINE,) if master_shared(machines) else ()) +
            ((HOT_CODE_DEFINE,) if hot_code_offered(machines, profile) else ()))


def sdk_assembler_flags(defines):
    """An SDK assembly unit's flags for a build whose SDK units take `defines`: HOT_CODE_ASM with HOT_CODE_DEFINE."""
    return HOT_CODE_ASM if HOT_CODE_DEFINE in defines else ()


def master_shared(machines):
    """Whether a collection has both Sample Studio and a master processor, as a loader base does for
    those in files: the shared handler then runs their master bus entries (MasterBus.cpp)."""
    found = extensions_of(machines)
    return is_loader_base(machines) or any(e.sample_studio for e in found) and any(e.master_processor is not None for e in found)


def compile_unit_source(gcc, tools, source, obj, defines):
    """SDK unit `obj` from `source` (an assembly .s or a C++ file of the repository), as every
    build compiles divide and memory, whichever source a unit capability chose."""
    from . import compile_cxx, execute, includes
    if source.endswith('.s'):
        return execute([tools['as'], '-mcpu=bf707', *sdk_assembler_flags(defines), '-I', ROOT, '-o', obj, ROOT / source])
    return compile_cxx(gcc['cxx'], tools['as'], source, obj, includes(), defines)


def unit_variants(directory, tools, compiler, profile, machines):
    """For a browser kit (tooling/browser_kit.py): each unit capability the collection's extensions
    declare -> 0 (a build without it: the plain sources) and 1 (a build with it: UNIT_SOURCES) ->
    {object name: bytes} of the units it chooses the source of, compiled and normalized as
    compile_collection compiles them for that build. Empty for a collection that declares none."""
    from . import UNIT_SOURCES, compiler_paths, no_truncated_relocations, normalize_object
    declared = {c for e in extensions_of(machines) for c in e.capabilities}
    gcc, defines = compiler_paths(compiler), sdk_unit_defines(profile, machines)
    variants = {}
    for name, units in UNIT_SOURCES.items():
        if name not in declared:
            continue
        for value in (0, 1):
            chosen = variants.setdefault(name, {}).setdefault(value, {})
            for unit, fast in units.items():
                obj = Path(directory) / name / str(value) / 'sdk' / (unit + '.o')
                obj.parent.mkdir(parents=True, exist_ok=True)
                compile_unit_source(gcc, tools, fast if value else PLAIN_SOURCES[unit], obj, defines)
                obj.write_bytes(normalize_object(read(obj)))
                no_truncated_relocations(tools, obj, unit)
                chosen['sdk/' + unit + '.o'] = read(obj)
    return variants


# Defined for every SDK unit of a build with a kit declaring the drum-kit controls
# (SDK 1.23): the shared drum units' calls into them (DrumKitControls.hpp). Every
# other build compiles those units as before.
KIT_CONTROLS_DEFINE = '-DOPXY_KIT_CONTROLS=1'
# Defined for every SDK unit of a collection with both Sample Studio and a master processor:
# the two name their master bus entries apart and MasterBus.cpp runs both. Every other
# build compiles those units as before.
MASTER_SHARED_DEFINE = '-DOPXY_MASTER_SHARED=1'
# Defined for the own units of a note player declaring resources.trackInstrument (SDK 1.31),
# or SDK 1.25 to 1.30, alone: its Controls.instrument (opxy/player.hpp), which the track_instrument service's
# unit gives it (TrackInstrument.cpp). No SDK unit, and no other machine's, compiles with it.
PLAYER_INSTRUMENT_DEFINE = '-DOPXY_PLAYER_INSTRUMENT=1'
# Defined for the own units of a note player declaring resources.shiftButtons (SDK 1.39):
# its Controls.shift_presses (opxy/player.hpp), which Players.hpp appends to its controls;
# the player_buttons service counts them (PlayerButtons.cpp). No SDK unit, and no other
# machine's, compiles with it.
PLAYER_BUTTONS_DEFINE = '-DOPXY_PLAYER_BUTTONS=1'
# Defined for the own units of a note player declaring resources.encoderTurns (SDK 1.44): its
# Controls.turns (opxy/player.hpp), which Players.hpp appends to its controls from the counts
# Players.cpp keeps for every player. No SDK unit, and no other machine's, compiles with it.
PLAYER_TURNS_DEFINE = '-DOPXY_PLAYER_TURNS=1'
# Defined for the own units of a note player declaring resources.noteSource (SDK 1.46): its
# Controls.note_source (opxy/player.hpp), which its press takes from the player_source service
# (player_source_hooks.s); and for one declaring resources.tonePitch: its Plan.offset, which the
# tone_pitch service (TonePitch.cpp) keeps with each tone and sends with its note. No SDK unit
# but the tone_pitch service's own, and no other machine's, compiles with them.
PLAYER_NOTE_SOURCE_DEFINE = '-DOPXY_PLAYER_NOTE_SOURCE=1'
PLAYER_TONE_PITCH_DEFINE = '-DOPXY_PLAYER_TONE_PITCH=1'
# Defined for every SDK unit of a build with a kit declaring modelEdit (SDK 1.25): the
# shared editor's call into its editor (DrumModelEdit.hpp). Every other build compiles
# those units as before.
MODEL_EDIT_DEFINE = '-DOPXY_MODEL_EDIT=1'
# Defined for every SDK unit, C++ and assembly, of a collection that offers hot_code (hot_code_offered: it
# names a plan): each reference SDK code makes to stock's L1 code is then one whole load
# (Stock.hpp stock_whole, `Pn = imm32` in assembly) that the step reads exactly. The same objects serve the
# builds with and without the step. Every other build compiles those units as before, so its image is the one
# without the capability.
HOT_CODE_DEFINE = '-DOPXY_HOT_CODE=1'
HOT_CODE_ASM = ('--defsym', 'OPXY_HOT_CODE=1')
# The l2_loader unit of a build with l2_wide: its second range (tooling/l2_loader.py arena, L2Loader.hpp kRanges).
L2_WIDE_DEFINE = '-DOPXY_L2_WIDE=1'
# The late-block counter (LateBlocks.hpp, docs/profiling.md#late-blocks-while-you-play): its service and user, and
# the define OutputSlack.cpp takes beside it to stamp each delivery.
LATE_BLOCKS = 'late_blocks'
LATE_BLOCKS_USER = 'lateBlocks'
LATE_BLOCKS_DEFINE = '-DOPXY_LATE_BLOCKS=1'
# A loader base (--loader-base): the startup loader (loadable/loadable.cpp.in), its records and every base
# service a machine of any kind can need from its file (LOADER_BASE_USERS), whichever machines the build names.
LOADABLE_BASE = 'loadable_base'
LOADER_BASE_USERS = ('loadable', 'trackControl', 'auxTrack', 'controlNotes', 'synthShift',
                     'audioTransport', 'trackStage',
                     'drum', 'padMix', 'playedPad', 'kitControls', 'ampEnvelope', 'trackEnvelope', 'kitTonePitch',
                     'sample',
                     'player', 'trackInstrument', 'lifecycle', 'projectState', 'noteSource', 'patternLoop', 'shiftButtons', 'tonePitch',
                     'motion', 'inputMonitor', 'live_input', 'master_filter', 'drumline_page',
                     'sampleStudio', 'romFloat', 'controlInteraction', 'deviceIdentity', 'tape', 'multi_lfo')


def lfo_built_in(machines):
    """Whether the build supplies the GUI room and turns Four LFOs on without a file."""
    return any('multi_lfo' in e.capabilities for e in extensions_of(machines))


def fast_lfo(machines, services):
    """The same fast audio unit for native links and the browser's CPU selection."""
    return ({'multi_lfo', data_moves.SERVICE, l2_loader.SERVICE, l2_loader.WIDE_SERVICE} <= set(services)
            and ('loadable' in services or lfo_built_in(machines)))


def is_loader_base(machines):
    """Whether this build was explicitly requested as a reusable --loader-base."""
    return bool(collection_inputs(machines).get(LOADABLE_BASE))


def has_loader(machines):
    """Whether this build includes the startup loader (a loader base, or anything --loadable)."""
    return is_loader_base(machines) or bool(loaded_modules(machines))


def built_in(machines):
    """The machines a build compiles into the base: all but those loaded from their files."""
    return [m for m in machines if not eligible.loaded(m)]


# The l2_loader unit of a profiling build with the mixed workload: its cache-aware placement and the workload's loads
# (L2Loader.hpp spread_place, L2Loader.cpp sdk_l2_mix_load), off except while the workload loads a group. Every other
# build compiles the loader without them.
L2_PLACEMENT_DEFINE = '-DOPXY_L2_PLACEMENT=1'
# The l2_loader and benchmark units of a build with l2_data (L2Data.hpp): the loader's data placement and the
# benchmark's report of where an effect run's buffer was. Every other build compiles them without it.
L2_DATA_DEFINE = '-DOPXY_L2_DATA=1'


def l2_data_unit(folder, machines):
    """A build with l2_data: its loader unit, the effects' buffer table (each effect declaring bufferBytes, by its
    number: its `<prefix>_fx_id` symbol, weak so an effect a link leaves out names 0) and then L2Loader.cpp."""
    effects = [m for m in machines if m.kind == 'effect' and m.definition['resources'].get('bufferBytes')]
    lines = ['// Generated: the l2_data capability\'s effect buffers, then the on-chip loader (tooling/native.py l2_data_unit).',
             '#include "L2Loader.hpp"', 'extern "C" {']
    lines += [f'extern const char {m.prefix}_fx_id[] __asm__("{m.prefix}_fx_id") __attribute__((weak));' for m in effects]
    lines += ['}', 'namespace {',
              'const opxy::platform::l2_loader::data::Effect sdk_l2_effect_list[] = {']
    lines += [f'    {{{m.prefix}_fx_id, {m.definition["resources"]["bufferBytes"]}u}},   // {m.id}' for m in effects]
    lines += ['    {nullptr, 0u}', '};', '}',
              'extern "C" const opxy::platform::l2_loader::data::Effects sdk_l2_effects __asm__("sdk_l2_effects") = '
              f'{{{len(effects)}u, sdk_l2_effect_list}};',
              '#include "L2Loader.cpp"']
    path = Path(folder) / 'l2_loader_data.cpp'
    path.write_text('\n'.join(lines) + '\n', encoding='utf-8', newline='\n')
    return path


# Defined for the own units of a note player declaring the lifecycle option (SDK 1.38,
# adapters.player_lifecycle): player_object.cpp.in's code for it. saveShift's is the shift
# row's length (1..4). No SDK unit, and no other machine's, compiles with them.
PLAYER_LIFECYCLE_DEFINES = {'controlUpdates': '-DOPXY_PLAYER_CONTROL_UPDATES=1',
                            'lifecycle': '-DOPXY_PLAYER_LIFECYCLE=1', 'saveShift': '-DOPXY_PLAYER_SAVE_SHIFT=%d'}


def controls_defines(m):
    """The defines that shape a note player's Controls (opxy/player.hpp), for every unit that
    compiles its code (its own units, its preview and its page check): Controls.instrument
    for a player reading its track instrument (adapters.player_instrument: one declaring
    resources.trackInstrument, or SDK 1.25 to 1.30); Controls.shift_presses for one declaring
    shiftButtons (adapters.player_buttons, SDK 1.39); Controls.turns for one declaring
    encoderTurns (adapters.player_turns, SDK 1.44); opxy::player::state_extra for one declaring
    stateExtraBytes (adapters.player_state_extra, SDK 1.44); Controls.note_source for one declaring
    noteSource and Plan.offset for one declaring tonePitch (adapters.player_note_source,
    player_tone_pitch, SDK 1.46); none otherwise."""
    contract = ()
    if getattr(m, 'sdk', (1,))[0] == 2:
        features = (int(player_instrument(m)) | (bool(player_buttons(m)) << 1) |
                    (bool(player_turns(m)) << 2) | (bool(player_note_source(m)) << 3))
        contract = ('-DOPXY_SDK_V2=1', f'-DOPXY_PLAYER_FEATURES={features}')
        if m.kind == 'synth' and 'synthVelocity' in getattr(m, 'experimental', ()):
            contract += ('-DOPXY_SYNTH_VELOCITY=1',)
        if m.kind == 'synth' and 'synthNoteKey' in getattr(m, 'experimental', ()):
            contract += ('-DOPXY_SYNTH_NOTE_KEY=1',)
        if roles.grants(m, 'deviceSeed'):
            contract += ('-DOPXY_DEVICE_SEED=1',)
        if kit_tone_pitch(m):
            contract += ('-DOPXY_KIT_TONE_PITCH=1',)
    return contract + (((PLAYER_INSTRUMENT_DEFINE,) if player_instrument(m) else ()) +
            ((PLAYER_BUTTONS_DEFINE,) if player_buttons(m) else ()) +
            ((PLAYER_TURNS_DEFINE,) if player_turns(m) else ()) +
            ((PLAYER_NOTE_SOURCE_DEFINE,) if player_note_source(m) else ()) +
            ((PLAYER_TONE_PITCH_DEFINE,) if player_tone_pitch(m) else ()) +
            (('-DOPXY_PLAYER_STATE_EXTRA=%d' % player_state_extra(m),) if player_state_extra(m) else ()) +
            # Loaded from its file: the base says whose its State is (sdk_player_state_track).
            (('-DOPXY_PLAYER_STATE_LOADED=1',) if player_state_extra(m) and eligible.loaded(m) else ()))


def page_keys(m):
    """Whether the machine declares trackControl.pageKeys (docs/machines/track-control.md)."""
    return bool((m.definition['resources'].get('trackControl') or {}).get('pageKeys'))


def own_unit_defines(m):
    """The defines machine `m`'s own units compile with, whatever else its build holds: a
    player's Controls defines (controls_defines); a player's lifecycle options
    (adapters.player_lifecycle, SDK 1.38), theirs; and namespace bindings for its declared modules."""
    lifecycle = tuple(PLAYER_LIFECYCLE_DEFINES[k] % len(shift_parameters(m.definition)) if k == 'saveShift'
                      else PLAYER_LIFECYCLE_DEFINES[k] for k in player_lifecycle(m))
    # A lifecycle player's step(State&) (SDK 1.42) runs once per sequencer step.
    if (PLAYER_LIFECYCLE_DEFINES['lifecycle'] in lifecycle and m.sdk >= PLAYER_TIMED_STEP_SDK
            and (m.sdk[0] == 1 or 'step' in m.experimental)):
        lifecycle += ('-DOPXY_PLAYER_TIMED_STEP=1',)
    # projectState (SDK 1.41): its adapter marks each change of State for the project save.
    saved = ('-DOPXY_PLAYER_PROJECT_STATE=1',) if player_project_state(m) else ()
    # patternLoop (SDK 1.44): its adapter's loop call.
    loops = ('-DOPXY_PLAYER_LOOP=1',) if player_pattern_loop(m) else ()
    # globalState (SDK 1.44): its adapter takes the stored device-wide bytes.
    stored = ('-DOPXY_PLAYER_GLOBAL=1',) if player_global_state(m) else ()
    # runAfterReset (SDK 1.44): running() alone decides after stock's reset or all-notes-off.
    after = ('-DOPXY_PLAYER_RUN_AFTER_RESET=1',) if player_run_after_reset(m) else ()
    # A room above the default (projectStateBytes, SDK 1.44): its adapter holds the service's buffers for it.
    from ..definitions import PROJECT_STATE_DEFAULT
    room = ((PROJECT_ROOM_DEFINE + str(player_project_bytes(m)),)
            if player_project_bytes(m) > PROJECT_STATE_DEFAULT and not eligible.loaded(m) else ())
    from ..machine_modules import flags
    # A track control machine that does not declare pageKeys can't name them, so its file needs no base that has them.
    keys = ('-DOPXY_NO_PAGE_KEYS=1',) if 'trackControl' in m.definition['resources'] and not page_keys(m) else ()
    held = ('-DOPXY_PLAYER_HELD_ROOTS=1',) if 'heldRootUpdates' in getattr(m, 'experimental', ()) else ()
    return controls_defines(m) + keys + lifecycle + saved + loops + stored + after + room + held + tuple(flags(m))


def sdk_defines(machines):
    """The SDK 1.25 define a build's machines ask for, or its site declares (site_features): none for a build
    without a modelEdit kit, but a loader base, which may load one."""
    return ((MODEL_EDIT_DEFINE,) if is_loader_base(machines) or any(model_edit(m) for m in built_in(machines)) or
            'model_edit' in site_features() else ())


def shared_headers(machines):
    """The header-tied units and shared-unit forms a build's machines include (SHARED_HEADERS), and the last control
    touched where its site declares it (site_features), in a loader base and for a machine loaded from its file, which
    reads it from the base: synth_controls is then always built with it captured."""
    return [h for h in SHARED_HEADERS if includes_header(built_in(machines), h) or
            h == 'control_interaction' and (is_loader_base(machines) or includes_header(machines, h) or
                                            'control_interaction' in site_features())]


def includes_header(machines, header):
    """Whether a machine's own C++ (its tests and tools aside) includes opxy/<header>.hpp."""
    from ..machines import reads_sample_overview
    return any(reads_sample_overview(m.root, header) for m in machines if getattr(m, 'root', None))


def base_plan(machines, profile=None):
    """The plan's units a base links: all but those of a synth loaded from its own file (tooling/native/loaded.py)."""
    return [unit for unit in plan(machines, profile) if unit[1] is None or not eligible.in_file(*unit[1:])]


def host_units(m):
    """The host builds of the header-tied SDK units a machine's own C++ or its tests include
    (a test may call a routine the machine itself does not)."""
    from ..machines import reads_sample_overview
    tests = m.root / 'tests'
    return [ROOT / UNIT_HOST[unit] for unit, header in UNIT_HEADERS.items()
            if includes_header([m], header) or (tests.is_dir() and reads_sample_overview(tests, header))]


def plan(machines, profile=None):
    """Every object in link order as (name, owner machine or None, step).

    Each machine's objects come first, in collection order, its record
    (tooling/records.py) after its generated units, then the SDK's shared runtime
    and startup, less units of profile services no machine uses. The browser kit
    links in this same order, and a link adds the selection's records object
    (records.OBJECT) after them.
    """
    from . import active_services, service_users
    units = []
    from ..machine_modules import selection
    for m in machines:
        if eligible.in_parts(m):  # its audio part, then its GUI part (display); the base holds nothing of it
            require(eligible.draws_part(m) or not track_control(m),
                    f'{m.id}: a loadable machine with track control needs a display the runtime draws')
            steps = ('voice', *('source:' + s for s in m.sources), *(('display',) if eligible.draws_part(m) else ()),
                     *(('control',) if track_control(m) else ()))
        elif m.kind in ('synth', 'drum'):
            steps = ('voice', *('source:' + s for s in m.sources), 'display', 'screen', 'registration',
                     *(('control',) if track_control(m) else ()))
        elif m.kind == 'player':
            steps = ('player_object',)
        elif m.kind == 'effect':
            steps = ('registration', 'fx_object', *(('display', 'screen') if m.display != 'stock' else ()))
        else:
            steps = ('registration', 'sample_voice', *(('display', 'screen') if m.display != 'stock' else ()))
        if not eligible.in_parts(m):  # the runtime registers a loadable synth from its file
            steps += ('record',)
        units += [(f'{m.id}/{Path(step.removeprefix("source:")).stem}.o', m, step) for step in steps]
        # A machine's own routines (native/<name>.s), assembled into it alone.
        units += [(f'{m.id}/native_{unit.name}.o', m, 'native:' + unit.name) for unit in m.native]
        if eligible.loaded(m):  # its modules go into its own file, never the base's shared copies
            units += [(f'{m.id}/module_{Path(name).name}', m, 'module:' + name) for name in selection([m])]
    units += [(name, None, 'module:' + name) for name in selection(built_in(machines))]
    services = active_services(profile or config(), service_users(machines))
    units += sdk_plan(services, [h for h in UNIT_HEADERS.values() if includes_header(built_in(machines), h)],
                      linked_extensions(machines), master_shared(machines))
    from ..local_platform import ACTIVE
    if stage := ACTIVE.get():
        units += [(f'sdk/{step}.o', None, step) for step in stage.units]
    names = [name for name, _m, _step in units]
    require(len(names) == len(set(names)), 'Duplicate object name')
    return units


def sdk_plan(services, headers, linked, shared=False):
    """The SDK's shared objects of a build linking `services`, the header-tied units of `headers`
    and the `linked` extensions, in link order, as plan lists them after the machines'; the master
    bus's shared handler only for a collection with both its users (`shared`, master_shared)."""
    return ([(f'sdk/{step}.o', None, step) for step in SDK_UNITS
             if (UNIT_SERVICES.get(step) is None or UNIT_SERVICES[step] in services) and
             (step not in UNIT_HEADERS or UNIT_HEADERS[step] in headers) and
             (step != 'input_monitor_absent' or 'input_monitor' not in services) and
             (step != 'master_bus' or shared)] +
            [(f'sdk/extension_{e.id}.o', None, 'extension:' + e.id) for e in linked])


# The SDK's shared objects, after every machine's. Sources are TEMPLATES/<unit>.cpp
# or .s, except the generated units and the Blackfin runtime.
SDK_UNITS = ('divide', 'sample_kernel', 'memory', 'registration', 'registration_stock', 'startup', 'startup_exit', 'startup_label', 'benchmark', 'benchmark_clock', 'voice_clock',
             'hook', 'effect_slot', 'send_fx', 'track_hooks', 'floor_hooks', 'idle_cut', 'sample_machines', 'sample_hooks', 'sample_callbacks', 'sample_cache', 'sample_cache_stock',
             'sample_cache_hooks', 'sample_progress', 'sample_progress_stock', 'pad_assignment',
             'pad_assignment_stock', 'drum_page', 'drum_controls_stock', 'sample_slice_entry', 'sample_slice_clock', 'drum_display_stock', 'screen_order',
             'screen_hooks', 'shape_fill', 'shape_fill_hooks', 'synth_controls', 'machine_tables', 'note_activity', 'project_companion',
             'profiling', 'lfo', 'lfo_stock', 'lfo_hooks', 'dsp_block', 'dsp_block_hooks', 'output_slack', 'output_slack_hooks', 'voice_recount', 'audio_relief', 'late_blocks', 'aux_brain', 'aux_brain_hooks',
             'dev_tools', 'stock_browser',
             'multi_lfo_state', 'multi_lfo_frame', 'multi_lfo_recall', 'multi_lfo_dots', 'multi_lfo_presets', 'multi_lfo_send', 'multi_lfo_audio', 'multi_lfo_audio_stock', 'multi_lfo_hooks', 'multi_lfo_control', 'page_layer_hooks',
             'extension_runtime', 'extension_collection', 'extension_stock', 'usb_host', 'checkpoint', 'checkpoint_control', 'track_control',
             'input_monitor_stock', 'input_monitor_absent', 'live_input_stock', 'live_input_menu', 'live_input_hooks',
             'input_monitor_audio', 'input_monitor_hooks', 'input_monitor_ui', 'aux_menu', 'aux_menu_hooks',
             'track_control_hooks', 'track_control_project',
             'synth_pages', 'aux_tracks', 'aux_hooks', 'presets', 'folder_hooks',
             'master_filter_state', 'master_filter_stock', 'master_filter_hooks', 'master_filter_panel',
             'players', 'player_hooks', 'player_machines', 'keyboard_octaves', 'sample_overview', 'sample_overview_stock',
             'drum_machines', 'drum_values_stock', 'drum_synthesis_stock', 'drum_trigger', 'drum_hooks',
             'mixer', 'mixer_hooks', 'drum_send', 'drum_send_hooks', 'track_call', 'track_stage', 'drum_locks',
             'lock_handles', 'drumline', 'drumline_hooks', 'synth_shift_hooks', 'drum_kit_controls', 'drum_amp_envelope', 'drum_track_envelope',
             'telemetry_protocol', 'telemetry_native', 'telemetry_hooks', 'telemetry_registry', 'device_identity',
             'device_identity_hooks', 'sample_studio_host', 'sample_studio_hooks', 'sample_studio_audio', 'master_bus',
             'track_instrument', 'track_instrument_hooks', 'player_lifecycle', 'player_lifecycle_hooks', 'player_buttons', 'player_project', 'player_loops', 'player_global',
             'player_source_hooks', 'tone_pitch', 'tone_pitch_hooks', 'tone_voices', 'tone_voices_hooks',
             rom_float.UNIT, 'loadable', 'tape_host',
             # Last of the units a build links, as a browser kit places them (browser_kit.loader_position).
             'l2_loader', 'l2_loader_hooks', *full_memory.UNITS)
# SDK units that exist only for a profile service, linked when a machine needs it.
UNIT_SERVICES = dict.fromkeys(('sample_machines', 'sample_hooks', 'sample_callbacks', 'sample_cache',
                               'sample_cache_stock', 'sample_cache_hooks', 'sample_progress',
                               'sample_progress_stock', 'pad_assignment', 'pad_assignment_stock', 'drum_page',
                               'drum_controls_stock', 'sample_slice_entry', 'sample_slice_clock', 'drum_display_stock', 'sample_overview', 'sample_overview_stock'), 'samples')
# Which machine ID each player type is (PlayerMachines.cpp), for the project companion's open-xy.player-types.
UNIT_SERVICES.update(dict.fromkeys(('players', 'player_hooks', 'player_machines'), 'players'))
UNIT_SERVICES['keyboard_octaves'] = 'octaves'
# The l2_loader capability's run-time loader, its request, benchmark-status and background-tick hooks
# (tooling/l2_loader.py).
UNIT_SERVICES.update(dict.fromkeys(('l2_loader', 'l2_loader_hooks'), l2_loader.SERVICE))
UNIT_SERVICES.update(dict.fromkeys(full_memory.UNITS, full_memory.SERVICE))
# The startup loader of synths kept in their own files (tooling/loadable/).
UNIT_SERVICES['loadable'] = 'loadable'
# Stock's shapes, faster: rectangles from their corners, outlines sorted by rows (display/ShapeFill.cpp).
UNIT_SERVICES.update(dict.fromkeys(('shape_fill', 'shape_fill_hooks'), 'loadable'))
# SDK units that patch nothing, each linked only when a machine's own C++ includes
# the header it implements (opxy/<header>.hpp); other builds are unchanged.
UNIT_HEADERS = {'sample_kernel': 'sample_kernel'}
# Their host builds, which a machine's host tests link in place of the device unit.
UNIT_HOST = {'sample_kernel': 'sdk/host/SampleKernel.cpp'}
# The header-tied SDK units: each changes the build's SDK objects when a machine's own C++
# includes its header (opxy/<header>.hpp): sample_kernel links a unit, control_interaction
# compiles synth_controls with the last control touched (control_interaction_unit).
SHARED_HEADERS = tuple(sorted({*UNIT_HEADERS.values(), 'control_interaction'}))
UNIT_SERVICES.update(dict.fromkeys(('extension_runtime', 'extension_collection', 'extension_stock', 'usb_host'), 'extensions'))
UNIT_SERVICES['input_monitor_stock'] = 'input_monitor'
UNIT_SERVICES['input_monitor_absent'] = 'motion_runtime'
UNIT_SERVICES.update(dict.fromkeys(('live_input_stock', 'live_input_menu', 'live_input_hooks'), 'live_input'))
UNIT_SERVICES['input_monitor_audio'] = 'input_monitor'
UNIT_SERVICES['input_monitor_hooks'] = 'input_audio'
UNIT_SERVICES['input_monitor_ui'] = 'input_overlay'
UNIT_SERVICES.update(dict.fromkeys(('aux_menu', 'aux_menu_hooks'), 'input_overlay'))

UNIT_SERVICES['checkpoint'] = 'checkpoint'
UNIT_SERVICES['checkpoint_control'] = 'checkpoint_control'
UNIT_SERVICES['drum_hooks'] = 'drums'
UNIT_SERVICES['drum_synthesis_stock'] = 'drums'
# A 1.21 kit screen's played-pad snapshot: only a build with a kit declaring SDK 1.21
# or later links it, the one kind of screen that calls it (ScreenDrawing.hpp played_pad).
UNIT_SERVICES['drum_trigger'] = 'played_pad'
# The drum-kit controls (SDK 1.23): their GUI unit only with a kit declaring any of them,
# and the note-off hook an ampEnvelope or trackEnvelope kit's adapter reads only with such a
# kit; a trackEnvelope kit's M2 page (the synth ADSR page) only with one.
UNIT_SERVICES['drum_kit_controls'] = 'kit_controls'
UNIT_SERVICES['drum_amp_envelope'] = 'amp_envelope'
UNIT_SERVICES['drum_track_envelope'] = 'track_envelope'
# A note player's track instrument (SDK 1.31, TrackInstrument.cpp): its publication, the
# compositor hook's entry that runs it and Controls.instrument, only with a player declaring it.
UNIT_SERVICES.update(dict.fromkeys(('track_instrument', 'track_instrument_hooks'), 'track_instrument'))
# A note player's lifecycle (SDK 1.38, PlayerLifecycle.cpp): the factory's and the turn's entries
# and the kept copies, only with a player declaring controlUpdates, lifecycle or saveShift.
UNIT_SERVICES.update(dict.fromkeys(('player_lifecycle', 'player_lifecycle_hooks'), 'player_lifecycle'))
# A note player's Shift buttons (SDK 1.39, PlayerButtons.cpp): the queued key dispatch's entry,
# only with a player declaring shiftButtons.
UNIT_SERVICES['player_buttons'] = 'player_buttons'
# Players' project state (SDK 1.41, PlayerProject.cpp): what each track's player keeps in the
# companion's open-xy.players, only with a player declaring projectState.
UNIT_SERVICES['player_project'] = 'player_project'
# The player_project unit of a build with a player declaring a room other than the default
# (resources.projectStateBytes, SDK 1.44) or extra state (stateExtraBytes): each such player's room
# by machine ID (OPXY_PROJECT_SIZE(id, bytes), or OPXY_PROJECT_BIG(id, bytes) above the default,
# whose buffers that player's own object holds as <id>_project_room); and each player's extra
# state (OPXY_PROJECT_EXTRA(id, bytes), whose banks its adapter names <id>_state_extra_bank). Every
# other build, and every other unit, compiles as without the options.
PROJECT_SIZES_DEFINE = '-DOPXY_PLAYER_PROJECT_SIZES='
PROJECT_EXTRAS_DEFINE = '-DOPXY_PLAYER_PROJECT_EXTRAS='
# A player's own units with a room above the default: its buffers (player_object.cpp.in). A player loaded from its
# file has none: its slot's are the loader's (loadable/LoadRooms.hpp).
PROJECT_ROOM_DEFINE = '-DOPXY_PLAYER_PROJECT_ROOM='
# The player_project unit of a build with the machine loader: it asks the loader the room and extra state of a player
# loaded from its file (PlayerProject.cpp).
PROJECT_LOADED_DEFINE = '-DOPXY_PLAYER_PROJECT_LOADED=1'


# A player's pattern loop (SDK 1.44, PlayerLoops.cpp): the sequencer's step pass hook's entry
# in a build without the step-lock handles, only with a player declaring patternLoop.
UNIT_SERVICES['player_loops'] = 'player_loops'
# A player's device-wide state (SDK 1.44, PlayerGlobal.cpp): only with a player declaring globalState.
UNIT_SERVICES['player_global'] = 'player_global'
# A player's note source (SDK 1.46, player_source_hooks.s): note start's call of the track's
# player, only with a player declaring noteSource.
UNIT_SERVICES['player_source_hooks'] = 'player_source'
# A player's tone pitch (SDK 1.46, TonePitch.cpp): the tones' offsets and their messages, and the
# voices' side (ToneVoices.cpp: the messages taken, the voices' pitch moved, a kit's reading),
# only with a player declaring tonePitch. A drum kit declaring tonePitch (the kit_tone service,
# which links nothing) reads 0 through kit_absent without one (service_fallbacks).
UNIT_SERVICES.update(dict.fromkeys(('tone_pitch', 'tone_pitch_hooks'), 'tone_pitch'))
UNIT_SERVICES.update(dict.fromkeys(('tone_voices', 'tone_voices_hooks'), 'tone_voices'))
# Stock's mixer: three sites the per-key sends and Sample Studio's player share (Mixer.cpp),
# and the track call's own handler when no track stage takes it (mixer_hooks.s), linked for a
# padMix kit, a drumline_page extension or a sample_studio extension.
UNIT_SERVICES.update(dict.fromkeys(('mixer', 'mixer_hooks'), 'mixer'))
# Per-key sends: the send buses' sources and the sends themselves, only for a padMix kit or
# a drumline_page extension.
UNIT_SERVICES.update(dict.fromkeys(('drum_send', 'drum_send_hooks'), 'drum_sends'))
# A synth's track stage (SDK 1.24, track_stage.py): the shared handler of stock's
# track call (track_call.s) and its runtime, linked only with such a synth. A build
# with per-key sends alone keeps their own handler.
UNIT_SERVICES['tape_host'] = 'tape'
UNIT_SERVICES.update(dict.fromkeys(('track_call', 'track_stage'), 'track_stage'))
# A padMix kit's step locks hook note start's pad payload (DrumLocks.cpp).
UNIT_SERVICES['drum_locks'] = 'drum_locks'
# Their values by handle (LockHandles.cpp): the pool, the step hook and open-xy.locks.
UNIT_SERVICES['lock_handles'] = 'drum_locks'
# A drumline_page extension: stock Drumline's second page (Drumline.hpp). It also
# uses the drums, samples, octaves, drum_sends and drum_locks services' hooks.
UNIT_SERVICES.update(dict.fromkeys(('drumline', 'drumline_hooks'), 'drumline'))
# A synth's Shift row (SDK 1.13): Shift and an encoder press switch its pages, as a
# press does without Shift (SynthControls.cpp sdk_synth_shift_press).
UNIT_SERVICES['synth_shift_hooks'] = 'synth_shift'
# A synth's or effect's audio snapshots on the device (audioTransport, AudioTransportNative.hpp):
# the wire protocol, both processors' endpoints, their two hooks and the registry's lookup of
# the selected synths' and effects' banks, which their records give (AudioOwner.hpp).
UNIT_SERVICES.update(dict.fromkeys(('telemetry_protocol', 'telemetry_native', 'telemetry_hooks',
                                    'telemetry_registry'), 'telemetry'))
# Track control and hidden pages run from the GUI tick hook; startup stands in for
# the saved data's entry points in builds that don't link it.
UNIT_SERVICES.update(dict.fromkeys(('track_control', 'track_control_hooks',
                                    'track_control_project', 'synth_pages'), 'control'))
# Machines that take over aux tracks: the chooser, presets, pages and the stock
# roles' silencers; startup starts it, and control reaches it through sdk_aux.
UNIT_SERVICES.update(dict.fromkeys(('aux_tracks', 'aux_hooks'), 'aux'))

UNIT_SERVICES.update(dict.fromkeys(('master_filter_stock','master_filter_hooks','master_filter_panel'), 'master_filter'))
# Sample Studio (docs/extensions/sample-studio.md): an extension's editor in stock's sample library and its
# player on the audio board, by the library controller's entry branches and the browser screen's
# frame (service sample_studio), the master bus (master_bus) and the mixer (mixer).
SAMPLE_STUDIO_UNITS = ('sample_studio_host', 'sample_studio_hooks', 'sample_studio_audio')
UNIT_SERVICES.update(dict.fromkeys(SAMPLE_STUDIO_UNITS, 'sample_studio'))
# The master bus's shared handler, compiled only for a collection with both the studio and a
# master processor (master_shared) and linked whenever a selection uses either.
UNIT_SERVICES['master_bus'] = 'master_bus'
SAMPLE_STUDIO_ASSET = 'content/display/sample_studio.svg'
# The clear of a send's slot before stock builds an effect there (docs/abi-1.2.1.md#send-effects).
UNIT_SERVICES['effect_slot'] = 'effect_slot'
# CPU capabilities (docs/cpu-capabilities.md). The idle cut's render hook and its
# registry, and the send hook with the record its effects' inits write (SendBus.hpp:
# their adapters write it only in builds with idle).
UNIT_SERVICES['send_fx'] = 'idle'
UNIT_SERVICES['idle_cut'] = 'idle'
# Track mixing, the LFO pass check and the idle tape.
UNIT_SERVICES.update(dict.fromkeys(('track_hooks', 'floor_hooks'), 'block_trims'))
# The DSP board's per-block hook and the output slack it arms.
UNIT_SERVICES.update(dict.fromkeys(('dsp_block', 'dsp_block_hooks', 'output_slack', 'output_slack_hooks'), 'output_slack'))
# A hardware-profiling build's late-block counter (LateBlocks.hpp): never a machine's or an extension's choice, so
# no other build (a kit, the builder, sdk.py build --profiling off) links it or changes a byte for it.
UNIT_SERVICES[LATE_BLOCKS] = LATE_BLOCKS
# The aux_brain capability (docs/extensions.md#aux-brain): stock's Brain on the MIDI and CV aux tracks' notes. Also
# in every build with the startup loader, which points stock's code at it for an extension's file that asks.
UNIT_SERVICES.update(dict.fromkeys(('aux_brain', 'aux_brain_hooks'), 'site_switch'))
# The dev_tools capability (docs/dev-tools.md): a developer's requests over USB MIDI. No other build links it.
UNIT_SERVICES['dev_tools'] = 'dev_tools'
UNIT_SERVICES.update(dict.fromkeys(('multi_lfo_state', 'multi_lfo_frame', 'multi_lfo_recall', 'multi_lfo_dots', 'multi_lfo_presets', 'multi_lfo_send', 'multi_lfo_audio', 'multi_lfo_audio_stock', 'multi_lfo_hooks', 'multi_lfo_control', 'page_layer_hooks'), 'multi_lfo'))
# The device identity (SDK 1.30, DeviceIdentity.cpp): the GUI's read and send, the audio
# processor's receive, and opxy_device_identity, linked only with a machine declaring it or in a loader base, for the
# machines loaded from files.
UNIT_SERVICES.update(dict.fromkeys(('device_identity', 'device_identity_hooks'), 'device_identity'))
# ROM float (SDK 1.34, rom_float.s): the entries into the boot ROM's float routines, linked only
# with a machine declaring romFloat, whose own references the build renames to them, or in a loader base, for the
# machines loaded from files.
UNIT_SERVICES[rom_float.UNIT] = rom_float.SERVICE


# The SDK units a build offering hot_code compiles one section per function (sdk_unit_source): the
# audio snapshot transport, which every block's audio of a machine with audioTransport calls.
SPLIT_UNITS = {'telemetry_protocol': TEMPLATES + 'telemetry/Protocol.cpp', 'telemetry_native': TEMPLATES + 'telemetry/TelemetryNative.cpp'}


def sdk_unit_source(machines, defines, headers, services, version, chosen_sources=None, *, input_features=None,
                    mix=False, engine_records=None):
    """How a build makes each of its SDK units: (folder, step) -> ('cxx', source, include
    paths, defines) or ('as', source), writing a generated source into `folder`. `defines` are
    its SDK units' (sdk_unit_defines), `headers` the header-tied units its machines include
    (SHARED_HEADERS), `services` those it links and `chosen_sources` a unit capability's sources
    (unit_sources); with `mix`, the diagnostic runner has the mixed workload (benchmark.mix_unit)."""
    from . import includes, project_state_sizes, supports_plain_extension
    chosen_sources = chosen_sources or {}
    # A build offering hot_code (its SDK units take HOT_CODE_DEFINE, sdk_unit_defines) compiles the audio snapshot
    # transport's units one section per function, whatever its machines list, so the audio code placement takes only
    # the functions a machine's audio reaches, not the whole units. Every other build compiles them as before.
    split = HOT_CODE_DEFINE in defines
    if input_features is None:
        input_features = 'motion_runtime' in services
    overlay = input_features and 'input_overlay' in services
    extension_defines = tuple(defines) + (() if input_features else ('-DOPXY_PLAIN_EXTENSIONS',))

    def source(folder, step):
        from .. import local_platform
        stage = local_platform.ACTIVE.get()
        if stage and step in stage.units:
            path, item = stage.units[step]
            if path.suffix == '.s':
                return 'as', str(path)
            return 'cxx', str(path), includes() + stage.paths(item), defines

        def cxx(path):
            return 'cxx', str(path), includes(), defines
        if step == 'track_control' and ('tape' in services or 'multi_lfo' in services):
            flags = ('-DOPXY_TAPE_HOST=1',) if 'tape' in services else ()
            if 'multi_lfo' in services:
                flags += ('-DOPXY_MULTI_LFO',)
            return 'cxx', TEMPLATES + 'track/TrackControl.cpp', includes(), (*defines, *flags)
        if step == 'track_hooks' and 'tape' in services:
            return 'as', TEMPLATES + 'track/track_hooks.s', ('--defsym', 'OPXY_TAPE_DRY=1')
        if step == 'track_call' and 'tape' in services:
            return 'as', TEMPLATES + 'track/track_call.s', ('--defsym', 'OPXY_TAPE_HOST=1')
        if step == 'telemetry_native' and 'multi_lfo' in services:
            sections = ('-ffunction-sections',) if split else ()
            return 'cxx', str(SPLIT_UNITS[step]), includes(), (*defines, *sections, '-DOPXY_MULTI_LFO')
        if split and step in SPLIT_UNITS:
            return 'cxx', str(SPLIT_UNITS[step]), includes(), (*defines, '-ffunction-sections')
        def extension_cxx(path, extra=()):
            return 'cxx', str(path), includes() + list(extra), extension_defines
        if not overlay and step == 'aux_tracks':
            return 'cxx', TEMPLATES + 'track/AuxTracks.cpp', includes(), tuple(defines) + ('-DOPXY_STOCK_AUX_MENU',)
        if not overlay and step == 'aux_hooks':
            return 'as', TEMPLATES + 'track/aux_hooks.s', ('--defsym', 'OPXY_STOCK_AUX_MENU=1')
        if step == 'telemetry_protocol':
            return cxx(TEMPLATES + 'telemetry/Protocol.cpp')
        data = (L2_DATA_DEFINE,) if l2_loader.DATA_SERVICE in services else ()
        # Use L1 only alongside the reviewed data moves, and L2 only with
        # the wide loader's data checks and allocator. Keep other builds unchanged.
        fast_flags = ('-DOPXY_MULTI_LFO_FAST=1',) if fast_lfo(machines, services) else ()
        if fast_flags and step == 'multi_lfo_audio':
            return 'cxx', TEMPLATES + platform_files.relative(step + '.cpp'), includes(), (
                *defines, *fast_flags, *data_moves.LFO_DEFINES, *data)
        if step == 'benchmark' and mix:
            return 'cxx', str(benchmark.mix_unit(folder, l2_loader.SERVICE in services, engine_records)), includes(), (*defines, *data)
        if step == 'benchmark' and data:
            return 'cxx', TEMPLATES + 'benchmark/Benchmark.cpp', includes(), (*defines, *data)
        if step == 'synth_controls':
            path = (control_interaction_unit(folder) if 'control_interaction' in headers
                    else TEMPLATES + platform_files.relative('SynthControls.cpp'))
            # Keep v1-only builds unchanged. A browser kit shares this unit across selections.
            if any(m.kind != 'player' and m.definition.get('schema') == 2 for m in built_in(machines)):
                return 'cxx', str(path), includes(), (*defines, '-DOPXY_DESCRIPTOR_CAPTIONS')
            return cxx(path)
        if step.startswith('extension:'):
            chosen = step.removeprefix('extension:')
            extension = next(e for e in extensions_of(machines) if e.id == chosen)
            extra = [str(p) for p in local_platform.headers(extension.root)]
            if extension.prototype:
                extra = stage.paths(next(item for item in stage.items if item.name == chosen))
            return ('cxx', str(extensions.generate_extension(folder, extension)), includes() + [str(extension.root), *extra],
                    () if input_features else ('-DOPXY_PLAIN_EXTENSIONS',))
        if step == 'extension_runtime':
            return extension_cxx('sdk/platform/common/extension/ExtensionRuntime.cpp')
        if 'multi_lfo' in services:
            if step == 'checkpoint':
                return 'cxx', TEMPLATES + 'project/Checkpoint.cpp', includes(), (*defines, '-DOPXY_MULTI_LFO')
            if step == 'extension_stock':
                return 'cxx', TEMPLATES + 'extension/ExtensionStock.cpp', includes(), (*extension_defines, '-DOPXY_MULTI_LFO')
            if step == 'track_control_project':
                return 'cxx', TEMPLATES + 'track/TrackControlProject.cpp', includes(), (*defines, '-DOPXY_MULTI_LFO')
            if step == 'project_companion':
                return 'cxx', TEMPLATES + 'project/ProjectCompanion.cpp', includes(), (*defines, '-DOPXY_MULTI_LFO')
            if step == 'multi_lfo_audio_stock' and 'aux' in services:
                return 'cxx', TEMPLATES + 'extension/MultiLfoAudioStock.cpp', includes(), (*defines, '-DOPXY_MULTI_LFO_AUX')
        if step == 'multi_lfo_state' and lfo_built_in(machines):
            return 'cxx', TEMPLATES + 'extension/MultiLfoState.cpp', includes(), (*defines, '-DOPXY_MULTI_LFO_ROOM')
        if step == 'extension_stock':
            return extension_cxx(TEMPLATES + 'extension/ExtensionStock.cpp')
        if step == 'extension_collection':
            members = linked_extensions(machines)
            if not input_features:
                members = [e for e in members if supports_plain_extension(e)]
            return extension_cxx(extensions.generate_collection(folder, members, control='control' in services,
                                                                 samples='samples' in services, input_features=input_features))
        if step == 'screen_order':
            return cxx(generate_screen_order(folder, input_overlay=overlay))
        if step == 'registration_stock':
            return cxx(generate_registration_stock(folder))
        if step in PLAIN_SOURCES:  # divide, memory: a unit capability may choose their source
            chosen = chosen_sources.get(step, PLAIN_SOURCES[step])
            return ('as', chosen) if chosen.endswith('.s') else cxx(chosen)
        if step == 'sample_kernel':
            return 'as', KERNEL_ASM
        if step == rom_float.UNIT:
            return 'as', rom_float.SOURCE
        if step == 'startup_label':
            return 'as', startup_label.generate(folder, version)
        if step == 'startup':
            return cxx(generate_startup(folder, control='control' in services, aux='aux' in services,
                                        locks='drum_locks' in services, drumline='drumline' in services,
                                        extensions='extensions' in services,
                                        monitor=input_features and 'input_monitor' in services, aux_menu=overlay,
                                        checkpoint='checkpoint' in services, loadable='loadable' in services,
                                        l2=l2_loader.SERVICE in services))
        if step == 'loadable':
            if 'multi_lfo' in services:
                return 'cxx', str(loader_source.generate(folder)), includes(), (*defines, '-DOPXY_MULTI_LFO')
            return cxx(loader_source.generate(folder))
        if step == 'output_slack' and LATE_BLOCKS in services:
            return 'cxx', TEMPLATES + 'runtime/OutputSlack.cpp', includes(), (*defines, LATE_BLOCKS_DEFINE)
        if step == 'player_project' and project_state_sizes(machines):
            return 'cxx', TEMPLATES + 'player/lifecycle/PlayerProject.cpp', includes(), (*defines, *project_state_sizes(machines))
        if step == 'l2_loader' and data:
            return 'cxx', str(l2_data_unit(folder, machines)), includes(), (
                *defines, L2_WIDE_DEFINE, *((L2_PLACEMENT_DEFINE,) if mix else ()), *data, *fast_flags)
        if step == 'l2_loader' and (l2_loader.WIDE_SERVICE in services or mix):
            return 'cxx', TEMPLATES + 'runtime/L2Loader.cpp', includes(), (
                *defines, *((L2_WIDE_DEFINE,) if l2_loader.WIDE_SERVICE in services else ()),
                *((L2_PLACEMENT_DEFINE,) if mix else ()))
        source = platform_files.relative(step + '.cpp')
        if (ROOT / TEMPLATES / source).is_file():
            return cxx(TEMPLATES + source)
        return 'as', TEMPLATES + platform_files.relative(step + '.s')
    return source


def build_sdk_unit(gcc, tools, how, obj, assembler_flags=()):
    """Compile or assemble one SDK unit into `obj` as sdk_unit_source says (`assembler_flags`: an assembly
    unit's, HOT_CODE_ASM in a collection offering hot_code)."""
    from . import compile_cxx, execute
    from ..local_platform import ACTIVE
    if stage := ACTIVE.get():
        how = stage.compile_input(how)
    if how[0] == 'as':
        return execute([tools['as'], '-mcpu=bf707', *assembler_flags, '-I', ROOT, *(how[2] if len(how) > 2 else ()),
                        '-o', obj, ROOT / how[1]])
    return compile_cxx(gcc['cxx'], tools['as'], how[1], obj, how[2], how[3])


def control_interaction_unit(folder):
    """SynthControls.cpp with the last control touched captured (opxy/control_interaction.hpp),
    for a build where a machine reads it; other builds compile SynthControls.cpp as it is."""
    path = Path(folder) / 'synth_controls_interaction.cpp'
    path.write_text('// Generated: synth controls that record the last control touched.\n'
                    '#define OPXY_CONTROL_INTERACTION 1\n#include "SynthControls.cpp"\n', encoding='utf-8', newline='\n')
    return path
