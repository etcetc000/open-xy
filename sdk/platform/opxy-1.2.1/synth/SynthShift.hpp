/// @file

// A synth's Shift row: up to eight more controls, entry i under the
// engine page's page i / 4 at position i % 4, which Shift and that position's
// encoder turn. They live in two words of the instrument track, 36 (entries 0..3)
// and 37 (4..7), which no stock page, preset key or engine reads on a synth track,
// so stock stores, saves and loads them with every pattern as any track word
// (docs/abi-1.2.1.md#a-synths-shift-row). Each word holds four 7-bit fields, the
// first entry lowest, and a mark: a word without it (a new project, a preset
// load, a project saved before the machine) plays every entry's default.
//
// A continuous entry's field is 0..100 and plays field / 100 of full scale; an
// enum entry's is its choice, played as the middle of the choice's bucket, as
// stock stores a stepped choice. The GUI (SynthControls.cpp) writes the words;
// the voice adapter (voice.cpp.in) reads them from the track record stock
// renders the voice with and passes them as parameters 8..15.
#pragma once
#include <opxy/types.hpp>

namespace opxy { namespace platform { namespace synth_shift {
/// Entries 0..3; kFirstWord + 1 holds 4..7.
const u32 kFirstWord = 36;
const u32 kEntries = 8, /**< Maximum simultaneous entries in this pool. */
    kPerWord = 4, /**< Profile constant for per word in the active synth control bank. */
    kBits = 7, /**< Profile constant for bits in the active synth control bank. */
    kFieldMask = 0x7f; /**< Profile layout value for field mask in the active synth control bank. */
/// Stock address for mark in this firmware profile.
const i32 kMark = 0x40000000;
/// A continuous entry's field runs 0..100.
const u32 kAmountTop = 100;
// SynthShift::choices: an enum's choice count (2..128), else one of these.
const u8 kContinuous = 0, /**< Profile constant for continuous in the active synth control bank. */
    kAbsent = 1; /**< Profile constant for absent in the active synth control bank. */

/// @brief The track word holding an entry, and the entry's field in it.
/// @param entry Item in the owning registry.
/// @return The encoded result `kFirstWord + entry / kPerWord`.
inline u32 word_of(u32 entry) { return kFirstWord + entry / kPerWord; }
/// @brief Index in the current control record.
/// @param word 32-bit field in firmware order.
/// @param entry Item in the owning registry.
/// @param defaults Borrowed defaults for this call.
/// @return Packed field for this Shift control.
inline u32 field(i32 word, u32 entry, const u8* defaults) {
    return word & kMark ? (static_cast<u32>(word) >> (kBits * (entry % kPerWord))) & kFieldMask : defaults[entry];
}
/// @brief An entry's highest field: its last choice, 100, or 0 when absent.
/// @param choices Available options in declaration order.
/// @return The encoded result `choices >= 2 ? choices - 1u : choices == kAbsent ? 0u : kAmountTop`.
inline u32 top(u8 choices) { return choices >= 2 ? choices - 1u : choices == kAbsent ? 0u : kAmountTop; }
/// @brief Resolve bounded for the active synth control bank.
/// @param value Source value in the caller's representation.
/// @param choices Available options in declaration order.
/// @return The encoded result `value > top(choices) ? top(choices) : value`.
inline u32 bounded(u32 value, u8 choices) { return value > top(choices) ? top(choices) : value; }
/// @brief The word with entry's field set to value and the word's other entries kept, as their defaults
///     while the word has no mark.
/// @param word 32-bit field in firmware order.
/// @param entry Item in the owning registry.
/// @param value Source value in the caller's representation.
/// @param defaults Borrowed defaults for this call.
/// @return Word with the updated Shift field and adjacent fields preserved.
inline i32 with(i32 word, u32 entry, u32 value, const u8* defaults) {
    const u32 first = entry / kPerWord * kPerWord;
    u32 out = static_cast<u32>(kMark);
    for (u32 i = 0; i < kPerWord; ++i)
        out |= ((first + i == entry ? value : field(word, first + i, defaults)) & kFieldMask) << (kBits * i);
    return static_cast<i32>(out);
}
// The Q31 word an entry plays, as render and the display receive it: a continuous
// field as round(field * 0x7fffffff / 100), without a division (n * 5243 >> 19 is
// n / 100 for every n this takes); a choice as the middle of its bucket (bucket =
// 0x7fffffff / choices, which the voice adapter keeps as a constant).
/// @brief Resolve amount for the active synth control bank.
/// @param f Operand 1 in the stock calling convention.
/// @return Continuous amount expanded to the full positive Q31 range.
inline i32 amount(u32 f) {
    return f >= kAmountTop ? 0x7fffffff : static_cast<i32>(f * 21474836u + (((f * 47u + 50u) * 5243u) >> 19));
}
/// @brief Resolve choice for the active synth control bank.
/// @param c Character or code from the current record.
/// @param bucket Index into the current lookup table.
/// @return Q31 midpoint of the selected bucket.
inline i32 choice(u32 c, u32 bucket) { return static_cast<i32>(c * bucket + bucket / 2); }
/// @brief Resolve Q31 for the active synth control bank.
/// @param f Operand 1 in the stock calling convention.
/// @param choices Available options in declaration order.
/// @return Value for a continuous control or the centre of a discrete choice.
inline i32 q31(u32 f, u8 choices) {
    return choices >= 2 ? choice(bounded(f, choices), 0x7fffffffu / choices) : choices == kAbsent ? 0 : amount(bounded(f, choices));
}
// A word without the mark that isn't 0 is a step-lock handle stock's lock pass has just
// written there, which the SDK replaces with the step's row before the note starts
// (SynthControls.cpp sdk_synth_shift_play): the voice keeps playing the last row it read
// (kept) until then. A built-in synth's adapter passes its constant tables (voice.cpp.in),
// the startup loader its slot's, from the file's descriptor (LoadedVoices.hpp).
/// @brief The row's eight words as render receives them, from the track record's words 36 and 37.
/// @param record Track record stock renders the voice with.
/// @param out Eight Q31 words, one per entry.
/// @param kept The voice's two row words last played.
/// @param defaults Each entry's default field.
/// @param tops Each entry's highest field, 0 when absent.
/// @param buckets Each choice's bucket (0x7fffffff / choices), 0 for an amount.
inline void play(const i32* record, i32* out, i32* kept, const u8* defaults, const u8* tops, const u32* buckets) {
    i32 words[2];
    for (u32 w = 0; w < 2; ++w) {
        words[w] = record[kFirstWord + w];
        if (words[w] & kMark) kept[w] = words[w];
        else if (words[w]) words[w] = kept[w];
    }
    for (u32 i = 0; i < kEntries; ++i) {
        u32 f = field(words[i / kPerWord], i, defaults);
        if (f > tops[i]) f = tops[i];
        out[i] = buckets[i] ? choice(f, buckets[i]) : tops[i] ? amount(f) : 0;
    }
}
}}}
