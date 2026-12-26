"""Open-XY adapters / player."""
import json
import math
from pathlib import Path
from ..roles import pitch_service
from ..definitions import (
    PLAYER_LIFECYCLE_OPTIONS, SDK_1_25, SHIFT_BUTTONS, TRACK_INSTRUMENT_SDK, extended_display,
    paged, shift_parameters
)
from ..stock_tables import REGISTRATION as RELOCATED
from .common import Row, TEMPLATES, host_tables
from .controls import enum_steps
from .render import render


def player_instrument(m):
    """Whether a note player reads Controls.instrument: one declaring resources.trackInstrument
    (SDK 1.31), or any player declaring SDK 1.25 to 1.30, which had it without declaring it. Its
    own units compile with OPXY_PLAYER_INSTRUMENT and its build links the track_instrument
    service (native.py); no other unit of its build changes."""
    if getattr(m, 'kind', 'synth') != 'player':
        return False
    sdk = getattr(m, 'sdk', (1, 0))
    if sdk < TRACK_INSTRUMENT_SDK:
        return sdk >= SDK_1_25
    return bool(m.definition['resources'].get('trackInstrument', 0))


def player_lifecycle(m):
    """A note player's lifecycle options (SDK 1.38) that it declares, in PLAYER_LIFECYCLE_OPTIONS order:
    its own units compile with their defines and its build links the player_lifecycle service
    (native.py); a player declaring none, and every other kind, has none."""
    if getattr(m, 'kind', 'synth') != 'player':
        return ()
    resources = m.definition['resources']
    return tuple(k for k in PLAYER_LIFECYCLE_OPTIONS if resources.get(k, 0))


def player_buttons(m):
    """The buttons a note player takes with Shift (resources.shiftButtons, SDK 1.39), as a mask by
    opxy::player's button index (SHIFT_BUTTONS order): its own units compile with
    OPXY_PLAYER_BUTTONS and its build links the player_buttons service (native.py). 0 for a player
    declaring none, and for every other kind."""
    if getattr(m, 'kind', 'synth') != 'player':
        return 0
    return sum(1 << SHIFT_BUTTONS.index(b) for b in m.definition['resources'].get('shiftButtons', ()))


def player_note_source(m):
    """Whether a note player's press reads where its note came from (resources.noteSource, SDK 1.46):
    its own units compile with OPXY_PLAYER_NOTE_SOURCE and its build links the player_source
    service (native.py). False for every other kind."""
    return getattr(m, 'kind', 'synth') == 'player' and bool(m.definition['resources'].get('noteSource', 0))


def player_tone_pitch(m):
    """Whether a note player gives its tones offsets in semitones (resources.tonePitch, SDK 1.46): its
    own units compile with OPXY_PLAYER_TONE_PITCH and its build links the tone_pitch service
    (native.py). False for every other kind."""
    return pitch_service(m) == 'tonePitch'


def player_turns(m):
    """Whether a note player reads Controls.turns (resources.encoderTurns, SDK 1.44): its own units
    compile with OPXY_PLAYER_TURNS (native.py). Players.cpp counts the turns for every player, so
    no service is linked and no other unit of its build changes. False for every other kind."""
    return getattr(m, 'kind', 'synth') == 'player' and bool(m.definition['resources'].get('encoderTurns', 0))


def generate_player_preview(directory, m):
    """A drawing note player's browser preview (SDK 1.26): its display and player.cpp in one
    module, as its device unit compiles them, exporting the drawing transport display.mjs
    reads and a key's press and release and a player step, which run its callbacks."""
    from . import display_extension, display_input_type, player_frame
    namespace, display = m.definition['id'], m.definition['resources']['display']
    row = player_shift_row(m)
    shift_defaults = ('    static const opxy::i32 shift_defaults[8] = {%s};\n'
                      '    for (opxy::u32 i = 0; i < 8; ++i) controls.shift_value[i] = shift_defaults[i];\n'
                      % ', '.join(map(str, row[1]))) if row else ''
    extension = (f'opxy::u32 opxy_display_extension() {{ return {display_extension(m.definition)}; }}\n'
                 if extended_display(display) else '')
    from .display import screen_arguments
    source = render('player_preview',
        **screen_arguments(m, m.definition, 'player', 'static_cast<const Input&>(input)'),
        NATIVE_NAME=m.native_name,
        PLAYER_FRAME=player_frame(display),
        DISPLAY_INPUT_TYPE=display_input_type(m.definition),
        NAMESPACE=namespace,
        SHIFT_DEFAULTS=shift_defaults,
        EXTENSION=extension) + '\n'
    destination = Path(directory) / 'player_preview.cpp'
    destination.write_text(source, encoding='utf-8', newline='\n')
    return destination



