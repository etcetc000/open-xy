"""Open-XY native / loaded: a machine kept in its own file (docs/loadable.md), compiled and linked apart from the base."""
import dataclasses
import subprocess
import json
import tempfile
import threading
from pathlib import Path
from .. import (benchmark, contract, extensions, l2_escape, l2_hot, l2_loader, machine_modules, rom_float, runtime,
                screen, stock_content, track_stage)
from ..adapters import aux_preset_files, preset_files, track_control
from ..catalog import official
from ..formats import elf32, require, sha
from ..loadable import container, eligible, packing, part_link, verifier, xymod
from ..machines import sample_path
from ..pipeline import ROOT, config, fresh_output, read, save_json, tool_paths
from .artwork import page_artwork, validate_panel
from .compile import (
    adapter_source, check_sources, compile_cxx, compile_machine_cxx, compiler_paths, finish_machine_object
)
from .jobs import in_parallel
from .layout import grayscale_machine
from .objects import (
    audio_stack_bounds, check_native_object, native_entries, no_truncated_relocations, normalize_object, object_memory,
    runtime_objects
)
from .services import stock_imports
from .settings import KERNEL_ASM, Collection, collection_inputs, extensions_of, loaded_modules
from .units import UNIT_HEADERS, build_sdk_unit, includes_header, plan


def with_loadable(machines, ids):
    """The collection with the machines and extensions named run-time loadable (tooling/loadable/). An extension
    leaves the base's own, so the base is the same without it."""
    ids = list(ids)
    known = [m.id for m in (*machines, *extensions_of(machines))]
    require(set(ids) <= set(known), 'A loadable machine or extension must be in the collection')
    require(len(set(ids)) == len(ids), 'A loadable machine or extension is named twice')
    require(all(known.count(id) == 1 for id in ids), 'A loadable machine and extension have the same ID')
    # Its slot (from 1): the device loads the enabled mods in bytewise order of their ids (tooling/contract.py plan).
    order = sorted(ids, key=lambda i: i.encode('ascii'))
    placed = lambda modules: [dataclasses.replace(m, loadable=order.index(m.id) + 1) if m.id in ids else m for m in modules]
    chosen = placed(extensions_of(machines))
    machines = Collection(placed(machines), [e for e in chosen if not e.loadable], collection_inputs(machines),
                          [e for e in chosen if e.loadable])
    eligible.check_machines(loaded_modules(machines))
    return machines


def extension_units(e):
    """The one unit of a loaded extension: its generated object, as a base links it (extensions.generate_extension)."""
    return [(f'{e.id}/extension.o', e, 'extension')]


def compile_unit(directory, gcc, tools, name, m, step):
    """Compile one unit (plan) of the loaded machine `m` into `directory`: the same bytes in every build, since
    nothing of a base's selection reaches it. Returns the object as compiled; machine_parts finishes it."""
    from . import execute, includes
    obj = Path(directory) / name
    obj.parent.mkdir(parents=True, exist_ok=True)
    kind, _, rest = step.partition(':')
    if kind == 'extension':
        source = extensions.generate_extension(obj.parent, m)
        compile_cxx(gcc['cxx'], tools['as'], str(source), obj, [*includes(), str(m.root)])
    elif kind == 'source':
        compile_machine_cxx(gcc, tools, m, m.source(rest), obj, False)
    elif kind == 'native':
        unit = next(u for u in m.native if u.name == rest)
        execute([tools['as'], '-mcpu=bf707', '-I', ROOT, '-o', obj, unit.path])
        check_native_object(execute([tools['objdump'], '-h', '-t', obj]), unit, f'{m.id}/native/{unit.name}.s')
    elif kind == 'module':
        module, source, _users = machine_modules.selection([m])[rest]
        compile_cxx(gcc['cxx'], tools['as'], source, obj, ['sdk/include'], module.flags)
        machine_modules.check_object(read(obj), module.namespace)
    else:
        compile_machine_cxx(gcc, tools, m, str(adapter_source(obj.parent, m, step, False, set())), obj, False)
    return read(obj)


