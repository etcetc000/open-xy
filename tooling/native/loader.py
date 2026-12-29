"""Open-XY native / loader."""
import functools
import shutil
from pathlib import Path
from .. import l2_escape, l2_hot, l2_loader, object_cache, runtime
from ..firmware import active_services
from ..formats import elf32, require
from ..memory import EXPANDED, memory_profile
from ..pipeline import child, document, execute, read, save_json
from .compile import compiler_paths
from .jobs import in_folders
from .layout import GRAYSCALE
from .objects import normalize_object, selected_members
from .settings import extensions_of, subset
from .units import (
    base_plan, build_sdk_unit, built_in, has_loader, lfo_built_in, sdk_unit_defines, sdk_unit_source, shared_headers,
    unit_sources
)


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
    from . import active_services, service_users
    services = active_services(profile, service_users(machines))
    if l2_loader.WIDE_SERVICE not in services:
        return False
    return l2_loader.DATA if l2_loader.DATA_SERVICE in services else True


def write_l2_records(directory, tools, blobs, wide=False):
    """The l2_loader capability's records unit (tooling/l2_loader.py records_text) for `blobs`, assembled."""
    from . import execute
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
    from . import execute
    directory = Path(directory)
    runtime_members = selected_members(directory, machines, profile, runtime_members)
    names = [name for name, _m, _step in base_plan(machines, profile)] + [runtime.object_name(m) for m in runtime_members]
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


def l2_loader_plans(directory, tools, profile, machines, runtime_members, name='module'):
    """Every served machine's plan and its table verdicts, from the linked module: ({owner: plan}, [left],
    {site: verdict}). A browser kit carries those of its export's whole collection (tooling/browser_kit.py)."""
    served = l2_loader.served(built_in(machines), has_loader(machines))

    def analysis():
        program, view, code, _symbols = l2_loader_view(directory, tools, profile, machines, runtime_members, name)
        found, left = l2_loader.plans(program, served)
        for p in found.values():
            l2_loader.dispatch(p, view, code)      # every switch's targets before any proof follows a call into one
        proven = {}
        for p in found.values():
            proven.update(l2_loader.verdicts(p, view, code))
        return found, left, proven
    return object_cache.remembered(loader_facts('plans', tools, profile, served, runtime_members), directory,
                                   loader_reads(directory, profile, machines, runtime_members, name), analysis)


