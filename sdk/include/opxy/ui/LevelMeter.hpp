/// @file
/// @brief Linear meter lengths from the stock level snapshot.
#pragma once
#include <opxy/ui/OutputLevels.hpp>

namespace opxy::ui {
/// Q10 fractions of the full bar length. Multiply by the desired size in pixels
/// to obtain drawing coordinates. An unavailable input gives three empty bars.
/// @see weave for per-frame level indicators.
struct LevelMeter {
    i32 left, right, input;

    static constexpr i32 length(i32 level)
    {
        constexpr u32 kShift = 31 - 10;
        constexpr u32 kHalf = 1u << (kShift - 1);
        return level <= 0 ? 0 : static_cast<i32>((static_cast<u32>(level) + kHalf) >> kShift);
    }
    static constexpr LevelMeter read(const draw::OutputLevels& levels)
    {
        return levels.available ? LevelMeter{length(levels.output_left),
                                             length(levels.output_right), length(levels.input)}
                                : LevelMeter{};
    }
};
} // namespace opxy::ui