def machine_parts(directory, gcc, tools, units, m, compiled):
    """The loaded machine `m`'s parts, {name: [object names]}, written into `directory` ready to link: a synth's
    'audio' and 'GUI', any other kind's one 'machine' with every object a build links in for it.
    `compiled`: compile_unit's object of each of its units, by name. The parts are linked apart, so each folds its own
    inline definitions (a unit both parts hold, such as the engine a display draws with, is written once for each) and
    carries its own copy of what it uses beyond the export table: the SDK tables, arithmetic routines and the sample
    kernel, which a base links only for a built-in machine that includes its header (UNIT_HEADERS)."""
    directory = Path(directory).resolve()
    steps = {name: step for name, owner, step in units if owner is m}
    chosen = ({'audio': [name for name, step in steps.items() if eligible.is_body(m, step)],
               'GUI': eligible.gui_objects(compiled, units, m)} if eligible.in_parts(m) else {'machine': list(steps)})
    numbers = () if eligible.in_parts(m) else eligible.machine_numbers(m, config()['identities']['effect_page'])
    parts, outside = {}, []
    for part, names in chosen.items():
        folder = f'{m.id}/{part.lower()}'
        seen, objects = {}, []
        for name in names:
            # The objects with audio code stay beside their assembly, which the on-chip loader's plan reads (l2_part).
            to = name if part != 'GUI' else f'{folder}/{name.removeprefix(m.id + "/").replace("/", "_")}'
            obj = directory / to
            obj.parent.mkdir(parents=True, exist_ok=True)
            stock_imports(name, steps[name], runtime.symbols(compiled[name])[1],
                          [m] if m.kind == 'extension' else ())
            module = steps[name].startswith('module:')
            obj.write_bytes(normalize_object(compiled[name]) if module else
                            finish_machine_object(compiled[name], m, steps[name], seen))
            no_truncated_relocations(tools, obj, to)
            objects.append(to)
        (directory / folder / 'sdk').mkdir(parents=True, exist_ok=True)
        imports = set().union(*(runtime.symbols(read(directory / o))[1] for o in objects))
        for unit, header in UNIT_HEADERS.items():
            to = f'{folder}/sdk/{unit}.o'
            if includes_header([m], header):
                build_sdk_unit(gcc, tools, ('as', KERNEL_ASM), directory / to)
                if runtime.symbols(read(directory / to))[0] & imports:
                    objects.append(to)
        members = runtime_objects(directory / folder, gcc, tools, [(directory / o, m, None) for o in objects],
                                  {*xymod.EXPORT_NAMES, *numbers})
        objects += [f'{folder}/{runtime.object_name(member)}' for member in members]
        try:
            part_link.check_imports(m, [read(directory / o) for o in objects], part, numbers)
        except part_link.OutsideExports as error:
            outside.append(str(error))
        parts[part] = objects
    if outside:
        raise part_link.OutsideExports('\n'.join(outside))
    return parts


def l2_part(directory, tools, m, objects):
    """Plan the package's hot code once, independently of the base. Retain the small
    table cap so existing blobs still fit the first arena. Larger code can use a
    verified wide arena, otherwise the runtime keeps executing from the heap."""
    from . import execute
    directory = Path(directory)

    def l2(name, address):
        names = list(objects)
        program = l2_hot.Program(l2_hot.read_objects(directory, names, ()),
                                 {n: (directory / n).with_suffix('.s') for n in names
                                  if (directory / n).with_suffix('.s').is_file()}, (), set())
        if m.kind not in l2_loader.SERVED_KINDS:
            return None, dict(reason='no plan')
        sections, symbols = elf32(read(directory / f'{name}.elf'))
        symbols = dict(symbols, **{l2_loader.number_symbol(m): dict(value=0)})
        # The part's map names each object by its path: the plan names them as the module's map does.
        prefix = directory.as_posix().rstrip('/') + '/'
        sections_at = {(o[len(prefix):] if o.startswith(prefix) else o, s): at for (o, s), at in
                       l2_loader.input_sections((directory / f'{name}.elf.map').read_text(encoding='utf-8')).items()}
        view = l2_loader.Link(program.objects, sections_at, l2_loader.Image(sections), symbols)
        text = execute([tools['objdump'], '-d', directory / f'{name}.elf'])

        def build(stage=None):
            found, left = l2_loader.plans(program, [m], stage=stage[1] if stage else None)
            if m.id not in found:
                return None, left[0]['reason'] if left else 'no plan'
            plan = found[m.id]
            code = l2_escape.Code(text)
            proven = l2_loader.verdicts(plan, view, code)
            return l2_loader.finalize_package(plan, proven, view, code, program.units, stage)

        stage = track_stage.package_entry(m)
        b, reason = build(stage)
        # Do not lose a valid voice plan if adding a stage would overfill L2PL.
        if stage and (not b or any(len(b[k]) > limit for k, limit in container.L2PL_LIMITS.items())):
            b, reason = build()
        if not b:
            return None, dict(reason=reason)
        return b, dict(bytes=b['bytes'], code_bytes=b['code_bytes'], veneers=b['veneers'],
                       tables=len(b['tables']), tables_kept=len(b['tables_kept']))
    return l2


