/// @file
#pragma once
#include <opxy/core/Types.hpp>

#include <cstring>

namespace opxy {
// Fixed storage, serialized callback ownership. No heap or locks. A stolen
// lease becomes invalid; callers choose silence/restrike rather than retaining
// a dangling resource pointer. Owner IDs are nonzero, stable voice indices.
/// Fixed set of resources shared by voices. Check ownership before each use.
template <class Resource, u32 Count> struct LeasePool {
    static_assert(Count > 0 && Count <= 256, "Bounded lease capacity required");
    /// Preallocated objects shared by serialized voice callbacks.
    Resource resources[Count];
    /// Stable voice ID per object, zero for a free slot.
    u32 owners[Count];
    /// Last acquisition time used to choose a victim.
    u32 stamps[Count];
    /// Wrapping acquisition counter for the pool.
    u32 clock;

    /// @brief Look up a live lease without changing its age.
    /// @param owner Nonzero voice identity.
    /// @param lease One-based slot token, zero if unassigned.
    /// @return Borrowed slot, or null after invalidation or theft.
    Resource* get(u32 owner, u32 lease)
    {
        return owner && lease && lease <= Count && owners[lease - 1] == owner
                   ? &resources[lease - 1]
                   : nullptr;
    }
    /// @brief Free a slot only if it still belongs to this voice.
    /// @param owner Nonzero voice identity.
    /// @param lease One-based slot token, zero if unassigned.
    void release(u32 owner, u32 lease)
    {
        if (get(owner, lease)) {
            owners[lease - 1] = 0;
        }
    }
    /// @brief Refresh ownership or choose a free or least recently used slot.
    /// @param owner Nonzero voice identity.
    /// @param lease One-based slot token, zero if unassigned.
    /// @return One-based lease, or zero for an invalid owner.
    u32 acquire(u32 owner, u32 lease)
    {
        if (!owner) {
            return 0;
        }
        ++clock;
        if (get(owner, lease)) {
            stamps[lease - 1] = clock;
            return lease;
        }
        u32 chosen = 0;
        for (u32 i = 0; i < Count; ++i) {
            if (!owners[i]) {
                chosen = i;
                break;
            }
            if (clock - stamps[i] > clock - stamps[chosen]) {
                chosen = i;
            }
        }
        std::memset(&resources[chosen], 0, sizeof(Resource));
        owners[chosen] = owner;
        stamps[chosen] = clock;
        return chosen + 1;
    }
};
} // namespace opxy
