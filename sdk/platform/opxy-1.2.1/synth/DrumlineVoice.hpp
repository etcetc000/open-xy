/// @file
/// @brief Private voice implementation for the Drum Synth extension on OS 1.2.1.
//
// The SDK binds the device's renderer only for Drum Synth. Its host tests
// use silent callbacks and exercise pitch, repeat and release calculations.
#pragma once
#include <opxy/hardware/AudioFormat.hpp>
#include <opxy/math/Q31.hpp>

namespace drumsynth {
using opxy::i32;
using opxy::u32;
/// Values sampled for one synced block. No pointers into the renderer.
struct Hit {
    /// Tempo in tenths of a BPM.
    u32 bpmX10;
    /// Model selection as rendered.
    u32 model;
    /// First adjustable model parameter.
    i32 control3;
    /// Second adjustable model parameter.
    i32 control4;
    /// Attack and length affect the natural repeat interval.
    i32 attack;
    /// Length offset from M2.
    i32 length;
    /// Per-hit variation amount.
    i32 random;
    /// The four random draws for this hit, used only with variation enabled.
    u32 offsets[4];
    /// Higher of the two envelope levels.
    i32 level;
    /// Whether this model can restart now.
    bool ready;
    /// Last phase increment in the block.
    u32 increment;
};

/// Per-note storage shared with the extension. The firmware object and slot stay private.
struct Playback {
    /// Progress from key-up to silence, Q31.
    i32 release;
    /// Blocks of the quiet hold played since key-up.
    i32 hold;
    /// Sequence number of this gate release.
    u32 releaseOrder;
    /// Synced loop. Times are samples, Q8, wrapping (`clock` at the end of the last
    /// block, `struck` when the hit now sounding began to be heard);
    /// the hit's peak level and its level at the end of the last block (log2, Q8);
    /// when it fell to the loop's level (samples into the hit, 0 not yet); the
    /// division it last repeated at (index plus one, 0 none); its repeat time
    /// (samples, 0 not yet known), `exact` once measured for the sound named by
    /// `sound` (a sum of the patch and envelope words it depends on), else carried
    /// on from each hit's fall.
    u32 clock;
    /// Audible hit start in Q8 samples.
    u32 struck;
    /// Peak and last sample levels in log2 Q8.
    i32 peakLevel;
    /// Previous block level in log2 Q8.
    i32 lastLevel;
    /// Peak position in samples since the hit.
    u32 peakAt;
    /// Crossing time, previous division, measured duration, validity and patch identity.
    u32 natural;
    /// Prior division plus one, or zero.
    u32 division;
    /// Measured repeat time in samples.
    u32 measured;
    /// Nonzero for a confirmed measurement.
    u32 exact;
    /// Identity of the patch used for this measurement.
    u32 sound;
    /// Last key-sync step, zero when unset.
    u32 note;
    /// A restart lands on its exact sample, fractions included: the hit's output is
    /// delayed by `delay` samples (Q8, under a block), `priorDelay` that of the
    /// stream `pending` holds (the block rendered before this one); `fresh` while
    /// that stream is the hit just restarted from.
    u32 delay;
    /// Previous stream delay in Q8 samples.
    u32 priorDelay;
    /// Nonzero on the first block after a repeat.
    u32 fresh;
    /// Previous block of undelayed output, Q31.
    i32 pending[64];
};

/// Find the most significant bit of a positive amplitude.
/// @param level Positive Q31 amplitude.
/// @return Zero-based index of its highest set bit.
inline i32 topBit(i32 level)
{
#if defined(__bfin__)
    i32 signBits;
    __asm__("%0.L = SIGNBITS %1; %0 = %0.L (Z);" : "=d"(signBits) : "d"(level));
    return 30 - signBits;
#else
    const auto x = static_cast<u32>(level);
    i32 n = 30;
    while (n > 0 && !(x >> n)) {
        --n;
    }
    return n;
#endif
}
} // namespace drumsynth

