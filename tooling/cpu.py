"""A host estimate of a machine's audio cost, in Blackfin instructions per block.

The OP-XY renders every voice and effect in 64-sample blocks on one Blackfin
core, so a machine's cost per block adds up across its voices and the tracks
using it. There is no Blackfin simulator in the SDK, so this times the
machine's own render (or process) on the host against a reference loop timed
in the same run, and scales by the reference's Blackfin instruction count,
which makes the figure about the same on any computer.
Each control is swept from its default setting, through nine positions or
every option of a list, and the slowest setting counts: a machine whose cost
depends on a mode or model is judged by its heaviest one.

It is an estimate, not a device measurement: the host divides and multiplies
far faster than the Blackfin, so a machine heavy in division costs more on the
device than here, and pipeline stalls add cycles to instructions.
"""
import os
from pathlib import Path
from . import local_platform
import subprocess

from .definitions import shift_field, shift_q31, shift_words, synth_shift
from .formats import require
from .pipeline import NO_WINDOW, ROOT
from .language import PORTABLE_STD

GUIDE = 'docs/api.md#cpu'
# Estimated Blackfin instructions per 64-sample block: the cost to aim under, and
# the cost above which a machine is likely to drop audio. A synth's is per voice;
# an effect runs once per track. Host timings vary by about a tenth between runs.
LIMITS = {'synth': (15000, 24000), 'effect': (30000, 48000)}
# Open-XY's core machines for scale, as this estimate measured them.
EXAMPLES = {'synth': '2op FM about 14,000, Macro Osc (Braids) about 9,000', 'effect': 'Ring Mod about 10,500'}
# The reference loop's Blackfin instructions per block, from the pinned compiler
# (-O2 -mcpu=bf707): 9 per sample in a zero-overhead hardware loop, plus setup.
REFERENCE_INSTRUCTIONS = 590

# Shared by both benchmarks: the settings to time and the timing loop. RUN is the
# code timed for one block, with `parameters` set.
HARNESS = r'''
#include <chrono>
#include <cstdio>
// The defaults, then each control at each of its positions with the others at
// their defaults.
static const opxy::i32 defaults[@WORDS@] = {@DEFAULTS@};
static const opxy::i32 positions[] = {@POSITIONS@};
static const int counts[@WORDS@] = {@COUNTS@};
const int setting_count = 1 + @POSITION_COUNT@;
static int settings(opxy::i32 (*out)[@WORDS@]) {
    int count = 0, at = 0;
    for (int i = 0; i < @WORDS@; ++i) out[count][i] = defaults[i];
    ++count;
    for (int control = 0; control < @WORDS@; ++control)
        for (int step = 0; step < counts[control]; ++step, ++count) {
            for (int i = 0; i < @WORDS@; ++i) out[count][i] = defaults[i];
            out[count][control] = positions[at++];
        }
    return count;
}
// Nanoseconds per block: the best of five runs per setting, the worst setting.
template <class Setup, class Block> double worst_block(Setup setup, Block block) {
    static opxy::i32 all[setting_count][@WORDS@];
    const int count = settings(all);
    double worst = 0;
    for (int s = 0; s < count; ++s) {
        double best = 1e30;
        for (int run = 0; run < 5; ++run) {
            setup();
            const auto begin = std::chrono::steady_clock::now();
            for (int b = 0; b < @BLOCKS@; ++b) block(all[s], b);
            const double ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - begin).count();
            if (ns < best) best = ns;
        }
        if (best > worst) worst = best;
    }
    return worst / @BLOCKS@;
}
'''

