"""Export a self-contained browser builder from a freshly verified native build.

Published kits come from the release host after release verification;
--personal exports one for your own collection on any pinned host. The
delivered HTML needs neither Python nor a server.
Object ownership comes from the native build; presentation from machine.json.
"""
import argparse
import base64
import json
from pathlib import Path
import subprocess
import sys
import tempfile

from .adapters import aux_preset_files, catalog_entry
from .catalog import official, release_packs
from .definitions import KIT_CONTROLS_SDK, control_positions, paged, shift_words, synth_shift
from .formats import require, sha
from .machines import FIXED_NUMBERS, check_request
from .pipeline import (ROOT, add_overwrite_argument, child, document, fresh_output, read, require_release_host,
                       resolve_toolchain, tool_paths)
from . import extensions, hot_code, native, preview, rom_float, screen, voice_heap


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
    sources = {m.id: next(e for e in entries if e['id'] == m.id) for m in machines
               if pinned(m, entries)}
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
    other folder)."""
    from .catalog import load_extensions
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


def machine_entry(m, profile, sources, output, preview_cxx):
    """A machine as the kit lists it for the builder."""
    # The numbers it asks for, null where it leaves them to the layout; the builder
    # numbers each selection (core.mjs assignNumbers).
    requested = check_request(profile['identities'], m.kind, m.requested or m.identity)
    entry = dict(id=m.id, name=m.name, kind=m.kind, prefix=m.prefix, description=m.description,
                 identity=requested, controls=[p['label'] for p in m.definition['parameters']],
                 positions=control_positions(m.definition), pages=paged(m.definition))
    # The builder's name for it where machine.json gives one (SDK 1.32); `name` is the OP-XY's.
    if m.title and m.title != m.name:
        entry['title'] = m.title
    entry['catalog'] = catalog_entry(m)
    # Where the machine comes from, for the builder to show (core.mjs validOrigin): a
    # catalog machine is Open-XY's own only when maintainers list it (catalog.OFFICIAL).
    entry['origin'] = ('personal' if m.id not in sources
                       else 'official' if official(sources[m.id]) else 'catalog')
    if m.id in sources:
        entry['source'] = {key: sources[m.id][key] for key in ('repository', 'tag', 'commit', 'maintainer')}
        if 'cpu' in sources[m.id]:
            entry['cpu'] = sources[m.id]['cpu']
        # The catalog's words for browsing it in the builder (catalog.KEYWORDS).
        if 'keywords' in sources[m.id]:
            entry['keywords'] = list(sources[m.id]['keywords'])
    uses = sorted(set(native.service_users([m])) - {m.kind, 'extension'})
    if uses:
        entry['features'] = uses
    # The defines and header-tied units it adds to its build's SDK objects (native.machine_build):
    # a machine pack's must be its site's already or carried by its kit (core.mjs importMachinePack).
    build = native.machine_build(profile, m)
    if any(build.values()):
        entry['build'] = build
    # A machine listing hot functions (native.hot_functions), for the record: every machine's own objects depend on
    # whether its build offered hot_code (native.hot_code_offered, OPXY_HOT_CODE in the build's defines), so any
    # machine pack's machine extends only a site built the same way (core.mjs importMachinePack).
    if native.hot_functions(m) is not None:
        entry['hotFunctions'] = True
    entry['presetDefaults'] = m.preset_defaults
    # A machine that takes over aux tracks: its preset files, which the builder installs as they are.
    aux_presets = aux_preset_files(m)
    if aux_presets:
        entry['auxPresets'] = {path: data.decode('utf-8') for path, data in aux_presets.items()}
    # An aux machine is never an instrument, so it has no instrument presets (core.mjs presetPath).
    presets = None if aux_presets else kit_presets(m)
    if presets:
        entry['presets'] = presets
    if m.icon:
        entry['icon'] = m.icon
    if m.display != 'stock':
        entry['artwork'] = native.page_artwork(m).decode('utf-8')
        if m.grayscale:
            entry['grayscaleArtwork'] = read(m.root / m.grayscale).decode('utf-8')
        entry['asset'] = m.native_name + '.svg'
        # A whole-screen canvas: its display file has no stock header (core.mjs buildAssets).
        if m.definition['resources'].get('display', {}).get('fullCanvas'):
            entry['fullCanvas'] = 1
    if preview.previewed(m):
        preview_dir = output / ('preview-' + m.id)
        preview.build(preview_cxx, m, preview_dir)
        preview.preview_bundle(preview_dir, require_reference=True)
        wasm = read(preview_dir / 'engine.wasm')
        entry['preview'] = dict(wasm=base64.b64encode(wasm).decode('ascii'), sha256=sha(wasm),
                                graphics=preview.graphics_metadata(m),
                                defaults=[round(p['default'] * 0x7fffffff) for p in m.definition['parameters']])
        # A synth's Shift row (SDK 1.13): the eight words its preview renders after the controls.
        if synth_shift(m.definition):
            entry['preview']['shift'] = shift_words(m.definition)
        # A drum kit: what its keys choose from, for the builder's audition and default frame
        # (builder/core.mjs kitKey). Each key's model and controls come from the module.
        if m.kind == 'drum':
            entry['preview']['kit'] = kit_preview(m.definition, m.sdk)
        # A note player's page (SDK 1.26): silent, its keys run the player (builder/app.mjs).
        if m.kind == 'player':
            entry['preview']['player'] = True
    # A synth with a Shift row: its own presets keep the row in sample-less regions
    # (builder/core.mjs presetFiles).
    if m.kind == 'synth' and synth_shift(m.definition):
        entry['shiftRow'] = True
    # A synth with heap voices (SDK 1.19): the stock heap it reserves at boot with standard
    # memory. The experimental 4 MiB layout shrinks that heap and keeps the voices in module
    # memory instead (kit.layoutObjects, core.mjs memoryKit), which its machine pack carries too
    # (machine_pack.write); one without them is refused with that layout (core.mjs linkKit).
    if voice_heap.on_heap(m):
        entry['heapVoices'] = voice_heap.arena_bytes(m)
    return entry


def layout_objects(output, tools, compiler, profile, machines, objects, sweep):
    """kit.layoutObjects: {'expanded': objects} the builder's experimental 4 MiB layout links in place
    of the native build's, by name (builder/core.mjs memoryKit): each synth's units whose voices that
    layout keeps in module memory rather than the stock heap (native.layout_objects, voice_heap.py).
    None for a kit without any. The objects are also written under objects/layouts/expanded/ for the
    GNU ld reference links (tools/check_browser_kit.mjs)."""
    if 'experimental_memory' not in profile or not any(voice_heap.moves(m) for m in machines):
        return None
    require(compiler is not None, 'A kit with heap voices needs the compiler to build them for the 4 MiB layout')
    owners = native.object_owners(machines, profile)
    with tempfile.TemporaryDirectory(prefix='opxy-layout-objects-') as work:
        built = native.layout_objects(Path(work), tools, compiler, profile, machines, objects, sweep)
    entries = []
    for name, data in built.items():
        destination = child(output / 'objects/layouts', 'expanded/' + name)
        destination.parent.mkdir(parents=True, exist_ok=True)
        destination.write_bytes(data)
        entries.append(dict(name=name, owner=owners[name], bytes=base64.b64encode(data).decode('ascii'), sha256=sha(data)))
    return dict(expanded=entries)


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


def kit_variants(output, tools, compiler, profile, machines, objects, version, definitions, sweep):
    """kit.variants: what the kit's SDK objects become in a build that pack
    machines extend with a define, a header-tied unit or a service the site lacks, and the
    arithmetic runtime members the kit lacks (native.kit_variants), which the builder swaps in
    when it imports such a machine (builder/core.mjs importMachinePack); None for a kit that
    carries none, which is only a site whose machines already use every carried header, define,
    service and runtime member. Each object is written as the kit's are, and also under
    objects/variants/<n>/ for inspection."""
    require(compiler is not None, 'A site kit needs the compiler to build its variants')
    with tempfile.TemporaryDirectory(prefix='opxy-kit-variants-') as work:
        variants = native.kit_variants(Path(work), tools, compiler, profile, machines, objects, version, definitions,
                                       sweep)
    if variants is None:
        return None
    entries = []
    for index, entry in enumerate(variants.pop('objects')):
        data = entry.pop('data')
        destination = child(output / 'objects/variants', f'{index}/{entry["name"]}')
        destination.parent.mkdir(parents=True, exist_ok=True)
        destination.write_bytes(data)
        entries.append(dict(entry, bytes=base64.b64encode(data).decode('ascii'), sha256=sha(data)))
    return dict(variants, objects=entries)


def export(package, output, tools, preview_cxx='clang++', *, stock_catalog, personal=False, compiler=None):
    profile, machines, definitions = native.configuration(native.package_collection(package))
    refuse_adapter_capabilities(native.extensions_of(machines))
    # A kit carries the reviewed profile; the builder derives its experimental memory itself.
    require(native.package_memory(package) == native.STANDARD, 'Export a kit from a standard-memory package')
    sources = catalog_sources(machines, personal)
    require(sha(stock_catalog) == profile['stock_catalog_sha256'], 'Stock catalog hash mismatch')
    runtime_members = document(package / 'analysis/compile-report.json').get('runtime', [])
    owners, services = native.object_owners(machines, profile, runtime_members), native.object_services(machines, profile)
    runtime_names = {native.runtime.object_name(member) for member in runtime_members}
    kit_machines = [machine_entry(m, profile, sources, output, preview_cxx) for m in machines]
    # The native build's own objects, in its link order.
    object_dir = output / 'objects'
    object_dir.mkdir()
    objects = []
    extension_objects = {'sdk/extension_' + e.id + '.o': e.id for e in native.extensions_of(machines)}
    active = native.active_services(profile, native.service_users(machines))
    mixed_aux = {'aux', 'input_overlay'} <= active
    aux_objects = {'sdk/aux_tracks.o', 'sdk/aux_hooks.o'} if mixed_aux else set()
    plain_objects = native.plain_extension_variants(active)
    for name, owner in owners.items():
        data = read(child(package / 'analysis', name))
        destination = child(object_dir, name)
        destination.parent.mkdir(parents=True, exist_ok=True)
        destination.write_bytes(data)
        entry = dict(name=name, owner=owner, bytes=base64.b64encode(data).decode('ascii'), sha256=sha(data))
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
    # The on-chip loader (a switch, l2_loader): carried off; its units and every machine's plan let the builder
    # turn it on (builder/core.mjs linkKit). Its units go where a native build with it on links them: after
    # the SDK's other units, before the extensions' and the arithmetic runtime's objects.
    declared = {c for e in native.extensions_of(machines) for c in e.capabilities}
    l2 = None
    if 'l2_loader' in declared:
        with tempfile.TemporaryDirectory(prefix='kit-l2-') as scratch:
            units, l2 = native.l2_loader_kit(package, Path(scratch) / 'analysis', tools, compiler, profile, machines,
                                             native.package_version(package))
        at = next((i for i, o in enumerate(objects) if o['name'].startswith('sdk/extension_') or o.get('runtime')),
                  len(objects))
        for name, data in units.items():
            destination = child(object_dir, name)
            destination.write_bytes(data)
            objects.insert(at, dict(name=name, owner=None, bytes=base64.b64encode(data).decode('ascii'), sha256=sha(data),
                                    service='l2_loader'))
            at += 1
    # Stock addresses only: each selection's machine numbers are the builder's. Every kit also
    # carries the stock calls the audio transport's hooks continue to, whether its collection
    # links them or not, so a machine pack's addresses equal its site's whatever either's
    # catalog holds (builder/core.mjs importMachinePack); a selection that links no transport
    # names none of them. A collection with a romFloat machine also carries the boot ROM's
    # routines (rom_float.definitions).
    rom = rom_float.definitions(profile)
    stock = {key: value for key, value in definitions.items() if key in native.DEFINITIONS or key in rom}
    stock.update(native.TELEMETRY_DEFINITIONS)
    # The machines the native package links, whose selection reproduces it.
    linked = document(package / 'analysis/compile-report.json')['linked']
    # The release version, as the firmware's boot label shows it.
    # The SDK revision's own sources, which a machine pack must share (tooling/machine_pack.py).
    kit = dict(format='opxy-browser-kit/1', version=native.package_version(package), sdk=native.sdk_digest(),
               profile=profile,
               profileSource=base64.b64encode(read(ROOT / ('profiles/' + profile['id'] + '.json'))).decode('ascii'),
               definitions=stock, fixed=FIXED_NUMBERS, linked=linked,
               machines=kit_machines, objects=objects, notices=notices(machines, bool(runtime_members)),
               extensions=extensions.metadata(native.extensions_of(machines),
                                              extension_origins(native.extensions_of(machines), personal)),
               stockCatalog=base64.b64encode(stock_catalog).decode('ascii'),
               screenTemplate=screen.template().decode('utf-8'))
    # What shapes its SDK objects and its machines' own beyond the SDK revision (native.shared_build),
    # which a machine pack's machines may not add to (core.mjs importMachinePack).
    kit['build'] = native.shared_build(profile, machines)
    # The hot-code plan the collection supplies (docs/cpu-capabilities.md#hot_code): the builder runs the step
    # with it at hot_code 1 (builder/hot_code.mjs). A kit without one does not offer the setting (it stays 0,
    # and the builder refuses 1).
    plan = native.collection_inputs(machines).get(hot_code.SERVICE)
    if plan is not None:
        kit['hotCode'] = hot_code.read_plan(plan, profile)
        # What each capability keeps in the free tail at run time, which the step's home avoids while it is active.
        claims = {s: [list(r) for r in claimed(profile)] for s, claimed in native.TAIL_CLAIMS.items()}
        if claims:
            kit['tailClaims'] = claims
    else:
        for row in kit['extensions']:
            row.get('settings', {}).pop(hot_code.SERVICE, None)
            if row.get('settings') == {}:
                del row['settings']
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
    built = {o['name']: base64.b64decode(o['bytes']) for o in objects}
    chosen_units = unit_sources(output, tools, compiler, profile, machines, built)
    if chosen_units:
        kit['unitSources'] = chosen_units
    sweep = document(package / 'analysis/compile-report.json').get('benchmark_sweep', False)
    # Heap voice synths' units for the 4 MiB layout, which keeps their voices in module memory.
    moved = layout_objects(output, tools, compiler, profile, machines, built, sweep)
    if moved:
        kit['layoutObjects'] = moved
    # Its SDK objects as pack machines may need them built (native.kit_variants).
    # The on-chip loader's units are the switch's alone, linked only at its setting 1 (kit.l2): the variants'
    # link order is the native build's without it, as a native build at 0 has it.
    l2_units = {o['name'] for o in objects if o.get('service') == 'l2_loader'}
    variants = kit_variants(output, tools, compiler, profile, machines,
                            {k: v for k, v in built.items() if k not in l2_units}, kit['version'], definitions, sweep)
    if variants:
        kit['variants'] = variants
    list_packs(kit, personal)
    kit_path = output / 'kit.json'
    kit_path.write_text(json.dumps(kit, separators=(',', ':')), encoding='utf-8')
    # Reference validation exercises every subset against GNU ld. Failure leaves
    # diagnostics only; no deliverable HTML is emitted.
    # The native package's layout numbers the selection that reproduces it: the package
    # numbers its whole collection, so a machine it leaves out can still hold a number
    # one it links asked for.
    subprocess.run(['node', str(ROOT / 'tools/check_browser_kit.mjs'), str(kit_path),
                    str(object_dir), str(tools['ld']), str(tools['objcopy']), str(package / 'layout.json')],
                   cwd=ROOT, check=True)
    write_builder(kit, output)
    return kit


def write_builder(kit, output):
    """Bundle reviewed data and the shared UI without recompiling machine code."""
    require(kit.get('screenTemplate') == screen.template().decode('utf-8'), 'Unsupported platform screen template')
    if 'stockCatalog' in kit:
        catalog = base64.b64decode(kit['stockCatalog'], validate=True)
        require(sha(catalog) == kit['profile']['stock_catalog_sha256'], 'Bundled stock catalog hash mismatch')
    template = read(ROOT / 'builder/index.html').decode('utf-8')
    script = read(ROOT / 'builder/core.mjs').decode('utf-8')
    preset_import = "import DEFAULT_PRESET_TEMPLATE from '../tooling/default_preset.json' with { type: 'json' };\n"
    require(preset_import in script, 'Unexpected core imports')
    preset_json = read(ROOT / 'tooling/default_preset.json').decode('utf-8')
    hot_import = "import {hotCodeStep, sha256Sync, unplace} from './hot_code.mjs';\n"
    require(hot_import in script, 'Unexpected core imports')
    script = script.replace(preset_import, 'const DEFAULT_PRESET_TEMPLATE = ' + preset_json + ';\n').replace(
        "import * as Graphics from '../sdk/browser/graphics.mjs';\n", '').replace(
        hot_import, 'const {hotCodeStep, sha256Sync, unplace} = HotCode;\n').replace('export ', '')
    app = read(ROOT / 'builder/app.mjs').decode('utf-8')
    imports = ("import {createGraphicsConfiguration} from './graphics-configuration.mjs';\n"
               "import {createSnapshotService} from './machine-snapshots.mjs';\n"
               "import {createGraphicsDialog} from './graphics-dialog.mjs';\n"
               "import * as Core from './core.mjs';\nimport * as Wizard from './wizard.mjs';\n"
               "import * as Retained from '../sdk/browser/display.mjs';\n"
               "import * as Visuals from './visuals.mjs';\n"
               "import {editedShown, shownControls} from '../sdk/browser/controls.mjs';\n"
               "import {supportsDeviceApis} from './browser.mjs';\n")
    require(app.startswith(imports), 'Unexpected browser imports')
    # Keep the public source as ES modules; inline a closed namespace for file://.
    exports = ('requireThat decode64 sha256 equal readObject readLayout readSelection assignNumbers chosenByDefault moduleBytes heapBytes offersExpandedMemory memoryKit openKit linkKit readLdr '
               'patchFirmware recoverFirmware stepSettings extensionSelection sharedClaim claimLabel presetFiles artworkForGraphics selectArtwork graphicsForMachine buildAssets zipFiles sourceUrl sourceName '
               'KIT_KEYS kitWord kitKey kitModel kitGroup kitChoices kitSelectedKey kitMix kitHeader '
               'MACHINE_KEYWORDS keywordsByUse browseMachines machineAuthor CPU_HIGH_PERCENT cpuWorstCase cpuHigh PRESET_NAME_LIMIT readPresets savePreset deletePreset presetMatches applyPreset '
               'MACHINE_PACK_LIMIT readMachinePack importMachinePack readPackFile unlockSealedPack lockedMachines sealedPackKey openSealedPack '
               'rememberSealedKey hasSealedKey forgetSealedKey reopenSealedPack otherSealedKeys forgetOtherSealedKeys combineMachinePacks '
               'sealedPackId keptSealedKey').split()
    bundled = 'const Graphics = (() => {\n' + read(ROOT / 'sdk/browser/graphics.mjs').decode(
        'utf-8').replace('export ', '') + '\nreturn {artworkForGraphics,selectArtwork};\n})();\n'
    bundled += 'const HotCode = (() => {\n' + read(ROOT / 'builder/hot_code.mjs').decode('utf-8').replace(
        'export ', '') + '\nreturn {hotCodeStep, sha256Sync, unplace};\n})();\n'
    bundled += 'const Core = (() => {\n' + script + '\nreturn {' + ','.join(exports) + '};\n})();\n'
    bundled += 'const {editedShown, shownControls, inputWords} = (() => {\n' + read(ROOT / 'sdk/browser/controls.mjs').decode(
        'utf-8').replace('export ', '') + '\nreturn {editedShown, shownControls, inputWords};\n})();\n'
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
                     "import {presetFiles, sha256} from './core.mjs';\n")
    require(wizard.startswith(wizard_import), 'Unexpected wizard imports')
    bundled += 'const Wizard = (() => {\nconst {presetFiles, sha256} = Core;\n' + wizard[len(wizard_import):].replace(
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
    modules = [
        ('graphics-configuration.mjs', "import {graphicsForMachine} from './core.mjs';\n",
         'const {graphicsForMachine} = Core;', 'createGraphicsConfiguration'),
        ('machine-snapshots.mjs', "import {decode64, kitChoices, kitHeader, kitKey, kitMix, kitModel, kitWord, requireThat, sha256} from './core.mjs';\n"
         "import * as Retained from '../sdk/browser/display.mjs';\n"
         "import {shownControls} from '../sdk/browser/controls.mjs';\n",
         'const {decode64, kitChoices, kitHeader, kitKey, kitMix, kitModel, kitWord, requireThat, sha256} = Core;', 'createSnapshotService'),
        ('graphics-dialog.mjs', "import {selectArtwork} from '../sdk/browser/graphics.mjs';\n",
         'const {selectArtwork} = Graphics;', 'createGraphicsDialog'),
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
    html = template.replace('<!-- styles -->', '<style>' + read(ROOT / 'builder/style.css').decode('utf-8') + '</style>')
    html = html.replace('<!-- kit -->', '<script id="kit-data" type="application/json">' +
                        json.dumps(kit, separators=(',', ':')).replace('<', '\\u003c') + '</script>')
    require('</script' not in bundled.lower(), 'Unsafe inline script boundary')
    html = html.replace('<!-- app -->', '<script type="module">' + bundled + '</script>')
    (output / 'builder.pending.html').write_text(html.replace('\r\n', '\n'), encoding='utf-8', newline='\n')


def list_packs(kit, personal, catalog=None):
    """The sealed machine packs the site's catalog lists for this release (catalog/packs.json) in its
    kit; a kit whose catalog lists none is unchanged. A personal kit lists none: packs extend a
    released site."""
    listed = [] if personal else release_packs(kit['version'], *([catalog] if catalog else []))
    if listed:
        kit['packs'] = listed
    return kit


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
    parser.add_argument('--host-cxx', default='g++', help='host C++11 compiler for the release fixtures')
    parser.add_argument('--personal', action='store_true',
                        help='a kit for your own collection on any pinned host, without release verification')
    parser.add_argument('--machine-pack', action='store_true',
                        help='also export machines.zip for catalog import (requires --personal)')
    parser.add_argument('--seal', metavar='FILE',
                        help='write the machine pack only sealed, as sealed-machines.zip, unlocked by this file, '
                             'which is read and never copied (requires --machine-pack; docs/catalog.md#sealed-machine-packs)')
    parser.add_argument('--seal-label', metavar='TEXT', help='what the unlock file is, as the builder asks for it')
    parser.add_argument('--seal-title', metavar='TEXT', help="the sealed pack's title (default: its machines' names)")
    parser.add_argument('--seal-author', metavar='TEXT', default='', help='the author its listing shows (default: none)')
    parser.add_argument('--seal-salt', metavar='BASE64',
                        help="an earlier sealed pack's unlock salt, so browsers that unlocked it open this one too "
                             '(default: a new random salt)')
    native.add_collection_arguments(parser)
    args = parser.parse_args(argv)
    if args.machine_pack and not args.personal:
        parser.error('--machine-pack requires --personal')
    if not args.machine_pack and any((args.seal, args.seal_label, args.seal_title, args.seal_author, args.seal_salt)):
        parser.error('--seal and its options require --machine-pack')
    if bool(args.seal) != bool(args.seal_label):
        parser.error('--seal and --seal-label go together')
    try:
        if not args.personal:
            require_release_host()
        args.toolchain, args.compiler = resolve_toolchain(args.toolchain, args.compiler)
    except ValueError as error:
        parser.exit(1, 'ERROR: ' + str(error) + '\n')
    try:
        # Refuse an unreviewed machine before the long build, not after it.
        machines = native.configuration(native.selected_collection(args))[1]
        refuse_adapter_capabilities(native.extensions_of(machines))
        sources = catalog_sources(machines, args.personal)
        if args.machine_pack:  # the pack's machines are the personal ones (machine_pack.write)
            from .machine_pack import refuse_unsupported
            refuse_unsupported([dict(id=m.id, features=native.service_users([m]))
                                for m in machines if m.id not in sources])
        extension_origins(native.extensions_of(machines), args.personal)
        # The unlock file and listing text, before the long build: only the file's digest is kept.
        seal = None
        if args.seal:
            from . import sealed_pack
            for value, what in ((args.seal_label, 'label'), (args.seal_title, 'title')):
                if value is not None:
                    sealed_pack.text(value, sealed_pack.TEXT_LIMITS[what], what)
            sealed_pack.text(args.seal_author, sealed_pack.TEXT_LIMITS['author'], 'author', empty=True)
            # The pack's machines are the kit's personal ones (machine_entry's origin).
            sealed_pack.listing_size(sum(m.id not in sources for m in machines))
            seal = dict(unlock=sealed_pack.read_unlock(args.seal), label=args.seal_label, title=args.seal_title,
                        author=args.seal_author,
                        salt=None if args.seal_salt is None else sealed_pack.read_salt(args.seal_salt))
    except (ValueError, OSError) as error:
        parser.exit(1, 'ERROR: ' + str(error) + '\n')
    out = fresh_output(args.out, args.overwrite, [args.stock_os, args.stock_content, args.toolchain, args.compiler,
                                                  *(m.root for m in machines), *([args.seal] if args.seal else [])])
    try:
        package = out / 'source'
        native.build(package, Path(args.toolchain), Path(args.compiler),
                     Path(args.stock_os), Path(args.stock_content), native.selected_collection(args))
        options = []
        for name in ('toolchain', 'compiler', 'stock_os', 'stock_content'):
            options += ['--' + name.replace('_', '-'), str(Path(getattr(args, name)).resolve())]
        if not args.personal:  # independent rebuild against the reference bytes
            subprocess.run([sys.executable, str(ROOT / 'sdk.py'), 'check', '--native-package', str(package), *options,
                            '--host-cxx', args.host_cxx], cwd=ROOT, check=True)
        kit = export(package, out, tool_paths(args.toolchain), args.preview_cxx, compiler=Path(args.compiler),
               stock_catalog=read(Path(args.stock_content) / 'op1_factory.json'), personal=args.personal)
        # Validate firmware and content output against the independent Python writer.
        subprocess.run([sys.executable, str(ROOT / 'tools/check_browser_firmware.py'), str(out),
                        args.stock_os, args.stock_content], cwd=ROOT, check=True)
        if args.machine_pack:
            from .machine_pack import write
            custom = {m['id'] for m in kit['machines'] if m['origin'] == 'personal'}
            write(kit, out, notices([m for m in machines if m.id in custom]), seal=seal)
    except (ValueError, OSError, subprocess.CalledProcessError) as error:
        # The unnamed builder and its inputs stay in --out for inspection.
        parser.exit(1, f'ERROR: {error}\nIncomplete export left in {out}; use a new --out or --overwrite to retry.\n')
    (out / 'builder.pending.html').rename(out / 'opxy-builder.html')
    print('Browser builder: ' + str(out / 'opxy-builder.html'))
    if args.seal:
        print('Sealed machine pack: ' + str(out / 'sealed-machines.zip') + ' (share only this file: the rest of the '
              'output holds its machines unsealed)')
    elif args.machine_pack:
        print('Machine pack: ' + str(out / 'machines.zip'))
    if args.personal:
        print('Personal kit: for your own collection and device; published kits come from release verification.')
    return 0