def link_file(directory, tools, m, parts, exports_elf, exports, metadata=None):
    """The loaded machine's file from its parts (machine_parts), linked against part_link.write_exports_object's `exports`,
    so it holds nothing of a base: its bytes and summary, its audio entry's stack bound included (calls into the
    base's routines are leaves, but for the ROM float entries, which count their routine's measured stack)."""
    from . import execute
    directory, address = Path(directory), part_link.SYNTHETIC_LINK_ADDRESS
    room = {part: part_link.room((read(directory / o) for o in objects), object_memory) for part, objects in parts.items()}
    whole = 'machine' in parts
    key = 'machine' if whole else 'audio'
    numbers = eligible.machine_numbers(m, config()['identities']['effect_page']) if whole else None
    data, image, summary = packing.link_body(
        directory, tools, execute, m, parts[key], address, room[key], exports, exports_elf,
        gui_objects=parts.get('GUI', ()), gui_room=room.get('GUI', 0), numbers=numbers,
        l2=None if m.kind == 'extension' else l2_part(directory, tools, m, parts[key]), metadata=metadata)
    elf = directory / f'{m.id}.loadable.{address:x}.elf'
    symbols = elf32(read(elf))[1]
    stack = audio_stack_bounds(execute([tools['objdump'], '-h', '-dr', elf]), image, address, symbols, [m],
                               native_entries([m], symbols),
                               {exports[xymod.EXPORT_NAMES.index(entry)]: size
                                for entry, size in rom_float.stack_bytes(config()).items()})
    if m.id in stack:  # not an extension without audio code
        summary['audio_stack_bytes'] = stack[m.id]
    return data, summary


def state_entry(m, rules):
    """The numbers state.json holds for loaded machine `m` (not an extension): its layout's, without a page on a
    stock page, by the one rule builder/core.mjs packagedNumbers keeps too (contract.state_numbers)."""
    pool = xymod.KINDS[m.kind].pool
    return contract.state_numbers({pool: m.identity[pool], 'page': m.identity['page']}, rules)


def link_loaded(directory, tools, machines, parts):
    """Every loaded machine of a build, in slot order: {its ID: its summary}, its file and the contract's two files
    written into `directory`."""
    from . import execute
    directory = Path(directory)
    summaries, numbers = {}, {}
    loaded = loaded_modules(machines)
    if loaded:
        exports_elf, exports = part_link.write_exports_object(directory, tools, execute)
    for m in loaded:
        _data, summary = link_file(directory, tools, m, parts[m.id], exports_elf, exports)
        summaries[m.id] = summary
        if m.kind == 'extension':  # no number, so none in state.json
            continue
        # state.json holds the layout's numbers for it (seeded, never renumbered: tooling/contract.py).
        # One on a stock page has none of its own there, so it is given one.
        pool = xymod.KINDS[m.kind].pool
        summary.update({pool: m.identity[pool]}, page=m.identity['page'])
        numbers[m.id] = state_entry(m, config()['identities'])
    if summaries:
        # The contract's files a build ships (sdk.py device push merges them with the device's).
        (directory / contract.SETTINGS).write_bytes(contract.merge_settings(None, summaries))
        (directory / contract.STATE).write_bytes(contract.seed(None, numbers))
    return summaries


def benchmark_placement(symbols, linked, summaries, preload):
    """How each benchmarked machine is placed (docs/profiling.md): built in, at its voice
    entries' addresses in the module (`symbols`); or loaded, by its slot (bytewise order of the ids) and the room
    its part takes. The device decides a loaded part's address: the GUI log's `load` line
    gives it (`at=`), the role the benchmark runs on."""
    placement = {}
    for m in benchmark.benchmarked(linked, preload):
        if eligible.loaded(m):
            summary = summaries[m.id]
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


