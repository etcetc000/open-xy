"""Open-XY native / services."""
from pathlib import Path
import re
from .. import audio_telemetry, data_moves, extensions, l2_loader, rom_float, track_stage
from ..adapters import (
    kit_controls, kit_tone_pitch, pad_mix, played_pad, player_buttons, player_global_state,
    player_instrument, player_lifecycle, player_note_source, player_pattern_loop,
    player_project_bytes, player_project_state, player_state_extra, player_tone_pitch, track_control
)
from ..definitions import device_identity as declares_device_identity, synth_shift
from ..firmware import active_services
from ..formats import require
from ..l1_decode import ON_CHIP, SDRAM
from ..machines import site_features
from ..startup import LOCK_CALLS, PLAYER_CALLS
from .settings import collection_inputs, extensions_of, linked_extensions
from .units import (
    LATE_BLOCKS, LATE_BLOCKS_USER, LOADER_BASE_USERS, PROJECT_EXTRAS_DEFINE, PROJECT_LOADED_DEFINE, PROJECT_SIZES_DEFINE,
    SDK_UNITS, UNIT_SERVICES, built_in, has_loader, includes_header, is_loader_base, plan
)


def project_state_sizes(machines):
    """The player_project unit's extra defines for `machines`: () when no player declares a room other
    than the default or extra state and the build has no machine loader, so the unit is the one a build without
    the options makes. A build with the loader lists only the players linked in and asks the loader of the rest
    (PROJECT_LOADED_DEFINE)."""
    from ..definitions import PROJECT_STATE_DEFAULT
    linked = built_in(machines) if has_loader(machines) else machines
    sized = sorted((m.id, player_project_bytes(m)) for m in linked
                   if player_project_bytes(m) and player_project_bytes(m) != PROJECT_STATE_DEFAULT)
    extras = sorted((m.id, player_state_extra(m)) for m in linked if player_project_bytes(m) and player_state_extra(m))
    loaded = (PROJECT_LOADED_DEFINE,) if has_loader(machines) else ()
    if not sized and not extras:
        return loaded
    return (PROJECT_SIZES_DEFINE + ''.join(('OPXY_PROJECT_BIG(%s,%d)' if bytes > PROJECT_STATE_DEFAULT else 'OPXY_PROJECT_SIZE(%s,%d)')
                                           % (name, bytes) for name, bytes in sized),
            *((PROJECT_EXTRAS_DEFINE + ''.join('OPXY_PROJECT_EXTRA(%s,%d)' % entry for entry in extras),) if extras else ()),
            *loaded)


