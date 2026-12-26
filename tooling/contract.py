"""The on-device contract between the loader and a manager: the files
under /yaffs2/open-xy/ besides the packages, as the loader reads and writes them
(LoadContract.hpp is the device's copy of these rules).

    modules/<id>.xymod       packages (tooling/loadable/)
    settings.json            enabled mods and options       written by a manager, never the loader
    next-start.json          one-shot requests             written by a manager; consumed by the loader
    state.json               held numbers, skipped mods    written by the loader (audio processor)
    crash.json               the last crash                written by the loader at the start after it
    logs/status-audio.json, logs/status-gui.json, logs/audio.log, logs/gui.log

Every file the loader writes goes to `<name>.part` first, then is renamed over `<name>`
(atomic on yaffs2); a leftover `.part` is deleted at start.
"""
import json
import re
from typing import NamedTuple

from .formats import require

FOLDER = 'open-xy'
MODULES = 'modules'
SETTINGS, NEXT_START, STATE, STATE_DAMAGED, CRASH = 'settings.json', 'next-start.json', 'state.json', \
    'state.damaged.json', 'crash.json'
LOGS = 'logs'
PART = '.part'
SCHEMAS = {SETTINGS: 'open-xy.settings', NEXT_START: 'open-xy.next-start', STATE: 'open-xy.state',
           CRASH: 'open-xy.crash', 'status': 'open-xy.status', 'module': 'open-xy.module'}
VERSION = 1  # every file's schema_version this loader writes; it reads 1 (there is no earlier one)
CONTRACT = 1  # the contract version the base reports in its status
JSON_BYTES = 32768  # the most of a settings, next-start or state file the loader reads
TOKENS = 2048  # the most JSON values (keys included) one such file may hold
ID = re.compile(r'[a-z][a-z0-9_]{0,18}')  # a machine's is at most 15 characters (tooling/definitions.py)
SALVAGED = re.compile(rb'"([a-z][a-z0-9_]{0,18})"\s*:\s*(\{[^{}]*\})')
MAX_HELD = 256  # numbers state.json may hold, held mods
MAX_ENABLED = 256
MAX_SKIPPED = 32
# The pools a mod's number can come from, as state.json names it. Stock reads a send track's effect number as
# its engine, so an engine and an effect never share a number; players are numbered apart. PAGE is every mod's
# page, whichever pool its number is from.
# An EXTENSION takes no number: its slot has its row in the device's extension table instead.
ENGINE, EFFECT, PLAYER, PAGE, EXTENSION = 'engine', 'effect', 'player', 'page', 'extension'
NUMBER_POOLS = (ENGINE, EFFECT, PLAYER)


class Numbers(NamedTuple):
    """What a mod holds: its number, its page, and the pool the number is from."""
    number: int
    page: int
    pool: str = ENGINE

    def slots(self):
        """What no other mod may hold as well."""
        return {(PLAYER if self.pool == PLAYER else ENGINE, self.number), (PAGE, self.page)}

# Why a file reads as it does (status: settings / next_start / state).
OK, MISSING, INVALID, TOO_NEW = 'ok', 'missing', 'invalid', 'too-new'


def parse(data, name):
    """(value, how) for a contract file's bytes (None: no file): `how` is OK, MISSING, INVALID
    (not JSON, too big, not an object of this file's schema, or a version this loader does
    not read) or TOO_NEW (a newer schema_version). Readers ignore keys they do not know."""
    if data is None:
        return None, MISSING
    if len(data) > JSON_BYTES:
        return None, INVALID
    try:
        value = json.loads(data.decode('utf-8'), parse_constant=refuse, object_pairs_hook=distinct)
    except (ValueError, UnicodeDecodeError, RecursionError):
        return None, INVALID
    if not isinstance(value, dict) or value.get('schema') != SCHEMAS[name] or \
            type(value.get('schema_version')) is not int or count_values(value) > TOKENS or too_deep(value):
        return None, INVALID
    if value['schema_version'] > VERSION:
        return value, TOO_NEW
    if value['schema_version'] < VERSION:
        return None, INVALID
    return value, OK


