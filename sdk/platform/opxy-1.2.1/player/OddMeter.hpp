/// @file
// Drop steps in odd meter (OddMeter.cpp, docs/extensions.md): the live project's time signature
// selects how many of stock's 16 steps a bar plays. The playback position jumps from the last
// played step of a bar to the next bar's step 1, so every bar plays its first steps in stock's
// 16-step layout. Notes in the dropped steps are removed from a playback-only copy; notes in
// later bars keep their stock positions.
#pragma once

#include <opxy/core/Types.hpp>

#include "../runtime/StockSymbol.hpp"
#include "NoteContainer.hpp"

namespace opxy {
namespace platform {
namespace odd_meter {

/// Live project header; stock's getter 8d584418 reads the time signature at +0x1f.
OPXY_STOCK_AT(kProject, 840a0524);
/// Offset of the live project's time signature byte.
constexpr u32 kTimeSignatureOffset = 0x1f;
/// Low nibble mask of the time signature byte.
constexpr u8 kTimeSignatureMask = 0x0f;

/// Stock 1.2.1 time signature enum in the live project header's low nibble.
enum Signature : u8 {
    /// 3/4 time: 12 played steps per bar.
    ThreeFour = 0,
    /// 4/4 time: stock's 16-step bar.
    FourFour = 1,
    /// 5/4 time: 10 played steps per bar, with the 1/2 scale when the track has 1/1.
    FiveFour = 2,
    /// 6/8 time: 12 played steps per bar.
    SixEight = 3,
    /// 7/8 time: 14 played steps per bar.
    SevenEight = 4,
    /// 12/8 time: 12 played steps per bar, with the 1/2 scale when the track has 1/1.
    TwelveEight = 5,
};

/// Steps in a stock bar (one pattern bar).
constexpr u32 kStepsPerBar = 16;
/// Ticks per step at the stock timing.
constexpr u32 kStepTicks = 480;
/// Ticks in a stock bar.
constexpr u32 kBarTicks = kStepsPerBar * kStepTicks;
/// Track slots in a project.
constexpr u32 kTracks = 16;

/// Fixed-point position units per tick (stock's player position, 8d5ab82c/8d5ac4d8).
constexpr u32 kPositionUnitsPerTick = 1680;
/// Fixed-point position units in one step.
constexpr u32 kStepUnits = kStepTicks * kPositionUnitsPerTick;

/// Track scale index for 1/1 (a sixteenth-note step) in stock's 1.2.1 table at 0x840a36e0.
constexpr u8 kScaleOne = 3;
/// Track scale index for 1/2 (an eighth-note step) in stock's 1.2.1 table at 0x840a36e0.
constexpr u8 kScaleHalf = 5;

/// @brief Steps played in one bar for a time signature.
/// @param signature Stock's live time signature enum value.
/// @return Steps played; 4/4 and every unknown value keep stock's 16 steps.
constexpr u32 barSteps(u8 signature)
{
    switch (signature) {
        case ThreeFour: {
            return 12;
        }
        case FourFour: {
            return 16;
        }
        case FiveFour: {
            return 10;
        }
        case SixEight: {
            return 12;
        }
        case SevenEight: {
            return 14;
        }
        case TwelveEight: {
            return 12;
        }
        default: {
            return 16;
        }
    }
}

/// @brief Whether the time signature drops any step.
/// @param signature Stock's live time signature enum value.
/// @return True when fewer than stock's 16 steps play in a bar.
constexpr bool active(u8 signature)
{
    return barSteps(signature) != kStepsPerBar;
}

/// @brief A pattern length in stock steps becomes its played length.
/// @param original Pattern length in stock steps.
/// @param signature Stock's live time signature enum value.
/// @return Complete bars compressed to their played steps, and a shorter final bar kept up to
///     its played steps.
constexpr u32 effectiveLength(u32 original, u8 signature)
{
    const u32 steps = barSteps(signature);
    if (steps == kStepsPerBar || !original) {
        return original;
    }
    const u32 bars = original / kStepsPerBar;
    u32 remainder = original % kStepsPerBar;
    if (remainder > steps) {
        remainder = steps;
    }
    return bars * steps + remainder;
}

/// @brief Track scale made effective for the time signature.
/// @param original Stock's track scale index.
/// @param signature Stock's live time signature enum value.
/// @return 1/2 scale for 5/4 and 12/8 when the track still has stock's default 1/1 scale; other
///     scales and signatures keep their index.
constexpr u8 effectiveScale(u8 original, u8 signature)
{
    if ((signature == FiveFour || signature == TwelveEight) && original == kScaleOne) {
        return kScaleHalf;
    }
    return original;
}

/// @brief Map a player position in a bar's dropped steps to the next bar's step 1.
/// @param position Player position in fixed-point units, from 0.
/// @param signature Stock's live time signature enum value.
/// @return The position shifted over the dropped steps, keeping its overrun; positions in a
///     bar's played steps are unchanged.
constexpr i32 jumpPosition(i32 position, u8 signature)
{
    const u32 steps = barSteps(signature);
    if (!active(signature) || position < 0) {
        return position;
    }
    const i32 bar = static_cast<i32>(kStepsPerBar * kStepUnits);
    const i32 offset = position % bar;
    if (offset >= static_cast<i32>(steps * kStepUnits)) {
        return position + static_cast<i32>((kStepsPerBar - steps) * kStepUnits);
    }
    return position;
}

/// @brief Playback-only copy of a pattern's notes without the notes in dropped steps.
/// @param source Stock pattern note container to read.
/// @param signature Stock's live time signature enum value.
/// @param destination Container that receives the copy.
/// @return True when the time signature is active and the source list is valid; false leaves
///     destination untouched.
inline bool project(const notes::Container& source, u8 signature, notes::Container& destination)
{
    const u32 steps = barSteps(signature);
    if (!active(signature)) {
        return false;
    }
    bool used[notes::capacity];
    if (!notes::valid(source, used)) {
        return false;
    }
    const i32 barTicks = static_cast<i32>(kBarTicks);
    const i32 playedTicks = static_cast<i32>(steps * kStepTicks);
    const i32 maxTicks = static_cast<i32>(8u * kStepsPerBar * kStepTicks);
    u32 count = 0;
    for (i32 id = source.head; id != -1; id = source.slots[id].next) {
        const notes::Note& in = source.slots[id].note;
        if (in.position < 0 || in.position >= maxTicks) {
            continue;
        }
        const i32 step = in.position % barTicks;
        if (step >= playedTicks) {
            continue; // dropped step
        }
        destination.slots[count].note = in;
        ++count;
    }
    for (u32 i = 0; i < count; ++i) {
        destination.slots[i].previous = i ? static_cast<i16>(i - 1) : -1;
        destination.slots[i].next = i + 1 < count ? static_cast<i16>(i + 1) : -1;
    }
    for (u32 i = count; i < notes::capacity; ++i) {
        destination.slots[i].previous = -1;
        destination.slots[i].next = i + 1 < notes::capacity ? static_cast<i16>(i + 1) : -1;
    }
    destination.head = count ? 0 : -1;
    destination.tail = count ? static_cast<i16>(count - 1) : -1;
    destination.free = count < notes::capacity ? static_cast<i16>(count) : -1;
    destination.count = static_cast<i16>(count);
    return true;
}

} // namespace odd_meter
} // namespace platform
} // namespace opxy
