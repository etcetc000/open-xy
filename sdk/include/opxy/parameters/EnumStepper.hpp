/// @file
#pragma once
#include <opxy/player/Choice.hpp>

namespace opxy::parameters {
/// Discrete player knob turns, without acceleration. Values land at bucket centres.
struct EnumStepper {
    /// @param value Current signed position word.
    /// @param choices Player choice count, 2 through 255.
    /// @param detents Signed physical steps. Large deltas saturate instead of wrapping.
    /// @return The edited word, or the original word for zero movement or an invalid count.
    static constexpr i32 turn(i32 value, u32 choices, i32 detents)
    {
        constexpr u32 kMaxChoices = 255;
        if (choices < 2 || choices > kMaxChoices || detents == 0) {
            return value;
        }
        const i32 index = static_cast<i32>(player::choice(value, choices));
        const i32 last = static_cast<i32>(choices - 1);
        const i32 next = detents <= -index ? 0 : detents >= last - index ? last : index + detents;
        const u32 width = 0x7fffffffu / choices;
        return static_cast<i32>(static_cast<u32>(next) * width + width / 2);
    }
};
} // namespace opxy::parameters