def refuse(constant):
    raise ValueError(constant)  # NaN and Infinity are not JSON


def distinct(pairs):
    """An object, refused when it names a key twice."""
    require_distinct = len({k for k, _v in pairs}) == len(pairs)
    if not require_distinct:
        raise ValueError('a key given twice')
    return dict(pairs)


DEPTH = 16  # the deepest a value may lie (the top value at 0)


def too_deep(value, depth=0):
    if depth > DEPTH:
        return True
    children = value.values() if isinstance(value, dict) else value if isinstance(value, list) else ()
    return any(too_deep(v, depth + 1) for v in children)


def count_values(value):
    """JSON values in a document, keys included (the device's token count)."""
    if isinstance(value, dict):
        return 1 + sum(1 + count_values(v) for v in value.values())
    if isinstance(value, list):
        return 1 + sum(count_values(v) for v in value)
    return 1


def settings(data):
    """(enabled ids, bytewise sorted; options; how). Missing, invalid or too new: nothing enabled."""
    value, how = parse(data, SETTINGS)
    if how != OK:
        return [], {}, how
    modules = value.get('modules', {})
    options = value.get('options', {})
    if not isinstance(modules, dict) or not isinstance(options, dict):
        return [], {}, INVALID
    enabled = sorted((id for id, m in modules.items() if ID.fullmatch(id) and isinstance(m, dict) and
                      m.get('enabled') is True), key=lambda id: id.encode('ascii'))
    if len(enabled) > MAX_ENABLED:
        return [], {}, INVALID
    return enabled, options, OK


def next_start(data):
    """(no_modules, how): missing or invalid reads as an ordinary start; too new as no modules."""
    value, how = parse(data, NEXT_START)
    if how == TOO_NEW:
        return True, how
    if how != OK:
        return False, how
    return value.get('no_modules') is True, how


def crc_text(crc):
    return f'{crc:08x}'


def numbers_of(n):
    """An entry of state.json's "numbers" as Numbers, or None for one out of shape."""
    pools = [p for p in NUMBER_POOLS if p in n] if isinstance(n, dict) else []
    if len(pools) != 1 or not all(type(n.get(k)) is int and 1 <= n[k] <= 255 for k in (pools[0], PAGE)):
        return None
    return Numbers(n[pools[0]], n[PAGE], pools[0])


def state(data):
    """(numbers {id: Numbers}, skipped {id: (crc32, reason)}, how). MISSING starts with
    no holds and lets the loader assign fresh numbers and write state.json (unless an unrepaired
    state.damaged.json awaits repair); INVALID hands out no new numbers (the loader keeps it as
    state.damaged.json, and what salvage reads of it); TOO_NEW is read but never assigned or written; an entry out of shape, a
    number held twice or more than MAX_HELD numbers make it INVALID."""
    value, how = parse(data, STATE)
    if how in (MISSING, INVALID):
        return {}, {}, how
    numbers, skipped = value.get('numbers', {}), value.get('skipped', {})
    if not isinstance(numbers, dict) or not isinstance(skipped, dict) or len(numbers) > MAX_HELD or \
            len(skipped) > MAX_SKIPPED:
        return {}, {}, INVALID
    held, taken = {}, set()
    for id, n in numbers.items():
        entry = numbers_of(n)
        if not ID.fullmatch(id) or entry is None or taken & entry.slots():
            return {}, {}, INVALID
        taken |= entry.slots()
        held[id] = entry
    skips = {}
    for id, s in skipped.items():
        if not ID.fullmatch(id) or not isinstance(s, dict) or not isinstance(s.get('crc32'), str) or \
                not re.fullmatch(r'[0-9a-f]{8}', s['crc32']) or not isinstance(s.get('reason'), str) or \
                not re.fullmatch(r'[a-z0-9-]{1,23}', s['reason']):
            return {}, {}, INVALID
        skips[id] = (int(s['crc32'], 16), s['reason'])
    return held, skips, how


