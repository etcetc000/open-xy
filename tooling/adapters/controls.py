"""Open-XY adapters / controls."""
import json
import math
from pathlib import Path
from ..definitions import (
    SYNTH_POSITIONS, SYNTH_SHIFT_ENTRIES, control_positions, hidden_pages, paged, shift_choices,
    shift_field, shift_parameters, stock_shift_codes, synth_shift
)
from ..formats import require
from .. import roles
from .common import Row, SHIFT_SLOT, host_tables, loaded
from .render import render, template


# A synth's Shift row in its voice adapter (SDK 1.13): each entry's default field, its
# highest one and, for an enum, its bucket, so render's words cost no division.
SHIFT_ROW = template('shift_row') + '\n'


def shift_row_tables(definition):
    """A synth's Shift row as the runtime's SynthShift and the voice adapter's tables hold it."""
    shift = synth_shift(definition)
    pad = lambda values, fill: values + [fill] * (SYNTH_SHIFT_ENTRIES - len(values))
    choices = pad([shift_choices(p) for p in shift], 1)
    defaults = pad([shift_field(p, p['default']) for p in shift], 0)
    tops = [n - 1 if n >= 2 else 0 if n == 1 else 100 for n in choices]
    buckets = [0x7fffffff // n if n >= 2 else 0 for n in choices]
    return dict(count=len(shift), choices=', '.join(map(str, choices)), defaults=', '.join(map(str, defaults)),
                tops=', '.join(map(str, tops)), buckets=', '.join(f'{b}u' for b in buckets))


def control_cycles(definition):
    """next[slot] for a synth's alternate controls: each position's parameter, then its alternates in
    parameter order, then back. None when the definition lists no alternates."""
    positions = control_positions(definition)
    if len(positions) <= 4:
        return None
    following = list(range(8))
    for position in range(4):
        # An absent own slot still starts its position's cycle, so the press reaches the alternates.
        cycle = [slot for slot, owner in enumerate(positions) if owner == position or (slot == position and owner is None)]
        for i, slot in enumerate(cycle):
            following[slot] = cycle[(i + 1) % len(cycle)]
    return following


def enum_steps(parameter):
    """An enum's choice count, for stock's stepped encoder edits; 0 for any other control and for an
    enum too large for stock's step table (fewer than 256 steps)."""
    if 'steps' in parameter:
        return parameter['steps']
    labels = parameter['mapping'].get('labels', []) if parameter['mapping']['kind'] == 'enum' else []
    return len(labels) if len(labels) < 256 else 0


def lfo_row(m):
    """An instrument's row in the LFO table (Lfo.hpp), or None for an effect or a player."""
    if m.kind not in ('synth', 'drum', 'sample'):
        return None
    controls = ', '.join(str((i if position is None else position) % 4) for i, position in enumerate(control_positions(m.definition)))
    return Row((f'int {m.prefix}_record_ready() __asm__("{m.prefix}_record_ready");',
                f'extern const char {m.prefix}_engine_id[] __asm__("{m.prefix}_engine_id");'),
               f'{{{m.prefix}_engine_id, {m.prefix}_record_ready, {sum(not p.get("toggle") for p in m.definition["parameters"])}, {{{controls}}}}}')


CONTROL_USINGS = ()


def captions(m):
    """One formatter per descriptor table, without generated switch statements."""
    name = m.prefix
    if m.definition.get('schema') == 2:
        from ..parameters import include
        table = m.definition['id'] + '::params::kTable'
        return [f'#include <{include(m.definition)}>',
                f'static constexpr auto {name}_format = opxy::platform::formatParameters<{table}>;']
    words = list(m.definition['parameters'])
    shift = shift_parameters(m.definition) or synth_shift(m.definition)
    if shift:
        words.extend([None] * (SHIFT_SLOT - len(words)) + shift)
    lines, rows = [], []
    for i, p in enumerate(words):
        tag, count, data = 'Stock', 0, 'nullptr'
        if p and not p.get('absent'):
            mapping = p['mapping']
            if mapping['kind'] == 'enum':
                tag, count, data = 'Choice', len(mapping['labels']), f'{name}_labels{i}'
                values = ', '.join(map(json.dumps, mapping['labels']))
                lines.append(f'static const char* const {data}[] = {{{values}}};')
            elif p['display'] == 'division':
                tag = 'Division'
            elif m.kind != 'effect':
                tag = 'Amount'
                if (p['display'] == 'ratio' and mapping['kind'] == 'anchors'
                        and 0 <= mapping['values'][0] < mapping['values'][-1] <= 1000):
                    tag, count, data = 'Ratio', len(mapping['values']), f'{name}_ratio{i}'
                    values = ', '.join(str(math.floor(v * 10 + 0.5)) for v in mapping['values'])
                    lines.append(f'static const opxy::u32 {data}[] = {{{values}}};')
        rows.append(f'    {{opxy::platform::LegacyStyle::{tag}, {count}, {data}}},')
    return [*lines, f'static const opxy::platform::LegacyCaption {name}_captions[] = {{', *rows, '};',
            f'static constexpr auto {name}_format = opxy::platform::formatControls<{name}_captions>;']


def synth_control_row(m):
    """Synth ownership, alternate selection and continuous fine controls: a synth's, kit's, effect's
    or own-screen sample engine's row in the controls table (SynthControls.hpp) with its format
    function, or None."""
    declarations = []
    # A sample engine with its own screen pages its eight controls as a paged synth does.
    own_screen = m.kind == 'sample' and m.display != 'stock'
    if m.kind not in ('synth', 'drum', 'effect') and not own_screen:
        return None
    effect = m.kind == 'effect'
    count = len(m.definition['parameters'])
    if own_screen:
        following = [(i + 4) % 8 if count > 4 and (i + 4) % 8 < count else i for i in range(8)]
    else:
        following = control_cycles(m.definition) or list(range(8))
    continuous = sum(1 << i for i, p in enumerate(m.definition['parameters']) if p['mapping']['kind'] != 'enum' and not p.get('absent'))
    absent = sum(1 << i for i, p in enumerate(m.definition['parameters']) if p.get('absent'))
    steps = [0 if p.get("pressStep") else enum_steps(p) for p in m.definition['parameters']]
    steps += [0] * (8 - len(steps))
    declarations.append(f'int {m.prefix}_ready() __asm__("{m.prefix}_ready");')
    # The engine or effect ID is an absolute symbol the linker supplies.
    id_symbol = m.prefix + ('_fx_id' if effect else '_engine_id')
    declarations.append(f'extern const char {id_symbol}[] __asm__("{id_symbol}");')
    body = captions(m)
    # A drum kit's press pages its whole row, on a key that has a second row
    # (SynthControls.cpp second_row).
    page = m.kind == 'drum' or own_screen and count > 4 or paged(m.definition)
    # An effect's shift row: its choice counts and titles; other rows leave them zero.
    extra = ''
    shift = shift_parameters(m.definition)
    if shift:
        titles = ', '.join(json.dumps(p['label'].lower()) for p in shift)
        declarations.append(f'static const char* const {m.prefix}_shift_titles[] = {{{titles}}};')
        choices = [len(p['mapping']['labels']) for p in shift] + [1] * (SYNTH_POSITIONS - len(shift))
        extra = f", {len(shift)}, {{{', '.join(map(str, choices))}}}, {m.prefix}_shift_titles"
    elif synth_shift(m.definition):
        # A synth's Shift row (SDK 1.13, SynthControls.hpp SynthShift).
        tables = shift_row_tables(m.definition)
        titles = ', '.join(json.dumps('' if p.get('absent') else p['label'].lower()) for p in synth_shift(m.definition))
        declarations.append(f'static const char* const {m.prefix}_shift_titles[] = {{{titles}}};')
        declarations.append(f'static const opxy::platform::SynthShift {m.prefix}_shift_row = '
                            f"{{{tables['count']}, {{{tables['choices']}}}, {{{tables['defaults']}}}, {m.prefix}_shift_titles}};")
        extra = f', 0, {{1, 1, 1, 1}}, nullptr, {{0, 0, 0, 0}}, &{m.prefix}_shift_row'
    elif own_screen and 'stockShift' in m.definition['resources']:
        # Shift gives these encoders to the stock sampler page (DrumControlsStock.cpp).
        codes = ', '.join(map(str, stock_shift_codes(m.definition)))
        extra = f', 0, {{1, 1, 1, 1}}, nullptr, {{{codes}}}'
    return Row(tuple(declarations),
               f"{{{id_symbol}, {m.prefix}_ready, {{{', '.join(map(str, following))}}}, {continuous}, "
               f"{{{', '.join(map(str, steps))}}}, {m.prefix}_format, "
               f"{'true' if effect else 'false'}, {'true' if page else 'false'}, {hidden_pages(m.definition)}, {absent}{extra}}}",
               '\n'.join(body))


def generate_synth_controls(directory, machines):
    """For host checks: the controls and LFO tables these machines' records build (synth_control_row,
    lfo_row)."""
    return host_tables(Path(directory) / 'synth_control_table.cpp', ('SynthControls.hpp', 'Lfo.hpp'),
                       [('opxy::platform::SynthControls', 'sdk_synth_controls', 'sdk_synth_control_count', synth_control_row),
                        ('opxy::platform::LfoMachine', 'sdk_lfo_machines', 'sdk_lfo_machine_count', lfo_row)],
                       machines, CONTROL_USINGS)



def companion_row(m):
    """A machine's ID and its number symbols for project companions (docs/projects.md). Numbers are
    link-time symbols. A player's row is its ID and type, with no page: open-xy.player-types lists it
    (PlayerMachines.cpp), and the machine tables keep it out of the engines' and effects' (MachineTables.cpp)."""
    if m.kind == 'player':
        number = m.prefix + '_player_id'
        return Row((f'extern const char {number}[] __asm__("{number}");',), f'{{"{m.id}", {number}, nullptr, false}}')
    number, page = (m.prefix + '_fx_id', m.prefix + '_fx_page_id') if m.kind == 'effect' else \
        (m.prefix + '_engine_id', m.prefix + '_page_id')
    return Row(tuple(f'extern const char {name}[] __asm__("{name}");' for name in (number, page)),
               f'{{"{m.id}", {number}, {page}, {"true" if m.kind == "effect" else "false"}}}')


def generate_project_companion_table(directory, machines):
    """For host checks: the companion table these machines' records build, sorted by ID as a
    companion lists them and ending with an empty row (companion_row)."""
    return host_tables(Path(directory) / 'project_companion_table.cpp', ('ProjectCompanion.hpp',),
                       [('opxy::platform::CompanionMachine', 'sdk_companion_machines', None, companion_row)],
                       sorted((m for m in machines if m.kind != 'player'), key=lambda m: m.id))


def track_control(m):
    """A synth's declared track control (resources.trackControl), or {}."""
    return (m.definition['resources'].get('trackControl') if m.kind == 'synth' else None) or {}


def generate_control(directory, m):
    """A synth's track control callbacks behind C entry points. A built-in synth's unit holds its state; a loaded
    one's (its GUI part's control entries, tooling/loadable/xymod.py CONTROL_ENTRIES) is passed in by the base, which picks
    the copy and bounds what a save keeps (LoadRows.hpp LoadedControl)."""
    control, namespace, p = track_control(m), m.definition['id'], m.prefix
    copies = 1 if control.get('unique') else 16  # a copy per track, aux tracks included
    v2 = m.sdk[0] == 2
    prepare = discard = ''
    if v2:
        # Use named fields so a change to the C++ struct order cannot grant another operation.
        require(roles.grants(m, 'trackControl'), 'Only an Aux controller can declare trackControl in SDK 2.x')
        grants = control.get('writes', ())
        prepare = '    opxy::track_control::Overlay::Permissions permissions{};\n'
        prepare += ''.join(f'    permissions.{op} = true;\n' for op in roles.CONTROL_WRITES if op in grants)
        prepare += '    opxy::track_control::Overlay writes{*overlay, permissions};\n'
        discard = ''.join(f'    overlay->{field} = 0;\n'
                          for field, op in roles.OVERLAY_PERMISSIONS.items() if op not in grants)
    arguments = 'opxy::track_control::Input{*input}, writes' if v2 else '*input, *overlay'
    if loaded(m):
        source = render('loaded_control',
            PREPARE=prepare,
            FILTER=discard,
            ARGUMENTS=arguments,
            NAMESPACE=namespace,
            STATE_BYTES=control['stateBytes'],
            STATE_ALIGNMENT=control['stateAlignment'],
            PREFIX=p) + '\n'
        if 'savedBytes' in control:
            source += render('loaded_control_save', PREFIX=p, NAMESPACE=namespace) + '\n'
    else:
        source = render('track_control',
            PREPARE=prepare,
            FILTER=discard,
            ARGUMENTS=arguments,
            NATIVE_NAME=m.native_name,
            NAMESPACE=namespace,
            STATEBYTES=control['stateBytes'],
            STATEALIGNMENT=control['stateAlignment'],
            COPIES=copies,
            PREFIX=p) + '\n'
    if 'savedBytes' in control and not loaded(m):
        source += render('control_save',
            PREFIX=p,
            NAMESPACE=namespace,
            SAVEDBYTES=control['savedBytes']) + '\n'
    destination = Path(directory) / 'control_binding.cpp'
    destination.write_text(source, encoding='utf-8', newline='\n')
    return destination


def control_callbacks(m):
    """The C entry points a synth with track control exports."""
    control = track_control(m)
    if not control:
        return []
    suffixes = ('_control_reset', '_control') + (('_control_save', '_control_load') if 'savedBytes' in control else ())
    return [m.prefix + suffix for suffix in suffixes]


def check_track_controls(machines):
    """Shift + M1 on an aux track lists its stock role and every machine that may take it over
    (AuxTracks.cpp, kChoices): refuse a collection whose list would not fit."""
    from . import AUX_CHOICES, AUX_ROLES
    for m in machines:
        require(not track_control(m).get('aux') or m.id not in AUX_ROLES.values(),
                f'A machine that takes over aux tracks is not named as a stock role ({m.id})')
    for track in AUX_ROLES:
        holders = [m.id for m in machines if track_control(m) and track in track_control(m).get('aux', ())]
        require(len(holders) <= AUX_CHOICES - 1,
                f'At most {AUX_CHOICES - 1} machines may take over aux track {track} in one build, not {len(holders)}')


def track_control_row(m):
    """A synth's row in the track control table (TrackControl.hpp), or None for one without."""
    from . import catalog_defaults
    if not track_control(m):
        return None
    p, saved = m.prefix, track_control(m).get('savedBytes', 0)
    declarations = [f'int {p}_ready() __asm__("{p}_ready");',
                    f'extern const char {p}_engine_id[] __asm__("{p}_engine_id");',
                    f'void {p}_control_reset(opxy::u32) __asm__("{p}_control_reset");',
                    f'void {p}_control(opxy::u32, const opxy::control::Input*, opxy::control::Overlay*) '
                    f'__asm__("{p}_control");']
    if saved:
        declarations += [f'opxy::u32 {p}_control_save(opxy::u8*) __asm__("{p}_control_save");',
                         f'void {p}_control_load(const opxy::u8*, opxy::u32) __asm__("{p}_control_load");']
    callbacks = f'{p}_control_save, {p}_control_load' if saved else 'nullptr, nullptr'
    unique = 'true' if track_control(m).get('unique') else 'false'
    shared_lfo = 'true' if track_control(m).get('sharedLfo') else 'false'
    input_notes = 'true' if track_control(m).get('inputNotes') else 'false'
    # The aux tracks it may take over, by index; there it shows its own page
    # and starts from its defaults, as stock applies them on tracks 1-8.
    aux = sum(1 << (t - 1) for t in track_control(m).get('aux', ()))
    require(not aux or m.display != 'stock', 'A machine that takes over aux tracks needs its own display')
    page = f'{p}_page_id' if m.display != 'stock' else 'nullptr'
    if m.display != 'stock':
        declarations.append(f'extern const char {p}_page_id[] __asm__("{p}_page_id");')
    defaults = ', '.join(str(d << 16) for d in catalog_defaults(m.definition))
    # Its presets become files in content/aux_presets (aux_preset_files), named by them.
    require(not aux or all(len(name) <= 15 for name in m.definition['presets']),
            'A machine that takes over aux tracks names its presets in at most 15 characters')
    return Row(tuple(declarations),
               f'{{{p}_engine_id, {p}_ready, {p}_control_reset, {p}_control, "{m.id}", {saved}, {callbacks}, '
               f'{unique}, {aux:#x}u, {page}, {{{defaults}}}, {shared_lfo}, {input_notes}}}')


def generate_track_controls(directory, machines):
    """For host checks: the track control table these machines' records build (track_control_row),
    for a collection check_track_controls admits."""
    check_track_controls(machines)
    return host_tables(Path(directory) / 'track_control_table.cpp', ('TrackControl.hpp',),
                       [('opxy::platform::ControlMachine', 'sdk_control_machines', 'sdk_control_machine_count',
                         track_control_row)], machines)


def generate_stock_controls(folder, machines):
    """Build the optional GUI table separately from fixed-size loader and machine records."""
    path = Path(folder) / 'stock_synth_controls.cpp'
    lines = ['#include "StockVoice.hpp"', 'namespace opxy::platform {']
    lookup = ['const SynthExtras& synthExtras(const SynthControls& row) {']
    for m in machines:
        if not m.definition['resources'].get('stockVoice'):
            continue
        prefix = m.prefix
        params = m.definition['parameters']
        steps = [p.get('pressStep', 0) for p in params]
        counts = [len(p['mapping']['labels']) if step else 0 for p, step in zip(params, steps)]
        toggles = sum(1 << i for i, p in enumerate(params) if p.get('toggle'))
        lines.append(f'extern const char {prefix}_engine_id[] __asm__("{prefix}_engine_id");')
        page = 'nullptr, nullptr'
        if 'envelopeDisplay' in m.definition['resources']:
            lines += [f'extern "C" int {prefix}_env_screen_register() __asm__("{prefix}_env_screen_register");',
                      f'extern "C" u32 {prefix}_env_page() __asm__("{prefix}_env_page");']
            page = f'{prefix}_env_screen_register, {prefix}_env_page'
        lines.append(f'static const SynthExtras {prefix}_extras = '
                     f"{{{toggles}, {{{', '.join(map(str, steps))}}}, {{{', '.join(map(str, counts))}}}, true, {page}}};")
        lookup.append(f'    if (!row.effect && row.id == {prefix}_engine_id) return {prefix}_extras;')
    path.write_text('\n'.join([*lines, *lookup, '    static const SynthExtras none = {};',
                               '    return none;', '}', '}', '']), encoding='utf-8')
    return path
