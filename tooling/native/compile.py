"""Open-XY native / compile."""
import functools
import hashlib
import json
import os
import re
import subprocess
import threading
from pathlib import Path
from .. import (
    benchmark, boundary, extensions, full_memory, l2_loader, object_cache, platform_files, records, rom_float,
    runtime, voice_heap
)
from ..adapters import (
    check_track_controls, generate_control, generate_display, generate_fx_object,
    generate_loaded_voice, generate_player_object, generate_registration, generate_sample_voice, generate_screen,
    generate_voice
)
from ..contributors import validate_source_boundary
from ..firmware import active_services
from ..formats import elf32, require, sha
from ..loadable import eligible, loader_source, part_link, xymod
from ..machines import tree
from .. import hook_points, local_platform
from ..memory import EXPANDED, FULL, memory_of
from ..pipeline import (
    NO_WINDOW, PROFILE, ROOT, child, config, execute, host_pins, host_platform, read, save_json,
    tool_paths
)
from .layout import PLACED_SCRIPT, place_audio_code
from .settings import CXX_FLAGS, LINKER, MAX_COMPILER_FILE, TARGET, TEMPLATES, extensions_of, loaded_modules
from .units import (
    base_plan, build_sdk_unit, built_in, has_loader, hot_code_offered, hot_code_on, is_loader_base, lfo_built_in,
    own_unit_defines, plan, sdk_assembler_flags, sdk_unit_defines, sdk_unit_source, shared_headers, unit_sources
)


def sdk_sources():
    """The SDK's own inputs to every build, by path: profiles, linker script, headers, platform
    sources and tooling (which pins the compiler)."""
    paths = {PROFILE, full_memory.PROFILE, LINKER, extensions.PROFILE, hook_points.SITES, local_platform.POLICY}
    folders = ('sdk/include', 'sdk/src', 'sdk/platform', 'tooling')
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
    chosen = [*extensions_of(machines), *getattr(machines, 'loaded_extensions', ())]
    for e in chosen:
        hashes.update({f'extension:{e.id}/{name}': sha(read(path)) for name, path in e.sources().items()})
    hashes['collection'] = sha(json.dumps([m.id for m in machines] +
                                          ['extension:' + e.id for e in chosen]).encode('utf-8'))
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
            if local_platform.private_source(path):
                continue
            if path.suffix in ('.cpp', '.cc', '.h', '.hpp', '.inc') and 'vendor' not in path.relative_to(m.root).parts:
                source = path.read_text(encoding='utf-8')
                name = m.source(path.relative_to(m.root).as_posix())
                validate_source_boundary(source, name)
                boundary.warn_qualified(source, name, strict=getattr(m, 'sdk', (1,))[0] == 2)


def compile_machine_cxx(gcc, tools, m, source, obj, offered, compile=None):
    """Machine `m`'s own C++ unit `source` compiled to `obj` in the one form its collection's builds use:
    its own defines (own_unit_defines) and, in a collection offering hot_code (`offered`, hot_code_offered),
    one code section per function with its listed hot functions' renamed (hot_functions). compile_collection
    and layout_objects both compile machine units with it, so the larger layout's rebuild for standard memory
    gives back the native build's object. Returns compile_cxx's result (or `compile`'s, which machine_unit_reads
    passes to take the same form)."""
    compile = compile or compile_cxx
    paths = includes(m)
    if m.definition.get('schema') == 2:
        from ..parameters import write
        paths.insert(1, str(write(obj.parent, m.definition, m.kind)))
    return compile(gcc['cxx'], tools['as'], source, obj, paths, own_unit_defines(m),
                   (hot_functions(m) or ()) if offered else None)


