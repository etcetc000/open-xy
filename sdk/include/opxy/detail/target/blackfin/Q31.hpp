#pragma once
#if defined(__bfin__)
#include <opxy/core/Types.hpp>

namespace opxy {
namespace detail {
namespace q31 {
// SDK-owned platform boundary. Engine source always calls the same operations.
const i32 maximum = 2147483647;
// Full signed 32 x 32 product, without a shift or saturation.
inline i64 wide(i32 a, i32 b)
{
    register i64 result __asm__("R0");
    __asm__("(R1:0) = %1 * %2 (IS,NS);" : "=d"(result) : "d"(a), "d"(b) : "ASTAT", "CC");
    return result;
}
inline i32 multiply(i32 a, i32 b)
{
    // Blackfin's saturating, truncating (T) multiply: the same result as the
    // portable path below in one instruction.
    i32 result;
    __asm__("%0 = %1 * %2 (T);" : "=d"(result) : "d"(a), "d"(b) : "ASTAT", "CC");
    return result;
}

// Saturating addition (SDK 1.7): the sum, held within the Q31 range.
inline i32 add(i32 a, i32 b)
{
    // Blackfin's saturating add: the same result as the portable path below in one instruction.
    // Unlike the other helpers it declares only ASTAT changed, as it has since SDK 1.7, and keeps
    // that so machines built with it keep their code. The others declare CC as well, alike.
    i32 result;
    __asm__("%0 = %1 + %2 (S);" : "=d"(result) : "d"(a), "d"(b) : "ASTAT");
    return result;
}

// Saturating left shift (SDK 1.16): value * 2^count, held within the Q31 range;
// count 0..31.
inline i32 shift_left(i32 value, u32 count)
{
    // Blackfin's saturating shift: the same result as the portable path below in one instruction.
    i32 result;
    __asm__("%0 = ASHIFT %1 BY %2.L (S);" : "=d"(result) : "d"(value), "d"(count) : "ASTAT", "CC");
    return result;
}

inline i32 half(i32 value)
{
    i32 result;
    __asm__("%0 = %1 >>> 1;" : "=d"(result) : "d"(value) : "ASTAT", "CC");
    return result;
}

// Like the helpers above, these update the arithmetic flags on the device but
// never read, write or save ASTAT.
const i32 minimum = -maximum - 1;

// A 64-bit value held within the Q31 range.
inline i32 saturate(i64 value)
{
    return value > maximum ? maximum : value < minimum ? minimum : static_cast<i32>(value);
}

// Saturating subtraction: a - b, held within the Q31 range.
inline i32 subtract(i32 a, i32 b)
{
    i32 result;
    __asm__("%0 = %1 - %2 (S);" : "=d"(result) : "d"(a), "d"(b) : "ASTAT", "CC");
    return result;
}

// Arithmetic right shift: value / 2^count rounded toward minus infinity, as a
// sign-filling shift does; count 0..31. Other counts are undefined and differ
// between host and device.
inline i32 shift_right(i32 value, u32 count)
{
    i32 result;
    __asm__("%0 >>>= %2;" : "=d"(result) : "0"(value), "d"(count) : "ASTAT", "CC");
    return result;
}

// Arithmetic shift by a signed count (SDK 1.29), the processor's ASHIFT: for a
// count of -31..-1, shift_right by -count; for 0..31, value * 2^count wrapped
// to 32 bits, as an unsigned shift wraps (shift_left is the saturating one). Other counts are
// undefined and differ between host and device. One instruction on the device
// whichever way the count goes; like the helpers above, it never reads, writes
// or saves ASTAT.
__attribute__((always_inline)) inline i32 shift(i32 value, i32 count)
{
    i32 result;
    __asm__("%0 = ASHIFT %1 BY %2.L;" : "=d"(result) : "d"(value), "d"(count) : "ASTAT", "CC");
    return result;
}
} // namespace q31
} // namespace detail
} // namespace opxy

#endif