def service_users(machines):
    """What a native build's services are chosen by: its machines' kinds, the features
    they declare ('trackControl', 'auxTrack', 'hidePages', 'padMix', 'synthShift': a synth's
    Shift row, whose presets and step locks use the drums and drum_locks services;
    'playedPad': a drum kit declaring SDK 1.21 or later, whose screen reads the played pad;
    'trackStage': a synth's track stage; 'kitControls': a drum kit declaring padVolume, padRandom,
    ampEnvelope or trackEnvelope, 'ampEnvelope' one declaring ampEnvelope and 'trackEnvelope' one
    declaring trackEnvelope; 'audioTransport': a machine
    whose screen shows its own audio; 'deviceIdentity': a machine of any kind declaring
    deviceIdentity; 'trackInstrument': a note player declaring it; 'controlUpdates', 'lifecycle',
    'saveShift', 'shiftButtons', 'noteSource', 'tonePitch': a note player declaring them;
    'kitTonePitch': a drum kit declaring tonePitch;
    'romFloat': a machine of any kind declaring romFloat; 'controlInteraction': a synth whose screen
    reads the last control touched),
    'lateBlocks' for a hardware-profiling build's late-block counter (configuration's `late`),
    'extension' when it links extension code (native builds link all of the collection's;
    settings extensions link none) or loads one from its file, the capabilities they declare ('master_filter',
    'drumline_page', 'sampleStudio': a sample_studio extension, which needs a sample-family
    machine or a drumline_page extension for the samples service), the registry
    capabilities its extensions declare (pattern_notes also selects pattern_cc for its queue), and 'loadable' when it loads a machine from its file; a
    loader base has every user a loaded machine can add (LOADER_BASE_USERS), so its services do
    not depend on which are named."""
    users = ([m.kind for m in machines] +
             (['extension'] if linked_extensions(machines) or getattr(machines, 'loaded_extensions', ()) else []) +
             (list(LOADER_BASE_USERS) if is_loader_base(machines)
              else ['loadable'] if has_loader(machines) else []))
    checkpoint = any('checkpoint' in e.actions for e in extensions_of(machines))
    inputs = (*extensions_of(machines), *getattr(machines, 'loaded_extensions', ()))
    studio = any(e.sample_studio for e in inputs)
    require(not studio or 'sample' in users or 'drum' in users or any(e.drumline_page is not None for e in inputs),
            'Sample Studio needs a sample-family machine in the build (the samples service)')
    control = is_loader_base(machines) or any(track_control(m) or 'hidePages' in m.definition for m in machines)
    return (users + (['checkpoint'] if checkpoint else []) +
            (['checkpointControl'] if checkpoint and control else []) + ['trackControl' for m in machines if track_control(m)] +
            ['auxTrack' for m in machines if track_control(m) and track_control(m).get('aux')] +
            ['controlNotes' for m in machines if track_control(m).get('inputNotes')] +
            ['hidePages' for m in machines if 'hidePages' in m.definition] +
            ['padMix' for m in machines if pad_mix(m)] +
            (['motion'] if any(e.motion for e in inputs) else []) +
            (['inputMonitor'] if any('monitor_input' in e.actions for e in inputs) else []) +
            (['live_input'] if any(e.live_input for e in inputs) else []) +
            ['synthShift' for m in machines if m.kind == 'synth' and synth_shift(m.definition)] +
            ['playedPad' for m in machines if m.kind == 'drum' and played_pad(m)] +
            ['trackStage' for m in machines if track_stage.track_stage(m) is not None] +
            ['kitControls' for m in machines if kit_controls(m)] +
            ['ampEnvelope' for m in machines if kit_controls(m) & 4] +
            ['trackEnvelope' for m in machines if kit_controls(m) & 8] +
            ['trackInstrument' for m in machines if player_instrument(m)] +
            [k for m in machines for k in player_lifecycle(m)] +
            ['shiftButtons' for m in machines if player_buttons(m)] +
            ['projectState' for m in machines if player_project_state(m)] +
            ['patternLoop' for m in machines if player_pattern_loop(m)] +
            ['globalState' for m in machines if player_global_state(m)] +
            ['noteSource' for m in machines if player_note_source(m)] +
            ['tonePitch' for m in machines if player_tone_pitch(m)] +
            ['kitTonePitch' for m in machines if kit_tone_pitch(m)] +
            ['audioTransport' for m in audio_telemetry.users(machines)] +
            ['deviceIdentity' for m in machines if declares_device_identity(m.definition) or
             m.definition['resources'].get('deviceSeed')] +
            [rom_float.KEY for m in rom_float.users(machines)] +
            ['controlInteraction' for m in machines if m.kind == 'synth' and includes_header([m], 'control_interaction')] +
            (['master_filter'] if any(e.master_processor is not None for e in inputs) else []) +
            (['drumline_page'] if any(e.drumline_page is not None for e in inputs) else []) +
            (['sampleStudio'] if studio else []) +
            [c for e in extensions_of(machines) for c in extensions.active_capabilities(e)] +
            (['pattern_cc'] if any('pattern_notes' in extensions.active_capabilities(e)
                                   for e in extensions_of(machines)) else []) +
            [c for e in getattr(machines, 'loaded_extensions', ()) for c in e.capabilities if c in extensions.ROOMS] +
            ([LATE_BLOCKS_USER] if collection_inputs(machines).get(LATE_BLOCKS) else []))


