"""Export a self-contained browser builder from a freshly verified native build.

Published kits come from the release host after release verification;
--personal exports one for your own collection on any pinned host. The
delivered HTML needs neither Python nor a server.
Object ownership comes from the native build; presentation from machine.json.
"""
from concurrent.futures import ThreadPoolExecutor
import argparse
import base64
import json
import re
import shutil
from pathlib import Path
import subprocess
import sys
import tempfile

from .adapters import aux_preset_files, catalog_entry, preset_path
from .catalog import commit_date, official
from .definitions import KIT_CONTROLS_SDK, control_positions, paged, shift_words, synth_shift
from .formats import require, sha
from .machines import FIXED_NUMBERS, check_request, site_reserved
from .pipeline import (ROOT, add_overwrite_argument, child, document, fresh_output, read, require_release_host,
                       resolve_toolchain, tool_paths)
from . import checks, extensions, full_memory, hot_code, kit_reuse, l2_loader, native, package_preview, preview, rom_float, screen, voice_heap
from .loadable import budgets, loader_source, verifier, xymod


def notices(machines, runtime=False):
    texts = ['OP-XY SDK modules\n\n' + read(ROOT / 'LICENSE').decode('utf-8')]
    if runtime:
        texts.append(read(ROOT / 'sdk/platform/blackfin/runtime.LICENSE').decode('utf-8'))
    for m in machines:
        for name in ('LICENSE', 'vendor/LICENSE'):
            license_file = child(m.root, name)
            if license_file.is_file():
                texts.append(m.name + ' (' + name + ')\n\n' + read(license_file).decode('utf-8'))
    return '\n\n'.join(texts)


def catalog_sources(machines, personal, entries=None):
    """The release of each catalog machine (or extension) at its pinned commit, by ID. A
    published kit holds reviewed ones only: those. A personal kit may hold any folder."""
    from .catalog import load, pinned
    entries = load() if entries is None else entries
    # Each folder's git state, side by side (a few short git reads per folder).
    with ThreadPoolExecutor(max_workers=8) as pool:
        held = list(pool.map(lambda m: pinned(m, entries), machines))
    sources = {m.id: next(e for e in entries if e['id'] == m.id) for m, at in zip(machines, held) if at}
    require(personal or all(m.id in sources for m in machines),
            'A published kit holds catalog machines and extensions at their pinned commits '
            '(sdk.py catalog fetch); build other folders into a --personal kit')
    return sources


def sdk_extension(e):
    """Whether an extension is one of the SDK's own (extensions/ of this checkout, such as cpu),
    which ships with the SDK rather than through the catalog: its folder is tracked by this
    checkout's git and unchanged from HEAD (a release is a published checkout, sdk.py release)."""
    if e.root.parent != (ROOT / 'extensions').resolve():
        return False
    folder = 'extensions/' + e.root.name
    try:
        git = lambda *a: subprocess.run(['git', *a], cwd=ROOT, capture_output=True, text=True, check=True).stdout
        return bool(git('ls-files', '--', folder + '/extension.json').strip()) and \
            not git('status', '--porcelain', '--ignored', '--', folder).strip()
    except (OSError, subprocess.CalledProcessError):
        return False


def extension_origins(extensions_, personal):
    """Each extension's origin, as for machines: official (Open-XY's own, catalog.
    OFFICIAL_EXTENSIONS, or the SDK's own), catalog (a community release) or personal (any
    other folder). A published kit holds none for developers alone (extensions.development_capabilities)."""
    from .catalog import load_extensions
    development = sorted({c for e in extensions_ for c in e.capabilities} & set(extensions.development_capabilities()))
    require(personal or not development, 'A published kit holds no developer capability; build with sdk.py build: ' +
            ', '.join(development))
    own = {e.id for e in extensions_ if sdk_extension(e)}
    sources = catalog_sources([e for e in extensions_ if e.id not in own], personal, load_extensions())
    return {e.id: 'official' if e.id in own else 'personal' if e.id not in sources
            else 'official' if official(sources[e.id]) else 'catalog' for e in extensions_}


def kit_presets(m):
    """The machine's own presets as the builder installs them (builder/core.mjs presetFiles).
    The builder doesn't install a sample engine's own samples (SDK 1.10) yet, so a kit keeps
    each preset without its sample regions and leaves the samples out: such a preset opens
    with no sample loaded, as before the machine shipped samples. sdk.py build installs the
    samples and the presets as they are."""
    presets = m.presets or {}
    emptied = sorted(name for name, preset in presets.items() if m.kind == 'sample' and preset['regions'])
    if emptied:
        print(f'{m.id}: the kit leaves out its own samples; its presets {", ".join(emptied)} load no sample in '
              'the builder (sdk.py build installs them)', file=sys.stderr)
    return {name: dict(preset, regions=[]) if name in emptied else preset for name, preset in presets.items()}


def kit_preview(definition, sdk=(1, 0)):
    """A drum kit's models, their groups, whether its keys hold pan, level and pad mix,
    whether its Shift row sets their volume and random (SDK 1.23) and whether its screen
    is told the selected key (a kit declaring SDK 1.23 or later)."""
    resources = definition['resources']
    kit = dict(models=resources['modelCount'], padMix=bool(resources.get('padMix', 0)))
    for key in ('padVolume', 'padRandom'):
        if resources.get(key, 0):
            kit[key] = True
    if tuple(sdk) >= KIT_CONTROLS_SDK:
        kit['selectedKey'] = True
    if resources.get('modelGroups'):
        kit['groups'] = [dict(label=g['label'], count=g['count']) for g in resources['modelGroups']]
    return kit


def machine_controls(m):
    """The labels of a machine's controls, the page position each is on and whether a press pages: what the builder
    lists and lays out, for a machine in a kit (machine_entry) or in its own file (tooling/package_preview.py)."""
    return dict(controls=[p['label'] for p in m.definition['parameters']],
                positions=control_positions(m.definition), pages=paged(m.definition))


