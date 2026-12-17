"""Open-XY adapters / synth."""
from pathlib import Path
from .. import audio_telemetry, track_stage
from ..benchmark import append_callback
from ..definitions import ROOT, synth_shift, validate_definition
from ..formats import require
from ..voice_heap import STANDARD, placement
from .common import level_values
from .render import render


def voice_values(definition):
    resources = definition['resources']
    return dict(NAMESPACE=definition['id'], VOICE_BYTES=resources['voiceBytes'],
                VOICE_ALIGNMENT=resources['voiceAlignment'], SHARED_BYTES=resources['sharedBytes'],
                PEAK=resources['outputPeakQ31'], CHANNELS=2 if resources.get('stereoOutput') else 1,
                RELEASE_CALLBACK=f"{definition['id']}::release(*voice, shared, owner(voice));" if resources.get('releaseCallback') else '')


def idle_values(m, drum, idle, output_frames='opxy::block_frames', voice_of_held='slot->voice'):
    """The idle cut's pieces of a voice adapter (voice.cpp.in, drum_voice.cpp.in): only in a
    build with the idle capability. Without it every placeholder is empty and the adapter is
    the public one, whether or not its engine defines `settled`."""
    pieces = DRUM_IDLE if drum else VOICE_IDLE
    if not idle:
        return {key: '' for key in pieces}
    # settled() is SDK 1.22 API (machines.IDLE_SDK): a machine declaring an older SDK is
    # never asked, whatever its namespace happens to define.
    from ..machines import IDLE_SDK, SDK_VERSION
    asked = getattr(m, 'sdk', SDK_VERSION) >= IDLE_SDK
    settles = 'sdk_settles::has<Voice, Shared>::value' if asked else 'false'
    if not asked:
        # Not even instantiated: the engine's own settled, whatever it returns, is never named.
        pieces = {key: text.replace('sdk_settles::query(@VOICE_OF_HELD@, shared)', 'false')
                  .replace('sdk_settles::query(slot->voice, shared)', 'false') for key, text in pieces.items()}
    # voice_of_held: the held slot's voice, in module memory or a heap arena (voice_heap.py).
    return {key: text.replace('@PREFIX@', m.prefix).replace('@OUTPUT_FRAMES@', output_frames)
            .replace('@VOICE_OF_HELD@', voice_of_held).replace('@SETTLES@', settles) for key, text in pieces.items()}