def machine_content(m, profile=None):
    """A machine's content files below content/ (composed display SVG, presets and samples), without
    reading any stock files, checked against stock_content."""
    outputs = {}
    if m.kind == 'extension':  # its page's artwork
        if m.master_processor is not None:
            path = m.root / m.master_processor['artwork']
            outputs['display/' + path.name] = extensions.validate_master_artwork(path)
        if m.sample_studio:
            outputs['display/' + extensions.SAMPLE_STUDIO_ARTWORK] = (m.root / extensions.SAMPLE_STUDIO_ARTWORK).read_bytes()
        for path in outputs:
            stock_content.check_output('content/' + path, 'Extension ' + m.id, profile)
        return outputs
    if m.display != 'stock':
        outputs[f'display/{m.native_name}.svg'] = screen.compose(
            page_artwork(m), full_canvas=bool(m.definition['resources'].get('display', {}).get('fullCanvas')),
            kit=m.kind == 'drum')
    for path, preset in preset_files(m).items():
        outputs[path.removeprefix('content/')] = (json.dumps(preset, indent=2) + '\n').encode('utf-8')
    for name, sample in (m.samples or {}).items():  # as they are (SDK 1.10)
        outputs[sample_path(m.id, name).removeprefix('content/')] = sample.path.read_bytes()
    for path, data in aux_preset_files(m).items():
        outputs[path.removeprefix('content/')] = data
    for path in outputs:
        stock_content.check_output('content/' + path, 'Machine ' + m.id, profile)
    return outputs


def loadable_files(directory, machines, report, profile=None):
    """Each loadable machine's package (its content, machine_content, carried in CONT) at
    modules/<id>.xymod, and the build's settings.json and state.json, at their device paths
    below the device root, as sdk.py device push writes them (merging the two JSON files with
    the device's: tooling/device.py)."""
    chosen = report.get('loadable', {})
    files = {}
    for m in loaded_modules(machines):
        if m.id in chosen.get('machines', {}):
            data = packing.with_content(read(Path(directory) / f'{m.id}{xymod.EXTENSION}'), machine_content(m, profile))
            files[f"{chosen['folder']}/{contract.MODULES}/{m.id}{xymod.EXTENSION}".split('/', 2)[2]] = data
    if files:
        for name in (contract.SETTINGS, contract.STATE):
            files[f"{chosen['folder']}/{name}".split('/', 2)[2]] = read(Path(directory) / name)
    return files


def package_record(m, data, verified, entry):
    """The package index's row for one packaged machine (`entry`: its catalog entry, or None)."""
    head = container.unpack(data)['manifest']
    record = dict(id=m.id, name=head['name'], kind=head['kind'], file=m.id + xymod.EXTENSION,
                  **{key: verified[key] for key in ('bytes', 'sha256', 'crc32', 'format', 'interface')},
                  imports=head['imports'], version=head['version'], sdk=head['sdk'], own_page=head['own_page'],
                  has_gui_part=verified['has_gui_part'], has_l2=verified['has_l2'],
                  **{key: head[key] for key in ('needs', 'memory', 'content', 'licence', 'description')},
                  # The file's name is a machine's ID; people see its title, else the name its definition gives.
                  **({'title': m.title} if m.title and m.title != head['name'] else {}),
                  **({'player': head['player']} if 'player' in head else {}))
    # The builder checks exclusive controls before install, including packaged LFO providers.
    if head['kind'] == 'extension' and 'multi_lfo' in head.get('uses', ()):
        record['capabilities'] = ['multi_lfo']
    source = ('repository', 'tag', 'commit', 'path', 'maintainer')
    if entry and all(key in entry for key in source):
        record['source'] = {key: entry[key] for key in source}
        # What the builder shows and sorts by, as for a linked machine (browser_kit.machine_entry): Open-XY's own are
        # Core and selected at first.
        record['origin'] = 'official' if official(entry) else 'catalog'
        record.update({key: entry[key] for key in ('updated', 'cpu', 'keywords') if key in entry})
    return record


# What a machine's file in its grayscale design shares with its own file: the page installs either under the same row.
SHARED_FIELDS = ('id', 'name', 'kind', 'imports', 'needs', 'version', 'sdk', 'own_page', 'player', 'licence')


def grayscale_record(m, data, verified, own):
    """The `grayscale` listing of a machine's index row: the file of its grayscale design with its own display headers
    (layout.grayscale_machine), whose code a page cannot make from the machine's own file `own`."""
    head, base = (container.unpack(d)['manifest'] for d in (data, own))
    for key in SHARED_FIELDS:
        require(head.get(key) == base.get(key), f"{m.id}: its grayscale design's file has another {key} than its own")
    return dict(file=m.id + xymod.GRAYSCALE, **{key: verified[key] for key in ('bytes', 'sha256', 'crc32')},
                memory=head['memory'])


