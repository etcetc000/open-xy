"""Open-XY adapters / synth."""
from pathlib import Path
from .. import audio_telemetry, track_stage
from ..benchmark import append_callback
from ..definitions import ROOT, synth_shift, validate_definition
from ..formats import require
from ..voice_heap import STANDARD, placement
from .common import level_values
from .render import render, template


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
    version = getattr(m, 'sdk', SDK_VERSION)
    asked = version >= IDLE_SDK and (version[0] == 1 or 'settled' in m.experimental)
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
        sweep_source = (f'        const opxy::i32* swept = sdk_benchmark_engine == {m.prefix}_engine_id ? '
                         'sdk_benchmark_parameters : nullptr;\n')
        controls = sweep_source + '        const opxy::i32* controls = swept ? swept : parameters;\n'
    else:
        declarations, controls = '', '        const opxy::i32* controls = parameters;\n'
    shift_row = ''
    if synth_shift(m.definition):
        # Parameters 8..15: the Shift row, from words 36 and 37 of the track record stock
        # renders the voice with, which `parameters` points at (SynthShift.hpp).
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
                  RELEASE_FLAG='true' if release else 'false',
                  RELEASE_CALL=f"{m.definition['id']}::release({values['VOICE_OF_SLOT']}, shared, owner);" if release else '',
                  RELEASE_FUNCTION=render('release', PREFIX=m.prefix) + '\n' if release else '')
    # Expand to the original mono text when omitted, preserving its native code.
    values.update(OUTPUT_FRAMES='opxy::block_frames' if values['CHANNELS'] == 1 else '2 * opxy::block_frames',
                  STEREO_METHOD='zero' if values['CHANNELS'] == 1 else 'stereo',
                  STEREO_FUNCTION='' if values['CHANNELS'] == 1 else 'static int stereo() { return 1; }\n')
    values['FADE_OUTPUT'] = ('            for (opxy::i32 i = 0; i < frames; ++i) output[i] = opxy::q31::multiply(output[i], step * (frames - 1 - i));' if values['CHANNELS'] == 1 else
        '            for (opxy::i32 i = 0; i < frames; ++i) for (opxy::i32 channel = 0; channel < 2; ++channel)\n'
        '                output[2 * i + channel] = opxy::q31::multiply(output[2 * i + channel], step * (frames - 1 - i));')
    values.update(audio_voice_values(m))
    if m.kind == 'synth' and m.definition['resources'].get('transport'):
        if getattr(m, 'loadable', False):
            # Whole files use the project clock. The diagnostic clock belongs to the base.
            values['AUDIO_CONTEXT'] += '        const auto time = opxy::platform::audio_transport();\n'
        else:
            values['AUDIO_INCLUDE'] += '#include "Benchmark.hpp"\n'
            values['AUDIO_CONTEXT'] += (
                '        auto& clock = opxy::benchmark::synth_clock;\n'
                f'        const auto time = clock.engine == {m.prefix}_engine_id || clock.voice == &sdk_pool.handles[owner - 1]\n'
                '            ? clock.read() : opxy::platform::audio_transport();\n')
        values['AUDIO_ARGUMENT'] = ', time' + values['AUDIO_ARGUMENT']
    values.update(level_values(m))
    if m.kind == 'synth':
        values.update(STOCK_CALLER='', PARAMETER_TITLE='', VOICE_SOURCE='#include "core.h"\n#include "engine.cpp"')
        if getattr(m, 'drum_synth', False):
            values['VOICE_SOURCE'] = '#include "DrumSynth.hpp"\n#include "extension.cpp"'
            values['SWEEP_DECLARATIONS'] += (
                'opxy::i32 sdk_drumline_level(const void*) __asm__("sdk_drumline_level");\n'
                'void sdk_drumline_caller(const void*, const void*) __asm__("sdk_drumline_caller");\n')
            values['LEVEL_METHOD'] = 'reinterpret_cast<const void*>(&sdk_drumline_level)'
            values['STOCK_CALLER'] = '    sdk_drumline_caller(self, __builtin_frame_address(0));\n'
            values['PARAMETER_TITLE'] = (
                f'    if (const char* title = {m.definition["id"]}::parameterTitle(index)) return title;\n')
            if sweep:
                # The benchmark only supplies the eight oscillator controls. Keep the
                # real envelope, including the mode, in the adjacent four words.
                values['SWEEP_CONTROLS'] = sweep_source + (
                    '        opxy::i32 snapshot[12];\n'
                    '        if (swept) {\n'
                    '            for (unsigned i = 0; i < 8; ++i) snapshot[i] = swept[i];\n'
                    '            for (unsigned i = 8; i < 12; ++i) snapshot[i] = parameters[i];\n'
                    '        }\n'
                    '        const opxy::i32* controls = swept ? snapshot : parameters;\n')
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


