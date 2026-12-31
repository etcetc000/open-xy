"""Open-XY native / objects."""
import copy
import re
import struct
from pathlib import Path
from .. import (
    extensions, l2_loader, object_cache, records, rom_float, runtime, startup_label, stock_tables,
    track_stage
)
from ..firmware import active_services, hook_instruction, hook_symbol, hook_target
from ..formats import elf32, elf_sections, require, sha
from ..loadable import loader_source
from ..pipeline import check_patch_boundaries, config, execute, read
from .compile import compile_cxx, finish_machine_object
from .layout import audio_entries
from .settings import ALLOWED_SECTIONS, build_settings, fixed_after
from .units import base_plan, built_in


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
    from . import active_services, object_owners, service_users
    usage = {}
    variants = variants or {}
    active = active_services(profile or config(), service_users(machines))
    loader = {l2_loader.RECORDS_OBJECT: None} if l2_loader.SERVICE in active else {}
    loader_records = {loader_source.RECORDS_OBJECT: None} if 'loadable' in active else {}
    for name, owner in {**object_owners(machines, profile, runtime_members), records.OBJECT: None, **loader_records,
                        **loader}.items():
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
    """Object name -> owning machine ID (None for the SDK's shared objects), in link order. A synth loaded from its
    own file has none: nothing of it is in the module."""
    return {**{name: (m.id if m else None) for name, m, _step in base_plan(machines, profile)},
            **{runtime.object_name(name): None for name in runtime_members}}


def selected_members(directory, machines, profile, members):
    """A kit can contain a library member only another selection imports."""
    if not runtime.LIBRARY.keys() & set(members):
        return members
    objects = (read(Path(directory) / name) for name, _m, _step in base_plan(machines, profile))
    needed = runtime.library_needed(objects)
    return [m for m in members if m not in runtime.LIBRARY or m in needed]


def runtime_objects(directory, gcc, tools, units, definitions):
    inputs = [read(Path(directory) / name) for name, _m, _step in units]
    members = arithmetic_objects(directory, gcc, inputs, definitions)
    for member in runtime.library_needed(inputs):
        source, symbol = runtime.LIBRARY[member]
        obj = Path(directory) / runtime.object_name(member)
        obj.parent.mkdir(exist_ok=True)
        compile_cxx(gcc['cxx'], tools['as'], source, obj, ('sdk/include',))
        data = normalize_object(read(obj))
        require(runtime.symbols(data) == ({symbol}, set()), 'Unexpected library exports or dependencies: ' + source)
        obj.write_bytes(data)
        members.append(member)
    return sorted(members)


def arithmetic_objects(directory, gcc, inputs, definitions):
    """The authenticated arithmetic runtime members the compiled units need, written beside
    them in `directory`. The archive path is returned only after compiler_paths
    authenticates it; integer-only builds never parse it or gain runtime objects."""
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


def no_truncated_relocations(tools, obj, name):
    """Requires that object `obj` (unit `name`) has no truncated address relocation (R_BFIN_RIMM16), as objdump lists
    its relocations; an object of the same bytes checked before with the same objdump passed (object_cache.known)."""
    from . import execute
    fact = ('no R_BFIN_RIMM16', object_cache.file_identity(tools['objdump']), sha(read(obj)))
    if object_cache.known(*fact):
        return
    require('R_BFIN_RIMM16' not in execute([tools['objdump'], '-r', obj]), 'Truncated address relocation in ' + name)
    object_cache.learn(*fact)