def machine_preview(m, output, preview_cxx, *, grayscale=True):
    """The builder's browser preview of a machine (the kit's `preview`), its module built in output/preview-<id>; None
    for one without (preview.previewed). Without `grayscale`, a grayscale design's own module is left out: a machine
    in its own file shows the one screen its file carries (tooling/package_preview.py)."""
    if not preview.previewed(m):
        return None
    # macOS can spell the temporary parent /var while fresh_output creates
    # the preview under /private/var. Keep the path the build authenticated.
    preview_dir = preview.build(preview_cxx, m, output / ('preview-' + m.id))
    preview.preview_bundle(preview_dir, require_reference=True)
    wasm = read(preview_dir / 'engine.wasm')
    built = dict(wasm=base64.b64encode(wasm).decode('ascii'), sha256=sha(wasm),
                 graphics=preview.graphics_metadata(m),
                 defaults=[round(p['default'] * 0x7fffffff) for p in m.definition['parameters']])
    # A grayscale design with its own display headers (SDK 1.45): its preview runs its own display code, which the
    # builder shows under the design's artwork (core.previewModule).
    if grayscale and m.grayscale_include:
        with tempfile.TemporaryDirectory(prefix='opxy-grayscale-preview-') as work:
            grey = native.machine_copy(m, Path(work).resolve() / 'machine' / m.id, True)
            grey_dir = preview.build(preview_cxx, grey, output / ('preview-' + m.id + '-grayscale'))
            preview.preview_bundle(grey_dir, require_reference=True)
            data = read(grey_dir / 'engine.wasm')
        built['grayscale'] = dict(wasm=base64.b64encode(data).decode('ascii'), sha256=sha(data))
    # A synth's Shift row (SDK 1.13): the eight words its preview renders after the controls.
    if synth_shift(m.definition):
        built['shift'] = shift_words(m.definition)
    # A drum kit: what its keys choose from, for the builder's audition and default frame
    # (builder/core.mjs kitKey). Each key's model and controls come from the module.
    if m.kind == 'drum':
        built['kit'] = kit_preview(m.definition, m.sdk)
    # A note player's page (SDK 1.26): silent, its keys run the player (builder/app.mjs).
    if m.kind == 'player':
        built['player'] = True
    return built


def machine_entry(m, profile, sources, output, preview_cxx):
    """A machine as the kit lists it for the builder."""
    # The numbers it asks for, null where it leaves them to the layout; the builder
    # numbers each selection (core.mjs assignNumbers).
    requested = check_request(profile['identities'], m.kind, m.requested or m.identity)
    entry = dict(id=m.id, name=m.name, kind=m.kind, prefix=m.prefix, description=m.description,
                 identity=requested, **machine_controls(m))
    # The builder's name for it where machine.json gives one (SDK 1.32); `name` is the OP-XY's.
    if m.title and m.title != m.name:
        entry['title'] = m.title
    if m.sdk[0] == 2:
        entry['role'] = m.manifest_kind
    entry['catalog'] = catalog_entry(m)
    # Where the machine comes from, for the builder to show (core.mjs validOrigin): a
    # catalog machine is Open-XY's own only when maintainers list it (catalog.OFFICIAL).
    entry['origin'] = ('personal' if m.id not in sources
                       else 'official' if official(sources[m.id]) else 'catalog')
    if m.id in sources:
        entry['source'] = {key: sources[m.id][key] for key in ('repository', 'tag', 'commit', 'maintainer')}
        # When its release was made, for the builder's newest-first sort (core.mjs machineUpdated).
        entry['updated'] = commit_date(m)
        if 'cpu' in sources[m.id]:
            entry['cpu'] = sources[m.id]['cpu']
        # The catalog's words for browsing it in the builder (catalog.KEYWORDS).
        if 'keywords' in sources[m.id]:
            entry['keywords'] = list(sources[m.id]['keywords'])
    uses = sorted(set(native.service_users([m])) - {m.kind, 'extension'})
    if uses:
        entry['features'] = uses
    entry['presetDefaults'] = m.preset_defaults
    # A machine that takes over aux tracks: its preset files, which the builder installs as they are.
    aux_presets = aux_preset_files(m)
    if aux_presets:
        entry['auxPresets'] = {path: data.decode('utf-8') for path, data in aux_presets.items()}
    # An aux machine is never an instrument, so it has no instrument presets (core.mjs presetPath).
    presets = kit_presets(m) if preset_path(m) else None
    if presets:
        entry['presets'] = presets
    if m.icon:
        entry['icon'] = m.icon
    if m.display != 'stock':
        entry['artwork'] = native.page_artwork(m).decode('utf-8')
        if m.grayscale:
            entry['grayscaleArtwork'] = read(m.root / m.grayscale).decode('utf-8')
            # A design with its own display headers (SDK 1.45): the builder links its units (kit.graphicsObjects)
            # whenever it uses this artwork, and keeps the artwork's bindings, not their origins.
            if m.grayscale_include:
                entry['grayscaleCode'] = True
        entry['asset'] = m.native_name + '.svg'
        entry['guiPageBytes'] = budgets.machine_gui_bytes(m)
        # A whole-screen canvas: its display file has no stock header (core.mjs buildAssets).
        if m.definition['resources'].get('display', {}).get('fullCanvas'):
            entry['fullCanvas'] = 1
    built = machine_preview(m, output, preview_cxx)
    if built is not None:
        entry['preview'] = built
    # A synth with a Shift row: its own presets keep the row in sample-less regions
    # (builder/core.mjs presetFiles).
    if m.kind == 'synth' and synth_shift(m.definition):
        entry['shiftRow'] = True
    # A synth with heap voices (SDK 1.19): the stock heap it reserves at boot with standard
    # memory. The experimental larger layout shrinks that heap and keeps the voices in module
    # memory instead (kit.layoutObjects, core.mjs memoryKit); one without them is refused with that
    # layout (core.mjs linkKit).
    if voice_heap.on_heap(m):
        entry['heapVoices'] = voice_heap.arena_bytes(m)
    return entry


def layout_objects(output, tools, compiler, profile, machines, objects, sweep, work):
    """kit.layoutObjects: {'expanded': objects} the builder's experimental larger layout links in place
    of the native build's, by name (builder/core.mjs memoryKit): each synth's units whose voices that
    layout keeps in module memory rather than the stock heap (native.layout_objects, voice_heap.py).
    None for a kit without any. The objects are also written under objects/layouts/expanded/ for the
    GNU ld reference links (tools/check_browser_kit.mjs). They are built in `work`, a folder the caller
    keeps: the on-chip loader's export reads their assembly there (native.l2_loader_layout)."""
    if 'experimental_memory' not in profile or not any(voice_heap.moves(m) for m in machines):
        return None
    require(compiler is not None, 'A kit with heap voices needs the compiler to build them for the larger layout')
    owners = native.object_owners(machines, profile)
    built = native.layout_objects(Path(work), tools, compiler, profile, machines, objects, sweep)
    entries = []
    for name, data in built.items():
        destination = child(output / 'objects/layouts', 'expanded/' + name)
        destination.parent.mkdir(parents=True, exist_ok=True)
        destination.write_bytes(data)
        entries.append(dict(name=name, owner=owners[name], bytes=base64.b64encode(data).decode('ascii'), sha256=sha(data)))
    return dict(expanded=entries)