def supports_plain_extension(extension):
    return not extension.live_input and not extension.motion and 'monitor_input' not in extension.actions


def plain_extension_variants(services):
    variants = {}
    if 'input_overlay' in services:
        variants.update({f'sdk/{name}.o': 'input_overlay' for name in ('startup', 'screen_order')})
    if 'motion_runtime' in services:
        variants.update({f'sdk/{name}.o': 'motion_runtime' for name in
                         ('extension_runtime', 'extension_collection', 'extension_stock')})
    return variants


def selection_variants(services, selected_services):
    """Object paths for a selection that drops input services the collection compiled."""
    variants = {name: 'sdk/plain/' + Path(name).name
                for name, service in plain_extension_variants(services).items()
                if service not in selected_services}
    if {'aux', 'input_overlay'} <= services and 'input_overlay' not in selected_services:
        variants.update({f'sdk/{step}.o': f'sdk/{step}_plain.o' for step in ('aux_tracks', 'aux_hooks')})
    return variants


def object_services(machines, profile=None):
    """SDK object name -> the profile service it implements, for objects that implement one."""
    return {name: UNIT_SERVICES[step] for name, m, step in plan(machines, profile)
            if m is None and step in UNIT_SERVICES}


def data_symbols(profile, services):
    """The profile's data symbols (`data_symbols`): the names SDK code reads stock data through, defined in
    every link, at stock's address, or where the fast_memory capability moves its blocks when `services` has it
    (tooling/data_moves.py symbols, builder/core.mjs dataSymbols). An object naming one is the same in every build."""
    return data_moves.symbols(profile, services)


# The link-time symbols SDK code names stock addresses in SDRAM through (runtime/StockSymbol.hpp OPXY_STOCK):
# stock_<the address, eight lowercase hex digits>.
STOCK_SYMBOL = re.compile(r'stock_([0-9a-f]{8})')


def stock_imports(name, step, symbols, extensions=()):
    """Check each object before combining imports. A trusted reference cannot authorize another object."""
    imports = {symbol for symbol in symbols if STOCK_SYMBOL.fullmatch(symbol)}
    if imports:
        platform = name.startswith('sdk/') and step in SDK_UNITS
        adapter = step in ('voice', 'display', 'screen', 'registration', 'control', 'fx_object',
                           'sample_voice', 'player_object')
        # generate_processor_panel compiles the SDK display adapter into the extension's object, a build's or a file's.
        panel = any(e.master_processor is not None and (step, name) in (
            ('extension:' + e.id, f'sdk/extension_{e.id}.o'), ('extension', f'{e.id}/extension.o')) for e in extensions)
        require(platform or adapter or panel, f'{name}: stock symbols are private to platform code and generated adapters')
        for symbol in sorted(imports):
            require(any(low <= int(symbol[6:], 16) < high for low, high in (SDRAM, *ON_CHIP)),
                    f"{name}: {symbol} outside stock's memory")
    return imports


def stock_symbols(names, place=lambda address: address):
    """Each stock symbol among `names` (what a link's objects import), defined at its stock address, or where
    `place` puts that address (builder/core.mjs stockSymbols)."""
    return {name: place(int(m.group(1), 16)) for name in sorted(names) if (m := STOCK_SYMBOL.fullmatch(name))}


def number_suffixes(kind, own_screen=False):
    """A machine's link-time number symbols, after its prefix (configuration). By kind, not
    by name: an ID may extend another with "_fx" or "_screen"."""
    return (('_player_id', '_page_id') if kind == 'player' else ('_fx_id', '_fx_page_id') if kind == 'effect' else
            ('_engine_id', '_page_id', '_screen_page_id') if kind == 'sample' and own_screen else ('_engine_id', '_page_id'))


