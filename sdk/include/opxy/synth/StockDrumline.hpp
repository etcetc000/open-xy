/// @file
/// @brief Experimental Drumline voices for built-in synths on OS 1.2.1.
//
// The machine owns each drumline voice and its whole patch; the user's own
// stock OS renders it. The SDK only calls stock's drumline code at fixed,
// profile-pinned addresses in the firmware the build patches: no stock code or
// data is part of a machine or of this SDK. Host builds (machine tests, the
// browser preview and the CPU estimate) have no firmware: voices there are
// silent and cost nothing, so judge sound and CPU on the device.
#pragma once
#include <opxy/hardware/AudioFormat.hpp>
#include <opxy/math/Q31.hpp>

namespace opxy {
namespace stock_drumline {

/// Number of words in the stock renderer object on OS 1.2.1.
constexpr u32 kObjectWords = 140;
/// Inclusive first Q31 control position for free retriggering.
constexpr i32 kLoopStart = 0x2aaaaaab;
/// Inclusive first Q31 control position for synced retriggering.
constexpr i32 kTempoStart = 0x55555555;
/// Samples per 96th of a beat multiplied by the tempo in tenths of a BPM.
constexpr u32 kTickSamples = 275625u;
/// Scaled divisor for converting eight-sample steps to sixteenths of a tick.
constexpr u32 kTickDivisor = 2153u;
/// Highest set bit before doubling a positive Q31 pitch word.
constexpr i32 kHalfMaximum = 0x3fffffff;
/// Highest bit index of an unsigned 32-bit dividend.
constexpr int kWordTopBit = 31;
/// Highest bit index of a Q16 fraction.
constexpr int kFractionTopBit = 15;
/// Bound the octave code before shifting a Q8 sample duration.
constexpr u32 kOctaveCount = 24;
/// Add 1/32 to the 1/16 hysteresis at a key-sync threshold.
constexpr u32 kMarginShift = 5;

/// Stock's model families, in stock order: kick, snare, hihat, shaker, clap,
/// congas, fm, fm slap, pitch, tambourine, resonator.
const u32 models = 11;

/// Stock's voice object and the binding's note state, opaque. Put it in the
/// machine's Voice, word aligned.
struct Voice {
    /// Stock renderer state on OS 1.2.1, in aligned words.
    u32 words[kObjectWords];
    /// Nonzero while the note is held.
    u32 held;
    /// Owner slot captured on the first render.
    void* slot;
    /// Owner identity checked before changing the envelope.
    const void* handle;
    /// Progress from key-up to silence, Q31.
    i32 release;
    /// blocks of the quiet hold played since key-up (releaseHoldBlocks)
    i32 hold; // blocks of the quiet hold played since key-up (releaseHoldBlocks)
    /// which gate release this was (the binding's count of them)
    u32 releaseOrder; // which gate release this was (the binding's count of them)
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
    /// when it peaked (samples into the hit, stock's clock)
    u32 peakAt; // when it peaked (samples into the hit, stock's clock)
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
    /// key mode's step it last repeated at (keyStep's code, 0 none)
    u32 note; // key mode's step it last repeated at (keyStep's code, 0 none)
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

/// The tempo loop's divisions, in 96ths of a quarter note: the arp's 1/64 to 1/4
/// with triplets, then on to 4 bars so a long hit snaps rather than is cut short.
const u32 tempoDivisions = 15;
/// Number of ticks per division at 96 PPQN.
const u16 divisionTicks[tempoDivisions] = {6,  8,   12,  16,  24,  32,  48,  64,
                                           96, 128, 192, 256, 384, 768, 1536};
/// Where one division gives way to the next: their geometric mean, in 16ths of a tick.
const u16 divisionBounds[tempoDivisions - 1] = {111,  157,  222,  314,  443,  627,  887,
                                                1254, 1774, 2508, 3547, 5017, 8689, 17378};
/// The division (index) nearest a repeat time in 16ths of a tick. The one it
/// repeated at last (index plus one, 0 none) holds until the time is a 16th past
/// either of its own bounds, so a hit near a bound doesn't alternate; other bounds
/// stay where they are.
/// @param ticks16 Repeat time in sixteenths of a tick.
/// @param previous Last division plus one, or zero for no selection.
/// @return Index in divisionTicks.
inline u32 nearestDivision(u32 ticks16, u32 previous)
{
    u32 k = 0;
    while (k + 1 < tempoDivisions) {
        u32 bound = divisionBounds[k];
        if (previous && previous - 1 == k) {
            bound += bound / 16; // just above it
        } else if (previous && previous - 1 == k + 1) {
            bound -= bound / 16; // just below it
        }
        if (ticks16 <= bound) {
            break;
        }
        ++k;
    }
    return k;
}
/// n / d, rounded down; 0 for d 0. Long division a bit at a time, always 32 steps,
/// each choosing its remainder without a branch, so its cost doesn't depend on n or d.
/// @param n Unsigned numerator.
/// @param d Unsigned divisor.
/// @return Integer quotient, or zero for a zero divisor.
inline u32 quotient(u32 n, u32 d)
{
    if (!d) {
        return 0;
    }
    u32 q = 0;
    u32 r = 0;
    for (int bit = kWordTopBit; bit >= 0; --bit) {
        r = r << 1 | (n >> bit & 1);
        const u32 fits = r >= d;
        r -= d & (0u - fits);
        q = q << 1 | fits;
    }
    return q;
}
/// A division's length in samples at 44.1 kHz and bpmX10 tenths of a BPM:
/// 44100 * 60 * 10 / 96 = 275625 samples per tick at 1 BPM x10.
/// @param index Zero-based division index below tempoDivisions.
/// @param bpmX10 Project tempo in tenths of a BPM.
/// @return Whole samples, or zero for a zero tempo.
inline u32 divisionSamples(u32 index, u32 bpmX10)
{
    return quotient(divisionTicks[index] * kTickSamples, bpmX10);
}
/// The same with its fraction: samples, Q8, so repeats don't drift from the tempo.
/// @param index Zero-based division index below tempoDivisions.
/// @param bpmX10 Project tempo in tenths of a BPM.
/// @return Duration in Q8 samples, or zero for a zero tempo.
inline u32 divisionPeriod(u32 index, u32 bpmX10)
{
    if (!bpmX10) {
        return 0;
    }
    const u32 n = divisionTicks[index] * kTickSamples;
    const u32 whole = quotient(n, bpmX10);
    return whole << 8 | quotient((n - whole * bpmX10) << 8, bpmX10);
}
/// Repeat times shorter than this (16ths of a tick: between 1/64 and 1/96) snap to
/// the played key instead: its longest octave under 1/64, an octave up for each
/// octave shorter the time is, so the tone follows the keys.
const u32 noteSyncBound = 78;
/// The synth path's phase step a sample at C4 (2^32 a cycle, 44.1 kHz).
const u32 c4Increment = 25480119;
/// n / d (both under 2^31), Q16: whole part above, fraction below.
/// @param n Unsigned numerator.
/// @param d Unsigned divisor.
/// @return Ratio in Q16, unity for a zero divisor.
inline u32 ratioQ16(u32 n, u32 d)
{
    if (!d) {
        return 1u << 16;
    }
    const u32 whole = quotient(n, d);
    u32 rest = n - whole * d;
    u32 fraction = 0;
    for (int bit = kFractionTopBit; bit >= 0; --bit) {
        rest <<= 1;
        if (rest >= d) {
            rest -= d;
            fraction |= 1u << bit;
        }
    }
    return whole << 16 | fraction;
}
/// x * r for r from ratioQ16 (x under 2^24, r's whole part under 2^7).
/// @param x Input value.
/// @param r Unsigned Q16 scale factor.
/// @return Scaled value.
inline u32 scaleQ16(u32 x, u32 r)
{
    return x * (r >> 16) +
           static_cast<u32>(q31::multiply(static_cast<i32>(x),
                                          static_cast<i32>((r & 0xffff) << kFractionTopBit)));
}
/// The played key's own period (samples at 44.1 kHz, Q8) from its phase step a
/// sample (2^32 a cycle): C4's, 2^40 / c4Increment, moved by the key's interval.
const u32 c4Period = 43151;
/// Estimate a key period from its phase increment.
/// @param increment Phase per sample, 2^32 units per cycle.
/// @return One cycle in Q8 samples.
inline u32 keyPeriod(u32 increment)
{
    const u32 key =
        increment >= (c4Increment >> 6) && increment < (1u << 30) ? increment : c4Increment;
    return scaleQ16(c4Period, ratioQ16(c4Increment, key)); // keys over C-2: under 2^22
}
/// Key mode: 1/64's bound at the tempo (samples, Q8); the key's longest octave
/// under it, "key"; the knob's step, an octave up for each octave its time is under
/// the bound (keyOctave the first, by time alone, so every key takes the same step;
/// at least a block for every key); and the step's period for the key.
const u32 keyOctave = 64;
/// Convert the key-sync threshold to a sample period.
/// @param bpmX10 Project tempo in tenths of a BPM.
/// @return Boundary in Q8 samples.
inline u32 keyBound(u32 bpmX10)
{
    return bpmX10 ? quotient(noteSyncBound * kTickSamples * 16u, bpmX10) : 0;
}
/// Choose the lowest playable octave below the key-sync limit.
/// @param key Played period in Q8 samples.
/// @param bound Key-sync boundary in Q8 samples.
/// @return Base octave period in Q8 samples.
inline u32 keyRoot(u32 key, u32 bound)
{
    if (!key || !bound) {
        return 0;
    }
    u32 period = key;
    while (period >= bound) {
        period >>= 1;
    }
    while ((period << 1) < bound) {
        period <<= 1;
    }
    return period;
}
/// Select an octave with hysteresis at each boundary.
/// @param target Desired repeat period in Q8 samples.
/// @param bound Key-sync boundary in Q8 samples.
/// @param previous Last octave code, or zero.
/// @return Octave code, or zero without a valid target and boundary.
inline u32 keyStep(u32 target, u32 bound, u32 previous)
{
    if (!target || !bound) {
        return 0;
    }
    if (previous >= keyOctave && previous - keyOctave < kOctaveCount) {
        const u32 hi = bound >> (previous - keyOctave);
        const u32 lo = hi >> 1; // 2^(1/8): 1.0905
        if (target <= hi + (hi >> 4) + (hi >> kMarginShift) &&
            target + (target >> 4) + (target >> kMarginShift) >= lo &&
            (previous == keyOctave || (hi >> 1) >= (64u << 8))) {
            return previous;
        }
    }
    u32 code = keyOctave;
    u32 edge = bound;
    while (target <= (edge >> 1) && (edge >> 2) >= (64u << 8)) {
        edge >>= 1;
        ++code;
    }
    return code;
}
/// Move a base period up by the encoded octaves.
/// @param root Base period in Q8 samples.
/// @param code Octave code from keyStep.
/// @return Shifted period in Q8 samples.
inline u32 octavePeriod(u32 root, u32 code)
{
    return code >= keyOctave && code - keyOctave < kOctaveCount ? root >> (code - keyOctave) : root;
}
/// A repeat time in samples (under 2^21), in 16ths of a tick: samples * bpmX10 * 16
/// / 275625, taken as (samples / 8) * bpmX10 / 2153 to stay within 32 bits.
/// @param samples Whole samples at 44.1 kHz.
/// @param bpmX10 Project tempo in tenths of a BPM.
/// @return Repeat time in sixteenths of a tick.
inline u32 samplesToTicks16(u32 samples, u32 bpmX10)
{
    return quotient((samples >> 3) * bpmX10, kTickDivisor);
}
/// The same without the divide, for comparing: samplesToTicks16 is
/// ticks16Product / 2153 rounded down, so it is at most a bound exactly when the
/// product is under (bound + 1) * 2153 (bounds here are under 2^15).
/// @param samples Whole samples at 44.1 kHz.
/// @param bpmX10 Project tempo in tenths of a BPM.
/// @return Product for use with the division comparison helpers.
inline u32 ticks16Product(u32 samples, u32 bpmX10)
{
    return (samples >> 3) * bpmX10;
}
/// Compare against an inclusive tick threshold without division.
/// @param product Scaled duration from ticks16Product.
/// @param bound Threshold in sixteenths of a tick.
/// @return True at or below the threshold.
inline bool ticks16AtMost(u32 product, u32 bound)
{
    return product < (bound + 1) * kTickDivisor;
}
/// Compare against an exclusive tick threshold without division.
/// @param product Scaled duration from ticks16Product.
/// @param bound Threshold in sixteenths of a tick.
/// @return True below the threshold.
inline bool ticks16Below(u32 product, u32 bound)
{
    return product < bound * kTickDivisor;
}
/// nearestDivision(samplesToTicks16(samples, bpmX10), previous), from the product.
/// @param product Scaled duration from ticks16Product.
/// @param previous Last division plus one, or zero for no selection.
/// @return Index in divisionTicks.
inline u32 nearestDivisionProduct(u32 product, u32 previous)
{
    u32 k = 0;
    while (k + 1 < tempoDivisions) {
        u32 bound = divisionBounds[k];
        if (previous && previous - 1 == k) {
            bound += bound / 16; // just above it
        } else if (previous && previous - 1 == k + 1) {
            bound -= bound / 16; // just below it
        }
        if (ticks16AtMost(product, bound)) {
            break;
        }
        ++k;
    }
    return k;
}
/// A synced loop's sound, for its repeat time: the model word, the model's two own
/// controls (patch words 3 and 4), attack and length. Random varies each hit's
/// controls by the draws `hit` (stock's per-hit words, one per control) scaled by
/// `random`, so with random on these count too and each hit is a sound of its own:
/// a time measured for one hit is never kept for the next, nor for the sound once
/// random is off again. With random off the draws change nothing and are left out.
/// @param modelWord Encoded stock family and mode.
/// @param control3 Third model control in Q31.
/// @param control4 Fourth model control in Q31.
/// @param attack Attack word in Q31.
/// @param length Length word in Q31.
/// @param random Per-hit variation in Q31.
/// @param hit Four per-hit offsets, read only when random is enabled.
/// @return Cache key for matching repeat measurements.
inline u32 loopSound(u32 modelWord, i32 control3, i32 control4, i32 attack, i32 length, i32 random,
                     const u32* hit)
{
    // Axis changes at half scale used to cancel each other in a plain XOR.
    // Rotate between fields so each control contributes at a different bit position.
    const auto add = [](u32 value, u32 field) {
        constexpr u32 kRotation = 7;
        return ((value << kRotation) | (value >> (32 - kRotation))) ^ field;
    };
    u32 sound = add(modelWord, static_cast<u32>(control3));
    sound = add(sound, static_cast<u32>(control4));
    sound = add(sound, static_cast<u32>(attack));
    sound = add(sound, static_cast<u32>(length));
    if (random > 0) {
        sound = add(sound, static_cast<u32>(random));
        for (u32 i = 0; i < 4; ++i) {
            sound = add(sound, hit[i]);
        }
    }
    return sound;
}
/// The gate's release once the key is up: one smooth ramp from full level to silence,
/// whose length the gate word sets. fadeStep is how far the ramp moves each sample
/// (Q31, a whole ramp being full scale): 0 releases nothing, so a hit rings out; it
/// grows with gate cubed, to a 10 ms ramp at the top (80 ms at half, 640 ms at a
/// quarter), so the whole knob is usable.
const i32 fastestFade = 0x004a4dc9; // Q31 1/441: 10 ms at 44.1 kHz
/// Convert the gate control to a cubic release rate.
/// @param gate Release speed control in Q31.
/// @return Progress per sample in Q31, zero for an open gate.
inline i32 fadeStep(i32 gate)
{
    if (gate <= 0) {
        return 0;
    }
    return q31::multiply(q31::multiply(q31::multiply(gate, gate), gate), fastestFade);
}
/// The level at a point of the ramp (Q31, 0 at key-up to full at its end): the
/// smoothstep 1 - 3p^2 + 2p^3, written (1-p)^2 (1+2p). It leaves full level and
/// reaches exactly 0 with no slope at either end, so neither the start of a short
/// release nor its end steps; a hit whose ramp is through has ended.
const i32 released = 0x7fffffff;
/// Evaluate the smooth release curve.
/// @param p Progress through the release in Q31.
/// @return Remaining gain in Q31.
inline i32 releaseLevel(i32 p)
{
    if (p <= 0) {
        return released;
    }
    if (p >= released) {
        return 0;
    }
    const i32 rest = q31::multiply(released - p, released - p);
    return rest + 2 * q31::multiply(p, rest);
}
/// The quiet hold. A loud hit stopped quickly leaves the OP-XY a pop: its output
/// switches off about 0.2 s after the sound falls silent and drops what the hit's low
/// end left there (stock drumline's gate pops the same way). So from the first block
/// of its release (key-up, or later if gate was 0 then) a gated note also plays a quiet
/// tone at the Nyquist frequency (+level, -level, every other sample: 22 kHz,
/// inaudible, no DC) and stays open until the tone ends, 1.25 s on, by when that is
/// gone. The tone fades in and out over releaseHoldFade blocks: switched on or off
/// at once, the OP-XY's analog output clicks.
/// The OP-XY's output switches off only when everything it plays is silent, so only
/// the latest gated release needs to hold: one released before it fades its hold
/// out at once (the latest one's hold outlasts it), and a stack of notes keeps one
/// voice open, not all of them.
const i32 releaseHoldBlocks = 861; // 1.25 s from the release's first block
/// 93 ms (blocks; a power of two)
const i32 releaseHoldFade = 64; // 93 ms (blocks; a power of two)
/// -80 dB (Q31) at the voice
const i32 releaseHoldLevel = 214748; // -80 dB (Q31) at the voice

/// One voice's sound, set at every render. The four controls are the
/// model's own (stock's per-model param 1..4: the first is its pitch or colour,
/// the second its length); random scales stock's per-hit variation. Controls and
/// random are Q31 0..max; stock clamps each to the model's range.
struct Patch {
    /// 0..models-1
    u32 model; // 0..models-1
    /// Per-hit variation amount, nonnegative Q31.
    i32 random;
    /// Four model controls in stock order, nonnegative Q31.
    i32 controls[4];
    /// true: random leaves the first control (pitch) alone
    bool keepPitch; // true: random leaves the first control (pitch) alone
    /// Q30 factor on the played pitch (1 << 30 leaves it), applied by tuned()
    i32 tuning; // Q30 factor on the played pitch (1 << 30 leaves it), applied by tuned()
};
/// A pitch increment scaled by a Q30 factor, saturating: how render applies
/// Patch::tuning to each sample's increment.
/// @param increment Phase per sample, 2^32 units per cycle.
/// @param factorQ30 Nonnegative tuning ratio in Q30.
/// @return Phase step after saturation.
inline u32 tuned(u32 increment, i32 factorQ30)
{
    const i32 half = q31::multiply(static_cast<i32>(increment), factorQ30);
    return half > kHalfMaximum ? 0x7fffffffu : static_cast<u32>(half) << 1;
}

/// GUI only: the name stock drumline gives a model's control (stock models
/// 0..models-1 in stock order, controls 0..3), or null; and the selected track's
/// word at index (0..7 its controls) as its pages show it, a held step's lock
/// included, for a machine's parameter_title(index): a
/// drumline-voice synth defines `const char* parameter_title(opxy::u32 index)`,
/// returning the title a parameter shows on the engine page and the LFO's
/// destinations, or null for its declared label.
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
/// The voice is given up (the machine's destroy): a note it still holds open in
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

#include <opxy/detail/target/StockDrumline.hpp>
