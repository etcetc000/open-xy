"""Open-XY adapters / drum."""
import json
from pathlib import Path
from ..definitions import KIT_CONTROLS_SDK
from .common import DEFAULT_PRESET_TEMPLATE, Row, host_tables
from .render import render


def drum_transport(m):
    """Whether a drum kit's adapter passes the tempo to its drum_transport: a kit declaring
    SDK 1.10 or later. Older kits never get the call, whatever their source defines."""
    return m.kind == 'drum' and getattr(m, 'sdk', (1, 0)) >= (1, 10)


# The SDK version from which a drum kit's screen reads the track's note serial and the
# played pad's snapshot; an older kit keeps the selected-pad strike filter (screen_drawing.hpp).
PLAYED_PAD_SDK = (1, 21)


def played_pad(m):
    """Whether a drum kit's screen reads the played-pad snapshot (SDK 1.21): it alone calls
    sdk_drum_trigger, so only a build with such a kit links that unit (native.UNIT_SERVICES)."""
    return getattr(m, 'kind', 'synth') == 'drum' and getattr(m, 'sdk', (1, 0)) >= PLAYED_PAD_SDK


def kit_controls(m):
    """A drum kit's drum-kit controls (SDK 1.23) as drum_kit_controls.hpp's bits: padVolume 1,
    padRandom 2, ampEnvelope 4, trackEnvelope 8; 0 for a kit declaring none, whose generated code is
    as before."""
    if getattr(m, 'kind', 'synth') != 'drum':
        return 0
    resources = m.definition['resources']
    return sum(bit for bit, key in ((1, 'padVolume'), (2, 'padRandom'), (4, 'ampEnvelope'), (8, 'trackEnvelope'))
               if resources.get(key, 0))


def kit_amp_defaults(m):
    """The amp words 8..11 an ampEnvelope kit's key plays when it keeps none: its init preset's amp
    attack, decay, sustain and release (the shared template's, under the kit's presetDefaults), << 16.
    A kit's M2 page (the drum sampler's) names those words start, attack, hold and decay."""
    amp = dict(DEFAULT_PRESET_TEMPLATE['envelope']['amp'])
    amp.update((getattr(m, 'preset_defaults', None) or {}).get('amp', {}))
    return [amp[key] << 16 for key in ('attack', 'decay', 'sustain', 'release')]


def kit_tone_pitch(m):
    """Whether a drum kit reads its voices' tone offsets (resources.tonePitch, SDK 1.46,
    opxy/tone.hpp): the kit's own code calls sdk_tone_voice_offset, the tone_voices service's when
    a player declaring tonePitch is linked, else kit_absent (native.service_fallbacks, the kit_tone
    service). False for every other kind."""
    return getattr(m, 'kind', 'synth') == 'drum' and bool(m.definition['resources'].get('tonePitch', 0))


def model_edit(m):
    """Whether a drum kit declares modelEdit (SDK 1.25): its edit_model_parameter may move a key to
    another model. A build with one compiles its SDK units with OPXY_MODEL_EDIT (native.py)."""
    return getattr(m, 'kind', 'synth') == 'drum' and bool(m.definition['resources'].get('modelEdit', 0))


def model_edit_row(m):
    """A modelEdit kit's row in the kits' editors (drum_model_edit.hpp), or None. Only a build with
    such a kit compiles the shared editor's call (native.py OPXY_MODEL_EDIT)."""
    if not model_edit(m):
        return None
    p = m.prefix
    return Row((f'extern const char {p}_engine_id[] __asm__("{p}_engine_id");',
                f'opxy::u32 {p}_drum_edit_model(opxy::u32, opxy::u32, opxy::u32, opxy::i32, opxy::u32) '
                f'__asm__("{p}_drum_edit_model");'),
               f'{{{p}_engine_id, {p}_drum_edit_model}}')


def selected_key(m):
    """Whether a drum kit's screen fills draw::Input::selected_key: a kit declaring SDK 1.23 or later."""
    return getattr(m, 'kind', 'synth') == 'drum' and getattr(m, 'sdk', (1, 0)) >= KIT_CONTROLS_SDK


def pad_mix(m):
    """Whether a drum kit's Shift row is each key's mixer channel (resources.padMix), whose
    pan, level, pad controls and sends also lock per hit (drum_locks.hpp)."""
    return m.kind == 'drum' and bool(m.definition['resources'].get('padMix', 0))


def sends_per_key(m):
    """Whether a drum kit's keys keep their own share of the track's sends: padMix, whose
    Shift row edits FX I and FX II."""
    return m.kind == 'drum' and bool(m.definition['resources'].get('padMix', 0))


def kit_row(m):
    """A kit's row in the drum-kit controls' table (drum_kit_controls.hpp sdk_drum_kits), or None
    for a kit declaring none of them."""
    if not kit_controls(m):
        return None
    p, amp = m.prefix, kit_controls(m) & 4
    declarations = [f'extern const char {p}_engine_id[] __asm__("{p}_engine_id");']
    if amp:
        declarations.append(f'static const opxy::i32 {p}_amp[] = {{{", ".join(f"{w:#x}" for w in kit_amp_defaults(m))}}};')
    return Row(tuple(declarations), f'{{{p}_engine_id, {kit_controls(m)}, {p + "_amp" if amp else "nullptr"}}}')