def generate_player_object(directory, m):
    """A player's stock object methods around its press and release, and its own page: the SDK's
    dot page (ScreenPlayer.hpp), or the one its display draws (SDK 1.26, ScreenPlayerDrawing.hpp)."""
    from . import display_input_type, expand, player_frame, screen_bytes
    from ..native import player_header_ids, player_page_ids
    values = dict(PREFIX=m.prefix, NAMESPACE=m.definition['id'], NAME=m.native_name,
                  PAGE='nullptr', PAGE_READY='nullptr', PAGE_DECLARATIONS='', PAGE_UNIT='',
                  PAGED='true' if paged(m.definition) else 'false',
                  CLICKS='true' if m.definition.get('press') == 'click' else 'false')
    # One choice marks an absent slot: its encoder turns nothing (Players.cpp).
    # So do the second page's slots a player leaves out.
    steps = [1 if p.get('absent') else enum_steps(p) for p in m.definition['parameters']]
    values['STEPS'] = ', '.join(map(str, steps + [1] * (8 - len(steps))))
    values.update(player_shift_values(m))
    # Its Shift buttons (SDK 1.39), in the record's padding before the shift row: written only
    # where the row follows or the player declares some, so any other player's source stays as it was.
    buttons = player_buttons(m)
    values['BUTTONS'] = ', %d' % buttons if buttons or values['SHIFT'] else ''
    if buttons and not values['SHIFT']:
        values['SHIFT'] = ', nullptr'
    values.update(player_saved_values(m, values))
    values.update(player_loop_values(m, values))
    values.update(player_global_values(m, values))
    values.update(player_turns_values(m, values))
    if m.display in ('player', 'drawing'):
        p = m.prefix
        titles = [json.dumps(parameter['label'].lower()) for parameter in m.definition['parameters']]
        titles += ['""'] * (8 - len(titles))
        fields = dict(PAGED=values['PAGED'], TITLES=', '.join(titles), PAGE_LIMIT=RELOCATED['PAGE_LIMIT'], PREFIX=p,
                      NAMESPACE=m.definition['id'], NAME=m.native_name)
        if m.display == 'drawing':
            # Its own drawn page (SDK 1.26): display.cpp in this unit, after player.cpp; from
            # SDK 1.28 an extended display's frame, input and renderer (ExtendedRetained.hpp).
            from ..native import display_ids
            display = m.definition['resources']['display']
            page = (TEMPLATES / 'player/player_drawing.cpp.in').read_text(encoding='utf-8')
            ids = display_ids(p, display)
            extended, encoders = extended_display(display), bool(display.get('encoderActivity'))
            from .display import glyph_tables, screen_arguments
            fields['GLYPH_DECLARATION'], fields['GLYPH_IDS'] = glyph_tables(m, 'Page')
            fields.update(screen_arguments(m, m.definition, 'player', 'input'))
            fields.update(FRAME=player_frame(display), INPUT=display_input_type(m.definition),
                          RETAINED='ExtendedRetained' if extended else 'RetainedDrawing',
                          BIND='Retained::bind<Page>(object);' if extended else 'Retained::bind(object, ids);',
                          FULL_CANVAS='true' if display.get('fullCanvas') else 'false',
                          SNAPSHOT='input.encoders = opxy::platform::encoder_activity();' if encoders else '(void)input;',
                          INCLUDES=''.join(f'#include "{name}"\n' for name in
                                           ('ExtendedRetained.hpp',) * extended + ('EncoderActivity.hpp',) * encoders),
                          STATE_BYTES=str(display['stateBytes']), STATE_ALIGNMENT=str(display['stateAlignment']),
                          SCREEN_BYTES=str(screen_bytes(m)))
        else:
            page = (TEMPLATES / 'player/player_page.cpp.in').read_text(encoding='utf-8')
            if m.definition.get('schema') == 2:
                from ..parameters import include
                fields['CAPTIONS'] = ('const auto& params = @NS@::params::kTable;\n'
                    '        const auto& controls = OPXY_PLAYER_CONTROLS(object);\n'
                    '        for (opxy::u32 i = 0; i < params.kCount && i < 8; ++i)\n'
                    '            opxy::parameters::caption(params[i], controls.value[i], shown.values[i], 8);'
                    ).replace('@NS@', m.definition['id'])
                page = '#include <' + include(m.definition) + '>\n' + page
            else:
                fields['CAPTIONS'] = ''
            # A paged player's page also drives the two-row header in its artwork (native.page_artwork).
            ids = player_page_ids(p) + (player_header_ids(p + '_header') if paged(m.definition) else [])
        fields.update(IDS='\n'.join(f'    "{name}",' for name in ids), ID_COUNT=str(len(ids)))
        for key, value in fields.items():
            page = page.replace('@' + key + '@', value)
        values.update(PAGE=f'{p}_page_id', PAGE_READY=f'{p}_screen_ready', PAGE_UNIT=page,
                      PAGE_DECLARATIONS='\n'.join([f'extern const char {p}_page_id[] __asm__("{p}_page_id");',
                                                    f'int {p}_screen_register() __asm__("{p}_screen_register");',
                                                    f'int {p}_screen_ready() __asm__("{p}_screen_ready");']))
    source = expand('player_object.cpp.in', values, Path(directory) / f'player_object_{m.prefix}.cpp')
    return source


