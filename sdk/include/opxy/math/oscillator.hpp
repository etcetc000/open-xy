/// @file
/// @brief Full-turn unsigned phase accumulators. One quarter turn is 0x40000000.
#pragma once
#include <opxy/detail/math/sine_q31.hpp>
#include <opxy/math/q31.hpp>

namespace opxy::math {
/// Interpolate the shared quarter-wave table. Absolute error below 0.00000471
/// of full scale. Peaks are symmetric about zero.
/// @see ringmod and acidrain for phase-accumulator oscillators.
/// @param phase Wrapping oscillator position.
/// @return Bipolar sample on the Q31 scale.
inline i32 sinQ31(u32 phase)
{
    constexpr u32 kQuarter = 1u << 30;
    constexpr u32 kFractionBits = 22;
    const u32 offset = phase & (kQuarter - 1);
    const u32 angle = phase & kQuarter ? kQuarter - offset : offset;
    const u32 index = angle >> kFractionBits;
    const i32 fraction = static_cast<i32>((angle & ((1u << kFractionBits) - 1)) << 9);
    const i32 a = sine_q31[index];
    const i32 y = index == 256 ? a : a + q31::multiply(sine_q31[index + 1] - a, fraction);
    constexpr u32 kNegative = 1u << 31;
    return (phase & kNegative) ? -y : y;
}

/// Truncate toward zero. Absolute error below 1.16 Q15 units.
/// @see ringmod for fixed-point phase modulation.
/// @param phase Wrapping oscillator position.
/// @return Bipolar sample on the Q15 scale.
inline i32 sinQ15(u32 phase)
{
    return sinQ31(phase) / 65536;
}

/// Table-free quadratic half waves, with at most 0.057 full-scale error.
/// @see additive and chimes for polynomial sine approximations.
/// @param phase Wrapping oscillator position.
/// @return Bipolar sample on the Q31 scale.
inline i32 sinParabolicQ31(u32 phase)
{
    const i32 x = (static_cast<i32>(phase & 0x7fffffffu) - 0x40000000) * 2;
    const i32 y = q31::maximum - q31::multiply(x, x);
    constexpr u32 kNegative = 1u << 31;
    return (phase & kNegative) ? -y : y;
}

/// Truncate toward zero. Absolute error below 0.057 of full scale.
/// @see additive for a table-free oscillator.
/// @param phase Wrapping oscillator position.
/// @return Bipolar sample on the Q15 scale.
inline i32 sinParabolicQ15(u32 phase)
{
    return sinParabolicQ31(phase) / 65536;
}
} // namespace opxy::math
