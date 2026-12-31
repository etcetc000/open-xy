"""Open-XY loadable / loader_source: the loader's source with a build's values, and its records."""
import functools
import json
from pathlib import Path
import struct

from ..adapters import expand
from ..contract import ID
from ..formats import require
from .budgets import ARTWORK_ROOM, FULL_BUDGET, GUI_BUDGET, HEAP_BUDGET, MACHINE_BYTES, built_in_gui_bytes
from .eligible import loaded
from .xymod import (
    ABI_MAJOR, ABI_MINOR, offered_capabilities, DEFAULT_ROOT, DISPLAY_REASONS, EXPORTS, EXPORT_NAMES, EXPORT_SYMBOLS, IMPORT,
    KINDS, MESSAGES, OS, ROOT, SLOTS, WHY, head_kinds
)

TEMPLATE = 'loadable/loadable.cpp.in'


@functools.cache
def answers_none():
    """The exports of a service whose 0 means "none" to a mod, as to the base's own units, which a link binds to
    kit_absent without it (native.service_fallbacks): a base that leaves one out still loads the files that import it."""
    from .. import native
    services = {*native.config()['services'], 'loadable'}
    fallbacks = {name for shared in (False, True) for each in native.service_fallbacks(services, shared).values()
                 for name in each}
    return frozenset(name for name, symbol in zip(EXPORT_NAMES, EXPORT_SYMBOLS)
                     if name in EXPORTS['services'] and symbol in fallbacks)


def absent_symbol(name):
    """What an export a base leaves out binds: kit_absent (answers 0) for one that answers none, else kit_missing, which
    answers 0 too, but the loader refuses a file that imports it (LoadPart.hpp kMissingExport)."""
    return 'kit_absent' if name in answers_none() else 'kit_missing'


def export_binding(name, symbol):
    """One file import, with its enabled and fallback targets in native and browser links."""
    # Keep the scratch ordinal and calling convention for already published effect files.
    if name == 'stock_8d50e048':
        return dict(name=name, symbol='sdk_l2_file_buffer', service='l2_data', absent=symbol)
    if name in EXPORTS['services']:
        return dict(name=name, symbol=symbol, service=EXPORTS['services'][name], absent=absent_symbol(name))
    return dict(name=name, symbol=symbol)


def export_symbols(services):
    """The base symbol each export binds in a build linking `services`: absent_symbol for one whose service the base
    does not link."""
    bindings = (export_binding(name, symbol) for name, symbol in zip(EXPORT_NAMES, EXPORT_SYMBOLS))
    return tuple(e['absent'] if 'service' in e and e['service'] not in services else e['symbol'] for e in bindings)


GENERIC_ASSET = 'xymod.svg'  # the generic page's artwork's name (generic_page), served from the base, never installed
FOLDER = 'open-xy'

# The generic page (xymod.svg, embedded in the base: LoadPackage.hpp kGenericPage), shared by every loaded machine without a
# GUI part: the SDK's four-control header, then the machine's name, its status line (a
# failure message, else empty) and one row per parameter, "<label> <value>", in two columns.
PAGE_TEXTS = ('xymod_name', 'xymod_status', *(f'xymod_row_{i}' for i in range(8)))