def generate_voice(directory, m, sweep=False, idle=False, memory=STANDARD):
    """The native machine object, method table and voice pool for a synth. In a sweep
    build (benchmark.cpp.in) its voices render with the swept controls while a sweep run
    of this machine is active; other builds' voices never look. `memory` is the module
    memory layout, which places a large voice pool (voice_heap.py)."""
    from . import (
        SHIFT_ROW, drum_transport, expand, kit_amp_defaults, kit_controls, model_edit, shift_row_tables,
        stock_labels
    )
    if sweep:
        declarations = ('// A profiling build\'s control sweep (benchmark.cpp.in): while set for this machine\'s\n'
                        '// engine, its voices render with these controls instead of their track\'s.\n'
                        'extern const opxy::i32* volatile sdk_benchmark_parameters __asm__("sdk_benchmark_parameters");\n'
                        'extern const char* volatile sdk_benchmark_engine __asm__("sdk_benchmark_engine");\n')
        controls = (f'        const opxy::i32* swept = sdk_benchmark_engine == {m.prefix}_engine_id ? '
                    'sdk_benchmark_parameters : nullptr;\n'
                    '        const opxy::i32* controls = swept ? swept : parameters;\n')
    else:
        declarations, controls = '', '        const opxy::i32* controls = parameters;\n'
    shift_row = ''
    if synth_shift(m.definition):
        # Parameters 8..15: the Shift row, from words 36 and 37 of the track record stock
        # renders the voice with, which `parameters` points at (synth_shift.hpp).
        shift_row = SHIFT_ROW.format(**shift_row_tables(m.definition))
        controls = (controls.replace('const opxy::i32* controls', 'const opxy::i32* stock_controls', 1) +
                    '        opxy::i32 controls[2 * opxy::parameter_slots];\n'
                    '        for (unsigned i = 0; i < opxy::parameter_slots; ++i) controls[i] = stock_controls[i];\n'
                    '        static opxy::i32 shift_kept[kVoices][2];\n'
                    '        shift_words(parameters, controls + opxy::parameter_slots, shift_kept[slot - voices]);\n')
    values = dict(voice_values(m.definition), SWEEP_DECLARATIONS=declarations, SWEEP_CONTROLS=controls,
                  SHIFT_ROW=shift_row,
                  PREFIX=m.prefix, NAME=m.native_name, LABELS=stock_labels(m),
                  CAPACITY=m.definition['resources']['voiceCapacity'])
    values.pop('PEAK')
    values.pop('RELEASE_CALLBACK')
    # Where a synth's voices live: module memory, or a heap arena for a large pool (voice_heap.py).
    values.update(placement(m, memory))
    # A synth's track stage (track_stage.py): nothing for a synth without one.
    values.update(track_stage.adapter_values(m, bool(synth_shift(m.definition))))
    release = m.definition['resources'].get('releaseCallback', 0)
    values.update(RELEASE_METHOD=f'{m.prefix}_release' if release else 'noop',
                  RELEASE_FUNCTION=render('release',
                      PREFIX=m.prefix,
                      ID=m.definition['id'],
                      VOICE_OF_HELD=values['VOICE_OF_HELD']) + '\n' if release else '')
    values.update(RELEASE_STATE=', released' if release else '',
                  RELEASE_CLEAR='    handle->released = 0;' if release else '',
                  RELEASE_PENDING=f"    if (handle->released) {m.definition['id']}::release({values['VOICE_OF_SLOT']}, shared, id);" if release else '')
    # Expand to the original mono text when omitted, preserving its native code.
    values.update(OUTPUT_FRAMES='opxy::block_frames' if values['CHANNELS'] == 1 else '2 * opxy::block_frames',
                  STEREO_METHOD='zero' if values['CHANNELS'] == 1 else 'stereo',
                  STEREO_FUNCTION='' if values['CHANNELS'] == 1 else 'static int stereo() { return 1; }\n')
    values['FADE_OUTPUT'] = ('            for (opxy::i32 i = 0; i < frames; ++i) output[i] = opxy::q31::multiply(output[i], step * (frames - 1 - i));' if values['CHANNELS'] == 1 else
        '            for (opxy::i32 i = 0; i < frames; ++i) for (opxy::i32 channel = 0; channel < 2; ++channel)\n'
        '                output[2 * i + channel] = opxy::q31::multiply(output[2 * i + channel], step * (frames - 1 - i));')
    values.update(audio_voice_values(m))
    values.update(level_values(m))
    if m.kind == 'drum':
        values['MODEL_COUNT'] = m.definition['resources']['modelCount']
        values['CHOKE'] = 'true' if m.definition['resources'].get('chokeSameKey', 0) else 'false'
        values['PAD_MIX'] = 'true' if m.definition['resources'].get('padMix', 0) else 'false'
        pads = m.definition['resources'].get('padControls', [])
        values['PAD_COUNT'] = len(pads)
        values['PAD_BITS'] = ', '.join(str(f['bits']) for f in pads) or '1'
        values['PAD_SIGNS'] = sum(1 << i for i, f in enumerate(pads) if f.get('signed'))
        values['TRANSPORT'] = 'true' if drum_transport(m) else 'false'
        values['PARAMETER_EDIT'] = m.definition['resources'].get('parameterEdit', 0)
        # A modelEdit kit's editor (SDK 1.25), which its record's model-edit row names;
        # nothing for any other kit, whose adapter stays as it was.
        values['MODEL_EDIT'] = (
            render('drum_edit',
                PREFIX=m.prefix,
                ID=m.definition['id']) + '\n'
            if model_edit(m) else '')
        values['KIT_CONTROLS'] = kit_controls(m)
        values['AMP_DEFAULTS'] = ', '.join(f'{w:#x}' for w in kit_amp_defaults(m))
    values.update(idle_values(m, m.kind == 'drum', idle, values.get('OUTPUT_FRAMES', 'opxy::block_frames'),
                              values.get('VOICE_OF_HELD', 'slot->voice')))
    path = expand('drum_voice.cpp.in' if m.kind == 'drum' else 'voice.cpp.in', values, Path(directory) / 'voice.cpp')
    return append_callback(path, m) if m.kind == 'drum' else path


