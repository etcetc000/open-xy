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

from . import audio_telemetry, benchmark, contract, data_moves, extensions, hot_code, object_cache, l2_escape, l2_hot, l2_loader, loadable, load_governor, records, release_floor, rom_float, runtime, screen, startup_label, stock_content, stock_limits, stock_tables, track_stage, voice_heap
from .adapters import (kit_controls, model_edit, pad_mix, player_buttons, player_instrument, player_note_source, player_tone_pitch, kit_tone_pitch, player_lifecycle, player_turns, player_global_state, player_pattern_loop, player_run_after_reset, player_project_state, player_project_bytes, player_state_extra, played_pad, aux_preset_files, catalog_entry,
                       check_aux_presets, check_track_controls, generate_control, generate_display, generate_fx_object,
                       generate_player_object, generate_registration, generate_registration_stock, generate_sample_voice,
                       generate_screen, generate_screen_order, generate_voice, generate_loaded_voice, preset_files, track_control)
from .contributors import validate_source_boundary
from .definitions import PLAYER_TIMED_STEP_SDK, device_identity as declares_device_identity, extended_display, paged, shift_parameters, synth_shift
from .firmware import active_services, assemble, hook_instruction, hook_symbol, hook_target, patch_active
from .formats import elf32, elf_sections, require, sha
from .machines import (COLLECTION_INPUTS, FIXED_NUMBERS, site_features, by_kind, collection, layout_document, layout_memory, read_collection, read_layout,
                       sample_path, tree)
from .memory import CHOICES as MEMORY_CHOICES, EXPANDED, EXPANDED_SCRIPT, STANDARD, linker_text, memory_of, memory_profile
from .memory import mib_name as memory_label_size, summary as memory_label
from .pipeline import (NO_WINDOW, PROFILE, ROOT, add_overwrite_argument, check_patch_boundaries, child, config, document, execute,
                       fresh_output, host_pins, host_platform,
                       hidden_process, read, require_release_host, resolve_toolchain, save_json, tool_paths)
from .startup import LOCK_CALLS, PLAYER_CALLS, generate as generate_startup

LINKER = 'linker/opxy-1.2.1.ld'
TARGET = 'opxy-1.2.1'
# The stock instrument catalog every build extends, kept in the repository for
# development: the builder distributes it too. Firmware always comes from the device.
STOCK_CONTENT = ROOT / 'profiles/opxy-1.2.1/content'
DEFINITIONS = dict(stock_catalog_insert=0x8d5bd928, stock_gui_role=0x8d5c3eac, stock_sample_classify_tail=0x8d5b79c6,
                   stock_sample_key_tail=0x8d589214, stock_drum_classify_tail=0x8d5b79f6, stock_player_factory_tail=0x8d57ee70,
                   stock_player_load_tail=0x8d588d98, stock_player_load_kept=0x8d588da2,
                   stock_player_name_tail=0x8d5bdddc, stock_player_id_tail=0x8d5bde64, stock_sample_slice_receive_tail=0x8d5b1264)
# The stock calls the audio transport's hooks run first or forward to (profile service
# 'telemetry'); defined only for a build that links them.
TELEMETRY_DEFINITIONS = dict(stock_telemetry_tick=0x8d4d6a10, stock_telemetry_receive=0x8d4d669e)
TEMPLATES = 'sdk/platform/opxy-1.2.1/'
RUNTIME_ASM, RUNTIME_CXX = 'sdk/platform/blackfin/divide.s', 'sdk/platform/blackfin/memory.cpp'
# The sample kernel (opxy/sample_kernel.hpp): linked only for a machine that includes it.
KERNEL_ASM = 'sdk/platform/blackfin/sample_kernel.s'
ALLOWED_SECTIONS = {'.text', '.rodata', '.data', '.bss'}
MAX_COMPILER_FILE = 64 << 20
ANALYSIS = ['analysis/compile-report.json']
# Freestanding: no C++ runtime, no static constructors, no unwind tables.
CXX_FLAGS = ['-mcpu=bf707', '-O2', '-std=gnu++11', '-ffreestanding', '-fno-exceptions', '-fno-rtti',
             '-fno-threadsafe-statics', '-fno-use-cxa-atexit', '-fno-asynchronous-unwind-tables',
             '-fno-unwind-tables', '-fno-common', '-fno-tree-loop-distribute-patterns',
             '-fomit-frame-pointer', '-nostdinc++', '-Wall', '-Werror', '-Wno-unused-variable']
from .svg_safety import ARTWORK_LIMIT, SVG_ELEMENTS, SVG_NUMERIC, SVG_INHERITED, NUMBER, validate_nodes, validate_xml


class Collection(list):
    """A build's machines, in firmware order, the extensions it links, in callback order
    (`extensions`), and the files it names for build capabilities (`inputs`,
    machines.COLLECTION_INPUTS). A subset of its machines keeps both."""

    def __init__(self, machines=(), extensions_=(), inputs=None):
        super().__init__(machines)
        self.extensions = tuple(extensions_)
        self.inputs = dict(inputs or {})


def collection_inputs(machines):
    """The build-capability files a machine list carries: none for a plain list."""
    return getattr(machines, 'inputs', {})


def extensions_of(machines):
    """The extensions a machine list carries: none for a plain list."""
    return getattr(machines, 'extensions', ())


def linked_extensions(machines):
    """The extensions whose code a build links; settings extensions link none."""
    return tuple(e for e in extensions_of(machines) if e.linked)


def build_settings(machines):
    """Capability settings a build's extensions choose: the first extension that sets one wins."""
    settings = {}
    for e in extensions_of(machines):
        for name, value in getattr(e, 'settings', {}).items():
            settings.setdefault(name, value)
    return settings


# Build capabilities that choose an SDK unit's source (the registry's "units", docs/cpu-capabilities.md):
# in a build that selects the capability, the unit compiles from the file named here; in every other, from
# its plain source (RUNTIME_ASM, RUNTIME_CXX). The object keeps its name
# and its place in the link order. fast_helpers: the hand-written fill and copy (memory) and the divide
# steps (divide); the plain files are public's, and the host and browser preview never use these.
UNIT_SOURCES = {'fast_helpers': {'divide': 'sdk/platform/blackfin/divide_fast.s',
                                 'memory': 'sdk/platform/blackfin/memory_fast.cpp'}}


def check_unit_sources():
    """UNIT_SOURCES names exactly the registry's unit capabilities and their units, each an SDK unit with
    a plain source (PLAIN_SOURCES) and an existing file."""
    require({name: set(units) for name, units in extensions.unit_capabilities().items()} ==
            {name: set(units) for name, units in UNIT_SOURCES.items()} and
            all(unit in SDK_UNITS and unit in PLAIN_SOURCES and (ROOT / source).is_file() for units in UNIT_SOURCES.values()
                for unit, source in units.items()), 'The unit capabilities and their sources differ')


def unit_sources(machines, profile):
    """SDK unit -> the source a unit capability chooses for it in this build: only those whose
    capability the build selects (none otherwise)."""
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
    return (hot_code.SERVICE in active_services(profile, service_users(machines)) and
            hot_code.SERVICE in collection_inputs(machines))


def sdk_unit_defines(profile, machines):
    """The defines every SDK unit of a build compiles with (machines' own units take none of them): with
    HOT_CODE_DEFINE last in a collection offering hot_code (hot_code_offered), so a kit's objects are built as the
    native build's are."""
    # The drum-kit controls' calls: in a collection with such a kit, or a site that declares them (site_features).
    kit = 'kit_controls' in active_services(profile, service_users(machines)) or 'kit_controls' in site_features()
    defines = (KIT_CONTROLS_DEFINE,) if kit else ()
    return (defines + sdk_defines(machines) + ((MASTER_SHARED_DEFINE,) if master_shared(machines) else ()) +
            ((HOT_CODE_DEFINE,) if hot_code_offered(machines, profile) else ()))


def sdk_assembler_flags(defines):
    """An SDK assembly unit's flags for a build whose SDK units take `defines`: HOT_CODE_ASM with HOT_CODE_DEFINE."""
    return HOT_CODE_ASM if HOT_CODE_DEFINE in defines else ()


def master_shared(machines):
    """Whether a collection has both Sample Studio and a master processor, whose master bus
    entries the shared handler then runs (master_bus.cpp)."""
    found = extensions_of(machines)
    return any(e.sample_studio for e in found) and any(e.master_processor is not None for e in found)


def compile_unit_source(gcc, tools, source, obj, defines):
    """SDK unit `obj` from `source` (an assembly .s or a C++ file of the repository), as every
    build compiles divide and memory, whichever source a unit capability chose."""
    if source.endswith('.s'):
        return execute([tools['as'], '-mcpu=bf707', *sdk_assembler_flags(defines), '-I', ROOT, '-o', obj, ROOT / source])
    return compile_cxx(gcc['cxx'], tools['as'], source, obj, includes(), defines)


def unit_variants(directory, tools, compiler, profile, machines):
    """For a browser kit (tooling/browser_kit.py): each unit capability the collection's extensions
    declare -> 0 (a build without it: the plain sources) and 1 (a build with it: UNIT_SOURCES) ->
    {object name: bytes} of the units it chooses the source of, compiled and normalized as
    compile_collection compiles them for that build. Empty for a collection that declares none."""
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


def layout_objects(directory, tools, compiler, profile, machines, objects, sweep=False):
    """For a browser kit (tooling/browser_kit.py): {object name: bytes} of each unit the builder's
    experimental larger layout links in place of the native build's `objects` (by name): the
    placement-shaped units (voice_heap.PLACED_STEPS) of each synth whose voices that layout keeps
    in module memory rather than the stock heap (voice_heap.moves), compiled and normalized as
    compile_collection compiles them. Each is rebuilt for the standard layout too, which must give
    the native build's object back. Empty for a profile without the layout, or a collection with
    no such synth."""
    moved = [m for m in machines if voice_heap.moves(m)]
    if 'experimental_memory' not in profile or not moved:
        return {}
    gcc, services = compiler_paths(compiler), selected_services(profile, machines)
    # The same compile form and finish as compile_collection's (compile_machine_cxx, finish_machine_object).
    offered = hot_code_offered(machines, profile)
    def build(unit):
        memory, m, step = unit
        name = f'{m.id}/{step}.o'
        require(name in objects, f'The native build has no {name}')
        obj = child(Path(directory) / memory, name)
        obj.parent.mkdir(parents=True, exist_ok=True)
        source = adapter_source(obj.parent, m, step, sweep, services, memory)
        compile_machine_cxx(gcc, tools, m, str(source), obj, offered)
        obj.write_bytes(finish_machine_object(read(obj), m, step))
        no_truncated_relocations(tools, obj, name)
        if memory == voice_heap.STANDARD:
            require(read(obj) == objects[name], f"{name}: rebuilt for standard memory, it differs from the native build's")

    # Each synth's units for one layout in order in one job (they share its generated-source folder), the jobs side by
    # side (in_parallel); the result in the same order as built one at a time.
    layouts = (voice_heap.STANDARD, voice_heap.EXPANDED)
    in_parallel([[(memory, m, step) for step in voice_heap.PLACED_STEPS] for memory in layouts for m in moved], build)
    return {f'{m.id}/{step}.o': read(child(Path(directory) / voice_heap.EXPANDED, f'{m.id}/{step}.o'))
            for m in moved for step in voice_heap.PLACED_STEPS}


# A grayscale design's look (graphics_objects): the builder links its objects for a machine set to grayscale.
GRAYSCALE = 'grayscale'


def machine_copy(m, root, grayscale):
    """Machine `m` read from a copy of its folder at `root` (a new folder), with its grayscale design's own headers
    (graphics.grayscale.include) in place of its own when `grayscale`: the machine that design builds."""
    from .machines import grayscale_headers
    require(not Path(root).exists(), f'{root} exists: a machine copy goes to a new folder')
    shutil.copytree(m.root, root)
    if grayscale:
        for relative, path in grayscale_headers(m.root, m.grayscale_include).items():
            shutil.copyfile(path, child(root, relative))
    return dataclasses.replace(m, root=Path(root))


def graphics_objects(directory, tools, compiler, profile, machines, objects, sweep=False):
    """For a browser kit (tooling/browser_kit.py): {object name: bytes} of each unit the builder links in place of
    the native build's `objects` (by name) for a machine set to grayscale whose grayscale design carries its own
    display headers (graphics.grayscale.include, SDK 1.45; machines.grayscale_headers). Each such machine's C++ unit
    that includes one of those headers (machine_unit_reads) compiles twice, as compile_collection compiles it, from two
    copies of its folder: as it is, which must give the native build's object back, and with the design's headers in
    place of the machine's. A unit that includes none is the same in both looks and does not compile again. Only
    the units that differ are returned; its own assembly and its records never do. Empty for a collection without such a design."""
    chosen = [m for m in machines if getattr(m, 'grayscale_include', None)]
    if not chosen:
        return {}
    gcc, services = compiler_paths(compiler), selected_services(profile, machines)
    offered = hot_code_offered(machines, profile)
    looks = ('colorful', GRAYSCALE)
    # Each machine's folder as it is before it is copied (a kept result's key): an edit after this is in no key.
    identities = ({m.id: object_cache.machine_identity(m) for m in chosen} if object_cache.folder() is not None
                  else {})
    staged = {}
    for look in looks:
        for m in chosen:
            staged[look, m.id] = machine_copy(m, child(Path(directory) / look / 'machines', m.id), look == GRAYSCALE)
    units = [(name, m, step) for name, m, step in plan(machines, profile)
             if any(m is c for c in chosen) and step != 'record' and not step.startswith('native:')]
    from .machines import grayscale_headers
    # Each design's headers as the copies hold them: a unit that includes none of them is the same in both looks.
    replaced = {m.id: {os.path.normcase(os.path.realpath(staged['colorful', m.id].root / relative))
                       for relative in grayscale_headers(m.root, m.grayscale_include)} for m in chosen}
    built, shared, read_files, unlisted = {}, set(), {}, set()

    def compiled(look, name, m, step):
        mv = staged[look, m.id]
        obj = child(Path(directory) / look / 'objects', name)
        obj.parent.mkdir(parents=True, exist_ok=True)
        if step.startswith('source:'):
            source = mv.source(step.removeprefix('source:'))
        else:
            source = str(adapter_source(obj.parent, mv, step, sweep, services, voice_heap.STANDARD))
        return mv, source, obj

    inside = os.path.normcase(os.path.realpath(directory)) + os.sep

    def noted(m, reads):
        """Notes a unit's reads outside the copies by contents as they are listed, before its compile reads them;
        whether one has the assembler read what -M does not list (an inline .include or .incbin), which compiles
        and leaves its machine's result never taken as kept (unlisted)."""
        mine = read_files.setdefault(m.id, {})
        for path in reads:
            if not path.startswith(inside) and path not in mine:
                mine[path] = object_cache.file_identity(path)
        assembled = any(b'.include' in read(Path(f)) or b'.incbin' in read(Path(f)) for f in reads)
        if assembled:
            unlisted.add(m.id)
        return assembled

    def build(unit):
        name, m, step = unit
        require(name in objects, f'The native build has no {name}')
        mv, source, obj = compiled('colorful', name, m, step)
        reads = machine_unit_reads(gcc, mv, source, offered)
        assembled = noted(m, reads)
        if not reads & replaced[m.id] and not assembled:
            shared.add(name)  # includes none of the design's headers: the native object serves both looks
            return
        for look in looks:
            if look != 'colorful':
                mv, source, obj = compiled(look, name, m, step)
                noted(m, machine_unit_reads(gcc, mv, source, offered))
            compile_machine_cxx(gcc, tools, mv, source, obj, offered)
            obj.write_bytes(finish_machine_object(read(obj), mv, step))
            no_truncated_relocations(tools, obj, name)
            if look == 'colorful':
                require(read(obj) == objects[name],
                        f"{name}: rebuilt from a copy of its machine, it differs from the native build's")
            else:
                built[name] = read(obj)

    # Each machine's units in order in one job (they share its generated-source folders), the jobs side by side
    # (in_parallel); only a unit that includes one of its design's headers compiles, once per look. The result in plan
    # order whatever the timing. With kept units (object_cache.remembered), a machine's result is kept by its folder,
    # the SDK, the compiler, its build settings and the native objects its colourful rebuild must give back, and holds
    # what the build leaves in the GRAYSCALE folder (each object with its assembly, which l2_loader_graphics links) and
    # every file its units read outside the copies, in both looks, which must be unchanged for it to stand (else it is
    # built and kept again). A machine whose unit has the assembler read what -M does not list is never taken as kept.
    lock = threading.Lock()
    kept_dir = Path(directory) / GRAYSCALE / 'objects'

    def machine(m):
        mine = [u for u in units if u[1] is m]
        names = [name for name, _m, _step in mine]

        def compute():
            for unit in mine:
                build(unit)
            files = {}
            for name in names:
                if name in built:
                    for path in (Path(name), Path(name).with_suffix('.s')):
                        files[path.as_posix()] = read(child(kept_dir, path.as_posix()))
            reads = dict(sorted(read_files.get(m.id, {}).items()))
            try:  # a read changed while the units compiled: their objects may be of either; never taken as kept
                steady = all(object_cache.file_identity(path) == digest for path, digest in reads.items())
            except OSError:
                steady = False
            return dict(built={n: built[n] for n in names if n in built}, shared=[n for n in names if n in shared],
                        files=files, reads=reads, listed=m.id not in unlisted and steady)
        facts = dict(kind='graphics', machine=identities.get(m.id), id=m.id, prefix=m.prefix,
                     design=m.grayscale_include, sdk=object_cache.sdk_identity(),
                     compiler=object_cache.compiler_identity(gcc['cxx']),
                     assembler=object_cache.file_identity(tools['as']), objdump=object_cache.file_identity(tools['objdump']),
                     environment={name: os.environ.get(name) for name in object_cache.ENVIRONMENT},
                     root=os.path.normcase(str(ROOT)),  # the reads are this checkout's files
                     services=sorted(services), offered=offered, sweep=sweep, profile=profile,
                     units=[[name, step, sha(objects[name]) if name in objects else None] for name, _m, step in mine])
        if object_cache.folder() is None or facts['compiler'] is None or facts['machine'] is None:
            compute()
            return
        def stands(kept):
            try:
                return kept['listed'] and all(object_cache.file_identity(path) == digest
                                              for path, digest in kept['reads'].items())
            except OSError:
                return False
        computed = []
        kept = object_cache.remembered(facts, directory, (), lambda: computed.append(1) or compute(), stands)
        if computed:
            return  # built here: its units are in built and shared already
        for relative, data in kept['files'].items():
            target = child(kept_dir, relative)
            target.parent.mkdir(parents=True, exist_ok=True)
            if not target.is_file() or read(target) != data:
                target.write_bytes(data)
        with lock:
            built.update(kept['built'])
            shared.update(kept['shared'])
    in_parallel([[c] for c in chosen], machine)
    print(f'Grayscale designs: {len(built)} units compiled for both looks, {len(shared)} shared (they include none of '
          'the design headers)', flush=True)
    return {name: built[name] for name, _m, _step in units if name in built and built[name] != objects[name]}


def fixed_after(patch, services, profiling, chosen):
    """An edit's bytes in a build when no module symbol decides them: stock for an inactive
    edit, the chosen value's reviewed bytes for a capability setting; else None."""
    if not patch_active(patch, services, profiling):
        return patch['before']  # inactive hooks retain stock code
    if 'setting' in patch:
        return chosen[patch['address']]  # the reviewed bytes of the chosen value
    return None


def subset(machines, chosen, chosen_extensions=None):
    """Some of a collection's machines, with all of its extensions, or with those in
    chosen_extensions when it is given."""
    carried = extensions_of(machines)
    return Collection(chosen, carried if chosen_extensions is None else [e for e in carried if e in chosen_extensions],
                      collection_inputs(machines))


def configuration(entries=None, layout=None, memory=STANDARD, late=False, loader_base=False):
    """The profile for the chosen memory (memory.memory_profile), the collection's machines
    numbered by the layout (a Collection, carrying its extensions), and their link-time IDs.
    Entries are machines.read_collection's. `late`: a hardware-profiling package's late-block
    counter (the late_blocks service), which the manifest records. `loader_base`: include the
    startup loader in the firmware base even when zero loadable synths are passed."""
    require(type(late) is bool, 'Late blocks must be a boolean')
    require(type(loader_base) is bool, 'Loader base must be a boolean')
    profile = config()
    stock_tables.check_profile(profile)
    stock_limits.check_profile(profile)
    release_floor.check_profile(profile, document(ROOT / extensions.PROFILE)['capabilities'])
    load_governor.check_profile(profile, document(ROOT / extensions.PROFILE)['capabilities'])
    data_moves.check_profile(profile)
    l2_loader.check_profile(profile)
    extensions.check_profile(profile)
    rom_float.check_profile(profile)
    check_unit_sources()
    require([p['kind'] for p in profile['patches']].count('startup') == 1, 'Expected one startup label edit')
    machines = Collection(collection(entries, layout, allow_empty=loader_base), extensions.check_collection(
        [extensions.extension_at(e['extension']) for e in entries or () if 'extension' in e]),
        {**{key: e[key] for e in entries or () for key in COLLECTION_INPUTS if key in e},
         **({LATE_BLOCKS: True} if late else {}),
         **({LOADABLE_BASE: True} if loader_base else {})})
    extensions.check_coverage(profile, machines.extensions)
    # The deprecated idle's send hook (send_fx.cpp) reads stock data fast_memory moves at its stock addresses.
    require(not {'idle', data_moves.SERVICE} <= {c for e in machines.extensions for c in e.capabilities},
            'fast_memory and the deprecated idle cannot be built together: the idle send hook reads the data '
            'fast_memory moves where stock keeps it')
    # hot_code never builds without its step: selected, it runs with a plan or the build stops (the step itself stops
    # on a plan that does not match the stock firmware). The SDK's cpu extension always runs with the SDK's shipped
    # plan for the firmware (shipped_hot_code_plan): a plan the collection names is ignored, said on stderr when it
    # differs (a fetched catalog names the shipped one). Another extension selecting hot_code runs with the
    # collection's plan, else the shipped one. A plan offers hot_code only with an extension that selects it
    # (hot_code_offered); without one it is unused, so a fetched catalog builds without the cpu extension as before.
    if hot_code.SERVICE in active_services(profile, service_users(machines)):
        shipped, named = shipped_hot_code_plan(profile), machines.inputs.get(hot_code.SERVICE)
        cpu = any(e.id == CPU_EXTENSION for e in machines.extensions if hot_code.SERVICE in e.capabilities)
        require(shipped is not None or (named is not None and not cpu),
                f'hot_code is selected but the SDK ships no hot-code plan for {profile["id"]} '
                f'(profiles/{profile["id"]}-hot-code.json){"" if cpu else " and the collection names none"}: '
                'the build stops rather than run without hot code (docs/cpu-capabilities.md#hot_code)')
        if cpu or named is None:
            if named is not None and document(Path(named)) != document(shipped):  # same plan, any spelling
                print(f'WARNING: the cpu extension always builds hot code with the SDK plan: ignoring the '
                      f'collection plan {named} (docs/cpu-capabilities.md#hot_code)', file=sys.stderr)
            elif named is None:
                print(f'INFO: hot_code runs with the SDK plan, {shipped.relative_to(ROOT).as_posix()} '
                      '(docs/cpu-capabilities.md#hot_code)', file=sys.stderr)
            machines.inputs[hot_code.SERVICE] = str(shipped)
    # The reviewed profile passes every check above; the larger layout moves only the module
    # base and the heap edits' immediates.
    # With it, a heap synth keeps its voices in module memory (voice_heap.on_heap), as the
    # builder's larger-memory option links its units built for it (builder/core.mjs memoryKit).
    profile = memory_profile(profile, memory)
    definitions = dict(DEFINITIONS)
    if audio_telemetry.users(machines):
        definitions.update(TELEMETRY_DEFINITIONS)
    if rom_float.users(machines):
        definitions.update(rom_float.definitions(profile))
    for m in machines:
        if m.kind == 'player':
            definitions[m.prefix + '_player_id'] = m.identity['player']
            definitions[m.prefix + '_page_id'] = m.identity['page']
        elif m.kind == 'effect':
            definitions[m.prefix + '_fx_id'] = m.identity['effect']
            definitions[m.prefix + '_fx_page_id'] = m.identity['page']
        else:
            definitions[m.prefix + '_engine_id'] = m.identity['engine']
            definitions[m.prefix + '_page_id'] = m.sample_page if m.kind == 'sample' else m.identity['page']
            if m.kind == 'sample' and m.display != 'stock':   # a sample engine's own screen
                definitions[m.prefix + '_screen_page_id'] = m.identity['page']
    return profile, machines, definitions


def sdk_sources():
    """The SDK's own inputs to every build, by path: profiles, linker script, headers, platform
    sources and tooling (which pins the compiler)."""
    paths = {PROFILE, LINKER, extensions.PROFILE}
    folders = ('sdk/include', 'sdk/platform', 'tooling')
    # A checkout's tracked files alone, so a stray local file changes nothing (.gitattributes
    # keeps their line endings LF); a release archive, which holds only those, is read whole.
    tracked = None
    if (ROOT / '.git').exists():
        listed = subprocess.run(['git', '-C', str(ROOT), 'ls-files', '-z', '--', *folders],
                                capture_output=True, check=False, timeout=60, creationflags=NO_WINDOW)
        if listed.returncode == 0:
            tracked = {name for name in listed.stdout.decode('utf-8').split(chr(0)) if name}
    for folder in folders:
        paths |= {name for name in (p.relative_to(ROOT).as_posix() for p in (ROOT / folder).rglob('*')
                                    if p.is_file() and '__pycache__' not in p.parts and p.suffix != '.md')
                  if tracked is None or name in tracked}
    return {name: sha(read(child(ROOT, name))) for name in paths}


