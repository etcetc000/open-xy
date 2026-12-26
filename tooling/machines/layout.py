"""Open-XY machines / layout."""
import json
import re
from dataclasses import replace
from pathlib import Path
from ..definitions import ROOT, stock_name
from ..formats import require
from ..memory import LAYOUT_STEP, mib_name
from ..pipeline import config
from .model import SAMPLE_BASES
from .validation import check_identity, fits


# Machine numbers. Projects store a track's engine, effect and page numbers, so a
# machine keeps its numbers in a firmware for good. The first Open-XY firmware gave
# its own machines fixed numbers, held in every firmware whether or not it holds the
# machine (FIXED_NUMBERS). Every other machine is given numbers by a layout: the firmware's record of
# every number it has given out, including to machines since dropped, which stay
# held so an old project never opens another machine. Machines new to a layout get
# the numbers they ask for when free (only machines before SDK 1.5 ask for any), then
# each number still missing from its own place in the pool: preferred(), so a build
# without a layout gives a machine the same numbers whatever else it holds, unless
# two machines' places collide. Machines are numbered in ID order, never collection order.
# Engines never take an effect number (number_layout reserved), and a layout's engine number
# among them, which earlier SDKs gave, is let go once: the machine keeps its page.
# builder/core.mjs numberLayout applies the same rules (tests/fixtures/numbers.json).
LAYOUT_FORMAT = 'opxy-layout/1'
FIXED_NUMBERS = {'fm2op': {'engine': 34, 'page': 82}, 'macroosc': {'engine': 26, 'page': 83},
                 'ringmod': {'effect': 1, 'page': 21}, 'timestretch': {'engine': 35, 'page': 7}}
# Numbers a site reserves for machines it does not publish, such as an encrypted site bundle's
# (tooling/site_bundle.py, docs/catalog.md#encrypted-site-bundles): catalog/bundles.json "reserved", each naming
# its machine by reserved_name(id) only. Like fixed numbers they are held in every firmware, whether or not it
# holds the machine, except that a layout comes first (held_reservations): a reservation yields to a layout that
# lists its machine or that gives one of its numbers to another machine that keeps it, since projects store them.
# The machine is then numbered like any other, asking for its reserved numbers. builder/core.mjs numberLayout
# applies the same rule (tests/fixtures/numbers.json).
BUNDLE_CATALOG = ROOT / 'catalog/bundles.json'
RESERVED_NAME = re.compile(r'^[0-9a-f]{16}$')


def reserved_name(machine_id):
    """How a reservation names its machine: the first 16 hex digits of its ID's SHA-256."""
    import hashlib
    return hashlib.sha256(machine_id.encode('utf-8')).hexdigest()[:16]


def check_reserved(rules, reserved):
    """A reservation list: [{"machine": reserved_name(id), "numbers": identity}], each a valid identity."""
    require(isinstance(reserved, list), 'Reserved numbers must be a list')
    names = set()
    for r in reserved:
        require(isinstance(r, dict) and set(r) == {'machine', 'numbers'} and isinstance(r['machine'], str) and
                RESERVED_NAME.match(r['machine']) and isinstance(r['numbers'], dict) and
                sorted(r['numbers']) in (['engine', 'page'], ['effect', 'page'], ['page', 'player']) and
                all(isinstance(v, int) and not isinstance(v, bool) for v in r['numbers'].values()),
                'Invalid reserved numbers: ' + json.dumps(r))
        kind = 'player' if 'player' in r['numbers'] else 'effect' if 'effect' in r['numbers'] else 'synth'
        check_identity(rules, kind, r['numbers'])
        require(r['machine'] not in names, 'Numbers reserved twice for one machine: ' + r['machine'])
        names.add(r['machine'])
    return reserved


def site_reserved(path=None):
    """The numbers this site reserves (catalog/bundles.json), [] without the file."""
    from . import BUNDLE_CATALOG
    path = Path(path or BUNDLE_CATALOG)
    if not path.exists():
        return []
    value = json.loads(path.read_text(encoding='utf-8'))
    require(isinstance(value, dict) and value.get('schema') == 1, 'Unsupported bundle catalog: ' + str(path))
    return check_reserved(config()['identities'], value.get('reserved', []))