def package_refusal(m):
    """Why a machine or extension cannot be a `.xymod` file, from what it declares, or None. Anything else that stops
    package_machines is a failure."""
    m = dataclasses.replace(m, loadable=1)
    reason = eligible.refusal(m)
    if reason is None and eligible.in_parts(m) and track_control(m) and not eligible.draws_part(m):
        reason = 'a loadable machine with track control needs a display the runtime draws'
    return reason


def seal_places(directory, m, data):
    """What sealing the package `data` of machine `m` into a site bundle with generated content needs
    (tooling/site_bundle.py leave_out_packages), from its link in `directory`: each part's data symbols
    (part_link.data_places), where its artwork's fragment sits in its display file and its own presets' names. It
    names content, so it stays with the sealer and is never published."""
    address, sections = part_link.SYNTHETIC_LINK_ADDRESS, container.section_bytes(data)
    symbols = {tag: part_link.data_places(Path(directory) / f'{m.id}.{part}.{address:x}.elf', address,
                                          xymod.PART.unpack_from(sections[tag.encode()])[0])
               for tag, part in (('MACH', 'loadable'), ('AUDP', 'loadable'), ('GUIP', 'gui')) if tag.encode() in sections}
    out = dict(id=m.id, sha256=sha(data), symbols=symbols)
    if m.display != 'stock':  # machine_content's display file: the fragment before the template's end
        canvas = m.definition['resources'].get('display', {}).get('fullCanvas')
        artwork = page_artwork(m)
        out['artwork'] = dict(path=f'display/{m.native_name}.svg', size=len(artwork),
                              offset=(screen.CANVAS if canvas else screen.template()).index(b'</svg>'))
        # Its browser preview's digest of the artwork file (preview.graphics_metadata) is of the artwork without a
        # paged player's header: the bytes cut out of the artwork to get it.
        fragment = (m.root / 'panel.svg.fragment').read_bytes()
        if fragment != artwork:
            cut = artwork_cut(artwork, fragment)
            if cut is not None:
                out['artwork']['digest_cut'] = cut
    if m.presets and preset_files(m):
        out['presets'] = sorted(m.presets)
        out['made_default'] = 'default' not in m.presets  # preset_files adds the init preset as default.json
    return out


def artwork_cut(artwork, fragment):
    """[start, length] such that `artwork` without those bytes is `fragment`, or None."""
    length = len(artwork) - len(fragment)
    if length <= 0:
        return None
    start = next((i for i, (a, b) in enumerate(zip(artwork, fragment)) if a != b), len(fragment))
    for at in range(start, -1, -1):
        if artwork[:at] + artwork[at + length:] == fragment:
            return [at, length]
    return None