def normalize_object(data):
    """Disable GNU string pooling and COMDAT groups for reproducible, simple section placement.

    An inline function the compiler keeps out of line, or a static inside one, comes
    in a COMDAT group with a weak symbol. Each object is one translation unit, so its
    sections become plain ones and its weak definitions global. After fold_inline_definitions,
    any remaining duplicate fails both linkers alike.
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


STB_GLOBAL, STB_WEAK = 1, 2
SHF_WRITE, SHF_ALLOC, SHF_GROUP = 1, 2, 0x200
SHT_RELA, SHT_GROUP = 4, 17


def inline_definitions(data):
    """Read-only weak definitions in GCC's single-payload COMDAT groups, before normalization.

    Compare bytes and relocation meaning, never an object's symbol numbers. A second definition
    with a private relocation target cannot be proved interchangeable. Leave other shapes to the
    usual duplicate-definition error rather than guessing which sections belong together.
    """
    from . import object_tables
    sections = elf_sections(data)
    if not any(h[1] == SHT_GROUP for _, h in sections):
        return {}
    names, symbols, _ = object_tables(data)
    result = {}
    for _, group in sections:
        if group[1] != SHT_GROUP:
            continue
        offset, length, table, signature = group[4:8]
        require(length >= 8 and length % 4 == 0 and offset + length <= len(data), 'Invalid inline group')
        mode, *members = struct.unpack_from(f'<{length // 4}I', data, offset)
        require(signature < len(symbols) and all(0 < i < len(sections) for i in members), 'Invalid inline group')
        if mode != 1:
            continue
        payload = [i for i in members if sections[i][1][1] != SHT_RELA]
        if len(payload) != 1:
            continue
        index = payload[0]
        at, header = sections[index]
        flags, start, size = header[2], header[4], header[5]
        if header[1] != 1 or flags & (SHF_WRITE | SHF_ALLOC | SHF_GROUP) != SHF_ALLOC | SHF_GROUP:
            continue
        # Blackfin's group signature can be a separate local symbol in .group.
        exports = [(i, sym) for i, sym in enumerate(symbols) if sym[3] == index and sym[2]]
        if len(exports) != 1:
            continue
        symbol, (name, value, binding, _) = exports[0]
        if not name or value or binding != STB_WEAK:
            continue
        sym_at = sections[table][1][4] + 16 * symbol
        require(start + size <= len(data) and name not in result, 'Invalid inline definition: ' + name)
        relocations, discard = [], [at]
        safe = True
        for rel_at, rel in sections:
            if rel[1] != SHT_RELA:
                continue
            if rel[7] == index:
                discard.append(rel_at)
            for pos in range(rel[4], rel[4] + rel[5], 12):
                where, info, addend = struct.unpack_from('<IIi', data, pos)
                target = info >> 8
                target_name, _, target_binding, target_section = symbols[target]
                if rel[7] == index:
                    safe &= bool(target_name and target_binding in (STB_GLOBAL, STB_WEAK))
                    relocations.append((where, info & 255, target_name, addend))
                elif target_section == index and target != symbol:
                    safe = False  # an outside reference to a local label in the discarded section
        key = (names[index][0], flags, header[8], data[sym_at + 8:sym_at + 14],
               data[start:start + size], tuple(relocations)) if safe else None
        result[name] = key, sym_at, discard
    return result


def fold_inline_definitions(data, seen):
    """One machine, in plan order. Both linkers consume the same ordinary definitions and imports.
    Leave all indices stable: only the redundant payload and its own relocations become SHT_NULL.
    """
    out = None
    for name, (key, symbol, discard) in inline_definitions(data).items():
        if name not in seen:
            seen[name] = key
            continue
        require(key is not None and seen[name] == key,
                f'Cannot share differing or file-local inline definitions of {readable_symbol(name)}')
        if out is None:
            out = bytearray(data)
        for at in discard:
            struct.pack_into('<II', out, at + 4, 0, 0)
        # SHN_UNDEF, global (a required import). Keep the type and name. Hidden visibility
        # identifies these imports when a kit rebuilds a single unit for another layout.
        struct.pack_into('<IIBBH', out, symbol + 4, 0, 0, 0x10 | (out[symbol + 12] & 15), 2, 0)
    return bytes(out) if out is not None else data


def folded_imports(data):
    """Inline definitions this unit takes from an earlier unit in the native build."""
    found = set()
    headers = [h for _, h in elf_sections(data)]
    for table in headers:
        if table[1] != 2:
            continue
        strings = headers[table[6]][4]
        for pos in range(table[4], table[4] + table[5], 16):
            name, _, _, info, other, section = struct.unpack_from('<IIIBBH', data, pos)
            if info >> 4 == STB_GLOBAL and other == 2 and not section and name:
                start = strings + name
                found.add(data[start:data.index(b'\0', start)].decode('ascii'))
    return found


def variant_inline(objects, units):
    """Prepare a partial rebuild. A changed layout or look cannot silently change a shared definition."""
    imports = {name: folded_imports(objects[name]) for name, m, _ in units if m and name in objects}
    shared = set().union(*imports.values())
    standard = {}

    def finish(data, name, m, step, original):
        seen = {}
        if shared:
            definitions = inline_definitions(data)
            keys = {key: item[0] for key, item in definitions.items() if key in shared}
            if original:
                standard[name] = keys
            else:
                require(standard[name] == keys, f'{name}: variant changes a shared inline definition')
            seen = {key: keys[key] for key in imports[name] if key in keys}
        return finish_machine_object(data, m, step, seen)
    return finish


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
            name, _value, _size, info, other, section = struct.unpack_from('<IIIBBH', data, at)
            linked = info >> 4 in (STB_GLOBAL, STB_WEAK)
            if name and section and linked and info & 15 != 4:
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
_HIGH_HALF = re.compile(r'([RP]\d)\.H = 0x')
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
    """Worst-case stack bytes of each machine's audio entry, and of a loaded extension's audio callbacks; recursion
    fails the build.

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
    starts, body, current, highs = [], {}, None, {}
    for line in disassembly.splitlines():
        if m := _FUNCTION.match(line):
            current = int(m.group(1), 16)
            starts.append(current)
            body[current] = []
        elif current is not None and (m := _INSTRUCTION.match(line)):
            text = m.group(2).split('/*')[0].strip()
            body[current].append(text)
            if high := _HIGH_HALF.match(text):
                highs[int(m.group(1), 16)] = current, high.group(1)
    starts.sort()
    # `R0.H = 0x8243;` has the bytes of the address 8243e140: with its low half loaded too it is code, not a pointer.
    code = {at for at, (function, register) in highs.items()
            if any(text.startswith(register + '.L = ') for text in body[function])}
    owner = lambda address: max((s for s in starts if s <= address), default=None)
    tables = [(v['value'], v['value'] + v['size']) for name, v in symbols.items() if name.endswith('vtable')]
    word = lambda at: int.from_bytes(module[at - base:at - base + 4], 'little')
    taken = {w for at in range(base, base + len(module) - 3, 4)
             if at not in code and not any(lo <= at < hi for lo, hi in tables) and (w := word(at)) in body}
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
            elif (m := _DIRECT.search(text)) and int(m.group(1), 16) in rom:  # a base's entry, outside a file's part
                callees.add((int(m.group(1), 16), indirect))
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
        if not entries:
            continue  # an extension without audio code
        require(all(entry in body for entry in entries), 'Audio entry of ' + m.id + ' is not a function start')
        bounds[m.id] = max(depth(entry) for entry in entries)
        if handler is not None and m.kind in ('synth', 'drum', 'sample'):
            # Stock's voice loop runs inside the shared track call handler's frame (an
            # instrument track's sample engine too; counted for every sample machine).
            bounds[m.id] += handler_frame
        if track_stage.track_stage(m) is not None:
            # Its stage and ready check, from that handler through the runtime (track_call.s,
            # TrackStage.cpp). A file has neither: they are the base's.
            stage = [symbols[name]['value'] for name in (*track_stage.stage_symbols(m), m.prefix + '_record_ready')]
            require(all(entry in body for entry in stage),
                    'Track stage entry of ' + m.id + ' is not a function start')
            bounds[m.id] = max(bounds[m.id], (depth(handler, False) if handler is not None else 0) +
                               max(depth(entry) for entry in stage))
    for name, label in (('sdk_master_process', 'master_filter'),
                        ('sdk_input_monitor_audio_hook', 'input_monitor'),
                        ('sdk_live_input_exit', 'live_input_exit')):
        if name in symbols:
            entry = symbols[name]['value']
            require(entry in body, 'SDK audio entry is not a function start: ' + name)
            bounds['sdk:' + label] = depth(entry)
    if 'sdk_third_send_call' in symbols:
        # Aux 5's stage (third_send_hooks.s, ThirdSend.cpp) runs the chosen effect through
        # its vtable inside its own frames, deeper than stock's sends call FX I and II.
        entry = symbols['sdk_third_send_call']['value']
        require(entry in body, 'SDK audio entry is not a function start: sdk_third_send_call')
        effects = [bounds[m.id] for m in machines if m.kind == 'effect']
        bounds['sdk:third_send'] = depth(entry, False) + max(effects, default=0)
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
    from . import active_services, execute, service_users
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
    from .. import full_memory
    require(startup_label.thunk_ok(read(directory / 'module.bin'), label['value'] - profile['module_base'],
                                   label['size'], symbols['kit_startup_label_text']['value'],
                                   full_memory.place_for(profile)),
            'Unexpected startup label thunk')
    (directory / 'disassembly.txt').write_text(disassembly, encoding='utf-8')
    # Every ROM float entry is in the module exactly when a machine declares romFloat or it is a loader base, so
    # each call of one counts its routine's stack.
    rom = rom_float.stack_bytes(profile)
    require(all((entry in symbols) == (rom_float.SERVICE in active_services(profile, service_users(machines)))
                for entry in rom),
            'Expected the ROM float entries exactly when a build uses the rom_float service')
    built = built_in(machines)
    stack = audio_stack_bounds(disassembly, module, low, symbols, built, native_entries(built, symbols),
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
        # The l2_loader capability moved stock's debug-log ring (above module in standard/expanded; below in full).
        ring_lim = l2_loader.ring_limit(profile)
        if ring_lim is not None:
            require(intervals[-1][1] <= ring_lim,
                    "Machines exceed the module memory left beside the on-chip loader's moved log ring (64 KiB), " +
                    memory_summary(usage, intervals[-1][1] - low, ring_lim - low))
    placed = [symbols['__stock_%s' % t.name.replace(' ', '_')]['value'] for t in stock_tables.TABLES]
    eff, eng, scr = full_memory.table_addresses(profile)
    expected_tables = {'effect records': eff, 'engine records': eng, 'screen slots': scr}
    require(placed == [expected_tables[t.name] for t in stock_tables.TABLES],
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