# SDK features a site may build its shared units for though none of its own machines asks (catalog/bundles.json
# "features"): those an encrypted site bundle's machines use. Each is a declared opt-in, and a selection without a
# machine using it runs as in a collection with such a machine: kit_controls (OPXY_KIT_CONTROLS: the shared drum
# units' calls into the drum-kit controls resolve to the link-time stub, kit_absent), model_edit (OPXY_MODEL_EDIT:
# the shared drum editor finds no kit in the empty table of model editors) and control_interaction (synth_controls
# records the last control touched, which nothing then reads). Every build from the checkout reads the list, so
# native builds match the site's links. A site that declares none builds as before.
SITE_FEATURES = ('control_interaction', 'kit_controls', 'model_edit')


def site_features(path=None):
    """The SDK features this site builds its shared units for (catalog/bundles.json "features"), () without any."""
    from . import BUNDLE_CATALOG
    path = Path(path or BUNDLE_CATALOG)
    if not path.exists():
        return ()
    value = json.loads(path.read_text(encoding='utf-8'))
    require(isinstance(value, dict) and value.get('schema') == 1, 'Unsupported bundle catalog: ' + str(path))
    features = value.get('features', [])
    require(isinstance(features, list) and all(f in SITE_FEATURES for f in features) and
            len(set(features)) == len(features), 'Site features must be distinct, among: ' + ', '.join(SITE_FEATURES))
    return tuple(sorted(features))


def with_reserved(fixed, reserved, names):
    """The fixed list ([(name, kind, identity)]) with the reserved numbers held too: by the machine among `names`
    (a layout's or the machines being numbered) whose reserved_name they give, else by a placeholder ('#' and the
    digest) that number_layout leaves out of the layout."""
    owners = {reserved_name(n): n for n in names}
    return list(fixed) + [(owners.get(r['machine'], '#' + r['machine']), None, dict(r['numbers'])) for r in reserved]


def held_reservations(rules, fixed, reserved, layout):
    """The reservations held with this layout (number_layout): each, unless the layout lists its machine (whose
    numbers the layout then gives) or gives one of its numbers to a machine that keeps it there. A layout from before
    a reservation may hold its numbers, and projects store them, so the reservation yields: its machine is numbered
    like any other, asking for the reserved numbers that are still free."""
    pools = number_pools(rules)
    fixed_names = {name for name, _kind, _identity in fixed}
    fixed_engines = {identity['engine'] for _name, _kind, identity in fixed if 'engine' in identity}
    listed, kept = set(), set()
    for name, identity in (layout or {}).items():
        listed.add(reserved_name(name))
        # Numbers number_layout lets go are not kept: an unusable effect number (with its page), or an engine number
        # among the effect numbers that no fixed machine holds (its machine keeps its page).
        if name in fixed_names or 'effect' in identity and identity['effect'] not in pools['effect']:
            continue
        if ('engine' in identity and identity['engine'] in pools['engine'] and identity['engine'] in rules['effects']
                and identity['engine'] not in fixed_engines):
            kept.update(key for key in occupied(rules, identity) if key[0] == 'page')
        else:
            kept.update(occupied(rules, identity))
    return [r for r in reserved if r['machine'] not in listed and not kept.intersection(occupied(rules, r['numbers']))]


def number_pools(rules):
    """The numbers a machine new to a layout may be given, lowest first. Engines come only
    from the relocated table above stock's "none" value: the gaps in stock's own table
    below it are left for stock."""
    engines = [n for n in range(rules['engine_none'] + 1, rules['engines']) if n not in rules['stock_engines']]
    return dict(engine=engines, page=list(range(rules['page_none'] + 1, rules['pages'])), effect=list(rules['effects']), player=list(rules['players']))