# The idle cut's pieces of the synth voice adapter (voice.cpp.in), in builds with idle.
VOICE_IDLE = {
    'IDLE_INCLUDE': '#include "idle_cut.hpp"\n#include "settles.hpp"\n',
    'IDLE_DECLARATIONS': '''// The idle cut's threshold and its registry of machines it asks (idle_cut.cpp).
opxy::i32 sdk_idle_floor() __asm__("sdk_idle_floor");
bool sdk_idle_register(const void* methods, int (*settled)(void*)) __asm__("sdk_idle_register");
''',
    # follow, idle: the idle cut's follower and its answer (engines with `settled`).
    'IDLE_SLOT': ' opxy::platform::idle_cut::Follower follow; bool idle;',
    'IDLE_DEFINITIONS': '''const bool kSettles = @SETTLES@;
static bool idle_asked;
// The idle cut's own symbols (idle_cut.cpp), reached only by a machine whose engine
// settles: the others reference nothing.
template <bool On> struct IdleLinks {
    static opxy::i32 floor() { return 0; }
    static bool add(const void*, int (*)(void*)) { return true; }
};
template <> struct IdleLinks<true> {
    static opxy::i32 floor() { return sdk_idle_floor(); }
    static bool add(const void* methods, int (*settled)(void*)) { return sdk_idle_register(methods, settled); }
};
''',
    'IDLE_BEGIN': '''    opxy::platform::idle_cut::restart(slot.follow);
    slot.idle = false;
''',
    'IDLE_SETTLED': '''// The idle cut's question (idle_cut.cpp): whether the voice may go.
static int @PREFIX@_settled(void* self) {
    const Slot* slot = held(static_cast<Handle*>(self));
    return slot && !slot->next && slot->idle;
}
''',
    'IDLE_START': '''            opxy::platform::idle_cut::restart(slot->follow);
            slot->idle = false;
''',
    'IDLE_FOLLOW': '''        // The idle cut: the engine's own output, before stock's envelope, against
        // the note's peak. Stock's kill fades the voice once its note is released
        // (idle_cut.cpp asks @PREFIX@_settled).
        if (kSettles) {
            // Asked once: a full registry (idle_cut.cpp) leaves this machine uncut, not rescanned.
            if (!idle_asked) {
                idle_asked = true;
                IdleLinks<kSettles>::add(@PREFIX@_vtable, &@PREFIX@_settled);
            }
            slot->idle = opxy::platform::idle_cut::follow(slot->follow, opxy::platform::idle_cut::peak(output, @OUTPUT_FRAMES@),
                                                          sdk_settles::query(@VOICE_OF_HELD@, shared), IdleLinks<kSettles>::floor());
        }
''',
}
# The idle cut's pieces of the kit voice adapter (drum_voice.cpp.in), in builds with idle:
# a settled voice below the threshold fades out as a choked one does, then is freed.
DRUM_IDLE = {
    'IDLE_INCLUDE': '#include "idle_cut.hpp"\n#include "settles.hpp"\n',
    'IDLE_DECLARATIONS': '''// The idle cut's threshold (idle_cut.cpp).
opxy::i32 sdk_idle_floor() __asm__("sdk_idle_floor");
''',
    'IDLE_SLOT': ' opxy::platform::idle_cut::Follower follow;',
    'IDLE_DEFINITIONS': '''const bool kSettles = @SETTLES@;
// The idle cut's own symbols (idle_cut.cpp), reached only by a machine whose engine
// settles: the others reference nothing.
template <bool On> struct IdleLinks {
    static opxy::i32 floor() { return 0; }
};
template <> struct IdleLinks<true> {
    static opxy::i32 floor() { return sdk_idle_floor(); }
};
''',
    'IDLE_START': '    opxy::platform::idle_cut::restart(slot->follow);\n',
    'IDLE_FOLLOW': '''        // The idle cut: the engine's own output, before any gain, against the hit's
        // peak; once it may go it fades out as a choked voice does.
        if (kSettles && !slot->fade &&
            opxy::platform::idle_cut::follow(slot->follow, opxy::platform::idle_cut::peak(output, opxy::block_frames),
                                             sdk_settles::query(slot->voice, shared), IdleLinks<kSettles>::floor()))
            slot->fade = kChokeFrames;
''',
    # kChoke | kSettles && slot->fade: | binds before &&, so the condition reads
    # (kChoke || kSettles) && fade and the text without idle is the plain kit's.
    'IDLE_FADE': ' | kSettles',
}