def loader_reads(directory, profile, machines, runtime_members, name='module'):
    """The files of `directory` l2_loader_view reads for the link `name`: its objects, the assembly beside them and
    the linked module and map."""
    directory = Path(directory)
    runtime_members = selected_members(directory, machines, profile, runtime_members)
    names = [n for n, _m, _step in base_plan(machines, profile)] + [runtime.object_name(m) for m in runtime_members]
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
    served = l2_loader.served(built_in(linked), has_loader(linked))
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
    from . import link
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
    from .. import full_memory
    record = l2_loader.report(blobs, left_now, l2_loader.records_bytes(blobs, wide), at, wide,
                              ring=full_memory.ring_home(profile))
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
    {'plans', 'left', 'verdicts'}, default replacements, objects by switch)."""
    from . import active_services, configuration, package_collection, package_loadable_base, service_users
    directory, package = Path(directory), Path(package)
    shutil.copytree(package / 'analysis', directory, dirs_exist_ok=True)
    gcc = compiler_paths(compiler)
    active = active_services(profile, service_users(machines))
    services = (active - {l2_loader.WIDE_SERVICE, l2_loader.DATA_SERVICE}) | {l2_loader.SERVICE}
    source = sdk_unit_source(machines, sdk_unit_defines(profile, machines),
                             shared_headers(machines), services, version,
                             unit_sources(machines, profile))
    # Leave the package's loader in place for every proof link. Its benchmark and effects import it.
    base = directory.parent / 'plain-sdk'
    base.mkdir()
    objects, plain, data_objects = {}, {}, {}
    # Registration calls the warm-start hook only with the loader on. Preserve both input-overlay
    # variants when the kit offers them, including for recovery of a build with the loader off.
    startup = {}
    for name, features in [('sdk/startup.o', None)] + (
            [('sdk/plain/startup.o', False)] if 'input_overlay' in active else []):
        startup[name] = read(directory / name)
        without = sdk_unit_source(machines, sdk_unit_defines(profile, machines), shared_headers(machines),
                                  services - {l2_loader.SERVICE}, version, unit_sources(machines, profile),
                                  input_features=features)
        obj = base / name
        obj.parent.mkdir(parents=True, exist_ok=True)
        build_sdk_unit(gcc, tools, without(obj.parent, 'startup'), obj)
        plain[name] = normalize_object(read(obj))
    if l2_loader.DATA_SERVICE in active:
        for name in ('sdk/l2_loader.o', 'sdk/benchmark.o'):
            data_objects[name] = read(directory / name)
        benchmark = base / 'benchmark.o'
        build_sdk_unit(gcc, tools, source(base, 'benchmark'), benchmark)
        plain['sdk/benchmark.o'] = normalize_object(read(benchmark))
    for unit in ('l2_loader', 'l2_loader_hooks'):
        obj = base / (unit + '.o')
        build_sdk_unit(gcc, tools, source(obj.parent, unit), obj)
        obj.write_bytes(normalize_object(read(obj)))
        objects['sdk/' + unit + '.o'] = read(obj)
    report = document(package / 'analysis/compile-report.json')
    runtime_members = report.get('runtime', [])
    linked = subset(machines, [m for m in machines if m.id in report['linked']])
    plans, left, verdicts = l2_loader_plans(directory, tools, profile, linked, runtime_members)
    left = {x['owner']: x['reason'] for x in left}
    definitions = configuration(package_collection(package), loader_base=package_loadable_base(package))[2]
    from ..catalog import OFFICIAL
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
    if data_objects:
        fx_dir = directory.parent / 'plain-fx'
        effects = plain_effects(directory, fx_dir, machines, profile, active, gcc, tools, data_objects)
        if effects:
            plain.update(effects)
            verdicts.update(l2_loader_replaced(
                directory, fx_dir, tools, profile, definitions, machines,
                [m for m in machines if m.id in report['linked']], core, runtime_members, plans,
                'plainfx', 'its buffer lookup changes the code the on-chip loader moves'))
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
    # Never let a browser selection without CPU address the L1 restore
    # intervals. Keep its normal-memory object as the default. The existing
    # wide/data switches supply the fast unit only alongside fast_memory.
    if wide and lfo_built_in(machines) and {'fast_memory', 'multi_lfo'} <= active:
        name = 'sdk/multi_lfo_audio.o'
        fast = data_objects if l2_loader.DATA_SERVICE in active else wide_objects
        fast[name] = read(directory / name)
        normal = sdk_unit_source(machines, sdk_unit_defines(profile, machines), shared_headers(machines),
                                 services, version, unit_sources(machines, profile))
        obj = base / 'multi_lfo_audio.o'
        build_sdk_unit(gcc, tools, normal(base, 'multi_lfo_audio'), obj)
        plain[name] = normalize_object(read(obj))
    switches = {l2_loader.SERVICE: startup, l2_loader.WIDE_SERVICE: wide_objects,
                l2_loader.DATA_SERVICE: data_objects}
    return objects, dict(plans=plans, left=left, verdicts=verdicts), plain, switches


def plain_effects(directory, work, machines, profile, active, gcc, tools, data_objects):
    """Keep the native buffered effects for the data switch and build the stock-scratch alternatives."""
    from . import adapter_source, compile_machine_cxx, hot_code_offered, no_truncated_relocations, variant_inline
    units = base_plan(machines, profile)
    buffered = [(name, m) for name, m, step in units
                if step == 'fx_object' and m.definition['resources'].get('bufferBytes')]
    if not buffered:
        return {}
    original = {name: read(directory / name) for name, m, _ in units if m and (directory / name).is_file()}
    finish = variant_inline(original, units)
    offered = hot_code_offered(machines, profile)
    plain = {}
    for name, m in buffered:
        data_objects[name] = original[name]
        for enabled in (True, False):
            obj = work / name
            obj.parent.mkdir(parents=True, exist_ok=True)
            services = active if enabled else active - {l2_loader.DATA_SERVICE}
            source = adapter_source(obj.parent, m, 'fx_object', False, services)
            compile_machine_cxx(gcc, tools, m, str(source), obj, offered)
            obj.write_bytes(finish(read(obj), name, m, 'fx_object', enabled))
            no_truncated_relocations(tools, obj, name)
            if enabled:
                require(read(obj) == original[name], f'{name}: effect rebuild differs from the native object')
        plain[name] = read(obj)
    return plain


def proof_extensions(machines):
    """The native benchmark and effect units import the data loader even in a single-machine proof link."""
    return tuple(e for e in extensions_of(machines) if l2_loader.DATA_SERVICE in e.capabilities)


def l2_loader_alone(tools, profile, definitions, machines, core, runtime_members, folder, _index, m):
    """l2_loader_kit's link of machine `m`, which the package does not link, in `folder` (an in_folders job): beside
    the official machines when it fits there, otherwise on its own, as the package checked it fits (linked_machines);
    its l2_loader_plans."""
    from . import link
    chosen = core + [m]
    required = proof_extensions(machines)
    if link(folder, tools, profile, definitions, machines, chosen, 'l2alone', runtime_members, required) is not None:
        chosen = [m]
        overflow = link(folder, tools, profile, definitions, machines, chosen, 'l2alone', runtime_members, required)
        require(overflow is None, f'{m.id} exceeds the shared module memory on its own, ' + str(overflow))
    return l2_loader_plans(folder, tools, profile, subset(machines, chosen, required), runtime_members, 'l2alone')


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
    from . import link
    name = f'l2{label}{n}'
    required = proof_extensions(machines)
    overflow = link(folder, tools, larger, definitions, machines, chosen, name, runtime_members, required)
    require(overflow is None, f'The {label} units do not fit their machines, ' + str(overflow))
    linked = subset(machines, chosen, required)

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
