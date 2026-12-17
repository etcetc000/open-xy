#pragma once
#include <opxy/core/Types.hpp>

namespace opxy {
namespace player {
// An enum word's choice, 0..choices-1, as the SDK steps it: e.g.
// choice(controls.shift_value[0], 5). 0 for fewer than two choices.
inline u32 choice(i32 value, u32 choices)
{
    if (choices < 2) {
        return 0;
    }
    const u32 bucket = ((static_cast<u32>(value < 0 ? 0 : value) >> 16) * choices) >> 15;
    return bucket < choices ? bucket : choices - 1;
}
} // namespace player
} // namespace opxy
