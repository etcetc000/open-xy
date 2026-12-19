"""Source paths for the versioned platform. Object and service names stay independent of paths."""
from .pipeline import ROOT

BASE = 'sdk/platform/opxy-1.2.1'
PLATFORM = ROOT / BASE
COMMON = ROOT / 'sdk/platform/common/extension'
DOMAINS = {
    'audio': (
        'amp_envelope.hpp', 'audio_owner.hpp', 'dsp_block.cpp', 'dsp_block_hooks.s', 'fx_object.cpp.in',
        'idle_cut.cpp', 'idle_cut.hpp', 'master_bus.cpp', 'mixer.cpp', 'mixer_hooks.s', 'send_bus.hpp',
        'send_fade.hpp', 'send_fx.cpp', 'settles.hpp', 'voice.cpp.in', 'voice_clock.s', 'voice_heap.hpp',
        'voice_heap_arena.cpp.in', 'voice_zero.hpp',
    ),
    'benchmark': (
        'benchmark.cpp', 'benchmark.hpp', 'benchmark_clock.s', 'benchmark_drum.cpp.in',
        'benchmark_effect.cpp.in', 'benchmark_mix.hpp', 'benchmark_sample.cpp.in',
    ),
    'display': (
        'extended_drawing.hpp', 'extended_retained.hpp', 'glyph_atlas.hpp', 'path_geometry.hpp',
        'retained_drawing.hpp', 'rgba_palette.hpp', 'screen.hpp', 'screen.svg', 'screen_drawing.hpp',
        'screen_header.hpp', 'screen_hooks.s', 'screen_order.cpp.in', 'screen_order.hpp', 'screen_player.hpp',
        'screen_player_drawing.hpp',
    ),
    'drum': (
        'drum_amp_envelope.cpp', 'drum_controls_stock.cpp', 'drum_display_stock.cpp', 'drum_filter.hpp',
        'drum_hold_strip.hpp', 'drum_hooks.s', 'drum_kit_controls.cpp', 'drum_kit_controls.hpp',
        'drum_kit_voice.hpp', 'drum_lock_store.hpp', 'drum_locks.cpp', 'drum_locks.hpp', 'drum_machines.cpp',
        'drum_machines.hpp', 'drum_model_edit.hpp', 'drum_page.s', 'drum_send.cpp', 'drum_send.hpp',
        'drum_send_hooks.s', 'drum_storage.hpp', 'drum_synthesis_stock.cpp', 'drum_track_envelope.cpp',
        'drum_trigger.cpp', 'drum_values.hpp', 'drum_values_stock.cpp', 'drum_voice.cpp.in', 'drumline.cpp',
        'drumline.hpp', 'drumline_hooks.s', 'drumline_page.hpp', 'kit_screen.hpp', 'lock_handles.cpp',
        'lock_handles.hpp', 'lock_pool.hpp', 'pad_assignment.s', 'pad_assignment_stock.cpp',
    ),
    'extension': (
        'extension_stock.cpp', 'input_monitor.hpp', 'input_monitor_absent.cpp', 'input_monitor_audio.cpp',
        'input_monitor_hooks.s', 'input_monitor_popup.hpp', 'input_monitor_stock.cpp', 'input_monitor_ui.cpp',
        'live_input_hooks.s', 'live_input_menu.cpp', 'live_input_stock.cpp', 'live_input_transport.hpp',
        'master_filter.hpp', 'master_filter_hooks.s', 'master_filter_panel.cpp', 'master_filter_state.cpp',
        'master_filter_stock.cpp', 'master_processor.hpp', 'master_processor_panel.hpp',
        'sample_studio_audio.cpp', 'sample_studio_hooks.s', 'sample_studio_host.cpp', 'usb_host.cpp',
    ),
    'player/lifecycle': (
        'player_lifecycle.cpp', 'player_lifecycle_hooks.s', 'player_loops.cpp', 'player_project.cpp',
        'player_global.cpp',
    ),
    'player': (
        'note_activity.cpp', 'note_activity.hpp', 'note_container.hpp', 'player_activity.hpp',
        'player_buttons.cpp', 'player_controls.hpp', 'player_drawing.cpp.in',
        'player_handoffs.hpp', 'player_hooks.s',
        'player_lifetimes.hpp', 'player_object.cpp.in', 'player_page.cpp.in',
        'player_plans.hpp', 'player_source_hooks.s', 'players.cpp', 'players.hpp',
        'tone_pitch.cpp', 'tone_pitch.hpp', 'tone_pitch_hooks.s', 'tone_voices.cpp', 'tone_voices_hooks.s',
        'track_instrument.cpp', 'track_instrument_hooks.s',
    ),
    'project': (
        'checkpoint.cpp', 'checkpoint.hpp', 'checkpoint_control.cpp', 'checkpoint_control.hpp',
        'file_delete.hpp', 'presets.cpp', 'project_companion.cpp', 'project_companion.hpp', 'project_files.hpp',
    ),
    'runtime': (
        'barrier.hpp', 'device_identity.cpp', 'device_identity_hooks.s', 'floor_hooks.s', 'hook.inc', 'hook.s',
        'l2_data.hpp', 'l2_loader.cpp', 'l2_loader.hpp', 'l2_loader_hooks.s', 'late_blocks.cpp',
        'late_blocks.hpp', 'machine_record.hpp', 'machine_tables.cpp', 'output_slack.cpp', 'output_slack.hpp',
        'output_slack_hooks.s', 'profiling.s', 'registration.cpp', 'registration.hpp',
        'registration_stock.cpp.in', 'startup.cpp.in', 'startup_exit.s', 'startup_label.s.in', 'stock.hpp',
    ),
    'sample': (
        'sample_cache.cpp', 'sample_cache.hpp', 'sample_cache_hooks.s', 'sample_cache_stock.cpp',
        'sample_callbacks.cpp', 'sample_hooks.s', 'sample_machines.cpp', 'sample_machines.hpp',
        'sample_overview.cpp', 'sample_overview.hpp', 'sample_overview_stock.cpp', 'sample_preview.hpp',
        'sample_progress.cpp', 'sample_progress_stock.cpp', 'sample_slice_clock.cpp', 'sample_slice_clock.hpp',
        'sample_slice_entry.cpp', 'sample_voice.cpp.in', 'sample_voice_refusal.cpp.in', 'stock_browser.cpp',
        'stock_browser.hpp', 'stock_sample.hpp',
    ),
    'synth': (
        'keyboard_octaves.cpp', 'keyboard_octaves.hpp', 'lfo.cpp', 'lfo.hpp', 'lfo_hooks.s', 'lfo_stock.cpp',
        'shift_row.hpp', 'synth_controls.cpp', 'synth_controls.hpp', 'synth_pages.cpp', 'synth_shift.hpp',
        'synth_shift_hooks.s', 'track_stage.cpp', 'track_stage.hpp', 'track_stage_voice.cpp.in',
    ),
    'telemetry': (
        'audio_telemetry.hpp', 'audio_transport_native.hpp', 'control_interaction_native.inc',
        'encoder_activity.hpp', 'output_levels.hpp', 'telemetry_hooks.s', 'telemetry_native.cpp',
        'telemetry_registry.cpp',
    ),
    'track': (
        'aux_brain.cpp', 'aux_brain.hpp', 'aux_brain_hooks.s', 'aux_hooks.s', 'aux_menu.cpp', 'aux_menu_hooks.s',
        'aux_tracks.cpp', 'track_call.s', 'track_control.cpp', 'track_control.hpp', 'track_control_hooks.s',
        'track_control_project.cpp', 'track_hooks.s',
    ),
}
PATHS = {name: domain + '/' + name for domain, names in DOMAINS.items() for name in names}
INCLUDES = (PLATFORM, *(PLATFORM / d for d in DOMAINS), COMMON)
FLAGS = tuple('-I' + str(folder) for folder in INCLUDES)


def relative(name):
    """A source basename or an already domain-qualified path."""
    return PATHS.get(name, name)
