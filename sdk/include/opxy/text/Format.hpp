/// @file
#pragma once
#include <opxy/ui/Drawing.hpp>

namespace opxy {
namespace draw {
// Rounded 0..100 caption without a percent sign. The underlying Q31 is unchanged.
/// @brief Write a bounded numeric caption from a normalized control word.
/// @param out Caller-owned destination.
/// @param capacity Storage available to the caller, including any terminator.
/// @param value Source word before conversion.
static inline void header_amount(char* out, u32 capacity, i32 value)
{
    const u32 n = value < 0 ? 0 : ((static_cast<u32>(value) >> 10) * 100 + (1u << 20)) >> 21;
    char number[4];
    u32 at = 0;
    if (n >= 100) {
        number[at++] = '1';
    }
    if (n >= 10) {
        number[at++] = static_cast<char>('0' + n / 10 % 10);
    }
    number[at++] = static_cast<char>('0' + n % 10);
    number[at] = 0;
    copy(out, capacity, number);
}
} // namespace draw
} // namespace opxy
