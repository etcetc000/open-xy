"""Open-XY adapters / effect."""
from pathlib import Path
from .. import audio_telemetry
from ..benchmark import append_callback
from ..definitions import ROOT, shift_parameters, validate_definition
from .render import render, template


EFFECT_PREVIEW_BUFFER = '''// Stock's scratch memory, as it is when this effect takes the send: other words, never zero.
opxy::i32 fx_buffer[{words}];
'''
EFFECT_PREVIEW_FILL = '''    for (opxy::u32 i = 0; i < {words}u; ++i) fx_buffer[i] = static_cast<opxy::i32>((i * 2654435761u) | 1u);
'''
EFFECT_PREVIEW_TRANSPORT = '''// The audio clock as the device reads it: ticks advance 96 per quarter note while there is a tempo.
opxy::u32 fx_ticks96, fx_tick_remainder;
'''
EFFECT_PREVIEW_TICKS = template('effect_preview_ticks') + '\n'


def effect_preview_audio(definition):
    """An effect's audio snapshots in its browser preview: its words on track 14 (the first send),
    taken by the host as a synth's track are. Empty for an effect without them."""
    values = dict(AUDIO_STORAGE='', AUDIO_CONTEXT='', AUDIO_ARGUMENT='', AUDIO_EXPORTS='')
    if not audio_telemetry.enabled(definition):
        return values
    count, capacity, reset = audio_telemetry.words(definition), audio_telemetry.capacity(definition), \
        bool(audio_telemetry.display(definition).get('audioReset'))
    values['AUDIO_STORAGE'] = (f'#include <opxy/audio_transport.hpp>\n'
                               f'static opxy::HostTelemetryBank<{audio_telemetry.shape(definition)}> sdk_audio;\n')
    # The bank serves tracks 0..7; the effect's words are its send's, so its context names track 14.
    reset_words = ', sdk_audio.requested, sdk_audio.applied, sdk_audio.targets' if reset else ''
    values['AUDIO_ARGUMENT'] = ', audio_context'
    values['AUDIO_EXPORTS'] = render('effect_audio',
        COUNT=count,
        CAPACITY=capacity) + '\n'
    values['AUDIO_CONTEXT'] = (f'    const opxy::AudioContext audio_context(14, sdk_audio.words[0], {count}{reset_words});\n')
    return values


def generate_effect_preview(directory, m):
    """A send effect's browser preview wrapper: one instance, its block, parameter words, buffer and
    tempo, exported as opxy_effect_* for the workbench, processed as the device adapter does."""
    from . import expand
    definition = validate_definition(m.definition, 'effect')
    resources = definition['resources']
    shift, buffer_bytes = shift_parameters(definition), resources.get('bufferBytes')
    values = effect_bus_values(m)
    bus = resources.get('busShift', 0)
    values.update(NAMESPACE=definition['id'], PARAMETER_COUNT=12 if shift else 8, BUS_SHIFT=bus,
                  BUS_INCLUDE=(f'#include "{(ROOT / "sdk/platform/opxy-1.2.1/audio/SendBus.hpp").as_posix()}"\n' if bus else ''),
                  STATE_LIMIT='opxy::effect_buffered_state_bytes' if buffer_bytes is not None else 'opxy::effect_state_bytes',
                  BUFFER_WORDS=buffer_bytes // 4 if buffer_bytes is not None else 0,
                  HAS_TRANSPORT=int(bool(resources.get('transport'))),
                  DRY_KIND=2 if m.dry_parameter is not None else 1 if m.dry_level is not None else 0,
                  DRY_VALUE=m.dry_parameter if m.dry_parameter is not None else m.dry_level or 0)
    if shift:
        values['STATE_LIMIT'] += ' - 4'
    words = values['BUFFER_WORDS']
    values.update(BUFFER_STORAGE=EFFECT_PREVIEW_BUFFER.format(words=words) if words else '',
                  BUFFER_FILL=EFFECT_PREVIEW_FILL.format(words=words) if words else '',
                  BUFFER=f'opxy::Buffer{{fx_buffer, {words}u}}, ' if words else '')
    if resources.get('transport'):
        values.update(TRANSPORT_STORAGE=EFFECT_PREVIEW_TRANSPORT, TRANSPORT='transport, ', TRANSPORT_BLOCK=EFFECT_PREVIEW_TICKS,
                      TRANSPORT_RESET='    fx_ticks96 = fx_tick_remainder = 0;\n')
    else:
        values.update(TRANSPORT_STORAGE='', TRANSPORT='', TRANSPORT_BLOCK='', TRANSPORT_RESET='')
    values.update(effect_preview_audio(definition))
    return expand('effect_preview.cpp.in', values, Path(directory) / 'effect_preview.cpp', ROOT / 'sdk/host')

