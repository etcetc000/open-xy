/// @file
/// @brief A loaded player's room with the project service: what its manifest states, and a big room's buffers
/// from the loader's heap, which the slot's waiting player and the player itself share.
#pragma once

#include "LoadHeap.hpp"
#include "LoadStandIns.hpp"

namespace {
// A player in a .xymod file brings no buffers of the project service's (adapters.player_saved_values): its slot's
// are here. Its manifest states its room and extra state (`player`, LoadManifest.hpp), which a start reads for the
// waiting player as well (LoadPackage.hpp readManifest). A big room (above the default) takes its buffers when the
// file is placed, or when bytes a project companion gives the slot outgrow the service's own; a slot whose file
// stated nothing (missing, off, or refused before its manifest was read) then takes the most a player may declare,
// so a project keeps its bytes for a player that is not there. They go back to the heap with the slot's part, once
// no track keeps anything of the player; a slot whose part was never placed keeps them until the restart.

// BEGIN player rooms
/// The most a loaded player's save may write, and its extra state (definitions.py PROJECT_STATE_MOST,
/// STATE_EXTRA_MOST): what this base serves.
const u32 kRoomMost = contract::kPlayerRoomMost;
static_assert(contract::kPlayerRoomDefault == opxy::player::project_state_bytes, "A player's default room");
/// What a waiting player's State holds of the saved bytes; the rest is in its track's bank.
const u32 kHeld = sizeof(SavedBytes::bytes);
/// The block of a big room of `bytes`: the service's buffers (opxy/player.hpp project_room_bytes), a buffer the
/// size of the room, and the banks of the bytes past what a State holds.
/// @param bytes The room.
/// @param tail Set to the banks' bytes each.
/// @return The block's bytes, 0 for a room that is not big.
u32 roomBlock(u32 bytes, u32& tail)
{
    tail = bytes > kHeld ? bytes - kHeld : 0;
    if (bytes <= opxy::player::project_state_bytes) {
        return 0;
    }
    return opxy::player::project_room_bytes(bytes) + alignUp(bytes, 4) +
           (opxy::platform::kTracks + 1) * alignUp(tail, 4);
}
/// The stand-in of slot k, or null.
/// @param k The slot.
/// @return It.
WaitingPlayer* waitingOf(u32 k)
{
    for (u32 i = 0; i < waiting_count; ++i) {
        if (waiting_players[i].k == k) {
            return &waiting_players[i];
        }
    }
    return nullptr;
}
/// The stand-in of the slot with this ID, or null.
/// @param id The ID, not necessarily ended by a NUL.
/// @param length Its characters.
/// @return It.
WaitingPlayer* waitingNamed(const char* id, u32 length)
{
    for (u32 i = 0; i < waiting_count; ++i) {
        const char* const own = slots[waiting_players[i].k].id;
        u32 n = 0;
        while (n < length && own[n] && own[n] == id[n]) {
            ++n;
        }
        if (n == length && !own[n]) {
            return &waiting_players[i];
        }
    }
    return nullptr;
}
/// The room slot s's file states, or the most for one that stated nothing.
/// @param s The slot.
/// @return Its bytes.
u32 statedRoom(const Slot& s)
{
    return s.playerKnown ? s.playerRoom : kRoomMost;
}
/// The bytes slot s counts against the GUI budget for its room once placed: its file states them.
/// @param s The slot.
/// @return Those bytes.
u32 roomCounted(const Slot& s)
{
    u32 tail;
    return s.playerKnown ? roomBlock(s.playerRoom, tail) : 0;
}
/// A big room's buffers for a stand-in, from the loader's heap, zeroed (no staged copy). On the worker.
/// @param w The stand-in.
/// @param bytes The room.
/// @return Whether it has them.
bool makeRoom(WaitingPlayer& w, u32 bytes)
{
    if (w.block) {
        return true;
    }
    u32 tail;
    const u32 size = roomBlock(bytes, tail);
    if (!size) {
        return false;
    }
    u8* const block = static_cast<u8*>(heapKeep(size));
    if (!block) {
        return false;
    }
    __builtin_memset(block, 0, size);
    w.give = block + opxy::player::project_room_bytes(bytes);
    w.banks = w.give + alignUp(bytes, 4);
    w.tail = tail;
    w.room = {slots[w.k].id, bytes, true, block};
    opxy::platform::barrier();
    w.block = block;
    return true;
}
/// GUI, when a player's file is placed: the buffers of the big room it states.
/// @param k The slot.
/// @return False when the heap has no room for them.
bool placeRoom(u32 k)
{
    const Slot& s = slots[k];
    WaitingPlayer* const w = waitingOf(k);
    return !w || !s.playerKnown || s.playerRoom <= opxy::player::project_state_bytes || makeRoom(*w, s.playerRoom);
}
/// GUI, before slot k's part goes back: its room's buffers too, once no track has its waiting player or a copy of
/// its State, which may hold bytes in them. Else they stay for the next time it is placed.
/// @param k The slot.
void freeRoom(u32 k)
{
    WaitingPlayer* const w = waitingOf(k);
    if (!w || !w->block) {
        return;
    }
    for (u32 track = 0; track < opxy::platform::kTracks; ++track) {
        const void* state;
        const opxy::i32* words;
        if (opxy::platform::player_object(track, w->table) ||
            opxy::platform::player_kept(track, slots[k].number, &state, &words)) {
            return;
        }
    }
    sdk_player_project_forget(&w->room);
    u8* const block = w->block;
    w->block = w->give = w->banks = nullptr;
    w->room.room = nullptr;
    w->tail = 0;
    opxy::platform::barrier();
    heapGiveKept(block);
}
// END player rooms
} // namespace

