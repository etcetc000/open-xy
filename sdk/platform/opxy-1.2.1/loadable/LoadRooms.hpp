/// @file
/// @brief A loaded player's room with the project service: what its manifest states, and a big
/// room's buffers from the loader's heap, which the slot's waiting player and the player itself
/// share.
#pragma once

#include "LoadHeap.hpp"
#include "LoadStandIns.hpp"

namespace {
// A player in a .xymod file brings no buffers of the project service's
// (adapters.player_saved_values): its slot's are here. Its manifest states its room and extra state
// (`player`, LoadManifest.hpp), which a start reads for the waiting player as well (LoadPackage.hpp
// readManifest). A big room (above the default) takes its buffers when the file is placed, or when
// bytes a project companion gives the slot outgrow the service's own. A slot whose file stated
// nothing (missing, off, or refused before its manifest was read) takes none: its player cannot
// run, so a track's entry for it is spilled, a block of what the entry holds
// (sdk_loader_player_spill), which saves write again as it came. So is an entry whose room the heap
// or the budget refuses. Rooms go back to the heap with the slot's part, once no track keeps
// anything of the player; a slot whose part was never placed keeps one until the restart. Rooms not
// counted by a placed slot and spilled entries count against the GUI budget (player_rooms_apart).
// When neither can be had, the project's bytes for that player are lost at its next save, and
// stock's popup says so.

// BEGIN player rooms
/// The most a loaded player's save may write, and its extra state (definitions.py
/// PROJECT_STATE_MOST, STATE_EXTRA_MOST): what this base serves.
const u32 kRoomMost = contract::kPlayerRoomMost;
static_assert(contract::kPlayerRoomDefault == opxy::player::project_state_bytes,
              "A player's default room");
/// What a waiting player's State holds of the saved bytes; the rest is in its track's bank.
const u32 kHeld = sizeof(SavedBytes::bytes);
/// The block of a big room of `bytes`: the service's buffers (opxy/player.hpp project_room_bytes),
/// a buffer the size of the room, and the banks of the bytes past what a State holds.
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
    return slots[k].pool == contract::Players ? &waiting_players[k] : nullptr;
}
/// The stand-in of the slot with this ID, or null.
/// @param id The ID, not necessarily ended by a NUL.
/// @param length Its characters.
/// @return It.
WaitingPlayer* waitingNamed(const char* id, u32 length)
{
    const u32 k = slotNamed(contract::Players, id, length);
    return k < slot_count ? &waiting_players[k] : nullptr;
}
/// What stock's popup says when a project's bytes for a loaded player could not be kept.
const char kRoomsLost[] = "players not kept";
/// A project's bytes for a loaded player could not be kept since the popup last said so.
bool rooms_lost;
/// Whether `bytes` more fit the GUI budget beside what is loaded.
/// @param bytes The bytes.
/// @return Whether they fit.
bool roomInBudget(u32 bytes)
{
    return countedNow(true) + bytes <= guiBudget();
}
/// The bytes slot s counts against the GUI budget for its room once placed: its file states them.
/// @param s The slot.
/// @return Those bytes.
u32 roomCounted(const Slot& s)
{
    u32 tail;
    return s.playerKnown ? roomBlock(s.playerRoom, tail) : 0;
}
/// A big room's buffers for a stand-in, from the loader's heap, zeroed (no staged copy). On the
/// worker.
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
    // A placed slot counts its room already (placeMachine); any other counts it apart, within the
    // budget.
    const bool apart = !slots[w.k].placed;
    if (apart && !roomInBudget(size)) {
        return false;
    }
    u8* const block = static_cast<u8*>(heapKeep(size));
    if (!block) {
        return false;
    }
    if (apart) {
        w.apart = size;
        player_rooms_apart += size;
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
    if (w && w->apart) { // taken for a project before: the slot counts it from here on
        player_rooms_apart -= w->apart;
        w->apart = 0;
    }
    return !w || !s.playerKnown || s.playerRoom <= opxy::player::project_state_bytes ||
           makeRoom(*w, s.playerRoom);
}
/// GUI, before slot k's part goes back: its room's buffers too, once no track has its waiting
/// player or a copy of its State, which may hold bytes in them. Else they stay for the next time it
/// is placed.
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
            if (!w->apart) { // kept with the part gone: counted apart from here on
                u32 tail;
                w->apart = roomBlock(w->room.bytes, tail);
                player_rooms_apart += w->apart;
            }
            return;
        }
    }
    // Off the count before the project service puts what it still needs of the room in blocks of
    // their own: the placed slot counts it until giveBack.
    const u32 counted = w->apart ? 0 : roomCounted(slots[k]);
    player_rooms_apart -= w->apart + counted;
    w->apart = 0;
    sdk_player_project_forget(&w->room);
    player_rooms_apart += counted;
    u8* const block = w->block;
    w->block = w->give = w->banks = nullptr;
    w->room.room = nullptr;
    w->tail = 0;
    opxy::platform::barrier();
    heapGiveKept(block);
}
// END player rooms
} // namespace

