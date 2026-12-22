/// @file
/// @brief Tempo words at the transport boundary.
#pragma once

#include <opxy/core/Types.hpp>

namespace opxy::time {
/// Player cadence derived from the stock sequencer.
using hardware::kPlayerStepsPerQuarter;
/// Stock sequencer resolution, derived from code.
using hardware::kStockTicksPerQuarter;
/// Transport resolution.
using hardware::kTicksPerQuarter96;

/// Tenths of a beat per minute. A zero word represents unavailable tempo.
class Tempo {
public:
    /// @param tenths Raw transport or player tempo word.
    constexpr explicit Tempo(u32 tenths = 0) : tenths_(tenths)
    {
    }

    /// @return True when the transport provided a tempo.
    constexpr bool available() const
    {
        return tenths_ != 0;
    }

    /// @return The original tempo word, with no loss from rounding.
    constexpr u32 tenthsBpm() const
    {
        return tenths_;
    }

    /// @return Whole beats per minute, rounded down.
    constexpr u32 wholeBpm() const
    {
        return tenths_ / hardware::kTempoScale;
    }

private:
    /// Tempo in tenths of one beat per minute.
    u32 tenths_;
};
static_assert(sizeof(Tempo) == sizeof(u32));
} // namespace opxy::time