def graphics_objects(output, tools, compiler, profile, machines, objects, sweep, work, layout=()):
    """kit.graphicsObjects: {'grayscale': objects} the builder links in place of the native build's, by name, for a
    machine set to grayscale whose grayscale design carries its own display headers (native.graphics_objects,
    builder/core.mjs graphicsKit). None for a kit without any. Also written under objects/graphics/grayscale/, and
    built in `work`, a folder the caller keeps: the on-chip loader's export reads their assembly there
    (native.l2_loader_graphics). `layout`: the names of the units the larger layout replaces (layout_objects), which a
    design's headers may not change: the builder has no unit for both choices at once."""
    if not any(getattr(m, 'grayscale_include', None) for m in machines):
        return None
    require(compiler is not None, 'A kit with a grayscale design carrying its own headers needs the compiler to build it')
    owners = native.object_owners(machines, profile)
    built = native.graphics_objects(Path(work), tools, compiler, profile, machines, objects, sweep)
    both = sorted(set(built) & set(layout))
    require(not both, "A grayscale design's headers change units the larger memory layout also replaces (heap voices), "
                      'so no unit serves both choices: keep its headers to display code, out of ' + ', '.join(both))
    entries = []
    for name, data in built.items():
        destination = child(output / 'objects/graphics', native.GRAYSCALE + '/' + name)
        destination.parent.mkdir(parents=True, exist_ok=True)
        destination.write_bytes(data)
        entries.append(dict(name=name, owner=owners[name], bytes=base64.b64encode(data).decode('ascii'), sha256=sha(data)))
    return {native.GRAYSCALE: entries} if entries else None


def loader_objects(package, tools, compiler, profile, machines, objects, object_dir, layout_dir, graphics_dir=None):
    """The on-chip loader (a switch, l2_loader) in a kit: carried off; its units and every machine's plan let the
    builder turn it on (builder/core.mjs linkKit). Inserts its units into `objects` (the kit's, in link order) where a
    native build with it on links them (native.sdk_plan, loader_position) and returns (kit.l2 or None,
    kit.switchUnits). `layout_dir`: the larger layout's units with their assembly (layout_objects), or None;
    `graphics_dir` the grayscale designs' own (graphics_objects), or None."""
    declared = {c for e in native.extensions_of(machines) for c in e.capabilities}
    if 'l2_loader' not in declared:
        return None, {}
    switch_units = {}
    with tempfile.TemporaryDirectory(prefix='kit-l2-') as scratch:
        units, l2, plain, switches = native.l2_loader_kit(
            package, Path(scratch) / 'analysis', tools, compiler, profile, machines, native.package_version(package),
            wide=l2_loader.WIDE_SERVICE in declared, layout_dir=layout_dir, graphics_dir=graphics_dir)
    # Each switch replaces its default objects in place when selected (core.mjs linkModule).
    for service, variants in switches.items():
        for name, data in variants.items():
            destination = child(object_dir / 'switch-units', service + '/' + name)
            destination.parent.mkdir(parents=True, exist_ok=True)
            destination.write_bytes(data)
            switch_units.setdefault(service, []).append(
                dict(name=name, bytes=base64.b64encode(data).decode('ascii'), sha256=sha(data)))
    for entry in objects:
        if entry['name'] in plain:
            data = plain[entry['name']]
            child(object_dir, entry['name']).write_bytes(data)
            entry.update(bytes=base64.b64encode(data).decode('ascii'), sha256=sha(data))
    # A package built with the loader on lists its units already, built at its own settings (l2_wide's too):
    # the kit carries the ones built as above instead, where a package with it off would put them.
    objects[:] = [o for o in objects if o['name'] not in units]
    at = loader_position(objects)
    for name, data in units.items():
        destination = child(object_dir, name)
        destination.write_bytes(data)
        objects.insert(at, dict(name=name, owner=None, bytes=base64.b64encode(data).decode('ascii'), sha256=sha(data),
                                service='l2_loader'))
        at += 1
    return l2, switch_units


def full_memory_objects(tools, compiler, profile, machines, objects, object_dir):
    """Compile the full-memory unified-pool SDK units for a browser kit (tagged service='full_memory'
    so standard and expanded links ignore them) and insert them at loader_position."""
    if compiler is None or not (ROOT / full_memory.PROFILE).is_file():
        return None
    full_map = full_memory.load_map()
    if full_map.get('stock_sha256') != profile.get('stock_sha256'):
        return None
    gcc = native.compiler_paths(compiler)
    defines = native.sdk_unit_defines(profile, machines)
    sdk_asm = native.sdk_assembler_flags(defines)
    services = native.active_services(profile, native.service_users(machines)) | {full_memory.SERVICE}
    source = native.sdk_unit_source(machines, defines, native.shared_headers(machines), services,
                                    native.startup_label.release_version())
    built = {}
    with tempfile.TemporaryDirectory(prefix='kit-fullmem-') as scratch:
        scratch = Path(scratch)
        for step in full_memory.UNITS:
            obj = scratch / 'sdk' / (step + '.o')
            obj.parent.mkdir(parents=True, exist_ok=True)
            native.build_sdk_unit(gcc, tools, source(obj.parent, step), obj, sdk_asm)
            obj.write_bytes(native.normalize_object(read(obj)))
            native.no_truncated_relocations(tools, obj, 'sdk/' + step + '.o')
            built['sdk/' + step + '.o'] = read(obj)
    objects[:] = [o for o in objects if o['name'] not in built]
    at = loader_position(objects)
    for name, data in built.items():
        destination = child(object_dir, name)
        destination.write_bytes(data)
        objects.insert(at, dict(name=name, owner=None, bytes=base64.b64encode(data).decode('ascii'), sha256=sha(data),
                                service=full_memory.SERVICE))
        at += 1
    return full_map


def loader_position(objects):
    """Where the on-chip loader's units go among a kit's objects (each a dict in link order), as native.sdk_plan
    links them with it on: before the first linked extension's object (marked `extension`) or arithmetic runtime
    member (marked `runtime`), else last. By mark, never by name: the SDK's own extension units
    (sdk/extension_runtime.o and the like) are SDK units the loader follows."""
    return next((i for i, o in enumerate(objects) if o.get('extension') is not None or o.get('runtime')), len(objects))


def refuse_adapter_capabilities(extensions_):
    """A browser kit's objects are compiled once for every selection, so it cannot carry a capability
    that changes every machine's generated code (extensions.adapter_capabilities: idle). Every other
    capability it carries: image edits, and SDK units it links with the capability
    (docs/builder.md#capabilities)."""
    adapters = sorted({c for e in extensions_ for c in e.capabilities} & set(extensions.adapter_capabilities()))
    require(not adapters, "These capabilities change every machine's generated code, so a browser kit cannot carry "
                          'them; build with sdk.py build, or leave them out of the extension: ' + ', '.join(adapters))


