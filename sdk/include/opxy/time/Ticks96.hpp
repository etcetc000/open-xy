/// @file
/// @brief Position on the 96-tick transport clock.
#pragma once

#include <opxy/core/Types.hpp>

namespace opxy::time {
/// Transport resolution.
using hardware::kTicksPerQuarter96;

/// Transport ticks wrap modulo 2^32. Player steps use a different clock.
class Ticks96 {
public:
    /// @param ticks Raw transport position.
    constexpr explicit Ticks96(u32 ticks = 0) : ticks_(ticks)
    {
    }

    /// @return Ticks since the start of the transport, modulo 2^32.
    constexpr u32 count() const
    {
        return ticks_;
    }

    /// @return Zero-based position within this quarter note.
    constexpr u32 withinQuarter() const
    {
        return ticks_ % kTicksPerQuarter96;
    }

    /// @param earlier Position on the same continuous clock, at most one wrap ago.
    /// @return Elapsed ticks.
    constexpr u32 since(Ticks96 earlier) const
    {
        return ticks_ - earlier.ticks_;
    }

private:
    /// Elapsed units of one ninety-sixth of a quarter note.
    u32 ticks_;
};
static_assert(sizeof(Ticks96) == sizeof(u32));
} // namespace opxy::time
