// The factory publishes successful constructions, including same-address reuse.
// Only the sequencer observes the published counters and current slot occupancy.
#pragma once
#include <opxy/types.hpp>
namespace opxy { namespace platform {
class PlayerLifetimes {
    volatile u32 built[8] = {};
    u32 seen[8] = {};
    u32 present = 0;
public:
    void constructed(u32 track) {
        if (track < 8) built[track] = built[track] + 1;
    }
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