def finish_machine_object(data, m, step, seen):
    """A machine unit's compiled object as every build keeps it: normalized (normalize_object), and for a
    romFloat machine's compiled units with the ROM's entries as the targets of its float operations and maths
    functions (rom_float.rename_imports): every object of it, audio code included, so its audio follows the
    ROM's results (docs/api.md#rom-float, which states how they differ from a host's). Its native routines
    keep libgcc's helpers and have no maths functions: nothing checks that they leave the argument area the
    ROM's functions write. compile_collection and layout_objects both finish machine objects with it.
    Fold identical read-only inline definitions before removing the group metadata."""
    from . import fold_inline_definitions, normalize_object
    data = normalize_object(fold_inline_definitions(data, seen))
    if rom_float.declares(m.definition) and not step.startswith('native:'):
        data = rom_float.rename_imports(data)
    return data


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
    from . import compile_machine_cxx
    from tempfile import TemporaryDirectory
    with TemporaryDirectory() as scratch:
        return _unit_reads(gcc, m, source, offered, Path(scratch))


def _unit_reads(gcc, m, source, offered, scratch):
    form = compile_machine_cxx(gcc, {'as': None}, m, source, scratch / 'probe.o', offered,
                               lambda _cxx, _as, _source, _obj, *form: form)  # the form its compile takes
    flags, name, cwd = cxx_command(source, *form)
    result = subprocess.run([str(gcc['cxx']), *flags, '-M', str(name)], cwd=cwd, capture_output=True, text=True,
                            timeout=300, creationflags=NO_WINDOW)
    require(result.returncode == 0, f'Listing what {source} includes failed:\n{result.stderr}')
    from ..kit_reuse import dependencies
    found = {os.path.normcase(os.path.realpath(path)) for path in dependencies(result.stdout, str(cwd))}
    own = os.path.normcase(os.path.realpath(Path(cwd) / name))
    require(own in found and all(os.path.isfile(path) for path in found),
            f'Listing what {source} includes gave files that are not there: {sorted(found)[:4]}')
    return {p for p in found if not Path(p).is_relative_to(scratch)}


@functools.lru_cache(maxsize=1)
def compile_recipe():
    """What compile_cxx does with the compiler's output, by source: kept units (object_cache) are keyed on it, so a
    change to how assembly is marked or assembled compiles every unit again."""
    import inspect
    parts = [inspect.getsource(f) for f in (compile_cxx, mark_hot_functions, function_of_section)]
    parts += [HOT_SECTION, _FUNCTION_SECTION.pattern, repr(_GCC_INFIXES), inspect.getsource(object_cache),
              inspect.getsource(boundary)]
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
    from . import execute, mark_hot_functions
    obj = Path(obj).resolve()
    assembly = obj.with_suffix('.s')
    flags, name, cwd = cxx_command(source, includes, defines, hot)
    # With OPXY_BUILD_CACHE: the same unit compiled before, by everything that decides its files (object_cache).
    kept = object_cache.Unit(cxx, assembler, flags, str(name), cwd, hot,
                             compile_recipe() if object_cache.folder() is not None else None)
    restored, found = kept.restore(obj)
    if restored:
        return obj if hot is None else found
    tracing = isinstance(includes, MachineIncludes)
    result = subprocess.run([str(cxx), *flags, *(['-H'] if tracing else []), '-S', str(name), '-o', str(assembly)],
                            cwd=cwd, check=True, capture_output=True, text=True,
                            timeout=300, creationflags=NO_WINDOW)
    if tracing:
        generated = [*obj.parent.glob('*.hpp'), *obj.parent.glob('opxy_generated/*/parameters.hpp')]
        boundary.check_edges(result.stderr, Path(cwd) / name, includes.root, generated,
                             Path(cxx).resolve().parents[1] / 'lib/gcc/bfin-elf/8.0.0/include', strict=includes.strict)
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
    support = 'sdk/platform/blackfin/freestanding'
    if m is None:
        return ['.', 'sdk/include', 'sdk/platform', *[str(p.relative_to(ROOT)) for p in platform_files.INCLUDES], support]
    return MachineIncludes(m, ['sdk/include', m.source(), support, *local_platform.headers(m.root), *(m.source(extra) for extra in m.includes)])


class MachineIncludes(list):
    def __init__(self, machine, paths):
        super().__init__(paths)
        self.root = machine.root
        self.strict = getattr(machine, 'sdk', (1,))[0] == 2


