"""Open-XY loadable / eligible: which mods can be loaded, and which of their objects go into the file."""
from ..contract import ID
from ..formats import require
from .descriptors import DISPLAY_FLAGS
from .xymod import GIVEN_NUMBER, GIVEN_PAGE, KINDS, SLOTS


def loaded(m):
    """Its place in --loadable (from 1) for a machine linked apart, else False; None, or a
    machine record without the field, is never loadable."""
    return getattr(m, 'loadable', False)


def whole(m):
    """Whether a synth uses something its adapter or its page does itself, which a file in parts has no place for: a
    track stage, its own audio on screen, or an authored display the runtime's renderer does not draw. Its file
    then holds the whole machine, as any other kind's does."""
    from .. import audio_telemetry, track_stage
    # A split voice's start entry carries the owner and optional strike only.
    # Keep the key-aware adapter with its machine, including on older bases.
    return m.kind == 'synth' and ('synthNoteKey' in getattr(m, 'experimental', ()) or
                                  track_stage.track_stage(m) is not None or bool(audio_telemetry.users([m])) or
                                  bool(unsupported_display(m.definition['resources'].get('display') or {})))


def in_parts(m):
    """Whether a machine is a loadable synth whose file has an audio and a GUI part of their own. Any other
    file holds the machine's objects as a build links them in, as one part (link_body)."""
    return bool(loaded(m)) and m.kind == 'synth' and not whole(m)


def is_body(m, step):
    """A loadable synth's objects that make its audio part instead of the base."""
    return in_parts(m) and (step == 'voice' or step.startswith(('source:', 'native:', 'module:')))


def is_gui_part(m, step):
    """A loadable synth's object that makes its GUI part: its display unit."""
    return in_parts(m) and step in ('display', 'control')


def draws_part(m):
    """Whether a loadable machine's page is its own GUI part: a display the runtime's renderer
    draws. A synth with another authored display is packaged whole."""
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
    'globalState': 'state kept for the whole device',
}

# What an extension may declare that the loader does not serve yet.
EXTENSION_REFUSED = {
    'prototype': 'a local platform extension',
}


def disqualified_extension(e):
    """Why an extension cannot be loadable, or None. Its events and note edits are the base's extension runtime's;
    a firmware capability is part of the base itself, but for those the loader can switch on (extensions.SITES, ROOMS)."""
    from ..extensions import ROOMS, SITES
    built_in = [c for c in e.capabilities if c not in SITES and c not in ROOMS]
    if built_in:
        return f'the {built_in[0]} capability (capabilities), which is part of the base'
    refused = [f'{text} ({field})' for field, text in EXTENSION_REFUSED.items() if getattr(e, field)]
    refused += ['checkpoint (actions)'] if 'checkpoint' in e.actions else []
    refused += ['a sample editor beside a master processor'] if e.sample_studio and e.master_processor is not None else []
    if refused:
        return refused[0]
    return None if ID.fullmatch(e.id) else 'an ID over 19 characters'


# The most a loaded player's save may write, and its extra state: what every loader base serves, the most a player
# may declare (definitions.PROJECT_STATE_MOST, STATE_EXTRA_MOST; LoadManifest.hpp kPlayerRoomMost, kPlayerExtraMost;
# builder/core.mjs PLAYER_ROOM_MOST, PLAYER_EXTRA_MOST).
PLAYER_ROOM_MOST = 4096
PLAYER_EXTRA_MOST = 4096


def player_room(m):
    """What a loaded player's manifest states of its room with the project service (LoadRooms.hpp): the most its save
    may write and its extra state, or None for a player with the default room and none, and every other kind."""
    from ..adapters import player_project_bytes, player_state_extra
    from ..definitions import PROJECT_STATE_DEFAULT
    room, extra = player_project_bytes(m), player_state_extra(m)
    if m.kind != 'player' or not room or (room == PROJECT_STATE_DEFAULT and not extra):
        return None
    return {'project_bytes': room, 'extra_bytes': extra}


