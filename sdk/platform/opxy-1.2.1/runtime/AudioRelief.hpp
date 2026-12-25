/// @file

// A way out of an overload the voice limiter can't end (AudioRelief.cpp,
// docs/abi-1.2.1.md#overload-relief).
//
// The audio task has the highest priority on its board, so while blocks take their whole period
// nothing else runs there: no note-off, synth change or file write. This measures what the audio
// task leaves to the rest: the time it waits for the next block boundary. After kWindow blocks with
// less than 1/32 of the time left over, it takes one voice off stock's budget every kStep blocks
// until there is time again. With no voice left to take, and only when every block since the last
// step ended after its boundary, it lets a boundary pass every kStep blocks instead, so the rest
// always gets a turn; blocks that are on time are never repeated. Stock's limiter gives the budget back one voice at a
// time as the load falls.
//
// The decision is pure and runs in a host test (tests/test_voice_limiter.py).
#pragma once
#include <opxy/types.hpp>

namespace opxy::platform::audio_relief {

/// Blocks measured before the first step (93 ms), so that an overload the limiter soon ends costs
/// no voice.
const u32 kWindow = 64;
/// Blocks between steps while there is still no time (12 ms).
const u32 kStep = 8;
/// The rest is starved below 1/2^kShare of the time.
const u32 kShare = 5;
/// The most cycles one block or wait counts for (3.6 periods at 400 MHz): a single long block, such
/// as a synth being set up, is not an overload, and a stopped transmit DMA can't overflow the sums.
const u32 kMost = 1u << 21;

/// Accounting since the last decision; zero-initialised.
struct State {
    /// Blocks counted.
    u32 blocks;
    /// Cycles spent waiting.
    u32 idle;
    /// Cycles in all.
    u32 total;
    /// The rest was starved at the last decision.
    u32 starved;
    /// Waits since the last decision that found their boundary still to come.
    u32 waits;
    /// There was none, so the rest had no time at all and a boundary may pass.
    u32 none;
};

/// @brief Account for one block and its wait.
/// @param s Accounting to update.
/// @param busy Cycles from the previous wait's end to this one's start.
/// @param idle Cycles the audio task waited.
/// @param waited Whether the boundary was still to come when the wait began.
/// @return True when the rest needs a turn now.
inline bool block(State& s, u32 busy, u32 idle, bool waited)
{
    if (busy > kMost) {
        busy = kMost;
    }
    if (idle > kMost) {
        idle = kMost;
    }
    s.idle += idle;
    s.waits += waited;
    s.total += busy + idle;
    if (++s.blocks < (s.starved ? kStep : kWindow)) {
        return false;
    }
    s.starved = s.idle < s.total >> kShare;
    s.none = !s.waits;
    s.blocks = s.idle = s.total = s.waits = 0;
    return s.starved != 0;
}

/// @brief Whether a step takes a voice; otherwise it lets a boundary pass when there is no time.
/// @param budget Stock's budget.
/// @param active Voices active.
/// @return True while there are voices to spare and the budget can still fall.
inline bool cuts(u32 budget, u32 active)
{
    return budget && active > 1;
}

/// @brief The next lower voice budget, where cuts() holds. It falls on every call, whatever the
///     voices do.
/// @param budget Stock's budget.
/// @param active Voices active.
/// @return Budget to set.
inline u32 lower(u32 budget, u32 active)
{
    return (budget < active ? budget : active) - 1;
}

/// What the relief did since boot, for the late-block counter (LateBlocks.hpp).
struct Acts {
    /// Steps that lowered the budget.
    u32 cuts;
    /// Voices those steps cut.
    u32 kills;
    /// Block boundaries let pass.
    u32 passed;
    /// When the last wait for a boundary ended, in cycles.
    u32 waited;
};

} // namespace opxy::platform::audio_relief
