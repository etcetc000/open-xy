/// @file
#pragma once
#include <opxy/core/Types.hpp>

namespace opxy {
namespace player {
// A player step is stock's player clock (OS 1.2.1): the sequencer calls a
// player once per 8 of its 1920 ticks per quarter note, so there are 240
// steps per quarter note (60 per sixteenth), following the project tempo.
// Read from stock's code (Maestro's step interval and Arpeggio's rate table),
// not yet timed on a device.
/// Number of player updates in one quarter note.
const u32 steps_per_quarter = hardware::kPlayerStepsPerQuarter;

// Runs a clock of `ticks_per_quarter` ticks per quarter note (e.g. 96) on
// player steps: call it once per step; it returns how many of that clock's
// ticks fall on this step (at most ceil(ticks_per_quarter / 240)). `phase`
// is the clock's own state: zero puts its first tick on the current step.
// A 96-tick clock ticks on steps 0, 2, 5, 7, 10, ...: 2 ticks per 5 steps,
// each within half a step of its exact time and without drift.
/// @brief Translate sequencer time to the player clock.
/// @param phase Persistent fractional player step, updated in place.
/// @param ticks_per_quarter Resolution of the source clock.
/// @return Number of clock events falling in this player step.
inline u32 clock_ticks(u16& phase, u32 ticks_per_quarter)
{
    u32 p = phase, n = 0;
    for (; p < ticks_per_quarter; p += steps_per_quarter) {
        ++n;
    }
    phase = static_cast<u16>(p - ticks_per_quarter);
    return n;
}
} // namespace player
} // namespace opxy