def unseen_services(m):
    """Services that the base supplies through callbacks, with no imported symbol to inspect."""
    if m.kind == 'extension':
        from ..extensions import ROOMS
        uses = [name for name in ROOMS if name in m.capabilities]
        # A callback can copy Context or Control by value without naming a new field.
        # All newly compiled extension code receives the expanded callback contract.
        if m.linked:
            uses.append('extensionControls')
            if m.master_processor is not None:
                uses.append('masterControls')
        if m.linked and 'with_name_editor_command' in (m.prototype or m.root / 'extension.cpp').read_text(encoding='utf-8'):
            uses.append('name_editor')
        return uses
    from ..adapters import player_buttons, player_pattern_loop
    return [name for name, used in (('patternLoop', player_pattern_loop(m)), ('shiftButtons', player_buttons(m))) if used]


def room_block_bytes(room):
    """The heap block a loaded player's slot takes for a room of `room` bytes on the GUI processor (LoadRooms.hpp
    roomBlock): for a big room, the project service's buffers (opxy::player::project_room_bytes), one more the size of
    the room, and nine banks of what a waiting player's State cannot hold of the saved bytes; 0 for another room."""
    from ..definitions import KEPT_RECORD_BYTES, PROJECT_STATE_DEFAULT
    from ..hardware import PLAYER_STATE_BYTES
    align = lambda n: (n + 3) & ~3
    held = PLAYER_STATE_BYTES - 4  # what a waiting player's State holds, beside its count
    tail = room - held if room > held else 0
    if room <= PROJECT_STATE_DEFAULT:
        return 0
    return (8 + 2) * align(room) + 8 * (KEPT_RECORD_BYTES + align(room)) + align(room) + 9 * align(tail)


def disqualified(m):
    """Why a machine cannot be loadable, or None. Shared state is a request block, and a large voice pool is the
    loader's (voice_heap.on_heap). Nor is a player that needs a service no base links (PLAYER_REFUSED); every base
    serves the most room and extra state a player may declare."""
    if m.kind == 'extension':
        return disqualified_extension(m)
    if 'instrumentScreen' in getattr(m, 'experimental', ()):
        return 'instrumentScreen needs a built-in controller on this loader interface'
    if m.kind not in KINDS:
        return f'the loader does not load {m.kind} machines yet'
    definition = m.definition
    refused = [f'{PLAYER_REFUSED[k]} (resources.{k})' for k in PLAYER_REFUSED if definition['resources'].get(k)]
    if m.kind == 'player' and refused:
        return refused[0]
    return None


def machine_numbers(m, stock_effect_page):
    """The number symbols a machine's part is linked with (link_part): the number and the page the device gives its
    slot, or, for a machine on a stock page, that page's constant."""
    p, own = m.prefix, m.display != 'stock'
    if m.kind == 'extension':
        return {}
    if m.kind == 'player':
        return {f'{p}_player_id': GIVEN_NUMBER, f'{p}_page_id': GIVEN_PAGE}
    if m.kind == 'effect':
        return {f'{p}_fx_id': GIVEN_NUMBER, f'{p}_fx_page_id': GIVEN_PAGE if own else (stock_effect_page,)}
    if m.kind == 'sample':
        return {f'{p}_engine_id': GIVEN_NUMBER, f'{p}_page_id': (m.sample_page,),
                **({f'{p}_screen_page_id': GIVEN_PAGE} if own else {})}
    return {f'{p}_engine_id': GIVEN_NUMBER, f'{p}_page_id': GIVEN_PAGE}


def refusal(m):
    """Why one machine cannot be loadable, as a message; or None."""
    reason = disqualified(m)
    return None if reason is None else f'cannot be loadable: {reason}'


def check_machine(m):
    """Check one loadable machine's eligibility."""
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