def provenance(machines):
    """Every authored, SDK and compiler-profile input; private artifacts never enter.
    The collection is its machines, in order: their IDs and sources below."""
    hashes = sdk_sources()
    for m in machines:
        hashes.update({name: sha(read(path)) for name, path in m.files().items()})
    for e in extensions_of(machines):
        hashes.update({f'extension:{e.id}/{name}': sha(read(path)) for name, path in e.sources().items()})
    hashes['collection'] = sha(json.dumps([m.id for m in machines] +
                                          ['extension:' + e.id for e in extensions_of(machines)]).encode('utf-8'))
    return dict(sorted(hashes.items()))


def file_hash(path):
    digest = hashlib.sha256()
    with path.open('rb') as handle:
        for block in iter(lambda: handle.read(1 << 20), b''):
            digest.update(block)
    return digest.hexdigest()


def compiler_paths(directory):
    """Every compiler file that can influence object bytes, hash-checked first."""
    directory = Path(directory).resolve()
    pins, suffix = host_pins('compiler')
    result = {}
    for relative, expected in pins.items():
        path = child(directory, relative)
        require(path.is_file() and path.stat().st_size <= MAX_COMPILER_FILE, f'Missing/oversized compiler file: {path}')
        require(file_hash(path) == expected, f'Compiler file hash mismatch: {relative}')
        result[relative] = path
    return dict(cxx=result['bin/bfin-elf-g++' + suffix], runtime=result.get(runtime.ARCHIVE))


def check_sources(machines):
    for m in machines:
        for path in tree(m.root):
            if path.suffix in ('.cpp', '.cc', '.h', '.hpp', '.inc') and 'vendor' not in path.relative_to(m.root).parts:
                validate_source_boundary(path.read_text(encoding='utf-8'), m.source(path.relative_to(m.root).as_posix()))


# Defined for every SDK unit of a build with a kit declaring the drum-kit controls
# (SDK 1.23): the shared drum units' calls into them (drum_kit_controls.hpp). Every
# other build compiles those units as before.
KIT_CONTROLS_DEFINE = '-DOPXY_KIT_CONTROLS=1'
# Defined for every SDK unit of a collection with both Sample Studio and a master processor:
# the two name their master bus entries apart and master_bus.cpp runs both. Every other
# build compiles those units as before.
MASTER_SHARED_DEFINE = '-DOPXY_MASTER_SHARED=1'
# Defined for the own units of a note player declaring resources.trackInstrument (SDK 1.31),
# or SDK 1.25 to 1.30, alone: its Controls.instrument (opxy/player.hpp), which the track_instrument service's
# unit gives it (track_instrument.cpp). No SDK unit, and no other machine's, compiles with it.
PLAYER_INSTRUMENT_DEFINE = '-DOPXY_PLAYER_INSTRUMENT=1'
# Defined for the own units of a note player declaring resources.shiftButtons (SDK 1.39):
# its Controls.shift_presses (opxy/player.hpp), which players.hpp appends to its controls;
# the player_buttons service counts them (player_buttons.cpp). No SDK unit, and no other
# machine's, compiles with it.
PLAYER_BUTTONS_DEFINE = '-DOPXY_PLAYER_BUTTONS=1'
# Defined for the own units of a note player declaring resources.encoderTurns (SDK 1.44): its
# Controls.turns (opxy/player.hpp), which players.hpp appends to its controls from the counts
# players.cpp keeps for every player. No SDK unit, and no other machine's, compiles with it.
PLAYER_TURNS_DEFINE = '-DOPXY_PLAYER_TURNS=1'
# Defined for the own units of a note player declaring resources.noteSource (SDK 1.46): its
# Controls.note_source (opxy/player.hpp), which its press takes from the player_source service
# (player_source_hooks.s); and for one declaring resources.tonePitch: its Plan.offset, which the
# tone_pitch service (tone_pitch.cpp) keeps with each tone and sends with its note. No SDK unit
# but the tone_pitch service's own, and no other machine's, compiles with them.
PLAYER_NOTE_SOURCE_DEFINE = '-DOPXY_PLAYER_NOTE_SOURCE=1'
PLAYER_TONE_PITCH_DEFINE = '-DOPXY_PLAYER_TONE_PITCH=1'
# Defined for every SDK unit of a build with a kit declaring modelEdit (SDK 1.25): the
# shared editor's call into its editor (drum_model_edit.hpp). Every other build compiles
# those units as before.
MODEL_EDIT_DEFINE = '-DOPXY_MODEL_EDIT=1'
# Defined for every SDK unit, C++ and assembly, of a collection that offers hot_code (hot_code_offered: it
# names a plan): each reference SDK code makes to stock's L1 code is then one whole load
# (stock.hpp stock_whole, `Pn = imm32` in assembly) that the step reads exactly. The same objects serve the
# builds with and without the step. Every other build compiles those units as before, so its image is the one
# without the capability.
HOT_CODE_DEFINE = '-DOPXY_HOT_CODE=1'
HOT_CODE_ASM = ('--defsym', 'OPXY_HOT_CODE=1')
# The l2_loader unit of a build with l2_wide: its second range (tooling/l2_loader.py arena, l2_loader.hpp kRanges).
L2_WIDE_DEFINE = '-DOPXY_L2_WIDE=1'
# The late-block counter (late_blocks.hpp, docs/profiling.md#late-blocks-while-you-play): its service and user, and
# the define output_slack.cpp takes beside it to stamp each delivery.
LATE_BLOCKS = 'late_blocks'
LATE_BLOCKS_USER = 'lateBlocks'
LATE_BLOCKS_DEFINE = '-DOPXY_LATE_BLOCKS=1'
# Explicit startup-loader base mode: includes sdk/loadable.o, startup loader hooks, link-supplied
# loader records, and every base service a loadable catalog synth can require (trackControl,
# auxTrack, controlNotes, synthShift) even when zero loadable synths are passed.
LOADABLE_BASE = 'loadable_base'
LOADER_BASE_USERS = ('loadable', 'trackControl', 'auxTrack', 'controlNotes', 'synthShift')


def is_loader_base(machines):
    """Whether this build was explicitly requested as a reusable --loader-base."""
    return bool(collection_inputs(machines).get(LOADABLE_BASE))


def has_loader(machines):
    """Whether this build includes the startup loader (explicit loader-base mode or any --loadable synth)."""
    return is_loader_base(machines) or any(loadable.loaded(m) for m in machines)
# The l2_loader unit of a profiling build with the mixed workload: its cache-aware placement and the workload's loads
# (l2_loader.hpp spread_place, l2_loader.cpp sdk_l2_mix_load), off except while the workload loads a group. Every other
# build compiles the loader without them.
L2_PLACEMENT_DEFINE = '-DOPXY_L2_PLACEMENT=1'
# The l2_loader and benchmark units of a build with l2_data (l2_data.hpp): the loader's data placement and the
# benchmark's report of where an effect run's buffer was. Every other build compiles them without it.
L2_DATA_DEFINE = '-DOPXY_L2_DATA=1'


def l2_data_unit(folder, machines):
    """A build with l2_data: its loader unit, the effects' buffer table (each effect declaring bufferBytes, by its
    number: its `<prefix>_fx_id` symbol, weak so an effect a link leaves out names 0) and then l2_loader.cpp."""
    effects = [m for m in machines if m.kind == 'effect' and m.definition['resources'].get('bufferBytes')]
    lines = ['// Generated: the l2_data capability\'s effect buffers, then the on-chip loader (tooling/native.py l2_data_unit).',
             '#include "l2_loader.hpp"', 'extern "C" {']
    lines += [f'extern const char {m.prefix}_fx_id[] __asm__("{m.prefix}_fx_id") __attribute__((weak));' for m in effects]
    lines += ['}', 'namespace {',
              'const opxy::platform::l2_loader::data::Effect sdk_l2_effect_list[] = {']
    lines += [f'    {{{m.prefix}_fx_id, {m.definition["resources"]["bufferBytes"]}u}},   // {m.id}' for m in effects]
    lines += ['    {nullptr, 0u}', '};', '}',
              'extern "C" const opxy::platform::l2_loader::data::Effects sdk_l2_effects __asm__("sdk_l2_effects") = '
              f'{{{len(effects)}u, sdk_l2_effect_list}};',
              '#include "l2_loader.cpp"']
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
    return (((PLAYER_INSTRUMENT_DEFINE,) if player_instrument(m) else ()) +
            ((PLAYER_BUTTONS_DEFINE,) if player_buttons(m) else ()) +
            ((PLAYER_TURNS_DEFINE,) if player_turns(m) else ()) +
            ((PLAYER_NOTE_SOURCE_DEFINE,) if player_note_source(m) else ()) +
            ((PLAYER_TONE_PITCH_DEFINE,) if player_tone_pitch(m) else ()) +
            (('-DOPXY_PLAYER_STATE_EXTRA=%d' % player_state_extra(m),) if player_state_extra(m) else ()))


def own_unit_defines(m):
    """The defines machine `m`'s own units compile with, whatever else its build holds: a
    player's Controls defines (controls_defines); a player's lifecycle options
    (adapters.player_lifecycle, SDK 1.38), theirs; none otherwise."""
    lifecycle = tuple(PLAYER_LIFECYCLE_DEFINES[k] % len(shift_parameters(m.definition)) if k == 'saveShift'
                      else PLAYER_LIFECYCLE_DEFINES[k] for k in player_lifecycle(m))
    # A lifecycle player's step(State&) (SDK 1.42) runs once per sequencer step.
    if PLAYER_LIFECYCLE_DEFINES['lifecycle'] in lifecycle and m.sdk >= PLAYER_TIMED_STEP_SDK:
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
    from .definitions import PROJECT_STATE_DEFAULT
    room = (PROJECT_ROOM_DEFINE + str(player_project_bytes(m)),) if player_project_bytes(m) > PROJECT_STATE_DEFAULT else ()
    return controls_defines(m) + lifecycle + saved + loops + stored + after + room


def build_jobs():
    """How many compiler jobs run side by side: OPXY_BUILD_JOBS, else the processor count (at most 8)."""
    value = os.environ.get('OPXY_BUILD_JOBS')
    if value is not None:
        require(value.isdigit() and int(value) >= 1, 'OPXY_BUILD_JOBS is a whole number of jobs, 1 or more')
        return int(value)
    return max(1, min(8, os.cpu_count() or 1))


def link_jobs():
    """How many module links with their on-chip loader analysis run side by side (OPXY_LINK_JOBS, else at most 4 of
    build_jobs): each holds a whole module's disassembly and plan, far more memory than a compile."""
    value = os.environ.get('OPXY_LINK_JOBS')
    if value is not None:
        require(value.isascii() and value.isdigit() and 1 <= int(value) <= 16,
                'OPXY_LINK_JOBS is a whole number of jobs, 1 to 16')
        return int(value)
    return min(4, build_jobs())


# The events a job process reports to its parent's kit trace (kit_reuse.Trace), which replays them as its own.
def job_events():
    from .check_cache import SPAWNING
    return frozenset(SPAWNING) | {'open', 'os.listdir', 'os.scandir', 'shutil.copyfile', 'os.rename', 'os.replace',
                                  'os.link', 'os.symlink', 'os.remove', 'os.truncate', 'socket.getaddrinfo',
                                  'socket.gethostbyname', 'socket.gethostbyname_ex', 'socket.connect', 'socket.sendto',
                                  'urllib.Request'}


def _job_value(value):
    if isinstance(value, (str, int, float, bool, type(None))):
        return value
    if isinstance(value, (bytes, os.PathLike)):
        return os.fsdecode(value)
    if isinstance(value, (list, tuple)):
        return type(value)(_job_value(v) for v in value)
    if isinstance(value, dict):
        return {str(k): _job_value(v) for k, v in value.items()}
    return str(value)


def _folder_job(directory, worker, jobs, items, work, traced, stop=None):
    """One in_folders job, in its own process: its items in order in its own copy of `directory`, up to its first
    failure. Returns ({index: result or exception}, the traced events it saw, when `traced`)."""
    events, forwarded = [], job_events()
    if traced:
        def hook(event, args):
            if event in forwarded or event.startswith(('os.exec', 'os.spawn')):
                args = list(args)
                if event == 'subprocess.Popen' and len(args) > 3 and isinstance(args[3], dict):
                    args[3] = {k: v for k, v in args[3].items() if k.upper() == 'PATH'}  # all a spawn reads of it
                events.append((event, _job_value(args)))
        sys.addaudithook(hook)
    results = {}
    folder = Path(directory).parent / f'{Path(directory).name}-job{worker}'
    try:
        shutil.rmtree(folder, ignore_errors=True)
        shutil.copytree(directory, folder)
        for index in range(worker, len(items), jobs):
            if stop is not None and any(int(f.name) < index for f in stop.iterdir()):
                break  # an earlier item failed in another job: it is the one raised, so this one need not run
            try:
                results[index] = work(folder, index, items[index])
            except Exception as error:
                results[index] = error
                if stop is not None:
                    (stop / str(index)).touch()
                break
    except Exception as error:  # the copy failed (a full disk): the failure of this job's first item
        results.setdefault(worker, error)
    finally:
        shutil.rmtree(folder, ignore_errors=True)
    return results, events


def stop_tree(process):
    """Stops `process` and every process it started."""
    if os.name == 'nt':
        try:
            subprocess.run(['taskkill', '/T', '/F', '/PID', str(process.pid)], capture_output=True, timeout=60,
                           creationflags=NO_WINDOW)
        except (OSError, subprocess.TimeoutExpired):
            pass
    process.kill()
    try:
        process.wait(timeout=60)
    except subprocess.TimeoutExpired:
        pass


def in_folders(directory, items, work, jobs=None):
    """work(folder, index, item) for each item, side by side in up to `jobs` (link_jobs) processes, each in its own
    copy of `directory` taking every jobs-th item in order, so links that write the same file names (records,
    scripts) never meet, and the loader's analysis, which is Python, runs on as many cores. `work` and the items are
    pickled (a module-level function, or a functools.partial of one). Returns the results in item order; the first
    failure in item order is raised once all have run, so a kit's contents and messages are the same at any job
    count. A kit export's trace (kit_reuse) sees what each job read and ran as its own. Each job is a Python process
    with its own memory; a test's mocks do not reach it."""
    items = list(items)
    jobs = max(1, min(link_jobs() if jobs is None else jobs, len(items)))
    if jobs == 1:
        return [work(Path(directory), index, item) for index, item in enumerate(items)]
    from . import kit_reuse
    traced = kit_reuse.tracing()
    shared = Path(tempfile.mkdtemp(prefix='opxy-link-jobs-'))
    stop = shared / 'failed'  # a file per failed item, named by its index
    stop.mkdir()
    cancel, running = threading.Event(), []

    def run(worker):
        try:
            return job(worker)
        except Exception as error:  # its task unwritable (a full disk): this job's failure, in item order
            return {worker: error}, []

    def job(worker):
        # A Python of its own (python -m tooling.link_job), not multiprocessing: that would import the caller's main
        # script again in each job. Not traced (each thread's own): what it read and ran comes back as events.
        task, answer, log = (shared / f'{worker}.{name}' for name in ('task', 'answer', 'log'))
        with open(task, 'wb') as f:
            pickle.dump(list(sys.path), f)
            pickle.dump((Path(directory), worker, jobs, items, work, traced, stop), f)
        with kit_reuse.untraced(), open(log, 'wb') as output:
            if cancel.is_set():
                return {worker: RuntimeError('link jobs cancelled')}, []
            process = subprocess.Popen([sys.executable, '-m', 'tooling.link_job', str(task), str(answer)], cwd=ROOT,
                                       stdin=subprocess.DEVNULL, stdout=output, stderr=subprocess.STDOUT,
                                       creationflags=NO_WINDOW)
            running.append(process)
            started = time.monotonic()
            while process.poll() is None:  # in short waits, so the caller's interruption is heard
                if cancel.is_set() or time.monotonic() - started > 4 * 3600:
                    stop_tree(process)
                    return {worker: RuntimeError(f'link job {worker} cancelled or out of time')}, []
                try:
                    process.wait(timeout=1)
                except subprocess.TimeoutExpired:
                    pass
        try:
            if process.returncode != 0 or not answer.is_file():
                text = log.read_text(encoding='utf-8', errors='replace')
                return {worker: RuntimeError(f'link job {worker} failed:\n{text[-4000:]}')}, []
            with open(answer, 'rb') as f:
                return pickle.load(f)
        except Exception as error:  # its answer unreadable: this job's failure, in item order like any other
            return {worker: error}, []

    pool = ThreadPoolExecutor(max_workers=jobs)
    try:
        futures = [pool.submit(run, worker) for worker in range(jobs)]
        while not all(f.done() for f in futures):
            concurrent.futures.wait(futures, timeout=1)  # in short waits, so an interruption is heard
        done = [future.result() for future in futures]
    except BaseException:  # interrupted (only this thread hears it): every job and its programs go too
        cancel.set()
        for process in list(running):
            stop_tree(process)
        raise
    finally:
        pool.shutdown(wait=True)
        shutil.rmtree(shared, ignore_errors=True)
    results = {}
    for found, events in done:
        results.update(found)
        kit_reuse.replay(events)
    failed = sorted(i for i, r in results.items() if isinstance(r, Exception))
    if failed:
        raise results[failed[0]]
    require(len(results) == len(items), 'A link job ended without all of its items')
    return [results[index] for index in range(len(items))]


def in_parallel(groups, work, jobs=None):
    """Run `work` on each item of each group: a group's items in order, the groups side by side (build_jobs). Every
    group runs to its end or its first failure; then the first failure in group order is raised, so a build fails
    with the same message whatever the timing."""
    groups = [g for g in groups if g]
    jobs = build_jobs() if jobs is None else jobs

    def run(group):
        for item in group:
            work(item)

    if jobs == 1 or len(groups) < 2:
        for group in groups:
            run(group)
        return
    with ThreadPoolExecutor(max_workers=min(jobs, len(groups))) as pool:
        futures = [pool.submit(run, group) for group in groups]
    for future in futures:
        future.result()


def compile_machine_cxx(gcc, tools, m, source, obj, offered, compile=None):
    """Machine `m`'s own C++ unit `source` compiled to `obj` in the one form its collection's builds use:
    its own defines (own_unit_defines) and, in a collection offering hot_code (`offered`, hot_code_offered),
    one code section per function with its listed hot functions' renamed (hot_functions). compile_collection
    and layout_objects both compile machine units with it, so the larger layout's rebuild for standard memory
    gives back the native build's object. Returns compile_cxx's result (or `compile`'s, which machine_unit_reads
    passes to take the same form)."""
    compile = compile or compile_cxx
    return compile(gcc['cxx'], tools['as'], source, obj, includes(m), own_unit_defines(m),
                   (hot_functions(m) or ()) if offered else None)


def finish_machine_object(data, m, step):
    """A machine unit's compiled object as every build keeps it: normalized (normalize_object), and for a
    romFloat machine's compiled units with the ROM's entries as the targets of its float operations and maths
    functions (rom_float.rename_imports): every object of it, audio code included, so its audio follows the
    ROM's results (docs/api.md#rom-float, which states how they differ from a host's). Its native routines
    keep libgcc's helpers and have no maths functions: nothing checks that they leave the argument area the
    ROM's functions write. compile_collection and layout_objects both finish machine objects with it."""
    data = normalize_object(data)
    if rom_float.declares(m.definition) and not step.startswith('native:'):
        data = rom_float.rename_imports(data)
    return data


def sdk_defines(machines):
    """The SDK 1.25 define a build's machines ask for, or its site declares (site_features): none for a build
    without a modelEdit kit."""
    return (MODEL_EDIT_DEFINE,) if any(model_edit(m) for m in machines) or 'model_edit' in site_features() else ()


@functools.lru_cache(maxsize=1024)
def include_folder(path):
    """An include path as the compiler is given it, resolved once per build (each unit names the same few)."""
    return str((ROOT / path).resolve())


def cxx_command(source, includes=(), defines=(), hot=None):
    """compile_cxx's driver flags, the source as it names it and the folder it runs in: a generated (absolute) source
    by its name in its own folder, a repository source relative to the root."""
    flags = [*CXX_FLAGS, *(('-ffunction-sections',) if hot is not None else ()), *defines,
             *('-I' + include_folder(str(path)) for path in includes), '-fstack-usage']
    generated = Path(source).is_absolute()
    name, cwd = (Path(source).name, Path(source).parent) if generated else (source, ROOT)
    return flags, name, cwd


def machine_unit_reads(gcc, m, source, offered):
    """Every file machine `m`'s C++ unit `source` includes, compiled as compile_machine_cxx compiles it (the driver
    with -M), as resolved paths."""
    form = compile_machine_cxx(gcc, {'as': None}, m, source, None, offered,
                               lambda _cxx, _as, _source, _obj, *form: form)  # the form its compile takes
    flags, name, cwd = cxx_command(source, *form)
    result = subprocess.run([str(gcc['cxx']), *flags, '-M', str(name)], cwd=cwd, capture_output=True, text=True,
                            timeout=300, creationflags=NO_WINDOW)
    require(result.returncode == 0, f'Listing what {source} includes failed:\n{result.stderr}')
    from .kit_reuse import dependencies
    found = {os.path.normcase(os.path.realpath(path)) for path in dependencies(result.stdout, str(cwd))}
    own = os.path.normcase(os.path.realpath(Path(cwd) / name))
    require(own in found and all(os.path.isfile(path) for path in found),
            f'Listing what {source} includes gave files that are not there: {sorted(found)[:4]}')
    return found


@functools.lru_cache(maxsize=1)
def compile_recipe():
    """What compile_cxx does with the compiler's output, by source: kept units (object_cache) are keyed on it, so a
    change to how assembly is marked or assembled compiles every unit again."""
    import inspect
    parts = [inspect.getsource(f) for f in (compile_cxx, mark_hot_functions, function_of_section)]
    parts += [HOT_SECTION, _FUNCTION_SECTION.pattern, repr(_GCC_INFIXES), inspect.getsource(object_cache)]
    return hashlib.sha256('\n'.join(parts).encode('utf-8')).hexdigest()


def compile_cxx(cxx, assembler, source, obj, includes=(), defines=(), hot=None):
    """cc1plus via the driver to assembly, then the pinned assembler.

    The driver never chooses an assembler, so object bytes depend only on the
    hash-checked compiler files and the pinned binutils. Repository sources are
    passed relative to the root so STT_FILE symbols match across rebuilds.

    `hot`: the hot functions of a machine that lists them (hot_functions), or None. Such a unit compiles with
    one code section per function and its listed functions' sections renamed (mark_hot_functions); returns the
    listed names it defines (with `hot`), else the object path.
    """
    obj = Path(obj).resolve()
    assembly = obj.with_suffix('.s')
    flags, name, cwd = cxx_command(source, includes, defines, hot)
    # With OPXY_BUILD_CACHE: the same unit compiled before, by everything that decides its files (object_cache).
    kept = object_cache.Unit(cxx, assembler, flags, str(name), cwd, hot,
                             compile_recipe() if object_cache.folder() is not None else None)
    restored, found = kept.restore(obj)
    if restored:
        return obj if hot is None else found
    subprocess.run([str(cxx), *flags, '-S', str(name), '-o', str(assembly)],
                   cwd=cwd, check=True, capture_output=True, text=True,
                   timeout=300, creationflags=NO_WINDOW)
    found = mark_hot_functions(assembly, hot) if hot is not None else None
    execute([assembler, '-mcpu=bf707', '-o', obj, assembly])
    kept.keep(obj, found)
    return obj if hot is None else found


# A machine's hot functions (hot_code, docs/cpu-capabilities.md#hot-functions): an optional file in its folder that
# lists, by symbol name (without the C ABI's leading underscore), the functions of its own C++ units that run while it
# plays. A machine with it compiles its own units with one code section per function, and each listed function's
# section is renamed .text.hotlist.<name>: with hot_code at 1, audio_sections places those sections with the audio
# code, first. No machine without the file compiles or links differently.
HOT_FUNCTIONS = 'hot-functions.json'
HOT_SECTION = '.text.hotlist.'
_HOT_NAME = re.compile(r'[A-Za-z_][A-Za-z0-9_.$]*')
# GCC's prefixes of a function section's name (-ffunction-sections), before the function's own name.
_GCC_INFIXES = ('unlikely.', 'startup.', 'exit.', 'hot.')
_FUNCTION_SECTION = re.compile(r'^(\s*\.section\s+)\.text\.([^,\s]+)(.*)$')


def hot_functions(m):
    """Machine `m`'s listed hot functions (HOT_FUNCTIONS), as a tuple of names, or None without the file."""
    root = getattr(m, 'root', None)
    path = Path(root) / HOT_FUNCTIONS if root is not None else None
    if path is None or not path.is_file():
        return None
    data = json.loads(path.read_text(encoding='utf-8'))
    names = data.get('functions') if isinstance(data, dict) else None
    require(isinstance(data, dict) and set(data) == {'schema', 'functions'} and data['schema'] == 1 and
            isinstance(names, list) and names and all(isinstance(n, str) and _HOT_NAME.fullmatch(n) for n in names) and
            len(set(names)) == len(names),
            f'{m.id}: {HOT_FUNCTIONS} is {{"schema": 1, "functions": [symbol names, each once]}}')
    return tuple(names)


def function_of_section(name):
    """The function a -ffunction-sections code section holds: its name after .text., less GCC's infix."""
    for infix in _GCC_INFIXES:
        if name.startswith(infix) and len(name) > len(infix):
            return name[len(infix):]
    return name


def mark_hot_functions(assembly, hot):
    """Rename the code section of each function in `hot` in GCC's assembly to HOT_SECTION + its name; nothing else
    changes (no alignment is added). Returns ({listed names found}, {every function section's function})."""
    out, found, functions = [], set(), set()
    for line in assembly.read_text(encoding='utf-8').split('\n'):
        m = _FUNCTION_SECTION.match(line)
        if m:
            function = function_of_section(m.group(2))
            functions.add(function)
            if function in hot:
                found.add(function)
                line = f'{m.group(1)}{HOT_SECTION}{function}{m.group(3)}'
        out.append(line)
    assembly.write_text('\n'.join(out), encoding='utf-8')
    return found, functions


