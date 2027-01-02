/// @file

#pragma once
#include <opxy/core/Types.hpp>

namespace opxy {
namespace detail {
namespace divide {
// SDK-owned platform boundary. Engine source always calls the same operation.
//
// The exact quotient n / d when the divisor is below 32768 and the quotient
// below 65536 (n < d * 65536); the caller checks both, as any other values
// are undefined. On the device this is 17 single-cycle divide steps inline,
// where a general 32-bit division is a call of tens of cycles. Typical uses
// are sub-sample positions: a phase past an edge over a 16-bit increment.
/// @brief SDK-owned platform boundary.
/// @param n Input to the current conversion.
/// @param d Operand 2 in the stock calling convention.
/// @return The encoded result `n / d`.
inline u32 quotient16(u32 n, u32 d)
{
    return n / d;
}
} // namespace divide
} // namespace detail
} // namespace opxy
