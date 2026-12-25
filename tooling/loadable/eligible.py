"""Open-XY loadable / eligible: which mods can be loaded, and which of their objects go into the file."""
from ..formats import require
from .descriptors import DISPLAY_FLAGS
from .xymod import SLOTS


def loaded(m):
    """Its place in --loadable (from 1) for a machine linked apart, else False; None, or a
    machine record without the field, is never loadable."""
    return getattr(m, 'loadable', False)


def is_body(m, step):
    """A loadable machine's objects that make its audio part instead of the base."""
    return loaded(m) and (step == 'voice' or step.startswith(('source:', 'native:', 'module:')))


def is_gui_part(m, step):
    """A loadable machine's object that makes its GUI part: its display unit."""
    return loaded(m) and step in ('display', 'control')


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
    """A loadable machine's objects that go into its file, either part, never the base."""
    return is_body(m, step) or is_gui_part(m, step)


def disqualified(m):
    """Why a machine cannot be loadable, or None. Shared state is a request block; a
    service the base calls into per machine (track control, a Shift row, hidden pages, a
    track stage, its own audio on screen, the device identity, the boot ROM's floating
    point) is not yet, nor are voices in the stock heap (tooling/voice_heap.py), which a load
    could not give back."""
    from .. import audio_telemetry, rom_float, track_stage, voice_heap
    from ..definitions import device_identity
    if m.kind != 'synth':
        return 'not a synth'
    definition = m.definition
    if definition.get('hidePages'):
        return 'hidden pages (a page service)'
    if track_stage.track_stage(m) is not None:
        return 'a track stage (resources.trackStage)'
    if audio_telemetry.users([m]):
        return 'its own audio on screen (the audio transport service)'
    if device_identity(definition):
        return 'the device identity (deviceIdentity)'
    if definition['resources'].get('deviceSeed'):
        return 'a device seed (deviceSeed, read from the device identity)'
    if rom_float.declares(definition):
        return "the boot ROM's floating point (romFloat)"
    if 'voiceBytes' in definition['resources'] and voice_heap.on_heap(m):
        return 'voices in the stock heap (a pool above the static limit)'
    return None


def refusal(m):
    """Why one machine cannot be loadable, by its eligibility or its authored display, as a message; or None."""
    reason = disqualified(m)
    if reason is not None:
        return f'cannot be loadable: {reason}'
    display = m.definition['resources'].get('display')
    unsupported = unsupported_display(display) if display else ()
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