# The drum-kit controls' entry points that shared SDK units compiled with
# OPXY_KIT_CONTROLS call (DrumKitControls.hpp).
KIT_CONTROLS_CALLS = ('sdk_drum_kit_unpack', 'sdk_drum_kit_keeps', 'sdk_drum_kit_setup', 'sdk_drum_kit_edit',
                      'sdk_drum_amp_tick')


# Players' project state's entry points startup.cpp calls in every build (startup.PLAYER_CALLS): a
# selection without the player_project service resolves each to kit_absent, which answers 0.
PLAYER_PROJECT_FALLBACKS = dict.fromkeys(('sdk_player_project_' + call[1] for call in PLAYER_CALLS), 'kit_absent')


# The machine loader's entry points the preset scan and the aux track browser call in every build.
LOADER_CONTENT_CALLS = ('sdk_loader_preset_type', 'sdk_loader_dir_open', 'sdk_loader_dir_next', 'sdk_loader_dir_close',
                        'sdk_loader_content_read')
# And what the players' machine IDs ask it in every build with players (PlayerMachines.cpp): a loaded player's ID.
LOADER_PLAYER_ID = 'sdk_loader_player_id'
# What the project companion asks the players service in every build (ProjectCompanion.cpp): each player's ID and type.
PLAYER_MACHINE = 'sdk_player_machine'

# What the machine loader calls for a player's slot (Players.cpp register_player_page, sdk_player_become).
LOADER_PLAYER_CALLS = ('__ZN4opxy8platform20register_player_pageEPKNS0_6RecordEPKNS0_6ScreenE', 'sdk_player_become',
                       '__ZN4opxy8platform13player_objectEmPKPKv', '__ZN4opxy8platform12player_stateEPv')
# And for the state a project saved for one (PlayerLifecycle.cpp player_keep_state, player_kept, player_kept_install).
LOADER_LIFECYCLE_CALLS = ('__ZN4opxy8platform17player_keep_stateEPvm', '__ZN4opxy8platform11player_keptEmmPPKvPPKl',
                          '__ZN4opxy8platform19player_kept_installEmm')
# And for an extension's slot (ExtensionRuntime.cpp).
LOADER_EXTENSION_CALLS = ('sdk_extensions_built_in', 'sdk_extensions_hold', 'sdk_extensions_activate',
                          'sdk_extensions_release', 'sdk_extensions_running', 'sdk_extension_parts')


