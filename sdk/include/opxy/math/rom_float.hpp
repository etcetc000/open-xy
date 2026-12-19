/// @file
#pragma once

// ROM float's maths functions (SDK 1.34, docs/api.md#rom-float). A machine that includes
// this header must declare "romFloat": 1 in definition.json's resources: only then does its
// build link sqrtf, sinf, logf and log10f, which run in the chip's boot ROM on the device
// (sdk/platform/blackfin/rom_float.s). Declaring it means all of the machine's own float
// arithmetic, audio included, follows the ROM routines' results on the device. The browser
// preview links sdk/host/float_maths.cpp, and host builds use the host's own <math.h>; results
// can differ between the three, in edge cases by more than the last bit (docs/api.md#rom-float),
// and host tests compare within the bounds below. The SDK has no <math.h> of its own, so a
// machine's own header of that name is never shadowed.
#include <opxy/core/Types.hpp>
#include <opxy/detail/target/rom_float.hpp>

namespace opxy {
namespace rom_float {

// Each ROM function's largest distance, in units in the last place, from the correctly rounded
// result over ordinary operands (normal and finite; sinf below 100,000), as measured in the
// vendor's simulator (docs/api.md#rom-float). A host test of a declaring machine allows these
// plus its host library's own error for one call. Over the same operands the device's add,
// subtract, multiply, divide and integer conversions give correctly rounded results.
constexpr u32 sqrtf_ulps = 1, ///< Maximum accepted error in units of the last place for sqrtf.
    sinf_ulps = 2,            ///< Maximum accepted error in units of the last place for sinf.
    logf_ulps = 2,            ///< Maximum accepted error in units of the last place for logf.
    log10f_ulps = 3;          ///< Maximum accepted error in units of the last place for log10f.

// The distance between two finite floats in units in the last place: how many floats lie from
// one to the other, 0 for equal values (+0 and -0 too).
/// @brief Measure separation in representable single-precision values.
/// @param a First operand.
/// @param b Second operand.
/// @return Distance measured in units of the last place.
inline u32 ulps_apart(float a, float b)
{
    u32 x, y;
    __builtin_memcpy(&x, &a, 4);
    __builtin_memcpy(&y, &b, 4);
    // Floats in order as unsigned words: negatives below 0x80000000, positives from it up.
    x = x & 0x80000000u ? 0x80000000u - (x & 0x7fffffffu) : x + 0x80000000u;
    y = y & 0x80000000u ? 0x80000000u - (y & 0x7fffffffu) : y + 0x80000000u;
    return x > y ? x - y : y - x;
}

} // namespace rom_float
} // namespace opxy
