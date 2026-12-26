"""SDK adapters for every machine kind: generated bindings, registration and catalog entries.

Machine code implements plain C++ callbacks. These adapters supply the stock
object layouts, method tables, storage, registration and menu entries:

- synth: initialize/start/destroy/render over Voice and Shared state, with a
  drawing display;
- sample: flag-1 synth registration that receives the track's sample;
- effect: send-FX registry object with in-place stereo processing.
"""
import copy
import json
import math
from pathlib import Path
from typing import NamedTuple

from .. import boundary, platform_files
from .. import audio_telemetry
from ..benchmark import append_callback
from ..definitions import (output_gain, output_level, KIT_CONTROLS_SDK, PLAYER_LIFECYCLE_OPTIONS, SDK_1_25, SHIFT_BUTTONS, TRACK_INSTRUMENT_SDK, extended_display, ROOT, STOCK_VOICES, SYNTH_POSITIONS, SYNTH_SHIFT_ENTRIES, control_positions, hidden_pages, paged,
                          shift_choices, shift_field, shift_parameters, stock_shift_codes, synth_shift,
                          validate_definition)
from ..formats import require
from ..stock_tables import REGISTRATION as RELOCATED
from ..voice_heap import STANDARD, on_heap, placement
from .. import track_stage


# Preserve the existing tooling imports for callers and external build scripts.
from .common import (
    DEFAULT_LEVEL, DEFAULT_PRESET_TEMPLATE, Row, SHIFT_SLOT, TEMPLATES, expand, host_tables,
    level_values, stock_identity
)
from .synth import (
    DRUM_IDLE, VOICE_IDLE, audio_preview_values, audio_voice_values, generate_voice,
    generate_loaded_voice, generate_voice_preview, idle_values, voice_values
)
from .controls import (
    CONTROL_USINGS, SHIFT_ROW, check_track_controls, companion_row, control_callbacks,
    control_cycles, enum_steps, generate_control, generate_project_companion_table,
    generate_synth_controls, generate_track_controls, lfo_row, shift_row_tables, synth_control_row,
    track_control, track_control_row
)
from .drum import (
    DRUM_KEYS, PLAYED_PAD_SDK, drum_row, drum_transport, generate_drum_callbacks, kit_amp_defaults,
    kit_controls, kit_row, kit_tone_pitch, model_edit, model_edit_row, pad_mix, played_pad,
    selected_key, send_row, sends_per_key
)
from .player import (
    PLAYER_CATALOG_OFFSET, generate_player_object, generate_player_preview, generate_player_table,
    player_buttons, player_global_state, player_global_values, player_instrument, player_lifecycle,
    player_loop_values, player_note_source, player_pattern_loop, player_project_bytes,
    player_project_state, player_row, player_run_after_reset, player_saved_values, player_shift_row,
    player_shift_values, player_state_extra, player_tone_pitch, player_turns, player_turns_values
)
from .effect import (
    EFFECT_PREVIEW_BUFFER, EFFECT_PREVIEW_FILL, EFFECT_PREVIEW_TICKS, EFFECT_PREVIEW_TRANSPORT,
    EFFECT_STATE_BYTES, FX_BUFFER_DECLS_L2, FX_BUFFER_INIT, FX_BUFFER_INIT_L2, SEND_HOLD_ENDLESS,
    SEND_HOLD_MARGIN, SEND_HOLD_UNDECLARED, SHIFT_DECLS, SHIFT_PRELUDE, STOCK_CATALOG, dry_level,
    effect_audio_values, effect_bus_values, effect_preview_audio, generate_effect_preview,
    generate_fx_object, generate_third_send_table, send_hold, third_send_effects
)
from .display import (
    audio_binding, display_extension, display_input_type, drawing_layout, encoder_binding,
    extended_frame, extended_layout, generate_display, generate_extended_display, generate_loaded_display,
    generate_extended_screen, generate_screen, generate_screen_order, levels_binding, player_frame,
    screen_bytes
)
from .registration import (
    AUX_CHOICES, AUX_FOLDERS, AUX_PRESETS, AUX_ROLES, aux_preset_files, catalog_defaults,
    catalog_entry, check_aux_presets, default_preset, generate_registration,
    generate_registration_stock, preset_files, preset_path, stock_labels
)
from .sample import (
    SAMPLE_SERVICES, generate_sample_callbacks, generate_sample_voice, sample_callbacks,
    sample_refusal, sample_row
)
