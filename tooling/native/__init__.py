"""Build, package and verify a collection of machines for stock OP-XY 1.2.1. No device operations.

Every machine in the collection is compiled and linked into one module
inside the 2 MiB reservation with relocated engine and screen tables. Object
names are part of the published browser kit (its linker orders objects by name),
so their naming scheme is fixed.
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import concurrent.futures
import copy
import dataclasses
import functools
import hashlib
import json
import os
import pickle
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import threading
import time
import xml.etree.ElementTree as ET

from .. import audio_telemetry, benchmark, data_moves, extensions, full_memory, hot_code, object_cache, l2_escape, l2_hot, l2_loader, load_governor, records, release_floor, rom_float, runtime, screen, startup_label, stock_content, stock_limits, stock_tables, track_stage, voice_heap
from ..adapters import (kit_controls, model_edit, pad_mix, player_buttons, player_instrument, player_note_source, player_tone_pitch, kit_tone_pitch, player_lifecycle, player_turns, player_global_state, player_pattern_loop, player_run_after_reset, player_project_state, player_project_bytes, player_state_extra, played_pad, aux_preset_files, catalog_entry,
                       check_aux_presets, check_track_controls, generate_control, generate_display, generate_fx_object,
                       generate_player_object, generate_registration, generate_registration_stock, generate_sample_voice,
                       generate_screen, generate_screen_order, generate_voice, preset_files, track_control)
from .. import boundary, platform_files
from ..contributors import validate_source_boundary
from ..definitions import PLAYER_TIMED_STEP_SDK, device_identity as declares_device_identity, extended_display, paged, shift_parameters, synth_shift
from ..firmware import active_services, assemble, hook_instruction, hook_symbol, hook_target, patch_active
from ..formats import elf32, elf_sections, require, sha
from ..machines import (COLLECTION_INPUTS, FIXED_NUMBERS, site_features, by_kind, collection, layout_document, layout_memory, read_collection, read_layout,
                       sample_path, tree)
from ..memory import CHOICES as MEMORY_CHOICES, EXPANDED, EXPANDED_SCRIPT, FULL, FULL_SCRIPT, STANDARD, linker_text, memory_of, memory_profile
from ..memory import mib_name as memory_label_size, summary as memory_label
from ..pipeline import (NO_WINDOW, PROFILE, ROOT, add_overwrite_argument, check_patch_boundaries, child, config, document, execute,
                       fresh_output, host_pins, host_platform,
                       hidden_process, read, require_release_host, resolve_toolchain, save_json, tool_paths)
from ..startup import LOCK_CALLS, PLAYER_CALLS, generate as generate_startup
from ..language import DEVICE_STD
from ..svg_safety import ARTWORK_LIMIT, SVG_ELEMENTS, SVG_NUMERIC, SVG_INHERITED, NUMBER, validate_nodes, validate_xml


# Preserve the existing tooling imports for callers and external build scripts.
from .settings import (
    ALLOWED_SECTIONS, ANALYSIS, CXX_FLAGS, Collection, DEFINITIONS, KERNEL_ASM, LINKER,
    MAX_COMPILER_FILE, RUNTIME_ASM, RUNTIME_CXX, STOCK_CONTENT, TARGET, TELEMETRY_DEFINITIONS,
    TEMPLATES, build_settings, collection_inputs, configuration, extensions_of, fixed_after,
    linked_extensions, subset
)
from .units import (
    CPU_EXTENSION, HOT_CODE_ASM, HOT_CODE_DEFINE, KIT_CONTROLS_DEFINE, L2_DATA_DEFINE,
    L2_PLACEMENT_DEFINE, L2_WIDE_DEFINE, LATE_BLOCKS, LATE_BLOCKS_DEFINE, LATE_BLOCKS_USER, LOADABLE_BASE, LOADER_BASE_USERS,
    MASTER_SHARED_DEFINE, MODEL_EDIT_DEFINE, PLAIN_SOURCES, PLAYER_BUTTONS_DEFINE,
    PLAYER_INSTRUMENT_DEFINE, PLAYER_LIFECYCLE_DEFINES, PLAYER_NOTE_SOURCE_DEFINE,
    PLAYER_TONE_PITCH_DEFINE, PLAYER_TURNS_DEFINE, PROJECT_EXTRAS_DEFINE, PROJECT_LOADED_DEFINE, PROJECT_ROOM_DEFINE,
    PROJECT_SIZES_DEFINE, SAMPLE_STUDIO_ASSET, SAMPLE_STUDIO_UNITS, SDK_UNITS, SHARED_HEADERS,
    SPLIT_UNITS, UNIT_HEADERS, UNIT_HOST, UNIT_SERVICES, UNIT_SOURCES, base_plan, build_sdk_unit, built_in,
    check_unit_sources, compile_unit_source, control_interaction_unit, controls_defines, has_loader, host_units,
    hot_code_offered, hot_code_on, includes_header, is_loader_base, l2_data_unit, master_shared, master_page_defines, own_unit_defines,
    plan, sdk_assembler_flags, sdk_defines, sdk_plan, sdk_unit_defines, sdk_unit_source,
    shared_headers, shipped_hot_code_plan, unit_sources, unit_variants
)
from .layout import (
    CALL_RELOCATIONS, GRAYSCALE, PLACED_SCRIPT, PUBLIC_TEXT, WORD_RELOCATION, audio_entries,
    audio_sections, audio_slots, graphics_objects, grayscale_machine, layout_objects, link_objects, machine_copy,
    map_input_sections, object_tables, place_audio_code, placed_script
)
from .compile import (
    HOT_FUNCTIONS, HOT_SECTION, MachineIncludes, _FUNCTION_SECTION, _GCC_INFIXES, _HOT_NAME,
    adapter_source, check_hot_functions, check_sources, compile_collection, compile_cxx,
    compile_machine_cxx, compile_recipe, compiler_paths, cxx_command, file_hash,
    finish_machine_object, function_of_section, hot_functions, include_folder, includes,
    machine_unit_reads, mark_hot_functions, provenance, sdk_sources
)
from .jobs import (
    _folder_job, _job_value, build_jobs, in_folders, in_parallel, job_events, link_jobs, stop_tree
)
from .services import (
    COMPANION_FIXED_BYTES, COMPANION_MACHINE_BYTES, COMPANION_PARTS_BYTES, KIT_CONTROLS_CALLS,
    LOADER_CONTENT_CALLS, LOADER_PLAYER_ID, LOCKS_SECTION_MOST, MASTER_PROCESSOR_BUS, MASTER_STUDIO_BUS, MASTER_TAPE_BUS, MIXER_SENDS, MIXER_STUDIO,
    PLAYER_MACHINE, PLAYER_PROJECT_FALLBACKS, STOCK_SYMBOL, absent_extension_symbols, absent_numbers, check_companion_room,
    data_symbols, number_suffixes, object_services, plain_extension_variants, project_state_sizes,
    selected_services, selection_variants, service_fallbacks, service_users, stock_symbols,
    supports_plain_extension
)
from .objects import (
    SHF_ALLOC, SHF_GROUP, SHF_WRITE, SHT_GROUP, SHT_RELA, STB_GLOBAL, STB_WEAK, _DIRECT, _FUNCTION,
    _INSTRUCTION, _frame_delta, arithmetic_objects, audio_stack_bounds, check_module,
    check_native_object, fold_inline_definitions, folded_imports, global_definitions,
    inline_definitions, memory_by_owner, memory_summary, module_bytes, native_entries,
    no_truncated_relocations, normalize_object, object_memory, object_owners, one_definition,
    readable_symbol, runtime_objects, selected_members, stack_usage, variant_inline
)
from .link import FIT, link, linked_machines, linker_script, loadable_records_object, records_object
from .loader import (
    check_l2_services, l2_loader_alone, l2_loader_graphics, l2_loader_group, l2_loader_kit,
    l2_loader_layout, l2_loader_plans, l2_loader_records, l2_loader_replaced, l2_loader_step,
    l2_loader_view, l2_wide_on, loader_facts, loader_reads, write_l2_records
)
from .artwork import (
    check_bindings, check_extended_outlines, check_glyphs, check_outlines, check_palette,
    check_rgba, display_ids, extend_catalog, glyph_commands, glyph_ids, header_ids, page_artwork,
    panel_root, player_header_ids, player_page_ids, prepare_assets, validate_panel
)
from .loaded import (
    benchmark_placement, l2_part, link_loaded, link_file, loadable_files, machine_content, machine_parts,
    package_machines, package_refusal, with_loadable
)
from .package import (
    HOT_CODE_PLAN, TAIL_CLAIMS, build, hot_code_step, linked_in, numbers_after, package_collection,
    package_layout, package_loadable_base, package_memory, package_version, tail_claims, verification
)
from .cli import COMMANDS, add_collection_arguments, main, selected_collection
