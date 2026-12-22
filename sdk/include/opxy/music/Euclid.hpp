/// @file
/// @brief Evenly spaced hits in a single 32-bit rhythm mask.
#pragma once

#include <opxy/core/Types.hpp>

namespace opxy::music {
/// Build a pattern with bit zero playing first. An unrotated pattern starts on a hit.
/// @param steps Cycle length, 1 through 32.
/// @param pulses Number of hits, 0 through steps.
/// @param rotation Delay in steps, 0 through steps minus one.
/// @return A mask with unused bits clear, or zero for an empty or invalid pattern.
/// @see euclid_arp and braindance for step-based rhythms.
constexpr u32 euclid(u32 steps, u32 pulses, u32 rotation = 0)
{
    constexpr u32 kMaskBits = 32;
    if (steps == 0 || steps > kMaskBits || pulses == 0 || pulses > steps || rotation >= steps) {
        return 0;
    }
    // The phase before each step equals (step * pulses) modulo steps.
    // Wrapping the output index separately avoids division and shifts by 32.
    u32 mask = 0;
    u32 phase = 0;
    u32 index = rotation;
    for (u32 step = 0; step < steps; ++step) {
        if (phase < pulses) {
            mask |= u32{1} << index;
        }
        phase += pulses;
        if (phase >= steps) {
            phase -= steps;
        }
        if (++index == steps) {
            index = 0;
        }
    }
    return mask;
}
} // namespace opxy::music
