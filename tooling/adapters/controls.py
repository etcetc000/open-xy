"""Open-XY adapters / controls."""
import json
import math
from pathlib import Path
from ..definitions import (
    SYNTH_POSITIONS, SYNTH_SHIFT_ENTRIES, control_positions, hidden_pages, paged, shift_choices,
    shift_field, shift_parameters, stock_shift_codes, synth_shift
)
from ..formats import require
from .common import Row, SHIFT_SLOT, host_tables
from .render import render


# A synth's Shift row in its voice adapter (SDK 1.13): each entry's default field, its
# highest one and, for an enum, its bucket, so render's words cost no division.
SHIFT_ROW = '''#include "synth_shift.hpp"
// The Shift row (SDK 1.13): each entry's default field, highest field (0 when
// absent) and, for an enum, its bucket (0x7fffffff / choices; 0 for an amount).
static const opxy::u8 kShiftDefaults[8] = {{{defaults}}};
static const opxy::u8 kShiftTops[8] = {{{tops}}};
static const opxy::u32 kShiftBuckets[8] = {{{buckets}}};
// The row's eight words as render receives them, from the track record's words 36 and
// 37. A word without the mark that isn't 0 is a step-lock handle stock's lock pass has
// just written there, which the SDK replaces with the step's row before the note
// starts (synth_controls.cpp sdk_synth_shift_play): the voice keeps playing the last
// row it read until then.
static void shift_words(const opxy::i32* record, opxy::i32* out, opxy::i32* kept) {{
    namespace row = opxy::platform::synth_shift;
    opxy::i32 words[2];
    for (opxy::u32 w = 0; w < 2; ++w) {{
        words[w] = record[row::kFirstWord + w];
        if (words[w] & row::kMark) kept[w] = words[w];
        else if (words[w]) words[w] = kept[w];
    }}
    for (opxy::u32 i = 0; i < row::kEntries; ++i) {{
        opxy::u32 field = row::field(words[i / row::kPerWord], i, kShiftDefaults);
        if (field > kShiftTops[i]) field = kShiftTops[i];
        out[i] = kShiftBuckets[i] ? row::choice(field, kShiftBuckets[i]) : kShiftTops[i] ? row::amount(field) : 0;
    }}
}}
'''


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
    labels = parameter['mapping'].get('labels', []) if parameter['mapping']['kind'] == 'enum' else []
    return len(labels) if len(labels) < 256 else 0


def lfo_row(m):
    """An instrument's row in the LFO table (lfo.hpp), or None for an effect or a player."""
    if m.kind not in ('synth', 'drum', 'sample'):
        return None
    controls = ', '.join(str((i if position is None else position) % 4) for i, position in enumerate(control_positions(m.definition)))
    return Row((f'int {m.prefix}_record_ready() __asm__("{m.prefix}_record_ready");',
                f'extern const char {m.prefix}_engine_id[] __asm__("{m.prefix}_engine_id");'),
               f'{{{m.prefix}_engine_id, {m.prefix}_record_ready, {len(m.definition["parameters"])}, {{{controls}}}}}')


# What a format function's cases call (synth_controls.hpp).
CONTROL_USINGS = ('opxy::platform::control_tenths', 'opxy::platform::control_ratio', 'opxy::platform::control_division',
                  'opxy::platform::control_label')