def service_fallbacks(services, shared=False):
    """What a selection that does not use a service gets for the service's entry points
    that shared objects (startup's included) import: kit_absent, which answers 0. Track
    control's saved data, the aux service's start, every call into the step-lock
    handles (startup.LOCK_CALLS), stock Drumline's second page (startup's
    sdk_drumline_get), the drum-kit controls' entry points the shared drum units
    call in a build with such a kit (DrumKitControls.hpp): each 0 is a kit without
    them, the mixer's two users (Mixer.cpp), the per-key sends and Sample Studio's
    player, either of which a build that links the mixer may lack; in a collection
    with a track stage, the mixer's begin the shared track call handler makes
    (track_call.s) when the build links no mixer; and, in a collection with the
    device identity, the master processor's receiver, which the identity's receiver
    then replaces with stock's own setter (DeviceIdentity.cpp). In a collection with both
    Sample Studio and a master processor (`shared`, master_shared), the master bus's shared
    handler's calls into each (MasterBus.cpp), which then runs stock's own code in its place.
    In every collection, players' project state's entry points (PLAYER_PROJECT_FALLBACKS), which
    startup.cpp calls whether or not a machine declares projectState, so it is one object, and
    the players' IDs and types the companion lists (PLAYER_MACHINE, ProjectCompanion.cpp): none
    without the players service. Without the loader, its players' IDs (LOADER_PLAYER_ID)."""
    fallbacks = {}
    if 'multi_lfo' in services:
        # Shared companion, controller and CPU units can outlive the selection.
        fallbacks['multi_lfo'] = dict.fromkeys(
            ('sdk_multi_lfo_' + name for name in ('enabled', 'any', 'save', 'load_begin', 'load_byte', 'load_end', 'tick',
                                                    'clear', 'frame', 'capture', 'compare', 'can_restore', 'recall', 'animation_read', 'animation_receive', 'animation_amount',
                                                    'save_buffer', 'save_done', 'section_version', 'checkpoint')),
            'kit_absent')
        fallbacks['multi_lfo']['sdk_lfo_reserve'] = 'kit_absent'
        fallbacks['master_bus'] = {'sdk_master_receive': 'kit_absent'}
        fallbacks['device_identity'] = {'sdk_identity_receive': 'kit_absent'}
    if 'control' in services:
        fallbacks['control'] = dict.fromkeys(('sdk_control_kept_write', 'sdk_control_kept_load'), 'kit_absent')
    if 'aux' in services:
        fallbacks['aux'] = dict.fromkeys(('sdk_aux_startup', 'sdk_aux_machine_menu', 'sdk_aux_machine_turn'), 'kit_absent')
        if 'multi_lfo' in services:
            # Four LFOs calls it only while off (MultiLfoAudioStock.cpp). A loader base has the aux service, and any
            # other build with Four LFOs has it built in, so always on.
            fallbacks['aux']['sdk_lfo_aux_publish'] = 'kit_absent'
    if 'extensions' in services:
        fallbacks['input_monitor'] = {'sdk_input_monitor_startup': 'kit_absent'}
        # The extension grid asks pattern_cc for queued launches: none without it.
        fallbacks.setdefault('pattern_cc', {})['sdk_pattern_cc_queued'] = 'kit_absent'
    # The companion writes and applies open-xy.launchpad through pattern_cc;
    # without it there is no key/scale section.
    fallbacks.setdefault('pattern_cc', {}).update(dict.fromkeys(
        ('sdk_pattern_cc_project_reset', 'sdk_pattern_cc_project_get', 'sdk_pattern_cc_project_set'),
        'kit_absent'))
    # The companion also reads and writes the launchpad settings and snapshot
    # blob through pattern_notes; without it the section carries only key/scale.
    fallbacks.setdefault('pattern_notes', {}).update(dict.fromkeys(
        ('sdk_pattern_notes_project_size', 'sdk_pattern_notes_project_byte',
         'sdk_pattern_notes_project_begin', 'sdk_pattern_notes_project_byte_in',
         'sdk_pattern_notes_project_apply'), 'kit_absent'))
    if 'extensions' in services or 'aux_menu' in services or 'pattern_notes' in services:
        fallbacks['live_input'] = dict.fromkeys(('sdk_live_input_publish', 'sdk_live_input_option_bits',
                                                'sdk_live_input_rendered', 'sdk_live_input_turn',
                                                'sdk_live_input_page', 'sdk_live_input_toggle_page',
                                                'sdk_live_input_caption', 'sdk_live_input_page_hint'), 'kit_absent')
    if 'input_audio' in services:
        fallbacks.setdefault('input_monitor', {})['sdk_input_monitor_audio'] = 'kit_absent'
    if 'input_overlay' in services:
        fallbacks['input_overlay'] = {'sdk_input_monitor_frame': 'kit_absent'}
    if 'drum_locks' in services:
        fallbacks['drum_locks'] = dict.fromkeys(('sdk_step_locks_' + call[1] for call in LOCK_CALLS), 'kit_absent')
        # The step-lock hook's next step (LockHandles.cpp sdk_lock_step): the players' pattern
        # loops when the build links them; kit_absent, which does nothing, otherwise.
        fallbacks['player_loops'] = {'sdk_player_loop_note': 'kit_absent'}
    if 'players' in services:
        # Players.cpp's GUI frame calls the players' device-wide state (PlayerGlobal.cpp);
        # kit_absent, which does nothing, in a build without a player declaring globalState.
        fallbacks['player_global'] = {'sdk_player_global_frame': 'kit_absent'}
    # Every build: project companions ask for the current master processor (MasterFilterState.cpp), an extension's.
    # A build with extensions: startup.cpp has the runtime take the built-in ones, which a selection may leave out.
    fallbacks['extensions'] = dict.fromkeys(('sdk_extensions_master', *(('sdk_extensions_built_in',) if 'extensions' in services
                                                                        else ())), 'kit_absent')
    # Every build: startup.cpp calls them whether or not a machine declares projectState (startup.PLAYER_CALLS).
    fallbacks['player_project'] = dict(PLAYER_PROJECT_FALLBACKS)
    # Every build: the preset scan (Presets.cpp) and the aux track browser (AuxTracks.cpp) ask the machine loader for
    # the content a loaded synth's .xymod carries; a build without it answers 0 (AuxTracks.cpp checks which).
    fallbacks['loadable'] = dict.fromkeys((*LOADER_CONTENT_CALLS, LOADER_PLAYER_ID), 'kit_absent')
    # Every build: the project companion lists the players' types by ID (open-xy.player-types); none without players.
    fallbacks['players'] = {PLAYER_MACHINE: 'kit_absent'}
    if 'checkpoint' in services:
        fallbacks['checkpoint'] = dict.fromkeys(('sdk_checkpoint_backend', 'sdk_checkpoint_discard'), 'kit_absent')
    if 'checkpoint_control' in services:
        fallbacks['checkpoint_control'] = {'sdk_checkpoint_control_support': 'kit_absent'}
    if {'checkpoint', 'samples'} <= services:
        fallbacks.setdefault('samples', {})['sdk_sample_machine'] = 'kit_absent'
    if 'drumline' in services:
        fallbacks['drumline'] = {'sdk_drumline_service': 'kit_absent'}
    if 'mixer' in services:
        fallbacks['drum_sends'] = dict.fromkeys(MIXER_SENDS, 'kit_absent')
        fallbacks['sample_studio'] = dict.fromkeys(MIXER_STUDIO, 'kit_absent')
    if 'track_stage' in services:
        fallbacks['mixer'] = {'sdk_mixer_begin': 'kit_absent'}
    if 'block_trims' in services:
        # The trimmed track mixes ask whether a key of the track sends its own amount (track_hooks.s): none without the mixer.
        fallbacks.setdefault('mixer', {})['sdk_mixer_kept'] = 'kit_absent'
    # Also where the site declares them (site_features): its shared drum units then call them in every build.
    if 'kit_controls' in services or 'kit_controls' in site_features():
        fallbacks['kit_controls'] = dict.fromkeys(KIT_CONTROLS_CALLS, 'kit_absent')
    if 'device_identity' in services:
        # The global parameter receiver's next step after the device identity's
        # (DeviceIdentity.cpp): the master bus's (a master processor's or Sample
        # Studio's); kit_absent tells it to call stock's own setter instead.
        fallbacks.setdefault('master_bus', {})['sdk_master_receive'] = 'kit_absent'
    if 'player_buttons' in services:
        # The queued key dispatch's next step after a player's Shift buttons (PlayerButtons.cpp):
        # the extensions' router when the build links it; kit_absent tells it to call stock's
        # own dispatcher instead.
        fallbacks.setdefault('extensions', {})['sdk_extensions_key'] = 'kit_absent'
    if 'kit_tone' in services:
        # A drum kit's reading of its voice's tone offset (opxy/tone.hpp): the tone_voices service's
        # when the selection has a player declaring tonePitch; kit_absent, which answers 0 (no
        # player gives offsets), otherwise, so a kit alone links none of its hooks or memory.
        fallbacks['tone_voices'] = {'sdk_tone_voice_offset': 'kit_absent'}
    if 'loadable' in services:
        # The loader dispatches telemetry and L2 in one saved register frame after stock's tick, and asks L2 whose
        # code crashed there. With full memory it counts its blocks in the shared pool (SharedPool.hpp).
        # A build without the players' service has no player to register a page for or to activate.
        fallbacks['players'].update(dict.fromkeys(LOADER_PLAYER_CALLS, 'kit_absent'))
        fallbacks['player_lifecycle'] = dict.fromkeys(LOADER_LIFECYCLE_CALLS, 'kit_absent')
        # A player's room going back to the heap, and whose State a waiting player's saved bytes go with (LoadRooms.hpp,
        # LoadStandIns.hpp): a build without the project service takes no room (only that service asks for one), so no
        # waiting player has banks and kit_absent, which answers 0, is never asked.
        fallbacks['player_project'].update(dict.fromkeys(('sdk_player_project_forget', 'sdk_player_state_track',
                                                          'sdk_player_project_spilled'), 'kit_absent'))
        fallbacks['track_stage'] = {'sdk_track_stages_changed': 'kit_absent'}
        # A build with the loader that isn't a base for any file: no tape machine comes from one.
        fallbacks.setdefault('tape', {}).update(dict.fromkeys(('sdk_tape_attach', 'sdk_tape_number'), 'kit_absent'))
        fallbacks['extensions'].update(dict.fromkeys(LOADER_EXTENSION_CALLS, 'kit_absent'))
        # What the first answer starts for an extension that monitors the input or processes the master bus.
        fallbacks.setdefault('input_monitor', {})['sdk_input_monitor_startup'] = 'kit_absent'
        fallbacks.setdefault('master_filter', {})['sdk_master_loaded'] = 'kit_absent'
        # What a sample engine's activation asks of the analyses' cache: no such engine loads without the service.
        fallbacks.setdefault('samples', {})['_sdk_sample_cache_again'] = 'kit_absent'
        fallbacks['full_memory'] = dict.fromkeys(('sdk_pool_state', 'sdk_pool_h_malloc', 'sdk_pool_loaded_malloc'), 'kit_absent')
        fallbacks.setdefault('telemetry', {}).update(
            dict.fromkeys(('sdk_telemetry_audio_service', 'sdk_telemetry_forget'), 'kit_absent'))
        fallbacks.setdefault(l2_loader.SERVICE, {}).update(
            dict.fromkeys(('sdk_l2_tick', 'sdk_l2_add', 'sdk_l2_remove', 'sdk_l2_where', 'sdk_l2_owner'), 'kit_absent'))
    if 'l2_loader' in services:
        fallbacks.setdefault(l2_loader.SERVICE, {})['sdk_l2_startup'] = 'kit_absent'
        # The on-chip loader's tick runs stock's background service through the audio transport's handler when
        # the build links it; kit_absent tells it to call stock's own routine (l2_loader_hooks.s).
        fallbacks.setdefault('telemetry', {})['sdk_telemetry_tick'] = 'kit_absent'
    if 'extensions' in services:
        fallbacks.setdefault('control', {}).update(dict.fromkeys(
            ('sdk_control_key_offer', 'sdk_control_track_key', 'sdk_control_record_key'), 'kit_absent'))
    if 'telemetry' in services:
        fallbacks.setdefault('tape', {})['sdk_tape_owner'] = 'kit_absent'
    if 'samples' in services:
        # A pad copied or pasted is offered to a tape machine first (tape/TapeHost.cpp).
        fallbacks.setdefault('tape', {}).update(dict.fromkeys(('sdk_tape_lift_paste', 'sdk_tape_lift_copied'), 'kit_absent'))
    if 'track_stage' in services:
        fallbacks.setdefault('tape', {}).update(dict.fromkeys(('sdk_tape_stage_play', 'sdk_tape_stage_track'), 'kit_absent'))
    if shared:
        fallbacks.setdefault('tape', {}).update(dict.fromkeys(MASTER_TAPE_BUS, 'kit_absent'))
        fallbacks.setdefault('master_filter', {}).update(dict.fromkeys(MASTER_PROCESSOR_BUS, 'kit_absent'))
        fallbacks.setdefault('sample_studio', {}).update(dict.fromkeys(MASTER_STUDIO_BUS, 'kit_absent'))
    return fallbacks