/// The project service's question (Players.hpp): a loaded player's room.
/// @param id The machine ID.
/// @param length Its characters.
/// @param make Whether to take a big room's buffers now.
/// @return The room, or null.
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
const opxy::platform::PlayerRoom* sdk_loader_player_room(const char* id, opxy::u32 length, opxy::u32 make)
{
    WaitingPlayer* const w = waitingNamed(id, length);
    if (!w) {
        return nullptr;
    }
    const Slot& s = slots[w->k];
    if (!w->block && make && statedRoom(s) > opxy::player::project_state_bytes) {
        makeRoom(*w, statedRoom(s));
    }
    if (w->block) {
        return &w->room;
    }
    // Without buffers: the room its file states, unless that is the default with no extra state, as built in.
    if (!s.playerKnown || (s.playerRoom == opxy::player::project_state_bytes && !s.playerExtra)) {
        return nullptr;
    }
    w->room = {s.id, s.playerRoom, s.playerRoom > opxy::player::project_state_bytes, nullptr};
    return &w->room;
}

/// The project service's question (Players.hpp): the bytes copied beside a copy of a player's State.
/// @param p The player.
/// @param track The track.
/// @param from Set to the track's bytes.
/// @param to Set to the copy's.
/// @return Their count, 0 for none.
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
opxy::u32 sdk_loader_player_extra(const opxy::platform::Player* p, opxy::u32 track, const opxy::u8** from,
                                  opxy::u8** to)
{
    for (u32 i = 0; i < waiting_count; ++i) {
        const WaitingPlayer& w = waiting_players[i];
        const Slot& s = slots[w.k];
        if (p == &w.player) { // the stand-in: what it keeps past its State
            if (!w.banks || !w.tail) {
                return 0;
            }
            *from = w.banks + track * alignUp(w.tail, 4);
            *to = w.banks + opxy::platform::kTracks * alignUp(w.tail, 4);
            return w.tail;
        }
        if (s.made && s.made->player && s.playerExtra && p == s.made->player->player()) { // its own extra state
            const auto* const more = reinterpret_cast<const opxy::platform::PlayerSavedMore*>(p->saved);
            if (!more || !more->extra_bank) {
                return 0;
            }
            *from = more->extra_bank(track);
            *to = more->extra_bank(opxy::platform::kTracks);
            return s.playerExtra;
        }
    }
    return 0;
}