def check_hot_functions(m, found, functions):
    """Every function machine `m` lists must be one its own units define in its own code section: a name the compiler
    no longer gives (renamed, a clone such as name.isra.0 or name.part.3, inlined everywhere, removed) places nothing,
    so it stops the build, with any clone of the same name."""
    stale = [n for n in hot_functions(m) if n not in found]
    if stale:
        hints = []
        for n in stale:
            near = sorted(f for f in functions if f.startswith(n + '.'))
            hints.append(n + (f' (compiled as {", ".join(near)})' if near else ''))
        require(False, f'{m.id}: {HOT_FUNCTIONS} lists functions its units do not define in their own code section '
                       '(renamed, cloned, inlined or removed): ' + '; '.join(hints))


def includes(m=None):
    """Include path for firmware-compiler units: SDK headers, then the machine's own folders."""
    paths = ['.', 'sdk/include', 'sdk/platform', 'sdk/platform/opxy-1.2.1']
    if m is not None:
        paths.append(m.source())
    paths.append('sdk/platform/blackfin/freestanding')
    if m is not None:
        paths += [m.source(extra) for extra in m.includes]
    return paths


def shared_headers(machines):
    """The header-tied units and shared-unit forms a build's machines include (SHARED_HEADERS), and the last control
    touched where its site declares it (site_features): synth_controls is then always built with it captured."""
    return [h for h in SHARED_HEADERS if includes_header(machines, h) or
            h == 'control_interaction' and 'control_interaction' in site_features()]


def includes_header(machines, header):
    """Whether a machine's own C++ (its tests and tools aside) includes opxy/<header>.hpp."""
    from .machines import reads_sample_overview
    return any(reads_sample_overview(m.root, header) for m in machines if getattr(m, 'root', None))


def host_units(m):
    """The host builds of the header-tied SDK units a machine's own C++ or its tests include
    (a test may call a routine the machine itself does not)."""
    from .machines import reads_sample_overview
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
    units = []
    for m in machines:
        if loadable.loaded(m):  # its audio part, then its GUI part (display); the base holds nothing of it
            require(loadable.draws_part(m) or not track_control(m),
                    f'{m.id}: a loadable machine with track control needs a display the runtime draws')
            steps = ('voice', *('source:' + s for s in m.sources), *(('display',) if loadable.draws_part(m) else ()),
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
        if not loadable.loaded(m):  # a loadable machine has no record in the base
            steps += ('record',)
        units += [(f'{m.id}/{Path(step.removeprefix("source:")).stem}.o', m, step) for step in steps]
        # A machine's own routines (native/<name>.s), assembled into it alone.
        units += [(f'{m.id}/native_{unit.name}.o', m, 'native:' + unit.name) for unit in m.native]
    services = active_services(profile or config(), service_users(machines))
    units += sdk_plan(services, [h for h in UNIT_HEADERS.values() if includes_header(machines, h)],
                      linked_extensions(machines), master_shared(machines))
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
             'hook', 'send_fx', 'track_hooks', 'floor_hooks', 'idle_cut', 'sample_machines', 'sample_hooks', 'sample_callbacks', 'sample_cache', 'sample_cache_stock',
             'sample_cache_hooks', 'sample_progress', 'sample_progress_stock', 'pad_assignment',
             'pad_assignment_stock', 'drum_page', 'drum_controls_stock', 'sample_slice_entry', 'sample_slice_clock', 'drum_display_stock', 'screen_order',
             'screen_hooks', 'synth_controls', 'machine_tables', 'note_activity', 'project_companion',
             'profiling', 'lfo', 'lfo_stock', 'lfo_hooks', 'dsp_block', 'dsp_block_hooks', 'output_slack', 'output_slack_hooks', 'late_blocks', 'aux_brain', 'aux_brain_hooks',
             'stock_browser',
             'extension_runtime', 'extension_collection', 'extension_stock', 'usb_host', 'checkpoint', 'checkpoint_control', 'track_control',
             'input_monitor_stock', 'input_monitor_absent', 'live_input_stock', 'live_input_menu', 'live_input_hooks',
             'input_monitor_audio', 'input_monitor_hooks', 'input_monitor_ui', 'aux_menu', 'aux_menu_hooks',
             'track_control_hooks', 'track_control_project',
             'synth_pages', 'aux_tracks', 'aux_hooks', 'presets',
             'master_filter_state', 'master_filter_collection', 'master_filter_stock', 'master_filter_hooks', 'master_filter_panel',
             'players', 'player_hooks', 'keyboard_octaves', 'sample_overview', 'sample_overview_stock',
             'drum_machines', 'drum_values_stock', 'drum_synthesis_stock', 'drum_trigger', 'drum_hooks',
             'mixer', 'mixer_hooks', 'drum_send', 'drum_send_hooks', 'track_call', 'track_stage', 'drum_locks',
             'lock_handles', 'drumline', 'drumline_hooks', 'synth_shift_hooks', 'drum_kit_controls', 'drum_amp_envelope', 'drum_track_envelope',
             'telemetry_protocol', 'telemetry_native', 'telemetry_hooks', 'telemetry_registry', 'device_identity',
             'device_identity_hooks', 'sample_studio_host', 'sample_studio_hooks', 'sample_studio_audio', 'master_bus',
             'track_instrument', 'track_instrument_hooks', 'player_lifecycle', 'player_lifecycle_hooks', 'player_buttons', 'player_project', 'player_loops', 'player_global',
             'player_source_hooks', 'tone_pitch', 'tone_pitch_hooks', 'tone_voices', 'tone_voices_hooks',
             rom_float.UNIT, 'loadable', 'l2_loader', 'l2_loader_hooks')
# SDK units that exist only for a profile service, linked when a machine needs it.
UNIT_SERVICES = dict.fromkeys(('sample_machines', 'sample_hooks', 'sample_callbacks', 'sample_cache',
                               'sample_cache_stock', 'sample_cache_hooks', 'sample_progress',
                               'sample_progress_stock', 'pad_assignment', 'pad_assignment_stock', 'drum_page',
                               'drum_controls_stock', 'sample_slice_entry', 'sample_slice_clock', 'drum_display_stock', 'sample_overview', 'sample_overview_stock'), 'samples')
UNIT_SERVICES.update(dict.fromkeys(('players', 'player_hooks'), 'players'))
UNIT_SERVICES['keyboard_octaves'] = 'octaves'
# The l2_loader capability's run-time loader, its request, benchmark-status and background-tick hooks
# (tooling/l2_loader.py).
UNIT_SERVICES.update(dict.fromkeys(('l2_loader', 'l2_loader_hooks'), l2_loader.SERVICE))
UNIT_SERVICES['loadable'] = 'loadable'
# SDK units that patch nothing, each linked only when a machine's own C++ includes
# the header it implements (opxy/<header>.hpp); other builds are unchanged.
UNIT_HEADERS = {'sample_kernel': 'sample_kernel'}
# Their host builds, which a machine's host tests link in place of the device unit.
UNIT_HOST = {'sample_kernel': 'sdk/host/sample_kernel.cpp'}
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
# or later links it, the one kind of screen that calls it (screen_drawing.hpp played_pad).
UNIT_SERVICES['drum_trigger'] = 'played_pad'
# The drum-kit controls (SDK 1.23): their GUI unit only with a kit declaring any of them,
# and the note-off hook an ampEnvelope or trackEnvelope kit's adapter reads only with such a
# kit; a trackEnvelope kit's M2 page (the synth ADSR page) only with one.
UNIT_SERVICES['drum_kit_controls'] = 'kit_controls'
UNIT_SERVICES['drum_amp_envelope'] = 'amp_envelope'
UNIT_SERVICES['drum_track_envelope'] = 'track_envelope'
# A note player's track instrument (SDK 1.31, track_instrument.cpp): its publication, the
# compositor hook's entry that runs it and Controls.instrument, only with a player declaring it.
UNIT_SERVICES.update(dict.fromkeys(('track_instrument', 'track_instrument_hooks'), 'track_instrument'))
# A note player's lifecycle (SDK 1.38, player_lifecycle.cpp): the factory's and the turn's entries
# and the kept copies, only with a player declaring controlUpdates, lifecycle or saveShift.
UNIT_SERVICES.update(dict.fromkeys(('player_lifecycle', 'player_lifecycle_hooks'), 'player_lifecycle'))
# A note player's Shift buttons (SDK 1.39, player_buttons.cpp): the queued key dispatch's entry,
# only with a player declaring shiftButtons.
UNIT_SERVICES['player_buttons'] = 'player_buttons'
# Players' project state (SDK 1.41, player_project.cpp): what each track's player keeps in the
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
# A player's own units with a room above the default: its buffers (player_object.cpp.in).
PROJECT_ROOM_DEFINE = '-DOPXY_PLAYER_PROJECT_ROOM='


def project_state_sizes(machines):
    """The player_project unit's extra defines for `machines`: () when no player declares a room other
    than the default or extra state, so the unit is the one a build without the options makes."""
    from .definitions import PROJECT_STATE_DEFAULT
    sized = sorted((m.id, player_project_bytes(m)) for m in machines
                   if player_project_bytes(m) and player_project_bytes(m) != PROJECT_STATE_DEFAULT)
    extras = sorted((m.id, player_state_extra(m)) for m in machines if player_project_bytes(m) and player_state_extra(m))
    if not sized and not extras:
        return ()
    return (PROJECT_SIZES_DEFINE + ''.join(('OPXY_PROJECT_BIG(%s,%d)' if bytes > PROJECT_STATE_DEFAULT else 'OPXY_PROJECT_SIZE(%s,%d)')
                                           % (name, bytes) for name, bytes in sized),
            *((PROJECT_EXTRAS_DEFINE + ''.join('OPXY_PROJECT_EXTRA(%s,%d)' % entry for entry in extras),) if extras else ()))