def salvage(data):
    """The numbers a damaged state.json still gives, {id: Numbers}: every `"id": {"engine": n, "page": n}` in
    it, of any pool, in order. Of two that share an ID or a number the first counts. The loader keeps those mods registered with
    their numbers and silent until a manager repairs the file."""
    held, at = {}, 0
    if data is None or len(data) > JSON_BYTES:
        return held
    while len(held) < MAX_HELD and (found := SALVAGED.search(data, at)):
        at = found.start() + 1
        try:
            n = json.loads(found[2], object_pairs_hook=distinct)
        except ValueError:
            continue
        id, entry = found[1].decode('ascii'), numbers_of(n)
        if entry and id not in held and not entry.slots() & set().union(*(h.slots() for h in held.values())):
            held[id] = entry
    return held


def write_state(numbers, skipped):
    """state.json as the loader writes it: ids in bytewise order, one line each."""
    order = lambda d: sorted(d, key=lambda id: id.encode('ascii'))
    entries = {id: Numbers(*n) for id, n in numbers.items()}
    lines = [f'  "{id}": {{"{entries[id].pool}": {entries[id].number}, "page": {entries[id].page}}}' for id in order(entries)]
    skips = [f'  "{id}": {{"crc32": "{crc_text(skipped[id][0])}", "reason": "{skipped[id][1]}"}}' for id in order(skipped)]
    rows = lambda items: ''.join(x + (',\n' if k + 1 < len(items) else '\n') for k, x in enumerate(items))
    return ('{"schema": "open-xy.state", "schema_version": 1,\n"numbers": {\n' + rows(lines) +
            '},\n"skipped": {\n' + rows(skips) + '}}\n').encode('ascii')


def fnv1a(text):
    """FNV-1a, 32-bit, of the id's bytes (machines.fnv1a)."""
    value = 0x811c9dc5
    for byte in text.encode('ascii'):
        value = (value ^ byte) * 0x01000193 & 0xffffffff
    return value


def pools(rules):
    """(each pool's numbers, each pool's numbers never given), by pool name, from the profile's
    identity rules, as the builder numbers a new machine (machines.number_pools,
    number_layout): an engine is never given an effect number, nor a page the last page."""
    from .machines import number_pools
    return number_pools(rules), {ENGINE: set(rules['effects']), EFFECT: set(), PLAYER: set(), PAGE: {rules['pages'] - 1}}


def can_assign(how):
    """Whether a state.json read status permits assigning fresh numbers and writing state.json."""
    return how in (OK, MISSING)


def state_numbers(identity, rules):
    """The Numbers state.json holds for a machine with these layout numbers ({pool: number, 'page': page}). One on a
    stock page (a sampler's or the effects', by number: what builder/core.mjs packagedNumbers and XY Forever go by) has
    none of its own there: its page is None, and as a loaded mod it gets one like any other. A player is never on one."""
    pool = next(pool for pool in NUMBER_POOLS if pool in identity)
    stock = pool != PLAYER and identity['page'] in {*rules['sample_pages'], rules['effect_page']}
    return Numbers(identity[pool], None if stock else identity['page'], pool)


def fixed_numbers(rules):
    """{id: Numbers} of the machines whose numbers are the same in every firmware (machines.FIXED_NUMBERS)."""
    from .machines import FIXED_NUMBERS
    return {id: state_numbers(n, rules) for id, n in FIXED_NUMBERS.items()}