SYNTH = r'''
#include "engine.cpp"@AUDIO_INCLUDE@
#ifdef OPXY_SDK_V2
#include <opxy/synth/VoiceNote.hpp>
#endif
''' + HARNESS + r'''
// One voice at 440 Hz, its note started again before each run.
int main() {
    static @NS@::Voice voice;
    static @NS@::Shared shared;
@AUDIO_STORAGE@    opxy::u32 pitch[opxy::block_frames];
    for (unsigned i = 0; i < opxy::block_frames; ++i) pitch[i] = 42852281u;
    static opxy::i32 output[opxy::block_frames * @CHANNELS@];
    volatile opxy::i32 sink = 0;
    @NS@::initialize(voice, shared, 1);
    std::printf("%.1f\n", worst_block([&] {
#ifdef OPXY_SDK_V2
        sdk_voice_note::call(voice, shared);
#endif
#ifdef OPXY_SYNTH_NOTE_KEY
        @NS@::start(voice, shared, 1, 69);  // A4, matching the 440 Hz pitch buffer
#else
        @NS@::start(voice, shared, 1);
#endif
    }, [&](const opxy::i32* parameters, int b) {
        @NS@::render(voice, shared, 1, output, parameters, pitch@AUDIO_ARGUMENT@);
        sink = sink + output[b & (opxy::block_frames * @CHANNELS@ - 1)];
    }));
    return 0;
}
'''

EFFECT = r'''
#include "fx.cpp"@AUDIO_INCLUDE@
''' + HARNESS + r'''
// A stereo noise burst through the effect.
int main() {
    static @NS@::State state;
@AUDIO_STORAGE@@BUFFER_STORAGE@
    static opxy::i32 noise[opxy::block_frames], left[opxy::block_frames], right[opxy::block_frames];
    opxy::u32 seed = 1;
    for (unsigned i = 0; i < opxy::block_frames; ++i)
        noise[i] = static_cast<opxy::i32>(seed = seed * 1664525u + 1013904223u) >> 2;
    volatile opxy::i32 sink = 0;
    @NS@::initialize(state);
    std::printf("%.1f\n", worst_block([] {}, [&](const opxy::i32* parameters, int b) {
        for (unsigned i = 0; i < opxy::block_frames; ++i) left[i] = right[i] = noise[i];
        @NS@::process(state, @BUFFER@@TRANSPORT@left, right, parameters@AUDIO_ARGUMENT@);
        sink = sink + left[b & (opxy::block_frames - 1)];
    }));
    return 0;
}
'''


# The reference loop: a table oscillator through a one-pole low-pass, 64 samples
# a block, whose Blackfin instruction count is known. Timing it in the same run
# as the machine makes the estimate about the same on any computer.
REFERENCE = r'''
#include <opxy/types.hpp>
#include <chrono>
#include <cstdio>
int main() {
    static opxy::i32 table[256], output[64];
    for (int i = 0; i < 256; ++i) table[i] = (i < 128 ? i : 255 - i) * 16777216 - 1073741824;
    opxy::u32 phase = 0;
    opxy::i32 low = 0;
    volatile opxy::i32 sink = 0;
    double best = 1e30;
    for (int run = 0; run < 7; ++run) {
        const auto begin = std::chrono::steady_clock::now();
        for (int block = 0; block < 20000; ++block) {
            for (int i = 0; i < 64; ++i) {
                phase += 42852281u;
                low += (table[phase >> 24] - low) >> 4;
                output[i] = low;
            }
            sink = sink + output[block & 63];
        }
        const double ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - begin).count();
        if (ns < best) best = ns;
    }
    std::printf("%.3f\n", best / 20000);
    return 0;
}
'''
_reference = {}


def reference_cost(host_cxx, scratch):
    """Host nanoseconds per block of the reference voice, once per compiler and run."""
    if host_cxx not in _reference:
        folder = Path(scratch) / 'cpu-reference'
        folder.mkdir(parents=True, exist_ok=True)
        (folder / 'reference.cpp').write_text(REFERENCE, encoding='utf-8')
        binary = folder / ('reference.exe' if os.name == 'nt' else 'reference')
        result = subprocess.run([host_cxx, PORTABLE_STD, '-O2', '-I' + str(ROOT / 'sdk/include'),
                                 str(folder / 'reference.cpp'), '-o', str(binary)],
                                capture_output=True, text=True, timeout=600, creationflags=NO_WINDOW)
        require(result.returncode == 0, 'The CPU reference does not compile:\n' + result.stdout + result.stderr)
        result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=600, creationflags=NO_WINDOW)
        require(result.returncode == 0, 'The CPU reference failed:\n' + result.stdout + result.stderr)
        _reference[host_cxx] = float(result.stdout.strip())
    return _reference[host_cxx]