# A player's pattern loop (SDK 1.44, player_loops.cpp): the sequencer's step pass hook's entry
# in a build without the step-lock handles, only with a player declaring patternLoop.
UNIT_SERVICES['player_loops'] = 'player_loops'
# A player's device-wide state (SDK 1.44, player_global.cpp): only with a player declaring globalState.
UNIT_SERVICES['player_global'] = 'player_global'
# A player's note source (SDK 1.46, player_source_hooks.s): note start's call of the track's
# player, only with a player declaring noteSource.
UNIT_SERVICES['player_source_hooks'] = 'player_source'
# A player's tone pitch (SDK 1.46, tone_pitch.cpp): the tones' offsets and their messages, and the
# voices' side (tone_voices.cpp: the messages taken, the voices' pitch moved, a kit's reading),
# only with a player declaring tonePitch. A drum kit declaring tonePitch (the kit_tone service,
# which links nothing) reads 0 through kit_absent without one (service_fallbacks).
UNIT_SERVICES.update(dict.fromkeys(('tone_pitch', 'tone_pitch_hooks'), 'tone_pitch'))
UNIT_SERVICES.update(dict.fromkeys(('tone_voices', 'tone_voices_hooks'), 'tone_voices'))
# Stock's mixer: three sites the per-key sends and Sample Studio's player share (mixer.cpp),
# and the track call's own handler when no track stage takes it (mixer_hooks.s), linked for a
# padMix kit, a drumline_page extension or a sample_studio extension.
UNIT_SERVICES.update(dict.fromkeys(('mixer', 'mixer_hooks'), 'mixer'))
# Per-key sends: the send buses' sources and the sends themselves, only for a padMix kit or
# a drumline_page extension.
UNIT_SERVICES.update(dict.fromkeys(('drum_send', 'drum_send_hooks'), 'drum_sends'))
# A synth's track stage (SDK 1.24, track_stage.py): the shared handler of stock's
# track call (track_call.s) and its runtime, linked only with such a synth. A build
# with per-key sends alone keeps their own handler.
UNIT_SERVICES.update(dict.fromkeys(('track_call', 'track_stage'), 'track_stage'))
# A padMix kit's step locks hook note start's pad payload (drum_locks.cpp).
UNIT_SERVICES['drum_locks'] = 'drum_locks'
# Their values by handle (lock_handles.cpp): the pool, the step hook and open-xy.locks.
UNIT_SERVICES['lock_handles'] = 'drum_locks'
# A drumline_page extension: stock Drumline's second page (drumline.hpp). It also
# uses the drums, samples, octaves, drum_sends and drum_locks services' hooks.
UNIT_SERVICES.update(dict.fromkeys(('drumline', 'drumline_hooks'), 'drumline'))
# A synth's Shift row (SDK 1.13): Shift and an encoder press switch its pages, as a
# press does without Shift (synth_controls.cpp sdk_synth_shift_press).
UNIT_SERVICES['synth_shift_hooks'] = 'synth_shift'
# A synth's or effect's audio snapshots on the device (audioTransport, audio_transport_native.hpp):
# the wire protocol, both processors' endpoints, their two hooks and the registry's lookup of
# the selected synths' and effects' banks, which their records give (audio_owner.hpp).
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
# Sample Studio (docs/sample-studio.md): an extension's editor in stock's sample library and its
# player on the audio board, by the library controller's entry branches and the browser screen's
# frame (service sample_studio), the master bus (master_bus) and the mixer (mixer).
SAMPLE_STUDIO_UNITS = ('sample_studio_host', 'sample_studio_hooks', 'sample_studio_audio')
UNIT_SERVICES.update(dict.fromkeys(SAMPLE_STUDIO_UNITS, 'sample_studio'))
# The master bus's shared handler, compiled only for a collection with both the studio and a
# master processor (master_shared) and linked whenever a selection uses either.
UNIT_SERVICES['master_bus'] = 'master_bus'
SAMPLE_STUDIO_ASSET = 'content/display/sample_studio.svg'
# CPU capabilities (docs/cpu-capabilities.md). The idle cut's render hook and its
# registry, and the send hook with the record its effects' inits write (send_bus.hpp:
# their adapters write it only in builds with idle).
UNIT_SERVICES['send_fx'] = 'idle'
UNIT_SERVICES['idle_cut'] = 'idle'
# Track mixing, the LFO pass check and the idle tape.
UNIT_SERVICES.update(dict.fromkeys(('track_hooks', 'floor_hooks'), 'block_trims'))
# The DSP board's per-block hook and the output slack it arms.
UNIT_SERVICES.update(dict.fromkeys(('dsp_block', 'dsp_block_hooks', 'output_slack', 'output_slack_hooks'), 'output_slack'))
# A hardware-profiling build's late-block counter (late_blocks.hpp): never a machine's or an extension's choice, so
# no other build (a kit, the builder, sdk.py build --profiling off) links it or changes a byte for it.
UNIT_SERVICES[LATE_BLOCKS] = LATE_BLOCKS
# The aux_brain capability (docs/extensions.md#aux-brain): stock's Brain on the MIDI and CV aux tracks' notes.
UNIT_SERVICES.update(dict.fromkeys(('aux_brain', 'aux_brain_hooks'), 'aux_brain'))
# The device identity (SDK 1.30, device_identity.cpp): the GUI's read and send, the audio
# processor's receive, and opxy_device_identity, linked only with a machine declaring it.
UNIT_SERVICES.update(dict.fromkeys(('device_identity', 'device_identity_hooks'), 'device_identity'))
# ROM float (SDK 1.34, rom_float.s): the entries into the boot ROM's float routines, linked only
# with a machine declaring romFloat, whose own references the build renames to them.
UNIT_SERVICES[rom_float.UNIT] = rom_float.SERVICE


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
    'romFloat': a machine of any kind declaring romFloat),
    'lateBlocks' for a hardware-profiling build's late-block counter (configuration's `late`),
    'extension' when it links extension code (native builds link all of the collection's;
    settings extensions link none), the capabilities they declare ('master_filter',
    'drumline_page', 'sampleStudio': a sample_studio extension, which needs a sample-family
    machine or a drumline_page extension for the samples service), the registry
    capabilities its extensions declare, and 'loadable' when it builds a machine file (the
    runtime's hooks on the audio role, loadable.cpp.in)."""
    users = ([m.kind for m in machines] + (['extension'] if linked_extensions(machines) else []) +
             (list(LOADER_BASE_USERS) if is_loader_base(machines)
              else ['loadable'] if has_loader(machines) else []))
    studio = any(e.sample_studio for e in extensions_of(machines))
    require(not studio or 'sample' in users or 'drum' in users or
            any(e.drumline_page is not None for e in extensions_of(machines)),
            'Sample Studio needs a sample-family machine in the build (the samples service)')
    checkpoint = any('checkpoint' in e.actions for e in extensions_of(machines))
    control = is_loader_base(machines) or any(track_control(m) or 'hidePages' in m.definition for m in machines)
    return (users + (['checkpoint'] if checkpoint else []) +
            (['checkpointControl'] if checkpoint and control else []) + ['trackControl' for m in machines if track_control(m)] +
            ['auxTrack' for m in machines if track_control(m) and track_control(m).get('aux')] +
            ['controlNotes' for m in machines if track_control(m).get('inputNotes')] +
            ['hidePages' for m in machines if 'hidePages' in m.definition] +
            ['padMix' for m in machines if pad_mix(m)] +
            (['motion'] if any(e.motion for e in extensions_of(machines)) else []) +
            (['inputMonitor'] if any('monitor_input' in e.actions for e in extensions_of(machines)) else []) +
            (['live_input'] if any(e.live_input for e in extensions_of(machines)) else []) +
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
            ['deviceIdentity' for m in machines if declares_device_identity(m.definition)] +
            [rom_float.KEY for m in rom_float.users(machines)] +
            (['master_filter'] if any(e.master_processor is not None for e in extensions_of(machines)) else []) +
            (['drumline_page'] if any(e.drumline_page is not None for e in extensions_of(machines)) else []) +
            (['sampleStudio'] if studio else []) +
            [c for e in extensions_of(machines) for c in extensions.active_capabilities(e)] +
            ([LATE_BLOCKS_USER] if collection_inputs(machines).get(LATE_BLOCKS) else []))


def module_bytes(profile):
    """Memory every selected machine and the SDK share: the reservation below the relocated stock tables."""
    return profile['reserved_bytes'] - profile['table_bytes']


def object_memory(data):
    """(initialized, zero-initialized) bytes a relocatable ELF32 object places in memory."""
    initialized = state = 0
    for _at, (_name, kind, flags, _address, _offset, size, *_rest) in elf_sections(data):
        if flags & 2:  # SHF_ALLOC
            if kind == 8:  # SHT_NOBITS
                state += size
            else:
                initialized += size
    return initialized, state


def memory_by_owner(directory, machines, profile=None, runtime_members=(), *, variants=None):
    """Bytes each machine (and 'sdk' for shared code, the selection's records object included)
    places in the module, before alignment."""
    usage = {}
    variants = variants or {}
    active = active_services(profile or config(), service_users(machines))
    loader = {l2_loader.RECORDS_OBJECT: None} if l2_loader.SERVICE in active else {}
    loadable_records = {loadable.RECORDS_OBJECT: None} if 'loadable' in active else {}
    for name, owner in {**object_owners(machines, profile, runtime_members), records.OBJECT: None,
                        **loadable_records, **loader}.items():
        initialized, state = object_memory(read(Path(directory) / variants.get(name, name)))
        share = usage.setdefault(owner or 'sdk', dict(initialized_bytes=0, state_bytes=0))
        share['initialized_bytes'] += initialized
        share['state_bytes'] += state
    return usage


def memory_summary(usage, total, limit):
    shares = sorted(((owner, sum(share.values())) for owner, share in usage.items()), key=lambda item: -item[1])
    padding = total - sum(size for _owner, size in shares)
    if padding > 0:
        shares.append(('alignment', padding))
    return f'{total / 1024:.1f} of {limit / 1024:.0f} KiB: ' + ', '.join(
        f'{owner} {size / 1024:.1f} KiB' for owner, size in shares)


def object_owners(machines, profile=None, runtime_members=()):
    """Object name -> owning machine ID (None for the SDK's shared objects), in link order."""
    return {**{name: (m.id if m else None) for name, m, _step in plan(machines, profile)},
            **{runtime.object_name(name): None for name in runtime_members}}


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


def runtime_objects(directory, gcc, units, definitions):
    """The authenticated arithmetic runtime members the compiled units need, written beside
    them in `directory`. The archive path is returned only after compiler_paths
    authenticates it; integer-only builds never parse it or gain runtime objects."""
    inputs = [read(Path(directory) / name) for name, _m, _step in units]
    if not runtime.needs_runtime(inputs, definitions):
        return []
    require(gcc['runtime'] is not None, 'This compiler profile has no authenticated arithmetic runtime')
    archive = runtime.archive_members(read(gcc['runtime']))
    candidates = {name: runtime.normalize_member(data) for name, data in archive.items()
                  if name.endswith('.o') and name[:-2] in runtime.MEMBERS}
    members = runtime.select(inputs, candidates, definitions)
    for member in members:
        obj = Path(directory) / runtime.object_name(member)
        obj.parent.mkdir(exist_ok=True)
        obj.write_bytes(candidates[member])
    return members


def number_suffixes(kind, own_screen=False):
    """A machine's link-time number symbols, after its prefix (configuration). By kind, not
    by name: an ID may extend another with "_fx" or "_screen"."""
    return (('_player_id', '_page_id') if kind == 'player' else ('_fx_id', '_fx_page_id') if kind == 'effect' else
            ('_engine_id', '_page_id', '_screen_page_id') if kind == 'sample' and own_screen else ('_engine_id', '_page_id'))


# The drum-kit controls' entry points that shared SDK units compiled with
# OPXY_KIT_CONTROLS call (drum_kit_controls.hpp).
KIT_CONTROLS_CALLS = ('sdk_drum_kit_unpack', 'sdk_drum_kit_keeps', 'sdk_drum_kit_setup', 'sdk_drum_kit_edit',
                      'sdk_drum_amp_tick')


# Players' project state's entry points startup.cpp calls in every build (startup.PLAYER_CALLS): a
# selection without the player_project service resolves each to kit_absent, which answers 0.
PLAYER_PROJECT_FALLBACKS = dict.fromkeys(('sdk_player_project_' + call[1] for call in PLAYER_CALLS), 'kit_absent')


LOADER_CONTENT_CALLS = ('sdk_loader_preset_type', 'sdk_loader_dir_open', 'sdk_loader_dir_next', 'sdk_loader_dir_close',
                        'sdk_loader_content_read')


def service_fallbacks(services, shared=False):
    """What a selection that does not use a service gets for the service's entry points
    that shared objects (startup's included) import: kit_absent, which answers 0. Track
    control's saved data, the aux service's start, every call into the step-lock
    handles (startup.LOCK_CALLS), stock Drumline's second page (startup's
    sdk_drumline_get), the drum-kit controls' entry points the shared drum units
    call in a build with such a kit (drum_kit_controls.hpp): each 0 is a kit without
    them, the mixer's two users (mixer.cpp), the per-key sends and Sample Studio's
    player, either of which a build that links the mixer may lack; in a collection
    with a track stage, the mixer's begin the shared track call handler makes
    (track_call.s) when the build links no mixer; and, in a collection with the
    device identity, the master processor's receiver, which the identity's receiver
    then replaces with stock's own setter (device_identity.cpp). In a collection with both
    Sample Studio and a master processor (`shared`, master_shared), the master bus's shared
    handler's calls into each (master_bus.cpp), which then runs stock's own code in its place.
    In every collection, players' project state's entry points (PLAYER_PROJECT_FALLBACKS), which
    startup.cpp calls whether or not a machine declares projectState, so it is one object."""
    fallbacks = {}
    if 'control' in services:
        fallbacks['control'] = dict.fromkeys(('sdk_control_kept_write', 'sdk_control_kept_load'), 'kit_absent')
    if 'aux' in services:
        fallbacks['aux'] = dict.fromkeys(('sdk_aux_startup', 'sdk_aux_machine_menu', 'sdk_aux_machine_turn'), 'kit_absent')
    if 'extensions' in services:
        fallbacks['input_monitor'] = {'sdk_input_monitor_startup': 'kit_absent'}
    if 'extensions' in services or 'aux_menu' in services:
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
        # The step-lock hook's next step (lock_handles.cpp sdk_lock_step): the players' pattern
        # loops when the build links them; kit_absent, which does nothing, otherwise.
        fallbacks['player_loops'] = {'sdk_player_loop_note': 'kit_absent'}
    if 'players' in services:
        # players.cpp's GUI frame calls the players' device-wide state (player_global.cpp);
        # kit_absent, which does nothing, in a build without a player declaring globalState.
        fallbacks['player_global'] = {'sdk_player_global_frame': 'kit_absent'}
    # Every build: startup.cpp calls them whether or not a machine declares projectState (startup.PLAYER_CALLS).
    fallbacks['player_project'] = dict(PLAYER_PROJECT_FALLBACKS)
    # Every build: the preset scan (presets.cpp) and the aux track browser (aux_tracks.cpp) ask the machine loader for
    # the content a loaded synth's .xymod carries; a build without it answers 0 (aux_tracks.cpp checks which).
    fallbacks['loadable'] = dict.fromkeys(LOADER_CONTENT_CALLS, 'kit_absent')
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
    # Also where the site declares them (site_features): its shared drum units then call them in every build.
    if 'kit_controls' in services or 'kit_controls' in site_features():
        fallbacks['kit_controls'] = dict.fromkeys(KIT_CONTROLS_CALLS, 'kit_absent')
    if 'device_identity' in services:
        # The global parameter receiver's next step after the device identity's
        # (device_identity.cpp): the master bus's (a master processor's or Sample
        # Studio's); kit_absent tells it to call stock's own setter instead.
        fallbacks.setdefault('master_bus', {})['sdk_master_receive'] = 'kit_absent'
    if 'player_buttons' in services:
        # The queued key dispatch's next step after a player's Shift buttons (player_buttons.cpp):
        # the extensions' router when the build links it; kit_absent tells it to call stock's
        # own dispatcher instead.
        fallbacks.setdefault('extensions', {})['sdk_extensions_key'] = 'kit_absent'
    if 'kit_tone' in services:
        # A drum kit's reading of its voice's tone offset (opxy/tone.hpp): the tone_voices service's
        # when the selection has a player declaring tonePitch; kit_absent, which answers 0 (no
        # player gives offsets), otherwise, so a kit alone links none of its hooks or memory.
        fallbacks['tone_voices'] = {'sdk_tone_voice_offset': 'kit_absent'}
    if 'loadable' in services:
        # The loader's tick (loadable.cpp.in sdk_loader_tick_hook) runs stock's background service through the audio
        # transport's handler and the on-chip loader's tick when the build links them; kit_absent tells it to call
        # stock's own routine, and no L2 tick.
        fallbacks.setdefault('telemetry', {})['sdk_telemetry_tick'] = 'kit_absent'
        fallbacks.setdefault(l2_loader.SERVICE, {})['sdk_l2_tick'] = 'kit_absent'
        # And it adds a loaded machine's blob and asks where it runs (sdk_l2_add, sdk_l2_where): 0 says the build has
        # no on-chip loader.
        fallbacks[l2_loader.SERVICE]['sdk_l2_add'] = 'kit_absent'
        fallbacks[l2_loader.SERVICE]['sdk_l2_where'] = 'kit_absent'
    if 'l2_loader' in services:
        # The on-chip loader's tick runs stock's background service through the audio transport's handler when
        # the build links it; kit_absent tells it to call stock's own routine (l2_loader_hooks.s).
        fallbacks.setdefault('telemetry', {})['sdk_telemetry_tick'] = 'kit_absent'
    if shared:
        fallbacks.setdefault('master_filter', {}).update(dict.fromkeys(MASTER_PROCESSOR_BUS, 'kit_absent'))
        fallbacks.setdefault('sample_studio', {}).update(dict.fromkeys(MASTER_STUDIO_BUS, 'kit_absent'))
    return fallbacks


# What mixer.cpp calls at each of the mixer's sites: the per-key sends' entry points and
# Sample Studio's player's.
MIXER_SENDS = ('sdk_drum_send_begin', 'sdk_drum_send_voice', 'sdk_drum_send_gain', 'sdk_drum_send_own_mix')
MIXER_STUDIO = ('sdk_studio_mixer_begin', 'sdk_studio_voice', 'sdk_studio_gain', 'sdk_studio_level')
# What the master bus's shared handler calls (master_bus.cpp): the master processor's entries
# and Sample Studio's player's.
MASTER_PROCESSOR_BUS = ('sdk_processor_process', 'sdk_processor_receive')
MASTER_STUDIO_BUS = ('sdk_studio_master', 'sdk_studio_receive')


def absent_extension_symbols(e):
    """The accessors an unselected extension's object defines, each resolving to
    kit_absent (null), as builder/core.mjs linkKit resolves them."""
    suffixes = ('hooks',) + (('motion',) if e.motion else ()) + (('processor', 'panel') if e.master_processor is not None else ())
    return {f'sdk_extension_{e.id}_{suffix}': 'kit_absent' for suffix in suffixes}


def absent_numbers(absent):
    """Unselected machines have no numbers (builder/core.mjs numberSymbols): each number
    symbol they have, a sample engine's own screen page included, is 0. No object a
    selection links names them."""
    return {m.prefix + suffix: 0 for m in absent
            for suffix in number_suffixes(m.kind, m.kind == 'sample' and m.display != 'stock')}


def records_object(directory, tools, machines):
    """The selection's records object (records.OBJECT, tooling/records.py), assembled into
    `directory` with the pinned assembler: the only object a selection decides."""
    directory = Path(directory)
    source = (directory / records.OBJECT).with_suffix('.s')
    source.parent.mkdir(exist_ok=True)
    # A loadable machine has no record: the runtime registers it from its file (loadable.cpp.in).
    source.write_text(records.assembly([m for m in machines if not loadable.loaded(m)],
                                       has_loader(machines)), encoding='utf-8', newline='\n')
    execute([tools['as'], '-mcpu=bf707', '-o', directory / records.OBJECT, source])
    obj = directory / records.OBJECT
    obj.write_bytes(normalize_object(read(obj)))


def loadable_records_object(directory, tools, profile, machines, services):
    """The selection's base-specific loader records object (loadable.RECORDS_OBJECT,
    tooling/loadable.py), assembled into `directory` with the pinned assembler."""
    directory = Path(directory)
    source = (directory / loadable.RECORDS_OBJECT).with_suffix('.s')
    source.parent.mkdir(exist_ok=True)
    source.write_text(loadable.records_assembly(
        machines, services=services, l2=l2_loader.SERVICE in services, rules=profile['identities']),
        encoding='utf-8', newline='\n')
    execute([tools['as'], '-mcpu=bf707', '-o', directory / loadable.RECORDS_OBJECT, source])
    obj = directory / loadable.RECORDS_OBJECT
    obj.write_bytes(normalize_object(read(obj)))


def linker_script(directory, profile):
    """The reviewed linker script for standard memory; for the experimental larger memory, the
    same script with only its module region moved and grown, written beside the objects."""
    reviewed = config()
    if memory_of(profile, reviewed) == STANDARD:
        return ROOT / LINKER
    script = Path(directory) / EXPANDED_SCRIPT
    script.write_text(linker_text(read(ROOT / LINKER).decode('utf-8'), reviewed, profile), encoding='utf-8', newline='\n')
    return script


def link(directory, tools, profile, definitions, machines, selected, name='module', runtime_members=(),
         chosen_extensions=None, script=None):
    """Link the selected machines' objects, their records object and the chosen extensions'
    (all of them by default), compiled in `directory` for the whole collection, as the
    builder does; None, or how they overflow the shared module memory."""
    chosen = subset(machines, selected, chosen_extensions)
    absent = [m for m in machines if m not in selected]
    records_object(directory, tools, chosen)
    aliases = {}
    for e in extensions_of(machines):
        if e not in extensions_of(chosen):
            aliases.update(absent_extension_symbols(e))
    # Entry points of services the whole collection's shared objects (startup's
    # included) call into but this selection doesn't link, as the builder resolves them.
    used = active_services(profile, service_users(chosen))
    services = active_services(profile, service_users(machines))
    if 'loadable' in used:
        loadable_records_object(directory, tools, profile, chosen, used)
    variants = selection_variants(services, used)
    for service, fallbacks in service_fallbacks(services, master_shared(machines)).items():
        if service not in used:
            aliases.update(fallbacks)
    # The data symbols SDK code names stock data through (data_symbols): every link defines them, at stock's
    # addresses or where fast_memory moves them.
    definitions = {**definitions, **absent_numbers(absent), **data_symbols(profile, used)}
    # A loadable machine is numbered by the device's index, never by the base.
    definitions = {k: v for k, v in definitions.items()
                   if not any(loadable.loaded(m) and k in (m.prefix + '_engine_id', m.prefix + '_page_id') for m in machines)}
    # The l2_loader capability's records are the module's last initialised data (tooling/l2_loader.py): their object
    # is the link's last, so nothing of code or constant data moves when they grow.
    loader = [l2_loader.RECORDS_OBJECT] if l2_loader.SERVICE in used else []
    loadable_records = [loadable.RECORDS_OBJECT] if 'loadable' in used else []
    # GNU ld synthesizes FILE symbols from object arguments; relative names keep
    # independent rebuilds byte-identical.
    command = [tools['ld'], '-T', script or linker_script(directory, profile), f'-Map={name}.map', '-o', f'{name}.elf',
               *(f'--defsym={key}={value:#x}' for key, value in definitions.items()),
               *(f'--defsym={key}={value}' for key, value in aliases.items()),
               *(variants.get(object_name, object_name) for object_name, m, step in plan(chosen, profile)
                 if not loadable.in_file(m, step)),
               records.OBJECT, *loadable_records,
               *(runtime.object_name(member) for member in runtime_members), *loader]
    def linked():
        try:
            subprocess.check_output([str(arg) for arg in command], cwd=directory, stderr=subprocess.STDOUT, text=True,
                                    timeout=120)
        except subprocess.CalledProcessError as error:
            rom_float.require_declared(error.output)
            overflow = re.search(r"region `MODULE' overflowed by (\d+) bytes", error.output or '')
            if not overflow and 'Module overlaps the relocated tables' not in (error.output or ''):
                raise
            usage, limit = memory_by_owner(directory, chosen, profile, runtime_members, variants=variants), module_bytes(profile)
            total = limit + int(overflow.group(1)) if overflow else sum(sum(share.values()) for share in usage.values())
            return memory_summary(usage, total, limit)
        return None
    if name != FIT:
        return linked()
    # A link that only asks whether the selection fits (linked_machines; its module is removed): its answer, kept by
    # everything ld reads (object_cache.remembered), the objects' owners and the tool, as the link's own.
    inputs = [str(a) for a in command[6:] if not str(a).startswith('--defsym=')]  # after -o and its output
    script = Path(command[2])
    return object_cache.remembered(
        dict(link=[str(a) for a in command[1:]], ld=object_cache.file_identity(tools['ld']),
             script=object_cache.file_identity(script), owners=[[m.id, m.kind] for m in chosen],
             profile=profile, variants=variants), directory, inputs, linked)


# The name of a link that only asks whether its selection fits (linked_machines).
FIT = 'fit'


def linked_machines(directory, tools, profile, machines, definitions, runtime_members=()):
    """The machines the module links: all of them when they fit. Otherwise, a collection
    holding Open-XY's own machines links those and every extension; each other machine
    must fit on its own, and each extension beside those machines. People choose which
    machines they install, and the builder refuses a selection that does not fit."""
    from .catalog import OFFICIAL
    overflow = link(directory, tools, profile, definitions, machines, machines, runtime_members=runtime_members)
    if overflow is None:
        return machines
    core = [m for m in machines if m.id in OFFICIAL or loadable.loaded(m)]  # a loadable machine is linked apart, never dropped
    require(core and (len(core) < len(machines) or extensions_of(machines)),
            'Machines exceed the shared module memory, ' + overflow)
    for m in machines:
        if m not in core:
            # Beside the loaded machines: shared units (startup's included) call their runtime.
            alone = link(directory, tools, profile, definitions, machines,
                         [x for x in machines if x is m or loadable.loaded(x)], FIT, runtime_members, ())
            require(alone is None, f'{m.id} exceeds the shared module memory on its own, ' + str(alone))
    for e in extensions_of(machines):
        beside_machines = core
        if getattr(e, 'sample_studio', False) and not any(m.kind in ('sample', 'drum') for m in core):
            sample_m = next((m for m in machines if m.kind in ('sample', 'drum')), None)
            if sample_m is not None:
                beside_machines = core + [sample_m]
        beside = link(directory, tools, profile, definitions, machines, beside_machines, FIT, runtime_members,
                      (e,))
        require(beside is None, f'The {e.id} extension does not fit beside the official machines, ' + str(beside))
    for leftover in ('fit.elf', 'fit.map'):
        (directory / leftover).unlink(missing_ok=True)
    overflow = link(directory, tools, profile, definitions, machines, core, runtime_members=runtime_members)
    require(overflow is None, 'The official machines and the extensions exceed the shared module memory, ' + str(overflow))
    return subset(machines, core)


# Audio code placement (hot_code at 1, docs/cpu-capabilities.md#hot_code): the linker script's one .text
# line, which the placed script extends; and the script's name in the build folder.
PUBLIC_TEXT = '  .text : { *(.text .text.*) } > MODULE\n'
PLACED_SCRIPT = 'module-placed.ld'


def audio_slots(m):
    """Machine `m`'s method table symbol and the offsets of its audio slots: the functions stock calls for it
    every block (render, an effect's process, a player's audio calls)."""
    if m.kind == 'synth' and loadable.loaded(m):
        # A loaded synth's part has no method table (interface 0.1): its callback table's render word
        # (loaded_voice.cpp.in, tooling/l2_hot.py LOADED_VTABLE).
        return f'{m.prefix}_audio', l2_hot.LOADED_VTABLE[1]
    table, slot = {'effect': (f'_{m.prefix}_fx_vtable', 0x10),
                   'player': (f'_{m.prefix}_player_vtable', 0x14),
                   'drum': (f'_{m.prefix}_vtable', 12)}.get(m.kind, (f'_{m.prefix}_vtable', 8))
    return table, ((0x14, 0x18, 0x1c, 0x28, 0x34) if m.kind == 'player' else (slot,))


def audio_entries(m, symbols, word):
    """The functions stock calls for machine `m` every block (audio_slots). `symbols` as formats.elf32 gives
    them, `word` reads the module."""
    table, slots = audio_slots(m)
    return [word(symbols[table]['value'] + offset) for offset in slots]


# Relocation types: a direct call or jump (pcrel24: CALL, JUMP.L), and a data word (a method table's slot).
CALL_RELOCATIONS, WORD_RELOCATION = (10, 13), 18


def object_tables(data):
    """(sections, symbols, relocations) of a Blackfin relocatable object, as the browser builder reads them
    (builder/core.mjs readObject): sections [(name, flags, size)], symbols [(name, binding, section)] and
    relocations [(section, offset, type, symbol)]."""
    headers = [h for _at, h in elf_sections(data)]
    text = lambda table, at: data[table[4] + at:data.index(b'\0', table[4] + at)].decode('utf-8')
    names = headers[struct.unpack_from('<H', data, 50)[0]]
    sections = [(text(names, h[0]), h[2], h[5]) for h in headers]
    tables = [h for h in headers if h[1] == 2]
    require(len(tables) == 1, 'Expected one symbol table')
    table, strings = tables[0], headers[tables[0][6]]
    symbols = []
    for at in range(table[4], table[4] + table[5], 16):
        name, value, _size, info, _other, section = struct.unpack_from('<IIIBBH', data, at)
        symbols.append((text(strings, name), value, info >> 4, section))
    relocations = []
    for h in headers:
        for at in range(h[4], h[4] + h[5], 12) if h[1] == 4 else ():
            offset, info = struct.unpack_from('<II', data, at)
            relocations.append((h[7], offset, info & 255, info >> 8))
    return sections, symbols, relocations


def map_input_sections(text):
    """[(object, section, start, size)] of every non-empty .text input section a GNU ld map places, in link
    order (a long section name wraps its address, size and object onto the next line)."""
    out, pending = [], None
    for line in text.splitlines():
        if pending is not None:
            m = re.match(r'^\s+0x([0-9a-f]+)\s+0x([0-9a-f]+)\s+(\S+\.o)\s*$', line)
            if m and int(m.group(2), 16):
                out.append((m.group(3), pending, int(m.group(1), 16), int(m.group(2), 16)))
            pending = None
            continue
        m = re.match(r'^ (\.text\S*)(?:\s+0x([0-9a-f]+)\s+0x([0-9a-f]+)\s+(\S+\.o))?\s*$', line)
        if m and m.group(2) is None:
            pending = m.group(1)
        elif m and int(m.group(3), 16):
            out.append((m.group(4), m.group(1), int(m.group(2), 16), int(m.group(3), 16)))
    return out


def audio_sections(objects, machines):
    """The .text input sections (object, section name) holding the code each block's audio runs for `machines`:
    each section a machine's audio slot (audio_slots) names, and each section a direct call or jump (a pcrel24
    relocation) of a reached section names, through the objects' own symbols, and each function a machine lists as
    hot (a HOT_SECTION section, hot_functions; its calls are not followed). `objects`: [(name, bytes)] in link order.
    Calls through pointers are not followed. In link order. The browser builder computes the same from a kit's
    objects (builder/core.mjs audioSections)."""
    tables = [object_tables(data) for _name, data in objects]
    defined = {}
    for index, (_sections, symbols, _relocations) in enumerate(tables):
        for name, value, binding, section in symbols:
            if binding == 1 and 0 < section < 0xff00 and name:
                defined[name] = (index, section, value)

    def target(index, symbol):
        name, _value, _binding, section = tables[index][1][symbol]
        return (index, section) if 0 < section < 0xff00 else defined.get(name, (None, None, None))[:2]

    work = []
    for m in machines:
        table, slots = audio_slots(m)
        require(table in defined, 'No method table for ' + m.id)
        index, section, value = defined[table]
        for offset in slots:
            slot = [r for r in tables[index][2] if r[0] == section and r[1] == value + offset and r[2] == WORD_RELOCATION]
            require(len(slot) == 1, f'{m.id}: audio slot {offset:#x} is not a relocated word')
            work.append(target(index, slot[0][3]))
    reached = set()
    while work:
        at = work.pop()
        if at[0] is None or at in reached:
            continue
        index, section = at
        name, flags, _size = tables[index][0][section]
        if not (flags & 4 and re.fullmatch(r'\.text(\..*)?', name)):
            continue
        reached.add(at)
        work.extend(target(index, r[3]) for r in tables[index][2] if r[0] == section and r[2] in CALL_RELOCATIONS)
    reached |= {(index, section) for index, (sections, _s, _r) in enumerate(tables)
                for section, (name, flags, _size) in enumerate(sections) if flags & 4 and name.startswith(HOT_SECTION)}
    out = []
    for index, (name, _data) in enumerate(objects):
        sections = tables[index][0]
        for section, (section_name, _flags, size) in enumerate(sections):
            if (index, section) in reached and size:
                require(sum(1 for s in sections if s[0] == section_name) == 1, f'{name}: two sections named {section_name}')
                out.append((name, section_name))
    return out


def placed_script(directory, sections, base=None):
    """The build's linker script (`base`: linker_script's, the reviewed LINKER by default) with `sections`
    ((object, section) pairs) linked first, in order, ahead of all other code; written into the build folder.
    Nothing else in it changes."""
    text = read(base or ROOT / LINKER).decode('utf-8')
    require(text.count(PUBLIC_TEXT) == 1, 'Unreviewed linker sections')
    require(all(re.fullmatch(r'[A-Za-z0-9_./+-]+\.o', obj) and re.fullmatch(r'\.text[A-Za-z0-9_.$]*', name)
                for obj, name in sections), 'Unexpected object or section name for placement')
    placed = ''.join(f'{obj}({name}) ' for obj, name in sections)
    path = Path(directory) / PLACED_SCRIPT
    path.write_text(text.replace(PUBLIC_TEXT, '  .text : { ' + placed + '*(.text .text.*) } > MODULE\n'),
                    encoding='utf-8', newline='\n')
    return path


def link_objects(machines, selected, profile, runtime_members, chosen_extensions=None):
    """The object names link() passes GNU ld, in its order."""
    chosen = subset(machines, selected, chosen_extensions)
    return ([object_name for object_name, _m, _step in plan(chosen, profile)] + [records.OBJECT] +
            [runtime.object_name(member) for member in runtime_members])


def place_audio_code(directory, tools, profile, machines, linked, definitions, runtime_members):
    """Relink the module with the code each block's audio runs (audio_sections) first, contiguous, so it shares
    the code cache with as little else as the link allows. Returns what was placed, for the compile report."""
    directory = Path(directory)
    names = link_objects(machines, list(linked), profile, runtime_members, extensions_of(linked))
    hot = audio_sections([(name, read(directory / name)) for name in names], linked)
    script = placed_script(directory, hot, linker_script(directory, profile))
    overflow = link(directory, tools, profile, definitions, machines, list(linked), runtime_members=runtime_members,
                    chosen_extensions=extensions_of(linked), script=script)
    require(overflow is None, 'The placed audio code no longer fits, ' + str(overflow))
    placed = [s for s in map_input_sections((directory / 'module.map').read_text(encoding='utf-8')) if s[:2] in set(hot)]
    return dict(sections=len(hot), bytes=sum(size for _o, _n, _s, size in placed))


# What a project companion holds besides open-xy.control, open-xy.locks and open-xy.players
# (project_companion.cpp locks_budget): its envelope and sections, and each machine it lists.
COMPANION_FIXED_BYTES = 2048
COMPANION_MACHINE_BYTES = 128
# open-xy.locks at its most (lock_handles.cpp): the step-lock pool's whole saved form
# (lock_pool.hpp kSavedBytes, 24 KiB) in base64, and the section around it.
LOCKS_SECTION_MOST = 24 * 1024 // 3 * 4 + 96
# open-xy.parts, naming the players' part or saying it went unwritten, with a margin
# (project_companion.cpp kPartsRoom): taken from the locks' room too.
COMPANION_PARTS_BYTES = 200


def check_companion_room(machines, services):
    """A save keeps every step lock in the companion, which every reader takes up to
    definitions.COMPANION_LIMIT, beside its machines (its players can go to their part). A
    collection with the step-lock service whose machines would leave the locks less than their
    most is refused rather than have a save leave locks out."""
    from .definitions import COMPANION_LIMIT
    if 'drum_locks' not in services:
        return
    need = COMPANION_FIXED_BYTES + COMPANION_MACHINE_BYTES * len(machines) + LOCKS_SECTION_MOST + COMPANION_PARTS_BYTES
    require(need <= COMPANION_LIMIT,
            f'{len(machines)} machines leave a project companion less room than its step locks can take: '
            f'{need} bytes of the {COMPANION_LIMIT} it holds. Select fewer machines')


def selected_services(profile, machines):
    """The build capabilities and services the whole collection selects (idle's adapters follow it)."""
    return active_services(profile, service_users(machines))


def adapter_source(folder, m, step, sweep, services, memory=voice_heap.STANDARD):
    """Write machine `m`'s generated source for plan step `step` (voice, display, screen, fx_object, registration,
    control, sample_voice, player_object, record) into `folder`; `services` as selected_services gives them, and
    `memory` the module memory layout, which places a synth's voices (voice_heap.py). Host only:
    a test compares these sources for a build that selects nothing against the checkout without the CPU
    capabilities (tests/test_off_unless_asked.py)."""
    def display_unit():
        generate_display(folder, machine=m)
        return folder / 'display_binding.cpp'
    # A loadable synth's file imports only the export table (tooling/loadable.py): no sweep, no idle cut.
    loaded = loadable.loaded(m)
    # A loaded synth's voice unit is only its engine's entries: the base holds its voice pool (loaded_voices.hpp).
    return {'voice': lambda: generate_loaded_voice(folder, m) if loaded else
                     generate_voice(folder, m, sweep, idle='idle' in services, memory=memory),
            'display': display_unit,
            'screen': lambda: generate_screen(folder, m),
            'fx_object': lambda: generate_fx_object(folder, m, benchmark=True, idle='idle' in services,
                                                    l2_data=l2_loader.DATA_SERVICE in services),
            'registration': lambda: generate_registration(folder, m, memory),
            'control': lambda: generate_control(folder, m),
            'sample_voice': lambda: generate_sample_voice(folder, m, benchmark=True),
            'player_object': lambda: generate_player_object(folder, m),
            'record': lambda: records.generate(folder, m, sweep)}[step]()


def compile_collection(directory, toolchain, compiler, profile, machines, definitions, version, profiling=True,
                       sweep=False, mix=False, loadable_root=loadable.DEFAULT_ROOT,
                       loadable_preload=False, loadable_disagree=None, loadable_heap_budget=None):
    """Compile every machine and link those that fit (linked_machines), labelled with the
    release version; return the module bytes, report and patched profile. With `mix` the
    diagnostic runner ends with the mixed workload (tooling/benchmark.py mix_unit); without
    it the runner is compiled as before. With `loadable_preload` the GUI role places the loaded synths' audio
    parts too, and a profiling build measures them (docs/profiling.md). `loadable_disagree`: a loaded machine
    the GUI role reports wrong, so the processors disagree about it (development). `loadable_heap_budget`: the
    heap the start's mods may take on each processor with either memory (None: the tested loadable.HEAP_BUDGET,
    GUI_BUDGET and their expanded figures; another only for a stress test, development)."""
    require(type(profiling) is bool and type(sweep) is bool and type(mix) is bool,
            'Profiling, sweep and mix must be booleans')
    require(profiling or not sweep, 'A control sweep needs a profiling build')
    require(profiling or not mix, 'The mixed workload needs a profiling build')
    require(type(loadable_preload) is bool, 'Preload must be a boolean')
    require(not loadable_preload or any(loadable.loaded(m) for m in machines), 'Preloading needs a loadable machine')
    require(loadable_disagree is None or any(loadable.loaded(m) and m.id == loadable_disagree for m in machines),
            'Only a loadable machine can be made to disagree')
    directory = Path(directory)
    for m in machines:
        if m.display != 'stock':
            validate_panel(m)
    check_sources(machines)
    check_l2_services(selected_services(profile, machines))
    tools = tool_paths(toolchain)
    gcc = compiler_paths(compiler)
    require(sha(read(ROOT / LINKER)) == profile['linker_sha256'], 'Unreviewed memory layout')
    before = provenance(machines)
    # Aux takeovers are counted over the whole collection, which every selection is part of.
    check_track_controls(machines)

    data_services = selected_services(profile, machines)
    check_companion_room(machines, data_services)
    # The layout places each synth's voices (voice_heap.py): a heap synth's go to module memory
    # with the experimental larger one, as the builder's units for it do (layout_objects).
    memory = memory_of(profile, config())
    # The SDK units whose source a unit capability chooses (fast_helpers); none in most builds.
    chosen_sources = unit_sources(machines, profile)

    def assemble_unit(source, obj):
        execute([tools['as'], '-mcpu=bf707', '-I', ROOT, '-o', obj, source])

    # The SDK's units of a build with a kit declaring the drum-kit controls see
    # OPXY_KIT_CONTROLS, and of a build with a modelEdit kit OPXY_MODEL_EDIT; a machine's
    # own units never do. A machine's own units take its own defines alone (own_unit_defines):
    # a player declaring trackInstrument, Controls.instrument.
    # A collection offering hot_code (hot_code_offered): each machine function in a section of its own, which
    # audio code placement can move, and every SDK unit with OPXY_HOT_CODE (HOT_CODE_DEFINE), one set of objects
    # for builds with and without the step. Every other build compiles as without it.
    offered = hot_code_offered(machines, profile)
    placing = hot_code_on(machines, profile)
    defines = sdk_unit_defines(profile, machines)
    sdk_unit = sdk_unit_source(machines, defines, shared_headers(machines),
                               active_services(profile, service_users(machines)), version, chosen_sources, mix=mix)
    sdk_asm = sdk_assembler_flags(defines)

    # In such a collection, a machine listing hot functions (hot_functions): the names each of its units defines,
    # checked once all are built. Without the plan, its list is not read.
    hot_found = {}
    hot_lock = threading.Lock()

    def cxx(source, obj, m):
        # A machine unit of a collection offering hot_code: one section per function, its listed ones renamed.
        found = compile_machine_cxx(gcc, tools, m, source, obj, offered)
        if offered and hot_functions(m):
            with hot_lock:
                names, functions = hot_found.setdefault(m.id, (set(), set()))
                names.update(found[0])
                functions.update(found[1])

    services = active_services(profile, service_users(machines))
    input_features = 'motion_runtime' in services
    overlay = 'input_overlay' in services
    plain_sdk_unit = sdk_unit_source(machines, defines,
                                     shared_headers(machines),
                                     services, version, chosen_sources, input_features=False, mix=mix)

    def build_plain_aux(step, obj):
        obj.parent.mkdir(parents=True, exist_ok=True)
        return build_sdk_unit(gcc, tools, plain_sdk_unit(obj.parent, step), obj, sdk_asm)


    def build_unit(obj, m, step, *, input_features=input_features):
        folder = obj.parent
        folder.mkdir(parents=True, exist_ok=True)
        if m is None:
            source = sdk_unit if input_features else plain_sdk_unit
            return build_sdk_unit(gcc, tools, source(folder, step), obj, sdk_asm)
        if step.startswith('source:'):
            return cxx(m.source(step.removeprefix('source:')), obj, m)
        if step.startswith('native:'):
            unit = next(u for u in m.native if u.name == step.removeprefix('native:'))
            assemble_unit(unit.path, obj)
            return check_native_object(execute([tools['objdump'], '-h', '-t', obj]), unit, f'{m.id}/native/{unit.name}.s')
        return cxx(str(adapter_source(folder, m, step, sweep, data_services, memory)), obj, m)

    # The SDK units' sources first, one at a time (some are generated into the shared sdk folder); then each SDK
    # unit compiles on its own, and each machine's units in order in one job (they share its generated-source
    # folder). The jobs run side by side (build_jobs); every object is the same as built one at a time.
    units = plan(machines, profile)
    sdk_how = {}
    for name, m, step in units:
        if m is None:
            obj = directory / name
            obj.parent.mkdir(parents=True, exist_ok=True)
            if step == 'loadable':  # the shared startup loader runtime (tooling/loadable.py generate)
                sdk_how[name] = ('cxx', str(loadable.generate(obj.parent, (), loadable_root, loadable_preload,
                                                              loadable_disagree, heap_budget=loadable_heap_budget)),
                                 includes(), defines)
            else:
                sdk_how[name] = (sdk_unit if input_features else plain_sdk_unit)(obj.parent, step)

    def finished_unit(name, m, step):
        obj = directory / name
        if m is None:
            build_sdk_unit(gcc, tools, sdk_how[name], obj, sdk_asm)
        else:
            build_unit(obj, m, step)
        # Disable string pooling so the browser linker places sections exactly as GNU ld does.
        obj.write_bytes(normalize_object(read(obj)) if m is None else finish_machine_object(read(obj), m, step))
        no_truncated_relocations(tools, obj, name)

    in_parallel([*([u for u in units if u[1] is m] for m in machines), *([u] for u in units if u[1] is None)],
                lambda unit: finished_unit(*unit))
    outside = []  # every loaded machine's, so one build names them all
    for x in machines:
        if loadable.loaded(x):  # a part binds to the base only through the export table
            parts = (('audio', [name for name, owner, step in units if owner is x and loadable.is_body(owner, step)]),
                     ('GUI', loadable.gui_objects(directory, units, x)))
            for part, names in parts:
                try:
                    loadable.check_imports(x, [read(directory / name) for name in names], part)
                except ValueError as error:
                    outside.append(str(error))
    require(not outside, '\n'.join(outside))
    for m in machines:
        if offered and hot_functions(m) is not None:
            check_hot_functions(m, *hot_found.get(m.id, (set(), set())))
    # Browser kits can drop the overlay from a selection after compilation.
    # Keep the two original aux objects available with the same link positions.
    if {'aux', 'input_overlay'} <= services:
        for step in ('aux_tracks', 'aux_hooks'):
            obj = directory / 'sdk' / (step + '_plain.o')
            build_plain_aux(step, obj)
            obj.write_bytes(normalize_object(read(obj)))
    if input_features:
        variants = plain_extension_variants(services)
        for name, _m, step in plan(machines, profile):
            if name not in variants:
                continue
            obj = directory / 'sdk' / 'plain' / Path(name).name
            build_unit(obj, None, step, input_features=False)
            obj.write_bytes(normalize_object(read(obj)))
            no_truncated_relocations(tools, obj, name)
    if 'input_monitor' in services:
        obj = directory / 'sdk/input_monitor_absent.o'
        build_unit(obj, None, 'input_monitor_absent')
        obj.write_bytes(normalize_object(read(obj)))
    # Before any link: one that leaves some machines out (linked_machines) can't see their clash.
    one_definition([(owner, read(directory / name)) for name, owner in object_owners(machines, profile).items()],
                   {m.id: m.name for m in machines})
    stack_usage(directory)
    loader_on = l2_loader.SERVICE in data_services
    # A loaded machine's objects are not the base's: what they call goes through the export table.
    runtime_members = runtime_objects(directory, gcc, [u for u in plan(machines, profile)
                                                        if u[1] is None or not loadable.in_file(u[1], u[2])], definitions)
    if loader_on:
        write_l2_records(directory, tools, [], l2_wide_on(profile, machines))   # the first link's empty table
    linked = linked_machines(directory, tools, profile, machines, definitions, runtime_members)
    placement = place_audio_code(directory, tools, profile, machines, linked, definitions, runtime_members) if placing else None
    # Both on: the on-chip loader's records are finalized from the placed link and linked again with its script, so
    # the placement stands and the blobs name the code where the placed link put it (l2_loader_step).
    loader = (l2_loader_step(directory, tools, profile, definitions, machines, linked, runtime_members,
                             **({'script': directory / PLACED_SCRIPT, 'chosen_extensions': extensions_of(linked)}
                                if placing else {}))
              if loader_on else None)
    module, sizes, patch_profile, hooks, stack, usage = check_module(directory, tools, profile, linked, profiling,
                                                                   runtime_members)
    bodies = {}
    linked_services = active_services(profile, service_users(linked))
    loader_exports = None
    address = None
    if has_loader(linked):
        _sections, symbols = elf32(read(directory / 'module.elf'))
        loader_exports = [symbols[name]['value'] for name in loadable.export_symbols(linked_services)]
    if any(loadable.loaded(m) for m in linked):
        rooms = loadable.rooms(directory, plan(machines, profile), object_memory)
        units = plan(machines, profile)
        gui_parts = {m.id: set(loadable.gui_objects(directory, units, m)) for m in linked if loadable.loaded(m)}
        gui_rooms = loadable.rooms(directory, units, object_memory,
                                   lambda m, step, name: loadable.loaded(m) and name in gui_parts[m.id])
        # Every part is linked at the module's end (and DELTA above it, for its fix-ups): any
        # address would do, since the device places each in its own heap block.
        address = -(-symbols['__extensions_module_end']['value'] // loadable.LINE) * loadable.LINE
        exports = loader_exports
        numbers = {}
        for m in sorted((m for m in linked if loadable.loaded(m)), key=loadable.loaded):
            objects = [name for name, owner, step in plan([m], profile) if loadable.is_body(owner, step)]
            gui_objects = loadable.gui_objects(directory, plan([m], profile), m)
            data, image, summary = loadable.link_body(directory, tools, execute, m, objects, address, rooms[m.id], exports,
                                                      gui_objects, gui_rooms.get(m.id, 0),
                                                      l2_part(directory, tools, m, objects))
            # state.json holds the layout's numbers for it (seeded, never renumbered: tooling/contract.py).
            summary.update(engine=m.identity['engine'], page=m.identity['page'])
            numbers[m.id] = summary['engine'], summary['page']
            # Its audio entry's stack, within the body (calls into the base's runtime are leaves).
            elf = directory / f'{m.id}.loadable.{address:x}.elf'
            summary['audio_stack_bytes'] = audio_stack_bounds(
                execute([tools['objdump'], '-h', '-dr', elf]), image, address,
                elf32(read(elf))[1], [m], native_entries([m], elf32(read(elf))[1]))[m.id]
            bodies[m.id] = data, summary
        # The contract's files a build ships (sdk.py device push merges them with the device's).
        (directory / contract.SETTINGS).write_bytes(contract.merge_settings(None, numbers))
        (directory / contract.STATE).write_bytes(contract.seed(None, numbers))
    require(provenance(machines) == before, 'Sources changed during compilation')
    report = dict(schema=1, target=TARGET, status='experimental-unqualified', sources=before,
                  host=host_platform(), tools=host_pins('tools')[0], compiler=host_pins('compiler')[0],
                  cxx_flags=[*CXX_FLAGS, *defines], profiling=profiling,
                  benchmark_cases=benchmark.cases(linked, sweep, mix, loader_on, loadable_preload),
                  **({'benchmark_sweep': True} if sweep else {}), **({'benchmark_mix': True} if mix else {}),
                  **({'benchmark_placement': benchmark_placement(directory, linked, bodies, loadable_preload)}
                     if profiling else {}),
                  sizes=sizes, memory=usage, module_bytes=module_bytes(profile), audio_stack_bytes=stack,
                  reserved_bytes=profile['reserved_bytes'],
                  module_sha256=sha(module), elf_sha256=sha(read(directory / 'module.elf')), hooks=hooks,
                  objects=object_owners(linked, profile, runtime_members), patches=patch_profile['patches'],
                  linked=[m.id for m in linked],
                  services=sorted(active_services(profile, service_users(linked))), device_operations=False,
                  hardware_tested=False, cpu_timing_measured=False)
    if memory == EXPANDED:
        report['module_memory'] = EXPANDED  # reserved_bytes names its size; 'memory' is each owner's share
    if runtime_members:
        report['runtime'] = runtime_members
    if loader is not None:
        # Every machine the run-time loader can serve, its blob's code and copied tables, and why the others have none.
        report['l2_loader'] = loader
    if chosen_sources:
        # No image site says it (sdk.py settings show cannot read it): the report does.
        report['unit_sources'] = chosen_sources
    if placement is not None:
        report['code_placement'] = placement
    # Heap voices: the stock heap each heap synth of the collection reserves at boot, outside
    # the module, over the whole collection as the 1 MiB check counts them.
    heap = {m.id: voice_heap.arena_bytes(m) for m in machines if voice_heap.on_heap(m, memory)}
    if heap:
        report['heap_voices'] = heap
    if has_loader(linked):
        _ep, _pp, taken_engines, taken_pages = loadable.base_numbers(linked, rules=profile['identities'])
        built_rows, _space = loadable.records_space_bytes(sum(1 for m in linked if not loadable.loaded(m)))
        report['loadable'] = dict(folder=loadable.folder_of(loadable_root),
                                  **({'base': True} if collection_inputs(linked).get(LOADABLE_BASE) else {}),
                                  **({'link_address': address} if address is not None else {}),
                                  **({'preload': True} if loadable_preload else {}),
                                  abi=[loadable.ABI_MAJOR, loadable.ABI_MINOR],
                                  l2=l2_loader.SERVICE in linked_services,
                                  capabilities=loadable.offered_capabilities(linked_services),
                                  built_rows=built_rows,
                                  taken_engines=loadable.bitmask_words(taken_engines),
                                  taken_pages=loadable.bitmask_words(taken_pages),
                                  exports=dict(zip(loadable.EXPORT_NAMES, loader_exports)),
                                  order=list(bodies), machines={id: summary for id, (_data, summary) in bodies.items()})
    save_json(directory / 'compile-report.json', report)
    return bytes(module), report, patch_profile


def no_truncated_relocations(tools, obj, name):
    """Requires that object `obj` (unit `name`) has no truncated address relocation (R_BFIN_RIMM16), as objdump lists
    its relocations; an object of the same bytes checked before with the same objdump passed (object_cache.known)."""
    fact = ('no R_BFIN_RIMM16', object_cache.file_identity(tools['objdump']), sha(read(obj)))
    if object_cache.known(*fact):
        return
    require('R_BFIN_RIMM16' not in execute([tools['objdump'], '-r', obj]), 'Truncated address relocation in ' + name)
    object_cache.learn(*fact)


def benchmark_placement(directory, linked, bodies, preload):
    """How each benchmarked machine is placed (docs/profiling.md): built in, at its voice
    entries' addresses in the module; or loaded, by its slot (bytewise order of the ids) and the room
    its part takes. The device decides a loaded part's address: the GUI log's `load` line
    gives it (`at=`), the role the benchmark runs on."""
    _sections, symbols = elf32(read(Path(directory) / 'module.elf'))
    placement = {}
    for m in benchmark.benchmarked(linked, preload):
        if loadable.loaded(m):
            summary = bodies[m.id][1]
            placement[m.id] = dict(placement='loaded', slot=m.loadable - 1, used_bytes=summary['used_bytes'],
                                   image_bytes=summary['image_bytes'], align=summary['align'])
            continue
        found = dict(placement='built in')
        for entry in ('factory', 'render'):
            symbol = next((symbols[n] for n in (f'{m.prefix}_{entry}', f'_{m.prefix}_{entry}') if n in symbols), None)
            if symbol:
                found[entry] = dict(address=f"{symbol['value']:#010x}", bytes=symbol['size'])
        placement[m.id] = found
    return placement


def check_l2_services(services):
    """l2_wide only widens the on-chip loader's range: on without l2_loader it would edit stock's page tables for
    nothing (docs/cpu-capabilities.md#l2_wide), so such a build is refused before anything compiles."""
    require(l2_loader.SERVICE in services or l2_loader.WIDE_SERVICE not in services,
            'l2_wide needs l2_loader: an extension that declares l2_wide declares l2_loader too')
    require(l2_loader.DATA_SERVICE not in services or {l2_loader.SERVICE, l2_loader.WIDE_SERVICE} <= services,
            'l2_data needs l2_loader and l2_wide: an extension that declares l2_data declares both too')


def l2_wide_on(profile, machines):
    """A build of `machines`'s loader range (tooling/l2_loader.py arena): False without l2_wide, True with it (the
    whole wide page, as before l2_data), l2_loader.DATA with l2_data too (the wide page up to CODE_END)."""
    services = active_services(profile, service_users(machines))
    if l2_loader.WIDE_SERVICE not in services:
        return False
    return l2_loader.DATA if l2_loader.DATA_SERVICE in services else True


def write_l2_records(directory, tools, blobs, wide=False):
    """The l2_loader capability's records unit (tooling/l2_loader.py records_text) for `blobs`, assembled."""
    directory = Path(directory)
    source = directory / 'sdk' / (l2_loader.RECORDS + '.s')
    source.parent.mkdir(exist_ok=True)
    source.write_text(l2_loader.records_text(blobs, wide), encoding='utf-8', newline='\n')
    obj = directory / l2_loader.RECORDS_OBJECT
    execute([tools['as'], '-mcpu=bf707', '-o', obj, source])
    obj.write_bytes(normalize_object(read(obj)))


def l2_loader_view(directory, tools, profile, machines, runtime_members, name='module'):
    """The linked module (module.elf, module.map) as the l2_loader capability reads it: its program (every object
    and the assembly of its GCC units), its link view (tooling/l2_loader.py Link) and its disassembly."""
    directory = Path(directory)
    names = [name for name, _m, _step in plan(machines, profile)] + [runtime.object_name(m) for m in runtime_members]
    objects = l2_hot.read_objects(directory, names, ())
    # A GCC-compiled unit keeps its assembly beside its object (compile_cxx); hand-written ones are read whole.
    assembly_of = {name: (directory / name).with_suffix('.s') for name in names
                   if (directory / name).with_suffix('.s').is_file()}
    hooks = {p['symbol'] for p in profile['patches'] if p['kind'] == 'hook'} |         {s for p in profile['patches'] for s in p.get('symbols', {}).values()}
    program = l2_hot.Program(objects, assembly_of, (), hooks)
    sections, symbols = elf32(read(directory / (name + '.elf')))
    sections_at = l2_loader.input_sections((directory / (name + '.map')).read_text(encoding='utf-8'))
    view = l2_loader.Link(objects, sections_at, l2_loader.Image(sections), symbols)
    return program, view, l2_escape.Code(execute([tools['objdump'], '-d', directory / (name + '.elf')])), symbols


def l2_part(directory, tools, m, objects):
    """For a loaded machine (tooling/loadable.py link_body): its blob from its audio part's own link, as
    l2_loader_plans and l2_loader_records make one from the module's (one table capacity: the first range's). The part
    holds no number: the device gives the blob the slot's engine number. Returns l2(name, address) -> (blob or None,
    the report: the blob's sizes, or why it has none)."""
    directory = Path(directory)

    def l2(name, address):
        names = list(objects)
        program = l2_hot.Program(l2_hot.read_objects(directory, names, ()),
                                 {n: (directory / n).with_suffix('.s') for n in names
                                  if (directory / n).with_suffix('.s').is_file()}, (), set())
        found, left = l2_loader.plans(program, [m])
        if m.id not in found:
            return None, dict(reason=left[0]['reason'] if left else 'no plan')
        sections, symbols = elf32(read(directory / f'{name}.elf'))
        symbols = dict(symbols, **{found[m.id]['number']: dict(value=0)})
        # The part's map names each object by its path: the plan names them as the module's map does.
        prefix = directory.as_posix().rstrip('/') + '/'
        sections_at = {(o[len(prefix):] if o.startswith(prefix) else o, s): at for (o, s), at in
                       l2_loader.input_sections((directory / f'{name}.elf.map').read_text(encoding='utf-8')).items()}
        view = l2_loader.Link(program.objects, sections_at, l2_loader.Image(sections), symbols)
        code = l2_escape.Code(execute([tools['objdump'], '-d', directory / f'{name}.elf']))
        l2_loader.dispatch(found[m.id], view, code)
        proven = l2_loader.verdicts(found[m.id], view, code)
        blobs, left = l2_loader.finalize_all(found, left, proven, view, [m.id])
        if not blobs:
            return None, dict(reason=left[0]['reason'] if left else 'no blob')
        b = blobs[0]
        return b, dict(bytes=b['bytes'], code_bytes=b['code_bytes'], veneers=b['veneers'],
                       tables=len(b['tables']), tables_kept=len(b['tables_kept']))
    return l2


def l2_loader_plans(directory, tools, profile, machines, runtime_members, name='module'):
    """Every served machine's plan and its table verdicts, from the linked module: ({owner: plan}, [left],
    {site: verdict}). A browser kit carries those of its export's whole collection (tooling/browser_kit.py)."""
    def analysis():
        program, view, code, _symbols = l2_loader_view(directory, tools, profile, machines, runtime_members, name)
        found, left = l2_loader.plans(program, l2_loader.served(machines))
        for p in found.values():
            l2_loader.dispatch(p, view, code)      # every switch's targets before any proof follows a call into one
        proven = {}
        for p in found.values():
            proven.update(l2_loader.verdicts(p, view, code))
        return found, left, proven
    facts = loader_facts('plans', tools, profile, l2_loader.served(machines), runtime_members)
    return object_cache.remembered(facts, directory, loader_reads(directory, profile, machines, runtime_members, name),
                                   analysis)


def loader_reads(directory, profile, machines, runtime_members, name='module'):
    """The files of `directory` l2_loader_view reads for the link `name`: its objects, the assembly beside them and
    the linked module and map."""
    directory = Path(directory)
    names = [n for n, _m, _step in plan(machines, profile)] + [runtime.object_name(m) for m in runtime_members]
    assembly = [Path(n).with_suffix('.s').as_posix() for n in names if (directory / n).with_suffix('.s').is_file()]
    return [*names, *assembly, name + '.elf', name + '.map']


def loader_facts(kind, tools, profile, machines, runtime_members, **more):
    """What, beside the files loader_reads names and the tooling, decides an on-chip loader analysis of a link: the
    profile (its hooks), each machine as the analysis tells them apart, the runtime members and the disassembler."""
    return dict(analysis=kind, profile=profile, machines=[[m.id, m.kind, m.prefix] for m in machines],
                runtime=list(runtime_members), objdump=object_cache.file_identity(tools['objdump']), **more)


def l2_loader_records(directory, tools, profile, linked, runtime_members, found, left, proven):
    """The selection's blobs from the module linked last (l2_loader.finalize), and the records table's address."""
    program, view, _code, symbols = l2_loader_view(directory, tools, profile, linked, runtime_members)
    served = l2_loader.served(linked)
    blobs, left = l2_loader.finalize_all(found, left, proven, view, [m.id for m in served], l2_wide_on(profile, linked))
    looped = l2_loader.loop_calls(program, served)
    for b in blobs:
        if b['owner'] in looped:
            b['loop_calls_out'] = looped[b['owner']]      # the report only (veneers inside loops)
    return blobs, left, symbols[l2_loader.TABLE]['value']


def l2_loader_step(directory, tools, profile, definitions, machines, linked, runtime_members, script=None,
                   chosen_extensions=None):
    """The l2_loader capability's records, from the first link (its table empty): every served machine's plan and
    table verdicts (l2_loader_plans), then its blob for this link (l2_loader.finalize). Links again with them; the
    second link's code, constant data and initialised data before the records must sit where the first link put
    them, and the records finalized again from it must be the same. `script` and `chosen_extensions`: those of the link
    before (hot_code's placed script, place_audio_code), so the second link places code as the first did. Returns the
    record for the compile report."""
    directory = Path(directory)
    first, _ = elf32(read(directory / 'module.elf'))
    found, left, proven = l2_loader_plans(directory, tools, profile, linked, runtime_members)
    blobs, left_now, at = l2_loader_records(directory, tools, profile, linked, runtime_members, found, left, proven)
    wide = l2_wide_on(profile, linked)
    write_l2_records(directory, tools, blobs, wide)
    overflow = link(directory, tools, profile, definitions, machines, list(linked), runtime_members=runtime_members,
                    chosen_extensions=chosen_extensions, script=script)
    require(overflow is None, f"The on-chip loader's records ({l2_loader.records_bytes(blobs, wide)} bytes) do not fit, " +
            str(overflow))
    second, symbols = elf32(read(directory / 'module.elf'))
    for name in ('.text', '.rodata'):
        require(first[name]['address'] == second[name]['address'] and first[name]['size'] == second[name]['size'],
                'The l2_loader second link moved ' + name)
    require(symbols[l2_loader.TABLE]['value'] == at and
            second['.data']['address'] == first['.data']['address'] and
            at + l2_loader.records_bytes(blobs, wide) == second['.data']['address'] + second['.data']['size'],
            'The l2_loader records moved or are not the last initialised data')
    again, left_again, at_again = l2_loader_records(directory, tools, profile, linked, runtime_members, found, left,
                                                    proven)
    require(again == blobs and left_again == left_now and at_again == at,
            'The l2_loader records differ when finalized from the second link')
    data = second['.data']
    require(bytes(data['data'][at - data['address']:]) == l2_loader.records_data(blobs, at, wide),
            'The l2_loader records differ from records_data (the browser builder writes those bytes)')
    record = l2_loader.report(blobs, left_now, l2_loader.records_bytes(blobs, wide), at, wide)
    save_json(directory / 'l2-loader-plan.json', record)
    return record


def l2_loader_kit(package, directory, tools, compiler, profile, machines, version, wide=False, layout_dir=None,
                  graphics_dir=None):
    """What a browser kit carries for the l2_loader capability (tooling/browser_kit.py): its two units, compiled as
    a native build with it on and l2_wide off compiles them ({object name: bytes}), and every served machine's plan
    and table verdicts, from the package's own link and, for a machine the package does not link, from a link of
    that machine alone. `layout_dir`: where layout_objects built the units of the larger layout (its EXPANDED folder,
    each object with its assembly), or None: their verdicts come from links of that layout (l2_loader_layout).
    `graphics_dir`: where graphics_objects built the grayscale designs' own units (its GRAYSCALE folder, each object
    with its assembly), or None: their verdicts come from links with those units (l2_loader_graphics). With
    `wide` (a collection declaring l2_wide), also the units a native build with l2_wide on compiles in their place,
    under the same names ({object name: bytes}, l2_loader.o alone: L2_WIDE_DEFINE); {} otherwise. Returns (objects,
    {'plans', 'left', 'verdicts'}, wide objects)."""
    directory, package = Path(directory), Path(package)
    shutil.copytree(package / 'analysis', directory, dirs_exist_ok=True)
    gcc = compiler_paths(compiler)
    services = (active_services(profile, service_users(machines)) - {l2_loader.WIDE_SERVICE}) | {l2_loader.SERVICE}
    source = sdk_unit_source(machines, sdk_unit_defines(profile, machines),
                             shared_headers(machines), services, version,
                             unit_sources(machines, profile))
    objects = {}
    for unit in ('l2_loader', 'l2_loader_hooks'):
        obj = directory / 'sdk' / (unit + '.o')
        build_sdk_unit(gcc, tools, source(obj.parent, unit), obj)
        obj.write_bytes(normalize_object(read(obj)))
        objects['sdk/' + unit + '.o'] = read(obj)
    report = document(package / 'analysis/compile-report.json')
    runtime_members = report.get('runtime', [])
    linked = [m for m in machines if m.id in report['linked']]
    plans, left, verdicts = l2_loader_plans(directory, tools, profile, linked, runtime_members)
    left = {x['owner']: x['reason'] for x in left}
    definitions = configuration(package_collection(package), loader_base=package_loadable_base(package))[2]
    from .catalog import OFFICIAL
    core = [m for m in machines if m.id in OFFICIAL and m.id in report['linked']]
    alone = functools.partial(l2_loader_alone, tools, profile, definitions, machines, core, runtime_members)
    # Each machine the package does not link, in its own link: side by side (in_folders), merged in collection order.
    unlinked = [m for m in machines if m.id not in report['linked'] and m.kind in l2_loader.SERVED_KINDS]
    for m, (found, why, proven) in zip(unlinked, in_folders(directory, unlinked, alone)):
        plans.update({k: v for k, v in found.items() if k == m.id})
        verdicts.update(proven)
        left.update({x['owner']: x['reason'] for x in why if x['owner'] == m.id})
    if layout_dir is not None:
        verdicts.update(l2_loader_layout(directory, Path(layout_dir), tools, profile, definitions, machines,
                                         [m for m in machines if m.id in report['linked']], core, runtime_members,
                                         plans))
    if graphics_dir is not None:
        verdicts.update(l2_loader_graphics(directory, Path(graphics_dir), tools, profile, definitions, machines,
                                           [m for m in machines if m.id in report['linked']], core, runtime_members,
                                           plans))
    wide_objects = {}
    if wide:
        # After every link above, which read the scratch folder's units: the wide unit is built where they were.
        source = sdk_unit_source(machines, sdk_unit_defines(profile, machines), shared_headers(machines),
                                 services | {l2_loader.WIDE_SERVICE}, version, unit_sources(machines, profile))
        obj = directory / 'sdk' / 'l2_loader.o'
        build_sdk_unit(gcc, tools, source(obj.parent, 'l2_loader'), obj)
        obj.write_bytes(normalize_object(read(obj)))
        wide_objects['sdk/l2_loader.o'] = read(obj)
        require(wide_objects['sdk/l2_loader.o'] != objects['sdk/l2_loader.o'], 'l2_wide does not change the loader unit')
    return objects, dict(plans=plans, left=left, verdicts=verdicts), wide_objects


def l2_loader_alone(tools, profile, definitions, machines, core, runtime_members, folder, _index, m):
    """l2_loader_kit's link of machine `m`, which the package does not link, in `folder` (an in_folders job): beside
    the official machines when it fits there, otherwise on its own, as the package checked it fits (linked_machines);
    its l2_loader_plans."""
    chosen = core + [m]
    if link(folder, tools, profile, definitions, machines, chosen, 'l2alone', runtime_members, ()) is not None:
        chosen = [m]
        overflow = link(folder, tools, profile, definitions, machines, chosen, 'l2alone', runtime_members, ())
        require(overflow is None, f'{m.id} exceeds the shared module memory on its own, ' + str(overflow))
    return l2_loader_plans(folder, tools, profile, subset(machines, chosen, ()), runtime_members, 'l2alone')


def l2_loader_graphics(directory, graphics_dir, tools, profile, definitions, machines, linked, core, runtime_members,
                       plans):
    """The table verdicts of the grayscale designs' own units (graphics_objects, built in `graphics_dir` with their
    assembly), which the builder links in place of the native units of the same names for a machine set to grayscale
    (builder/core.mjs graphicsKit). As l2_loader_layout does for the larger layout's: a verdict's key names the
    object's bytes, so the original units' verdicts never stand for these; these come from links with these units, of
    the package's machines and of each other such machine beside the official machines. Each machine's plan there must
    be its plan in `plans`: a design's headers may not change the code the loader moves. Returns {site key: verdict}
    for those units' sites alone."""
    return l2_loader_replaced(directory, graphics_dir, tools, profile, definitions, machines, linked, core,
                              runtime_members, plans, GRAYSCALE, 'its grayscale design changes the code it moves; keep '
                              "the design's headers to display code")


def l2_loader_layout(directory, layout_dir, tools, profile, definitions, machines, linked, core, runtime_members, plans):
    """The table verdicts of the larger layout's units (layout_objects, built in `layout_dir` with their assembly),
    which the builder links in place of the standard units of the same names (builder/core.mjs memoryKit). A verdict's
    key names the object's bytes (l2_loader._site_key), so the standard units' verdicts never stand for these: these
    come from links of that layout, as sdk.py build --memory expanded links it, of the package's machines and of each
    other heap synth beside the official machines. Each such machine's plan there must be its plan in `plans` (the
    one the kit carries for both layouts). Returns {site key: verdict} for those units' sites alone."""
    return l2_loader_replaced(directory, layout_dir, tools, memory_profile(profile, EXPANDED), definitions, machines,
                              linked, core, runtime_members, plans, EXPANDED, 'its on-chip L2 plan differs between '
                              'the two memory layouts')


def l2_loader_group(tools, larger, definitions, machines, runtime_members, plans, owners, units, label, differs,
                    folder, n, chosen):
    """l2_loader_replaced's link of group `chosen` in `folder` (an in_folders job): the verdicts of the replaced
    units' sites, every owner's plan required to be its plan in `plans`."""
    name = f'l2{label}{n}'
    overflow = link(folder, tools, larger, definitions, machines, chosen, name, runtime_members, ())
    require(overflow is None, f'The {label} units do not fit their machines, ' + str(overflow))
    linked = subset(machines, chosen, ())

    def analysis():
        program, view, code, _symbols = l2_loader_view(folder, tools, larger, linked, runtime_members, name)
        found, _left = l2_loader.plans(program, linked)
        for p in found.values():
            l2_loader.dispatch(p, view, code)      # every switch's targets first, as l2_loader_plans
        mine = {view.identity(n) for n in units}
        verdicts = {}
        for owner in owners & set(found):
            verdicts.update({k: v for k, v in l2_loader.verdicts(found[owner], view, code).items()
                             if k.split('|')[0] in mine})
        return {owner: found[owner] for owner in owners & set(found)}, verdicts
    found, verdicts = object_cache.remembered(
        loader_facts('group', tools, larger, linked, runtime_members, owners=sorted(owners), units=list(units)),
        folder, loader_reads(folder, larger, linked, runtime_members, name), analysis)
    for owner in sorted(found):
        require(found[owner] == plans.get(owner), f'{owner}: {differs}')
    return verdicts


def l2_loader_replaced(directory, units_dir, tools, larger, definitions, machines, linked, core, runtime_members, plans,
                       label, differs):
    """l2_loader_layout and l2_loader_graphics: links, under `larger` (a profile), with the units in `units_dir` in
    place of the same names, every plan required to be the one in `plans` (else `differs`), and the verdicts of those
    units' sites."""
    units = sorted(p.relative_to(units_dir).as_posix() for p in units_dir.rglob('*.o'))
    if not units:
        return {}
    owners = {name.split('/')[0] for name in units}
    expanded = directory.parent / (directory.name + '-' + label)
    shutil.copytree(directory, expanded, dirs_exist_ok=True)
    for name in units:
        for path in (Path(name), Path(name).with_suffix('.s')):
            shutil.copyfile(units_dir / path, child(expanded, path.as_posix()))
    groups = [linked] if any(m.id in owners for m in linked) else []
    groups += [core + [m] for m in machines if m.id in owners and m not in linked]
    group = functools.partial(l2_loader_group, tools, larger, definitions, machines, runtime_members, plans, owners,
                              units, label, differs)

    # One link per group, side by side (in_folders), merged in group order; the copy goes once they are done.
    verdicts = {}
    try:
        for found in in_folders(expanded, groups, group):
            verdicts.update(found)
    finally:
        shutil.rmtree(expanded, ignore_errors=True)
    return verdicts


# The SDK units a build offering hot_code compiles one section per function (sdk_unit_source): the
# audio snapshot transport, which every block's audio of a machine with audioTransport calls.
SPLIT_UNITS = {'telemetry_protocol': TEMPLATES + 'telemetry/protocol.cpp', 'telemetry_native': TEMPLATES + 'telemetry_native.cpp'}


def sdk_unit_source(machines, defines, headers, services, version, chosen_sources=None, *, input_features=None,
                    mix=False):
    """How a build makes each of its SDK units: (folder, step) -> ('cxx', source, include
    paths, defines) or ('as', source), writing a generated source into `folder`. `defines` are
    its SDK units' (sdk_unit_defines), `headers` the header-tied units its machines include
    (SHARED_HEADERS), `services` those it links and `chosen_sources` a unit capability's sources
    (unit_sources); with `mix`, the diagnostic runner has the mixed workload (benchmark.mix_unit)."""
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
        def cxx(path):
            return 'cxx', str(path), includes(), defines
        if split and step in SPLIT_UNITS:
            return 'cxx', str(SPLIT_UNITS[step]), includes(), (*defines, '-ffunction-sections')
        def extension_cxx(path, extra=()):
            return 'cxx', str(path), includes() + list(extra), extension_defines
        if not overlay and step == 'aux_tracks':
            return 'cxx', TEMPLATES + 'aux_tracks.cpp', includes(), tuple(defines) + ('-DOPXY_STOCK_AUX_MENU',)
        if not overlay and step == 'aux_hooks':
            return 'as', TEMPLATES + 'aux_hooks.s', ('--defsym', 'OPXY_STOCK_AUX_MENU=1')
        if step == 'telemetry_protocol':
            return cxx(TEMPLATES + 'telemetry/protocol.cpp')
        data = (L2_DATA_DEFINE,) if l2_loader.DATA_SERVICE in services else ()
        if step == 'benchmark' and mix:
            return 'cxx', str(benchmark.mix_unit(folder, l2_loader.SERVICE in services)), includes(), (*defines, *data)
        if step == 'benchmark' and data:
            return 'cxx', TEMPLATES + 'benchmark.cpp', includes(), (*defines, *data)
        if step == 'synth_controls' and 'control_interaction' in headers:
            return cxx(control_interaction_unit(folder))
        if step.startswith('extension:'):
            chosen = step.removeprefix('extension:')
            extension = next(e for e in extensions_of(machines) if e.id == chosen)
            return ('cxx', str(extensions.generate_extension(folder, extension)), includes() + [str(extension.root)],
                    () if input_features else ('-DOPXY_PLAIN_EXTENSIONS',))
        if step == 'master_filter_collection':
            return cxx(extensions.generate_master_collection(folder, extensions_of(machines)))
        if step == 'extension_runtime':
            return extension_cxx('sdk/platform/extension_runtime.cpp')
        if step == 'extension_stock':
            return extension_cxx(TEMPLATES + 'extension_stock.cpp')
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
                                        checkpoint='checkpoint' in services, loadable='loadable' in services))
        if step == 'output_slack' and LATE_BLOCKS in services:
            return 'cxx', TEMPLATES + 'output_slack.cpp', includes(), (*defines, LATE_BLOCKS_DEFINE)
        if step == 'player_project' and project_state_sizes(machines):
            return 'cxx', TEMPLATES + 'player_project.cpp', includes(), (*defines, *project_state_sizes(machines))
        if step == 'l2_loader' and data:
            return 'cxx', str(l2_data_unit(folder, machines)), includes(), (
                *defines, L2_WIDE_DEFINE, *((L2_PLACEMENT_DEFINE,) if mix else ()), *data)
        if step == 'l2_loader' and (l2_loader.WIDE_SERVICE in services or mix):
            return 'cxx', TEMPLATES + 'l2_loader.cpp', includes(), (
                *defines, *((L2_WIDE_DEFINE,) if l2_loader.WIDE_SERVICE in services else ()),
                *((L2_PLACEMENT_DEFINE,) if mix else ()))
        if step == 'loadable':
            return cxx(loadable.generate(folder))
        if (ROOT / TEMPLATES / (step + '.cpp')).is_file():
            return cxx(TEMPLATES + step + '.cpp')
        return 'as', TEMPLATES + step + '.s'
    return source