def synth_control_row(m):
    """Synth ownership, alternate selection and continuous fine controls: a synth's, kit's, effect's
    or own-screen sample engine's row in the controls table (synth_controls.hpp) with its format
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
    steps = [enum_steps(p) for p in m.definition['parameters']]
    steps += [0] * (8 - len(steps))
    declarations.append(f'int {m.prefix}_ready() __asm__("{m.prefix}_ready");')
    # The engine or effect ID is an absolute symbol the linker supplies.
    id_symbol = m.prefix + ('_fx_id' if effect else '_engine_id')
    declarations.append(f'extern const char {id_symbol}[] __asm__("{id_symbol}");')
    body = [f'static bool {m.prefix}_format(opxy::u32 slot, opxy::i32 value, char* text) {{', '    switch (slot) {']
    # An effect's shift-row controls caption as slots 8..11.
    captioned = list(enumerate(m.definition['parameters']))
    captioned += [(SHIFT_SLOT + i, p) for i, p in enumerate(shift_parameters(m.definition) or synth_shift(m.definition))]
    for i, p in captioned:
        mapping = p['mapping']
        if p.get('absent'):
            continue
        # The selected choice's label, on synth and send pages alike.
        if mapping['kind'] == 'enum':
            labels = ', '.join(json.dumps(label) for label in mapping['labels'])
            body.extend([f'    case {i}: {{', f'        static const char* const labels[] = {{{labels}}};',
                         f'        control_label(text, value, labels, {len(mapping["labels"])});',
                         '        return true;', '    }'])
            continue
        # Stock delay's note-length names. Send pages keep stock captions
        # for every other control.
        if p['display'] == 'division':
            body.extend([f'    case {i}:', '        control_division(text, value);', '        return true;'])
            continue
        if effect:
            continue
        # Compact native ratio captions; unusual/signed ranges retain the
        # stock normalized display, with an extra decimal place.
        if p['display'] == 'ratio' and mapping['kind'] == 'anchors' and 0 <= mapping['values'][0] < mapping['values'][-1] <= 1000:
            anchors = ', '.join(str(math.floor(v * 10 + 0.5)) for v in mapping['values'])
            body.extend([f'    case {i}: {{', f'        static const opxy::u32 anchors[] = {{{anchors}}};',
                         f'        control_tenths(text, control_ratio(value, anchors, {len(mapping["values"])}), ":1");',
                         '        return true;', '    }'])
        else:
            body.extend([f'    case {i}:', '        control_tenths(text, value < 0 ? 0 : ((static_cast<opxy::u32>(value) >> 10) * 1000 + (1u << 20)) >> 21, "");',
                         '        return true;'])
    body.extend(['    default: return false;', '    }', '}'])
    # A drum kit's press pages its whole row, on a key that has a second row
    # (synth_controls.cpp second_row).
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
        # A synth's Shift row (SDK 1.13, synth_controls.hpp SynthShift).
        tables = shift_row_tables(m.definition)
        titles = ', '.join(json.dumps('' if p.get('absent') else p['label'].lower()) for p in synth_shift(m.definition))
        declarations.append(f'static const char* const {m.prefix}_shift_titles[] = {{{titles}}};')
        declarations.append(f'static const opxy::platform::SynthShift {m.prefix}_shift_row = '
                            f"{{{tables['count']}, {{{tables['choices']}}}, {{{tables['defaults']}}}, {m.prefix}_shift_titles}};")
        extra = f', 0, {{1, 1, 1, 1}}, nullptr, {{0, 0, 0, 0}}, &{m.prefix}_shift_row'
    elif own_screen and 'stockShift' in m.definition['resources']:
        # Shift gives these encoders to the stock sampler page (drum_controls_stock.cpp).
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
    return host_tables(Path(directory) / 'synth_control_table.cpp', ('synth_controls.hpp', 'lfo.hpp'),
                       [('opxy::platform::SynthControls', 'sdk_synth_controls', 'sdk_synth_control_count', synth_control_row),
                        ('opxy::platform::LfoMachine', 'sdk_lfo_machines', 'sdk_lfo_machine_count', lfo_row)],
                       machines, CONTROL_USINGS)



def companion_row(m):
    """A machine's ID and its number symbols for project companions (docs/projects.md), or None
    for a player. Numbers are link-time symbols."""
    if m.kind == 'player':
        return None
    number, page = (m.prefix + '_fx_id', m.prefix + '_fx_page_id') if m.kind == 'effect' else \
        (m.prefix + '_engine_id', m.prefix + '_page_id')
    return Row(tuple(f'extern const char {name}[] __asm__("{name}");' for name in (number, page)),
               f'{{"{m.id}", {number}, {page}, {"true" if m.kind == "effect" else "false"}}}')


def generate_project_companion_table(directory, machines):
    """For host checks: the companion table these machines' records build, sorted by ID as a
    companion lists them and ending with an empty row (companion_row)."""
    return host_tables(Path(directory) / 'project_companion_table.cpp', ('project_companion.hpp',),
                       [('opxy::platform::CompanionMachine', 'sdk_companion_machines', None, companion_row)],
                       sorted(machines, key=lambda m: m.id))


def track_control(m):
    """A synth's declared track control (resources.trackControl), or {}."""
    return (m.definition['resources'].get('trackControl') if m.kind == 'synth' else None) or {}


def generate_control(directory, m):
    """A synth's track control callbacks behind C entry points, with its state."""
    control, namespace, p = track_control(m), m.definition['id'], m.prefix
    copies = 1 if control.get('unique') else 16  # a copy per track, aux tracks included
    source = render('track_control',
        NATIVE_NAME=m.native_name,
        NAMESPACE=namespace,
        STATEBYTES=control['stateBytes'],
        STATEALIGNMENT=control['stateAlignment'],
        COPIES=copies,
        PREFIX=p) + '\n'
    if 'savedBytes' in control:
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
    (aux_tracks.cpp, kChoices): refuse a collection whose list would not fit."""
    from . import AUX_CHOICES, AUX_ROLES
    for m in machines:
        require(not track_control(m).get('aux') or m.id not in AUX_ROLES.values(),
                f'A machine that takes over aux tracks is not named as a stock role ({m.id})')
    for track in AUX_ROLES:
        holders = [m.id for m in machines if track_control(m) and track in track_control(m).get('aux', ())]
        require(len(holders) <= AUX_CHOICES - 1,
                f'At most {AUX_CHOICES - 1} machines may take over aux track {track} in one build, not {len(holders)}')


def track_control_row(m):
    """A synth's row in the track control table (track_control.hpp), or None for one without."""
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
    return host_tables(Path(directory) / 'track_control_table.cpp', ('track_control.hpp',),
                       [('opxy::platform::ControlMachine', 'sdk_control_machines', 'sdk_control_machine_count',
                         track_control_row)], machines)