# A send slot's stock scratch memory: scratch(slot, bytes) (0x8d50e048), as stock
# delay and reverb use it, only for the two send slots (docs/abi-1.2.1.md).
# The third send gives its effect Aux 5's slot, 12, and lends it FX II's scratch (ThirdSend.cpp).
FX_BUFFER_INIT = '''    // Stock's per-send scratch memory, which stock delay and reverb use the same way;
    // on Aux 5 (the third send), FX II's.
    const opxy::u32 send = slot == 12 ? 15u : slot;
    object->buffer = send == 14 || send == 15
        ? opxy::platform::stock<opxy::i32*(opxy::u32, opxy::u32)>(OPXY_STOCK(8d50e048))(send, {bytes}u) : nullptr;'''

# With l2_data (L2Data.hpp): the region the on-chip loader offered this send for this effect, taken at init (a
# lookup in the loader's state, nothing allocated, copied or zeroed on the audio task), else stock's scratch.
FX_BUFFER_INIT_L2 = template('fx_buffer_init_l2')
FX_BUFFER_DECLS_L2 = '''extern "C" opxy::i32* sdk_l2_data_buffer(opxy::u32, const char*, opxy::u32) __asm__("sdk_l2_data_buffer");
extern "C" const char {prefix}_fx_id[] __asm__("{prefix}_fx_id");
'''


# An effect's shift row (SDK 1.7): its choices, packed into the send track's
# word shift_row::kWord, reach the DSP as enum words 8..11 after the eight.
SHIFT_DECLS = template('shift_decls')
SHIFT_PRELUDE = '''    opxy::i32 words[12];
    shift_words(object->slot, parameters, words);'''


def generate_fx_object(directory, m, benchmark=False, idle=False, l2_data=False):
    from . import expand, stock_labels
    resources = m.definition['resources']
    bytes_ = resources.get('bufferBytes')
    if bytes_ is None:
        values = dict(OBJECT='struct Object { const void* const* vtable; State state; };\n'
                             'static_assert(sizeof(State) <= opxy::effect_state_bytes, "Effect state exceeds the stock FX slot");',
                      INIT='    (void)slot;', BUFFER='', RESET='')
    else:
        values = dict(OBJECT='struct Object { const void* const* vtable; State state; opxy::i32* buffer; };\n'
                             'static_assert(sizeof(State) <= opxy::effect_buffered_state_bytes,\n'
                             '              "Effect state exceeds the stock FX slot beside its buffer address");',
                      INIT=FX_BUFFER_INIT.format(bytes=bytes_),
                      BUFFER=f'opxy::Buffer{{object->buffer, object->buffer ? {bytes_ // 4}u : 0u}}, ',
                      RESET='    object->buffer = nullptr;')
        if l2_data:
            values['OBJECT'] = FX_BUFFER_DECLS_L2.format(prefix=m.prefix) + values['OBJECT']
            values['INIT'] = FX_BUFFER_INIT_L2.format(prefix=m.prefix, bytes=bytes_)
    # A tempo-aware effect reads the audio clock's transport once per block.
    values['TRANSPORT'] = 'opxy::platform::audio_transport(), ' if resources.get('transport') else ''
    values.update(SHIFT_DECLS='', SHIFT_PRELUDE='', PARAMETERS='parameters')
    shift = shift_parameters(m.definition)
    if shift:
        # The slot finds the send track's shift-row word on the audio side.
        values['OBJECT'] = values['OBJECT'].replace(' };\n', ' opxy::u32 slot; };\n', 1).replace(
            'sizeof(State) <=', 'sizeof(State) + 4 <=', 1)
        values['INIT'] = '    object->slot = slot;\n' + values['INIT'].replace('    (void)slot;', '')
        values['RESET'] += '\n    object->slot = 0;'
        choices = ', '.join(str(len(p['mapping']['labels'])) for p in shift)
        values['SHIFT_DECLS'] = SHIFT_DECLS.format(count=len(shift), choices=choices)
        values['SHIFT_PRELUDE'] = SHIFT_PRELUDE
        values['PARAMETERS'] = 'words'
    # The buffer's scratch call, the transport and the shift row use stock addresses.
    if bytes_ is not None or resources.get('transport') or shift:
        values['OBJECT'] = '#include "Stock.hpp"\n' + ('#include "ShiftRow.hpp"\n' if shift else '') + values['OBJECT']
    values.update(effect_bus_values(m, idle))
    values.update(effect_audio_values(m, shift))
    if resources.get('busShift') or idle:
        values['OBJECT'] = '#include "SendBus.hpp"\n' + values['OBJECT']
    if m.dry_parameter is not None or m.dry_level is not None:
        values['OBJECT'] = '#include "SendFade.hpp"\n' + values['OBJECT']
    path = expand('fx_object.cpp.in', dict(values, PREFIX=m.prefix, NAMESPACE=m.definition['id'],
                                           NAME=m.native_name, LABELS=stock_labels(m), DRY_LEVEL=dry_level(m)),
                  Path(directory) / f'fx_object_{m.prefix}.cpp')
    return append_callback(path, m) if benchmark else path


