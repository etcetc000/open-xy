"""Open-XY loadable / eligible: which mods can be loaded, and which of their objects go into the file."""
from ..formats import require
from .descriptors import DISPLAY_FLAGS
from .xymod import GIVEN_NUMBER, GIVEN_PAGE, KINDS, SLOTS


def loaded(m):
    """Its place in --loadable (from 1) for a machine linked apart, else False; None, or a
    machine record without the field, is never loadable."""
    return getattr(m, 'loadable', False)


def in_parts(m):
    """Whether a machine is a loadable synth, whose file has an audio and a GUI part of their own. Any other
    kind's holds its objects as a build links them in, as one part (link_machine)."""
    return bool(loaded(m)) and m.kind == 'synth'


def is_body(m, step):
    """A loadable synth's objects that make its audio part instead of the base."""
    return in_parts(m) and (step == 'voice' or step.startswith(('source:', 'native:', 'module:')))


def is_gui_part(m, step):
    """A loadable synth's object that makes its GUI part: its display unit."""
    return in_parts(m) and step in ('display', 'control')


def draws_part(m):
    """Whether a loadable machine's page is its own GUI part: a display the runtime's renderer
    draws. A machine with an unsupported authored display is refused by check_machines."""
    display = m.definition['resources'].get('display')
    return bool(display) and not unsupported_display(display)


def unsupported_display(display):
    from ..definitions import EXTENDED_KEYS, extended_display
    if not extended_display(display):
        return ()
    unsupported = set(EXTENDED_KEYS) - DISPLAY_FLAGS.keys() - {'commands'}
    keys = tuple(sorted(key for key in unsupported if display.get(key)))
    return keys or (() if display.get('affine') else ('non-affine extended paths',))


def in_file(m, step):
    """A loadable machine's objects that go into its file, never the base."""
    return bool(loaded(m)) and not in_parts(m) or is_body(m, step) or is_gui_part(m, step)


# What a note player may declare that needs a service no loader base links (tooling/native/services.py).
PLAYER_REFUSED = {
    'patternLoop': 'loops kept with the pattern',
    'globalState': 'state kept for the whole device',
    'stateExtraBytes': 'more state than a player has',
    'shiftButtons': 'Shift with a button',
    'noteSource': 'where a note came from',
    'tonePitch': 'tones moved in pitch',
}


def disqualified(m):
    """Why a machine cannot be loadable, or None. Shared state is a request block; a
    service the base calls into per machine (track control, a Shift row, hidden pages, a
    track stage, a synth's own audio on screen, the device identity, the boot ROM's floating
    point) is not yet, nor are voices in the stock heap (tooling/voice_heap.py), which a load
    could not give back. Nor is a player that needs a service no base links (PLAYER_REFUSED)."""
    from .. import audio_telemetry, rom_float, track_stage, voice_heap
    from ..adapters import player_project_bytes
    from ..definitions import PROJECT_STATE_DEFAULT, device_identity
    if m.kind not in KINDS:
        return f'the loader does not load {m.kind} machines yet'
    definition = m.definition
    if definition.get('hidePages'):
        return 'hidden pages (a page service)'
    if track_stage.track_stage(m) is not None:
        return 'a track stage (resources.trackStage)'
    if m.kind == 'synth' and audio_telemetry.users([m]):
        return 'its own audio on screen (the audio transport service)'
    if device_identity(definition):
        return 'the device identity (deviceIdentity)'
    if definition['resources'].get('deviceSeed'):
        return 'a device seed (deviceSeed, read from the device identity)'
    if rom_float.declares(definition):
        return "the boot ROM's floating point (romFloat)"
    if 'voiceBytes' in definition['resources'] and voice_heap.on_heap(m):
        return 'voices in the stock heap (a pool above the static limit)'
    if m.kind == 'player' and player_project_bytes(m) > PROJECT_STATE_DEFAULT:
        return f'more than {PROJECT_STATE_DEFAULT} bytes saved with the project (resources.projectStateBytes)'
    refused = [f'{PLAYER_REFUSED[k]} (resources.{k})' for k in PLAYER_REFUSED if definition['resources'].get(k)]
    if m.kind == 'player' and refused:
        return refused[0]
    return None


def machine_numbers(m, stock_effect_page):
    """The number symbols a machine's part is linked with (link_part): the number and the page the device gives its
    slot, or, for a machine on a stock page, that page's constant."""
    p, own = m.prefix, m.display != 'stock'
    if m.kind == 'player':
        return {f'{p}_player_id': GIVEN_NUMBER, f'{p}_page_id': GIVEN_PAGE}
    if m.kind == 'effect':
        return {f'{p}_fx_id': GIVEN_NUMBER, f'{p}_fx_page_id': GIVEN_PAGE if own else (stock_effect_page,)}
    if m.kind == 'sample':
        return {f'{p}_engine_id': GIVEN_NUMBER, f'{p}_page_id': (m.sample_page,),
                **({f'{p}_screen_page_id': GIVEN_PAGE} if own else {})}
    return {f'{p}_engine_id': GIVEN_NUMBER, f'{p}_page_id': GIVEN_PAGE}


def refusal(m):
    """Why one machine cannot be loadable, by its eligibility or its authored display, as a message; or None."""
    reason = disqualified(m)
    if reason is not None:
        return f'cannot be loadable: {reason}'
    display = m.definition['resources'].get('display')
    unsupported = unsupported_display(display) if display and m.kind == 'synth' else ()
    return f'loadable display does not support {", ".join(unsupported)}' if unsupported else None


def check_machine(m):
    """Check one loadable machine's eligibility and authored display support."""
    reason = refusal(m)
    require(reason is None, f'{m.id}: {reason}')


def check_machines(machines, *, limit=SLOTS):
    chosen = [m for m in machines if loaded(m)]
    if limit is not None:
        require(len(chosen) <= limit, f'At most {limit} loadable machines')
    for m in chosen:
        check_machine(m)


def gui_objects(compiled, units, m):
    """A loadable machine's GUI part, in link order: its display unit, then each of its own
    source objects that defines something the part imports, until none does. Built in,
    the display shares one image with the engine on each role: weave's display runs the
    engine to draw it, butterfly's reads its tables (in its voice unit, which holds its
    sources). The GUI role gets its own copy, as each role has of a built-in machine.
    `compiled`: each unit's object bytes by name, before inline definitions are folded, so an
    inline function the display has itself never brings the voice unit in."""
    from ..runtime import symbols
    mine = [(name, step) for name, owner, step in units if owner is m]
    chosen = [name for name, step in mine if is_gui_part(m, step)]
    pool = [name for name, step in mine if is_body(m, step)]
    if not chosen:
        return []
    table = {name: symbols(compiled[name]) for name in chosen + pool}
    defined = set().union(*(table[name][0] for name in chosen))
    wanted = set().union(*(table[name][1] for name in chosen))
    while True:
        more = [name for name in pool if name not in chosen and table[name][0] & (wanted - defined)]
        if not more:
            return [name for name, _step in mine if name in chosen + more]
        for name in more:
            chosen.append(name)
            defined |= table[name][0]
            wanted |= table[name][1]