def audio_voice_values(m):
    """A synth's audio snapshots in its voice adapter: nothing unless it declares audioWords."""
    count = audio_telemetry.words(m.definition) if m.kind == 'synth' else 0
    values = dict(AUDIO_INCLUDE='', AUDIO_STORAGE='', AUDIO_CONTEXT='', AUDIO_ARGUMENT='', AUDIO_END='')
    if not count:
        return values
    values['AUDIO_ARGUMENT'] = ', audio_context'
    shape = audio_telemetry.shape(m.definition)
    values.update(AUDIO_INCLUDE='#include "audio_transport_native.hpp"\n',
                  AUDIO_STORAGE=render('audio_voice',
                      SHAPE=shape,
                      PREFIX=m.prefix) + '\n',
                  AUDIO_CONTEXT='''        const opxy::u32 audio_track = opxy::platform::synth_audio_track(parameters);
        auto* audio_bank = sdk_audio.resolve(audio_track);
        const opxy::AudioContext audio_context =
            sdk_audio.context(audio_track, audio_bank, opxy::platform::synth_prepared_amplitude(parameters));
        sdk_audio.begin(audio_bank);
''', AUDIO_END='        sdk_audio.end(audio_bank);\n')
    return values


def audio_preview_values(definition, kind):
    """A synth's audio snapshots in its browser preview: nothing unless it declares audioWords."""
    count = audio_telemetry.words(definition) if kind == 'synth' else 0
    values = dict(AUDIO_STORAGE='', AUDIO_CONTEXT='', AUDIO_ARGUMENT='', AUDIO_EXPORTS='')
    if not count:
        return values
    exports = f'''opxy::u32 opxy_audio_words() {{ return {count}; }}
void opxy_audio_track(opxy::u32 track) {{ audio_track = track < 8 ? track : 8; }}
'''
    d = audio_telemetry.display(definition)
    reset, capacity = bool(d.get('audioReset')), audio_telemetry.capacity(definition)
    bank = f"opxy::HostTelemetryBank<{count}, {d['audioMode']}, {str(reset).lower()}, {d.get('audioAccumulators', 1)}>"
    exports += render('audio_preview',
        CAPACITY=capacity,
        INT=int(reset)) + '\n'
    return dict(AUDIO_STORAGE=f'#include <opxy/audio_transport.hpp>\nstatic {bank} sdk_audio;\nstatic opxy::u32 audio_track;\n',
                AUDIO_CONTEXT='const opxy::AudioContext audio_context = sdk_audio.context(audio_track);\n    ',
                AUDIO_ARGUMENT=', audio_context', AUDIO_EXPORTS=exports)


def generate_voice_preview(directory, definition, *, kind='synth'):
    """Browser preview voices for a synth or drum definition (curated or local)."""
    from . import DRUM_KEYS, expand
    require(kind in ('synth', 'drum'), 'Browser previews audition synths and drums')
    values = voice_values(validate_definition(definition, kind))
    # A synth with a Shift row renders sixteen words: its eight controls, then the row.
    values['PARAMETER_COUNT'] = '2 * opxy::parameter_slots' if synth_shift(definition) else 'opxy::parameter_slots'
    count = definition['resources'].get('modelCount', 0)
    values['DRUM_SELECT'] = (f"{values['NAMESPACE']}::drum_select(*voice, shared, owner(voice), drum_model < {count} ? drum_model : 0);\n    "
                             if kind == 'drum' else '')
    values['DRUM_KEYS'] = DRUM_KEYS.replace('@NAMESPACE@', values['NAMESPACE']) if kind == 'drum' else ''
    values.update(audio_preview_values(definition, kind))
    return expand('voice_preview.cpp.in', values, Path(directory) / 'voice_preview.cpp', ROOT / 'sdk/host')
