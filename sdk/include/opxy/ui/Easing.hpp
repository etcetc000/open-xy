/// @file
/// @brief Exponential settling for retained displays.
#pragma once
#include <opxy/core/Types.hpp>

namespace opxy::draw::page_header_detail {
// Retain the original curve for callers such as Weave that handle settling themselves.
/// @param elapsed Time since the last display update.
/// @return The fraction of the animation still outstanding.
static constexpr u32 remaining(u32 elapsed)
{
    constexpr u32 kFraction = 12;
    constexpr u32 kOctave = 15;
    constexpr u32 kCurve[] = {65536, 60097, 55109, 50535, 46341, 42495, 38968, 35734, 32768};
    const u32 octaves = elapsed * 1496;
    const u32 eighth = (octaves >> kFraction) & 7;
    const u32 fraction = octaves & 4095;
    const u32 delta = kCurve[eighth] - kCurve[eighth + 1];
    return (kCurve[eighth] - ((delta * fraction) >> kFraction)) >> (octaves >> kOctave);
}
} // namespace opxy::draw::page_header_detail

namespace opxy::ui::easing {
/// Fraction of the initial distance left, Q16, after elapsed ticks of 1/1024 s.
/// Half life is about 21 ms. A full page transition settles at 154 ticks.
/// @see mmens for timed displays.
/// @param elapsed Time since the last display update.
/// @return The fraction of the animation still outstanding.
constexpr u32 remaining(u32 elapsed)
{
    constexpr u32 kSettle = 154;
    return elapsed >= kSettle ? 0 : draw::page_header_detail::remaining(elapsed);
}
} // namespace opxy::ui::easing