def unit_sources(output, tools, compiler, profile, machines, objects):
    """kit.unitSources: for each unit capability the kit's extensions carry (fast_helpers), each
    value's objects of the units it chooses the source of, which the builder links in place of
    the native build's (builder/core.mjs linkKit). The value the native build chose must give
    its own objects back. The objects are also written under objects/unit-sources/<capability>/
    <value>/ for the GNU ld reference links (tools/check_browser_kit.mjs)."""
    if not any(c in extensions.unit_capabilities() for e in native.extensions_of(machines) for c in e.capabilities):
        return {}
    require(compiler is not None, 'A kit with a unit capability needs the compiler to build its other sources')
    built = native.unit_sources(machines, profile)
    sources = {}
    with tempfile.TemporaryDirectory(prefix='opxy-unit-sources-') as work:
        variants = native.unit_variants(Path(work), tools, compiler, profile, machines)
    for capability, values in variants.items():
        for value, units in values.items():
            for name, data in units.items():
                chosen = built.get(name.removeprefix('sdk/').removesuffix('.o'))
                require(name in objects, f'{capability}: the native build has no {name}')
                if (chosen is not None) == (value == 1):
                    require(objects[name] == data, f"{capability} {value}: {name} differs from the native build's")
                destination = child(output / 'objects/unit-sources', f'{capability}/{value}/{name}')
                destination.parent.mkdir(parents=True, exist_ok=True)
                destination.write_bytes(data)
                sources.setdefault(capability, {}).setdefault(str(value), []).append(
                    dict(name=name, bytes=base64.b64encode(data).decode('ascii'), sha256=sha(data)))
    return sources


def export(package, output, tools, preview_cxx='clang++', *, stock_catalog, personal=False, compiler=None,
           packages_dir=None):
    loader_base = native.package_loadable_base(package)
    require(packages_dir is None or loader_base, 'Packaged loadable machines require a --loader-base kit')
    profile, machines, definitions = native.configuration(native.package_collection(package, for_builder=True),
                                                          loader_base=loader_base)
    require(not any(m.definition['resources'].get('stockVoice') for m in machines),
            'Experimental stockVoice needs a native build. Browser kits do not carry the M2 page.')
    refuse_adapter_capabilities(native.extensions_of(machines))
    # A kit carries the reviewed profile; the builder derives its experimental memory itself.
    require(native.package_memory(package) == native.STANDARD, 'Export a kit from a standard-memory package')
    sources = catalog_sources(machines, personal)
    require(sha(stock_catalog) == profile['stock_catalog_sha256'], 'Stock catalog hash mismatch')
    runtime_members = document(package / 'analysis/compile-report.json').get('runtime', [])
    owners, services = native.object_owners(machines, profile, runtime_members), native.object_services(machines, profile)
    runtime_names = {native.runtime.object_name(member) for member in runtime_members}
    # Each machine's entry (and its preview, built in its own folder) side by side, in collection order.
    with ThreadPoolExecutor(max_workers=native.build_jobs()) as pool:
        kit_machines = list(pool.map(lambda m: machine_entry(m, profile, sources, output, preview_cxx), machines))
    # The native build's own objects, in its link order.
    object_dir = output / 'objects'
    object_dir.mkdir()
    objects = []
    extension_objects = {'sdk/extension_' + e.id + '.o': e.id for e in native.extensions_of(machines)}
    active = native.active_services(profile, native.service_users(machines))
    mixed_aux = {'aux', 'input_overlay'} <= active
    aux_objects = {'sdk/aux_tracks.o', 'sdk/aux_hooks.o'} if mixed_aux else set()
    plain_objects = native.plain_extension_variants(active)
    from .machine_modules import selection
    modules = selection(machines)
    for name, owner in owners.items():
        data = read(child(package / 'analysis', name))
        destination = child(object_dir, name)
        destination.parent.mkdir(parents=True, exist_ok=True)
        destination.write_bytes(data)
        entry = dict(name=name, owner=owner, bytes=base64.b64encode(data).decode('ascii'), sha256=sha(data))
        if name in modules:
            entry['moduleUsers'] = modules[name][2]
        if name in services:
            entry['service'] = services[name]
        if name in runtime_names:
            entry['runtime'] = True
        if name in extension_objects:
            entry['extension'] = extension_objects[name]
        if name in aux_objects or name in plain_objects:
            service = 'input_overlay' if name in aux_objects else plain_objects[name]
            entry['requiresService'] = service
            plain_name = (name.removesuffix('.o') + '_plain.o' if name in aux_objects
                          else 'sdk/plain/' + Path(name).name)
            plain = read(child(package / 'analysis', plain_name))
            plain_file = child(object_dir, plain_name)
            plain_file.parent.mkdir(parents=True, exist_ok=True)
            plain_file.write_bytes(plain)
            alternative = {key: value for key, value in entry.items() if key != 'requiresService'}
            alternative.update(name=plain_name, unlessService=service,
                               bytes=base64.b64encode(plain).decode('ascii'), sha256=sha(plain))
            objects.extend((entry, alternative))
        else:
            objects.append(entry)
        if name == 'sdk/input_monitor_stock.o':
            absent_name = 'sdk/input_monitor_absent.o'
            absent = read(child(package / 'analysis', absent_name))
            child(object_dir, absent_name).write_bytes(absent)
            objects.append(dict(name=absent_name, owner=None, service='motion_runtime', unlessService='input_monitor',
                                bytes=base64.b64encode(absent).decode('ascii'), sha256=sha(absent)))
    # Heap voice synths' units for the larger layout, which keeps their voices in module memory (before the on-chip
    # loader's, whose verdicts cover these units too).
    sweep = document(package / 'analysis/compile-report.json').get('benchmark_sweep', False)
    # Grayscale designs' own units too (before the loader's, whose verdicts cover them as well).
    layout_work = Path(tempfile.mkdtemp(prefix='opxy-layout-objects-'))
    graphics_work = Path(tempfile.mkdtemp(prefix='opxy-graphics-objects-'))
    try:
        native_objects = {o['name']: base64.b64decode(o['bytes']) for o in objects}
        moved = layout_objects(output, tools, compiler, profile, machines, native_objects, sweep, layout_work)
        looks = graphics_objects(output, tools, compiler, profile, machines, native_objects, sweep, graphics_work,
                                 [o['name'] for o in (moved or {}).get('expanded', [])])
        l2, switch_units = loader_objects(package, tools, compiler, profile, machines, objects, object_dir,
                                          layout_work / native.EXPANDED if moved else None,
                                          graphics_work / native.GRAYSCALE / 'objects' if looks else None)
        full_map = full_memory_objects(tools, compiler, profile, machines, objects, object_dir)
    finally:
        shutil.rmtree(layout_work, ignore_errors=True)
        shutil.rmtree(graphics_work, ignore_errors=True)
    declared = {c for e in native.extensions_of(machines) for c in e.capabilities}
    # Stock addresses only: each selection's machine numbers are the builder's. Every kit
    # carries the same stock calls (native.DEFINITIONS, the audio transport's included), whatever
    # its collection links; a collection with a romFloat machine also carries the boot ROM's
    # routines (rom_float.definitions). A selection names only those its objects use.
    rom = rom_float.definitions(profile)
    stock = {key: value for key, value in definitions.items() if key in native.DEFINITIONS or key in rom}
    stock.update(native.TELEMETRY_DEFINITIONS)
    # The machines the native package links, whose selection reproduces it.
    linked = document(package / 'analysis/compile-report.json')['linked']
    # The release version, as the firmware's boot label shows it.
    kit = dict(format='opxy-browser-kit/1', version=native.package_version(package),
               profile=profile,
               profileSource=base64.b64encode(read(ROOT / ('profiles/' + profile['id'] + '.json'))).decode('ascii'),
               definitions=stock, fixed=FIXED_NUMBERS, linked=linked,
               machines=kit_machines, objects=objects, notices=notices(machines, native.runtime.uses_archive(runtime_members)),
               extensions=extensions.metadata(native.extensions_of(machines),
                                              extension_origins(native.extensions_of(machines), personal)),
               stockCatalog=base64.b64encode(stock_catalog).decode('ascii'),
               screenTemplate=screen.template().decode('utf-8'))
    # The hot-code plan the collection supplies (docs/cpu-capabilities.md#hot_code): the builder runs the step
    # with it whenever a selected extension declares hot_code (builder/hot_code.mjs). A kit without one builds
    # without the step, as sdk.py build of its collection does.
    plan = native.collection_inputs(machines).get(hot_code.SERVICE)
    if plan is not None and native.hot_code_offered(machines, profile):
        kit['hotCode'] = hot_code.read_plan(plan, profile)
        # What each capability keeps in the free tail at run time, which the step's home avoids while it is active.
        claims = {s: [list(r) for r in claimed(profile)] for s, claimed in native.TAIL_CLAIMS.items()}
        if claims:
            kit['tailClaims'] = claims

    services = native.active_services(profile, native.service_users(machines))
    fallbacks = native.service_fallbacks(services | ({'l2_loader'} if l2 is not None else set()),
                                         native.master_shared(machines))
    if fallbacks:
        kit['serviceFallbacks'] = fallbacks
    switches = [c for c in extensions.switch_capabilities() if c in declared]
    if switches:
        kit['switches'] = switches
    if l2 is not None:
        kit['l2'] = l2
    if switch_units:
        kit['switchUnits'] = switch_units
    built = {o['name']: base64.b64decode(o['bytes']) for o in objects}
    chosen_units = unit_sources(output, tools, compiler, profile, machines, built)
    if chosen_units:
        kit['unitSources'] = chosen_units
        # The kit's own copy of each such unit is the plain one (value 0), as a package built without the capability
        # links it, though a package with it on (the cpu extension) links the fast one: no selection links that copy
        # (linkKit takes every unit from unitSources), and the kit's SDK objects, which a site bundle's requirements
        # name by hash, stay those of every earlier kit.
        plain = {o['name']: o for entries in (v['0'] for v in chosen_units.values()) for o in entries}
        for o in objects:
            if o['name'] in plain and o['sha256'] != plain[o['name']]['sha256']:
                o.update(bytes=plain[o['name']]['bytes'], sha256=plain[o['name']]['sha256'])
                child(object_dir, o['name']).write_bytes(base64.b64decode(o['bytes']))
    if moved:
        kit['layoutObjects'] = moved
    if looks:
        kit['graphicsObjects'] = looks
    if full_map is not None:
        kit['fullMemory'] = full_map
        kit['fullMemorySource'] = base64.b64encode(read(ROOT / full_memory.PROFILE)).decode('ascii')
    if loader_base:
        generic = loader_source.generic_page()
        kit['loader'] = dict(
            interface=f'{xymod.ABI_MAJOR}.{xymod.ABI_MINOR}',
            abi=[xymod.ABI_MAJOR, xymod.ABI_MINOR],
            format=xymod.STANDARD,
            device=xymod.DEVICE,
            os=xymod.OS,
            slots=xymod.SLOTS,
            rowBytes=loader_source.LOADER_ROW_BYTES,
            companionBytes=loader_source.COMPANION_ROW_BYTES,
            asset=loader_source.GENERIC_ASSET,
            genericPage=generic.decode('utf-8'),
            genericPageSha256=sha(generic),
            capabilities=list(xymod.CAPABILITIES),
            exports=[loader_source.export_binding(name, symbol)
                     for name, symbol in zip(xymod.EXPORT_NAMES, xymod.EXPORT_SYMBOLS)],
        )
    if packages_dir is not None:
        packages_path = Path(packages_dir)
        package_index, _verified = verifier.verify_package_index(packages_path)
        built_ids = {m.id for m in (*machines, *native.extensions_of(machines))}
        for pkg in package_index['packages']:
            require(pkg['id'] not in built_ids,
                    f'{pkg["id"]}: listed as both compiled in and a loadable package')
        dest_packages = output / 'packages'
        dest_packages.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(packages_path / 'index.json', dest_packages / 'index.json')
        for pkg in package_index['packages']:
            # Each package, its browser preview file and its grayscale design's, where it lists them.
            for name in package_preview.listed_files(pkg):
                shutil.copyfile(packages_path / name, dest_packages / name)
        kit['packages'] = package_index
    list_bundles(kit, personal)
    kit_path = output / 'kit.json'
    kit_path.write_text(json.dumps(kit, separators=(',', ':')), encoding='utf-8')
    # Reference validation exercises every subset against GNU ld. Failure leaves
    # diagnostics only; no deliverable HTML is emitted.
    # The native package's layout numbers the selection that reproduces it: the package
    # numbers its whole collection, so a machine it leaves out can still hold a number
    # one it links asked for.
    kit_reuse.check(['node', str(ROOT / 'tools/check_browser_kit.mjs'), str(kit_path),
                     str(object_dir), str(tools['ld']), str(tools['objcopy']), str(package / 'layout.json')],
                    cwd=ROOT, check=True)
    # The page comes from builder/, not from the build: a reused kit writes it again (kit_reuse).
    with kit_reuse.untraced():
        write_builder(kit, output)
    return kit


