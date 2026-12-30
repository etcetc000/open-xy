/// @file

#pragma once
#include <opxy/core/Types.hpp>

namespace opxy {
namespace detail {
namespace q15 {
// The product of two 16-bit values held in the low halves of words: a sine
// table entry times an amplitude's top half, say. GCC tends to widen such
// products into 32-bit multiplies, which cost more on the Blackfin; this is
// always the one 16 x 16 multiply.
/// @brief The product of two 16-bit values held in the low halves of words: a sine table entry
/// times an
///     amplitude's top half, say.
/// @param a,b Signed fixed-point input in Q15.
/// @return Fixed-point result in the declared word width.
inline i32 product(i32 a, i32 b)
{
    return static_cast<i32>(static_cast<i16>(a)) * static_cast<i16>(b);
}
/// @brief The top half of a word as a 16-bit value: what product() takes for an amplitude held in
/// Q31.
/// @param word 32-bit field in firmware order.
/// @return Fixed-point result in the declared word width.
inline i32 top(i32 word)
{
    return static_cast<i32>(static_cast<u32>(word) >> 16);
}

// Saturating 1.15 arithmetic: one or two instructions each on the device, and
// the same results on the host. The device forms update the arithmetic flags,
// as any add or multiply does, but never read, write or save ASTAT, so none of
// them changes the rounding mode (see multiply_nearest).
/// Saturating 1.15 arithmetic: one or two instructions each on the device, and the same results on
/// the host.
const i16 maximum = 32767;
/// Observed bound for the current measurement window.
const i16 minimum = -32767 - 1;

/// @brief A word held within the 1.15 range.
/// @param value Signed fixed-point input in Q15.
/// @return Fixed-point result in the declared word width.
inline i16 saturate(i32 value)
{
    return value > maximum ? maximum : value < minimum ? minimum : static_cast<i16>(value);
}

/// @brief Saturate the sum at the representable signed limits.
/// @param a,b Signed fixed-point input in Q15.
/// @return The encoded result `saturate(static_cast<i32>(a) + b)`.
inline i16 add(i16 a, i16 b)
{
    return saturate(static_cast<i32>(a) + b);
}

/// @brief Saturate the difference at the signed limits.
/// @param a,b Signed fixed-point input in Q15.
/// @return The encoded result `saturate(static_cast<i32>(a) - b)`.
inline i16 subtract(i16 a, i16 b)
{
    return saturate(static_cast<i32>(a) - b);
}

// The value shifted left past its redundant sign bits, so its magnitude fills
// the word: 1 becomes 16384, -1 becomes -32768 and 0 stays 0. Any 1.15 value.
/// @brief The value shifted left past its redundant sign bits, so its magnitude fills the word: 1
/// becomes
///     16384, -1 becomes -32768 and 0 stays 0.
/// @param value Signed fixed-point input in Q15.
/// @return Fixed-point result in the declared word width.
inline i16 normalize(i16 value)
{
    if (value == 0) {
        return 0;
    }
    // Double until the bit below the sign differs from it.
    u32 bits = static_cast<u16>(value < 0 ? ~value : value);
    i32 shifted = value;
    while (bits < 0x4000u && shifted != minimum) {
        bits <<= 1;
        shifted *= 2;
    }
    return static_cast<i16>(shifted);
}

// The 1.15 product a * b, truncated toward minus infinity; -1 * -1 saturates
// to maximum. The 1.15 counterpart of q31::multiply.
/// @brief Multiply fixed-point operands and return the fractional product.
/// @param a,b Signed fixed-point input in Q15.
/// @return Fixed-point result in the declared word width.
inline i16 multiply(i16 a, i16 b)
{
    const i32 product = static_cast<i32>(a) * b;
    // Floor division by 2^15, without an implementation-defined signed shift.
    return saturate(product >= 0 ? product / 32768 : -1 - (-1 - product) / 32768);
}

// The 1.15 product a * b rounded to the nearest step; -1 * -1 saturates to
// maximum. On the device it is the processor's rounding multiply in whatever
// rounding mode is current; it never reads or sets the mode. An exact tie
// rounds by that mode (docs/api.md); the host takes the even neighbour. Do not
// depend on which way a tie falls.
/// @brief The 1.15 product a * b rounded to the nearest step; -1 * -1 saturates to maximum.
/// @param a,b Signed fixed-point input in Q15.
/// @return Fixed-point result in the declared word width.
inline i16 multiply_nearest(i16 a, i16 b)
{
    const i32 product = static_cast<i32>(a) * b;
    i32 quotient = product >= 0 ? product / 32768 : -1 - (-1 - product) / 32768;
    const u32 rest = static_cast<u32>(product) & 32767u;
    if (rest > 16384u || (rest == 16384u && (quotient & 1))) {
        ++quotient;
    }
    return saturate(quotient);
}

// More of the processor's own 16-bit operations, one instruction each
// on the device and the same results on the host, so code that wants exactly
// that instruction calls a helper rather than writing assembly. Like the
// helpers above, each one that is an instruction declares the arithmetic flags
// changed and never reads, writes or saves ASTAT. They are always_inline so that
// even an unoptimized build never turns one into a call.

// Half of a 1.15 value rounded toward minus infinity, as an arithmetic shift
// right by one does: the 1.15 counterpart of q31::half.
/// @brief Halve a signed sample with arithmetic rounding toward negative infinity.
/// @param value Signed fixed-point input in Q15.
/// @return Fixed-point result in the declared word width.
__attribute__((always_inline)) inline i16 half(i16 value)
{
    return static_cast<i16>(value / 2 - (value < 0 && value % 2 != 0));
}

// a - b wrapped to 16 bits rather than saturated: 32767 - -1 is -32768. The
// processor's plain 16-bit subtract; subtract is the saturating one.
/// @brief A - b wrapped to 16 bits rather than saturated: 32767 - -1 is -32768.
/// @param a,b Signed fixed-point input in Q15.
/// @return Fixed-point result in the declared word width.
__attribute__((always_inline)) inline i16 subtract_wrapped(i16 a, i16 b)
{
    const i32 bits = (static_cast<i32>(a) - b) & 0xffff;
    return static_cast<i16>(bits > maximum ? bits - 0x10000 : bits);
}

// A pair: two 1.15 values in one word, low in bits 0..15 and high in bits
// 16..31, such as a stereo frame. low and high read the halves; pack makes a
// pair; multiply_pair and add_pair work on both halves in one instruction, each
// half exactly as multiply or add.
/// @brief Sign-extend the requested halfword from a packed sample pair.
/// @param pair Related values processed together.
/// @return Fixed-point result in the declared word width.
__attribute__((always_inline)) inline i16 low(u32 pair)
{
    return static_cast<i16>(static_cast<u16>(pair));
}
/// @brief Sign-extend the requested halfword from a packed sample pair.
/// @param pair Related values processed together.
/// @return Fixed-point result in the declared word width.
__attribute__((always_inline)) inline i16 high(u32 pair)
{
    return static_cast<i16>(static_cast<u16>(pair >> 16));
}

// The pair of two 1.15 values: first in the low half, second in the high half.
/// @brief Combine two halfword samples without changing their bits.
/// @param first Endpoint of the selected range.
/// @param second Additional field in the stock calling convention.
/// @return Fixed-point result in the declared word width.
__attribute__((always_inline)) inline u32 pack(i16 first, i16 second)
{
    return static_cast<u16>(first) | static_cast<u32>(static_cast<u16>(second)) << 16;
}

// Each half of a pair times b, as multiply: truncated, -1 * -1 saturating.
/// @brief Apply the same fractional gain independently to both lanes.
/// @param pair Related values processed together.
/// @param b Signed fixed-point input in Q15.
/// @return Fixed-point result in the declared word width.
__attribute__((always_inline)) inline u32 multiply_pair(u32 pair, i16 b)
{
    return pack(multiply(low(pair), b), multiply(high(pair), b));
}

// The halves of two pairs added, each saturating as add does.
/// @brief Saturate two parallel sums without cross-lane carry.
/// @param a,b Signed fixed-point input in Q15.
/// @return Fixed-point result in the declared word width.
__attribute__((always_inline)) inline u32 add_pair(u32 a, u32 b)
{
    return pack(add(low(a), low(b)), add(high(a), high(b)));
}
} // namespace q15
} // namespace detail
} // namespace opxy
