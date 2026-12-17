#pragma once
#include <opxy/detail/ui/sine_q10.hpp>
#include <opxy/ui/Frame.hpp>

namespace opxy {
namespace draw {
// sin of a tenth-degree angle, Q10, interpolated between whole degrees.
static inline i32 sine(i32 tenths)
{
    tenths %= 3600;
    if (tenths < 0) {
        tenths += 3600;
    }
    const i32 sign = tenths >= 1800 ? -1 : 1;
    tenths %= 1800;
    if (tenths > 900) {
        tenths = 1800 - tenths;
    }
    const i32 degree = tenths / 10, fraction = tenths % 10;
    const i32 low = sine_q10[degree], high = sine_q10[degree < 90 ? degree + 1 : 90];
    return sign * (low + (high - low) * fraction / 10);
}
// A clockwise rotation by tenths of a degree.
static inline Turn rotation(i32 tenths)
{
    const Turn turn = {sine(tenths + 900), sine(tenths)};
    return turn;
}
// A control's Q31 value mapped onto a sweep of +/- `half` tenths of a degree
// either side of upright, at most a full turn (1800). 32-bit arithmetic only:
// firmware links no 64-bit helpers.
static inline Turn sweep(i32 value, i32 half)
{
    if (value < 0) {
        value = 0;
    }
    if (half < 0) {
        half = 0;
    }
    if (half > 1800) {
        half = 1800;
    }
    return rotation(-half + (value >> 16) * 2 * half / 32767);
}
} // namespace draw
} // namespace opxy
