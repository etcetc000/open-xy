"""Machine discovery: each machine folder's machine.json declares what the SDK builds.

A machine lives in machines/<id>/ or in a folder of its own anywhere, such as
its own repository. Its definition's id is its stock name: the engine type the
device lists, its catalog and preset entries, its screen file and its symbol
prefix. machine.json declares the kind, the SDK version it targets and build
inputs; a sample engine also names the stock sampler it forks. Each build's
layout gives the machine its engine, effect and page numbers. Saved presets and
Open-XY layouts refer to the name and numbers, so they never change once
published; the SDK checks them against the stock tables and the collection.
"""
from dataclasses import dataclass, replace
import json
import os
from pathlib import Path
import re
import sys

from ..definitions import (OUTPUT_GAIN_SDK, KEPT_POOL_BYTES, KEPT_RECORD_BYTES, PLAYERS_PART_LIMIT, PROJECT_STATE_DEFAULT, AUDIO_SDK, AUDIO_SDK_KEYS, DEVICE_IDENTITY_SDK, PLAYER_BUTTONS_SDK, PLAYER_LOOP_SDK, PLAYER_PROJECT_STATE_SDK, PLAYER_TIMED_STEP_SDK, PLAYER_TURNS_SDK, NOTE_SOURCE_SDK, TONE_PITCH_SDK, PLAYER_LIFECYCLE_OPTIONS, PLAYER_LIFECYCLE_SDK, ROM_FLOAT_SDK, DRUM_KIT_CONTROLS, EXTENDED_SCREENS_SDK, EXTENDED_SDK, KIT_CONTROLS_SDK, SDK_1_25, extended_display, ROOT, SDK_1_2_TEXTS, SDK_1_6_TEXTS, SDK_1_7_NODES, STOCK_VOICES, TRACK_ENVELOPE_SDK, TRACK_INSTRUMENT_SDK, paged,
                          shift_parameters, stock_name, synth_shift, validate_definition)
from ..contributors import validate_native_assembly
from ..formats import require
from ..memory import LAYOUT_STEP, mib_name
from .. import track_stage, voice_heap
from ..pipeline import config


# Preserve the existing tooling imports for callers and external build scripts.
from .model import (
    ASSEMBLY_SUFFIXES, FIELDS, ICON, IGNORED, KINDS, Machine, NATIVE, NATIVE_FIELDS, NATIVE_NAME,
    NATIVE_SOURCE_BYTES, NATIVE_STACK_BYTES, NATIVE_STATE_BYTES, NATIVE_UNITS, NativeUnit,
    PRESET_BYTES, PRESET_COUNT, PRESET_NAME, RECORD_KINDS, REGION_FLAGS, REGION_GAIN,
    REGION_INTEGERS, REGION_NEUTRAL, REGION_REQUIRED, SAMPLE_BASES, SAMPLE_BYTES, SAMPLE_COUNT,
    SAMPLE_NAME, SAMPLE_RATE, Sample, WAVE_FORMAT_EXTENSIBLE, WAVE_FORMAT_PCM, _WARNED_RELEASE,
    by_kind, record_order, tree
)
from .versions import IDLE_SDK, MACHINE_TITLE_SDK, PLAYER_DRAWING_SDK, SDK_VERSION, require_sdk, sdk_version
from .discovery import (
    COLLECTION_INPUTS, GRAYSCALE_HEADERS, GRAYSCALE_HEADER_BYTES, GRAYSCALE_HEADER_SUFFIXES,
    WINDOWS, _relative, collection, graphics_path, graphics_variant, grayscale_headers, long_path,
    machine_at, read_collection, relative_path
)
from .validation import (
    COMMENTS, DEVICE_IDENTITY_READER, LITERALS, NAMESPACE_BLOCK, PREPROCESSOR, RUNNING, STEP_NAME,
    TIMED_STEP, TRACK_INSTRUMENT, UNNAMED, check_identity, check_kept_room, check_player_steps,
    check_players_part, check_preset, check_region, check_request, defines_running,
    drum_preset_regions, fits, kept_room, namespace_steps, player_steps, players_part_bytes,
    project_room, read_native, read_presets, read_samples, reads_device_identity,
    reads_sample_overview, reads_track_instrument, reject_constant, requested_numbers, sample_path,
    wav_format
)
from .layout import (
    BUNDLE_CATALOG, FIXED_NUMBERS, LAYOUT_FORMAT, RESERVED_NAME, SITE_FEATURES, assign_numbers,
    check_layout_numbers, check_reserved, fnv1a, held_reservations, layout_document, layout_memory,
    number_layout, number_pools, occupied, owns_page, preferred, read_layout, reserved_name,
    site_features, site_reserved, with_reserved
)
