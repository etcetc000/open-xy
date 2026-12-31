"""Open-XY native / link."""
import re
import subprocess
import tempfile
from pathlib import Path
from .. import extensions, full_memory, l2_loader, object_cache, records, rom_float, runtime
from ..firmware import active_services
from ..formats import require
from ..loadable import eligible, loader_source, xymod
from ..memory import EXPANDED_SCRIPT, FULL, FULL_SCRIPT, STANDARD, linker_text, memory_of
from ..pipeline import NO_WINDOW, ROOT, config, execute, read
from .objects import memory_by_owner, memory_summary, module_bytes, normalize_object, selected_members
from .services import (
    STOCK_SYMBOL, absent_extension_symbols, absent_numbers, data_symbols, number_suffixes, selection_variants,
    service_fallbacks, stock_imports, stock_symbols
)
from .settings import LINKER, extensions_of, subset
from .units import base_plan, built_in, has_loader, master_shared


def records_object(directory, tools, machines):
    """The selection's records object (records.OBJECT, tooling/records.py), assembled into
    `directory` with the pinned assembler: the only object a selection decides."""
    from . import execute
    directory = Path(directory)
    source = (directory / records.OBJECT).with_suffix('.s')
    source.parent.mkdir(exist_ok=True)
    others = has_loader(machines) or bool(extensions_of(machines))  # an extension needs no machine beside it
    source.write_text(records.assembly(built_in(machines), others), encoding='utf-8', newline='\n')
    execute([tools['as'], '-mcpu=bf707', '-o', directory / records.OBJECT, source])
    obj = directory / records.OBJECT
    obj.write_bytes(normalize_object(read(obj)))


def loadable_records_object(directory, tools, profile, machines, services):
    """The selection's loader records object (loader_source.RECORDS_OBJECT, tooling/loadable/), assembled
    into `directory` with the pinned assembler."""
    from . import execute
    directory = Path(directory)
    source = (directory / loader_source.RECORDS_OBJECT).with_suffix('.s')
    source.parent.mkdir(exist_ok=True)
    source.write_text(loader_source.records_assembly(
        machines, services=services, l2=l2_loader.SERVICE in services, rules=profile['identities']),
        encoding='utf-8', newline='\n')
    execute([tools['as'], '-mcpu=bf707', '-o', directory / loader_source.RECORDS_OBJECT, source])
    obj = directory / loader_source.RECORDS_OBJECT
    obj.write_bytes(normalize_object(read(obj)))


def linker_script(directory, profile):
    """The reviewed linker script for standard memory; for expanded or full memory, the
    same script with its module region (and relocated tables for full) updated, written beside the objects."""
    reviewed = config()
    memory = memory_of(profile, reviewed)
    if memory == STANDARD:
        return ROOT / LINKER
    script = Path(directory) / (FULL_SCRIPT if memory == FULL else EXPANDED_SCRIPT)
    script.write_text(linker_text(read(ROOT / LINKER).decode('utf-8'), reviewed, profile), encoding='utf-8', newline='\n')
    return script


def run_linker(directory, command):
    """Keep large catalogs within the Windows limit of 32,767 UTF-16 code units, including the terminator."""
    args = [str(arg) for arg in command]
    options = dict(cwd=directory, stderr=subprocess.STDOUT, text=True, timeout=120, creationflags=NO_WINDOW)
    if len(subprocess.list2cmdline(args).encode('utf-16-le')) < 2 * 32767:
        subprocess.check_output(args, **options)
        return
    # Keep the script and output paths on the command line. GNU ld reads the definitions and
    # relative object names in their original order, using the same quoting as browser_link_reference.mjs.
    with tempfile.TemporaryDirectory(dir=directory) as folder:
        response = Path(folder) / 'link.args'
        with response.open('w', encoding='utf-8', newline='\n') as stream:
            for arg in args[6:]:
                stream.write('"' + arg.replace('\\', '\\\\').replace('"', '\\"') + '"\n')
        subprocess.check_output([*args[:6], '@' + str(response.resolve())], **options)