def assign(ids, held, pools, taken, kinds=None, fixed=None, reserved=None):
    """New or repaired numbers {id: Numbers} in bytewise id order: first any held entry whose
    number or page collides with taken (e.g. a built-in machine added to a new base) or with another
    machine's `fixed` numbers, or whose number is from another pool than its installed package's kind
    takes, moves to the first free number in that pool; then each fixed machine that holds others gets
    its own; then each id in `ids` holding none gets its fixed numbers, or its first free number and page
    from FNV-1a(id) modulo the pool's size, upward and wrapping (machines.preferred). Taken, fixed,
    `reserved` and held numbers are never given, but one of `reserved` that is held stays; an id for which
    a pool has no free number keeps its old number (or gets none). `pools`, `taken`: as contract.pools gives
    them. `kinds`: {id: the pool its installed package's number is from}; an id not in it keeps its pool, and
    a new one takes an engine number. An extension takes none, and gives back what its id holds: None in the
    result. `fixed`: {id: Numbers} (fixed_numbers); `reserved`: numbers by pool."""
    kinds, fixed, reserved = kinds or {}, fixed or {}, reserved or {}
    dropped = {id: None for id in held if kinds.get(id) == EXTENSION}
    now = {id: Numbers(*n) for id, n in held.items() if id not in dropped}
    # The base has its own machine of that ID when its number is taken. (Engines: no engine is given an effect
    # number, but the effects' taken ones are the base's machines' alone.)
    fixed = {id: n for id, n in fixed.items() if n.number not in taken[EFFECT if n.pool == ENGINE else n.pool]}
    owned = {slot for n in fixed.values() for slot in n.slots()}
    space = lambda pool: ENGINE if pool == EFFECT else pool
    order = lambda ids: sorted(ids, key=lambda i: i.encode('ascii'))

    def own(id, pool):
        return fixed[id] if id in fixed and fixed[id].pool == pool else None

    def number(id, pool, mine, old):
        """Its fixed number, else the one it has where that may stay, else the first free one, or None."""
        used = {slot for other, n in now.items() if other != id for slot in n.slots()}
        if mine is not None and (space(pool), mine) not in used:
            return mine
        if old is not None and (old == mine or old not in taken[pool] and (space(pool), old) not in owned):
            return old
        if id in now:
            used |= now[id].slots()
        start = fnv1a(id) % len(pools[pool])
        return next((n for n in pools[pool][start:] + pools[pool][:start]
                     if n not in taken[pool] and n not in reserved.get(pool, ()) and (space(pool), n) not in owned | used), None)

    given = dict(dropped)
    pool_of = lambda id: kinds.get(id, now[id].pool if id in now else ENGINE)
    for id in sorted(order(now), key=lambda i: own(i, pool_of(i)) is not None):
        old, pool = now[id], pool_of(id)
        mine = own(id, pool)
        n = number(id, pool, mine and mine.number, old.number if old.pool == pool else None)
        if n is not None:
            now[id] = now[id]._replace(number=n, pool=pool)
        page = number(id, PAGE, mine and mine.page, old.page)
        if page is not None:
            now[id] = now[id]._replace(page=page)
        if now[id] != old:
            given[id] = now[id]
    for id in order(i for i in ids if i not in now and kinds.get(i) != EXTENSION):
        if len(now) == MAX_HELD:
            break
        pool = pool_of(id)
        mine = own(id, pool)
        n, page = number(id, pool, mine and mine.number, None), number(id, PAGE, mine and mine.page, None)
        if n is None or page is None:
            continue
        now[id] = given[id] = Numbers(n, page, pool)
    return given


def own_pages():
    """The pages a seed may give: none a fixed machine's, the site's or the reserved last one."""
    from .loadable.loader_source import reserved_numbers
    from .pipeline import config
    rules = config()['identities']
    every, taken = pools(rules)
    kept = taken[PAGE] | reserved_numbers(rules=rules)[PAGE] | {n.page for n in fixed_numbers(rules).values()}
    return [p for p in every[PAGE] if p not in kept]


