/// @file

#pragma once
#include <opxy/core/Types.hpp>

namespace opxy {
namespace detail {
namespace q31 {
// SDK-owned platform boundary. Engine source always calls the same operations.
/// SDK-owned platform boundary.
const i32 maximum = 2147483647;
// Full signed 32 x 32 product, without a shift or saturation.
/// @brief Retain full precision for the intermediate product.
/// @param a,b Signed fixed-point input in Q31.
/// @return Fixed-point result in the declared word width.
inline i64 wide(i32 a, i32 b)
{
    return static_cast<i64>(a) * b;
}
/// @brief Multiply fixed-point operands and return the fractional product.
/// @param a,b Signed fixed-point input in Q31.
/// @return Fixed-point result in the declared word width.
inline i32 multiply(i32 a, i32 b)
{
    // Defined C++11 semantics, including negative products and MIN * MIN.
    // Avoid implementation-defined signed right shift and signed overflow.
    const i64 product = static_cast<i64>(a) * b;
    const i64 scale = static_cast<i64>(1) << 31;
    i64 result = product / scale;
    if (product < 0 && product % scale != 0) {
        --result;
    }
    return result > maximum ? maximum : static_cast<i32>(result);
}

// Saturating addition: the sum, held within the Q31 range.
/// @brief Saturate the sum at the representable signed limits.
/// @param a,b Signed fixed-point input in Q31.
/// @return Fixed-point result in the declared word width.
inline i32 add(i32 a, i32 b)
{
    const i64 sum = static_cast<i64>(a) + b;
    return sum > maximum ? maximum : sum < -maximum - 1 ? -maximum - 1 : static_cast<i32>(sum);
}

/// @brief Saturating left shift: value * 2^count, held within the Q31 range; count 0..31.
/// @param value Signed fixed-point input in Q31.
/// @param count Shift distance in bits within the word width.
/// @return Fixed-point result in the declared word width.
inline i32 shift_left(i32 value, u32 count)
{
    const i64 shifted = static_cast<i64>(value) * (static_cast<i64>(1) << count);
    return shifted > maximum        ? maximum
           : shifted < -maximum - 1 ? -maximum - 1
                                    : static_cast<i32>(shifted);
}

/// @brief Resolve half for fixed-point arithmetic shared by host and target.
/// @param value Signed fixed-point input in Q31.
/// @return The encoded result `value / 2 - (value < 0 && value % 2 != 0)`.
inline i32 half(i32 value)
{
    return value / 2 - (value < 0 && value % 2 != 0);
}

/// Like the helpers above, these update the arithmetic flags on the device but never read, write or
/// save
///     ASTAT.
const i32 minimum = -maximum - 1;

// A 64-bit value held within the Q31 range.
/// @brief Keep the wide intermediate within signed Q31 limits.
/// @param value Signed fixed-point input in Q31.
/// @return Fixed-point result in the declared word width.
inline i32 saturate(i64 value)
{
    return value > maximum ? maximum : value < minimum ? minimum : static_cast<i32>(value);
}

// Saturating subtraction: a - b, held within the Q31 range.
/// @brief Saturate the difference at the signed limits.
/// @param a,b Signed fixed-point input in Q31.
/// @return The encoded result `saturate(static_cast<i64>(a) - b)`.
inline i32 subtract(i32 a, i32 b)
{
    return saturate(static_cast<i64>(a) - b);
}

// Arithmetic right shift: value / 2^count rounded toward minus infinity, as a
// sign-filling shift does; count 0..31. Other counts are undefined and differ
// between host and device.
/// @brief Arithmetic right shift: value / 2^count rounded toward minus infinity, as a sign-filling
/// shift
///     does; count 0..31.
/// @param value Signed fixed-point input in Q31.
/// @param count Shift distance in bits within the word width.
/// @return Fixed-point result in the declared word width.
inline i32 shift_right(i32 value, u32 count)
{
    const i64 divisor = static_cast<i64>(1) << count;
    return static_cast<i32>(value >= 0 ? value / divisor
                                       : -1 - (-1 - static_cast<i64>(value)) / divisor);
}

// Arithmetic shift by a signed count, the processor's ASHIFT: for a
// count of -31..-1, shift_right by -count; for 0..31, value * 2^count wrapped
// to 32 bits, as an unsigned shift wraps (shift_left is the saturating one). Other counts are
// undefined and differ between host and device. One instruction on the device
// whichever way the count goes; like the helpers above, it never reads, writes
// or saves ASTAT.
/// @brief Arithmetic right shift for negative counts and wrapping left shift otherwise.
/// @param value Signed fixed-point input in Q31.
/// @param count Shift distance in bits within the word width.
/// @return Fixed-point result in the declared word width.
__attribute__((always_inline)) inline i32 shift(i32 value, i32 count)
{
    if (count < 0) {
        return shift_right(value, static_cast<u32>(-count));
    }
    const u32 bits = static_cast<u32>(value) << count;
    return bits > static_cast<u32>(maximum) ? -static_cast<i32>(~bits) - 1 : static_cast<i32>(bits);
}
} // namespace q31
} // namespace detail
} // namespace opxy