# What Mixer.cpp calls at each of the mixer's sites: the per-key sends' entry points and
# Sample Studio's player's.
MIXER_SENDS = ('sdk_drum_send_begin', 'sdk_drum_send_voice', 'sdk_drum_send_gain', 'sdk_drum_send_own_mix',
               'sdk_drum_send_kept')
MIXER_STUDIO = ('sdk_studio_mixer_begin', 'sdk_studio_voice', 'sdk_studio_gain', 'sdk_studio_level')
# What the master bus's shared handler calls (MasterBus.cpp): the master processor's entries
# and Sample Studio's player's.
MASTER_PROCESSOR_BUS = ('sdk_processor_process', 'sdk_processor_receive')
MASTER_STUDIO_BUS = ('sdk_studio_master', 'sdk_studio_receive')
MASTER_TAPE_BUS = ('sdk_tape_source', 'sdk_tape_master', 'sdk_tape_receive')


def absent_extension_symbols(e):
    """The accessor an unselected extension's object defines, which resolves to
    kit_absent (null), as builder/core.mjs linkKit resolves it."""
    return {f'sdk_extension_{e.id}_entry': 'kit_absent'}


def absent_numbers(absent):
    """Unselected machines have no numbers (builder/core.mjs numberSymbols): each number
    symbol they have, a sample engine's own screen page included, is 0. No object a
    selection links names them."""
    return {m.prefix + suffix: 0 for m in absent
            for suffix in number_suffixes(m.kind, m.kind == 'sample' and m.display != 'stock')}