def build_sdk_unit(gcc, tools, how, obj, assembler_flags=()):
    """Compile or assemble one SDK unit into `obj` as sdk_unit_source says (`assembler_flags`: an assembly
    unit's, HOT_CODE_ASM in a collection offering hot_code)."""
    if how[0] == 'as':
        return execute([tools['as'], '-mcpu=bf707', *assembler_flags, '-I', ROOT, *(how[2] if len(how) > 2 else ()),
                        '-o', obj, ROOT / how[1]])
    return compile_cxx(gcc['cxx'], tools['as'], how[1], obj, how[2], how[3])


def control_interaction_unit(folder):
    """synth_controls.cpp with the last control touched captured (opxy/control_interaction.hpp),
    for a build where a machine reads it; other builds compile synth_controls.cpp as it is."""
    path = Path(folder) / 'synth_controls_interaction.cpp'
    path.write_text('// Generated: synth controls that record the last control touched.\n'
                    '#define OPXY_CONTROL_INTERACTION 1\n#include "synth_controls.cpp"\n', encoding='utf-8', newline='\n')
    return path


def normalize_object(data):
    """Disable GNU string pooling and COMDAT groups for reproducible, simple section placement.

    An inline function the compiler keeps out of line, or a static inside one, comes
    in a COMDAT group with a weak symbol. Each object is one translation unit, so its
    sections become plain ones and its weak definitions global: a definition repeated
    across objects then fails both linkers alike instead of being merged by one.
    Both linkers receive these exact bytes. No instructions or relocations change.
    """
    sections = elf_sections(data)
    require(struct.unpack_from('<H', data, 16)[0] == 1, 'Expected Blackfin ET_REL')
    out = bytearray(data)
    for at, (_name, kind, flags, _addr, offset, size, *_rest) in sections:
        if kind == 17:  # SHT_GROUP: deactivate the header without moving section indices
            # PROGBITS leaves multiple orphan .group sections in GNU's final ELF.
            # SHT_NULL makes the linker ignore the obsolete group records entirely.
            struct.pack_into('<II', out, at + 4, 0, 0)
            continue
        struct.pack_into('<I', out, at + 8, flags & ~(0x30 if flags & 2 else 0) & ~0x200)
        if kind == 2:  # the symbol table: defined weak symbols become global
            for symbol in range(offset, offset + size, 16):
                if out[symbol + 12] >> 4 == 2 and struct.unpack_from('<H', out, symbol + 14)[0]:
                    out[symbol + 12] = 0x10 | out[symbol + 12] & 15
    return bytes(out)


