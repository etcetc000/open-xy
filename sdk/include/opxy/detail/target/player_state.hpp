#pragma once
#include <opxy/core/Types.hpp>
#if OPXY_PLAYER_STATE_EXTRA
namespace opxy {
namespace player {
#if defined(__bfin__)
// Declared in each of the player's units; only the adapter defines it (and a player may not use
// it), so neither may warn: unused, or never defined in the other units.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
__attribute__((unused)) static u8* state_extra(const void* state);
#pragma GCC diagnostic pop
#else
inline u8* state_extra(const void* state)
{
    struct Entry {
        const void* at;
        alignas(4) u8 bytes[OPXY_PLAYER_STATE_EXTRA];
    };
    static Entry table[64];
    static unsigned next;
    for (Entry& e : table) {
        if (e.at == state) {
            return e.bytes;
        }
    }
    Entry& e = table[next++ % 64];
    e.at = state;
    __builtin_memset(e.bytes, 0, sizeof e.bytes);
    return e.bytes;
}
inline void state_extra_copy(const void* to, const void* from)
{
    u8 bytes[OPXY_PLAYER_STATE_EXTRA]; // through a copy: asking for `to` may reuse `from`'s entry
    __builtin_memcpy(bytes, state_extra(from), sizeof bytes);
    __builtin_memcpy(state_extra(to), bytes, sizeof bytes);
}
#endif

} // namespace player
} // namespace opxy
#endif
