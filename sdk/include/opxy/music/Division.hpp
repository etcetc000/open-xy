/// @file
#pragma once
#include <opxy/core/Types.hpp>
#include <opxy/music/division_ids.hpp>

namespace opxy {
// Stock delay's note lengths, in sixteenths of a quarter note, by control >> 28:
/// Delay lengths in sixteenths of a quarter note, in knob order.
const u32 division_sixteenths[8] = {
#include <opxy/music/division_units.inc>
};
/// @param control Normalized knob word.
/// @return A delay length from normalized travel.
constexpr u32 division(i32 control)
{
    return control < 0 ? 0 : static_cast<u32>(control) >> 28;
}
} // namespace opxy

namespace opxy::music {
/// Decode a normalized stock delay control. Negative words select the shortest length.
/// @param value Source word before conversion.
/// @return Delay division selected by the normalized word.
constexpr Division fromControl(i32 value)
{
    return static_cast<Division>(division(value));
}

/// Number of sixteenths of a quarter note, so an eighth note returns eight.
/// @param value Source word before conversion.
/// @return Duration in sixteenths of a quarter note.
inline u32 sixteenths(Division value)
{
    return division_sixteenths[static_cast<u32>(value)];
}
} // namespace opxy::music