def global_definitions(data):
    """The names one object defines for the link, as both linkers read them (builder/core.mjs
    linkKit): defined, global or weak, named, and not a file symbol."""
    headers = [h for _at, h in elf_sections(data)]
    names = set()
    for _name, kind, _flags, _addr, offset, size, link, *_rest in headers:
        if kind != 2:
            continue
        require(link < len(headers) and offset + size <= len(data), 'Invalid object symbol table')
        strings = headers[link]
        text = data[strings[4]:strings[4] + strings[5]]
        for at in range(offset, offset + size, 16):
            name, _value, _size, info, _other, section = struct.unpack_from('<IIIBBH', data, at)
            if name and section and info >> 4 in (1, 2) and info & 15 != 4:
                end = text.find(b'\0', name)
                names.add(text[name:end if end >= 0 else len(text)].decode('ascii'))
    return names


def readable_symbol(name):
    """A C++ symbol by its qualified name (opxy::draw::rotation for __ZN4opxy4draw8rotationEl);
    any other as it is."""
    mangled = name[1:] if name.startswith('__Z') else name
    match = re.match(r'_Z(N?)', mangled)
    parts, at = [], match.end() if match else 0
    while match and (length := re.match(r'\d+', mangled[at:])):
        at += length.end()
        parts.append(mangled[at:at + int(length.group())])
        at += int(length.group())
        if not match.group(1):
            break
    return '::'.join(parts) or name


def one_definition(objects, names):
    """Fails when two machines define the same global symbol: no firmware can hold both,
    and a collection that links only some of them (linked_machines) would not notice.
    objects: (owner, object bytes) pairs, the owner a machine ID or None for the SDK's;
    names: machine ID -> its name."""
    owners = {}
    for owner, data in objects:
        if owner is not None:
            for symbol in global_definitions(data):
                if owner not in owners.setdefault(symbol, []):
                    owners[symbol].append(owner)
    pairs = {}
    for symbol, machines in owners.items():
        for i, first in enumerate(machines):
            for second in machines[i + 1:]:
                pairs.setdefault((first, second), set()).add(readable_symbol(symbol))
    require(not pairs, '\n'.join(f"{names[a]} and {names[b]} can't be in one OS: both define {', '.join(sorted(symbols))}"
                                 for (a, b), symbols in sorted(pairs.items())))


def check_native_object(listing, unit, name):
    """A machine's assembled native unit (objdump -h -t): code and constants, writable
    data only up to its manifest's stateBytes, and one global, its routine in .text."""
    sections = re.findall(r'^\s*\d+\s+(\S+)\s+([0-9a-f]{8})\s+[0-9a-f]{8}\s+[0-9a-f]{8}\s+[0-9a-f]{8}\s+\S+\s*\n\s*([^\n]*)',
                          listing, re.M)
    placed = {section: int(size, 16) for section, size, flags in sections if 'ALLOC' in flags and int(size, 16)}
    allowed = {'.text', '.rodata'} | ({'.data', '.bss'} if unit.state_bytes else set())
    require(set(placed) <= allowed, f'{name}: unexpected sections ' + ', '.join(sorted(set(placed) - allowed)))
    state = placed.get('.data', 0) + placed.get('.bss', 0)
    require(state <= unit.state_bytes, f'{name}: {state} bytes of .data and .bss, more than its stateBytes {unit.state_bytes}')
    exported = [line.split() for line in listing.splitlines()
                if re.match(r'[0-9a-f]{8} (?:[gu!]| w)', line) and '*UND*' not in line]
    require([(fields[-1], fields[-3], 'F' in fields[1:-3]) for fields in exported] == [('_' + unit.symbol, '.text', True)],
            f'{name}: exports one function in .text, _{unit.symbol}')


def native_entries(machines, symbols):
    """Each linked native routine's address -> (its name, its manifest's stackBytes)."""
    return {symbols['_' + unit.symbol]['value']: (f'{m.id}/native/{unit.name}', unit.stack_bytes)
            for m in machines for unit in m.native if '_' + unit.symbol in symbols}


def stack_usage(directory):
    worst = {}
    for path in Path(directory).rglob('*.su'):
        for line in path.read_text(encoding='utf-8').splitlines():
            location, size, kind = line.rsplit('\t', 2)
            name = location.split(':', 3)[-1]
            require(kind == 'static', 'Dynamic stack allocation in ' + name)
            worst[name] = int(size)
    return worst


_FUNCTION = re.compile(r'^([0-9a-f]{8}) <([^>]+)>:$')
_INSTRUCTION = re.compile(r'^\s*([0-9a-f]+):\s+(?:[0-9a-f]{2} )+\s*(.*)$')
_DIRECT = re.compile(r'(?:CALL|JUMP)(?:\.[LSXA])?\s+0x([0-9a-f]+)')


def _frame_delta(text):
    """Bytes an instruction pushes (+) or pops (-) on SP; 0 otherwise."""
    def registers(spec):
        return sum((7 if kind == 'R' else 5) - int(low) + 1 for kind, low in re.findall(r'([RP])(?:7|5):(\d)', spec))
    if m := re.match(r'\[--SP\] = \((.*)\);', text):
        return 4 * registers(m.group(1))
    if text.startswith('[--SP] ='):
        return 4
    if m := re.match(r'\((.*)\) = \[SP\+\+\];', text):
        return -4 * registers(m.group(1))
    if re.match(r'\w+ = \[SP\+\+\];', text):
        return -4
    if m := re.match(r'LINK 0x([0-9a-f]+);', text):
        return int(m.group(1), 16) + 8
    if m := re.match(r'SP \+= (-?)0x([0-9a-f]+);', text):
        return int(m.group(2), 16) * (1 if m.group(1) else -1)
    return 0


def audio_stack_bounds(disassembly, module, base, symbols, machines, native=None, rom=None):
    """Worst-case stack bytes of each machine's audio entry; recursion fails the build.

    Frames are the deepest SP excursion along each function (LINK counts its
    saved RETS/FP). Edges are direct calls and tail jumps; an indirect call may
    reach any function whose address is stored in module data (except the SDK
    method tables, which only stock calls). Indirect calls are expanded one
    level: the bound covers a dispatch through a table, not a chain of them.

    A machine's native routine (`native`: address -> (name, declared stackBytes))
    counts the stack its manifest declares, which must cover the frame measured
    here (its lint admits only the SP forms measured). Its indirect jumps stay
    within the routine (a computed branch, such as into a loop), and it makes no
    indirect calls; its direct calls are followed as any function's.

    A ROM float entry (`rom`: address -> stack bytes) jumps into the boot ROM: it counts its
    routine's measured stack (the profile's boot_rom record) and reaches nothing in the module.
    """
    native, rom = native or {}, rom or {}
    starts, body, current = [], {}, None
    for line in disassembly.splitlines():
        if m := _FUNCTION.match(line):
            current = int(m.group(1), 16)
            starts.append(current)
            body[current] = []
        elif current is not None and (m := _INSTRUCTION.match(line)):
            body[current].append(m.group(2).split('/*')[0].strip())
    starts.sort()
    owner = lambda address: max((s for s in starts if s <= address), default=None)
    tables = [(v['value'], v['value'] + v['size']) for name, v in symbols.items() if name.endswith('vtable')]
    word = lambda at: int.from_bytes(module[at - base:at - base + 4], 'little')
    taken = {w for at in range(base, base + len(module) - 3, 4)
             if not any(lo <= at < hi for lo, hi in tables) and (w := word(at)) in body}
    memo, active = {}, set()

    def depth(function, indirect=True):
        key = (function, indirect)
        if key in memo:
            return memo[key]
        if function in rom:
            return rom[function]
        require(key not in active, 'Recursive call path from an audio callback at %#x' % function)
        active.add(key)
        frame = deepest = 0
        callees = set()
        for text in body[function]:
            frame += _frame_delta(text)
            deepest = max(deepest, frame)
            if function in native and re.search(r'(?:CALL|JUMP) \(P\d\)', text):
                require(text.startswith('JUMP'), native[function][0] + ': an indirect CALL in a native routine')
            elif re.search(r'(?:CALL|JUMP) \(P\d\)', text):
                if indirect:
                    callees |= {(target, False) for target in taken}
            elif (m := _DIRECT.search(text)) and (target := owner(int(m.group(1), 16))) is not None:
                if target != function or text.startswith('CALL'):
                    callees.add((target, indirect))
        if function in native:
            label, declared = native[function]
            require(deepest <= declared, f'{label}: takes {deepest} bytes of stack, more than its stackBytes {declared}')
            deepest = declared
        result = deepest + max((depth(*callee) for callee in callees), default=0)
        active.discard(key)
        memo[key] = result
        return result

    bounds = {}
    # The shared track call handler, in a build with a track stage: its frame, and its
    # depth to the stage runtime without the stage it calls through a pointer.
    handler = symbols['sdk_track_call']['value'] if 'sdk_track_call' in symbols else None
    require(handler is None or handler in body, 'The track call handler is not a function start')
    handler_frame = 0
    if handler is not None:
        frame = 0
        for text in body[handler]:
            frame += _frame_delta(text)
            handler_frame = max(handler_frame, frame)
    for m in machines:
        entries = audio_entries(m, symbols, word)
        require(all(entry in body for entry in entries), 'Audio entry of ' + m.id + ' is not a function start')
        bounds[m.id] = max(depth(entry) for entry in entries)
        if handler is not None and m.kind in ('synth', 'drum', 'sample'):
            # Stock's voice loop runs inside the shared track call handler's frame (an
            # instrument track's sample engine too; counted for every sample machine).
            bounds[m.id] += handler_frame
        if track_stage.track_stage(m) is not None:
            # Its stage and ready check, from that handler through the runtime (track_call.s,
            # track_stage.cpp).
            stage = [symbols[name]['value'] for name in (*track_stage.stage_symbols(m), m.prefix + '_record_ready')]
            require(handler is not None and all(entry in body for entry in stage),
                    'Track stage entry of ' + m.id + ' is not a function start')
            bounds[m.id] = max(bounds[m.id], depth(handler, False) + max(depth(entry) for entry in stage))
    for name, label in (('sdk_master_process', 'master_filter'),
                        ('sdk_input_monitor_audio_hook', 'input_monitor'),
                        ('sdk_live_input_exit', 'live_input_exit')):
        if name in symbols:
            entry = symbols[name]['value']
            require(entry in body, 'SDK audio entry is not a function start: ' + name)
            bounds['sdk:' + label] = depth(entry)
    if 'sdk_drum_send_voice_hook' in symbols:
        # Entered from stock's mixer: the voice loop after a voice has rendered
        # (8d51c7b2), after the track gain's in-place loop (8d510ea8), and after
        # the send loops (8d511116), which asks the send effects' dry queries.
        # The voice hook runs inside the voice loop, so under the shared handler's frame.
        entries = [(symbols[name]['value'], handler_frame if name == 'sdk_drum_send_voice_hook' else 0)
                   for name in ('sdk_drum_send_voice_hook', 'sdk_drum_send_gain_hook', 'sdk_drum_send_own')
                   if name in symbols]
        require(all(entry in body for entry, _frame in entries), 'Per-key send entry is not a function start')
        bounds['sdk:drum_sends'] = max(depth(entry) + frame for entry, frame in entries)
    return bounds


