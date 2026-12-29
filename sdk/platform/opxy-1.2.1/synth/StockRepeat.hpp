/// @file
/// @brief Per-voice repeat scheduler. Audio only, one serialized renderer at a time.
#pragma once
#include <opxy/synth/StockDrumline.hpp>
namespace {
using opxy::i32;
using opxy::u32;
using opxy::stock_drumline::Voice;
/// Tempo loop (M2 knob 1's third setting). Stock re-hits a looping voice (render
/// 11a07482..11a075fc, mode 3) once both its level words, +0x08 and +0x40, are below
/// about -30 dB (0x8404d524); for the shaker (family 3) +0x0c must also be full.
/// Render takes the family and mode from the model word: (word >> 8) * 66 >> 23,
/// divided by 6. The tempo loop plays mode 0, so stock never re-hits, and restarts
/// the hit itself at the tempo division nearest that natural repeat time, timed
/// from the last hit. Until the hit reaches -30 dB the time is the last one
/// measured for the same sound, else estimated from its fall since its peak.
const u32 kLevelWordA = 0x08 / 4;
/// Second envelope level index.
const u32 kLevelWordB = 0x40 / 4;
/// Shaker readiness word.
const u32 kShakerWord = 0x0c / 4;
/// Stock shaker family.
const u32 kShaker = 3;
/// Q31 threshold for a natural repeat.
const i32 kLoopLevel = 0x040b7803;
/// Repeat times measured for recent sounds, so a new note of a sound already heard
/// repeats at its time from the first hit. Audio renders one voice at a time.
struct Measured {
    /// Patch identity and measured duration in samples.
    u32 sound;
    /// Measured duration in samples.
    u32 samples;
};
/// Recent measurements shared by the serialized audio thread.
Measured measuredSounds[8];
/// Circular replacement index.
u32 measuredNext;
/// Find a recent duration for this sound.
/// @param sound Identity of the patch and any per-hit offsets.
/// @return Measured duration in samples or zero for a miss.
u32 recall(u32 sound)
{
    for (u32 i = 0; i < 8; ++i) {
        if (measuredSounds[i].samples && measuredSounds[i].sound == sound) {
            return measuredSounds[i].samples;
        }
    }
    return 0;
}
/// Record a measured crossing for future hits of this sound.
/// @param sound Identity of the patch and any per-hit offsets.
/// @param samples Whole samples at 44.1 kHz.
void remember(u32 sound, u32 samples)
{
    for (u32 i = 0; i < 8; ++i) {
        if (measuredSounds[i].sound == sound) {
            measuredSounds[i].samples = samples;
            return;
        }
    }
    measuredSounds[measuredNext] = Measured{sound, samples};
    measuredNext = (measuredNext + 1) & 7;
}

/// log2 of a positive level, Q8: the top bit's place, and the mantissa m (0..1)
/// bent toward the curve by m + 0.346 m (1 - m), within 0.01 (a straight mantissa
/// is out by up to 0.09, which put a -30 dB crossing several percent early).
/// @param level Nonnegative Q31 amplitude.
/// @return Base-two logarithm in Q8 or zero for nonpositive input.
i32 log2Q8(i32 level)
{
    if (level <= 0) {
        return 0;
    }
    const u32 x = static_cast<u32>(level);
    // A positive level's top bit: 30 less its redundant sign bits, one instruction
    // on Blackfin rather than a search whose length depends on the level.
#if defined(__bfin__)
    i32 signBits;
    __asm__("%0.L = SIGNBITS %1; %0 = %0.L (Z);" : "=d"(signBits) : "d"(level));
    const i32 n = 30 - signBits;
#else
    i32 n = 30;
    while (!(x >> n)) {
        --n;
    }
#endif
    const u32 m = (x << (31 - n)) >> 15 & 0xffff; // Q16
    const u32 bend =
        ((m * (0x10000 - m)) >> 16) * 89 >> 16; // 0.346 m (1 - m), Q8 (89 / 256 = 0.348)
    return n * 256 + static_cast<i32>((m >> 8) + bend);
}
/// log2Q8(kLoopLevel), the loop's level, worked out once (tests/fixtures check it).
const i32 kFloorLevel = 6658;

/// What sync works out from the tempo alone, kept until the tempo changes, so a block
/// divides only when it does: each division's period (divisionPeriod) and key mode's
/// bound (keyBound), each worked out when first asked for. Audio renders one voice at
/// a time and every voice plays at the project's one tempo.
struct TempoCache {
    /// Tempo in tenths of a BPM, validity mask, bound and Q8 sample periods.
    u32 bpmX10;
    /// Valid division and bound bit mask.
    u32 valid;
    /// Key boundary in Q8 samples.
    u32 bound;
    /// Period in Q8 samples.
    u32 period[opxy::stock_drumline::tempoDivisions];
};
/// Project tempo and lazy division cache.
TempoCache tempoCache;
/// High bit marks the cached key threshold as current.
const u32 kBoundValid = 1u << 31;
/// Invalidate cached durations when the project tempo changes.
/// @param bpmX10 Project tempo in tenths of a BPM.
void tempoFor(u32 bpmX10)
{
    if (tempoCache.bpmX10 != bpmX10) {
        tempoCache.bpmX10 = bpmX10;
        tempoCache.valid = 0;
    }
}
/// Compute a division duration once per tempo.
/// @param index Zero-based division index below tempoDivisions.
/// @param bpmX10 Project tempo in tenths of a BPM.
/// @return Duration in Q8 samples.
u32 periodOf(u32 index, u32 bpmX10)
{
    tempoFor(bpmX10);
    if (!(tempoCache.valid >> index & 1)) {
        tempoCache.period[index] = opxy::stock_drumline::divisionPeriod(index, bpmX10);
        tempoCache.valid |= 1u << index;
    }
    return tempoCache.period[index];
}
/// Compute the key-sync boundary once per tempo.
/// @param bpmX10 Project tempo in tenths of a BPM.
/// @return Key boundary in Q8 samples.
u32 boundOf(u32 bpmX10)
{
    tempoFor(bpmX10);
    if (!(tempoCache.valid & kBoundValid)) {
        tempoCache.bound = opxy::stock_drumline::keyBound(bpmX10);
        tempoCache.valid |= kBoundValid;
    }
    return tempoCache.bound;
}
/// The played key's own period (keyPeriod, a long division), kept for recent pitch
/// steps in a table every voice shares, so a note starting on a key heard before
/// (any voice, any track) reuses it: a pattern's notes starting together don't
/// each divide. keyPeriod is never 0, so 0 marks an empty entry.
struct KeyPeriod {
    /// Key phase step and corresponding Q8 sample period.
    u32 increment;
    /// Period in Q8 samples.
    u32 period;
};
/// Direct-mapped cache for the most recent pitches.
KeyPeriod keyPeriods[64];
/// Look up or replace the period for a phase step.
/// @param increment Phase per sample, 2^32 units per cycle.
/// @return Key period in Q8 samples.
u32 periodFor(u32 increment)
{
    KeyPeriod& entry =
        keyPeriods[(increment ^ increment >> 6 ^ increment >> 12 ^ increment >> 18) & 63];
    if (entry.increment != increment || !entry.period) {
        entry.increment = increment;
        entry.period = opxy::stock_drumline::keyPeriod(increment);
    }
    return entry.period;
}

/// Voice::natural while the loop isn't synced: the next synced block restarts.
/// A marker, not a time: natural otherwise holds the hit's measured fall (samples,
/// under 2^21), so it can't be mistaken for one.
const u32 kEntering = 0xffffffffu;
/// Clear all per-note timing and delay state on reuse.
/// @param voice Per-note state owned by the audio callback.
void restartTempo(Voice* voice)
{
    voice->clock = voice->struck = 0;
    voice->note = 0;
    // A recycled voice must not carry another key's division or random measurement.
    voice->division = voice->measured = voice->exact = voice->sound = 0;
    voice->peakAt = 0;
    voice->peakLevel = voice->lastLevel = 0;
    voice->natural = 0;
    voice->delay = voice->priorDelay = voice->fresh = 0;
}

/// Project the level crossing using one integer division for whole and fractional blocks.
/// @param level Current log2 Q8 level above kFloorLevel.
/// @param peak Peak log2 Q8 level at least 64 above level.
/// @param blocks Blocks since the peak, clamped to 32767.
/// @return Remaining samples at the observed slope.
inline u32 remainingSamples(i32 level, i32 peak, u32 blocks)
{
    const u32 n = static_cast<u32>(level - kFloorLevel) * (blocks ? blocks : 1);
    const u32 d = static_cast<u32>(peak - level);
    static_assert((8192u - kFloorLevel) * 32767u <= (0xffffffffu >> 6), "Q8 range");
    return opxy::stock_drumline::quotient(n << 6, d);
}

/// After a block of a synced hit: where in the next block its restart lands
/// (samples, Q8), or -1 for none yet.
///
/// Its repeat time is the one it falls to -30 dB at, measured on stock's clock (the
/// hit restarts there at a block's start and is heard `delay` later). The first hit
/// of a key plays until that is measured; later ones restart before it if their
/// division is shorter, and then carry the time on from their fall (`exact` stays
/// for a measured time while the sound is unchanged; a changed sound keeps the
/// last time and corrects it, rather than stopping to measure).
///
/// It repeats every tempo division nearest that time or, shorter than 1/64, as a
/// tone: the played key's pitch (`increment`: its phase step a sample, 2^32 a
/// cycle) in its longest octave under 1/64, an octave up for each octave shorter
/// that time is, no shorter than a block.
/// Each repeat is timed from the last, as the free loop's are, and never earlier
/// than the end of the block just rendered; every gap between divisions is a whole
/// division.
/// `knownSound`: the sound is the same on every hit (random off), so its measured time is
/// looked up in, and kept to, the table of recent sounds.
/// @param voice Per-note state owned by the audio callback.
/// @param bpmX10 Project tempo in tenths of a BPM.
/// @param sound Identity of the patch and any per-hit offsets.
/// @param knownSound True for a repeatable patch without per-hit variation.
/// @param family Stock model family index.
/// @param increment Phase per sample, 2^32 units per cycle.
/// @return Restart offset in Q8 samples, or -1 for no restart.
i32 tempoRehit(Voice* voice, u32 bpmX10, u32 sound, bool knownSound, u32 family, u32 increment)
{
    if (sound != voice->sound) {
        voice->sound = sound;
        voice->exact = 0;
        if (const u32 known = knownSound ? recall(sound) : 0) {
            voice->measured = known;
            voice->exact = 1;
        }
    }
    voice->clock += static_cast<u32>(opxy::block_frames) << 8;
    const u32 now = voice->clock; // the next block's start
    // Just synced, the hit playing started under the free loop or one-shot, when
    // this clock wasn't running, so its start is unknown: restart it at the next
    // block, as a note does, and measure from there.
    if (voice->natural == kEntering) {
        voice->struck = now;
        voice->peakLevel = voice->lastLevel = 0;
        voice->peakAt = 0;
        voice->natural = 0;
        return 0;
    }
    if (static_cast<i32>(now - voice->struck) <= 0) {
        return -1; // times wrap: compare differences
    }
    const u32 heard = (now - voice->struck) >> 8;   // samples of the hit heard by then
    const u32 played = heard + (voice->delay >> 8); // on stock's clock: whole blocks
    const i32 a = static_cast<i32>(voice->words[kLevelWordA]);
    const i32 b = static_cast<i32>(voice->words[kLevelWordB]);
    const i32 level = a > b ? a : b;
    const i32 lg = log2Q8(level);
    const i32 floorLevel = kFloorLevel;
    const i32 before = voice->lastLevel;
    if (lg > voice->peakLevel) {
        voice->peakLevel = lg;
        voice->peakAt = played;
    }
    // Its fall since its peak carried on to the loop's level, once it has fallen a
    // quarter of an octave: the time it should reach that level (samples), or 0.
    // Measured from the peak, so a slow fall still moves the level by whole steps
    // (32-bit: Q8 levels are under 8192, blocks since the peak held under 2^15).
    u32 projected = 0;
    // Neither a measured time nor a completed fall consumes this estimate.
    if (!voice->exact && !voice->natural && voice->peakLevel - lg >= 64 && lg > floorLevel &&
        played > voice->peakAt) {
        u32 blocks = (played - voice->peakAt) >> 6;
        if (blocks > 32767) {
            blocks = 32767;
        }
        projected = played + remainingSamples(lg, voice->peakLevel, blocks);
    }
    voice->lastLevel = lg;
    // Fallen to the loop's level once it has risen above it: a hit still rising
    // from silence at its start has not yet sounded.
    // A hit never seen above it that is already falling (or silent) a block on has
    // died within its first block: its time is a block, the shortest restart.
    const bool withinBlock =
        voice->peakLevel <= floorLevel && played >= 128 && (lg < before || level <= 0);
    if (!voice->natural && level < kLoopLevel && (voice->peakLevel > floorLevel || withinBlock) &&
        (family != kShaker || voice->words[kShakerWord] == 0x7fffffffu)) {
        // It crossed during this block: where, from its level at either end (log2,
        // so a steady fall is a straight line). Within 16 samples of the time last
        // measured for this sound it is the same time: keeping that stops a hit
        // near a bound alternating between two repeats.
        u32 into = 32; // samples into the block, if its level then is unknown
        if (before > floorLevel && before > lg) {
            into = opxy::stock_drumline::quotient(static_cast<u32>(before - floorLevel) * 64,
                                                  static_cast<u32>(before - lg));
        }
        if (into > 64) {
            into = 64;
        }
        const u32 at = withinBlock ? 64 : (played > 64 ? played - 64 : 0) + into;
        const u32 last = voice->measured;
        voice->natural = at ? at : 1;
        if (!(voice->exact && voice->natural + 16 >= last && voice->natural <= last + 16)) {
            voice->measured = voice->natural;
        }
        voice->exact = 1;
        if (knownSound) {
            remember(sound, voice->measured);
        }
    }
    u32 expected = voice->measured;
    // A sound not yet heard: until it reaches -30 dB, the time its fall projects.
    if (!expected) {
        expected = projected;
    }
    if (!expected) {
        return -1;
    }
    if (expected > (1u << 21) - 1) {
        expected = (1u << 21) - 1; // about 47 seconds
    }
    // The time in 16ths of a tick, before its division (ticks16Product): compared
    // against bounds scaled to match, with no divide.
    const u32 product = opxy::stock_drumline::ticks16Product(expected, bpmX10);
    u32 length; // the repeat's length, samples, Q8
    bool note = false;
    u32 nearest = 0;
    if (opxy::stock_drumline::ticks16Below(product, opxy::stock_drumline::noteSyncBound)) {
        // Short of 1/64 the repeats sound as a tone: the played key's own pitch
        // (`increment`: transpose, detune and every other pitch change included)
        // in its longest octave under 1/64, an octave up for each octave shorter
        // the knob's time is. The step follows the time alone, the same for every key.
        const u32 bound = boundOf(bpmX10);
        voice->note = opxy::stock_drumline::keyStep(
            expected < (1u << 16) ? expected << 8 : (1u << 24) - 1, bound, voice->note);
        length = opxy::stock_drumline::octavePeriod(
            opxy::stock_drumline::keyRoot(periodFor(increment), bound), voice->note);
        note = true;
    } else {
        voice->note = 0;
        nearest = opxy::stock_drumline::nearestDivisionProduct(product, voice->division);
        length = periodOf(nearest, bpmX10);
    }
    if (!length) {
        return -1;
    }
    // Timed from the last hit, as the free loop's repeats are, so turning the knob
    // changes the next gap and nothing else. Should that time have passed (the
    // length just shortened), a division's gap stays a real length: the next
    // division up that hasn't passed; a tone restarts at once, as the free loop
    // does, one short cycle being less heard than a missing one.
    u32 due = voice->struck + length;
    if (static_cast<i32>(due - now) < 0) {
        const u32 elapsed = now - voice->struck;
        if (note) {
            due = now;
        } else {
            u32 k = nearest;
            while (k + 1 < opxy::stock_drumline::tempoDivisions && periodOf(k, bpmX10) < elapsed) {
                ++k;
            }
            length = periodOf(k, bpmX10);
            due = voice->struck +
                  (length < elapsed
                       ? opxy::stock_drumline::quotient(elapsed + length - 1, length) * length
                       : length);
        }
    }
    if (due - now >= static_cast<u32>(opxy::block_frames) << 8) {
        return -1;
    }
    // Restarting before it fell to -30 dB: carry its time on from its fall in the
    // last block, unless measured for this sound.
    if (!voice->natural && !voice->exact && projected) {
        voice->measured = projected < (1u << 21) ? projected : (1u << 21) - 1;
    }
    voice->struck = due;
    voice->peakLevel = voice->lastLevel = 0;
    voice->peakAt = 0;
    voice->natural = 0;
    if (!note) {
        voice->division = nearest + 1;
    }
    return static_cast<i32>(due - now); // Q8
}

} // namespace