def dry_level(m):
    """The effect's answer to stock's dry-level query: its declared Dry control or fixed
    dryLevel, faded with the send's return on an effect change (SendFade.hpp), or unity
    when it declares neither (no fade needed: the faded answer starts and ends at unity)."""
    if m.dry_parameter is not None:
        return f'opxy::platform::send_fade::dry(self, parameters[{m.dry_parameter}])'
    if m.dry_level is not None:
        return f'opxy::platform::send_fade::dry(self, {m.dry_level:#x})'
    return '0x7fffffff'


def effect_audio_values(m, shift=()):
    """An effect's audio snapshots (docs/display.md#audio-snapshots): a bank of its declared
    words per send, cleared when stock places or resets it in a send, a final AudioContext for
    process, and the bank the transport reads while the send holds this effect. Empty, leaving
    the object's source as it was, for an effect without them."""
    values = dict(AUDIO_STORAGE='', AUDIO_INIT='', AUDIO_BEGIN='', AUDIO_ARGUMENT='', AUDIO_END='', AUDIO_BANK='')
    if not audio_telemetry.enabled(m.definition):
        return values
    p, sends = m.prefix, 'opxy::platform::telemetry::effect_sends'
    values.update(
        AUDIO_STORAGE=('#include "AudioTransportNative.hpp"\n'
                       f'static opxy::platform::telemetry::NativeBank<{audio_telemetry.shape(m.definition)}, {sends}> sdk_audio;\n'),
        AUDIO_INIT='\n    sdk_audio.clear(slot - opxy::platform::telemetry::effect_first_send);',
        AUDIO_BEGIN=('\n' if shift else '') +
        '    const opxy::u32 audio_send = opxy::platform::telemetry::effect_send(self);\n'
        '    opxy::platform::telemetry::wire::Bank* const audio_bank = sdk_audio.resolve(audio_send);\n'
        '    const opxy::AudioContext audio_context =\n'
        '        sdk_audio.context(opxy::platform::telemetry::effect_first_send + audio_send, audio_bank);\n'
        '    sdk_audio.begin(audio_bank);',
        AUDIO_ARGUMENT=', audio_context',
        AUDIO_END='\n    sdk_audio.end(audio_bank);',
        AUDIO_BANK=render('send_bank',
            PREFIX=p) + '\n')
    return values


def effect_bus_values(m, idle=False):
    """An effect's bus shift (resources.busShift, SendBus.hpp): the block raised by
    N bits, saturating, ahead of the shift row, and the result lowered by N, rounded,
    after process. In a build with the idle capability its init also records, per send,
    its vtable and the hold its tail needs (send_hold) for the send hook
    (SendFx.cpp). Empty, leaving the object's source as it was, for an effect without a
    shift in a build without idle."""
    n = m.definition['resources'].get('busShift', 0)
    values = dict(BUS_INIT='', BUS_RAISE='', BUS_LOWER='')
    if idle:
        values['BUS_INIT'] = (f'\n    opxy::platform::send_bus::declare(slot, {m.prefix}_fx_vtable, '
                              f'{send_hold(m.definition):#x}u);')
    if n:
        values.update(BUS_RAISE=f'    opxy::platform::send_bus::raise<{n}>(left, right);\n',
                      BUS_LOWER=f'\n    opxy::platform::send_bus::lower<{n}>(left, right);')
    return values