def control_defaults(parameters):
    """Each control's default as the Q31 value a render receives, eight words, unused ones
    zero: what the host estimate, the device sweep and callback fixtures run beside a
    swept control."""
    return [round(p['default'] * 0x7fffffff) for p in parameters] + [0] * (8 - len(parameters))


def sweep(parameter):
    """A control's positions to time, as Q31 values: each option of a list, at the middle
    of its range, or nine positions from 0 to full scale."""
    if parameter['mapping']['kind'] == 'enum':
        options = len(parameter['mapping']['labels'])
        return [(2 * i + 1) * 0x7fffffff // (2 * options) for i in range(options)]
    return [0x7fffffff * step // 8 for step in range(9)]


def block_cost(m, host_cxx, scratch):
    """Host nanoseconds per block for one voice of a synth or one effect, at its slowest
    setting; None for sample engines, whose cost depends on the sample they play."""
    template = {'synth': SYNTH, 'effect': EFFECT}.get(m.kind)
    if template is None:
        return None
    parameters = m.definition['parameters']
    defaults = control_defaults(parameters)
    # A buffered effect runs with a send slot's buffer of its declared size.
    words = m.definition['resources'].get('bufferBytes', 0) // 4
    buffer_storage = f'    static opxy::i32 words[{words}];' if words else ''
    buffer_argument = f'opxy::Buffer{{words, {words}u}}, ' if words else ''
    # A tempo-aware effect runs at 120 BPM, playing.
    transport_argument = 'opxy::Transport{1200u, 0u, true}, ' if m.definition['resources'].get('transport') else ''
    # A synth or effect with audio snapshots renders into a host bank of its declared words.
    # Its declared mode and reset handshake, as the device bank has them.
    display = m.definition['resources'].get('display', {})
    audio = display.get('audioWords', 0)
    contract = '%d, %d, %s, %d' % (audio, display.get('audioMode', 0), 'true' if display.get('audioReset') else 'false',
                                   display.get('audioAccumulators', 1))
    # A synth plays track 0; an effect publishes as on the first send (track 14), as the device benchmark runs it.
    if audio and m.kind == 'effect':
        handshake = ('audio_handshake, audio_handshake + 1, audio_handshake + 2' if display.get('audioReset')
                     else 'nullptr, nullptr, nullptr')
        audio_storage = (f'    static volatile opxy::u32 audio_words[{audio}] = {{}}, audio_handshake[3] = {{}};\n'
                         f'    const opxy::AudioContext audio_context(14, audio_words, {audio}, {handshake});\n')
    else:
        audio_storage = f'    static opxy::HostTelemetryBank<{contract}> audio;\n' if audio else ''
    audio_argument = ''
    if audio:
        audio_argument = ', audio_context' if m.kind == 'effect' else ', audio.context(0, b, true)'
    positions = [sweep(p) for p in parameters]
    counts = [len(values) for values in positions] + [0] * (8 - len(positions))
    # A synth's Shift row (SDK 1.13) renders as parameters 8..15, swept as the device
    # stores it: an amount in whole steps of 0..100, a list's every choice.
    shift = synth_shift(m.definition) if m.kind == 'synth' else []
    if shift:
        defaults = defaults + shift_words(m.definition)
        rows = [[] if p.get('absent') else sorted({shift_q31(p, shift_field(p, v / 0x7fffffff)) for v in sweep(p)})
                for p in shift]
        positions += rows
        counts += [len(values) for values in rows] + [0] * (8 - len(rows))
    if m.kind == 'synth' and m.definition['resources'].get('transport'):
        audio_argument = ', opxy::Transport{1200u, static_cast<opxy::u32>(b) * 1024u / 3675u, true}' + audio_argument
    source = (template.replace('@NS@', m.definition['id']).replace('@BLOCKS@', '400')
              .replace('@CHANNELS@', '2' if m.definition['resources'].get('stereoOutput') else '1')
              .replace('@AUDIO_INCLUDE@', '\n#include <opxy/audio_transport.hpp>' if audio else '')
              .replace('@AUDIO_STORAGE@', audio_storage).replace('@AUDIO_ARGUMENT@', audio_argument)
              .replace('@POSITIONS@', ', '.join(str(v) for values in positions for v in values))
              .replace('@COUNTS@', ', '.join(map(str, counts)))
              .replace('@POSITION_COUNT@', str(sum(counts)))
              .replace('@DEFAULTS@', ', '.join(map(str, defaults)))
              .replace('@WORDS@', '16' if shift else '8')
              .replace('@BUFFER_STORAGE@', buffer_storage).replace('@BUFFER@', buffer_argument)
              .replace('@TRANSPORT@', transport_argument))
    folder = Path(scratch) / ('cpu-' + m.id)
    folder.mkdir(parents=True, exist_ok=True)
    (folder / 'bench.cpp').write_text(source, encoding='utf-8')
    binary = folder / ('bench.exe' if os.name == 'nt' else 'bench')
    from .parameters import paths
    includes = [ROOT / 'sdk/include', *local_platform.headers(m.root), *paths(folder, m.definition, m.kind), m.root, *(m.root / extra for extra in m.includes)]
    from . import machine_modules
    from .native import own_unit_defines
    command = [host_cxx, PORTABLE_STD, '-O2', *own_unit_defines(m), *('-I' + str(path) for path in includes),
               *map(str, machine_modules.sources(m)),
               str(folder / 'bench.cpp'), *(str(m.root / s) for s in m.sources), '-o', str(binary)]
    result = subprocess.run(command, capture_output=True, text=True, timeout=600, creationflags=NO_WINDOW)
    require(result.returncode == 0, f'{m.id}: the CPU estimate does not compile:\n{result.stdout}{result.stderr}')
    result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=600, creationflags=NO_WINDOW)
    require(result.returncode == 0, f'{m.id}: the CPU estimate failed:\n{result.stdout}{result.stderr}')
    return float(result.stdout.strip())


def summary(m, host_cxx, scratch):
    if m.kind == 'player':
        return 'CPU: note-player transforms are not covered by the audio-render estimator.'
    """One line for sdk.py test: the machine's estimated Blackfin instructions per block,
    with the limits to stay under and Open-XY's core machines for scale."""
    try:
        own = block_cost(m, host_cxx, scratch)
        if own is None:
            if m.kind == 'drum':
                return f'CPU: drum model timing needs device measurement ({GUIDE})'
            return f'CPU: not estimated for sample engines; keep render_sample light ({GUIDE})'
        cost = round(own / reference_cost(host_cxx, scratch) * REFERENCE_INSTRUCTIONS, -2)
    except (ValueError, OSError, subprocess.SubprocessError) as error:
        # Advice only: a benchmark that cannot build or run never fails the machine's checks.
        return f'CPU: not estimated ({str(error).splitlines()[0]}); --no-cpu skips it ({GUIDE})'
    aim, most = LIMITS[m.kind]
    unit = 'voice' if m.kind == 'synth' else 'effect'
    line = (f'CPU estimate (host-timed; not measured on the device): {m.name} about {cost:,.0f} Blackfin instructions '
            f'per {unit} block at its heaviest setting. Aim for at most {aim:,}; for scale, {EXAMPLES[m.kind]}')
    if cost > most:
        article = 'a voice' if unit == 'voice' else 'an effect'
        return line + (f'. Above {most:,}: {article} this heavy may drop audio with several notes or tracks. '
                       f'Look for division and per-sample work that could be per block ({GUIDE})')
    if cost > aim:
        return line + f'. Above the aim: make it lighter where you can ({GUIDE})'
    return line + f' ({GUIDE})'