def package_machines(out, toolchain, compiler, machines, *, catalog_entries=None, overwrite=False, profile=None,
                     refused=None, preview_cxx=None, no_preview=None, places=False):
    """Build standalone format-4 `.xymod` packages for `machines` (any number,
    without `--stock-os`, a base `module.elf`, or the loader's slot limit) into `out`, verify
    each on the current runtime interface, and write `out/index.json`. One whose parts need a routine the export
    table doesn't have stops it, or, with `refused` (a dict), is left out and its reason noted there by ID.
    With `preview_cxx` (Clang++ with wasm32), each machine's browser preview file is written beside its package and
    listed in its row (tooling/package_preview.py); one without is listed without, and why noted in `no_preview` (a
    dict) by ID. A machine whose grayscale design has its own display headers gets a second file, built with them,
    listed in its row's `grayscale`, with a preview file of its own. With `places`, each file's seal_places is written
    beside it as `<id>.places.json` (`<id>.grayscale.places.json`), the file unchanged."""
    from . import execute
    machines = [dataclasses.replace(m, loadable=1) for m in machines]
    require(machines, 'At least one machine is required to package')
    require(len({m.id for m in machines}) == len(machines), 'Duplicate machine ID in package list')
    for m in machines:
        reason = package_refusal(m)
        require(reason is None, f'{m.id}: {reason}')
        if m.display != 'stock':
            validate_panel(m)
    collection = Collection([m for m in machines if m.kind != 'extension'], (), None,
                            [m for m in machines if m.kind == 'extension'])
    check_sources(collection)  # an extension's are checked as it is read (extension_at)
    require(not any(Path(out).resolve().is_relative_to(m.root) for m in machines), 'Keep build output outside every machine folder')
    profile = config() if profile is None else profile
    tools, gcc = tool_paths(toolchain), compiler_paths(compiler)
    output = fresh_output(out, overwrite, [toolchain, compiler, *(m.root for m in machines)])
    catalog_by_id = dict(catalog_entries or {})
    interface = f'{xymod.ABI_MAJOR}.{xymod.ABI_MINOR}'
    results = {}
    lock = threading.Lock()

    with tempfile.TemporaryDirectory(prefix='opxy-xymod-') as temporary:
        scratch = Path(temporary).resolve()
        exports_elf, exports = part_link.write_exports_object(scratch, tools, execute)

        def build_file(m, work):
            """One file of machine `m` built in `work`: its bytes and what verifying it says."""
            work.mkdir(parents=True)
            units = (extension_units(m) if m.kind == 'extension' else
                     [unit for unit in plan([m], profile) if unit[1] is m])
            compiled = {name: compile_unit(work, gcc, tools, name, m, step) for name, _m, step in units}
            entry = catalog_by_id.get(m.id)
            metadata = dict(
                version=entry['tag'] if entry and 'tag' in entry else (getattr(m, 'version', '') or '0.0.0'),
                source=entry['repository'] if entry and 'repository' in entry else '',
                licence=packing.machine_licence(m),
                description=m.description,
            )
            parts = machine_parts(work, gcc, tools, units, m, compiled)
            data, _summary = link_file(work, tools, m, parts, exports_elf, exports, metadata=metadata)
            data = packing.with_content(data, machine_content(m, profile))
            return data, verifier.verify_package(data, m.id, exports=exports, address=part_link.SYNTHETIC_LINK_ADDRESS)

        def build_one(m):
            work, grey, built = scratch / m.id, None, {}
            try:
                built[m.id] = (m, work, *build_file(m, work))
                if getattr(m, 'grayscale_include', None) and m.display != 'stock':
                    grey = grayscale_machine(m, scratch / 'grayscale-machines' / m.id)
                    validate_panel(grey)
                    grey_work = scratch / 'grayscale' / m.id
                    try:
                        built[m.id + '.grayscale'] = (grey, grey_work, *build_file(grey, grey_work))
                    except part_link.OutsideExports as error:
                        reason = str(error).replace(f'{m.id}: ', '')
                        raise part_link.OutsideExports(f'{m.id}: its grayscale design: {reason}') from error
            except part_link.OutsideExports as error:
                if refused is None:
                    raise
                with lock:
                    refused[m.id] = str(error).replace(f'{m.id}: ', '')
                return
            for stem, (of, folder, data, _verified) in built.items():
                (output / (stem + xymod.EXTENSION)).write_bytes(data)
                if places and m.kind != 'extension':
                    save_json(output / f'{stem}.places.json', seal_places(folder, of, data))
            _m, _work, data, verified = built[m.id]
            record = package_record(m, data, verified, catalog_by_id.get(m.id))
            if grey is not None:
                record['grayscale'] = grayscale_record(m, *built[m.id + '.grayscale'][2:], data)
            if preview_cxx is not None:
                from .. import package_preview
                try:
                    fields = package_preview.write(output, m, preview_cxx)
                    if grey is not None and 'preview' in fields:  # both or neither: the page shows what it installs
                        record['grayscale']['preview'] = package_preview.write_grayscale(output, grey, preview_cxx)
                    record.update(fields)
                    reason = None if 'preview' in record else package_preview.why_none(m)
                except (ValueError, OSError, subprocess.SubprocessError) as error:  # never refused for want of a preview
                    package_preview.discard(output, m.id)
                    record.update(package_preview.list_fields(m))
                    reason = str(error)
                if reason is not None and no_preview is not None:
                    with lock:
                        no_preview[m.id] = reason
            with lock:
                results[m.id] = record

        in_parallel([[m] for m in machines], build_one)

    require(results, 'No machine here can be a file: ' + '; '.join(f'{k}: {v}' for k, v in sorted((refused or {}).items())))
    index = dict(
        schema=verifier.INDEX_SCHEMA,
        schema_version=1,
        device=xymod.DEVICE,
        format=xymod.STANDARD,
        interface=interface,
        imports={xymod.IMPORT: interface},
        packages=[results[pid] for pid in sorted(results, key=lambda name: name.encode('ascii'))],
    )
    save_json(output / 'index.json', index)
    verifier.verify_package_index(output, exports=exports, address=part_link.SYNTHETIC_LINK_ADDRESS)
    return index