# The idle capability's send hold (SendFx.cpp), in 64-frame blocks: the effect's
# tail plus 64 blocks of margin for parameter smoothing. The tail is what the
# effect declares (resources.tailFrames), or else the longest a plain line in its
# memory holds: 16-bit mono samples, in bufferBytes or in its state, and for an effect that
# declares nothing never less than a fixed 3.07 s (SEND_HOLD_UNDECLARED): the derivation
# may lengthen an undeclared effect's hold, never shorten it below that. "unbounded"
# (a looper, a freeze, anything that sounds without send input) never idles.
SEND_HOLD_MARGIN = 64
SEND_HOLD_UNDECLARED = 2048 + 64   # 3.07 s at 44.1 kHz
SEND_HOLD_ENDLESS = 0xffffffff
EFFECT_STATE_BYTES = 476   # opxy/effect.hpp effect_state_bytes


def send_hold(definition):
    resources = definition['resources']
    tail = resources.get('tailFrames')
    if tail == 'unbounded':
        return SEND_HOLD_ENDLESS
    if tail is None:
        derived = -(-(resources.get('bufferBytes', EFFECT_STATE_BYTES) // 2) // 64) + SEND_HOLD_MARGIN
        return max(derived, SEND_HOLD_UNDECLARED)
    return -(-tail // 64) + SEND_HOLD_MARGIN


# The third send lists stock's send effects and the collection's, at most THIRD_SEND_LIMIT.
from ..definitions import ROOT as _ROOT
STOCK_CATALOG = _ROOT / 'profiles/opxy-1.2.1/content/op1_factory.json'


def third_send_effects(machines, catalog=None):
    """The third send's effects as (id expression, ready expression, label, eight Q31 defaults):
    the stock catalog's fx_types, then each send effect in the collection, in its order."""
    import json
    from ..formats import require
    from ..stock_tables import THIRD_SEND_LIMIT
    from .registration import catalog_defaults
    stock = json.loads(catalog if catalog is not None else STOCK_CATALOG.read_bytes())['fx_types']
    rows = [(str(t['id']), 'nullptr', t['type'], t['default_params']) for t in stock]
    rows += [(m.prefix + '_fx_id', m.prefix + '_ready', m.native_name, catalog_defaults(m.definition))
             for m in machines if m.kind == 'effect']
    require(len(rows) <= THIRD_SEND_LIMIT, 'The third send lists at most %d effects' % THIRD_SEND_LIMIT)
    result = []
    for number, ready, label, defaults in rows:
        label = label[:15]
        require(label and all(0x20 <= ord(c) < 0x7f for c in label) and len(defaults) == 8 and
                all(isinstance(v, int) and 0 <= v <= 32767 for v in defaults), 'Invalid third send effect')
        result.append((number, ready, label, [v << 16 for v in defaults]))
    return result


def generate_third_send_table(directory, machines):
    """The third send's effect list and the stock table facts it reads (ThirdSend.hpp)."""
    import json
    from ..definitions import EFFECT_BUFFER_LIMIT
    from ..stock_tables import RECORD_BYTES, REGISTRATION as RELOCATED
    from .common import expand
    declarations, effects = [], []
    for number, ready, label, defaults in third_send_effects(machines):
        stock = ready == 'nullptr'
        if not stock:
            declarations += [f'extern const char {number}[] __asm__("{number}");',
                             f'int {ready}() __asm__("{ready}");']
        identity = f'reinterpret_cast<const char*>({number})' if stock else number
        effects.append(f'    {{{identity}, {ready}, {json.dumps(label)}, {{{", ".join(map(str, defaults))}}}}},')
    return expand('extension/third_send_table.cpp.in',
                  dict(DECLARATIONS='\n'.join(declarations), EFFECTS='\n'.join(effects),
                       COUNT=len(effects), EFFECT_RECORDS=RELOCATED['EFFECT_RECORDS'],
                       RECORD_BYTES=RECORD_BYTES, EFFECT_LIMIT=RELOCATED['EFFECT_LIMIT'],
                       BUFFER_LIMIT=EFFECT_BUFFER_LIMIT),
                  Path(directory) / 'third_send_table.cpp')