def fnv1a(text):
    """FNV-1a, 32-bit, of the text's UTF-8 bytes."""
    value = 0x811c9dc5
    for byte in text.encode('utf-8'):
        value = (value ^ byte) * 0x01000193 & 0xffffffff
    return value


def preferred(pool, name):
    """A pool's numbers in the order a machine new to a layout takes the first free one:
    from the machine's own place, FNV-1a of its ID modulo the pool's size, upward and
    wrapping around."""
    start = fnv1a(name) % len(pool)
    return pool[start:] + pool[:start]


def occupied(rules, identity):
    """What an identity holds: its engine or effect number, and its own page. Effects share
    the FX page and sample engines a stock sample page. Stock reads a send track's effect
    number as its engine, so an effect also holds that engine number: no engine shares it."""
    keys = [(slot, identity[slot]) for slot in ('engine', 'effect', 'player') if slot in identity]
    if 'effect' in identity:
        keys.append(('engine', identity['effect']))
    if identity['page'] not in rules['sample_pages'] and identity['page'] != rules['effect_page']:
        keys.append(('page', identity['page']))
    return keys


def read_layout(path):
    """A layout file's numbers by machine ID. The builder's saved selection is a layout too.
    layout_memory reads its memory choice; companions need only the numbers."""
    value = json.loads(Path(path).read_text(encoding='utf-8'))
    profile = config()
    require(isinstance(value, dict) and value.get('format') == LAYOUT_FORMAT and isinstance(value.get('machines'), dict),
            f'{path} is not a machine layout ({LAYOUT_FORMAT})')
    # Earlier profiles with the same identity rules number machines the same way.
    require(value.get('profile') in (profile['id'], *profile.get('layout_profiles', ())),
            f"{path} is a layout for {value.get('profile')}, not {profile['id']}")
    # The builder's and sdk.py build's experimental larger memory (profile experimental_memory).
    # The same shape the builder accepts (builder/core.mjs readLayout): neither member, or both,
    # reserved_bytes read as JavaScript's JSON.parse reads it (a double, e.g. 4194304.0).
    reserved = value.get('reserved_bytes')
    try:
        reserved = float(reserved) if type(reserved) in (int, float) else None
    except OverflowError:
        reserved = None  # JavaScript reads it as Infinity
    require(('memory' not in value and 'reserved_bytes' not in value) or
            (value.get('memory') == 'full' and 'reserved_bytes' not in value) or
            (value.get('memory') == 'expanded' and reserved is not None and reserved.is_integer() and
             reserved > 0 and reserved % LAYOUT_STEP == 0),
            f'{path} has an invalid memory choice')
    return check_layout_numbers(value['machines'], 'the layout')


def layout_memory(path):
    """The memory a layout's build used: 'expanded' or 'full' when recorded and offered by this
    SDK, else 'standard'. A layout from a size this SDK doesn't offer is refused, so a build
    never quietly takes another size; --memory chooses one instead."""
    read_layout(path)
    value = json.loads(Path(path).read_text(encoding='utf-8'))
    if 'memory' not in value:
        return 'standard'
    if value['memory'] == 'full':
        return 'full'
    offered = config().get('experimental_memory', {}).get('reserved_bytes')
    require(offered is not None and value['reserved_bytes'] == offered,
            f"{path} is from a build with {mib_name(value['reserved_bytes'])} experimental memory, which this SDK "
            'does not offer: pass --memory standard or --memory expanded to choose one')
    return 'expanded'


def check_layout_numbers(machines, where):
    """Layout numbers by machine ID: an engine and page, or an effect and page, each."""
    for name, identity in machines.items():
        stock_name(name)
        require(isinstance(identity, dict) and set(identity) in ({'engine', 'page'}, {'effect', 'page'}, {'player', 'page'}) and
                all(type(n) is int for n in identity.values()), f'{name}: invalid numbers in {where}')
    return machines