def link(directory, tools, profile, definitions, machines, selected, name='module', runtime_members=(),
         chosen_extensions=None, script=None):
    """Link the selected machines' objects, their records object and the chosen extensions'
    (all of them by default), compiled in `directory` for the whole collection, as the
    builder does; None, or how they overflow the shared module memory."""
    from . import active_services, records_object, service_users
    chosen = subset(machines, selected, chosen_extensions)
    runtime_members = selected_members(directory, chosen, profile, runtime_members)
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
    editor = extensions.has_player_editor(extensions_of(machines))
    for service, fallbacks in service_fallbacks(services, master_shared(machines), editor=editor).items():
        if service not in used:
            aliases.update(fallbacks)
    # The data symbols SDK code names stock data through (data_symbols): every link defines them, at stock's
    # addresses or where fast_memory moves them.
    definitions = {**definitions, **absent_numbers(absent), **data_symbols(profile, used)}
    # A loadable machine is numbered by the device's index, never by the base.
    numbered = {m.prefix + suffix for m in machines if eligible.loaded(m) for suffix in number_suffixes(m.kind)}
    definitions = {k: v for k, v in definitions.items() if k not in numbered}
    # The l2_loader capability's records are the module's last initialised data (tooling/l2_loader.py): their object
    # is the link's last, so nothing of code or constant data moves when they grow.
    loader = [l2_loader.RECORDS_OBJECT] if l2_loader.SERVICE in used else []
    loadable_records = [loader_source.RECORDS_OBJECT] if 'loadable' in used else []
    units = [(variants.get(obj, obj), step) for obj, _machine, step in base_plan(chosen, profile)]
    link_inputs = [*(obj for obj, _ in units), records.OBJECT, *loadable_records,
                   *(runtime.object_name(member) for member in runtime_members), *loader]
    # Only platform units and generated adapters need stock addresses. Leave missing inputs to ld.
    imports = set()
    for unit, step in units:
        path = Path(directory) / unit
        if path.is_file():
            imports.update(stock_imports(unit, step, runtime.symbols(read(path))[1], extensions_of(chosen)))
    if loadable_records:  # the export table binds the stock symbols a loaded machine imports
        imports.update(name for name in xymod.EXPORT_SYMBOLS if STOCK_SYMBOL.fullmatch(name))
    definitions = {**definitions, **stock_symbols(imports, full_memory.place_for(profile))}
    # GNU ld synthesizes FILE symbols from object arguments; relative names keep
    # independent rebuilds byte-identical.
    command = [tools['ld'], '-T', script or linker_script(directory, profile), f'-Map={name}.map', '-o', f'{name}.elf',
               *(f'--defsym={key}={value:#x}' for key, value in definitions.items()),
               *(f'--defsym={key}={value}' for key, value in aliases.items()), *link_inputs]
    def linked():
        try:
            run_linker(directory, command)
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
    must fit on its own, and each extension beside those machines. When all of these are too much together,
    the extensions a file brings the memory for (extensions.ROOMS) are left out, since built in they take it from the module.
    People choose which machines they install, and the builder refuses a selection that does not fit."""
    from . import link
    from ..catalog import OFFICIAL
    overflow = link(directory, tools, profile, definitions, machines, machines, runtime_members=runtime_members)
    if overflow is None:
        return machines
    # A loadable machine is linked apart, never dropped.
    from .loader import proof_extensions
    required = proof_extensions(machines)
    core = [m for m in machines if m.id in OFFICIAL or eligible.loaded(m)]
    require(core and (len(core) < len(machines) or extensions_of(machines)),
            'Machines exceed the shared module memory, ' + overflow)
    for m in machines:
        if m not in core:
            # Beside the loaded machines: shared units (startup's included) call their runtime.
            alone = link(directory, tools, profile, definitions, machines,
                         [x for x in machines if x is m or eligible.loaded(x)], FIT, runtime_members, required)
            require(alone is None, f'{m.id} exceeds the shared module memory on its own, ' + str(alone))
    for e in extensions_of(machines):
        beside_machines = core
        if e.sample_studio and not any(m.kind in ('sample', 'drum') for m in core):
            beside_machines = core + [m for m in machines if m.kind in ('sample', 'drum')][:1]
        chosen = tuple(ext for ext in extensions_of(machines) if ext is e or ext in required)
        beside = link(directory, tools, profile, definitions, machines, beside_machines, FIT, runtime_members, chosen)
        require(beside is None, f'The {e.id} extension does not fit beside the official machines, ' + str(beside))
    for leftover in ('fit.elf', 'fit.map'):
        (directory / leftover).unlink(missing_ok=True)
    kept = extensions_of(machines)
    overflow = link(directory, tools, profile, definitions, machines, core, runtime_members=runtime_members)
    without_rooms = tuple(e for e in kept if not extensions.ROOMS.keys() & set(e.capabilities))
    if overflow is not None and len(without_rooms) < len(kept):
        kept = without_rooms
        overflow = link(directory, tools, profile, definitions, machines, core, runtime_members=runtime_members,
                        chosen_extensions=kept)
    require(overflow is None, 'The official machines and the extensions exceed the shared module memory, ' + str(overflow))
    return subset(machines, core, kept)