def check_module(directory, tools, profile, machines, profiling=True, runtime_members=()):
    require(type(profiling) is bool, 'Profiling must be a boolean')
    elf = directory / 'module.elf'
    sections, symbols = elf32(read(elf))
    allocated = {name: s for name, s in sections.items() if s['flags'] & 2 and s['size']}
    require(set(allocated) <= ALLOWED_SECTIONS and {'.text', '.rodata', '.bss'} <= set(allocated),
            'Unexpected allocated sections: ' + ', '.join(sorted(allocated)))
    require(not any(name.startswith(('.init_array', '.fini_array', '.ctors', '.dtors')) and s['size']
                    for name, s in sections.items()), 'Static constructors are not supported')
    intervals = sorted((s['address'], s['address'] + s['size']) for s in allocated.values())
    require(all(a[1] <= b[0] for a, b in zip(intervals, intervals[1:])), 'Overlapping sections')
    low = profile['module_base']
    end = symbols['__extensions_initialized_end']['value']
    require(intervals[0][0] == low and low < end <= allocated['.bss']['address'] and
            intervals[-1][1] <= low + profile['reserved_bytes'] and allocated['.bss']['type'] == 8,
            'Module or BSS outside single shared reservation')
    module = bytearray(end - low)
    for name in ('.text', '.rodata', '.data'):
        if name in allocated:
            s = allocated[name]
            at = s['address'] - low
            require(0 <= at and at + s['size'] <= len(module), 'Section outside module')
            module[at:at + s['size']] = s['data']
    execute([tools['objcopy'], '-O', 'binary', elf, directory / 'module.bin'])
    require(read(directory / 'module.bin') == module, 'Independent ELF extraction disagrees')
    disassembly = execute([tools['objdump'], '-h', '-dr', elf])
    # The startup label thunk uses Blackfin+ absolute CALL/JUMP forms objdump
    # cannot decode; its exact bytes are checked against the stock targets.
    label = symbols[startup_label.SYMBOL]
    undecoded = [int(line.split(':')[0], 16) for line in disassembly.splitlines()
                 if 'ILLEGAL' in line and re.match(r'\s*[0-9a-f]+:', line)]
    require(all(label['value'] <= at < label['value'] + label['size'] for at in undecoded) and
            'R_BFIN_' not in disassembly, 'Invalid or unresolved instructions')
    require(startup_label.thunk_ok(read(directory / 'module.bin'), label['value'] - profile['module_base'],
                                   label['size'], symbols['kit_startup_label_text']['value']),
            'Unexpected startup label thunk')
    (directory / 'disassembly.txt').write_text(disassembly, encoding='utf-8')
    # Every ROM float entry is in the module exactly when a machine declares romFloat, so each
    # call of one counts its routine's stack.
    rom = rom_float.stack_bytes(profile)
    require(all((entry in symbols) == bool(rom_float.users(machines)) for entry in rom),
            'Expected the ROM float entries exactly when a machine declares romFloat')
    stack = audio_stack_bounds(disassembly, module, low, symbols, [m for m in machines if not loadable.loaded(m)],
                               native_entries(machines, symbols),
                               {symbols[e]['value']: n for e, n in rom.items() if e in symbols})
    sizes = dict(initialized_bytes=len(module), bss_bytes=allocated['.bss']['size'],
                 allocated_span_bytes=intervals[-1][1] - low)
    limit = module_bytes(profile)
    require(all(sizes.values()), 'Empty module section')
    require(symbols['__extensions_reserved_end']['value'] - low == limit, 'Linker module region differs from the profile')
    usage = memory_by_owner(directory, machines, profile, runtime_members)
    # One pool for code, data and state of every machine; name each share when it overflows.
    if sizes['allocated_span_bytes'] > limit:
        raise ValueError('Machines exceed the shared module memory, ' +
                         memory_summary(usage, sizes['allocated_span_bytes'], limit))
    if l2_loader.SERVICE in active_services(profile, service_users(machines)):
        # The l2_loader capability moved stock's debug-log ring to the top of the reservation (RING_HOME).
        require(intervals[-1][1] <= l2_loader.ring_limit(),
                "Machines exceed the module memory left beside the on-chip loader's moved log ring (64 KiB), " +
                memory_summary(usage, intervals[-1][1] - low, l2_loader.ring_limit() - low))
    placed = [symbols['__stock_%s' % t.name.replace(' ', '_')]['value'] for t in stock_tables.TABLES]
    require(placed == [t.address for t in stock_tables.TABLES] and
            max(t.end for t in stock_tables.TABLES) <= low + profile['reserved_bytes'],
            'Relocated tables outside the reserved tail or overlapping the module')
    patch_profile = copy.deepcopy(profile)
    hooks = {}
    text = allocated['.text']
    services = active_services(profile, service_users(machines))
    chosen = extensions.setting_edits(profile, build_settings(machines))
    for patch in patch_profile['patches']:
        fixed = fixed_after(patch, services, profiling, chosen)
        if fixed is not None:
            patch['after'] = fixed
        elif patch['kind'] == 'startup':
            patch['after'] = startup_label.jump(symbols[patch['symbol']]['value']).hex()
        elif patch['kind'] == 'hook':
            name = hook_symbol(patch, services)
            symbol = symbols[name]
            require(symbol['type'] == 2 and symbol['size'] > 0 and text['address'] <= symbol['value'] and
                    symbol['value'] + symbol['size'] <= text['address'] + text['size'],
                    'Hook must resolve to a bounded module function')
            patch['after'] = hook_instruction(patch, symbol['value']).hex()
            require(hook_target(patch, bytes.fromhex(patch['after'])) == (symbol['value'], patch['call']),
                    'Branch encoding mismatch')
            hooks[name] = symbol['value']
    check_patch_boundaries(patch_profile, len(profile['patches']))
    return module, sizes, patch_profile, hooks, stack, usage


def player_page_ids(prefix):
    """A player page's artwork IDs: input dots, the chord line, output keys and activity dots."""
    return ([f'{prefix}_dot_{i}' for i in range(24)] + [f'{prefix}_text'] +
            [f'{prefix}_key_{i}' for i in range(128)] + [f'{prefix}_played_{i}' for i in range(128)])


def player_header_ids(identity):
    """The two-row header the SDK adds to a paged player's page: eight bar nodes, then sixteen texts."""
    return [f'{identity}_node_{i}' for i in range(8)] + [f'{identity}_text_{i}' for i in range(16)]


def display_ids(prefix, display):
    """Artwork IDs of a display: its nodes (the first are the mutable paths), its
    text slots, then its palette entries."""
    return ([f'{prefix}_node_{i}' for i in range(display['nodes'])] +
            [f'{prefix}_text_{i}' for i in range(display['texts'])] +
            [f'{prefix}_palette_{i}' for i in range(display['palette'])])


def header_ids(prefix):
    """Optional authored header leaves, values then titles, for standalone hosts."""
    return [f'{prefix}_header_{kind}_{i}' for kind in ('value', 'title') for i in range(4)]


def panel_root(fragment, source):
    """An artwork fragment: one well-formed root element, such as <g id="<prefix>_panel">."""
    validate_xml(fragment)
    try:
        return ET.fromstring(fragment)
    except ET.ParseError as error:
        raise ValueError(f'{source} must be one SVG element, such as <g id="..._panel">...</g> ({error})') from None


def glyph_commands(node):
    """A glyph outline: absolute M, L, C and Z only, at most 16 commands, no transform."""
    require(node is not None and node.tag == 'path' and not node.get('transform'),
            'A glyph outline is an untransformed path')
    data = node.get('d', '')
    token = r'[MLCZ]|[-+]?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)'
    require(re.fullmatch(r'[\s,]*', re.sub(token, '', data)) is not None,
            'A glyph outline uses absolute M, L, C and Z only')
    tokens, result, i, closed = re.findall(token, data), [], 0, True
    while i < len(tokens):
        verb = tokens[i]
        i += 1
        require(verb in 'MLCZ' and (not closed or verb == 'M'), 'A glyph contour starts with M')
        n = {'M': 2, 'L': 2, 'C': 6, 'Z': 0}[verb]
        values = tokens[i:i + n]
        i += n
        require(len(values) == n and all(re.fullmatch(NUMBER, v) for v in values), 'A glyph command lacks coordinates')
        require(all(abs(float(v)) <= 8192 for v in values), 'Glyph coordinates are within 8192 pixels')
        result.append((verb, values))
        closed = verb == 'Z'
        require(len(result) <= 16, 'A glyph outline has at most 16 commands')
    require(result, 'A glyph outline is empty')
    return result


def glyph_ids(prefix, display):
    """Each glyph definition's two outlines: <prefix>_glyph_<definition>_<0|1>."""
    return [f'{prefix}_glyph_{d}_{p}' for d in range(display.get('glyphDefinitions', 0)) for p in range(2)]


def check_glyphs(by_id, prefix, display):
    """Glyph outlines, and each instance's two stroke-only nodes reserving 16 distinct points."""
    if not display.get('glyphs'):
        return
    for index, name in enumerate(glyph_ids(prefix, display)):
        commands = glyph_commands(by_id.get(name))
        # The stock parser merges repeated points: the first outline needs two distinct ones.
        points = {(int(float(values[-2]) * 1024), int(float(values[-1]) * 1024)) for _, values in commands if values}
        require(index % 2 or (len(commands) >= 2 and len(points) >= 2), "A glyph's first outline draws something: " + name)
    for index in range(display['glyphStart'], display['glyphStart'] + 2 * display['glyphs']):
        name = f'{prefix}_node_{index}'
        node = by_id.get(name)
        require(node is not None and node.tag == 'path' and node.get('fill') == 'none',
                'A glyph instance node is a path with fill="none": ' + name)
        # The stock parser merges repeated points, so the 16 reserved points are distinct in Q10.
        commands = glyph_commands(ET.Element('path', {'d': node.get('d', '')}))
        require(len(commands) == 16 and [v for v, _ in commands] == ['M'] + ['L'] * 15 and
                len({tuple(int(float(x) * 1024) for x in values) for _, values in commands}) == 16,
                'A glyph instance node reserves M and 15 L to 16 distinct points: ' + name)


def check_extended_outlines(by_id, prefix, display):
    """An extended display's paths: each as its topology reserves them (cubic, quadratic,
    open, segmented or closed), checked before the device only moves their coordinates."""
    points, commands = display['points'], display.get('commands', 0)
    for index, name in enumerate(display_ids(prefix, display)[:display['paths']]):
        node = by_id.get(name)
        verbs = re.findall(r'[A-Za-z]', node.get('d', '')) if node is not None else []
        coordinates = re.findall(NUMBER, node.get('d', '')) if node is not None else []
        cubic, quadratic = bool(display.get('cubic')), bool(display.get('quadratic'))
        segments = bool(display.get('segmentPaths', 0) & (1 << index))
        opened = cubic or bool(display.get('openPaths', 0) & (1 << index))
        if quadratic:
            expected, pairs, topology = ['M'] + ['Q'] * (commands - 1), 2 * commands - 1, 'M and %d Q' % (commands - 1)
        elif cubic:
            expected, pairs, topology = ['M', 'C'], points, 'M and C'
        elif segments:
            expected, pairs, topology = ['M', 'L'] * (points - 1), 2 * (points - 1), '%d M/L pairs' % (points - 1)
        else:
            expected = ['M'] + ['L'] * (points - 1) + ([] if opened else ['Z'])
            pairs, topology = points, 'M, %d L%s' % (points - 1, '' if opened else ' and Z')
        require(node is not None and node.tag == 'path' and verbs == expected and len(coordinates) == 2 * pairs and
                (display.get('affine') or cubic or node.get('fill') == 'none'),
                'Mutable path must contain exactly %s with %d coordinate pairs%s: %s'
                % (topology, pairs, '' if display.get('affine') or cubic else ', unfilled', name))
        if quadratic or cubic:
            continue
        # The stock parser merges repeated points; adjacent segments share their vertex.
        q10 = [(round(float(x) * 1024), round(float(y) * 1024)) for x, y in zip(coordinates[::2], coordinates[1::2])]
        if segments:
            require(all(q10[2 * i + 1] == q10[2 * i + 2] for i in range(points - 2)),
                    'Separate segments share each inner vertex with the next segment: ' + name)
            q10 = q10[::2] + q10[-1:]
        require(len(set(q10)) == points,
                'Mutable outline repeats a point; the device merges repeated points, so keep each distinct: ' + name)


def check_rgba(by_id, prefix, display):
    """A direct-colour display's nodes own explicit paint, which the device recolours in place."""
    for name in display_ids(prefix, display)[:display['nodes']]:
        node = by_id[name]
        require('opacity' not in node.attrib, 'RGBA nodes use fill-opacity and stroke-opacity, not opacity: ' + name)
        for paint in ('fill', 'stroke'):
            value = node.get(paint, 'none')
            require(value == 'none' or re.fullmatch(r'#[0-9A-Fa-f]{6}', value),
                    'RGBA nodes take #RRGGBB or none: ' + name)
            if value != 'none':
                require(0 < float(node.get(paint + '-opacity', '1')) <= 1,
                        'RGBA paint starts visible, its opacity above 0: ' + name)


def check_outlines(by_id, prefix, display):
    """Drawing paths are the first nodes: exactly M, (points - 1) L and Z; filled paths must enclose area."""
    if extended_display(display):
        return check_extended_outlines(by_id, prefix, display)
    points = display['points']
    for name in display_ids(prefix, display)[:display['paths']]:
        node = by_id.get(name)
        commands = re.findall(r'[A-Za-z]', node.get('d', '')) if node is not None else []
        coordinates = re.findall(NUMBER, node.get('d', '')) if node is not None else []
        require(node is not None and node.tag == 'path' and commands == ['M'] + ['L'] * (points - 1) + ['Z'] and
                len(coordinates) == 2 * points,
                'Mutable outline must contain exactly M, %d L and Z: %s' % (points - 1, name))
        # The stock parser merges repeated points, leaving fewer than the frame
        # binds, and the device then no longer reshapes the outline. Points are
        # compared as the Q10 coordinates the device holds.
        pairs = [(round(float(x) * 1024), round(float(y) * 1024)) for x, y in zip(coordinates[::2], coordinates[1::2])]
        require(len(set(pairs)) == points,
                'Mutable outline repeats a point; the device merges repeated points, so keep each distinct: ' + name)
        if node.get('fill') != 'none':
            require(re.fullmatch(r'#[0-9A-Fa-f]{6}', node.get('fill', '')),
                    'Filled mutable paths need an explicit #RRGGBB fill: ' + name)
            area = sum(x * pairs[(i + 1) % points][1] - pairs[(i + 1) % points][0] * y
                       for i, (x, y) in enumerate(pairs))
            require(area != 0, 'Filled mutable paths must enclose area: ' + name)


def check_bindings(by_id, prefix, display):
    """The display's nodes, text slots and outlines in the artwork; returns its palette IDs.
    Every frame sets a bound element's whole transform, so the authored one is a
    plain translation or none: the pose before the first frame."""
    ids = display_ids(prefix, display)
    count = display['nodes'] + display['texts']
    bound, texts, palette = ids[:display['nodes']], ids[display['nodes']:count], ids[count:]
    check_outlines(by_id, prefix, display)
    check_glyphs(by_id, prefix, display)
    if display.get('rgba'):
        check_rgba(by_id, prefix, display)
    for name in bound + texts:
        node = by_id.get(name)
        kind = ('text',) if name in texts else ('path', 'circle')
        require(node is not None and node.tag in kind, 'Authored SVG is missing %s %s' % ('/'.join(kind), name))
        require(re.fullmatch(r'(matrix\(1 0 0 1 (%s) (%s)\))?' % (NUMBER, NUMBER), node.get('transform', '')),
                'Bound elements take transform="matrix(1 0 0 1 x y)" or none: ' + name)
    for name in texts:
        node = by_id[name]
        require(not {'x', 'y'} & set(node.keys()) and len(node.text or '') < 24,
                'Text slots are positioned by their transform and hold at most 23 characters: ' + name)
    for name in header_ids(prefix):
        node = by_id.get(name)
        if node is not None:
            require(node.tag == 'text', 'Header bindings must be text leaves: ' + name)
            require(len(node.text or '') < 24, 'Header bindings hold at most 23 characters: ' + name)
    return palette


def check_palette(by_id, palette):
    """Renderers copy donor paint verbatim; every consumer uses this policy."""
    for name in palette:
        node = by_id.get(name)
        require(node is not None and node.tag in ('path', 'circle') and node.get('fill') not in (None, 'none') and
                node.get('stroke') not in (None, 'none') and float(node.get('stroke-width', '0')) > 0,
                'Bound node needs visible explicit fill and stroke: ' + name)
        require(all(re.fullmatch(r'#[0-9A-Fa-f]{6}', node.get(k)) for k in ('fill', 'stroke')),
                'Palette donors need #RRGGBB fill and stroke: ' + name)


def validate_panel(m, fragment=None):
    """The authored SVG subset plus the display contract's required node bindings."""
    check_variant = fragment is None and getattr(m, 'grayscale', None)
    fragment = read(m.root / 'panel.svg.fragment') if fragment is None else fragment
    require(len(fragment) <= ARTWORK_LIMIT, f'Artwork over {ARTWORK_LIMIT // 1024} KiB: ' + m.source('panel.svg.fragment'))
    nodes = list(panel_root(fragment, m.source('panel.svg.fragment')).iter())
    ids = [node.get('id') for node in nodes if node.get('id')]
    require(len(ids) == len(set(ids)), 'Duplicate authored SVG ID')
    by_id = {node.get('id'): node for node in nodes if node.get('id')}

    def visible(name, tags=('path', 'circle')):
        node = by_id.get(name)
        require(node is not None and node.tag in tags and node.get('fill') not in (None, 'none') and
                node.get('stroke') not in (None, 'none') and float(node.get('stroke-width', '0')) > 0,
                'Bound node needs visible explicit fill and stroke: ' + name)

    if m.display == 'player':
        # A player page: dots that show or hide, and the line its text replaces.
        names = player_page_ids(m.prefix)
        output = names[25:]
        has_output = any(name in by_id for name in output)
        require(not has_output or all(name in by_id for name in output),
                'Player output keyboard needs all 128 keys and activity dots, or none')
        translate = r'matrix\(1 0 0 1 (%s) (%s)\)' % (NUMBER, NUMBER)
        for name in names[:24] + (output if has_output else []):
            visible(name)
            require(re.fullmatch(translate, by_id[name].get('transform', '')),
                    'Player page dots need transform="matrix(1 0 0 1 x y)": ' + name)
        line = by_id.get(names[24])
        require(line is not None and line.tag == 'text' and re.fullmatch(translate, line.get('transform', '')),
                'Player page line must be a text node with transform="matrix(1 0 0 1 x y)"')
    else:
        check_palette(by_id, check_bindings(by_id, m.prefix, m.definition['resources']['display']))
    validate_nodes(nodes)
    if check_variant:
        from .graphics import validate_grayscale
        validate_grayscale(m, fragment, read(m.root / m.grayscale))
    return fragment


def page_artwork(m):
    """A machine's validated artwork. A paged player's gains the two-row header,
    first in its root group so that it paints under the player's own artwork."""
    fragment = validate_panel(m)
    if m.display != 'player' or not paged(m.definition):
        return fragment
    root = re.match(rb'\s*<g\b[^<>]*(?<!/)>', fragment)
    require(root, "A paged player's artwork needs a <g> root: " + m.source('panel.svg.fragment'))
    header = screen.page_header(m.prefix + '_header', 0).rstrip().encode('utf-8')
    artwork = fragment[:root.end()] + b'\n' + header + fragment[root.end():]
    require(len(artwork) <= ARTWORK_LIMIT, f"A paged player's artwork with its page header is over "
            f'{ARTWORK_LIMIT // 1024} KiB: ' + m.source('panel.svg.fragment'))
    return artwork


def extend_catalog(catalog, profile, machines):
    """Append each machine's entry to its stock list; nothing else changes.

    The insertion offsets are bound to the exact authenticated stock catalog.
    """
    listed = [m for m in machines if catalog_entry(m)]  # aux machines are not in tracks 1-8's list
    groups = dict(engine_types=by_kind(listed, 'synth', 'drum', 'sample'), fx_types=by_kind(listed, 'effect'),
                  seq_types=by_kind(listed, 'player'))
    result, base = catalog, json.loads(catalog)
    for key, at in sorted(profile['stock_catalog_inserts'].items(), key=lambda item: -item[1]):
        result = result[:at] + ''.join(catalog_entry(m) for m in groups[key]).encode('utf-8') + result[at:]
    added = {key: [json.loads(catalog_entry(m).strip().lstrip(',')) for m in group] for key, group in groups.items()}
    require(all(len(entry['default_params']) == 8 for group in added.values() for entry in group), 'Invalid catalog entry')
    require(json.loads(result) == dict(base, **{key: base[key] + added[key] for key in groups}),
            'Unexpected catalog modification')
    return result


def prepare_assets(catalog, profile, machines):
    """The files below content/ a build installs: stock's catalog with the compiled-in machines' entries, and their
    artwork and presets. A machine loaded at run time adds none: its .xymod carries them (loadable_files), and the
    base serves them from there (loadable.cpp.in), the generic page's artwork included."""
    require(sha(catalog) == profile['stock_catalog_sha256'], 'Stock catalog hash mismatch')
    loader = has_loader(machines)
    machines = subset(machines, [m for m in machines if not loadable.loaded(m)])
    outputs = {'content/op1_factory.json': extend_catalog(catalog, profile, machines)}
    owners = {}  # every file a machine or extension adds, by who adds it
    for m in machines:
        if m.display != 'stock':
            outputs[f'content/display/{m.native_name}.svg'] = screen.compose(
                page_artwork(m), full_canvas=bool(m.definition['resources'].get('display', {}).get('fullCanvas')),
                kit=m.kind == 'drum')
        for path, preset in preset_files(m).items():
            outputs[path] = (json.dumps(preset, indent=2) + '\n').encode('utf-8')
        # A sample engine's own samples (SDK 1.10), installed as they are.
        for name, sample in (m.samples or {}).items():
            outputs[sample_path(m.id, name)] = sample.path.read_bytes()
        owners.update({path: 'Machine ' + m.id for path in outputs if path not in owners})
    check_aux_presets(machines)
    for m in machines:
        outputs.update(aux_preset_files(m))
        owners.update({path: 'Machine ' + m.id for path in outputs if path not in owners})
    for e in extensions_of(machines):
        if e.master_processor is not None:
            path = e.root / e.master_processor['artwork']
            name = 'content/display/' + path.name
            require(name not in outputs, 'Display asset collision: ' + name)
            outputs[name] = extensions.validate_master_artwork(path)
            owners[name] = 'Extension ' + e.id
        if e.sample_studio:
            require(SAMPLE_STUDIO_ASSET not in outputs, 'Display asset collision: ' + SAMPLE_STUDIO_ASSET)
            outputs[SAMPLE_STUDIO_ASSET] = read(e.root / extensions.SAMPLE_STUDIO_ARTWORK)
            owners[SAMPLE_STUDIO_ASSET] = 'Extension ' + e.id
    if loader:  # the runtime's generic page is the base's own (loadable.cpp.in kGenericPage): a stock-named file would hide it
        require('content/display/' + loadable.GENERIC_ASSET not in outputs, 'Display asset collision: ' + loadable.GENERIC_ASSET)
    # Stock's own content is never replaced (tooling.stock_content). The menu file is the
    # one stock file a build writes: stock's, extended.
    for path, owner in owners.items():
        if path != 'content/op1_factory.json':
            stock_content.check_output(path, owner, profile)
    return outputs


def linked_in(machines, report):
    """The machines a compile report's module links, in collection order."""
    return subset(machines, [m for m in machines if m.id in report['linked']])


def package_loadable_base(package):
    """Whether a package was built with explicit startup-loader base mode."""
    manifest = Path(package) / 'manifest.json'
    return bool(document(manifest).get('loadable', {}).get('base')) if manifest.is_file() else False


def package_collection(package):
    """The collection a package was built from, as its manifest records it."""
    entries = document(Path(package) / 'manifest.json').get('collection')
    require(isinstance(entries, list) and (entries or package_loadable_base(package)), 'Invalid package collection')
    return entries


def package_version(package):
    """The release version a package was built as, as its manifest records it."""
    return startup_label.checked(document(Path(package) / 'manifest.json').get('version', startup_label.UNVERSIONED))


def package_memory(package):
    """The memory a package was built for, as its manifest records it: standard unless it names
    the experimental larger memory."""
    manifest = document(Path(package) / 'manifest.json')
    if 'memory' not in manifest:
        return STANDARD
    reserved = manifest.get('reserved_bytes')
    require(manifest['memory'] == EXPANDED and type(reserved) is int and reserved > 0, 'Invalid package memory')
    # A package from an earlier experimental size (the first one was 4 MiB) cannot be rebuilt at this one.
    require(reserved == config().get('experimental_memory', {}).get('reserved_bytes'),
            f'{package} was built with {memory_label_size(reserved)} experimental memory, which this SDK does not offer: '
            'build it again')
    return EXPANDED


def package_layout(package):
    """The layout a package's machines were numbered from, as its manifest records it."""
    layout = document(Path(package) / 'manifest.json').get('layout')
    require(layout is None or isinstance(layout, dict), 'Invalid package layout')
    return layout


def numbers_after(layout, machines):
    """Every number a layout holds once these machines are built: its own, the fixed
    numbers and the machines'."""
    numbers = dict(layout or {})
    numbers.update(FIXED_NUMBERS)
    numbers.update({m.id: m.identity for m in machines})
    return numbers


def with_loadable(machines, ids):
    """The collection with the machines named run-time loadable (tooling/loadable.py)."""
    ids = list(ids)
    require(set(ids) <= {m.id for m in machines}, 'A loadable machine must be in the collection')
    require(len(set(ids)) == len(ids), 'A loadable machine is named twice')
    # Its slot (from 1): the device loads the enabled mods in bytewise order of their ids (tooling/contract.py plan).
    order = sorted(ids, key=lambda i: i.encode('ascii'))
    machines = Collection([dataclasses.replace(m, loadable=order.index(m.id) + 1) if m.id in ids else m for m in machines],
                          extensions_of(machines), collection_inputs(machines))
    loadable.check_machines(machines)
    return machines


def synth_content(m, profile=None):
    """A synth's content files below content/ (composed display SVG and presets), without
    reading any stock files, checked against stock_content."""
    outputs = {}
    if m.display != 'stock':
        outputs[f'display/{m.native_name}.svg'] = screen.compose(
            page_artwork(m), full_canvas=bool(m.definition['resources'].get('display', {}).get('fullCanvas')),
            kit=m.kind == 'drum')
    for path, preset in preset_files(m).items():
        outputs[path.removeprefix('content/')] = (json.dumps(preset, indent=2) + '\n').encode('utf-8')
    for path, data in aux_preset_files(m).items():
        outputs[path.removeprefix('content/')] = data
    for path in outputs:
        stock_content.check_output('content/' + path, 'Machine ' + m.id, profile)
    return outputs


