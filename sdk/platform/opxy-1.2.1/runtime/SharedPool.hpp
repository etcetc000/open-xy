/// @file
// The unified memory pool's accounting (SharedPool.cpp), and the counted allocation the
// startup loader takes its synths' memory with. Linked with full memory only.
#pragma once
#include "Stock.hpp"

extern "C" {

/// @brief Runtime accounting for the unified memory pool (diagnostic inspection).
struct PoolState {
    /// Live system allocation bytes, including C library blocks and loaded synths' own.
    opxy::u32 heapUsed;
    /// Live sample allocation bytes.
    opxy::u32 sampleUsed;
    /// Highest observed system allocation total in bytes.
    opxy::u32 heapPeak;
    /// Highest observed sample allocation total in bytes.
    opxy::u32 samplePeak;
    /// Number of failed reserve probes.
    opxy::u32 refused;
    /// Live C library allocation bytes in the shared heap.
    opxy::u32 cUsed;
    /// Bytes of heapUsed that loaded synths hold, or stock will hold for their pages: samples
    /// leave the OS guarantee besides them. 0 without the startup loader.
    opxy::u32 loadedUsed;
};

/// @return Heap counters, exported through the assembly symbol. Changed only under the main heap's
/// mutex.
extern PoolState sdk_pool_state __asm__("sdk_pool_state");

/// @brief Main heap malloc wrapper (called with main heap lock held).
/// @param ms Stock allocator state.
/// @param n Requested size in bytes.
/// @return Allocated storage, or null on failure.
void* sdkPoolHMalloc(void* ms, opxy::u32 n) __asm__("sdk_pool_h_malloc");

/// @brief A loaded mod's block (called with main heap lock held), counted in heapUsed and
/// loadedUsed. It is cut from the high end of the largest free piece, away from the OS's blocks and
/// samples, so that piece is whole again once the block is freed.
/// @param ms Stock allocator state.
/// @param n Requested size in bytes.
/// @return Allocated storage, or null when the largest free piece has no room for it besides what
/// the OS is still to have of its guarantee.
void* sdkPoolLoadedMalloc(void* ms, opxy::u32 n) __asm__("sdk_pool_loaded_malloc");

} // extern "C"

namespace opxy {
namespace platform {

/// Read the allocator header of a live block.
/// @param p Block pointer.
/// @return Chunk size in bytes, including allocator overhead.
inline u32 poolBlockBytes(const void* p)
{
    return static_cast<const u32*>(p)[-1] & ~7u;
}

} // namespace platform
} // namespace opxy
