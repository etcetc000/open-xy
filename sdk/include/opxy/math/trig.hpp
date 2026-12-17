#pragma once
#include <opxy/ui/Frame.hpp>

namespace opxy { namespace draw {
// sin of 0..90 degrees, Q10.
static const u16 sine_q10[91] = {
    0, 18, 36, 54, 71, 89, 107, 125, 143, 160, 178, 195, 213, 230, 248, 265, 282, 299, 316, 333, 350, 367, 384,
    400, 416, 433, 449, 465, 481, 496, 512, 527, 543, 558, 573, 587, 602, 616, 630, 644, 658, 672, 685, 698, 711,
    724, 737, 749, 761, 773, 784, 796, 807, 818, 828, 839, 849, 859, 868, 878, 887, 896, 904, 912, 920, 928, 935,
    943, 949, 956, 962, 968, 974, 979, 984, 989, 994, 998, 1002, 1005, 1008, 1011, 1014, 1016, 1018, 1020, 1022,
    1023, 1023, 1024, 1024};
// sin of a tenth-degree angle, Q10, interpolated between whole degrees.
static inline i32 sine(i32 tenths) {
    tenths %= 3600;
    if (tenths < 0) tenths += 3600;
    const i32 sign = tenths >= 1800 ? -1 : 1;
    tenths %= 1800;
    if (tenths > 900) tenths = 1800 - tenths;
    const i32 degree = tenths / 10, fraction = tenths % 10;
    const i32 low = sine_q10[degree], high = sine_q10[degree < 90 ? degree + 1 : 90];
    return sign * (low + (high - low) * fraction / 10);
}
// A clockwise rotation by tenths of a degree.
static inline Turn rotation(i32 tenths) {
    const Turn turn = {sine(tenths + 900), sine(tenths)};
    return turn;
}
// A control's Q31 value mapped onto a sweep of +/- `half` tenths of a degree
// either side of upright, at most a full turn (1800). 32-bit arithmetic only:
// firmware links no 64-bit helpers.
static inline Turn sweep(i32 value, i32 half) {
    if (value < 0) value = 0;
    if (half < 0) half = 0;
    if (half > 1800) half = 1800;
    return rotation(-half + (value >> 16) * 2 * half / 32767);
}
}} // namespace opxy::draw
