/// @file

// The drum-kit controls' audio side (SDK 1.23; trackEnvelope's ADSR SDK 1.44;
// DrumKitControls.hpp), which a kit's voice adapter (drum_voice.cpp.in) calls at
// fixed points of every note. A kit
// declaring none of them gets DrumKitVoice<0, ...> and an empty DrumKitState: every
// call is an empty inline function, so its adapter compiles to the code it had
// before. The functions are internal to each adapter's translation unit (an unnamed
// namespace), so two kits never share a definition.
#pragma once
#include <opxy/types.hpp>
#include <opxy/q31.hpp>
#include "DrumKitControls.hpp"
#include "../runtime/StockSymbol.hpp"

// Set by the drum renderer's hook just before a voice renders (DrumAmpEnvelope.cpp):
// that voice has had its note-off. Read only by an ampEnvelope or trackEnvelope kit's adapter.
/// @return Linker-supplied address for per-hit drum synthesis.
extern "C" volatile unsigned char sdk_drum_released __asm__("sdk_drum_released");

namespace opxy { namespace platform {
// A note's amp envelope (ampEnvelope), as stock's drum sampler keeps one: its gain
// (Q31), the blocks since its first render, the blocks it holds (~0: to the end),
// its attack's and fade's per-frame steps (from its key's values, read on its first
// render), whether it has started and whether it is fading out. A trackEnvelope note
// keeps its level, whether it has started, its ADSR stage (kAdsr*) and whether a note-off
// waits for the first block's attack (pending) alone.
/// Per-hit gain and envelope state applied during voice rendering.
struct DrumAmp {
    /// Gain word in the current rendering stage.
    i32 level;
    u32 blocks, /**< Elapsed audio quanta since the start of this operation. */
        hold; /**< Remaining hold interval before the next transition. */
    i32 rise, /**< Attack contribution to the pad envelope. */
        fall; /**< Decay contribution to the pad envelope. */
    u8 started, /**< Start of the current hit. */
        fading, /**< Whether this voice is being faded out. */
        stage, /**< Current phase of the pad envelope. */
        pending; /**< Work submitted but not yet consumed. */
};
// A voice's state for the controls: fresh, 1 until the note's first render, or 2
// while a note that cut its pad's sounding voice waits out that voice's fade
// (ampEnvelope with chokeSameKey); volume_gain, the pad gain its last block ended on
// (Q27; 0 before its first); jitter, its random offsets of the eight controls.
/// Runtime kit selection and per-key controls.
template <u32 Controls> struct DrumKitState {
    /// New entry allocated during the current pass.
    u32 fresh;
    /// Playback multiplier after applying the stock volume curve.
    i32 volume_gain;
    /// Fixed storage for jitter in per-hit drum synthesis.
    i8 jitter[8];
    /// Stock envelope or gain captured for the current hit.
    DrumAmp amp;
};
/// Runtime kit selection and per-key controls.
template <> struct DrumKitState<0> {};

namespace {

// Stock's drum sampler step tables, read in place (11a07dea..e56, 11a07e1c..e60).
// The first is also stock's synth ADSR attack table (8d50e358), by attack >> 24.
/// Stock's drum sampler step tables, read in place (11a07dea..e56, 11a07e1c..e60).
OPXY_STOCK_AT(kStockAttackSteps, 8404650c);
/// Attack increments indexed by the high byte of the attack parameter.
const i32* const kKitAttackSteps = reinterpret_cast<const i32*>(kStockAttackSteps.pointer());
/// Profile constant for kit fade steps in per-hit drum synthesis.
OPXY_STOCK_AT(kStockFadeSteps, 840512e4);
/// Fade increments for a drum hit.
const i32* const kKitFadeSteps = reinterpret_cast<const i32*>(kStockFadeSteps.pointer());
/// Stock's synth ADSR decay table (8d50e358, 0x8404670c): each entry a per-frame factor, decay by decay >>
///     24, release mirrored by 127 - (release >> 24).
OPXY_STOCK_AT(kStockDecaySteps, 8404670c);
/// Per-frame multipliers for decay and release.
const i32* const kKitDecaySteps = reinterpret_cast<const i32*>(kStockDecaySteps.pointer());
// A trackEnvelope note's stages, as stock's stepper numbers its own: attack, decay,
// sustain, release, and done (silent, the voice freed).
const u8 kAdsrAttack = 1, /**< Profile constant for ADSR attack in per-hit drum synthesis. */
    kAdsrDecay = 2, /**< Profile constant for ADSR decay in per-hit drum synthesis. */
    kAdsrSustain = 3, /**< Profile constant for ADSR sustain in per-hit drum synthesis. */
    kAdsrRelease = 4, /**< Profile constant for ADSR release in per-hit drum synthesis. */
    kAdsrDone = 5; /**< Profile constant for ADSR done in per-hit drum synthesis. */

/// One sounding drum hit, including its pending retrigger and release history.
template <u32 Controls, bool Choke> struct DrumKitVoice {
    /// Persistent bookkeeping for this instance.
    typedef DrumKitState<Controls> State;
    static const bool volume = (Controls & kKitVolume) != 0, /**< Per-voice gain applied to the hit. */
        random = (Controls & kKitRandom) != 0, /**< Local generator state for this voice. */
                      amp = (Controls & kKitAmp) != 0, /**< Stock envelope or gain captured for the current hit. */
                          track = (Controls & kKitTrack) != 0; /**< Stock track index for this operation. */
    // With ampEnvelope a same-key cut lands between blocks: the cut voice fades over
    // one block (64 frames, 1.45 ms; the fade's Q31 step is 1 << 25) and the note that
    // cut it starts with the next block, so the two never render in the same block.
    // Every other kit's cut fades over 128 frames under the new note.
    /// With ampEnvelope a same-key cut lands between blocks: the cut voice fades over one block (64 frames,
    ///     1.45 ms; the fade's Q31 step is 1 << 25) and the note that cut it starts with the next block, so
    ///     the two never render in the same block.
    static const bool defer = Choke && amp;
    /// Attenuation applied when another pad chokes the hit.
    static const u32 choke_shift = defer ? 25 : 24;

    /// @brief The SDK's own generator (xorshift32), audio side only.
    /// @return Draw in the representation used by per-hit drum synthesis.
    static u32 draw() {
        static u32 noise = 0x9e3779b9u;
        noise ^= noise << 13;
        noise ^= noise >> 17;
        noise ^= noise << 5;
        return noise;
    }
    /// @brief A note's start; cut: it cut a voice still sounding its pad.
    /// @param s Live state used by per-hit drum synthesis.
    /// @param cut Enable the cut path for this call.
    static void start(State& s, bool cut) {
        s.fresh = defer && cut ? 2 : random || defer ? 1 : 0;
        s.volume_gain = 0;
        s.amp = DrumAmp();
    }
    /// @brief Before a render: 0 to render; 1 to render silence (a note waiting out its pad's cut voice), 2
    ///     to render silence and free the voice (cut itself while waiting, fading, it never sounds).
    /// @param s Live state used by per-hit drum synthesis.
    /// @param fading Enable the fading path for this call.
    /// @return Waiting with an explicit zero fallback.
    static u32 waiting(State& s, bool fading) {
        if (!defer || s.fresh < 2) return 0;
        s.fresh = 1;
        return fading ? 2 : 1;
    }
    /// @brief The note's first render: its random offsets, drawn from its key's random (a key the kit has
    ///     marked; any other plays without one).
    /// @param s Live state used by per-hit drum synthesis.
    /// @param region Playback bounds for the assigned sample.
    static void first(State& s, const i32* region) {
        if (!s.fresh) return;
        s.fresh = 0;
        if (!random) return;
        const i32 word = region && drum_marked_q31(region[0]) ? region[kDrumPadPayload] : 0;
        const i32 depth = word <= 0 ? 0 : ((word >> 16) * kKitRandomReach) >> 15;
        for (u32 i = 0; i < 8; ++i)
            s.jitter[i] = static_cast<i8>((static_cast<i32>(static_cast<i16>(draw() >> 16)) * depth) >> 15);
    }
    /// @brief Unpack the current record for per-hit drum synthesis.
    /// @param words Contiguous words in firmware order.
    /// @param model Sound assigned to the selected key.
    /// @param controls Current parameter bank.
    /// @param codec Read-only drum codec borrowed for this call.
    /// @return Whether the unpack check succeeded.
    static bool unpack(const i32* words, u8* model, u8* controls, const DrumCodec& codec) {
        return amp ? kit_amp_unpack(words, model, controls, codec) : drum_unpack(words, model, controls, codec);
    }
    /// @brief The values the note plays: its offsets added, after the track's.
    /// @param s Read-only state borrowed for this call.
    /// @param values Words in slot order.
    static void played(const State& s, u8* values) {
        if (!random) return;
        for (u32 i = 0; i < 8; ++i) {
            const i32 value = static_cast<i32>(values[i]) + s.jitter[i];
            values[i] = static_cast<u8>(value < 0 ? 0 : value > 127 ? 127 : value);
        }
    }
    /// @brief A step table's index for a word, as the drum sampler computes it: 0..63.
    /// @param word 32-bit field in firmware order.
    /// @return Zero-based slot for this operation.
    static u32 amp_index(i32 word) {
        const i32 rest = 0x7fffffff - (word < 0 ? 0 : word);
        return static_cast<u32>(0x7fffffff - q31::multiply(q31::multiply(rest, rest), 0x7fffffff)) >> 25;
    }
    /// @brief The note's envelope from its key's values (payload words 2..4: attack, hold and decay; the
    ///     start, where a sample would begin, has no use without one), or the kit's defaults for a key the
    ///     kit has not marked or a value it has not stored.
    /// @param e Live drum amp used by per-hit drum synthesis.
    /// @param region Playback bounds for the assigned sample.
    /// @param defaults Borrowed defaults for this call.
    static void amp_draw(DrumAmp& e, const i32* region, const i32* defaults) {
        const bool keyed = region && drum_marked_q31(region[0]);
        const i32 attack = keyed ? kit_amp(region[2], defaults[1]) : defaults[1];
        const i32 hold = keyed ? kit_amp(region[3], defaults[2]) : defaults[2];
        const i32 decay = keyed ? kit_amp(region[4], defaults[3]) : defaults[3];
        const u32 rise = amp_index(attack);
        e.started = 1;
        e.level = rise ? 0 : 0x7fffffff;
        e.rise = kKitAttackSteps[rise];
        e.fall = -kKitFadeSteps[amp_index(decay)];
        // Hold: the fade-out begins hold x 2 s (1378 blocks) after the attack has reached
        // full scale; at full, never.
        e.hold = hold < 0x7fff0000 ? (static_cast<u32>(hold < 0 ? 0 : hold) >> 16) * 1378u >> 15 : ~0u;
    }
    /// @brief A per-frame step as stock's stepper takes it from a block's change: over 64 frames, rounded
    ///     toward zero.
    /// @param change Edit relative to the previous value.
    /// @return The encoded result `change < 0 ? -((-change) >> 6) : change >> 6`.
    static i32 per_frame(i32 change) { return change < 0 ? -((-change) >> 6) : change >> 6; }
    /// @brief A per-frame factor over a block (64 frames): six squarings, as stock's.
    /// @param factor Multiplier in the calling routine's fixed-point scale.
    /// @return Per block in the representation used by per-hit drum synthesis.
    static i32 per_block(i32 factor) {
        for (u32 i = 0; i < 6; ++i) factor = q31::multiply(factor, factor);
        return factor;
    }
    /// @brief Resolve top for per-hit drum synthesis.
    /// @param word 32-bit field in firmware order.
    /// @return Top in the representation used by per-hit drum synthesis.
    static u32 top(i32 word) { return static_cast<u32>(word < 0 ? 0 : word) >> 24; }
    // trackEnvelope: the note's per-frame step this block, from the track's words 8..11
    // (attack, decay, sustain, release; M2's synth ADSR page), as stock's synth stepper
    // (8d50e358) computes it: an attack rising by its table's step to full scale (from
    // 0x7eb851ec on, the decay), a decay falling geometrically toward the sustain level
    // until within 0x147ae14 of it, a sustain closing a quarter of the way each block, a
    // release falling geometrically to 0x10624d, where the note is done. A note-off
    // releases from any stage (as stock's 8d50e110 does), except at the release's lowest
    // setting (release >> 24 == 0, the page's longest): there the note plays out, as a
    // kit's hits did without the envelope. A negative sustain (the page never writes one)
    // is taken as 0, so no change below reaches -2^31, which per_frame could not negate.
    /// @brief Resolve ADSR for per-hit drum synthesis.
    /// @param e Live drum amp used by per-hit drum synthesis.
    /// @param words Contiguous words in firmware order.
    /// @param released Enable the released path for this call.
    /// @return ADSR with an explicit zero fallback.
    static i32 adsr(DrumAmp& e, const i32* words, bool released) {
        const i32 sustain = words[2] < 0 ? 0 : words[2];
        if (!e.started) {
            e.started = 1;
            e.level = 0;
            e.stage = kAdsrAttack;
            e.pending = 0;
        }
        if ((released || e.pending) && e.stage < kAdsrRelease && top(words[3])) {
            // A note-off before the note has sounded (one as short as its first render, which
            // stock flags at once): the first block's attack plays, then the release.
            if (e.stage == kAdsrAttack && e.level == 0) e.pending = 1;
            else { e.stage = kAdsrRelease; e.pending = 0; }
        }
        if (e.stage == kAdsrAttack) {
            // Attack 0 is full at once (stock's table holds full scale there; taken as such,
            // as the ampEnvelope path takes its own attack 0).
            if (e.level < 0x7eb851ec) return top(words[0]) ? kKitAttackSteps[top(words[0])] : 0x7fffffff;
            e.stage = kAdsrDecay;
        }
        if (e.stage == kAdsrDecay) {
            const i32 off = q31::add(e.level, -sustain);
            if (off > 0x147ae14 || off < -0x147ae14) {
                const i32 floor = kKitDecaySteps[1], factor = kKitDecaySteps[top(words[1])];
                const i32 target = q31::add(sustain, q31::multiply(off, per_block(factor > floor ? factor : floor)));
                return per_frame(q31::add(target, -e.level));
            }
            e.stage = kAdsrSustain;
        }
        if (e.stage == kAdsrSustain) {
            // A sustain at silence: once the level is there too the note is done and freed,
            // as a release would leave it, so a held note at a sustain at or near 0 holds no voice.
            if (sustain <= 0x10624d && e.level <= 0x10624d) e.stage = kAdsrDone;
            else return per_frame(q31::add(sustain, -e.level) >> 2);
        }
        if (e.stage == kAdsrRelease) {
            if (e.level > 0x10624d) {
                // At least one unit a frame, so the release always reaches its floor and frees.
                const i32 step = per_frame(q31::add(q31::multiply(e.level, per_block(kKitDecaySteps[127 - top(words[3])])), -e.level));
                return step < 0 ? step : -1;
            }
            e.stage = kAdsrDone;
        }
        e.level = 0;
        return 0;
    }
    // A block's last level, from its first and 63 more of the same saturating step, for a
    // first at or above 0x7fff0000 (the only one adsr_shape keeps it for). The sums move one
    // way, so they saturate at most once and stay there: one exact add, saturated once. Within
    // 0x10000 of full scale, a step beyond +-0x10000 takes 63 steps past full scale or below
    // 0x7fff0000 alike, so it is held there and the product fits.
    /// @brief A block's last level, from its first and 63 more of the same saturating step, for a first at
    ///     or above 0x7fff0000 (the only one adsr_shape keeps it for).
    /// @param first Endpoint of the selected range.
    /// @param step Position within the current pattern.
    /// @return Block last in the representation used by per-hit drum synthesis.
    static i32 block_last(i32 first, i32 step) {
        static_assert(block_frames == 64, "A block's last level is its first and 63 more steps");
        const i32 held = step > 0x10000 ? 0x10000 : step < -0x10000 ? -0x10000 : step;
        return q31::add(first, held * 63);
    }
    // trackEnvelope's amplitude pass: each frame's product with the gain vector times
    // the level, which then steps. A block whose every frame is at or above 0x7fff0000
    // (a held full sustain, the kit's default) is left to the adapter's own pass, so a
    // kit at its defaults plays exactly as it did without the envelope.
    /// @brief TrackEnvelope's amplitude pass: each frame's product with the gain vector times the level,
    ///     which then steps.
    /// @param s Live state used by per-hit drum synthesis.
    /// @param output Caller-owned destination.
    /// @param amplitude Borrowed amplitude for this call.
    /// @param words Contiguous words in firmware order.
    /// @param released Enable the released path for this call.
    /// @return False if `off > -64 && off < 64` or a subsequent check fails.
    static bool adsr_shape(State& s, i32* output, const i32* amplitude, const i32* words, bool released) {
        DrumAmp& e = s.amp;
        // That held full sustain, with no note-off to take, steps by 0 (adsr's sustain
        // stage): the level stays and the block is the adapter's, without the stepper.
        if (e.stage == kAdsrSustain && e.level >= 0x7fff0000 && !((released || e.pending) && top(words[3]))) {
            const i32 off = q31::add(words[2], -e.level) >> 2;
            if (off > -64 && off < 64) return false;
        }
        const i32 step = adsr(e, words, released);
        const i32 first = q31::add(e.level, step);
        if (e.stage == kAdsrDone) {
            e.level = 0;
            for (u32 i = 0; i < block_frames; ++i) output[i] = 0;
            return true;
        }
        if (first >= 0x7fff0000) {
            const i32 last = block_last(first, step);
            if (last >= 0x7fff0000) {
                e.level = last;
                return false;
            }
        }
        i32 level = e.level;
        for (u32 i = 0; i < block_frames; ++i) {
            level = q31::add(level, step);
            if (level < 0) level = 0;
            output[i] = q31::multiply(q31::multiply(output[i], amplitude[i]), level);
        }
        e.level = level;
        return true;
    }
    // The amplitude pass: false leaves it to the adapter's own. With trackEnvelope, the
    // track's ADSR (adsr_shape; `words`, the track's words 8..11). With ampEnvelope, in
    // a block the envelope shapes (attack not over, or fading out), each frame's
    // product with the gain vector times the level, which then steps, staying at or
    // above zero; the fade begins at the hold point, counted once the attack is over (so
    // a hold of 0 still lets the attack finish), or at the note-off. The note-off is
    // the hook's for this voice's render (DrumAmpEnvelope.cpp), taken and cleared here
    // so no later render reads it.
    /// @brief The amplitude pass: false leaves it to the adapter's own.
    /// @param s Live state used by per-hit drum synthesis.
    /// @param output Caller-owned destination.
    /// @param amplitude Borrowed amplitude for this call.
    /// @param region Playback bounds for the assigned sample.
    /// @param defaults Borrowed defaults for this call.
    /// @param words Contiguous words in firmware order.
    /// @return False if `!amp` or a subsequent check fails.
    static bool shape(State& s, i32* output, const i32* amplitude, const i32* region, const i32* defaults,
                      const i32* words) {
        if (track) {
            const bool released = sdk_drum_released;
            sdk_drum_released = 0;
            return adsr_shape(s, output, amplitude, words, released);
        }
        if (!amp) return false;
        DrumAmp& e = s.amp;
        if (!e.started) amp_draw(e, region, defaults);
        const bool released = sdk_drum_released;
        sdk_drum_released = 0;
        const bool full = e.level == 0x7fffffff;
        if (released || (full && e.blocks >= e.hold)) e.fading = 1;
        else if (full && e.blocks < 0xffffffffu) ++e.blocks;
        const i32 step = e.fading ? e.fall : e.level == 0x7fffffff ? 0 : e.rise;
        if (!step) return false;
        i32 level = e.level;
        for (u32 i = 0; i < block_frames; ++i) {
            output[i] = q31::multiply(q31::multiply(output[i], amplitude[i]), level);
            level = q31::add(level, step);
            if (level < 0) level = 0;
        }
        e.level = level;
        return true;
    }
    /// @brief Q31 x Q27 is the sample over 16: scaled back by 16, saturating.
    /// @param sample Assigned source material.
    /// @param gain Level multiplier in the current processing format.
    /// @return Pad scale in the representation used by per-hit drum synthesis.
    static i32 pad_scale(i32 sample, i32 gain) {
        const i32 scaled = q31::multiply(sample, gain);
        return scaled > 0x07ffffff ? 0x7fffffff : scaled < -0x08000000 ? static_cast<i32>(0x80000000u)
                                                                       : static_cast<i32>(static_cast<u32>(scaled) << 4);
    }
    // After the amplitude: true when the note's envelope has faded it to silence, to be
    // freed once this block is mixed. With padVolume, the key's gain (payload word 7,
    // Q27; a key the kit has not marked plays at 0 dB), ramped over the block from the
    // gain the last block ended on so a turn while a note sounds does not click; the
    // note's first block starts at its gain, a gain the last block also ended on scales
    // the block directly, and unity leaves it untouched. Above unity the product
    // saturates.
    /// @brief After the amplitude: true when the note's envelope has faded it to silence, to be freed once
    ///     this block is mixed.
    /// @param s Live state used by per-hit drum synthesis.
    /// @param output Caller-owned destination.
    /// @param region Playback bounds for the assigned sample.
    /// @return False if `!volume` or a subsequent check fails.
    static bool after(State& s, i32* output, const i32* region) {
        if (amp && s.amp.fading && !s.amp.level) return true;
        if (track && s.amp.stage == kAdsrDone) return true;
        if (!volume) return false;
        const i32 unity = kDrumUnityGain;
        const i32 word = region && drum_marked_q31(region[0]) ? region[kDrumGainWord] : unity;
        const i32 target = word < 0 ? 0 : word;
        const i32 from = s.volume_gain ? s.volume_gain : target;
        s.volume_gain = target ? target : 1;   // 0 marks a note's first block; a silent key stays silent
        if (from == unity && target == unity) return false;
        if (from == target) {
            for (u32 i = 0; i < block_frames; ++i) output[i] = pad_scale(output[i], target);
            return false;
        }
        static_assert(block_frames == 64, "The gain ramp divides by 64 frames");
        const i32 slope = (target - from) >> 6;
        i32 gain = from;
        for (u32 i = 0; i < block_frames; ++i) {
            gain += slope;
            output[i] = pad_scale(output[i], i + 1 == block_frames ? target : gain);
        }
        return false;
    }
    /// @brief A note that has not rendered yet (or still waits out its pad's cut voice) is active, and its
    ///     engine is not asked whether it has finished.
    /// @param s Read-only state borrowed for this call.
    /// @return True when `(random || defer) && s.fresh`.
    static bool unsounded(const State& s) { return (random || defer) && s.fresh; }
};
/// A kit without the controls: nothing.
template <bool Choke> struct DrumKitVoice<0, Choke> {
    /// Persistent bookkeeping for this instance.
    typedef DrumKitState<0> State;
    /// Attenuation applied when another pad chokes the hit.
    static const u32 choke_shift = 24;
    /// @brief Beginning of the active interval.
    static void start(State&, bool) {}
    /// @brief Resolve waiting for per-hit drum synthesis.
    /// @return The fixed value `0` in this implementation.
    static u32 waiting(State&, bool) { return 0; }
    /// @brief Handle first during per-hit drum synthesis.
    static void first(State&, const i32*) {}
    /// @brief Unpack the current record for per-hit drum synthesis.
    /// @param words Contiguous words in firmware order.
    /// @param model Sound assigned to the selected key.
    /// @param controls Current parameter bank.
    /// @param codec Read-only drum codec borrowed for this call.
    /// @return True when `drum_unpack(words, model, controls, codec)`.
    static bool unpack(const i32* words, u8* model, u8* controls, const DrumCodec& codec) {
        return drum_unpack(words, model, controls, codec);
    }
    /// @brief Handle played during per-hit drum synthesis.
    static void played(const State&, u8*) {}
    /// @brief Check the shape condition for per-hit drum synthesis.
    /// @return Always false in this implementation.
    static bool shape(State&, i32*, const i32*, const i32*, const i32*, const i32*) { return false; }
    /// @brief Check the after condition for per-hit drum synthesis.
    /// @return Always false in this implementation.
    static bool after(State&, i32*, const i32*) { return false; }
    /// @brief Check the unsounded condition for per-hit drum synthesis.
    /// @return Always false in this implementation.
    static bool unsounded(const State&) { return false; }
};
}}}