def adapter_source(folder, m, step, sweep, services, memory=voice_heap.STANDARD):
    """Write machine `m`'s generated source for plan step `step` (voice, display, screen, fx_object, registration,
    control, sample_voice, player_object, record) into `folder`; `services` as selected_services gives them, and
    `memory` the module memory layout, which places a synth's voices (voice_heap.py). Host only:
    a test compares these sources for a build that selects nothing against the checkout without the CPU
    capabilities (tests/test_off_unless_asked.py)."""
    # Resolve generated includes against the same platform tree as SDK units.
    stage = local_platform.ACTIVE.get()
    platform = (stage.root if stage and stage.patched else ROOT) / TEMPLATES

    from ..adapters.display import envelope_view

    def display_unit(envelope=False):
        if envelope:
            view = envelope_view(m)
            generate_display(folder, machine=view, namespace=m.definition['id'] + '::envelope', symbol_prefix=view.prefix)
            boundary.internal_includes(folder / 'envelope_binding.hpp', platform)
            return folder / 'envelope_binding.cpp'
        generate_display(folder, machine=m)
        if not eligible.in_parts(m):  # a loaded synth's binding is all in its source
            boundary.internal_includes(folder / 'display_binding.hpp', platform)
        return folder / 'display_binding.cpp'
    source = {'voice': lambda: generate_loaded_voice(folder, m) if eligible.in_parts(m) else
              generate_voice(folder, m, sweep, idle='idle' in services, memory=memory), 'display': display_unit,
            'screen': lambda: generate_screen(folder, m),
            'envelope_display': lambda: display_unit(True),
            'envelope_screen': lambda: generate_screen(folder, envelope_view(m)),
            'fx_object': lambda: generate_fx_object(folder, m, benchmark=True, idle='idle' in services,
                                                    l2_data=l2_loader.DATA_SERVICE in services),
            'registration': lambda: generate_registration(folder, m, memory),
            'control': lambda: generate_control(folder, m),
            'sample_voice': lambda: generate_sample_voice(folder, m, benchmark=True),
            'player_object': lambda: generate_player_object(folder, m),
            'record': lambda: records.generate(folder, m, sweep)}[step]()
    return boundary.internal_includes(source, platform)