def player_shift_row(m):
    """A player's shift row (SDK 1.16): each entry's choice count and its default word, eight
    of each (0 past the row), or None without one."""
    shift = shift_parameters(m.definition)
    if not shift:
        return None
    choices, defaults = [], []
    for parameter in shift:
        count = len(parameter['mapping']['labels'])
        # The stored default (catalog_defaults' Q15) and its choice, as the SDK steps an enum.
        bucket = min((math.floor(parameter['default'] * 32767 + 0.5) * count) >> 15, count - 1)
        width = 0x7fffffff // count
        choices.append(count)
        defaults.append(bucket * width + width // 2)
    return choices + [0] * (8 - len(shift)), defaults + [0] * (8 - len(shift))


def player_shift_values(m):
    """A player's shift row (SDK 1.16) as its Player's table, or nothing, which leaves the
    generated source of a player without one as it was."""
    row = player_shift_row(m)
    if not row:
        return dict(SHIFT_TABLE='', SHIFT='')
    shift = shift_parameters(m.definition)
    choices, defaults = row
    table = (f'static const opxy::platform::PlayerShift player_shift = {{{len(shift)}, '
             f'{{{", ".join(map(str, choices))}}}, {{{", ".join(map(str, defaults))}}}}};\n')
    return dict(SHIFT_TABLE=table, SHIFT=', &player_shift')


def player_project_state(m):
    """Whether a note player keeps its own bytes with the project (resources.projectState, SDK 1.41):
    its Player then names its save and load (PlayerProject.cpp) and its build links the
    player_project service (native.py). False for every other player and kind."""
    return getattr(m, 'kind', 'synth') == 'player' and bool(m.definition['resources'].get('projectState', 0))


def player_project_bytes(m):
    """The most a note player's save may write (resources.projectStateBytes, SDK 1.44): its declared
    room, else the default (definitions.PROJECT_STATE_DEFAULT, opxy::player::project_state_bytes);
    0 for a player without projectState and every other kind."""
    from ..definitions import PROJECT_STATE_DEFAULT
    if not player_project_state(m):
        return 0
    return m.definition['resources'].get('projectStateBytes', PROJECT_STATE_DEFAULT)


def player_state_extra(m):
    """The extra bytes the SDK keeps for a note player on each track beside State
    (resources.stateExtraBytes, SDK 1.44), 0 for none."""
    if getattr(m, 'kind', 'synth') != 'player':
        return 0
    return m.definition['resources'].get('stateExtraBytes', 0)


def player_pattern_loop(m):
    """Whether a note player is told of each new pass through its pattern (resources.patternLoop,
    SDK 1.44): its Player then names its loop call (PlayerLoops.cpp) and its build links the
    player_loops service (native.py). False for every other player and kind."""
    return getattr(m, 'kind', 'synth') == 'player' and bool(m.definition['resources'].get('patternLoop', 0))


def player_run_after_reset(m):
    """Whether a note player keeps stepping after stock's reset or all-notes-off while it stays
    on its track (resources.runAfterReset, SDK 1.44). False for every other player and kind."""
    return getattr(m, 'kind', 'synth') == 'player' and bool(m.definition['resources'].get('runAfterReset', 0))


def player_global_state(m):
    """Whether a note player keeps device-wide bytes in user storage (resources.globalState, SDK
    1.44): its Player then names its save_global and load_global (PlayerGlobal.cpp) and its build
    links the player_global service (native.py). False for every other player and kind."""
    return getattr(m, 'kind', 'synth') == 'player' and bool(m.definition['resources'].get('globalState', 0))


def player_global_values(m, values):
    """A player's device-wide state calls (SDK 1.44) as its Player's last member, or nothing, which
    leaves the generated source of a player without them as it was. The members before it are
    written out where they were left to their defaults."""
    if not player_global_state(m):
        return dict(GLOBAL_TABLE='', GLOBAL='')
    namespace = m.definition['id']
    table = (render('player_global',
        NAMESPACE=namespace,
        ID=m.id) + '\n')
    return dict(GLOBAL_TABLE=table, GLOBAL=', &player_global', LOOP=values['LOOP'] or ', nullptr',
                SAVED=values['SAVED'] or ', nullptr', BUTTONS=values['BUTTONS'] or ', 0',
                SHIFT=values['SHIFT'] or ', nullptr')


def player_turns_values(m, values):
    """A player's encoder turns (SDK 1.44): its Player's last member calls its optional
    turns_only(const State&, const Controls&) or turns_only(const State&) (the first where it has
    both), the encoders whose turns the turn entry only counts (0 without one), with the Controls
    its next tick will read, or nothing, which leaves the generated source of a player without encoderTurns as it
    was. The members before it are written out where they were left to their defaults."""
    if not player_turns(m):
        return dict(TURNS_TABLE='', TURNS='')
    # Found through State's namespace (as running() is), so a player without one compiles.
    table = ('template<class S, class C> auto turns_only_of(const S& s, const C& c, int)\n'
             '    -> decltype(opxy::u32(turns_only(s, c))) { return turns_only(s, c); }\n'
             'template<class S, class C> auto turns_only_of(const S& s, const C&, long)\n'
             '    -> decltype(opxy::u32(turns_only(s))) { return turns_only(s); }\n'
             'template<class S, class C> opxy::u32 turns_only_of(const S&, const C&, ...) { return 0; }\n'
             '// The controls as its next tick will read them: a Shift-row turn the tick has not yet\n'
             '// applied to State is in them already.\n'
             'static opxy::u32 turns_only_player(void* object) {\n'
             '    const auto controls = OPXY_PLAYER_CONTROLS(object);\n'
             '    return turns_only_of(static_cast<const State&>(state(object)), controls, 0);\n}\n')
    return dict(TURNS_TABLE=table, TURNS=', &turns_only_player', GLOBAL=values['GLOBAL'] or ', nullptr',
                LOOP=values['LOOP'] or ', nullptr', SAVED=values['SAVED'] or ', nullptr',
                BUTTONS=values['BUTTONS'] or ', 0', SHIFT=values['SHIFT'] or ', nullptr')


def player_loop_values(m, values):
    """A player's loop call (SDK 1.44) as its Player's last member, or nothing, which leaves the
    generated source of a player without it as it was. The members before it are written out
    where they were left to their defaults."""
    if not player_pattern_loop(m):
        return dict(LOOP='')
    return dict(LOOP=', &loop_player', SAVED=values['SAVED'] or ', nullptr', BUTTONS=values['BUTTONS'] or ', 0',
                SHIFT=values['SHIFT'] or ', nullptr')


def player_saved_values(m, values):
    """A player's project state calls (SDK 1.41) as its Player's last member, or nothing, which
    leaves the generated source of a player without them as it was. The members before it are
    written out where they were left to their defaults."""
    if not player_project_state(m):
        return dict(SAVED_TABLE='', SAVED='')
    namespace = m.definition['id']
    table = (render('player_saved',
        NAMESPACE=namespace,
        ID=m.id) + '\n')
    from ..definitions import PROJECT_STATE_DEFAULT
    big, extra = player_project_bytes(m) > PROJECT_STATE_DEFAULT, player_state_extra(m)
    if big or extra:
        # SDK 1.44: a room above the default or extra state: the service's buffers and the banks
        # (Players.hpp PlayerSavedMore), from the adapter's own (player_object.cpp.in).
        table = table.replace('static const opxy::platform::PlayerSaved player_saved = {',
                              'static const opxy::platform::PlayerSavedMore player_saved = {{', 1)
        # A player loaded from its file has no buffers of its own: its slot's are the loader's (LoadRooms.hpp).
        own = big and not getattr(m, 'loadable', False)
        table = table.replace('&saved_load};\n', '&saved_load}, %s, %s};\n' % (
            'project_room' if own else 'nullptr', '&state_extra_bank' if extra else 'nullptr'), 1)
        return dict(SAVED_TABLE=table, SAVED=', &player_saved.saved', BUTTONS=values['BUTTONS'] or ', 0',
                    SHIFT=values['SHIFT'] or ', nullptr')
    return dict(SAVED_TABLE=table, SAVED=', &player_saved', BUTTONS=values['BUTTONS'] or ', 0',
                SHIFT=values['SHIFT'] or ', nullptr')


def player_row(m):
    """A note player's row in the player table (Players.hpp), which the stock player hooks look up;
    None for another kind."""
    if m.kind != 'player':
        return None
    return Row((f'const opxy::platform::Player* {m.prefix}_player() __asm__("{m.prefix}_player");',),
               f'{{{m.prefix}_player}}')


def generate_player_table(directory, machines):
    """For host checks: the player table these machines' records build (player_row)."""
    return host_tables(Path(directory) / 'player_table.cpp', ('Players.hpp',),
                       [('opxy::platform::PlayerEntry', 'sdk_players', 'sdk_player_count', player_row)], machines)


# Stock lists Arpeggio, Hold and Maestro (types 2..4) with catalog IDs 6..8.
PLAYER_CATALOG_OFFSET = 4
