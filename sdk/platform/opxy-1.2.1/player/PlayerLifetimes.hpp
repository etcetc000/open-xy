/// @file

// The factory publishes successful constructions, including same-address reuse.
// Only the sequencer observes the published counters and current slot occupancy.
#pragma once
#include <opxy/types.hpp>
namespace opxy { namespace platform {
/// Per-player lifecycle state used to handle rebuilds and resets.
class PlayerLifetimes {
    /// Fixed storage for built in player activation and reset.
    volatile u32 built[8] = {};
    /// The current generation has already been observed.
    u32 seen[8] = {};
    /// Whether the track still owns this player.
    u32 present = 0;
public:
    /// @brief Handle constructed during player activation and reset.
    /// @param track Zero-based stock track index.
    void constructed(u32 track) {
        if (track < 8) built[track] = built[track] + 1;
    }
    /// @brief Resolve changes for player activation and reset.
    /// @param live Current value before temporary overrides.
    /// @return Changes in the representation used by player activation and reset.
    template<class Present> u32 changes(Present live) {
        u32 now = 0, replaced = 0;
        for (u32 t = 0; t < 8; ++t) {
            const u32 bit = 1u << t;
            if (live(t)) now |= bit;
            const u32 current = built[t];
            if (seen[t] != current) replaced |= bit;
            seen[t] = current;
        }
        const u32 changed = (present ^ now) | replaced;
        present = now;
        return changed;
    }
};
}}