def write_builder(kit, output):
    """Bundle reviewed data and the shared UI without recompiling machine code."""
    require(kit.get('screenTemplate') == screen.template().decode('utf-8'), 'Unsupported platform screen template')
    if 'stockCatalog' in kit:
        catalog = base64.b64decode(kit['stockCatalog'], validate=True)
        require(sha(catalog) == kit['profile']['stock_catalog_sha256'], 'Bundled stock catalog hash mismatch')
    template = read(ROOT / 'builder/install.html').decode('utf-8')
    script = read(ROOT / 'builder/core.mjs').decode('utf-8')
    preset_import = "import DEFAULT_PRESET_TEMPLATE from '../tooling/default_preset.json' with { type: 'json' };\n"
    require(preset_import in script, 'Unexpected core imports')
    preset_json = read(ROOT / 'tooling/default_preset.json').decode('utf-8')
    hot_import = "import {Facts, View, homeAddress, hotCodeStep, sha256Sync, translatePlan, unplace} from './hot_code.mjs';\n"
    require(hot_import in script, 'Unexpected core imports')
    script = script.replace(preset_import, 'const DEFAULT_PRESET_TEMPLATE = ' + preset_json + ';\n').replace(
        "import * as Graphics from '../sdk/browser/graphics.mjs';\n", '').replace(
        hot_import, 'const {Facts, View, homeAddress, hotCodeStep, sha256Sync, translatePlan, unplace} = HotCode;\n').replace('export ', '')
    app = read(ROOT / 'builder/app.mjs').decode('utf-8')
    imports = ("import {createGraphicsConfiguration} from './graphics-configuration.mjs';\n"
               "import {createSnapshotService} from './machine-snapshots.mjs';\n"
               "import {createGraphicsDialog} from './graphics-dialog.mjs';\n"
               "import {createBrowseControls} from './browse-controls.mjs';\n"
               "import * as Core from './core.mjs';\nimport * as Wizard from './wizard.mjs';\n"
               "import * as Retained from '../sdk/browser/display.mjs';\n"
               "import * as Visuals from './visuals.mjs';\n"
               "import {HARDWARE, editedShown, shownControls} from '../sdk/browser/controls.mjs';\n"
               "import {siteChannel, supportsDeviceApis} from './browser.mjs';\n"
               "import * as Bundles from './site-bundle.mjs';\n")
    require(app.startswith(imports), 'Unexpected browser imports')
    # Keep the public source as ES modules; inline a closed namespace for file://.
    exports = ('requireThat decode64 sha256 equal readObject readLayout readSelection bundleSelection offeredMachines assignNumbers numbersFit usableNumbers chosenByDefault heapBytes offersExpandedMemory memoryKit offersFullMemory fullMemoryKit fullPoolLayout hotHomeBytes graphicsKit previewModule openKit linkKit readLdr '
               'LOADER_RECORDS_OBJECT loaderRecordsObject packageMachine loadPackagePreview retryPackagePreview previewMissing pendingPreview allMachines loadableExtensions partitionSelection offeredLoadableCapabilities unmetLoadableNeeds interfaceRefusal checkLoadableSelection validateLoadableSelection planLoadableBuild '
               'packageAudioBytes packageGuiBytes '
               'parseSettings mergeSettings decodeCont readXymod lookedXymod lookedKit xymodCrc32 createFileLooks inTurns transferBuild '
               'patchFirmware recoverFirmware stepSettings ownPages extensionSelection sharedClaim claimLabel presetFiles artworkForGraphics selectArtwork graphicsForMachine hasScreen keepsColour buildAssets zipFiles sourceUrl sourceName '
               'KIT_KEYS kitWord kitKey kitModel kitGroup kitChoices kitSelectedKey kitMix kitHeader '
               'MACHINE_KEYWORDS keywordsByUse browseKind browseMachines machineNews machineAuthor machineTitle machineLabel CPU_HIGH_PERCENT cpuWorstCase cpuHigh PRESET_NAME_LIMIT readPresets savePreset deletePreset presetMatches applyPreset RECOVERABLE_LOOK_OWNERS').split()
    # The page's Core is this closed list: a name app.mjs uses outside it would fail only in the delivered page.
    used = set(re.findall(r'(?<![\w./])core\.(\w+)', re.sub(r'//[^\n]*', '', app)))
    require(used <= set(exports), 'builder/app.mjs uses Core names the page does not export: ' +
            ', '.join(sorted(used - set(exports))))
    bundled = 'const Graphics = (() => {\n' + read(ROOT / 'sdk/browser/graphics.mjs').decode(
        'utf-8').replace('export ', '') + '\nreturn {artworkForGraphics,selectArtwork};\n})();\n'
    bundled += 'const HotCode = (() => {\n' + read(ROOT / 'builder/hot_code.mjs').decode('utf-8').replace(
        'export ', '') + '\nreturn {Facts, View, homeAddress, hotCodeStep, sha256Sync, translatePlan, unplace};\n})();\n'
    bundled += 'const Core = (() => {\n' + script + '\nreturn {' + ','.join(exports) + '};\n})();\n'
    bundled += 'const {HARDWARE, editedShown, shownControls, inputWords} = (() => {\n' + read(ROOT / 'sdk/browser/controls.mjs').decode(
        'utf-8').replace('export ', '') + '\nreturn {HARDWARE, editedShown, shownControls, inputWords};\n})();\n'
    controls_import = "import { inputWords } from './controls.mjs';\n"
    for namespace, file, classes in (('Retained', 'display.mjs', 'PreviewDisplay,SvgDisplay,headerSvg,NoteActivity'),):
        source = read(ROOT / 'sdk/browser' / file).decode('utf-8')
        require(source.count(controls_import) == 1, 'Unexpected display imports')
        bundled += 'const ' + namespace + '= (() => {\n' + source.replace(controls_import, '').replace(
            'export ', '') + '\nreturn {' + classes + '};\n})();\n'
    bundled += 'const Ferret = (() => {\n'+ read(ROOT / 'builder/ferret.mjs').decode('utf-8').replace(
        'export ', '') + '\nreturn {Session};\n})();\n'
    bundled += 'const Visuals = (() => {\n' + read(ROOT / 'builder/visuals.mjs').decode('utf-8').replace(
        'export ', '') + '\nreturn {icon,device,fileMap,bundle,guide,reveal,graphicsExamples};\n})();\n'
    wizard = read(ROOT / 'builder/wizard.mjs').decode('utf-8')
    bundled += 'const Mtp = (() => {\n' + read(ROOT / 'builder/mtp.mjs').decode('utf-8').replace(
        'export ', '') + '\nreturn {Device,supported};\n})();\n'
    wizard_import = ("import * as Ferret from './ferret.mjs';\n"
                     "import * as Mtp from './mtp.mjs';\n"
                     "import * as Visuals from './visuals.mjs';\n"
                     "import {presetFiles, sha256, transferBuild} from './core.mjs';\n")
    require(wizard.startswith(wizard_import), 'Unexpected wizard imports')
    bundled += 'const Wizard = (() => {\nconst {presetFiles, sha256, transferBuild} = Core;\n' + wizard[len(wizard_import):].replace(
        'export ', '') + '\nreturn {createWizard};\n})();\n'
    audition = read(ROOT / 'builder/audition.mjs').decode('utf-8')
    audition_imports = ("import engineSource from '../sdk/browser/engine.mjs?raw';\n"
                        "import processorSource from '../sdk/browser/processor.mjs?raw';\n")
    require(audition.startswith(audition_imports), 'Unexpected audition imports')
    bundled += 'const Audition = (() => {\n'
    for variable, file in [('engineSource', 'engine.mjs'), ('processorSource', 'processor.mjs')]:
        bundled += 'const ' + variable + '=' + json.dumps(read(ROOT / 'sdk/browser' / file).decode('utf-8')) + ';\n'
    bundled += audition[len(audition_imports):].replace('export ', '') + '\nreturn Audition;\n})();\n'
    bundled += read(ROOT / 'builder/browser.mjs').decode('utf-8').replace('export ', '') + '\n'
    # Encrypted site bundles (tooling/site_bundle.py): its own namespace, on the core's helpers.
    bundle_source = read(ROOT / 'builder/site-bundle.mjs').decode('utf-8')
    bundle_import = "import {decode64, interfaceRefusal, readObject, requireThat, sha256} from './core.mjs';\n"
    require(bundle_source.startswith(bundle_import), 'Unexpected browser imports: site-bundle.mjs')
    bundle_exports = re.findall(r'^export (?:async )?(?:function|const) ([A-Za-z0-9_]+)', bundle_source, re.M)
    bundled += ('const Bundles = (() => {\nconst {decode64, interfaceRefusal, readObject, requireThat, sha256} = Core;\n' +
                bundle_source[len(bundle_import):].replace('export ', '') + '\nreturn {' + ','.join(bundle_exports) + '};\n})();\n')
    modules = [
        ('graphics-configuration.mjs', "import {graphicsForMachine, hasScreen, keepsColour} from './core.mjs';\n",
         'const {graphicsForMachine, hasScreen, keepsColour} = Core;', 'createGraphicsConfiguration'),
        ('machine-snapshots.mjs', "import {browseKind, decode64, kitChoices, kitHeader, kitKey, kitMix, kitModel, kitWord, previewModule, requireThat, sha256} "
         "from './core.mjs';\n"
         "import * as Retained from '../sdk/browser/display.mjs';\n"
         "import {HARDWARE, shownControls} from '../sdk/browser/controls.mjs';\n",
         'const {browseKind, decode64, kitChoices, kitHeader, kitKey, kitMix, kitModel, kitWord, previewModule, requireThat, sha256} = Core;',
         'createSnapshotService'),
        ('graphics-dialog.mjs', "import {selectArtwork} from '../sdk/browser/graphics.mjs';\nimport {keepsColour} from './core.mjs';\n",
         'const {selectArtwork} = Graphics, {keepsColour} = Core;', 'createGraphicsDialog'),
        ('browse-controls.mjs', "import {MACHINE_KEYWORDS, browseKind, keywordsByUse} from './core.mjs';\n",
         'const {MACHINE_KEYWORDS, browseKind, keywordsByUse} = Core;', 'createBrowseControls'),
    ]
    for file, module_imports, bindings, factory in modules:
        source = read(ROOT / 'builder' / file).decode('utf-8')
        require(source.startswith(module_imports), 'Unexpected browser imports: ' + file)
        bundled += ('const ' + factory + ' = (() => {\n' + bindings + '\n' +
                    source[len(module_imports):].replace('export ', '') + '\nreturn ' + factory + ';\n})();\n')
    bundled += app[len(imports):].replace('export ', '') + '\nawait createBuilder({audition:Audition});\n'
    # Include attribution even when refreshing a kit exported before device setup existed.
    kit = dict(kit)
    kit['notices'] += '\n\nFerret device setup — Bag of Waffles\n\n' + read(
        ROOT / 'builder/ferret.LICENSE').decode('utf-8')
    if kit.get('packages'):
        # Allow fetching same-origin packages/<id>.xymod when served beside opxy-builder.html.
        require("connect-src 'none'" in template, 'Unexpected builder CSP connect-src')
        template = template.replace("connect-src 'none'", "connect-src 'self'", 1)
    html = template.replace('<!-- styles -->', '<style>' + read(ROOT / 'builder/style.css').decode('utf-8') + '</style>')
    # The site's icon, as a data URI: the page's Content-Security-Policy admits no other image.
    html = html.replace('<!-- icon -->', '<link rel="icon" href="data:image/x-icon;base64,' +
                        base64.b64encode(read(ROOT / 'builder/favicon.ico')).decode('ascii') + '">')
    html = html.replace('<!-- kit -->', '<script id="kit-data" type="application/json">' +
                        json.dumps(kit, separators=(',', ':')).replace('<', '\\u003c') + '</script>')
    require('</script' not in bundled.lower(), 'Unsafe inline script boundary')
    html = html.replace('<!-- app -->', '<script type="module">' + bundled + '</script>')
    (output / 'builder.pending.html').write_text(html.replace('\r\n', '\n'), encoding='utf-8', newline='\n')


