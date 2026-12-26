// Stock's application heap (TrackControlProject.cpp takes its held blocks there) as the host's, counting what is taken.
#pragma once
#include <cstdint>
#include <cstdlib>
namespace host_heap {
inline unsigned words[2] = {1, 1};  // its mutex and pool
inline int blocks;                  // taken and not given back
inline bool full;
inline void lock(unsigned, int) {}
inline void unlock(unsigned, unsigned, unsigned, unsigned) {}
inline void* take(unsigned, unsigned bytes) {
    if (full) return nullptr;
    ++blocks;
    return std::malloc(bytes);
}
inline void give(void* block) { --blocks; std::free(block); }
// The double at a stock address, or 0 for another's.
inline std::uintptr_t at(std::uintptr_t address) {
    switch (address) {
    case 0x08036aa4: return reinterpret_cast<std::uintptr_t>(&words[0]);
    case 0x08036aa8: return reinterpret_cast<std::uintptr_t>(&words[1]);
    case 0x8c03e6f4: return reinterpret_cast<std::uintptr_t>(&lock);
    case 0x8c03e9c8: return reinterpret_cast<std::uintptr_t>(&unlock);
    case 0x8c048788: return reinterpret_cast<std::uintptr_t>(&take);
    case 0x8d4d2910: return reinterpret_cast<std::uintptr_t>(&give);
    }
    return 0;
}
}