def compile_collection(directory, toolchain, compiler, profile, machines, definitions, version, profiling=True,
                       sweep=False, mix=False, loadable_root=xymod.DEFAULT_ROOT, loadable_preload=False,
                       loadable_disagree=None, loadable_heap_budget=None, loadable_drop=None,
                       loadable_leave=None):
    """Compile every machine and link those that fit (linked_machines), labelled with the
    release version; return the module bytes, report and patched profile. With `mix` the
    diagnostic runner ends with the mixed workload (tooling/benchmark.py mix_unit); without
    it the runner is compiled as before. With `loadable_preload` the GUI role places the loaded synths' audio
    parts too, and a profiling build measures them (docs/profiling.md). `loadable_disagree`: a loaded machine
    the GUI role reports wrong, so the processors disagree about it (development). `loadable_heap_budget`: the
    heap the start's mods may take on each processor (None: tooling/loadable/budgets.py's; another only for a stress test,
    development). `loadable_drop`: the first of these board messages is lost (development). `loadable_leave`:
    machines leave memory after this many ms, and what they give back is filled (development)."""
    from . import (
        active_services, check_companion_room, check_l2_services, check_module, check_native_object,
        compile_machine_cxx, execute, in_parallel, l2_loader_step, l2_wide_on, linked_machines,
        module_bytes, no_truncated_relocations, normalize_object, object_owners, one_definition,
        plain_extension_variants, runtime_objects, selected_members, selected_services, service_users,
        stack_usage, validate_panel, write_l2_records
    )
    from .loaded import (  # which compiles with this module
        benchmark_placement, compile_unit, extension_units, link_loaded, machine_parts
    )
    require(type(profiling) is bool and type(sweep) is bool and type(mix) is bool,
            'Profiling, sweep and mix must be booleans')
    require(profiling or not sweep, 'A control sweep needs a profiling build')
    require(profiling or not mix, 'The mixed workload needs a profiling build')
    loaded = loaded_modules(machines)
    require(type(loadable_preload) is bool, 'Preload must be a boolean')
    require(not loadable_preload or loaded, 'Preloading needs a loadable machine')
    require(loadable_disagree is None or any(m.id == loadable_disagree for m in loaded),
            'Only a loadable machine can be made to disagree')
    require(not has_loader(machines) or not lfo_built_in(machines),
            'Four LFOs is part of every build with the startup loader, and its extension only turns it on: package it as a file '
            '(docs/loadable.md#four-lfos)')
    require(not has_loader(machines) or memory_of(profile, config()) != EXPANDED,
            'Loaded synths need full or standard memory, not expanded')
    directory = Path(directory)
    from .artwork import own_artwork
    from ..adapters.display import envelope_view
    for m in machines:
        if own_artwork(m):
            validate_panel(m)
        if view := envelope_view(m):
            validate_panel(view)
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
    engine_records = full_memory.table_addresses(profile)[1]
    sdk_unit = sdk_unit_source(machines, defines, shared_headers(machines),
                               active_services(profile, service_users(machines)), version, chosen_sources, mix=mix,
                               engine_records=engine_records)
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
                                     services, version, chosen_sources, input_features=False, mix=mix,
                                     engine_records=engine_records)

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
    from .. import machine_modules
    modules = machine_modules.selection(built_in(machines))
    units = plan(machines, profile) + [unit for m in loaded if m.kind == 'extension' for unit in extension_units(m)]
    sdk_how = {}
    for name, m, step in units:
        if m is None:
            obj = directory / name
            obj.parent.mkdir(parents=True, exist_ok=True)
            if name in modules:
                continue
            if step == 'loadable':
                # The startup loader, with this build's development options (tooling/loadable/loader_source.py generate).
                kind, _generated, paths, flags = sdk_unit(obj.parent, step)
                sdk_how[name] = (kind, str(loader_source.generate(obj.parent, (), loadable_root, loadable_preload,
                                                                  loadable_disagree, heap_budget=loadable_heap_budget,
                                                                  drop=loadable_drop, leave=loadable_leave)),
                                 paths, flags)
                continue
            sdk_how[name] = (sdk_unit if input_features else plain_sdk_unit)(obj.parent, step)
            if step == 'shared_pool' and loadable_leave:  # with the fill, its own check too
                sdk_how[name] = (*sdk_how[name][:3], (*sdk_how[name][3], '-DOPXY_POOL_CHECK'))

    compiled = {m.id: {} for m in loaded}  # a loaded machine's units, which machine_parts finishes part by part
    inline_seen = {m.id: {} for m in machines}  # each machine runs serially in its own job

    def finished_unit(name, m, step):
        obj = directory / name
        if m is not None and eligible.loaded(m):
            compiled[m.id][name] = compile_unit(directory, gcc, tools, name, m, step)
            return
        if name in modules:
            module, source, _users = modules[name]
            compile_cxx(gcc['cxx'], tools['as'], source, obj, ['sdk/include'], module.flags)
            machine_modules.check_object(read(obj), module.namespace)
        elif m is None:
            build_sdk_unit(gcc, tools, sdk_how[name], obj, sdk_asm)
        else:
            build_unit(obj, m, step)
        # Disable string pooling so the browser linker places sections exactly as GNU ld does.
        obj.write_bytes(normalize_object(read(obj)) if m is None else finish_machine_object(read(obj), m, step, inline_seen[m.id]))
        no_truncated_relocations(tools, obj, name)

    in_parallel([*([u for u in units if u[1] is m] for m in [*built_in(machines), *loaded]), *([u] for u in units if u[1] is None)],
                lambda unit: finished_unit(*unit))
    parts, outside = {}, []
    for m in loaded:
        try:
            parts[m.id] = machine_parts(directory, gcc, tools, units, m, compiled[m.id])
        except ValueError as error:  # every loaded machine's, so one build names them all
            outside.append(str(error))
    require(not outside, '\n'.join(outside))
    for m in built_in(machines):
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
    runtime_members = runtime_objects(directory, gcc, tools, base_plan(machines, profile), definitions)
    if loader_on:
        write_l2_records(directory, tools, [], l2_wide_on(profile, machines))   # the first link's empty table
    available_members = runtime_members
    linked = linked_machines(directory, tools, profile, machines, definitions, runtime_members)
    runtime_members = selected_members(directory, linked, profile, available_members)
    placement = place_audio_code(directory, tools, profile, machines, linked, definitions, runtime_members) if placing else None
    # Both on: the on-chip loader's records are finalized from the placed link and linked again with its script, so
    # the placement stands and the blobs name the code where the placed link put it (l2_loader_step).
    loader = (l2_loader_step(directory, tools, profile, definitions, machines, linked, runtime_members,
                             **({'script': directory / PLACED_SCRIPT, 'chosen_extensions': extensions_of(linked)}
                                if placing else {}))
              if loader_on else None)
    module, sizes, patch_profile, hooks, stack, usage = check_module(directory, tools, profile, linked, profiling,
                                                                   runtime_members)
    if benchmark.probe_manifest():
        require(all(m in linked for m in machines if benchmark.fixed_runs(m)), 'Fixed drum probe missing from link')
    linked_services = active_services(profile, service_users(linked))
    symbols, summaries, loading = elf32(read(directory / 'module.elf'))[1], {}, {}
    if has_loader(linked):
        exports = [symbols[name]['value'] for name in loader_source.export_symbols(linked_services)]
        summaries = link_loaded(directory, tools, linked, parts)
        _pools, taken = loader_source.base_numbers(linked, rules=profile['identities'])
        loading = dict(folder=loader_source.folder_of(loadable_root),
                       **({'base': True} if is_loader_base(linked) else {}),
                       **({'link_address': part_link.SYNTHETIC_LINK_ADDRESS} if summaries else {}),
                       **({'preload': True} if loadable_preload else {}),
                       abi=[xymod.ABI_MAJOR, xymod.ABI_MINOR],
                       l2=l2_loader.SERVICE in linked_services,
                       capabilities=list(xymod.CAPABILITIES),
                       built_rows=loader_source.records_space_bytes(len(built_in(linked)))[0],
                       taken=dict(zip(loader_source.TAKEN_POOLS, loader_source.taken_words(taken))),
                       reserved=dict(zip(loader_source.TAKEN_POOLS, loader_source.taken_words(
                           loader_source.reserved_numbers(rules=profile['identities'])))),
                       exports=dict(zip(xymod.EXPORT_NAMES, exports)),
                       order=list(summaries), machines=summaries)
    if stage := local_platform.ACTIVE.get():
        stage.verify()
    require(provenance(machines) == before, 'Sources changed during compilation')
    report = dict(schema=1, target=TARGET, **local_platform.evidence(), status='experimental-unqualified', sources=before,
                  host=host_platform(), tools=host_pins('tools')[0], compiler=host_pins('compiler')[0],
                  cxx_flags=[*CXX_FLAGS, *defines], profiling=profiling,
                  benchmark_cases=benchmark.cases(linked, sweep, mix, loader_on, loadable_preload),
                  **({'benchmark_sweep': True} if sweep else {}), **({'benchmark_mix': True} if mix else {}),
                  **({'benchmark_placement': benchmark_placement(symbols, linked, summaries, loadable_preload)}
                     if profiling and loading else {}),
                  sizes=sizes, memory=usage, module_bytes=module_bytes(profile), audio_stack_bytes=stack,
                  reserved_bytes=profile['reserved_bytes'],
                  module_sha256=sha(module), elf_sha256=sha(read(directory / 'module.elf')), hooks=hooks,
                  objects=object_owners(linked, profile, runtime_members), patches=patch_profile['patches'],
                  linked=[m.id for m in linked],
                  services=sorted(linked_services), device_operations=False,
                  hardware_tested=False, cpu_timing_measured=False)
    from ..memory import library_bytes
    from .objects import object_memory
    shared = library_bytes(report['objects'], lambda name: sum(object_memory(read(directory / name))))
    if any(shared.values()):
        report['shared_library_bytes'] = shared  # Already part of memory.sdk. Never add it to the span.
    if memory in (EXPANDED, FULL):
        report['module_memory'] = memory  # reserved_bytes names its size; 'memory' is each owner's share
    if available_members:
        report['runtime'] = available_members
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
    if loading:
        report['loadable'] = loading
    save_json(directory / 'compile-report.json', report)
    return bytes(module), report, patch_profile