def generate_loaded_voice(directory, m):
    """A loaded synth's audio part's entries (loaded_voice.cpp.in): its engine's callbacks behind the C signatures the
    base's voice pool calls (LoadedVoices.hpp); the pool itself, and the output level, are the base's."""
    from . import expand
    release = m.definition['resources'].get('releaseCallback', 0)
    transport = m.definition['resources'].get('transport')
    values = dict(voice_values(m.definition), PREFIX=m.prefix,
                  CLOCK_INCLUDE='#include "Stock.hpp"\n' if transport else '',
                  CLOCK_ARGUMENT=', opxy::platform::audio_transport()' if transport else '',
                  RELEASE_FUNCTION=render('loaded_release', NAMESPACE=m.definition['id']) + '\n' if release else '',
                  RELEASE_ENTRY='reinterpret_cast<const void*>(&release)' if release else 'nullptr')
    for key in ('PEAK', 'CHANNELS', 'RELEASE_CALLBACK'):
        values.pop(key)
    return expand('loaded_voice.cpp.in', values, Path(directory) / 'voice.cpp')


# The idle cut's pieces of the synth voice adapter (voice.cpp.in), in builds with idle.
VOICE_IDLE = {
    'IDLE_INCLUDE': '#include "IdleCut.hpp"\n#include "Settles.hpp"\n',
    'IDLE_DECLARATIONS': template('voice_idle_idle_declarations') + '\n',
    # follow, idle: the idle cut's follower and its answer (engines with `settled`).
    'IDLE_SLOT': ' opxy::platform::idle_cut::Follower follow; bool idle;',
    'IDLE_DEFINITIONS': template('voice_idle_idle_definitions') + '\n',
    'IDLE_BEGIN': '''    opxy::platform::idle_cut::restart(slot.follow);
    slot.idle = false;
''',
    'IDLE_SETTLED': template('voice_idle_idle_settled') + '\n',
    'IDLE_START': '''            opxy::platform::idle_cut::restart(slot->follow);
            slot->idle = false;
''',
    'IDLE_FOLLOW': template('voice_idle_idle_follow') + '\n',
}
# The idle cut's pieces of the kit voice adapter (drum_voice.cpp.in), in builds with idle:
# a settled voice below the threshold fades out as a choked one does, then is freed.
DRUM_IDLE = {
    'IDLE_INCLUDE': '#include "IdleCut.hpp"\n#include "Settles.hpp"\n',
    'IDLE_DECLARATIONS': '''// The idle cut's threshold (IdleCut.cpp).
opxy::i32 sdk_idle_floor() __asm__("sdk_idle_floor");
''',
    'IDLE_SLOT': ' opxy::platform::idle_cut::Follower follow;',
    'IDLE_DEFINITIONS': template('drum_idle_idle_definitions') + '\n',
    'IDLE_START': '    opxy::platform::idle_cut::restart(slot->follow);\n',
    'IDLE_FOLLOW': template('drum_idle_idle_follow') + '\n',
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
    values.update(AUDIO_INCLUDE='#include "AudioTransportNative.hpp"\n',
                  AUDIO_STORAGE=render('audio_voice',
                      SHAPE=shape,
                      PREFIX=m.prefix) + '\n',
                  AUDIO_CONTEXT=template('audio_voice_values_body') + '\n', AUDIO_END='        sdk_audio.end(audio_bank);\n')
    return values


def audio_preview_values(definition, kind):
    """A synth's audio snapshots in its browser preview: nothing unless it declares audioWords."""
    count = audio_telemetry.words(definition) if kind == 'synth' else 0
    values = dict(AUDIO_STORAGE='', AUDIO_CONTEXT='', AUDIO_ARGUMENT='', AUDIO_EXPORTS='')
    if not count:
        return values
    exports = f'''opxy::u32 opxy_audio_words() {{ return {count}; }}
void opxy_audio_frame(opxy::u32 frame) {{ audio_frame = frame; audio_frame_valid = true; }}
void opxy_audio_track(opxy::u32 track) {{ audio_track = track < 8 ? track : 8; }}
'''
    d = audio_telemetry.display(definition)
    reset, capacity = bool(d.get('audioReset')), audio_telemetry.capacity(definition)
    bank = f"opxy::HostTelemetryBank<{count}, {d['audioMode']}, {str(reset).lower()}, {d.get('audioAccumulators', 1)}>"
    exports += render('audio_preview',
        CAPACITY=capacity,
        INT=int(reset)) + '\n'
    return dict(AUDIO_STORAGE=f'#include <opxy/audio_transport.hpp>\nstatic {bank} sdk_audio;\nstatic opxy::u32 audio_track, audio_frame;\nstatic bool audio_frame_valid;\n',
                AUDIO_CONTEXT='const opxy::AudioContext audio_context = sdk_audio.context(audio_track, audio_frame, audio_frame_valid);\n    ',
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
    if kind == 'synth' and definition['resources'].get('transport'):
        # All voices use the browser's track frame, including after silent blocks.
        if not audio_telemetry.words(definition):
            values['AUDIO_STORAGE'] = 'static opxy::u32 audio_frame;\n'
            values['AUDIO_EXPORTS'] = 'void opxy_audio_frame(opxy::u32 frame) { audio_frame = frame; }\n'
        # 64 frames at 44.1 kHz, 120 BPM and 96 ticks per beat.
        clock = ', opxy::Transport{1200u, static_cast<opxy::u32>(audio_frame * 1024ull / 3675u), true}'
        values['AUDIO_ARGUMENT'] = clock + values['AUDIO_ARGUMENT']
    return expand('voice_preview.cpp.in', values, Path(directory) / 'voice_preview.cpp', ROOT / 'sdk/host')
