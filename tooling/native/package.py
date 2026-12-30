"""Open-XY native / package."""
import json
import tempfile
from pathlib import Path
from .. import benchmark, full_memory, local_platform
from .. import hot_code, l2_loader, object_cache, runtime, startup_label
from ..firmware import active_services, assemble, patch_active
from ..formats import require, sha
from ..loadable import loader_source, xymod
from ..machines import FIXED_NUMBERS, layout_document
from ..memory import EXPANDED, FULL, STANDARD, build_memory, mib_name as memory_label_size, summary as memory_label
from ..pipeline import ROOT, child, config, document, fresh_output, host_platform, read, save_json
from .artwork import prepare_assets
from .loaded import loadable_files, with_loadable
from .settings import ANALYSIS, TARGET, collection_inputs, subset
from .units import has_loader, hot_code_on


def linked_in(machines, report):
    """The machines a compile report's module links, in collection order."""
    return subset(machines, [m for m in machines if m.id in report['linked']])


def package_loadable_base(package):
    """Whether a package was built with --loader-base, as its manifest records it."""
    manifest = Path(package) / 'manifest.json'
    return bool(document(manifest).get('loadable', {}).get('base')) if manifest.is_file() else False


def package_collection(package, *, for_builder=False):
    """Read the collection and its distribution policy together, before loading any sources."""
    manifest = document(Path(package) / 'manifest.json')
    if for_builder:
        require(not local_platform.ACTIVE.get() and 'platformExtensions' not in manifest,
                'Local platform extensions cannot be exported to the browser builder')
    entries = manifest.get('collection')
    require(isinstance(entries, list) and (entries or package_loadable_base(package)), 'Invalid package collection')
    return entries


def package_version(package):
    """The release version a package was built as, as its manifest records it."""
    return startup_label.checked(document(Path(package) / 'manifest.json').get('version', startup_label.UNVERSIONED))


def package_memory(package):
    """The memory a package was built for, as its manifest records it: standard unless it names
    expanded or full memory."""
    manifest = document(Path(package) / 'manifest.json')
    if 'memory' not in manifest:
        return STANDARD
    if manifest['memory'] == FULL:
        require('reserved_bytes' not in manifest, 'Invalid package memory')
        return FULL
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


# What a capability keeps in the module reservation's free tail at run time, which no loader record shows: service ->
# function(profile) -> [(lo, hi)]. hot_code's moved code never overlaps an active service's ranges
# (hot_code.home_address); a kit carries them for the builder (kit.tailClaims).
TAIL_CLAIMS = {}
# l2_loader at 1: stock's debug-log ring; above module in standard/expanded, below module_base in full memory.
TAIL_CLAIMS[l2_loader.SERVICE] = lambda profile: (
    [(full_memory.ring_home(profile), full_memory.ring_home(profile) + l2_loader.RING_BYTES)]
    if full_memory.ring_home(profile) >= profile['module_base'] else []
)


def tail_claims(profile, services):
    """The free-tail ranges the active `services` claim (TAIL_CLAIMS), sorted."""
    return sorted(r for s, claimed in TAIL_CLAIMS.items() if s in services for r in claimed(profile))


# The package's copy of the collection's hot-code plan, byte for byte: sdk.py verify rebuilds from it, never from
# the path the build read it at.
HOT_CODE_PLAN = 'analysis/hot-code-plan.json'


# The stock bootloader reads at most 8 MiB of os.ldr, including the stock bytes and record headers.
BOOT_IMAGE_LIMIT = 8 * 1024 * 1024


def check_boot_size(image):
    require(len(image) <= BOOT_IMAGE_LIMIT,
            f'os.ldr exceeds the 8 MiB boot limit ({len(image)} bytes total). '
            'Remove machines or extensions.')


def hot_code_step(directory, stock, linked, profile, patch_profile, machines, plan=None, orig_stock=None):
    """The hot_code capability's post-link step (tooling/hot_code.py) on the assembled image: the image to install
    and the analysis files that record it (the image before the step, the plan as read (HOT_CODE_PLAN), and the
    pinned plan, report and verification). `plan`: the plan file, by default the collection's; sdk.py verify
    passes the package's copy. With the capability off (not selected, or no plan): the image unchanged, and no files."""

    from . import active_services, service_users
    check_boot_size(linked)
    if not hot_code_on(machines, profile):
        return linked, {}
    plan = Path(plan or collection_inputs(machines)[hot_code.SERVICE])
    require(plan.is_file(), 'No hot-code plan at ' + str(plan))
    if has_loader(machines):
        loader_source.check_hot_code(hot_code.read_plan(plan, config()), config())
    image, record = hot_code.run(linked, stock, Path(directory) / 'module.elf', plan, profile, patch_profile,
                                 tail_claims(profile, active_services(profile, service_users(machines))),
                                 orig_stock_raw=orig_stock)
    check_boot_size(image)
    return image, {'analysis/linked-os.ldr': linked, HOT_CODE_PLAN: read(plan),
                   'analysis/hot-code.json': json.dumps(record, indent=1).encode('utf-8') + b'\n'}


