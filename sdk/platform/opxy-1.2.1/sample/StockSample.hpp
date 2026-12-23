/// @file

// Stock OS 1.2.1 sample layouts: the sample object the allocator publishes,
// the pad record the GUI edits, the region record audio reads, and how the SDK
// keeps machine settings in them. Every raw sample offset lives here.
#pragma once
#include <opxy/sample_engine.hpp>

namespace opxy { namespace platform {
// Sample object fields read by stock render: +0 and +0x30 must be nonzero,
// +8 signed 16-bit PCM, +0x30 frames (< 2^20), +0x38 rate, byte +0x3c layout.
namespace sample_object {
const u32 kData = 8, /**< Profile constant for data in sample voice playback. */
    kFrames = 0x30, /**< Profile layout value for frames in sample voice playback. */
    kRate = 0x38, /**< Profile layout value for rate in sample voice playback. */
    kStereo = 0x3c; /**< Profile layout value for stereo in sample voice playback. */
}
/// @brief Call the firmware implementation of sample view through the current profile.
/// @param opaque Borrowed opaque for this call.
/// @return Computed sample view for this operation.
inline SampleView stock_sample_view(const void* opaque) {
    SampleView view{nullptr, 0, 0, 1};
    const unsigned char* object = static_cast<const unsigned char*>(opaque);
    if (!object || !*reinterpret_cast<const u32*>(object)) return view;
    const i16* data = *reinterpret_cast<const i16* const*>(object + sample_object::kData);
    const u32 frames = *reinterpret_cast<const u32*>(object + sample_object::kFrames);
    const u32 rate = *reinterpret_cast<const u32*>(object + sample_object::kRate);
    if (!data || frames == 0 || frames >= (1u << 20) || rate < 8000 || rate > 192000) return view;
    return SampleView{data, frames, rate, object[sample_object::kStereo] ? 2u : 1u};
}

// The most frames a file can load: the sample object's ceiling, which the
// long_samples service raises stock's 882,000 to (tooling/stock_limits.py).
// The bridge receives the count stock loaded, so it holds either way.
/// The most frames a file can load: the sample object's ceiling, which the long_samples service raises
///     stock's 882,000 to (tooling/stock_limits.py).
const u32 kLoaderFrames = (1u << 20) - 1;

// The 32-byte pad record the GUI edits (from stock 8d58926c): words, then bytes.
namespace pad_record {
const u32 kFrames = 0, /**< Profile constant for frames in sample voice playback. */
    kStart = 1, /**< Profile constant for start in sample voice playback. */
    kEnd = 2; /**< Profile constant for end in sample voice playback. */  // outer markers
const u32 kLoopStart = 3, /**< Profile constant for loop start in sample voice playback. */
    kLoopEnd = 4; /**< Profile constant for loop end in sample voice playback. */       // inner loop markers
/// Stock fade word; carries SDK pad settings.
const u32 kFade = 5;
const u32 kRoot = 24, /**< Profile constant for root in sample voice playback. */
    kMode = 27, /**< Profile constant for mode in sample voice playback. */
    kFine = 28, /**< Profile constant for fine in sample voice playback. */
    kLevel = 29, /**< Profile constant for level in sample voice playback. */
    kFlags = 31; /**< Profile constant for flags in sample voice playback. */  // byte offsets; kLevel signed, -30..+20
/// Play mode in kMode; stock owns the top two bits.
const u32 kModeBits = 63;
/// In kFlags.
const u32 kReverse = 1;
}
// The 32-byte region record audio reads for the playing voice (words).
namespace audio_region {
const u32 kStart = 0, /**< Profile constant for start in sample voice playback. */
    kLoopStart = 1, /**< Profile constant for loop start in sample voice playback. */
    kLoopEnd = 2, /**< Profile constant for loop end in sample voice playback. */
    kEnd = 3, /**< Profile constant for end in sample voice playback. */
    kFlags = 4; /**< Profile constant for flags in sample voice playback. */
/// Inverse frequency, Q16.
const u32 kTuning = 5;
/// Stock fade word; carries SDK pad settings.
const u32 kFade = 6;
/// Unsigned Q27.
const u32 kLevel = 7;
const u32 kReverse = 1, /**< Profile constant for reverse in sample voice playback. */
    kOuterOnly = 4; /**< Profile constant for outer only in sample voice playback. */  // in kFlags
}
static_assert(pad_record::kFade * 4 + 4 <= pad_record::kRoot && pad_record::kFlags < 32 &&
              audio_region::kLevel < 8, "Stock sample records are 32 bytes, words before bytes");

/// @brief Resolve pad word for sample voice playback.
/// @param raw Representation supplied by the stock adapter.
/// @param index Zero-based position in the selected table.
/// @return Pad word in the representation used by sample voice playback.
inline u32 pad_word(const void* raw, u32 index) { return static_cast<const u32*>(raw)[index]; }
/// @brief Resolve pad byte for sample voice playback.
/// @param raw Representation supplied by the stock adapter.
/// @param offset Displacement relative to the supplied base.
/// @return Computed unsigned char for this operation.
inline unsigned char pad_byte(const void* raw, u32 offset) { return static_cast<const unsigned char*>(raw)[offset]; }

/// Pad settings as a tagged, float-round-trippable payload in the stock nonnegative fade word: stock
///     converts it through binary32 on project save.
struct SavedSettings {
    PadSettings value; /**< Word associated with the selected slot. */
    bool saved; /**< State preserved across replacement of the active selection. */
};
/// @brief Resolve sample settings for sample voice playback.
/// @param word 32-bit field in firmware order.
/// @return Computed saved settings for this operation.
inline SavedSettings sample_settings(u32 word) {
    const bool legacy = (word & 0xff80007fu) == 0x5a800000u;
    const bool extended = (word & 0xfe00007fu) == 0x5c000000u;
    return SavedSettings{legacy ? (word >> 7) & 65535u : extended ? (word >> 7) & 262143u : 0,
                         legacy || extended};
}
/// @brief Resolve sample store settings for sample voice playback.
/// @param value Source value in the caller's representation.
/// @return Sample store settings in the representation used by sample voice playback.
inline u32 sample_store_settings(PadSettings value) {
    // Retain the original representation for existing 16-bit machines. Both
    // tags are positive integers with seven zero low bits: binary32 is exact.
    return value <= 65535u ? 0x5a800000u | (value << 7) :
                            0x5c000000u | ((value & 262143u) << 7);
}
/// @brief Resolve saved settings for sample voice playback.
/// @param raw Representation supplied by the stock adapter.
/// @return Computed saved settings for this operation.
inline SavedSettings saved_settings(const void* raw) { return sample_settings(pad_word(raw, pad_record::kFade)); }
/// @brief Handle store pad settings during sample voice playback.
/// @param raw Representation supplied by the stock adapter.
/// @param value Source value in the caller's representation.
inline void store_pad_settings(void* raw, PadSettings value) {
    static_cast<u32*>(raw)[pad_record::kFade] = sample_store_settings(value);
}
// Keep only pad controls across a file replacement. The new initializer still
// owns duration, outer/inner trims, canonical key and serialized settings.
/// Keep only pad controls across a file replacement.
struct SampleReplacement {
    /// Configuration retained for the current selection.
    u32 settings;
    unsigned char root, /**< Reference key of the sample. */
        fine, /**< Fine pitch adjustment relative to the root. */
        level, /**< Gain word in the current rendering stage. */
        reverse; /**< Read toward lower source indices when set. */
    /// Whether the source is bound to a key.
    bool assigned;
};
/// @brief Resolve sample replacement for sample voice playback.
/// @param raw Representation supplied by the stock adapter.
/// @return Computed sample replacement for this operation.
inline SampleReplacement sample_replacement(const void* raw) {
    using namespace pad_record;
    if (!raw || static_cast<i32>(pad_word(raw, kFrames)) <= 0) return SampleReplacement{};
    return SampleReplacement{pad_word(raw, kFade), pad_byte(raw, kRoot), pad_byte(raw, kFine), pad_byte(raw, kLevel),
                             static_cast<unsigned char>(pad_byte(raw, kFlags) & kReverse), true};
}
/// @brief Handle sample restore replacement during sample voice playback.
/// @param raw Representation supplied by the stock adapter.
/// @param prior Read-only sample replacement borrowed for this call.
inline void sample_restore_replacement(void* raw, const SampleReplacement& prior) {
    using namespace pad_record;
    if (!raw || !prior.assigned) return;
    unsigned char* bytes = static_cast<unsigned char*>(raw);
    bytes[kRoot] = prior.root;
    bytes[kFine] = prior.fine;
    bytes[kLevel] = prior.level;
    bytes[kFlags] = static_cast<unsigned char>((bytes[kFlags] & ~kReverse) | prior.reverse);
}
/// Stock tunes a pad by its root as MIDI cents: middle C (6000) plays the sample unchanged, so
///     SampleRegion::pitch_cents is 6000 minus the root.
const i32 kNeutralRootCents = 6000;
/// @brief Floor(base * (1 + fraction/2^24)), using bounded 12-bit limbs.
/// @param base Origin for relative offsets.
/// @param fraction Fractional part of the fixed-point position.
/// @return Sample detune factor in the representation used by sample voice playback.
inline u32 sample_detune_factor(u32 base, u32 fraction) {
    const u32 mid = ((base >> 12) & 4095u) * fraction, low = (base & 4095u) * fraction;
    return base + (base >> 24) * fraction + (mid >> 12) + (low >> 24) +
           ((((mid & 4095u) << 12) + (low & 0xffffffu)) >> 24);
}
// Stock tuning arrives as inverse-frequency Q16. Decode nearest MIDI cent
// only when it changes; no logarithm or floating point in the audio callback.
/// @brief Stock tuning arrives as inverse-frequency Q16.
/// @param factor Multiplier in the calling routine's fixed-point scale.
/// @return Sample root cents in the representation used by sample voice playback.
static inline i32 sample_root_cents(u32 factor) {
    static const u32 roots[] = {
        353499105u, 333658725u, 314931900u, 297256130u, 280572426u, 264825105u, 249961614u, 235932347u,
        222690482u, 210191825u, 198394665u, 187259628u, 176749553u, 166829362u, 157465950u, 148628065u,
        140286213u, 132412553u, 124980807u, 117966173u, 111345241u, 105095913u, 99197332u, 93629814u,
        88374776u, 83414681u, 78732975u, 74314033u, 70143106u, 66206276u, 62490404u, 58983087u,
        55672620u, 52547956u, 49598666u, 46814907u, 44187388u, 41707341u, 39366487u, 37157016u,
        35071553u, 33103138u, 31245202u, 29491543u, 27836310u, 26273978u, 24799333u, 23407453u,
        22093694u, 20853670u, 19683244u, 18578508u, 17535777u, 16551569u, 15622601u, 14745772u,
        13918155u, 13136989u, 12399667u, 11703727u, 11046847u, 10426835u, 9841622u, 9289254u,
        8767888u, 8275785u, 7811300u, 7372886u, 6959078u, 6568495u, 6199833u, 5851863u,
        5523424u, 5213418u, 4920811u, 4644627u, 4383944u, 4137892u, 3905650u, 3686443u,
        3479539u, 3284247u, 3099917u, 2925932u, 2761712u, 2606709u, 2460405u, 2322314u,
        2191972u, 2068946u, 1952825u, 1843221u, 1739769u, 1642124u, 1549958u, 1462966u,
        1380856u, 1303354u, 1230203u, 1161157u, 1095986u, 1034473u, 976413u, 921611u,
        869885u, 821062u, 774979u, 731483u, 690428u, 651677u, 615101u, 580578u,
        547993u, 517237u, 488206u, 460805u, 434942u, 410531u, 387490u, 365741u,
        345214u, 325839u, 307551u, 290289u, 273997u, 258618u, 244103u, 230403u,
    };
    static const u32 fractions[] = {
        0u, 9694u, 19393u, 29098u, 38808u, 48525u, 58246u, 67974u,
        77707u, 87445u, 97189u, 106939u, 116695u, 126456u, 136223u, 145995u,
        155773u, 165557u, 175346u, 185141u, 194942u, 204748u, 214560u, 224378u,
        234201u, 244030u, 253865u, 263705u, 273551u, 283403u, 293261u, 303124u,
        312993u, 322867u, 332747u, 342633u, 352525u, 362422u, 372325u, 382234u,
        392149u, 402069u, 411995u, 421927u, 431864u, 441808u, 451757u, 461711u,
        471672u, 481638u, 491610u, 501588u, 511571u, 521560u, 531556u, 541556u,
        551563u, 561575u, 571594u, 581617u, 591647u, 601683u, 611724u, 621771u,
        631824u, 641883u, 651948u, 662018u, 672094u, 682176u, 692264u, 702358u,
        712457u, 722563u, 732674u, 742791u, 752914u, 763042u, 773177u, 783317u,
        793464u, 803616u, 813774u, 823938u, 834108u, 844283u, 854465u, 864652u,
        874845u, 885045u, 895250u, 905461u, 915677u, 925900u, 936129u, 946363u,
        956604u, 966850u, 977103u, 987361u, 997625u,
    };
    if (!factor || factor > roots[0] + 128 || factor + 128 < roots[127]) return kNeutralRootCents;
    if (factor > roots[0]) factor = roots[0];
    if (factor < roots[127]) factor = roots[127];
    u32 lo = 0, hi = 127;
    while (lo < hi) { const u32 mid = lo + (hi - lo)/2; if (roots[mid] > factor) lo = mid + 1; else hi = mid; }
    const u32 note = lo;
    lo = 0; hi = 100;
    while (lo < hi) {
        const u32 mid = lo + (hi - lo)/2;
        if (sample_detune_factor(roots[note], fractions[mid]) < factor) lo = mid + 1; else hi = mid;
    }
    if (lo) {
        const u32 a = sample_detune_factor(roots[note], fractions[lo - 1]);
        const u32 b = sample_detune_factor(roots[note], fractions[lo]);
        if (factor >= a && (factor - a <= (factor <= b ? b - factor : factor - b))) --lo;
    }
    return static_cast<i32>(note * 100 - lo);
}

/// @brief Resolve sample pitch cents for sample voice playback.
/// @param factor Multiplier in the calling routine's fixed-point scale.
/// @return The encoded result `kNeutralRootCents - sample_root_cents(factor)`.
inline i32 sample_pitch_cents(u32 factor) { return kNeutralRootCents - sample_root_cents(factor); }

/// @brief Resolve sample marker for sample voice playback.
/// @param value Source value in the caller's representation.
/// @param frames Frame count, independent of channel count.
/// @return Sample marker in the representation used by sample voice playback.
inline u32 sample_marker(i32 value, u32 frames) {
    return value < 0 ? 0 : static_cast<u32>(value) > frames ? frames : static_cast<u32>(value);
}
// IEEE single-precision bits of value / 2^31, rounded, without floating-point
// helpers (the module links none); 0x7fffffff is exactly 1.0, as stock's own
// conversion treats full scale. Adding the round bit carries into the exponent.
/// @brief IEEE single-precision bits of value / 2^31, rounded, without floating-point helpers (the module
///     links none); 0x7fffffff is exactly 1.0, as stock's own conversion treats full scale.
/// @param value Source value in the caller's representation.
/// @return Q31 float bits with an explicit zero fallback.
inline u32 q31_float_bits(u32 value) {
    if (value >= 0x7fffffffu) return 0x3f800000u;
    if (!value) return 0;
    u32 exponent = 126;
    while (!(value & 0x40000000u)) { value <<= 1; --exponent; }
    return (exponent << 23) + ((value >> 7) & 0x7fffffu) + ((value >> 6) & 1u);
}
// GUI records and audio records order their markers differently. The GUI
// record's level byte holds the gain control's signed steps (SampleOverview.gain),
// not the audio's Q27 level, so its level here is unity; an empty pad has
// neutral tuning.
/// @brief GUI records and audio records order their markers differently.
/// @param raw Representation supplied by the stock adapter.
/// @return Computed sample region for this operation.
inline SampleRegion sample_gui_region(const void* raw) {
    using namespace pad_record;
    const i32* words = static_cast<const i32*>(raw);
    const u32 frames = words[kFrames] > 0 ? static_cast<u32>(words[kFrames]) : 0;
    const i32 root = pad_byte(raw, kRoot), fine = static_cast<signed char>(pad_byte(raw, kFine));
    return SampleRegion{sample_marker(words[kStart], frames),
        words[kEnd] < 0 ? frames : sample_marker(words[kEnd], frames), sample_unity_level,
        (pad_byte(raw, kFlags) & kReverse) != 0, !frames && !root && !fine ? 0 : kNeutralRootCents - (root * 100 - fine),
        sample_marker(words[kLoopStart], frames), words[kLoopEnd] < 0 ? frames : sample_marker(words[kLoopEnd], frames)};
}
// Persist pad pitch in stock's root/fine fields, leaving all other metadata
// intact. Audio decodes inverse tuning as root * 100 - signed fine cents.
/// @brief Persist pad pitch in stock's root/fine fields, leaving all other metadata intact.
/// @param raw Representation supplied by the stock adapter.
/// @param cents Signed pitch displacement in hundredths of a semitone.
inline void sample_gui_pitch(void* raw, i32 cents) {
    if (cents < -1200) cents = -1200;
    if (cents > 1200) cents = 1200;
    unsigned char* bytes = static_cast<unsigned char*>(raw);
    const i32 root = (kNeutralRootCents - cents + 99) / 100;
    bytes[pad_record::kRoot] = static_cast<unsigned char>(root);
    bytes[pad_record::kFine] = static_cast<unsigned char>(root * 100 - (kNeutralRootCents - cents));
}
/// @brief Stock note-start (8d51ab30 / 8d51ac8c): parameter 52 spans -36..36.
/// @param value Source value in the caller's representation.
/// @return Sample track transpose in the representation used by sample voice playback.
inline i32 sample_track_transpose(i32 value) {
    if (value < 0) value = 0;
    return i32(((u32(value) >> 8) * 73u) >> 23) - 36;
}
// Same 24-pad map as stock 8d5b8688, using an already-published octave.
// This arithmetic helper is safe in audio: it does not access GUI projects.
/// @brief Same 24-pad map as stock 8d5b8688, using an already-published octave.
/// @param key Key associated with the event.
/// @param octave Keyboard transposition in octaves.
/// @return Key selected for this operation.
inline u32 sample_drum_key(u32 key, i32 octave) {
    // Stock's signed (key + 19 + 12 * (octave % 2)) % 24, written unsigned: octave % 2
    // is -1, 0 or 1, so the sum is key + 7 + 12 * (octave % 2 + 1), never negative.
    // An unsigned remainder by a constant compiles to a multiply, not a call of
    // libgcc's signed division, which a drum hit would fetch cold on every start.
    // The same pad as stock for every key below 2^31 - 31 (tests/fixtures/stock_sample.cpp).
    const u32 x = key + 7u + 12u * static_cast<u32>(octave % 2 + 1);
    return 53u + x % 24u;
}
/// @brief Resolve sample region for sample voice playback.
/// @param words Contiguous words in firmware order.
/// @param frames Frame count, independent of channel count.
/// @param pitch_cents Signed pitch displacement in hundredths of a semitone.
/// @param outer_only Enable the outer only path for this call.
/// @return Computed sample region for this operation.
inline SampleRegion sample_region(const i32* words, u32 frames, i32 pitch_cents, bool outer_only = false) {
    using namespace audio_region;
    SampleRegion result{0, frames, sample_unity_level, false, pitch_cents, frames, frames};
    if (!words) return result;
    result.begin = sample_marker(words[kStart], frames);
    result.end = words[kEnd] == -1 ? frames : sample_marker(words[kEnd], frames);
    // The loop markers as saved, before the inner markers narrow a stock-page engine.
    result.loop_begin = sample_marker(words[kLoopStart], frames);
    result.loop_end = words[kLoopEnd] == -1 ? frames : sample_marker(words[kLoopEnd], frames);
    if (!outer_only && !(words[kFlags] & kOuterOnly)) {
        const u32 inner_begin = sample_marker(words[kLoopStart], frames);
        if (inner_begin > result.begin) result.begin = inner_begin;
        if (words[kLoopEnd] != -1) {
            const u32 inner_end = sample_marker(words[kLoopEnd], frames);
            if (inner_end < result.end) result.end = inner_end;
        }
    }
    result.reverse = (words[kFlags] & kReverse) != 0;
    result.level = words[kLevel] > 0 ? static_cast<u32>(words[kLevel]) : 0;
    return result;
}
}}
