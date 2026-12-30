/// @file
/// Stored form of the AMP module on a Value or Random LFO, and the edits that reach it.
///
/// Stock offers AMP (volume, pitch and pan) on Element alone. The SDK adds it to
/// the other two (docs/abi-1.2.1.md, "AMP on Value and Random").
#pragma once
#include <opxy/types.hpp>

namespace opxy {
namespace platform {
namespace lfo_amp {
/// Upper half of the module word (26) that selects AMP. Stock's turns, clicks and
/// step locks never store it, and stock reads it as filter per note. lfo_hooks.s
/// and floor_hooks.s repeat it (tests/test_lfo_amp.py).
constexpr u32 kModule = 0x5d80;
/// Module word stored for AMP.
constexpr i32 kWord = static_cast<i32>(kModule << 16u);
/// Stock's destination group for volume, the first slot. Pitch is 4 and pan 5.
constexpr u32 kGroup = 3;
/// Volume, pitch and pan, in the order of Element's slots.
constexpr u32 kSlots = 3;
/// Module entries stock gives a Value or Random LFO. AMP is the next, and its
/// place on their pages.
constexpr i32 kEntries = 6;
/// Positions stock's turn has for those entries, two each.
constexpr i32 kPositions = 2 * kEntries;
/// Largest Q31 control word.
constexpr i32 kMax = 0x7fffffff;

/// @param word Module word (26).
/// @return Whether a Value or Random LFO with this word uses AMP.
constexpr bool selected(i32 word)
{
    return static_cast<u32>(word) >> 16u == kModule;
}

/// @param at Slot 0..3, as stock splits the range of a destination word.
/// @return The slot AMP uses. The fourth, empty on Element, is pan.
constexpr u32 used(u32 at)
{
    return at < kSlots ? at : kSlots - 1;
}

/// @param word Destination word: 31 on a Random LFO, 27 on a Value LFO.
/// @return Slot 0..2 that AMP moves.
constexpr u32 slot(i32 word)
{
    return used((static_cast<u32>(word) >> 29u) & 3u);
}

/// @param at Slot 0..2.
/// @return The destination word stored for it, the middle of Element's slot.
constexpr i32 stored(u32 at)
{
    return static_cast<i32>(0x10000000u + 0x20000000u * at);
}

/// @param word Q31 control word.
/// @param count Buckets over the word's range, at most 128.
/// @return Bucket the word falls in, as stock decodes it. A negative word is in the first.
constexpr i32 bucket(i32 word, i32 count)
{
    if (word < 0) {
        return 0;
    }
    return static_cast<i32>(((static_cast<u32>(word) >> 8u) * static_cast<u32>(count)) >> 23u);
}

/// @param at Bucket below count.
/// @param count Buckets over the word's range.
/// @return The bucket's centre, which stock's turns and clicks store.
constexpr i32 centre(i32 at, i32 count)
{
    return kMax / count * at + kMax / count / 2;
}

/// @param word Module word (26).
/// @return Its place on the encoder: stock's 0..11, then AMP.
constexpr i32 position(i32 word)
{
    return selected(word) ? kPositions : bucket(word, kPositions);
}

/// @param at Place on the encoder, as position() counts. Out of range gives the nearest.
/// @return The module word stored there.
constexpr i32 moduleAt(i32 at)
{
    if (at >= kPositions) {
        return kWord;
    }
    return centre(at < 0 ? 0 : at, kPositions);
}

/// @param word Module word (26) before an encoder click.
/// @param next The word stock's click stores, cycling its six entries.
/// @return The module word to store: AMP after the sixth entry, the first after AMP.
constexpr i32 clickModule(i32 word, i32 next)
{
    if (selected(word)) {
        return centre(0, kEntries);
    }
    return bucket(word, kEntries) == kEntries - 1 ? kWord : next;
}

/// @param word Destination word before an encoder click.
/// @return The destination word to store: the next slot, volume after pan.
constexpr i32 clickSlot(i32 word)
{
    return stored((slot(word) + 1) % kSlots);
}

/// @param word Destination word before a turn.
/// @param detents Signed slots turned.
/// @return The destination word to store, from volume to pan without wrapping.
constexpr i32 turnSlot(i32 word, i32 detents)
{
    const i32 next = static_cast<i32>(slot(word)) + detents;
    return stored(used(next < 0 ? 0 : static_cast<u32>(next)));
}
} // namespace lfo_amp
} // namespace platform
} // namespace opxy