def page_layout():
    """(id, x, y, size) per text of the generic page."""
    rows = [(f'xymod_row_{i}', 10 + 240 * (i // 4), 120 + 26 * (i % 4), 16) for i in range(8)]
    return [('xymod_name', 10, 58, 30), ('xymod_status', 10, 88, 18), *rows]


def generic_page():
    from ..screen import TEMPLATE as HEADER
    body = ''.join(f'  <text id="{id}" transform="matrix(1 0 0 1 {x} {y})" fill="#CBCBCB" '
                   f'font-family="UniversNextPro-Light" font-size="{size}px">-</text>\n' for id, x, y, size in page_layout())
    text = HEADER.read_text(encoding='utf-8')
    require(text.rstrip().endswith('</svg>'), 'Screen template')
    return (text.rstrip()[:-len('</svg>')] + body + '</svg>\n').encode('utf-8')


def folder_of(root):
    require(root.startswith(('/yaffs2', '/fat32')) and '"' not in root and '\\' not in root and
            not root.endswith('/') and len(root) <= 80, 'The loadable root must be an absolute /yaffs2 or /fat32 path '
            'of at most 80 characters, without a trailing /')
    return f'{root}/{FOLDER}'


RECORDS_OBJECT = 'sdk/loadable_records.o'
TAKEN_POOLS = ('engine', 'effect', 'player', 'page')  # the pools, in the runtime's order (LoadContract.hpp Pools)
# Byte sizes of one searched-table row across all four tables on 32-bit Blackfin
# (SynthControls 56 + LfoMachine 20 + ControlMachine 80 + CompanionMachine 16), plus the
# trailing empty CompanionMachine row (LoadRows.hpp tablesStart static_assert).
LOADER_ROW_BYTES = 172
COMPANION_ROW_BYTES = 16


def records_space_bytes(built):
    """(rows, bytes) of the searched tables' rows `built` built-in machines hold, with the
    trailing companion row: the runtime adds a row per slot in its slot block (slots_take)."""
    rows = built + 1
    return rows, rows * LOADER_ROW_BYTES + COMPANION_ROW_BYTES


def short_export(name):
    """An export's name as a refusal names it, at most 31 characters: a C++ one's function with its innermost scope."""
    if name.startswith('__Z'):
        from ..loadable_abi import mangled_name
        scope, function = mangled_name(name)
        name = '::'.join((*scope[-1:], function))
    return name.lstrip('_')[:31]


def bitmask_words(numbers):
    """Eight 32-bit little-endian words covering numbers 0..255."""
    return [sum(1 << (n % 32) for n in numbers if n // 32 == w) for w in range(8)]


def base_numbers(machines, *, rules=None):
    """(each pool's numbers, each pool's numbers never given), by pool name, for a base: the
    builder's pools (contract.pools) and every number the base's built-in machines hold.
    The loader gives a new mod numbers from these, as the builder would (contract.assign),
    never a fixed machine's (contract.fixed_numbers) nor a reserved one (reserved_numbers)."""
    from .. import contract
    from ..pipeline import config
    rules = config()['identities'] if rules is None else rules
    pools, taken = contract.pools(rules)
    hold(rules, taken, (m.identity for m in machines if not loaded(m) and getattr(m, 'identity', None)))
    return pools, taken


def hold(rules, numbers, identities):
    """Add what `identities` occupy to each pool's `numbers`."""
    from .. import contract
    from ..machines import occupied
    for identity in identities:
        for slot, n in occupied(rules, identity):
            numbers[slot].add(n)
            if slot == contract.ENGINE:  # stock reads an effect's number as its engine
                numbers[contract.EFFECT].add(n)


def reserved_numbers(*, rules=None, reserved=None):
    """The numbers the site reserves (machines.site_reserved), by pool name. The loader gives none of them, but a mod
    that holds one keeps it: the machine they are for, from the layout the numbers were seeded from, or another that
    had one before (machines.held_reservations)."""
    from ..machines import site_reserved
    from ..pipeline import config
    numbers = {pool: set() for pool in TAKEN_POOLS}
    hold(config()['identities'] if rules is None else rules, numbers,
         (r['numbers'] for r in (site_reserved() if reserved is None else reserved)))
    return numbers


def fixed_rows(rules=None):
    """LoadContract.hpp's Fixed rows: the machines whose numbers no firmware changes (contract.fixed_numbers)."""
    from .. import contract
    from ..pipeline import config
    fixed = contract.fixed_numbers(config()['identities'] if rules is None else rules)
    return ', '.join(f'{{"{id}", contract::{n.pool.capitalize()}s, {n.number}, {n.page or 0}}}' for id, n in fixed.items())


def taken_words(taken):
    """Each pool's occupied numbers as bitmask words, in TAKEN_POOLS's order."""
    return [bitmask_words(taken[pool]) for pool in TAKEN_POOLS]


def records_assembly(machines, *, services=(), l2=False, rules=None, reserved=None):
    """loadable_records.s: the base-specific loader records (L2 flag, each pool's occupied
    and reserved numbers, the built-in machines' searched-table rows and their bytes, built-in GUI SVG
    heap bytes, export bindings, and offered capability strings). builder/core.mjs
    loaderRecordsObject writes the exact same ELF32 object."""
    require(type(l2) is bool, 'l2 must be a boolean')
    built = sum(1 for m in machines if not loaded(m))
    rows, space = records_space_bytes(built)
    built_gui = built_in_gui_bytes(machines)
    _pools, taken = base_numbers(machines, rules=rules)
    exports = export_symbols(services)
    capabilities = offered_capabilities(services)
    for cap in capabilities:
        require(cap.isascii() and '"' not in cap and '\\' not in cap and '\n' not in cap,
                f'Invalid capability name: {cap!r}')
    lines = [
        '/* Generated: base-specific loader records (tooling/loadable/loader_source.py records_assembly). */',
        '.section .rodata',
        '.p2align 2',
        '.global sdk_loader_l2',
        'sdk_loader_l2:',
        f'    .long {1 if l2 else 0}',
        '.global sdk_loader_taken',
        'sdk_loader_taken:',
        *(f'    .long {word:#010x}' for words in taken_words(taken) for word in words),
        '.global sdk_loader_reserved',
        'sdk_loader_reserved:',
        *(f'    .long {word:#010x}' for words in taken_words(reserved_numbers(rules=rules, reserved=reserved))
          for word in words),
        '.global sdk_loader_table_rows',
        'sdk_loader_table_rows:',
        f'    .long {rows}',
        '.global sdk_loader_table_space_bytes',
        'sdk_loader_table_space_bytes:',
        f'    .long {space}',
        '.global sdk_loader_capability_count',
        'sdk_loader_capability_count:',
        f'    .long {len(capabilities)}',
        '.global sdk_loader_built_in_gui_bytes',
        'sdk_loader_built_in_gui_bytes:',
        f'    .long {built_gui}',
        '.global sdk_loader_exports',
        'sdk_loader_exports:',
        *(f'    .long {symbol}' for symbol in exports),
        '.global sdk_loader_capabilities',
        'sdk_loader_capabilities:',
        *(f'    .long .Lcap_{i}' for i in range(len(capabilities))),
    ]
    for i, cap in enumerate(capabilities):
        lines.append(f'.Lcap_{i}:')
        lines.append(f'    .asciz "{cap}"')
    lines.append('')
    return '\n'.join(lines)


def site_table(profile):
    """The loader's table of the changes to stock's code a file may switch on (loadable/LoadSites.hpp Site): the
    profile's edits of each capability in extensions.SITES. kSitesPlaced: the groups of fixed bytes, which are on
    from when a file is placed; the others call the base's code."""
    from ..extensions import SITES
    edits = [(1 << SITES.index(p['service']), p) for p in profile['patches'] if p.get('service') in SITES]
    halves = lambda text: ', '.join('0x%04x' % h for h in struct.unpack(f'<{len(text) // 4}H', bytes.fromhex(text)))
    lines, rows, placed = [], [], 0
    for i, (group, p) in enumerate(edits):
        address = p['address'][2:]
        require(p['length'] in (4, 8) and len(p['before']) == 2 * p['length'] and int(address, 16) % 2 == 0 and
                (p['kind'] == 'limit' and not set(p) & {'choices', 'setting'} or
                 p['kind'] == 'hook' and p.get('call') and p['length'] == 4), f'A file cannot switch on the edit at {address}')
        lines.append(f'OPXY_STOCK_AT(kSite{i}, {address});')
        if p['kind'] == 'hook':
            lines.append(f'extern const unsigned char site_hook{i}[] __asm__("{p["symbol"]}");')
        else:
            placed |= group
        ours, hook = ('', f'site_hook{i}') if p['kind'] == 'hook' else (halves(p['after']), 'nullptr')
        rows.append(f'    {{kSite{i}.pointer(), {group}, {p["length"] // 2}, {{{halves(p["before"])}}}, {{{ours}}}, {hook}}},')
    return '\n'.join([*lines, 'const contract::Site sites[] = {', *rows, '};', f'const u32 kSitesPlaced = {placed};'])


def check_hot_code(plan, profile):
    """Refuse a hot-code plan with a region that holds one of site_table's instructions: the copy that runs from L1
    would keep stock's, so a file that switches the change on would do nothing. Both at stock's addresses."""
    from ..extensions import SITES
    for p in profile['patches']:
        at = int(p['address'], 16)
        if p.get('service') in SITES:
            require(not any(int(r['entry'], 16) < at + p['length'] and at < int(r['end'], 16) for r in plan['regions']),
                    f'The hot-code plan copies {at:#x}, which the startup loader changes for {p["service"]}: '
                    'leave its region out of the plan')


# The processors' messages a build can lose one of (--loadable-drop), by their type in LoadMessages.hpp.
DROPS = {'results': 1, 'answer': 2, 'want': 3}
# How long nothing may use a machine before the GUI role wants it no more, and then play it before the audio role lets it
# go. Generous on purpose.
LEAVE_MS = 3000
TICKS_PER_SECOND = 3049  # of sdk_voice_ticks


def generate(directory, machines=(), root=DEFAULT_ROOT, preload=False, disagree=None, l2=False, services=(),
             heap_budget=None, drop=None, leave=None):
    """loadable.cpp: the shared startup loader runtime (index, slots, loader, generic page and
    searched-table migration). Base-specific values (L2 flag, each pool's occupied numbers,
    export bindings, offered capabilities, and searched-table row budget/space) are linked
    separately via sdk/loadable_records.o (records_assembly), so this object is invariant across
    built-in machine and extension selections. `preload` (--loadable-preload) has the GUI role
    place every enabled machine's audio part as well, for the benchmark. `disagree`
    (--loadable-disagree, development) is a machine ID the GUI role reports with a wrong CRC. `drop`
    (--loadable-drop, development) is a board message (DROPS) whose first one is not sent.
    `leave` (--loadable-leave, development): a machine leaves memory this many ms after nothing uses it instead of
    LEAVE_MS, and what it gives back is filled with an illegal instruction.
    `heap_budget` (--loadable-heap-budget, development: a stress test past it) replaces HEAP_BUDGET,
    GUI_BUDGET and FULL_BUDGET."""
    require(type(preload) is bool and type(l2) is bool, 'Preload and l2 must be booleans')
    require(heap_budget is None or type(heap_budget) is int and 0 <= heap_budget < 1 << 32,
            'The heap budget must be a byte count')
    audio, gui, full = (HEAP_BUDGET, GUI_BUDGET, FULL_BUDGET) if heap_budget is None else (heap_budget,) * 3
    require(disagree is None or isinstance(disagree, str) and ID.fullmatch(disagree), 'Invalid machine ID to disagree on')
    require(drop is None or drop in DROPS, 'Unknown board message to drop')
    require(leave is None or type(leave) is int and 0 < leave <= 60000, 'The leaving time must be 1 to 60000 ms')
    folder = folder_of(root)
    pools, _taken = base_numbers(())
    words = lambda numbers: ', '.join(str(n) for n in numbers)
    from ..adapters import PLAYER_CATALOG_OFFSET
    values = dict(FOLDER=folder, PLAYER_CATALOG_OFFSET=PLAYER_CATALOG_OFFSET, ABI_MAJOR=ABI_MAJOR, ABI_MINOR=ABI_MINOR, EXPORT_COUNT=len(EXPORT_NAMES),
                  MACHINE_BYTES=MACHINE_BYTES, **{pool.upper() + '_POOL': words(pools[pool]) for pool in TAKEN_POOLS},
                  FIXED_NUMBERS=fixed_rows(), OS=OS, IMPORT=IMPORT, SLOTS=SLOTS, HEAP_BUDGET=f'{audio}u',
                  GUI_BUDGET=f'{gui}u', ARTWORK_ROOM=f'{ARTWORK_ROOM}u', FULL_BUDGET=f'{full}u',
                  KINDS=', '.join(f'{{{code}, "{name}", contract::{KINDS[name].pool.capitalize()}s}}'
                                  for code, name in head_kinds().items()),
                  PLAYER_COUNT=len(pools['player']), PLAYER_REFS=', '.join(f'{{&f<{k}>}}' for k in range(len(pools['player']))),
                  SLOT_REFS=', '.join(f'&f<{k}>' for k in range(SLOTS)),
                  PRELOAD='true' if preload else 'false', DISAGREE=disagree or '', DROP=DROPS[drop] if drop else 0,
                  REST=((leave or LEAVE_MS) * TICKS_PER_SECOND + 999) // 1000, FILL='true' if leave else 'false',
                  SITES=site_table(json.loads((ROOT / 'profiles/opxy-1.2.1.json').read_text(encoding='utf-8'))),
                  ASSET=GENERIC_ASSET, GENERIC_PAGE=', '.join(map(str, generic_page())),
                  MESSAGES=', '.join('"' + MESSAGES.get(r, 'did not load') + '"' for r in range(64)),
                  WHY=', '.join('"' + WHY.get(r, 'refused') + '"' for r in range(64)),
                  DISPLAY_REASONS=', '.join('"' + DISPLAY_REASONS.get(r, str(r)) + '"' for r in range(64)),
                  SERVICE_EXPORTS=', '.join(f'{{{i}, "{short_export(name)}"}}' for i, name in enumerate(EXPORT_NAMES)
                                            if name in EXPORTS['services']))
    return expand(TEMPLATE, values, Path(directory) / 'loadable.cpp')
