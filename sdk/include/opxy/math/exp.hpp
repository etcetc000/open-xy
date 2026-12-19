/// @file
/// @brief Base-two exponentiation for fixed-point controls.
#pragma once
#include <opxy/detail/math/exp_q30.hpp>

namespace opxy::math {
/// Two to the signed Q16 exponent, returned as unsigned Q16.
/// Clamp below -16 to one LSB and at +16 to UINT32_MAX. Across the
/// interior the error is at most one output unit plus 0.93 parts per million.
/// @see felt, thunder and weave for exponential control laws.
/// @param exponent Fixed-point power of two.
/// @return Result in unsigned Q16, saturated from 1 through the largest unsigned word.
inline u32 exp2Q16(i32 exponent)
{
    constexpr i32 kRange = 16 * 65536;
    if (exponent <= -kRange) {
        return 1;
    }
    if (exponent >= kRange) {
        return 0xffffffffu;
    }
    const u32 biased = static_cast<u32>(exponent + kRange);
    const u32 index = (biased >> 8) & 255u;
    const u32 a = exp_q30[index];
    const u32 delta = exp_q30[index + 1] - a;
    const u32 value = a + ((delta * (biased & 255u) + 128u) >> 8);
    const u32 power = biased >> 16;
    constexpr u32 kTableBits = 30;
    if (power >= kTableBits) {
        return value << (power - kTableBits);
    }
    const u32 shift = kTableBits - power;
    return (value + (1u << (shift - 1))) >> shift;
}
} // namespace opxy::math