// BEGIN player room answers
// The project service's question: a loaded player's room (documented in Players.hpp).
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
const opxy::platform::PlayerRoom* sdk_loader_player_room(const char* id, opxy::u32 length,
                                                         opxy::u32 make)
{
    WaitingPlayer* const w = waitingNamed(id, length);
    if (!w) {
        return nullptr;
    }
    const Slot& s = slots[w->k];
    // Only a slot whose file stated a big room takes one for a project: any other's player cannot
    // run. Without it the project service spills the bytes, and the spill says when that fails.
    if (!w->block && make && s.playerKnown && s.playerRoom > opxy::player::project_state_bytes) {
        makeRoom(*w, s.playerRoom);
    }
    if (w->block) {
        return &w->room;
    }
    // Without buffers: the room its file states, unless that is the default with no extra state, as
    // built in.
    if (!s.playerKnown || (s.playerRoom == opxy::player::project_state_bytes && !s.playerExtra)) {
        return nullptr;
    }
    w->room = {s.id, s.playerRoom, s.playerRoom > opxy::player::project_state_bytes, nullptr};
    return &w->room;
}

// The project companion's question: whose type a player number is (documented in Players.hpp).
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
const char* sdk_loader_player_id(opxy::u32 type)
{
    const u32 k = slotNumbered(contract::Players, type);
    return k < slot_count ? slots[k].id : nullptr;
}
// The project service's question: whether a player isn't here (documented in Players.hpp).
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
opxy::u32 sdk_loader_player_missing(opxy::u32 type)
{
    const u32 k = slotNumbered(contract::Players, type);
    return k >= planned_count && k < slot_count;
}
// What finds a player by its type (documented in Players.hpp).
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
const opxy::platform::Player* sdk_loader_player(opxy::u32 type)
{
    const u32 k = slotNumbered(contract::Players, type);
    return k < slot_count ? playerAt(k) : nullptr;
}

// What finds a control machine by its engine (documented in TrackControl.hpp).
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
const opxy::platform::ControlMachine* sdk_loader_control(opxy::u32 engine)
{
    const u32 k = slotNumbered(contract::Engines, engine);
    return k < slot_count ? slots[k].control : nullptr;
}

// The project service's question: the bytes copied beside a copy of a player's State (documented in
// Players.hpp).
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
opxy::u32 sdk_loader_player_extra(const opxy::platform::Player* p, opxy::u32 track,
                                  const opxy::u8** from, opxy::u8** to)
{
    const u32 k = slotNumbered(contract::Players, p->type());
    if (k == slot_count) {
        return 0;
    }
    const WaitingPlayer& w = waiting_players[k];
    const Slot& s = slots[k];
    if (p == &w.player) { // the stand-in: what it keeps past its State
        if (!w.banks || !w.tail) {
            return 0;
        }
        const __SIZE_TYPE__ bank = alignUp(w.tail, 4);
        *from = w.banks + track * bank;
        *to = w.banks + opxy::platform::kTracks * bank;
        return w.tail;
    }
    if (!s.made || !s.playerExtra || p != s.player) {
        return 0;
    }
    const auto* const more = reinterpret_cast<const opxy::platform::PlayerSavedMore*>(p->saved);
    if (!more || !more->extra_bank) { // its own extra state
        return 0;
    }
    *from = more->extra_bank(track);
    *to = more->extra_bank(opxy::platform::kTracks);
    return s.playerExtra;
}

// The project service's question: a spilled entry's block (documented in Players.hpp). Each block
// opens with its size, so it is given back and taken off the count exactly.
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
opxy::u8* sdk_loader_player_spill(const char* id, opxy::u32 length, opxy::u8* old, opxy::u32 bytes)
{
    u32* const was = old ? reinterpret_cast<u32*>(old) - 1 : nullptr;
    const auto give = [](u32* block) {
        player_rooms_apart -= *block + 4;
        heapGiveKept(block);
    };
    if (!bytes) {
        if (was) {
            give(was);
        }
        return nullptr;
    }
    if (length && (!waitingNamed(id, length) || bytes > kRoomMost)) {
        return nullptr;
    }
    u32* const block = roomInBudget(bytes + 4) ? static_cast<u32*>(heapKeep(bytes + 4)) : nullptr;
    if (!block) {
        rooms_lost = true;
        return nullptr;
    }
    *block = bytes;
    player_rooms_apart += bytes + 4;
    if (was) {
        __builtin_memcpy(block + 1, old, *was < bytes ? *was : bytes);
        give(was);
    }
    return reinterpret_cast<opxy::u8*>(block + 1);
}

namespace {
/// GUI frames: stock's popup says a project's bytes for a loaded player could not be kept, for two
/// seconds, as ProjectLoad.cpp's notice does, once stock's own popup has gone.
void noteRoomsLost()
{
    if (!rooms_lost || stock<int()>(OPXY_STOCK(8d5492b0))()) {
        return;
    }
    rooms_lost = false;
    stock<void(const char*, u32, u32, u32)>(OPXY_STOCK(8d549168))(kRoomsLost, 1, 0, 0x40000000u);
}
} // namespace
// END player room answers
