/// @file
/// @brief A min/max outline of the selected sample, for display callbacks only.
#pragma once
#include <opxy/sampling/SampleOverview.hpp>
#include <opxy/ui/ExtendedFrame.hpp>

namespace opxy::ui {
/// Draw in a local box from x=0 to x=1 and y=-1 to y=1, in Q10. Transform the
/// path node to place the waveform. Preserve extrema when combining bins.
/// @see timestretch for rendering sample overviews.
struct Waveform {
    /// Use an even number of points. The upper edge goes forward, the lower
    /// edge returns. Empty or unavailable input clears the path.
    /// @param path Card path available for the duration of this call.
    /// @param sample Borrowed PCM view.
    template <u32 Points>
    static void outline(draw::CountedPath<Points>& path, const draw::SampleOverview& sample)
    {
        static_assert(Points >= 4 && Points % 2 == 0 && Points <= 2 * draw::overview_bins);
        constexpr u32 kColumns = Points / 2;
        // The renderer caches geometry by a nonzero key. Direction can change
        // while the underlying sample generation stays the same.
        path.key = sample.generation ^ (sample.reverse ? 0x80000000u : 0);
        if (!path.key) {
            path.key = 1;
        }
        path.count = 0;
        if (!sample.assigned || !sample.loaded || !sample.frames) {
            return;
        }
        for (u32 column = 0; column < kColumns; ++column) {
            const u32 start = column * draw::overview_bins / kColumns;
            const u32 end = (column + 1) * draw::overview_bins / kColumns;
            i32 low = 32767;
            i32 high = -32768;
            for (u32 i = start; i < end; ++i) {
                const u32 bin = sample.reverse ? draw::overview_bins - i - 1 : i;
                low = sample.low[bin] < low ? sample.low[bin] : low;
                high = sample.high[bin] > high ? sample.high[bin] : high;
            }
            const i32 x = static_cast<i32>(column * draw::unit / (kColumns - 1));
            path.points[column] = {x, -high / 32};
            path.points[Points - column - 1] = {x, -low / 32};
        }
        path.count = Points;
    }
};
} // namespace opxy::ui
