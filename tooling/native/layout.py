"""Open-XY native / layout."""
import dataclasses
import json
import os
import re
import shutil
import struct
import threading
from pathlib import Path
from .. import l2_hot, object_cache, records, runtime, voice_heap
from ..formats import elf_sections, require, sha
from ..loadable import eligible, loader_source
from ..pipeline import ROOT, child, read
from .settings import LINKER, extensions_of, subset
from .units import base_plan, built_in, has_loader, hot_code_offered


def layout_objects(directory, tools, compiler, profile, machines, objects, sweep=False):
    """For a browser kit (tooling/browser_kit.py): {object name: bytes} of each unit the builder's
    experimental larger layout links in place of the native build's `objects` (by name): the
    placement-shaped units (voice_heap.PLACED_STEPS) of each synth whose voices that layout keeps
    in module memory rather than the stock heap (voice_heap.moves), compiled and normalized as
    compile_collection compiles them. Each is rebuilt for the standard layout too, which must give
    the native build's object back. Empty for a profile without the layout, or a collection with
    no such synth."""
    from . import (
        adapter_source, compile_machine_cxx, compiler_paths, in_parallel, no_truncated_relocations,
        selected_services, variant_inline
    )
    moved = [m for m in machines if voice_heap.moves(m)]
    if 'experimental_memory' not in profile or not moved:
        return {}
    gcc, services = compiler_paths(compiler), selected_services(profile, machines)
    finish = variant_inline(objects, base_plan(machines, profile))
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
        obj.write_bytes(finish(read(obj), name, m, step, memory == voice_heap.STANDARD))
        no_truncated_relocations(tools, obj, name)
        if memory == voice_heap.STANDARD:
            require(read(obj) == objects[name], f"{name}: rebuilt for standard memory, it differs from the native build's")

    # Rebuild the standard layout first so the variant can verify any shared inline definitions.
    layouts = (voice_heap.STANDARD, voice_heap.EXPANDED)
    in_parallel([[(memory, m, step) for memory in layouts for step in voice_heap.PLACED_STEPS] for m in moved], build)
    return {f'{m.id}/{step}.o': read(child(Path(directory) / voice_heap.EXPANDED, f'{m.id}/{step}.o'))
            for m in moved for step in voice_heap.PLACED_STEPS}


# A grayscale design's look (graphics_objects): the builder links its objects for a machine set to grayscale.
GRAYSCALE = 'grayscale'


def machine_copy(m, root, grayscale):
    """Machine `m` read from a copy of its folder at `root` (a new folder), with its grayscale design's own headers
    (graphics.grayscale.include) in place of its own when `grayscale`: the machine that design builds."""
    from ..machines import grayscale_headers
    require(not Path(root).exists(), f'{root} exists: a machine copy goes to a new folder')
    shutil.copytree(m.root, root)
    if grayscale:
        for relative, path in grayscale_headers(m.root, m.grayscale_include).items():
            shutil.copyfile(path, child(root, relative))
    return dataclasses.replace(m, root=Path(root))


def grayscale_machine(m, root):
    """Machine `m` as its grayscale design with its own display headers builds it, for a file of its own
    (loaded.package_machines): a copy of its folder at `root` with the design's headers and artwork in place of its own,
    and no other design."""
    design = read(child(m.root, m.grayscale))
    copy = machine_copy(m, root, True)
    child(copy.root, 'panel.svg.fragment').write_bytes(design)
    record = json.loads(read(child(copy.root, 'machine.json')))
    record.pop('graphics')
    child(copy.root, 'machine.json').write_text(json.dumps(record, indent=2) + '\n', encoding='utf-8')
    return dataclasses.replace(copy, grayscale=None, grayscale_include=None)