def loadable_files(directory, machines, report, prepared, profile=None):
    """Each loadable machine's package (its content, synth_content, carried in CONT) at
    modules/<id>.xymod, and the build's settings.json and state.json, at their device paths
    below the device root, as sdk.py device push writes them (merging the two JSON files with
    the device's: tooling/device.py)."""
    chosen = report.get('loadable', {})
    files = {}
    for m in machines:
        if m.id in chosen.get('machines', {}):
            content = synth_content(m, profile) if getattr(m, 'definition', None) else {}
            data = loadable.with_content(read(Path(directory) / f'{m.id}{loadable.EXTENSION}'), content)
            files[f"{chosen['folder']}/{contract.MODULES}/{m.id}{loadable.EXTENSION}".split('/', 2)[2]] = data
    if files:
        for name in (contract.SETTINGS, contract.STATE):
            files[f"{chosen['folder']}/{name}".split('/', 2)[2]] = read(Path(directory) / name)
    return files


def package_synths(out, toolchain, compiler, machines, *, catalog_entries=None, overwrite=False, profile=None):
    """Build standalone format-4 `.xymod` packages for `machines` (any number of synths,
    without `--stock-os`, a base `module.elf`, or the 32-slot limit) into `out`, verify
    each on the current runtime interface, and write `out/index.json`."""
    machines = [dataclasses.replace(m, loadable=1) for m in machines]
    require(machines, 'At least one synth is required to package')
    require(len({m.id for m in machines}) == len(machines), 'Duplicate machine ID in package list')
    for m in machines:
        require(m.kind == 'synth', f'{m.id}: only synths can be packaged as .xymod')
        loadable.check_machine(m)
        require(loadable.draws_part(m) or not track_control(m),
                f'{m.id}: a loadable machine with track control needs a display the runtime draws')
        if m.display != 'stock':
            validate_panel(m)
    check_sources(machines)
    require(not any(m.contains(out) for m in machines), 'Keep build output outside every machine folder')
    profile = config() if profile is None else profile
    tools = tool_paths(toolchain)
    gcc = compiler_paths(compiler)
    output = fresh_output(out, overwrite, [toolchain, compiler, *(m.root for m in machines)])
    catalog_by_id = dict(catalog_entries or {})
    interface = f'{loadable.ABI_MAJOR}.{loadable.ABI_MINOR}'
    results = {}
    lock = threading.Lock()

    with tempfile.TemporaryDirectory(prefix='opxy-xymod-') as temporary:
        scratch = Path(temporary)
        exports_elf, exports = loadable.write_exports_object(scratch, tools, execute)
        address = loadable.SYNTHETIC_LINK_ADDRESS

        def build_one(m):
            work = scratch / m.id
            work.mkdir(parents=True, exist_ok=True)
            units = [(name, owner, step) for name, owner, step in plan([m], profile) if owner is m]
            for name, owner, step in units:
                obj = work / name
                obj.parent.mkdir(parents=True, exist_ok=True)
                if step.startswith('source:'):
                    compile_machine_cxx(gcc, tools, owner, owner.source(step.removeprefix('source:')), obj, False)
                elif step.startswith('native:'):
                    unit = next(u for u in owner.native if u.name == step.removeprefix('native:'))
                    execute([tools['as'], '-mcpu=bf707', '-I', ROOT, '-o', obj, unit.path])
                    check_native_object(execute([tools['objdump'], '-h', '-t', obj]), unit,
                                        f'{owner.id}/native/{unit.name}.s')
                else:
                    source = adapter_source(obj.parent, owner, step, False, set())
                    compile_machine_cxx(gcc, tools, owner, str(source), obj, False)
                obj.write_bytes(finish_machine_object(read(obj), owner, step))
                require('R_BFIN_RIMM16' not in execute([tools['objdump'], '-r', obj]),
                        'Truncated address relocation in ' + name)
            audio_objects = [name for name, owner, step in units if loadable.is_body(owner, step)]
            gui_objs = loadable.gui_objects(work, units, m)
            loadable.check_imports(m, [read(work / name) for name in audio_objects], 'audio')
            loadable.check_imports(m, [read(work / name) for name in gui_objs], 'GUI')
            room = loadable.rooms(work, units, object_memory).get(m.id, 0)
            gui_set = set(gui_objs)
            gui_room = loadable.rooms(work, units, object_memory,
                                      lambda owner, step, name: loadable.loaded(owner) and name in gui_set).get(m.id, 0)
            entry = catalog_by_id.get(m.id)
            metadata = dict(
                version=entry['tag'] if entry and 'tag' in entry else (getattr(m, 'version', '') or '0.0.0'),
                source=entry['repository'] if entry and 'repository' in entry else '',
                licence=loadable.machine_licence(m),
                description=m.description,
            )
            data, _image, _summary = loadable.link_body(
                work, tools, execute, m, audio_objects, address, room, exports, gui_objs, gui_room,
                l2_part(work, tools, m, audio_objects), symbols_elf=exports_elf, metadata=metadata)
            content = synth_content(m, profile)
            data = loadable.with_content(data, content)
            verified = loadable.verify_package(data, m.id, exports=exports, address=address)
            filename = f'{m.id}{loadable.EXTENSION}'
            (output / filename).write_bytes(data)
            unpacked = loadable.unpack(data)
            head = unpacked['manifest']
            record = dict(
                id=m.id,
                name=head['name'],
                kind=head['kind'],
                file=filename,
                bytes=verified['bytes'],
                sha256=verified['sha256'],
                crc32=verified['crc32'],
                format=verified['format'],
                interface=verified['interface'],
                imports=head['imports'],
                version=head['version'],
                sdk=head['sdk'],
                own_page=head['own_page'],
                has_gui_part=verified['has_gui_part'],
                has_l2=verified['has_l2'],
                needs=head['needs'],
                memory=head['memory'],
                content=head['content'],
                licence=head['licence'],
                description=head['description'],
            )
            if entry and all(k in entry for k in ('repository', 'tag', 'commit', 'path', 'maintainer')):
                record['source'] = {k: entry[k] for k in ('repository', 'tag', 'commit', 'path', 'maintainer')}
            with lock:
                results[m.id] = record

        in_parallel([[m] for m in machines], build_one)

    index = dict(
        schema=loadable.INDEX_SCHEMA,
        schema_version=1,
        device=loadable.DEVICE,
        os=loadable.OS,
        format=loadable.STANDARD,
        interface=interface,
        imports={loadable.IMPORT: interface},
        packages=[results[pid] for pid in sorted(results, key=lambda name: name.encode('ascii'))],
    )
    save_json(output / 'index.json', index)
    loadable.verify_package_index(output, exports=exports, address=address)
    return index


# What a capability keeps in the module reservation's free tail at run time, which no loader record shows: service ->
# function(profile) -> [(lo, hi)]. hot_code's moved code never overlaps an active service's ranges
# (hot_code.home_address); a kit carries them for the builder (kit.tailClaims).
TAIL_CLAIMS = {}
# l2_loader at 1: stock's debug-log ring, moved to the reservation's top (l2_loader.RING_HOME), which its zero fill covers.
TAIL_CLAIMS[l2_loader.SERVICE] = lambda profile: [(l2_loader.RING_HOME, l2_loader.RING_HOME + l2_loader.RING_BYTES)]


def tail_claims(profile, services):
    """The free-tail ranges the active `services` claim (TAIL_CLAIMS), sorted."""
    return sorted(r for s, claimed in TAIL_CLAIMS.items() if s in services for r in claimed(profile))


# The package's copy of the collection's hot-code plan, byte for byte: sdk.py verify rebuilds from it, never from
# the path the build read it at.
HOT_CODE_PLAN = 'analysis/hot-code-plan.json'


def hot_code_step(directory, stock, linked, profile, patch_profile, machines, plan=None):
    """The hot_code capability's post-link step (tooling/hot_code.py) on the assembled image: the image to install
    and the analysis files that record it (the image before the step, the plan as read (HOT_CODE_PLAN), and the
    pinned plan, report and verification). `plan`: the plan file, by default the collection's; sdk.py verify
    passes the package's copy. With the capability off (not selected, or no plan): the image unchanged, and no files."""

    if not hot_code_on(machines, profile):
        return linked, {}
    plan = Path(plan or collection_inputs(machines)[hot_code.SERVICE])
    require(plan.is_file(), 'No hot-code plan at ' + str(plan))
    image, record = hot_code.run(linked, stock, Path(directory) / 'module.elf', plan, profile, patch_profile,
                                 tail_claims(profile, active_services(profile, service_users(machines))))
    return image, {'analysis/linked-os.ldr': linked, HOT_CODE_PLAN: read(plan),
                   'analysis/hot-code.json': json.dumps(record, indent=1).encode('utf-8') + b'\n'}


def verification(stock, catalog, package, toolchain, compiler, *, require_record=True):
    manifest = document(package / 'manifest.json')
    require(manifest.get('schema') == 1 and manifest.get('target') == TARGET, 'Unexpected manifest')
    profiling = manifest.get('profiling')
    require(type(profiling) is bool, 'Manifest profiling must be a boolean')
    sweep = manifest.get('benchmark_sweep', False)
    require(sweep is True or 'benchmark_sweep' not in manifest, 'Manifest benchmark_sweep must be true when present')
    mix = manifest.get('benchmark_mix', False)
    require(mix is True or 'benchmark_mix' not in manifest, 'Manifest benchmark_mix must be true when present')
    memory = package_memory(package)
    late = manifest.get('late_blocks', False)
    require(late is True or 'late_blocks' not in manifest, 'Manifest late_blocks must be true when present')
    chosen = manifest.get('loadable', {})
    loader_base = bool(chosen.get('base'))
    profile, machines, definitions = configuration(package_collection(package), package_layout(package), memory, late,
                                                   loader_base=loader_base)
    machines = with_loadable(machines, chosen.get('machines', ()))
    folder = chosen.get('root', loadable.DEFAULT_ROOT)
    # A rebuild that compiles again every unit this build compiled, and every kept unit (object_cache) no earlier
    # verification proved; only proven kept units are taken. The comparison below proves the rest.
    with tempfile.TemporaryDirectory(prefix='opxy-verify-') as temporary, object_cache.verifying() as tally:
        temporary = Path(temporary)
        module, report, patch_profile = compile_collection(temporary, toolchain, compiler, profile, machines,
                                                           definitions, package_version(package), profiling, sweep,
                                                           mix, folder,
                                                           chosen.get('preload', False), chosen.get('disagree'),
                                                           chosen.get('heap_budget'))
        require(report['profiling'] is profiling, 'Compile profiling differs from manifest')
        expected_assets = prepare_assets(catalog, profile, linked_in(machines, report))
        expected_assets['os.ldr'] = assemble(stock, module, patch_profile, profile, len(profile['patches']),
                                               set(report['services']), profiling)
        # The plan the package pinned, from the package: the collection's file may have moved or changed since.
        expected_assets['os.ldr'], hot_files = hot_code_step(temporary, stock, expected_assets['os.ldr'], profile,
                                                             patch_profile, machines, child(package, HOT_CODE_PLAN))
        expected_assets.update(loadable_files(temporary, machines, report, expected_assets, profile))
        expected = {'candidate/' + name: data for name, data in expected_assets.items()}
        expected.update(hot_files)
        if report.get('runtime'):
            expected['runtime.LICENSE'] = read(ROOT / 'sdk/platform/blackfin/runtime.LICENSE')
        expected['analysis/module.bin'] = module
        expected['analysis/module.elf'] = read(temporary / 'module.elf')
        require(document(package / 'analysis/compile-report.json') == report, 'Compile provenance differs from fresh build')
        require(set(manifest.get('files', {})) == set(expected) | set(ANALYSIS), 'Unexpected manifest file set')
        for name, data in expected.items():
            require(read(child(package, name)) == data, 'Rebuilt bytes differ: ' + name)
        for name, digest in manifest['files'].items():
            require(sha(read(child(package, name))) == digest, 'Package hash mismatch: ' + name)
        actual = {p.relative_to(package).as_posix() for p in (package / 'candidate').rglob('*') if p.is_file()}
        require(actual == {p for p in expected if p.startswith('candidate/')}, 'Unexpected deployment file')
    result = dict(target=TARGET, status='experimental-unqualified', os_sha256=sha(expected_assets['os.ldr']),
                  machines=[m.source() for m in machines],
                  linked=report['linked'],
                  fresh_source_rebuild_matches=True, original_entry_preserved=True,
                  profiling=profiling,
                  exact_edits=sum(patch_active(p, set(report['services']), profiling) for p in profile['patches']),
                  single_shared_reservation_bytes=profile['reserved_bytes'],
                  sizes=report['sizes'], device_operations=False, hardware_tested=False, cpu_timing_measured=False,
                  brick_risk_eliminated=False)
    if memory == EXPANDED:
        result['memory'] = memory_label(profile)
    if require_record:
        require(document(package / 'verification.json') == result, 'Verification record differs from recomputed result')
    if object_cache.folder() is None:
        print('Verification: every unit compiled again (no kept units)', flush=True)
    else:
        compiled, skipped = tally.passed()
        print(f'Verification: {compiled} kept-unit compiles again, each equal to its kept entry or newly kept; {skipped} '
              'units an earlier verification proved were taken; units without a key always compile again', flush=True)
    return result


def build(out, toolchain, compiler, stock_os, stock_content, entries=None, layout=None, profiling=True, sweep=False,
          overwrite=False, memory=STANDARD, late=False, mix=False, loadable_ids=(), loadable_root=loadable.DEFAULT_ROOT,
          loadable_preload=False, loadable_disagree=None, loader_base=False, loadable_heap_budget=None):
    """A firmware package. Its machines take their numbers from `layout` (by machine ID);
    the package's layout.json is that layout after this build, for the next one. `memory`
    is standard, or the builder's experimental larger memory, which the manifest and
    layout.json then record as the builder records it. Only a
    package for hardware profiling sweeps synth controls: `sdk.py build` turns it on with
    profiling; release kits leave it off, so their sweep tables are empty and their voices
    never check the sweep override. `late`: with profiling, the late-block counter
    (docs/profiling.md#late-blocks-while-you-play), which `sdk.py build` turns on with profiling.
    Likewise only such a package ends its diagnostic with the mixed workload (`mix`, docs/profiling.md)."""
    require(type(profiling) is bool, 'Profiling must be a boolean')
    require(profiling or not late, 'The late-block counter needs a profiling build')
    entries = [] if entries is None else entries
    profile, machines, definitions = configuration(entries, layout, memory, late, loader_base=loader_base)
    machines = with_loadable(machines, loadable_ids)
    require(not any(m.contains(out) for m in machines), 'Keep build output outside every machine folder')
    stock = read(stock_os)
    require(sha(stock) == profile['stock_sha256'], 'Stock OS hash mismatch')
    catalog = read(Path(stock_content) / 'op1_factory.json')
    require(sha(catalog) == profile['stock_catalog_sha256'], 'Stock catalog hash mismatch')
    output = fresh_output(out, overwrite, [toolchain, compiler, stock_os, stock_content, *(m.root for m in machines)])
    analysis = output / 'analysis'
    analysis.mkdir()
    version = startup_label.release_version()
    module, report, patch_profile = compile_collection(analysis, toolchain, compiler, profile, machines,
                                                       definitions, version, profiling, sweep, mix, loadable_root,
                                                       loadable_preload, loadable_disagree, loadable_heap_budget)
    prepared = prepare_assets(catalog, profile, linked_in(machines, report))
    prepared['os.ldr'] = assemble(stock, module, patch_profile, profile, len(profile['patches']),
                                  set(report['services']), profiling)
    prepared['os.ldr'], hot_files = hot_code_step(analysis, stock, prepared['os.ldr'], profile, patch_profile, machines)
    prepared.update(loadable_files(analysis, machines, report, prepared, profile))
    for name, data in prepared.items():
        path = child(output / 'candidate', name)
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
    for name, data in hot_files.items():
        child(output, name).write_bytes(data)
    tracked = (['candidate/' + name for name in prepared] + ['analysis/module.bin', 'analysis/module.elf'] + ANALYSIS +
               list(hot_files))
    if report.get('runtime'):
        (output / 'runtime.LICENSE').write_bytes(read(ROOT / 'sdk/platform/blackfin/runtime.LICENSE'))
        tracked.append('runtime.LICENSE')
    save_json(output / 'manifest.json', dict(schema=1, target=TARGET, version=version, collection=entries, profiling=profiling,
                                             **({'benchmark_sweep': True} if sweep else {}),
                                             **({'late_blocks': True} if late else {}),
                                             **({'benchmark_mix': True} if mix else {}),
                                             **({'layout': layout} if layout else {}),
                                             **({'memory': EXPANDED, 'reserved_bytes': profile['reserved_bytes']}
                                                if memory == EXPANDED else {}),
                                             **({'loadable': dict(machines=list(loadable_ids), root=loadable_root,
                                                                  **({'base': True} if loader_base else {}),
                                                                  **({'preload': True} if loadable_preload else {}),
                                                                  **({'disagree': loadable_disagree}
                                                                     if loadable_disagree else {}),
                                                                  **({'heap_budget': loadable_heap_budget}
                                                                     if loadable_heap_budget is not None
                                                                     else {}))}
                                                if loadable_ids or loader_base else {}),
                                             files={name: sha(read(output / name)) for name in tracked}))
    save_json(output / 'layout.json', layout_document(numbers_after(layout, machines),
                                                      profile['reserved_bytes'] if memory == EXPANDED else None))
    result = verification(stock, catalog, output, toolchain, compiler, require_record=False)
    save_json(output / 'verification.json', result)
    return output, result


def add_collection_arguments(parser):
    parser.add_argument('--collection', type=Path,
                        help='collection file of {"path": ...} machine and extension folders, such as '
                             'local/catalog/collection.json from python sdk.py catalog fetch')
    parser.add_argument('--machine', type=Path, action='append', default=[],
                        help='a machine folder to add to the collection; repeatable')
    parser.add_argument('--extension', type=Path, action='append', default=[],
                        help='an extension folder to add to the collection; repeatable')


def selected_collection(args):
    return read_collection(args.collection, args.machine, args.extension)


COMMANDS = {
    'compile': 'Compile and link the collection into the native module alone; needs no stock files.',
    'build': 'Build firmware: link the collection into stock OP-XY 1.2.1 and check the result.',
    'verify': 'Rebuild an existing package independently and compare it (release host only).',
}


def main(argv=None, command=None):
    command = command or 'build'
    parser = argparse.ArgumentParser(prog='sdk.py ' + command, description=COMMANDS[command] + ' No device operations.')
    parser.add_argument('--toolchain', type=Path, help='pinned binutils directory (default: local/toolchain/bin)')
    parser.add_argument('--compiler', type=Path, help='pinned Blackfin GCC bundle root (default: local/toolchain)')
    if command == 'verify':
        parser.add_argument('--package', type=Path, required=True)
    else:
        parser.add_argument('--out', type=Path, required=True)
        add_overwrite_argument(parser)
    if command != 'compile':
        parser.add_argument('--stock-os', type=Path, required=True)
        parser.add_argument('--stock-content', type=Path, default=STOCK_CONTENT,
                            help="the folder holding op1_factory.json (default: this repository's copy)")
    if command != 'verify':  # a package records its own collection
        parser.add_argument('--profiling', choices=('on', 'off'), default='on',
                            help='per-voice diagnostic timing (default: on for SDK development builds)')
        parser.add_argument('--sweep', choices=('on', 'off'),
                            help='time each synth control through its positions on the device '
                                 '(docs/profiling.md; default: on with profiling)')
        parser.add_argument('--mix', choices=('on', 'off'),
                            help='end the diagnostic with several synths rendering together, and each alone '
                                 '(docs/profiling.md; default: on with profiling)')
        if command == 'build':
            parser.add_argument('--late', choices=('on', 'off'),
                                help='count late blocks while a project plays (docs/profiling.md#late-blocks-while-you-play; '
                                     'default: on with profiling). Off with --mix off, a profiling build is the image '
                                     'the browser builder links with profiling')
        add_collection_arguments(parser)
        parser.add_argument('--layout', type=Path,
                            help="the machine numbers your OP-XY's projects use: the layout.json of your last build")
        parser.add_argument('--memory', choices=MEMORY_CHOICES,
                            help='module memory: standard (2 MiB), or expanded, the experimental 3.84 MiB the browser '
                                 'builder offers, which shrinks the stock application heap and may be unstable under '
                                 'heavy use (default: what --layout records, else standard)')
        parser.add_argument('--loader-base', action='store_true',
                            help='include the startup module loader in the firmware base even with zero loadable synths')
        if command == 'build':
            parser.add_argument('--loadable', action='append', default=[], metavar='ID',
                                help='experimental: link this synth apart, loaded on the device at run time (docs/loadable.md)')
            parser.add_argument('--loadable-root', default=loadable.DEFAULT_ROOT,
                                help=f'the device folder holding open-xy/ (default {loadable.DEFAULT_ROOT})')
            parser.add_argument('--loadable-preload', action='store_true',
                                help='development: the GUI role, where the benchmark runs, places every enabled '
                                     'machine\'s audio part too; a profiling build then measures loaded synths '
                                     '(docs/profiling.md)')
            parser.add_argument('--loadable-disagree', metavar='ID',
                                help='development: the GUI role reports this loaded machine wrong, so the two '
                                     'processors disagree and leave it off (docs/loadable.md)')
            parser.add_argument('--loadable-heap-budget', type=int, default=None, metavar='BYTES',
                                help='development: the heap the start\'s mods may take in all on each processor, '
                                     f'instead of the tested {loadable.HEAP_BUDGET} audio and {loadable.GUI_BUDGET} GUI '
                                     f'(standard memory) or {loadable.HEAP_BUDGET_EXPANDED} and '
                                     f'{loadable.GUI_BUDGET_EXPANDED} (expanded) (a stress test past them: '
                                     'see docs/loadable.md)')
    args = parser.parse_args(argv)
    # A failed command removes only the --out folder it created itself.
    created = command != 'verify' and not args.out.exists()
    try:
        if command != 'verify':
            sweep = (args.sweep or args.profiling) == 'on'
            require(args.profiling == 'on' or not sweep, 'A control sweep needs --profiling on')
            mix = (args.mix or args.profiling) == 'on'
            require(args.profiling == 'on' or not mix, 'The mixed workload needs --profiling on')
        if command == 'verify':
            require_release_host()  # only its tools reproduce published package bytes
        if command != 'compile':
            require((args.stock_content / 'op1_factory.json').is_file(),
                    f'--stock-content must be the folder holding op1_factory.json '
                    f'(a copy of the device\'s /content): {args.stock_content}')
        # A package records the collection it was built from.
        entries = package_collection(args.package) if command == 'verify' else selected_collection(args)
        layout = read_layout(args.layout) if command != 'verify' and args.layout else None
        # An explicit --memory wins; otherwise a layout's build keeps the memory it used.
        memory = (package_memory(args.package) if command == 'verify' else
                  args.memory or (layout_memory(args.layout) if args.layout else STANDARD))
        # A hardware-profiling build counts late blocks while a project plays (late_blocks.hpp); a package records it.
        # `compile` (the module alone, as the builder links it) never has it.
        late = (document(args.package / 'manifest.json').get('late_blocks', False) if command == 'verify' else
                command == 'build' and (args.late or args.profiling) == 'on')
        require(command != 'build' or args.profiling == 'on' or not late, 'The late-block counter needs --profiling on')
        loader_base = bool(getattr(args, 'loader_base', False)) if command != 'verify' else package_loadable_base(args.package)
        profile, machines, definitions = configuration(entries, layout, memory, late, loader_base=loader_base)
        if memory == EXPANDED:
            print('Experimental: ' + memory_label(profile))
        tools = resolve_toolchain(args.toolchain, args.compiler)
        tool_paths(tools[0])
        compiler_paths(tools[1])
        if command == 'compile':
            require(not any(m.contains(args.out) for m in machines), 'Keep build output outside every machine folder')
            output = fresh_output(args.out, args.overwrite, [*tools, *(m.root for m in machines)])
            _module, report, _patches = compile_collection(output, *tools, profile, machines, definitions,
                                                           startup_label.release_version(), args.profiling == 'on',
                                                           sweep, mix)
            print(json.dumps(report['sizes'], indent=2))
            print('Memory ' + memory_summary(report['memory'], report['sizes']['allocated_span_bytes'],
                                            report['module_bytes']))
            if report.get('heap_voices'):
                print('Heap voices, reserved from the stock heap at boot: ' + ', '.join(
                    f'{name} {size / 1024:.1f} KiB' for name, size in report['heap_voices'].items()))
            if len(report['linked']) < len(machines):
                print('Not every machine fits at once: linked the official machines and the extensions; '
                      'each other machine fits on its own, and each extension beside the official machines.')
            print('Non-bootable development module; not an OS image.')
        elif command == 'verify':
            stock, catalog = read(args.stock_os), read(args.stock_content / 'op1_factory.json')
            require(sha(stock) == profile['stock_sha256'], 'Stock OS hash mismatch')
            print(json.dumps(verification(stock, catalog, args.package.resolve(), *tools), indent=2))
        else:
            output, result = build(args.out, *tools, args.stock_os, args.stock_content, entries, layout,
                                   args.profiling == 'on', sweep, args.overwrite, memory, late, mix, args.loadable,
                                   args.loadable_root, args.loadable_preload, args.loadable_disagree,
                                   loader_base=args.loader_base, loadable_heap_budget=args.loadable_heap_budget)
            print(json.dumps(result, indent=2))
            print('Local experimental package: ' + str(output))
            candidate = output / 'candidate'
            print('Files to install (docs/build.md, step 5), in ' + str(candidate) + ':')
            for path in sorted(p for p in candidate.rglob('*') if p.is_file()):
                print('  ' + path.relative_to(candidate).as_posix())
            print('Machine numbers: ' + str(output / 'layout.json') + ' (pass it as --layout to your next build)')
            print('With the OP-XY in file-transfer mode, copy everything in one step: ' +
                  f'python sdk.py device push {candidate}')
        return 0
    except (ValueError, OSError, KeyError, ET.ParseError, subprocess.SubprocessError) as error:
        print('ERROR: ' + str(error), file=sys.stderr)
        for stream in ('output', 'stderr'):
            if isinstance(error, subprocess.CalledProcessError) and getattr(error, stream, None):
                print(getattr(error, stream), file=sys.stderr)
        if created and args.out.exists():
            shutil.rmtree(args.out)
        return 1
