// Opt-in note-player root ownership, independent of stock's sounding records.
#pragma once
#include "player_plans.hpp"
namespace opxy { namespace platform {
struct PlayerRoots {
    u32 bits[4];
    bool owns(u32 root) const { return root < 128 && (bits[root / 32] & (1u << (root % 32))); }
    void take(u32 root) { if (root < 128) bits[root / 32] |= 1u << (root % 32); }
    void forget(u32 root) { if (root < 128) bits[root / 32] &= ~(1u << (root % 32)); }
    void clear() { for (u32 i = 0; i < 4; ++i) bits[i] = 0; }
};
// The stock object ends below 0x480, and State starts at 0x800 (players.cpp).
// The transient ledger is outside both and outside all lifecycle kept copies.
const u32 kPlayerRootsOffset = 0x7f0;
static_assert(kPlayerRootsOffset >= 0x480 && kPlayerRootsOffset + sizeof(PlayerRoots) <= 0x800,
              "Root ownership overlaps the stock object or State");
inline PlayerRoots& player_roots(void* object) {
    return *reinterpret_cast<PlayerRoots*>(static_cast<char*>(object) + kPlayerRootsOffset);
}
inline bool player_records_valid(const PlayerChord* records, u32 held) {
    if (held > kPlayerChords) return false;
    for (u32 i = 0; i < held; ++i) if (records[i].count > player::max_tones) return false;
    return true;
}
inline bool player_has_root(const PlayerChord* records, u32 held, u32 root) {
    if (root > 127 || !player_records_valid(records, held)) return false;
    for (u32 i = 0; i < held; ++i) if (records[i].count && records[i].root == root) return true;
    return false;
}
// Replacing an owned root can resume it from a rest. Re-scan after stock
// releases a chord, rather than assuming stock left a hole at the same index.
// Add never creates a new record; EndRoot also revokes the ownership token.
template<class Release> inline void player_owned_update(PlayerRoots& roots, PlayerChord* records, volatile u32& held,
        const player::Update& update, Release release) {
    const u32 root = update.root;
    if (!roots.owns(root) || !valid_player_plan(update.plan) || !player_records_valid(records, held)) return;
    if (update.mode == player::Add) {
        player_store(records, held, root, update.plan, true, true, release);
        return;
    }
    if (update.mode != player::Replace && update.mode != player::EndRoot) return;
    if (update.mode == player::EndRoot) {
        if (update.plan.count) return;
        roots.forget(root);
    }
    if (player_has_root(records, held, root)) release(root);
    if (!update.plan.count || !player_records_valid(records, held) || player_has_root(records, held, root)) return;
    player_store(records, held, root, update.plan, false, false, release);
}
inline PlayerChord* player_root_records(void* object) {
    return reinterpret_cast<PlayerChord*>(static_cast<char*>(object) + kPlayerRecordsAt);
}
inline volatile u32& player_root_count(void* object) {
    return *reinterpret_cast<volatile u32*>(static_cast<char*>(object) + kPlayerHeldAt);
}
}}