def layout_document(numbers, reserved_bytes=None, memory=None):
    """A layout of these numbers; with memory='full' for the dynamic full-memory layout, or
    reserved_bytes for a fixed experimental memory layout, as the builder records it."""
    document = {'format': LAYOUT_FORMAT, 'profile': config()['id'], 'machines': dict(sorted(numbers.items()))}
    if memory == 'full':
        document.update(memory='full')
    elif reserved_bytes is not None:
        document.update(memory=memory or 'expanded', reserved_bytes=reserved_bytes)
    return document


def owns_page(rules, kind, page):
    """Whether a machine that needn't draw (an effect or a sample engine) is on a page of its own."""
    if kind == 'effect':
        return page != rules['effect_page']
    return kind == 'sample' and page not in rules['sample_pages']


def number_layout(rules, fixed, layout, machines, site_numbers=()):
    """The layout after numbering `machines`: every number `layout` held, the fixed
    machines' and any given out now. Machines are (id, kind, requested identity), None
    where they ask for no number; fixed ones (id, kind, identity). A sample engine's
    stock page is its base's, part of what it is. `site_numbers`: numbers the site reserves
    (site_reserved), held as fixed numbers are (with_reserved) unless the layout comes first (held_reservations)."""
    held = held_reservations(rules, fixed, site_numbers, layout)
    # A machine whose reservation yields asks for its reserved numbers, given where still free.
    asks = {r['machine']: r['numbers'] for r in site_numbers if r not in held}
    machines = [(name, kind, {**requested, **{k: v for k, v in asks.get(reserved_name(name), {}).items()
                                               if requested.get(k) is None}}) for name, kind, requested in machines]
    fixed = with_reserved(fixed, held, [*(layout or {}), *(m[0] for m in machines)])
    pools = number_pools(rules)
    numbers, holders = {}, {}

    def hold(name, identity):
        for key in occupied(rules, identity):
            holder = holders.setdefault(key, name)
            require(holder == name, f'{name} holds {key[0]} {key[1]}, which this site reserves for another machine'
                    if holder.startswith('#') or name.startswith('#') else
                    f'{name} and {holder} both hold {key[0]} {key[1]} in this layout')
        numbers[name] = dict(identity)

    # An effect number is also held as an engine number (occupied).
    keys = lambda slot, n: [(slot, n)] + ([('engine', n)] if slot == 'effect' else [])
    # The last page is reserved for an SDK overlay screen: in the pool, so every
    # other machine keeps its own place, never given out, and still valid in a
    # layout that already gave it (check_identity), as earlier SDKs did. Likewise
    # an engine is never given an effect number: stock reads a send's effect number
    # as an engine number (occupied), so effects have their pool to themselves and
    # only the fixed machines (FIXED_NUMBERS) hold engine numbers in it.
    reserved = lambda slot, n: (slot == 'page' and n == rules['pages'] - 1) or (slot == 'engine' and n in rules['effects'])
    free = lambda slot, n: not reserved(slot, n) and not any(k in holders for k in keys(slot, n))

    def take(name, identity, slot, n):
        identity[slot] = n
        for key in keys(slot, n):
            holders[key] = name

    for name, _kind, identity in fixed:
        hold(name, identity)
    fixed_engines = {identity['engine'] for _name, _kind, identity in fixed if 'engine' in identity}
    moved, released = [], {}
    for name, identity in (layout or {}).items():
        if name in numbers:
            require(numbers[name] == identity, f'{name} has fixed numbers; the layout gives it others')
        elif 'effect' in identity and identity['effect'] not in pools['effect']:
            # An effect number later found unusable on stock (its controls never
            # moved) is let go: the machine is numbered again like a new one.
            continue
        elif ('engine' in identity and identity['engine'] in pools['engine'] and identity['engine'] in rules['effects'] and
              identity['engine'] not in fixed_engines):
            # An engine number among the effect numbers, which earlier SDKs gave out
            # (from the engine pool alone), is let go too (below); a fixed machine's is
            # never another's, and a stock engine's is refused as before.
            n = identity['engine']
            require(released.setdefault(n, name) == name, f'{name} and {released[n]} both hold engine {n} in this layout')
            moved.append(name)
        else:
            hold(name, identity)
    # Such a machine, in this build or not, keeps its page and is given an engine number
    # from its own place, in ID order, before any machine new to the layout. A project
    # saved with its old number reopens through the project's companion (tooling/projects.py).
    # The number may be held as an effect's (a site's reserved effect, or one the layout gives):
    # effects have those numbers to themselves, so the machine moves all the same.
    for name in sorted(moved):
        n = next((n for n in preferred(pools['engine'], name) if free('engine', n)), None)
        require(n is not None, f'No free engine number for {name}: every one is held in this layout')
        hold(name, dict(layout[name], engine=n))
    new = []
    for name, kind, requested in sorted(machines, key=lambda machine: machine[0]):
        own_page = owns_page(rules, kind, requested['page'])
        if name in numbers and own_page != owns_page(rules, kind, numbers[name]['page']):
            # An effect (SDK 1.7) or sample engine (SDK 1.8) that came to draw its own page,
            # or stopped: it keeps its number and is given a page, or gives its page up. Only
            # a sample engine forking the sampler draws.
            require(kind != 'sample' or (numbers[name]['page'] if own_page else requested['page']) == SAMPLE_BASES['sampler'],
                    f'{name} now forks another stock sampler; the layout holds its numbers for the old one')
            for key in [key for key, holder in holders.items() if holder == name and key[0] == 'page']:
                del holders[key]
            if own_page:
                new.append((name, kind, dict(numbers[name], page=None), ('page',)))
            else:
                numbers[name] = dict(numbers[name], page=requested['page'])
        elif name in numbers:
            check_identity(rules, kind, numbers[name])
            require(kind != 'sample' or own_page or numbers[name]['page'] == requested['page'],
                    f'{name} now forks another stock sampler; the layout holds its numbers for the old one')
        else:
            slot = 'player' if kind == 'player' else 'effect' if kind == 'effect' else 'engine'
            slots = (slot, 'page') if kind in ('synth', 'drum', 'player') or own_page else (slot,)
            new.append((name, kind, dict(requested), slots))
    # Requested numbers first, so no machine's preferred place takes one another asks for.
    for name, _kind, identity, slots in new:
        for slot in slots:
            n = identity[slot]
            identity[slot] = None
            if n in pools[slot] and free(slot, n):
                take(name, identity, slot, n)
    for name, kind, identity, slots in new:
        for slot in slots:
            if identity[slot] is None:
                n = next((n for n in preferred(pools[slot], name) if free(slot, n)), None)
                require(n is not None, f'No free {slot} number for {name}: every one is held in this layout')
                take(name, identity, slot, n)
        hold(name, check_identity(rules, kind, identity))
    return {name: identity for name, identity in numbers.items() if not name.startswith('#')}


def assign_numbers(machines, layout=None, fixed=None, reserved=None):
    """The machines with their numbers in this layout, and the layout after. `fixed` maps
    IDs to fixed numbers, by default FIXED_NUMBERS; a machine with fixed numbers asks for them.
    `reserved`: the site's reserved numbers, by default site_reserved()."""
    from . import FIXED_NUMBERS
    fixed = FIXED_NUMBERS if fixed is None else fixed
    reserved = site_reserved() if reserved is None else reserved
    for m in machines:
        require(m.id not in fixed or fits(m.identity, fixed[m.id]),
                f'{m.id} has fixed numbers; its machine.json asks for others')
        own = next((r['numbers'] for r in reserved if r['machine'] == reserved_name(m.id)), None)
        require(own is None or fits(m.identity, own), f'{m.id} has reserved numbers; its machine.json asks for others')
    numbers = number_layout(config()['identities'], [(name, None, identity) for name, identity in fixed.items()],
                            layout, [(m.id, m.kind, m.identity) for m in machines], reserved)
    assigned = [m if numbers[m.id] == m.identity else replace(m, identity=numbers[m.id], requested=m.identity)
                for m in machines]
    return assigned, numbers
