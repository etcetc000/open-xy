/// @file
#pragma once
#include <opxy/core/Types.hpp>

namespace opxy {
namespace player {
/// @param value Raw signed control word.
/// @param choices Number of choices.
/// @return Player choice index or zero for fewer than two choices.
constexpr u32 choice(i32 value, u32 choices)
{
    if (choices < 2) {
        return 0;
    }
    const u32 bucket = ((static_cast<u32>(value < 0 ? 0 : value) >> 16) * choices) >> 15;
    return bucket < choices ? bucket : choices - 1;
}
} // namespace player
} // namespace opxy