def list_bundles(kit, personal, catalog=None):
    """The site's reserved numbers (kit.reserved) and the encrypted site bundles it lists for this release
    (kit.bundles, tooling/site_bundle.py), each of which the builder checks against the parts of this kit it
    requires; a personal kit lists no bundles. A site whose catalog reserves no numbers and lists no bundles exports
    the kit it did before."""
    from . import site_bundle
    reserved = site_reserved(*([catalog] if catalog else []))
    if reserved:
        kit['reserved'] = reserved
    listed = [] if personal else site_bundle.release_bundles(kit['version'], *([catalog] if catalog else []))
    if listed:
        kit['bundles'] = listed
    return kit


def kit_collection_entries(args, packaged_ids):
    """Collection entries for `sdk.py kit`: when `--packages` supplies loadable machines and extensions alongside
    `--collection` (such as local/catalog/collection.json), omit those from the
    collection's compiled-in list while still preserving explicit `--machine` and `--extension`
    arguments (so an explicit collision with `--packages` is still refused)."""
    if not packaged_ids or not args.collection:
        return native.selected_collection(args)
    from .extensions import extension_at
    from .machines import machine_at, read_collection
    packaged = lambda entry: ('path' in entry and machine_at(entry['path']).id in packaged_ids or
                              'extension' in entry and extension_at(entry['extension']).id in packaged_ids)
    filtered = [entry for entry in read_collection(args.collection) if not packaged(entry)]
    return filtered + read_collection(None, args.machine, args.extension)


