/// @file

// A list for the screens with fixed room, enough for any build's own machines, that goes on in
// memory from the machine loader's heap: how many mods are installed is not known to a build.
#pragma once
#include <opxy/types.hpp>

/// @brief Memory from the loader's heap. On a task that may wait, never the sequencer or an audio
/// callback.
/// @param old A block to give back first, or null.
/// @param bytes The new block's size, or 0 for none.
/// @return The block, or null: none asked for, no memory, or no loader in the build.
extern "C" void* sdkLoaderMemory(void* old, opxy::u32 bytes) __asm__("sdk_loader_memory");

namespace opxy {
namespace platform {
/// The list. Declare it as a zero-initialized static. It keeps the memory it has taken.
/// @tparam T What it holds, copied bytewise when the list moves.
/// @tparam N Its fixed room.
template <class T, u32 N> struct GrownList {
    T fixed[N]; ///< The fixed room.
    T* block;   ///< The memory that replaced it, or null.
    u32 room;   ///< How many `block` has room for.
    /// @brief Where the items are, until the next call of fits.
    /// @return The first.
    T* items()
    {
        return block ? block : fixed;
    }
    /// @brief One of the items.
    /// @param i Its place.
    /// @return It.
    T& operator[](u32 i)
    {
        return items()[i];
    }
    /// @brief Make room.
    /// @param count How many items there will be.
    /// @return False, with nothing changed, without the memory.
    bool fits(u32 count)
    {
        u32 has = block ? room : N;
        if (count <= has) {
            return true;
        }
        const u32 more = count > 2 * has ? count : 2 * has;
        T* const next = static_cast<T*>(sdkLoaderMemory(nullptr, more * sizeof(T)));
        if (!next) {
            return false;
        }
        __builtin_memcpy(static_cast<void*>(next), items(), has * sizeof(T));
        if (block) {
            sdkLoaderMemory(block, 0);
        }
        block = next;
        room = more;
        return true;
    }
};
} // namespace platform
} // namespace opxy