def verification(stock, catalog, package, toolchain, compiler, *, require_record=True):
    from . import compile_collection, configuration, package_collection, package_layout
    manifest = document(package / 'manifest.json')
    require(manifest.get('schema') == 1 and manifest.get('target') == TARGET, 'Unexpected manifest')
    provenance = document(package / 'analysis/compile-report.json')
    require(isinstance(provenance, dict), 'Unexpected compile report')
    built_on = provenance.get('host')
    require(built_on == host_platform(), f'Verify this package on its original build platform ({built_on})')
    require(manifest.get('platformExtensions') == local_platform.evidence().get('platformExtensions'),
            'Local platform extension provenance differs from manifest')
    require(manifest.get('drum_probes') == benchmark.probe_manifest().get('drum_probes'),
            'Fixed drum probe configuration differs from manifest')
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
    profile, machines, definitions = configuration(package_collection(package), package_layout(package), memory, late,
                                                   loader_base=bool(chosen.get('base')),
                                                   loadable=chosen.get('machines', ()))
    machines = with_loadable(machines, chosen.get('machines', ()))
    # A rebuild that compiles again every unit this build compiled, and every kept unit (object_cache) no earlier
    # verification proved; only proven kept units are taken. The comparison below proves the rest.
    with tempfile.TemporaryDirectory(prefix='opxy-verify-') as temporary, object_cache.verifying() as tally:
        temporary = Path(temporary)
        module, report, patch_profile = compile_collection(temporary, toolchain, compiler, profile, machines,
                                                           definitions, package_version(package), profiling, sweep,
                                                           mix, chosen.get('root', xymod.DEFAULT_ROOT),
                                                           chosen.get('preload', False), chosen.get('disagree'),
                                                           chosen.get('heap_budget'), chosen.get('drop'),
                                                           chosen.get('leave'))
        require(report['profiling'] is profiling, 'Compile profiling differs from manifest')
        expected_assets = prepare_assets(catalog, profile, linked_in(machines, report))
        base = full_memory.base_image(stock, profile)
        hot_bytes = hot_code.Facts(profile).home_bytes if hot_code_on(machines, profile) else 0
        sized_prof, sized_patch, pool_base, _ = full_memory.sized_profile(
            profile, patch_profile, report['sizes']['allocated_span_bytes'], hot_bytes)
        expected_assets['os.ldr'] = assemble(base, module, sized_patch, sized_prof, len(sized_prof['patches']),
                                               set(report['services']), profiling)
        expected_assets['os.ldr'] = full_memory.expand_heap_fill(expected_assets['os.ldr'], sized_prof, pool_base)
        # The plan the package pinned, from the package: the collection's file may have moved or changed since.
        expected_assets['os.ldr'], hot_files = hot_code_step(temporary, base, expected_assets['os.ldr'], sized_prof,
                                                             sized_patch, machines, child(package, HOT_CODE_PLAN),
                                                             orig_stock=stock)
        expected_assets.update(loadable_files(temporary, machines, report, profile))
        expected = {'candidate/' + name: data for name, data in expected_assets.items()}
        expected.update(hot_files)
        if runtime.uses_archive(report.get('runtime', ())):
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
                  exact_edits=sum(patch_active(p, set(report['services']), profiling) for p in sized_prof['patches']),
                  single_shared_reservation_bytes=sized_prof['reserved_bytes'],
                  sizes=report['sizes'], device_operations=False, hardware_tested=False, cpu_timing_measured=False,
                  brick_risk_eliminated=False)
    if memory == FULL:
        result['memory'] = memory_label(sized_prof)
        result['pool_base'] = f"{sized_prof['full_memory']['pool_base']:#x}"
        result['pool_bytes'] = sized_prof['full_memory']['pool_size']
    elif memory == EXPANDED:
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
          overwrite=False, memory=None, late=False, mix=False, loadable_ids=(), loadable_root=xymod.DEFAULT_ROOT,
          loadable_preload=False, loadable_disagree=None, loader_base=False, loadable_heap_budget=None,
          loadable_drop=None, loadable_leave=None):
    """A firmware package. Its machines take their numbers from `layout` (by machine ID);
    the package's layout.json is that layout after this build, for the next one. `memory`
    is standard (the default), or one of the builder's experimental larger ones, which the manifest and
    layout.json then record as the builder records it; a base with the startup loader has full
    memory by default (memory.build_memory). Only a
    package for hardware profiling sweeps synth controls: `sdk.py build` turns it on with
    profiling; release kits leave it off, so their sweep tables are empty and their voices
    never check the sweep override. `late`: with profiling, the late-block counter
    (docs/profiling.md#late-blocks-while-you-play), which `sdk.py build` turns on with profiling.
    Likewise only such a package ends its diagnostic with the mixed workload (`mix`, docs/profiling.md).
    `loader_base` and the `loadable_` options: a base that loads synths from their files, and those files
    (docs/loadable.md; compile_collection)."""
    from . import compile_collection, configuration
    require(type(profiling) is bool, 'Profiling must be a boolean')
    require(profiling or not late, 'The late-block counter needs a profiling build')
    entries = [] if entries is None else entries
    memory = build_memory(memory, loader=loader_base or bool(loadable_ids))
    if local_platform.ACTIVE.get():
        require(Path(out).name.endswith('-dev'), 'A local platform extension package must end in -dev')
    profile, machines, definitions = configuration(entries, layout, memory, late, loader_base=loader_base,
                                                   loadable=loadable_ids)
    machines = with_loadable(machines, loadable_ids)
    require(not any(m.contains(out) for m in machines), 'Keep build output outside every machine folder')
    stock = read(stock_os)
    expected_stock = profile['full_memory']['stock_sha256'] if profile.get('full_memory') else profile['stock_sha256']
    require(sha(stock) == expected_stock, 'Stock OS hash mismatch')
    base = full_memory.base_image(stock, profile)
    catalog = read(Path(stock_content) / 'op1_factory.json')
    require(sha(catalog) == profile['stock_catalog_sha256'], 'Stock catalog hash mismatch')
    output = fresh_output(out, overwrite, [toolchain, compiler, stock_os, stock_content, *(m.root for m in machines)])
    analysis = output / 'analysis'
    analysis.mkdir()
    version = startup_label.release_version()
    module, report, patch_profile = compile_collection(analysis, toolchain, compiler, profile, machines,
                                                       definitions, version, profiling, sweep, mix, loadable_root,
                                                       loadable_preload, loadable_disagree, loadable_heap_budget,
                                                       loadable_drop, loadable_leave)
    prepared = prepare_assets(catalog, profile, linked_in(machines, report))
    hot_bytes = hot_code.Facts(profile).home_bytes if hot_code_on(machines, profile) else 0
    sized_prof, sized_patch, pool_base, _ = full_memory.sized_profile(
        profile, patch_profile, report['sizes']['allocated_span_bytes'], hot_bytes)
    prepared['os.ldr'] = assemble(base, module, sized_patch, sized_prof, len(sized_prof['patches']),
                                  set(report['services']), profiling)
    prepared['os.ldr'] = full_memory.expand_heap_fill(prepared['os.ldr'], sized_prof, pool_base)
    prepared['os.ldr'], hot_files = hot_code_step(analysis, base, prepared['os.ldr'], sized_prof, sized_patch, machines,
                                                  orig_stock=stock)
    prepared.update(loadable_files(analysis, machines, report, profile))
    for name, data in prepared.items():
        path = child(output / 'candidate', name)
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
    for name, data in hot_files.items():
        child(output, name).write_bytes(data)
    tracked = (['candidate/' + name for name in prepared] + ['analysis/module.bin', 'analysis/module.elf'] + ANALYSIS +
               list(hot_files))
    if runtime.uses_archive(report.get('runtime', ())):
        (output / 'runtime.LICENSE').write_bytes(read(ROOT / 'sdk/platform/blackfin/runtime.LICENSE'))
        tracked.append('runtime.LICENSE')
    options = dict(machines=list(loadable_ids), root=loadable_root, **{key: value for key, value in dict(
        base=loader_base, preload=loadable_preload, disagree=loadable_disagree, heap_budget=loadable_heap_budget,
        drop=loadable_drop, leave=loadable_leave).items()
        if value not in (None, False)})
    save_json(output / 'manifest.json', dict(schema=1, target=TARGET, version=version, collection=entries, profiling=profiling,
                                             **local_platform.evidence(), **benchmark.probe_manifest(),
                                             **({'benchmark_sweep': True} if sweep else {}),
                                             **({'late_blocks': True} if late else {}),
                                             **({'benchmark_mix': True} if mix else {}),
                                             **({'layout': layout} if layout else {}),
                                             **({'memory': FULL} if memory == FULL
                                                else {'memory': EXPANDED, 'reserved_bytes': profile['reserved_bytes']}
                                                if memory == EXPANDED else {}),
                                             **({'loadable': options} if loadable_ids or loader_base else {}),
                                             files={name: sha(read(output / name)) for name in tracked}))
    save_json(output / 'layout.json', layout_document(numbers_after(layout, machines),
                                                      profile['reserved_bytes'] if memory == EXPANDED else None,
                                                      memory if memory in (EXPANDED, FULL) else None))
    result = verification(stock, catalog, output, toolchain, compiler, require_record=False)
    save_json(output / 'verification.json', result)
    return output, result