# What a project companion holds besides open-xy.control, open-xy.locks and open-xy.players
# (ProjectCompanion.cpp locks_budget): its envelope and sections, and each machine it lists.
COMPANION_FIXED_BYTES = 2048
COMPANION_MACHINE_BYTES = 128
# open-xy.locks at its most (LockHandles.cpp): the step-lock pool's whole saved form
# (LockPool.hpp kSavedBytes, 24 KiB) in base64, and the section around it.
LOCKS_SECTION_MOST = 24 * 1024 // 3 * 4 + 96
# open-xy.parts, naming the players' part or saying it went unwritten, with a margin
# (ProjectCompanion.cpp kPartsRoom): taken from the locks' room too.
COMPANION_PARTS_BYTES = 200
# Charge up to the v3 size. Additional v4 rows have a separate 80 KiB allowance.
LFO_SECTION_MOST = ((16 * 106 + 2) // 3) * 4 + 96


def check_companion_room(machines, services):
    """A save keeps every step lock in the companion, which every reader takes up to
    definitions.COMPANION_LIMIT, beside its machines (its players can go to their part). A
    collection with the step-lock service whose machines would leave the locks less than their
    most is refused rather than have a save leave locks out."""
    from ..definitions import COMPANION_LIMIT
    if 'drum_locks' not in services:
        return
    need = COMPANION_FIXED_BYTES + COMPANION_MACHINE_BYTES * len(machines) + LOCKS_SECTION_MOST + COMPANION_PARTS_BYTES
    if 'multi_lfo' in services:
        need += LFO_SECTION_MOST
    require(need <= COMPANION_LIMIT,
            f'{len(machines)} machines leave a project companion less room than its step locks can take: '
            f'{need} bytes of the {COMPANION_LIMIT} it holds. Select fewer machines')


def selected_services(profile, machines):
    """The build capabilities and services the whole collection selects (idle's adapters follow it)."""
    from . import active_services, service_users
    return active_services(profile, service_users(machines))