def reuse_arguments(args):
    """The export's arguments as a kept export is matched on: --out, --overwrite and --reuse aside, each path made
    absolute (a bare --preview-cxx as PATH finds it)."""
    def placed(value):
        if isinstance(value, (str, Path)) and value and Path(value).exists():
            return str(Path(value).resolve())
        return str(value) if isinstance(value, Path) else value
    facts = {}
    for name, value in sorted(vars(args).items()):
        if name in ('out', 'overwrite', 'reuse'):
            continue
        if name == 'preview_cxx' and value:
            value = shutil.which(str(value)) or value
        facts[name] = [placed(v) for v in value] if isinstance(value, list) else placed(value)
    return facts


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('stock-os', 'out'):
        parser.add_argument('--' + name, required=True)
    add_overwrite_argument(parser)
    parser.add_argument('--stock-content', default=str(native.STOCK_CONTENT),
                        help="the folder holding op1_factory.json (default: this repository's copy)")
    parser.add_argument('--toolchain', help='pinned binutils directory (default: local/toolchain/bin)')
    parser.add_argument('--compiler', help='pinned Blackfin GCC bundle root (default: local/toolchain)')
    parser.add_argument('--preview-cxx', default='clang++', help='Clang++ with wasm32/wasm-ld')
    parser.add_argument('--host-cxx', default='g++', help='host C++17 compiler for the release fixtures')
    parser.add_argument('--reuse-check', action='store_true',
                        help='if the native check last passed on this clean tree with the same stock files, '
                             'Blackfin tools and --host-cxx, run only the package tests; you vouch that nothing '
                             'else the tests use on this host has changed since (not with --personal)')
    parser.add_argument('--fail-fast', action='store_true',
                        help='stop the release checks at the first failing test module (sdk.py check --fail-fast)')
    parser.add_argument('--full-check', action='store_true',
                        help='run every release test module, reusing no earlier module pass (sdk.py check --full)')
    parser.add_argument('--check-report', type=Path,
                        help='write which release test modules ran and which were reused (JSON)')
    parser.add_argument('--personal', action='store_true',
                        help='a kit for your own collection on any pinned host, without release verification')
    parser.add_argument('--reuse', type=Path, nargs='?', const=kit_reuse.home(), metavar='FOLDER',
                        help='with --personal: keep the finished export in this folder (default: the local app data '
                             "folder's OPXY-SDK/kit-reuse) and copy a kept one instead of building when every input it "
                             'read is unchanged (docs/builder.md#reuse)')
    parser.add_argument('--loader-base', action='store_true',
                        help='include the startup module loader in the exported browser kit')
    parser.add_argument('--packages', type=Path,
                        help='verified standalone .xymod packages directory (with index.json) to publish alongside a --loader-base kit')
    native.add_collection_arguments(parser)
    args = parser.parse_args(argv)
    loader_base = bool(args.loader_base or args.packages is not None)
    if args.reuse is not None and not args.personal:
        parser.error('--reuse applies to personal kits; a release kit is always built and checked in full')
    if args.personal and args.reuse_check:
        parser.error('--reuse-check applies to release kits; a personal kit runs no release check')
    if args.personal and (args.fail_fast or args.full_check or args.check_report):
        parser.error('--fail-fast, --full-check and --check-report apply to release kits; a personal kit runs no '
                     'release check')
    try:
        if not args.personal:
            require_release_host()
        args.toolchain, args.compiler = resolve_toolchain(args.toolchain, args.compiler)
    except ValueError as error:
        parser.exit(1, 'ERROR: ' + str(error) + '\n')
    try:
        # Refuse an unreviewed machine before the long build, not after it.
        packaged_ids = set()
        if args.packages is not None:
            package_index, _verified = verifier.verify_package_index(args.packages)
            packaged_ids = {pkg['id'] for pkg in package_index['packages']}
        entries = kit_collection_entries(args, packaged_ids)
        machines = native.configuration(entries, loader_base=loader_base)[1]
        require(not any(m.definition['resources'].get('stockVoice') for m in machines),
                'Experimental stockVoice needs a native build. Browser kits do not carry the M2 page.')
        refuse_adapter_capabilities(native.extensions_of(machines))
        catalog_sources(machines, args.personal)
        extension_origins(native.extensions_of(machines), args.personal)
    except ValueError as error:
        parser.exit(1, 'ERROR: ' + str(error) + '\n')
    out = fresh_output(args.out, args.overwrite, [args.stock_os, args.stock_content, args.toolchain, args.compiler,
                                                  *([args.packages] if args.packages is not None else []),
                                                  *(m.root for m in machines)])
    store = None
    if args.reuse is not None:
        roots = ([m.root for m in machines] + [e.root for e in native.extensions_of(machines)] +
                 ([args.packages] if args.packages is not None else []))
        store = kit_reuse.Store(args.reuse, reuse_arguments(args), roots)
        try:
            kept = store.lookup()
            entry = None
            if kept is not None:
                try:
                    entry = store.restore(kept, out)
                except (kit_reuse.Damaged, OSError, ValueError) as damaged:
                    print(f'Not reused: {damaged}; removed it, building afresh')
                    shutil.rmtree(kept, ignore_errors=True)
                    for leftover in out.iterdir():
                        shutil.rmtree(leftover) if leftover.is_dir() else leftover.unlink()
            if entry is not None:
                write_builder(json.loads((out / 'kit.json').read_text(encoding='utf-8')), out)
                kit_reuse.run_checks(entry, out)
                (out / 'builder.pending.html').rename(out / 'opxy-builder.html')
                print(f"Reused the export of {entry['made']}: every input it read is unchanged ({kept})")
                print('Browser builder: ' + str(out / 'opxy-builder.html'))
                print('Personal kit: for your own collection and device; published kits come from release verification.')
                return 0
        except (ValueError, OSError, subprocess.CalledProcessError) as error:
            parser.exit(1, f'ERROR: {error}\nIncomplete export left in {out}; use a new --out or --overwrite to retry.\n')
        store.start(out)
    try:
        package = out / 'source'
        native.build(package, Path(args.toolchain), Path(args.compiler),
                     Path(args.stock_os), Path(args.stock_content), entries,
                     memory=native.STANDARD, loader_base=loader_base)
        options = []
        for name in ('toolchain', 'compiler', 'stock_os', 'stock_content'):
            options += ['--' + name.replace('_', '-'), str(Path(getattr(args, name)).resolve())]
        if not args.personal:  # the package's tests, and this tree's native suite unless it already passed
            try:
                status = checks.main(['--native-package', str(package), *options, '--host-cxx', args.host_cxx,
                                      *(['--fail-fast'] if args.fail_fast else []),
                                      *(['--full'] if args.full_check else []),
                                      *(['--report', str(args.check_report)] if args.check_report else [])],
                                     fresh_package=True, reuse=args.reuse_check)
            except SystemExit as error:  # its argument parser refused the options
                status = error.code
            require(status == 0, 'The release checks failed (above)')
        export(package, out, tool_paths(args.toolchain), args.preview_cxx, compiler=Path(args.compiler),
               stock_catalog=read(Path(args.stock_content) / 'op1_factory.json'), personal=args.personal,
               packages_dir=args.packages)
        # Validate firmware and content output against the independent Python writer.
        kit_reuse.check([sys.executable, str(ROOT / 'tools/check_browser_firmware.py'), str(out),
                         args.stock_os, args.stock_content], cwd=ROOT, check=True)
    except (ValueError, OSError, subprocess.CalledProcessError) as error:
        if store is not None:
            store.stop()
        # The unnamed builder and its inputs stay in --out for inspection.
        parser.exit(1, f'ERROR: {error}\nIncomplete export left in {out}; use a new --out or --overwrite to retry.\n')
    if store is not None:
        why = store.keep(out, store.stop())
        print('Kept for reuse' if why is None else f'Not kept for reuse: {why}')
    (out / 'builder.pending.html').rename(out / 'opxy-builder.html')
    print('Browser builder: ' + str(out / 'opxy-builder.html'))
    if args.personal:
        print('Personal kit: for your own collection and device; published kits come from release verification.')
    return 0