def seed(state_data, numbers):
    """state.json bytes with `numbers` {id: Numbers} held as well (a manager's seed,
    such as sdk.py build's from its layout), or None when the device's state should not be
    touched: unreadable, too new, or already holding every given id. An id the device already
    holds keeps its numbers, and a given number the device holds for another id is not seeded
    (the loader numbers that mod itself). A page of None (machines on a stock page have none of their
    own in a layout), or one the device holds for another id, becomes a free one: projects find a
    machine by its number."""
    held, skipped, how = state(state_data)
    if how in (INVALID, TOO_NEW):
        return None
    pages = own_pages()
    used = set().union(*(n.slots() for n in held.values()))
    added = dict(held)
    for id, given in sorted(numbers.items(), key=lambda item: (item[1][1] is None, item[0])):
        given = Numbers(*given)
        if id in held or len(added) >= MAX_HELD:
            continue
        if given.page is None or (PAGE, given.page) in used:
            start = fnv1a(id) % len(pages)
            given = given._replace(page=next((p for p in pages[start:] + pages[:start]
                                              if (PAGE, p) not in used), given.page))
        if given.page is None or used & given.slots():
            continue
        added[id] = given
        used |= given.slots()
    if how == OK and added == held:
        return None
    return write_state(added, skipped)


def merge_settings(settings_data, enable):
    """settings.json bytes with the mods in `enable` turned on, everything else the device's
    settings hold kept. A newer contract file yields None. An unreadable file starts
    with every mod off. Already enabled mods keep the original bytes."""
    enable = tuple(enable)
    value, how = parse(settings_data, SETTINGS)
    if how == TOO_NEW:
        return None
    if how != OK or not isinstance(value.get('modules', {}), dict) or not isinstance(value.get('options', {}), dict):
        value = {'schema': SCHEMAS[SETTINGS], 'schema_version': VERSION, 'modules': {}, 'options': {}}
    else:
        modules = value.get('modules', {})
        if all(isinstance(modules.get(id), dict) and modules[id].get('enabled') is True for id in enable):
            return settings_data
    value.setdefault('modules', {})
    value.setdefault('options', {})
    for id in enable:
        entry = value['modules'].get(id)
        value['modules'][id] = dict(entry if isinstance(entry, dict) else {}, enabled=True)
    result = (json.dumps(value, indent=1, sort_keys=False) + '\n').encode('utf-8')
    require(settings(result)[2] == OK, 'The merged settings exceed the contract limits')
    return result


def plan(enabled, held, skipped, how, crcs, no_modules, slots=144, extensions=()):
    """The start the loader makes, as [(id, number, page, outcome)] in slot order: the
    enabled mods (bytewise; of these, the `extensions` hold no number and have 0 for each), then the held mods that
    are not enabled. Outcome: 'load', 'off' (not enabled: registered silent with its numbers), 'not-installed' (that,
    with no file), 'skipped' (state.json
    skips this package: crcs[id] is the CRC it was skipped at), 'no-modules', 'damaged' (state.json is, and `held`
    what salvage read of it: registered silent with its numbers), or 'no-number'
    (state damaged, too-new or full). `crcs`: each installed package's CRC. New numbers come from assign (state OK or MISSING). `slots`: the most a
    start plans (loadable.SLOTS)."""
    out = []
    for id in enabled:
        if id in held:
            number, page = held[id][:2]
        elif id in extensions:
            number = page = 0
        else:
            out.append((id, 0, 0, 'no-number'))
            continue
        if no_modules:
            outcome = 'no-modules'
        elif how == INVALID and id in held:
            outcome = 'damaged'
        elif id in skipped and crcs.get(id) == skipped[id][0]:
            outcome = 'skipped'
        else:
            outcome = 'load'
        out.append((id, number, page, outcome))
    for id in sorted((i for i in held if i not in enabled), key=lambda i: i.encode('ascii')):
        out.append((id, *held[id][:2], 'off' if id in crcs else 'not-installed'))
    numbered = [x for x in out if x[3] != 'no-number']
    return numbered[:slots], [x for x in out if x[3] == 'no-number'] + numbered[slots:]