def drum_row(m):
    """A kit's row in the drum table (drum_machines.hpp), or None for another kind."""
    if m.kind != 'drum':
        return None
    p = m.prefix
    declarations = [f'extern const char {p}_engine_id[] __asm__("{p}_engine_id");',
                    f'int {p}_record_ready() __asm__("{p}_record_ready");',
                    f'void {p}_drum_defaults(opxy::u32, opxy::u8*, opxy::u8*) __asm__("{p}_drum_defaults");',
                    f'const char* {p}_drum_label(opxy::u32, opxy::u32) __asm__("{p}_drum_label");',
                    f'const char* {p}_drum_model_name(opxy::u32) __asm__("{p}_drum_model_name");',
                    f'opxy::u32 {p}_drum_count(opxy::u32) __asm__("{p}_drum_count");',
                    f'void {p}_drum_scramble_range(opxy::u32, opxy::u32, opxy::u8*, opxy::u8*) __asm__("{p}_drum_scramble_range");']
    groups = m.definition['resources'].get('modelGroups', [])
    pads = m.definition['resources'].get('padControls', [])
    if pads:
        declarations += [f'bool {p}_drum_pad_text(opxy::u32, opxy::i32, char*) __asm__("{p}_drum_pad_text");',
                         f'static const opxy::u8 {p}_pad_bits[] = {{{", ".join(str(f["bits"]) for f in pads)}}};',
                         f'static const char* const {p}_pad_labels[] = {{{", ".join(json.dumps(f["label"]) for f in pads)}}};']
    edit = m.definition['resources'].get('parameterEdit', 0)
    if edit:
        declarations.append(f'opxy::u32 {p}_drum_edit_value(opxy::u32, opxy::u32, opxy::u32, opxy::i32, opxy::u32) '
                            f'__asm__("{p}_drum_edit_value");')
    if groups:
        declarations += [f'static const opxy::u8 {p}_group_sizes[] = {{{", ".join(str(g["count"]) for g in groups)}}};',
                         f'static const char* const {p}_group_names[] = {{{", ".join(json.dumps(g["label"]) for g in groups)}}};']
    # Audio classification must not require a screen constructed on the GUI role.
    return Row(tuple(declarations),
               render('drum_row',
                   PREFIX=p,
                   MODELCOUNT=m.definition['resources']['modelCount'],
                   COUNT=len(groups),
                   GROUPS=p + '_group_sizes' if groups else 'nullptr',
                   GROUPS_4=p + '_group_names' if groups else 'nullptr',
                   GET_PADMIX_0=1 if m.definition['resources'].get('padMix', 0) else 0,
                   COUNT_6=len(pads),
                   PADS=p + '_pad_bits' if pads else 'nullptr',
                   SUM=sum((1 << i for i, f in enumerate(pads) if f.get('signed'))),
                   PADS_9=p + '_pad_labels' if pads else 'nullptr',
                   PADS_10=p + '_drum_pad_text' if pads else 'nullptr',
                   EDIT=p + '_drum_edit_value' if edit else 'nullptr'))


def send_row(m):
    """A padMix kit's row in the send kits (drum_send.hpp): the mixer's send hooks (drum_send.cpp)
    know its voices by their method table. None for any other machine."""
    if not sends_per_key(m):
        return None
    p = m.prefix
    return Row((f'extern const void* const {p}_vtable[];', f'opxy::u32 {p}_drum_send(const void*) __asm__("{p}_drum_send");'),
               f'{{{p}_vtable, {p}_drum_send}}')


def generate_drum_callbacks(directory, machines):
    """For host checks: the drum tables these machines' records build (drum_row, model_edit_row,
    kit_row, send_row)."""
    return host_tables(Path(directory) / 'drum_callbacks.cpp',
                       ('drum_machines.hpp', 'drum_model_edit.hpp', 'drum_kit_controls.hpp', 'drum_send.hpp'),
                       [('opxy::platform::DrumMachine', 'sdk_drum_machines', 'sdk_drum_machine_count', drum_row),
                        ('opxy::platform::DrumModelEdit', 'sdk_drum_model_edits', 'sdk_drum_model_edit_count', model_edit_row),
                        ('opxy::platform::DrumKit', 'sdk_drum_kits', 'sdk_drum_kit_count', kit_row),
                        ('opxy::platform::DrumSendKit', 'sdk_drum_send_kits', 'sdk_drum_send_kit_count', send_row)],
                       machines)


# A drum kit's keys and names, as the device's adapter reads them (drum_voice.cpp.in),
# for the builder's audition and screen header: a key's default model and eight
# controls (nine bytes), a model's name, a slot's label and the slots it uses.
DRUM_KEYS = '''static opxy::u8 drum_key[9];
const opxy::u8* opxy_drum_defaults(opxy::u32 key) {
    drum_key[0] = 0; drum_key[1] = 0; drum_key[2] = 0; drum_key[3] = 0; drum_key[4] = 0;
    drum_key[5] = 0; drum_key[6] = 0; drum_key[7] = 0; drum_key[8] = 0;
    @NAMESPACE@::drum_defaults(key, &drum_key[0], &drum_key[1]);
    return drum_key;
}
const char* opxy_drum_model_name(opxy::u32 model) { return @NAMESPACE@::model_name(model); }
const char* opxy_drum_label(opxy::u32 model, opxy::u32 slot) { return @NAMESPACE@::parameter_name(model, slot); }
opxy::u32 opxy_drum_count(opxy::u32 model) { return @NAMESPACE@::parameter_count(model); }
'''