def graphics_objects(directory, tools, compiler, profile, machines, objects, sweep=False):
    """For a browser kit (tooling/browser_kit.py): {object name: bytes} of each unit the builder links in place of
    the native build's `objects` (by name) for a machine set to grayscale whose grayscale design carries its own
    display headers (graphics.grayscale.include, SDK 1.45; machines.grayscale_headers). Each such machine's C++ unit
    that includes one of those headers (machine_unit_reads) compiles twice, as compile_collection compiles it, from two
    copies of its folder: as it is, which must give the native build's object back, and with the design's headers in
    place of the machine's. A unit that includes none is the same in both looks and does not compile again. Only
    the units that differ are returned; its own assembly and its records never do. Empty for a collection without such a design."""
    from . import (
        adapter_source, compile_machine_cxx, compiler_paths, in_parallel, machine_unit_reads,
        no_truncated_relocations, selected_services, variant_inline
    )
    chosen = [m for m in machines if getattr(m, 'grayscale_include', None)]
    if not chosen:
        return {}
    gcc, services = compiler_paths(compiler), selected_services(profile, machines)
    offered = hot_code_offered(machines, profile)
    finish = variant_inline(objects, base_plan(machines, profile))
    looks = ('colorful', GRAYSCALE)
    # Each machine's folder as it is before it is copied (a kept result's key): an edit after this is in no key.
    identities = ({m.id: object_cache.machine_identity(m) for m in chosen} if object_cache.folder() is not None
                  else {})
    staged = {}
    for look in looks:
        for m in chosen:
            staged[look, m.id] = machine_copy(m, child(Path(directory) / look / 'machines', m.id), look == GRAYSCALE)
    units = [(name, m, step) for name, m, step in base_plan(machines, profile)
             if any(m is c for c in chosen) and step != 'record' and not step.startswith('native:')]
    from ..machines import grayscale_headers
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
            obj.write_bytes(finish(read(obj), name, mv, step, look == 'colorful'))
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


# Audio code placement (hot_code at 1, docs/cpu-capabilities.md#hot_code): the linker script's one .text
# line, which the placed script extends; and the script's name in the build folder.
PUBLIC_TEXT = '  .text : { *(.text .text.*) } > MODULE\n'
PLACED_SCRIPT = 'module-placed.ld'


def audio_slots(m):
    """Machine `m`'s method table symbol and the offsets of its audio slots: the functions stock calls for it
    every block (render, an effect's process, a player's audio calls)."""
    if eligible.in_parts(m):
        # A loaded synth's part has no method table: the base's voice pool calls its callback table's render word.
        return f'{m.prefix}_audio', l2_hot.LOADED_VTABLE[1]
    table, slot = {'effect': (f'_{m.prefix}_fx_vtable', 0x10),
                   'player': (f'_{m.prefix}_player_vtable', 0x14),
                   'drum': (f'_{m.prefix}_vtable', 12)}.get(m.kind, (f'_{m.prefix}_vtable', 8))
    return table, ((0x14, 0x18, 0x1c, 0x28, 0x34) if m.kind == 'player' else (slot,))


# An extension's callbacks that run on the audio processor, by where its record has them (ExtensionRecord.hpp): the
# pointers to follow from the record, then the callbacks' offsets in what the last one points at.
EXTENSION_AUDIO = (((32,), (4, 8, 12)),  # live: LiveInput's reset, prepare and process
                   ((36, 4), (4, 8, 12)),  # master: its Processor's reset, prepare and process
                   ((44, 4), (0, 4)),  # page: its Processor's start and process
                   ((52,), (0, 4, 8, 12, 16, 20)))  # player: every callback


def audio_entries(m, symbols, word):
    """The functions stock calls for machine `m` every block (audio_slots), or an extension's audio callbacks: none
    in most. `symbols` as formats.elf32 gives them, `word` reads the module."""
    if m.kind == 'extension':
        entries = []
        for path, slots in EXTENSION_AUDIO:
            at = symbols[m.prefix + '_record']['value']
            for offset in path:
                at = at and word(at + offset)
            entries += [word(at + slot) for slot in slots] if at else []
        return [entry for entry in entries if entry]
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
    from . import HOT_SECTION, object_tables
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
    return ([object_name for object_name, _m, _step in base_plan(chosen, profile)] +
            [records.OBJECT] + ([loader_source.RECORDS_OBJECT] if has_loader(chosen) else []) +
            [runtime.object_name(member) for member in runtime_members])


def place_audio_code(directory, tools, profile, machines, linked, definitions, runtime_members):
    """Relink the module with the code each block's audio runs (audio_sections) first, contiguous, so it shares
    the code cache with as little else as the link allows. Returns what was placed, for the compile report."""
    from . import link, linker_script
    directory = Path(directory)
    names = link_objects(machines, list(linked), profile, runtime_members, extensions_of(linked))
    hot = audio_sections([(name, read(directory / name)) for name in names], built_in(linked))
    script = placed_script(directory, hot, linker_script(directory, profile))
    overflow = link(directory, tools, profile, definitions, machines, list(linked), runtime_members=runtime_members,
                    chosen_extensions=extensions_of(linked), script=script)
    require(overflow is None, 'The placed audio code no longer fits, ' + str(overflow))
    placed = [s for s in map_input_sections((directory / 'module.map').read_text(encoding='utf-8')) if s[:2] in set(hot)]
    return dict(sections=len(hot), bytes=sum(size for _o, _n, _s, size in placed))