namespace opxy {
namespace stock_drumline {

/// Number of words in the stock renderer object on OS 1.2.1.
constexpr u32 kObjectWords = 140;
/// Inclusive first Q31 control position for free retriggering.
constexpr i32 kLoopStart = 0x2aaaaaab;
/// Inclusive first Q31 control position for synced retriggering.
constexpr i32 kTempoStart = 0x55555555;

/// Stock's model families, in stock order: kick, snare, hihat, shaker, clap,
/// congas, fm, fm slap, pitch, tambourine, resonator.
const u32 models = 11;

/// Stock's voice object and the extension playback state in a single aligned slot.
struct Voice {
    /// Stock renderer state on OS 1.2.1, in aligned words.
    u32 words[kObjectWords];
    /// Nonzero while the note is held.
    u32 held;
    /// Owner slot captured on the first render.
    void* slot;
    /// Owner identity checked before changing the envelope.
    const void* handle;
    /// Timing and envelope state owned by the extension.
    drumsynth::Playback playback;
};

/// The track's first envelope word, M2's knob 1: three choices, by thirds of its
/// range, as stock's editor steps them (bucket centres 1/6, 1/2, 5/6): one-shot;
/// loop, a held note re-hitting; and tempoLoop, looping at the tempo division
/// nearest the hit's own repeat time.
const i32 loopChoices = 3;
/// Centre of the synced choice in Q31.
const i32 tempoLoop = 0x6aaaaaaa;
/// Test either repeat mode.
/// @param word M2 mode in Q31.
/// @return True for free or synced repeats.
inline bool looping(i32 word)
{
    return word >= kLoopStart;
}
/// Test the top third of the mode control.
/// @param word M2 mode in Q31.
/// @return True for synced repeats only.
inline bool tempoSynced(i32 word)
{
    return word >= kTempoStart;
}

/// One voice's sound, set at every render. The four controls are the
/// model's own (stock's per-model param 1..4: the first is its pitch or colour,
/// the second its length); random scales stock's per-hit variation. Controls and
/// random are Q31 0..max; stock clamps each to the model's range.
struct Patch {
    /// Stock family index, below models.
    u32 model;
    /// Per-hit variation amount, nonnegative Q31.
    i32 random;
    /// Four model controls in stock order, nonnegative Q31.
    i32 controls[4];
    /// Leave the first control (pitch) unchanged by random variation.
    bool keepPitch;
    /// Q30 factor applied by tunePitch(), with unity at 1 << 30.
    i32 tuning;
};

/// GUI only. Resolve a model-specific title for M1 and LFO destinations.
/// @param model Stock family index below models.
/// @param control Zero-based model control, 0 to 3.
/// @return Stock title, or null if unavailable.
const char* controlName(u32 model, u32 control);
/// Read a selected-track word including any active step lock. GUI only.
/// @param index Zero-based control slot, 0 to 7.
/// @return Current value, or zero if unavailable.
i32 selectedWord(u32 index);
/// Prepares the voice; call once from initialize, whose voice storage the SDK
/// guarantees zeroed (the device binding relies on that and doesn't clear it again). A
/// voice that is not constructed, or whose construction stock did not confirm,
/// renders silence.
/// @param voice Per-note state owned by the audio callback.
void construct(Voice& voice);
/// Starts a hit: stock's note start for this voice. The first render supplies its patch.
/// @param voice Per-note state owned by the audio callback.
void start(Voice& voice);
/// The voice is given up (the extension's destroy): a note it still holds open in
/// stock's slot ends there, so a note that lost its voice to another doesn't keep
/// its slot. Call it from destroy.
/// @param voice Per-note state owned by the audio callback.
void end(Voice& voice);
/// The note's key went up: looping stops and the gate fades the hit out.
/// @param voice Per-note state owned by the audio callback.
void noteOff(Voice& voice);
/// One mono block into output (block_frames Q31 samples, at stock's drumline
/// level). parameters and increments are the synth render's own: pitch follows
/// the played note, scaled by the patch's tuning, with middle C (C4) at the
/// model's own tuning when that is unity.
/// @param voice Per-note state owned by the audio callback.
/// @param patch Current model and tuning.
/// @param output One block of mono Q31 samples.
/// @param parameters Live synth and envelope words through index 11.
/// @param increments Phase increments for this block.
void render(Voice& voice, const Patch& patch, i32* output, const i32* parameters,
            const u32* increments);

} // namespace stock_drumline
} // namespace opxy

#include "DrumlineTarget.hpp"
