/// @file
/// @brief What stock holds for a slot that isn't running: an effect that passes the send on, a
/// player that keeps its saved state, silent voices; and the factories that choose between those
/// and the machine.
#pragma once

#include "../player/Players.hpp"
#include "../runtime/Barrier.hpp"
#include "LoadSlots.hpp"
#include "LoadStock.hpp"

namespace {
// The object in a send whose effect is not activated (abi-1.2.1.md, send effects), in stock's
// 480-byte slot: it leaves the send bus as it is and the dry level full, as stock does for a send
// without one. Stock builds a send's object once, so when the effect is activated this one's own
// process call builds the effect's in its place, between two blocks, as stock would have.

// BEGIN waiting effect
/// The object a send holds while its effect is not activated (audio role), built in stock's
/// 480-byte slot.
struct WaitingEffect {
    /// Its method table, waiting_vtable, where stock expects an effect's.
    const void* const* vtable;
    /// @var k
    /// The effect's slot.
    /// @var send
    /// What stock's init call gave, handed on to the effect's own init.
    u32 k, send;
};
/// Methods 0 and 1: return the object and do nothing.
/// @param self The waiting effect.
/// @return `self`.
void* waitingSelf(void* self)
{
    return self;
}
/// Methods 2, 3 and 6: do nothing.
/// @return 0.
int waitingNothing()
{
    return 0;
}
/// Method 5, stock's init: keep the send for the effect that takes over.
/// @param self The waiting effect.
/// @param send The value stock gives, passed on unchanged.
void waitingInit(void* self, u32 send)
{
    static_cast<WaitingEffect*>(self)->send = send;
}
/// Method 7, the dry level: full, as for a send without an effect.
/// @return The most positive Q31 value.
opxy::i32 waitingDry(void*, const opxy::i32*)
{
    return 0x7fffffff;
}
/// Method 4, a block: leave the bus as it is or, once the effect runs, build its object in this
/// one's place, then init it and process this block with it.
/// @param self The waiting effect.
/// @param left The bus's left samples.
/// @param right The bus's right samples.
/// @param parameters The effect's parameters, handed to its own process call.
void waitingProcess(void* self, opxy::i32* left, opxy::i32* right, const opxy::i32* parameters)
{
    const WaitingEffect was = *static_cast<WaitingEffect*>(self);
    if (was.k >= slot_count || !slots[was.k].running) {
        return;
    }
    void* const own = slots[was.k].ownFactory(reinterpret_cast<Address>(self), 0);
    const void* const* const vtable = *static_cast<const void* const* const*>(own);
    function<void (*)(void*, u32)>(vtable[5])(own, was.send);
    function<void (*)(void*, opxy::i32*, opxy::i32*, const opxy::i32*)>(vtable[4])(own, left, right,
                                                                                   parameters);
}
/// The waiting effect's method table, in the order of stock's effects.
const void* const waiting_vtable[8] = {
    reinterpret_cast<const void*>(&waitingSelf),    reinterpret_cast<const void*>(&waitingSelf),
    reinterpret_cast<const void*>(&waitingNothing), reinterpret_cast<const void*>(&waitingNothing),
    reinterpret_cast<const void*>(&waitingProcess), reinterpret_cast<const void*>(&waitingInit),
    reinterpret_cast<const void*>(&waitingNothing), reinterpret_cast<const void*>(&waitingDry)};
/// Build a waiting effect.
/// @param k The effect's slot.
/// @param storage The address of stock's storage for the send, or 0.
/// @return The object, or null without storage.
void* waitingEffect(u32 k, Address storage)
{
    if (!storage) {
        return nullptr;
    }
    WaitingEffect* const o = reinterpret_cast<WaitingEffect*>(storage);
    o->k = k;
    o->send = 0;
    o->vtable = waiting_vtable;
    return o;
}

// END waiting effect

// Each slot with a player's number has a row in the shared player table from the moment the plan is
// read, whatever becomes of its file, as stock drops a type no row has from a project it loads.
// Until the player is activated, and for good when it is not, the row gives this one: a stock
// Maestro whose method table takes no note, so the track's instrument plays each as without a
// player, and whose controls turn nothing, so the project keeps its values. It holds no pointer
// into the part. Once the player is activated, the object becomes the player's at its next call on
// the sequencer's thread (stock's clock asks every player once a tick whether it is active), the
// only one that runs it.

// BEGIN waiting player
/// The stand-in for one player's slot, in the slot block. Its row gives it until the player is
/// activated.
struct WaitingPlayer {
    /// The player record stock and the SDK read: the slot's number, name and page, and `table` as
    /// its methods.
    opxy::platform::Player player;
    /// The mod's ID, and the calls that keep the bytes a project saved for the player.
    opxy::platform::PlayerSaved saved;
    /// The method table: stock Maestro's with some methods replaced (waitForPlayer). slotOfPlayer
    /// finds the slot from its address.
    const void* table[16];
    /// The player's slot.
    u32 k;
    /// Its room with the project service (LoadRooms.hpp): the ID, the most its save may write, and a big room's
    /// buffers once it has them, which the player itself uses too once it runs.
    opxy::platform::PlayerRoom room;
    /// The block those buffers are in (from heapKeep), or null.
    u8* block;
    /// In that block: what giveSavedStates puts a project's bytes together in, the room's size.
    u8* give;
    /// In that block: the saved bytes past what a State holds, `tail` for each track and then the copy the
    /// project save fills beside its copy of State.
    u8* banks;
    /// Those bytes for each, 0 for none.
    u32 tail;
    /// The block's bytes while no placed slot counts them (player_rooms_apart), else 0.
    u32 apart;
};
/// The stand-ins, one for each slot with a player's number, in the slot block.
WaitingPlayer* waiting_players;
/// How many stand-ins have a row in the player table (addPlayers).
u32 waiting_count;
/// The most players a start can have: the size of the player number pool.
const u32 kPlayerNumbers = OPXY_LOAD_PLAYER_COUNT;
/// The player a row stands for now.
/// @param i The stand-in's index.
/// @return The player's own record once its slot runs, else the stand-in's; null past
/// waiting_count.
const opxy::platform::Player* playerAt(u32 i)
{
    if (i >= waiting_count) {
        return nullptr;
    }
    const Slot& s = slots[waiting_players[i].k];
    return s.running ? s.made->player->player() : &waiting_players[i].player;
}
/// A row's lookup, which stock's tables call without an argument.
/// @tparam I The stand-in's index.
/// @return As playerAt(I).
template <u32 I> const opxy::platform::Player* playerRowAt()
{
    return playerAt(I);
}
/// The player table's entry for each stand-in, copied there by addPlayers.
const opxy::platform::PlayerEntry kPlayerRows[kPlayerNumbers] = OPXY_LOAD_EACH_PLAYER(playerRowAt);
/// What a project saved for the player (projectState), held in the object's State as it is and
/// saved again; the bytes past what it holds are in the bank of its State's track (tailOf).
struct SavedBytes {
    /// The bytes in use, 0 when the project saved none.
    u32 count;
    /// The bytes as the project has them, or their first part.
    u8 bytes[opxy::player::state_bytes - 4];
};
static_assert(sizeof(SavedBytes) <= opxy::player::state_bytes, "A waiting player's State");
/// The slot of a waiting object: its method table is in its row's entry.
/// @param self The Maestro object on a track.
/// @return Its slot.
Slot& slotOfPlayer(void* self)
{
    const Address at =
        *static_cast<const Address*>(self) - reinterpret_cast<Address>(waiting_players[0].table);
    return slots[waiting_players[at / sizeof(WaitingPlayer)].k];
}
/// The player's own method, once it is activated and the object made its.
/// @param self The waiting object on a track.
/// @param method The method's index in the table.
/// @return The player's method, or null while it is not activated or the object holds saved bytes.
const void* takenOver(void* self, u32 method)
{
    const Slot& s = slotOfPlayer(self);
    // One with bytes the project saved is built anew with them (giveSavedStates).
    if (!s.running || static_cast<const SavedBytes*>(opxy::platform::player_state(self))->count) {
        return nullptr;
    }
    const opxy::platform::Player* const own = s.made->player->player();
    // A key held since before then plays on the instrument, and its release would go to the player:
    // end it, as stock does when it changes a track's player (8d57ed9a).
    opxy::platform::stock<void(void*)>(opxy::platform::kMaestroAllOff)(self);
    sdkPlayerBecome(self, own);
    return own->vtable[method];
}
/// Where a waiting player keeps the saved bytes past what its State holds: the bank of the track whose slot the State
/// is in (its object's, or a copy the track keeps), or the copy the project save fills beside its copy of State.
/// @param w The stand-in, which has banks.
/// @param state The State.
/// @return The bank.
u8* tailOf(const WaitingPlayer& w, const void* state)
{
    // The project service says whose it is, as it does for a loaded player's own extra state.
    return w.banks + sdk_player_state_track(state) * ((w.tail + 3) & ~3u);
}
/// The saved bytes given back to the project as they came.
/// @param i The stand-in's index.
/// @param state The object's State, a SavedBytes.
/// @param out Receives the bytes.
/// @param capacity The room in `out`.
/// @return The bytes written, 0 when they don't fit.
u32 waitingSave(u32 i, const void* state, u8* out, u32 capacity)
{
    const WaitingPlayer& w = waiting_players[i];
    const SavedBytes* const s = static_cast<const SavedBytes*>(state);
    const u32 head = s->count < sizeof s->bytes ? s->count : sizeof s->bytes;
    const u32 tail = s->count - head;
    if (s->count > capacity || (tail && (!w.banks || tail > w.tail))) {
        return 0;
    }
    __builtin_memcpy(out, s->bytes, head);
    if (tail) {
        __builtin_memcpy(out + head, tailOf(w, state), tail);
    }
    return s->count;
}
/// Keep what a project saved for the player.
/// @param i The stand-in's index.
/// @param state The object's State, a SavedBytes.
/// @param in The saved bytes.
/// @param size How many there are.
/// @return False when there are too many to hold.
bool waitingLoad(u32 i, void* state, const u8* in, u32 size)
{
    const WaitingPlayer& w = waiting_players[i];
    SavedBytes* const s = static_cast<SavedBytes*>(state);
    const u32 head = size < sizeof s->bytes ? size : sizeof s->bytes;
    const u32 tail = size - head;
    // No more than its room: the default without buffers, as the project service gives it.
    if (size > (w.block ? w.room.bytes : opxy::player::project_state_bytes) || (tail && (!w.banks || tail > w.tail))) {
        return false;
    }
    __builtin_memcpy(s->bytes, in, head);
    if (tail) {
        __builtin_memcpy(tailOf(w, state), in + head, tail);
    }
    s->count = size;
    return true;
}
/// A stand-in's save, which the project service calls with its State alone.
/// @tparam I The stand-in's index.
/// @param state As waitingSave.
/// @param out As waitingSave.
/// @param capacity As waitingSave.
/// @return As waitingSave.
template <u32 I> u32 waitingSaveAt(const void* state, u8* out, u32 capacity)
{
    return waitingSave(I, state, out, capacity);
}
/// A stand-in's load.
/// @tparam I The stand-in's index.
/// @param state As waitingLoad.
/// @param in As waitingLoad.
/// @param size As waitingLoad.
/// @return As waitingLoad.
template <u32 I> bool waitingLoadAt(void* state, const u8* in, u32 size)
{
    return waitingLoad(I, state, in, size);
}
/// A stand-in's save, for its record.
struct WaitingSave {
    /// The save.
    u32 (*save)(const void*, u8*, u32);
};
/// A stand-in's load, for its record.
struct WaitingLoad {
    /// The load.
    bool (*load)(void*, const u8*, u32);
};
/// Each stand-in's save.
const WaitingSave kWaitingSaves[kPlayerNumbers] = OPXY_LOAD_EACH_PLAYER(waitingSaveAt);
/// Each stand-in's load.
const WaitingLoad kWaitingLoads[kPlayerNumbers] = OPXY_LOAD_EACH_PLAYER(waitingLoadAt);
/// Method 2, the object's player type.
/// @param self The waiting object.
/// @return The slot's number.
u32 waitingType(void* self)
{
    return slotOfPlayer(self).number;
}
/// Method 3, the routing mode.
/// @return 0.
u32 waitingRouting(void*)
{
    return 0;
}
/// Whether stock hands the track's notes to the player (8d57f29c). A key's release is then for the
/// player too, so a note its press left to the instrument would never end: with 0 both are the
/// instrument's, as with no player.
/// @return 0.
u32 waitingTakes(void*)
{
    return 0;
}
/// Method 5, note-on: the player's own once it has taken over.
/// @param self The waiting object.
/// @param note The note.
/// @param a Stock's third argument, passed on unchanged.
/// @param b Stock's fourth argument, passed on unchanged.
/// @param velocity The note's velocity.
/// @return What the player's method gives, or 0: the instrument plays the note.
u32 waitingPress(void* self, u32 note, u32 a, u32 b, u32 velocity)
{
    const void* const own = takenOver(self, 5);
    return own ? function<u32 (*)(void*, u32, u32, u32, u32)>(own)(self, note, a, b, velocity) : 0;
}
/// Method 11, whether the player is active, which stock's clock asks once a tick: the usual moment
/// the player takes over.
/// @param self The waiting object.
/// @return What the player's method gives, or 0.
u32 waitingActive(void* self)
{
    const void* const own = takenOver(self, 11);
    return own ? function<u32 (*)(void*)>(own)(self) : 0;
}
/// Stock Maestro's reset. What the project saved for the player is kept for the track, as the
/// player's own reset keeps its State, so switching it off and on loses none of it.
/// @param self The waiting object.
void waitingReset(void* self)
{
    opxy::platform::stock<void(void*)>(opxy::platform::kMaestroReset)(self);
    if (static_cast<const SavedBytes*>(opxy::platform::player_state(self))->count) {
        opxy::platform::player_keep_state(self, waitingType(self));
    }
}
/// Once slot k's player is activated: what a project published before then saved for it goes
/// through its own load, for the player on a track, which is built again as PlayerLifecycle.cpp
/// does for a project, and for those the track keeps.
/// @param k The player's slot.
void giveSavedStates(u32 k)
{
    // What a project saved, put together: in the room's buffer when there are more than this holds.
    static u8 saved[opxy::player::project_state_bytes];
    for (u32 track = 0; track < opxy::platform::kTracks; ++track) {
        for (u32 i = 0; i < waiting_count; ++i) {
            if (waiting_players[i].k != k) {
                continue;
            }
            const opxy::platform::Player* const own = playerAt(i);
            const u32 type = own->type();
            void* const object = opxy::platform::player_object(track, waiting_players[i].table);
            const void* state = object ? opxy::platform::player_state(object) : nullptr;
            const opxy::i32* words;
            if (!state && !opxy::platform::player_kept(track, type, &state, &words)) {
                continue;
            }
            u32 count = state ? static_cast<const SavedBytes*>(state)->count : 0;
            u8* bytes = count <= sizeof saved ? saved : waiting_players[i].give;
            // The bytes the project service spilled (no room then), the track's own or its kept copy's: not in the
            // State, for its load too.
            u32 spilled = 0;
            const u8* const spill = !count ? sdk_player_project_spilled(track, type, !object, &spilled) : nullptr;
            if (spill) {
                count = spilled;
                bytes = const_cast<u8*>(spill);
            } else if (!count || !bytes || waitingSave(i, state, bytes, count) != count) {
                continue;
            }
            if (object) {
                opxy::platform::stock<void(u32)>(OPXY_STOCK(8d57ed9a))(track);
            }
            void* const kept = opxy::platform::player_kept_install(track, type);
            if (kept && !(own->saved && own->saved->load(kept, bytes, count))) {
                __builtin_memset(kept, 0, opxy::player::state_bytes);
            }
            if (object) {
                opxy::platform::stock<void(u32)>(OPXY_STOCK(8d57f004))(track);
            }
        }
    }
}
// Stock Maestro's method table (player_object.cpp.in) with its type, routing mode, whether it takes
// notes, note-on, reset and question replaced.
/// Maestro's own method at +0x00 of its table, kept as it is.
OPXY_STOCK_AT(kMaestro00, 8d57d7b4);
/// Maestro's own method at +0x04, kept as it is.
OPXY_STOCK_AT(kMaestro04, 8d57d834);
/// Maestro's own method at +0x20, kept as it is.
OPXY_STOCK_AT(kMaestro20, 8d57d408);
/// Maestro's own method at +0x24, kept as it is.
OPXY_STOCK_AT(kMaestro24, 8d57d3e4);
/// Maestro's own method at +0x30, kept as it is.
OPXY_STOCK_AT(kMaestro30, 8d57d3fc);
/// Maestro's own method at +0x38, kept as it is.
OPXY_STOCK_AT(kMaestro38, 8d57d3cc);
/// Maestro's own method at +0x3c, kept as it is.
OPXY_STOCK_AT(kMaestro3c, 8d57d3c0);
/// Fill in a stand-in for a slot: its method table, its player record and its saved-state calls.
/// @param w The stand-in.
/// @param k The player's slot, whose number, name and page are set.
/// @param ready Whether the slot's page is registered: 1 when it is.
void waitForPlayer(WaitingPlayer& w, u32 k, int (*ready)())
{
    const Slot& s = slots[k];
    w.k = k;
    const void* const table[16] = {kMaestro00.pointer(),
                                   kMaestro04.pointer(),
                                   reinterpret_cast<const void*>(&waitingType),
                                   reinterpret_cast<const void*>(&waitingRouting),
                                   reinterpret_cast<const void*>(&waitingTakes),
                                   reinterpret_cast<const void*>(&waitingPress),
                                   opxy::platform::kMaestroRelease.pointer(),
                                   reinterpret_cast<const void*>(&waitingReset),
                                   kMaestro20.pointer(),
                                   kMaestro24.pointer(),
                                   opxy::platform::kMaestroAllOff.pointer(),
                                   reinterpret_cast<const void*>(&waitingActive),
                                   kMaestro30.pointer(),
                                   opxy::platform::kMaestroStep.pointer(),
                                   kMaestro38.pointer(),
                                   kMaestro3c.pointer()};
    for (u32 i = 0; i < 16; ++i) {
        w.table[i] = table[i];
    }
    opxy::platform::Player& p = w.player;
    p.type_id = reinterpret_cast<const char*>(static_cast<Address>(s.number));
    p.name = s.name;
    p.vtable = w.table;
    p.page = reinterpret_cast<const char*>(static_cast<Address>(s.page));
    p.page_ready = ready;
    for (u32 i = 0; i < 8; ++i) {
        p.steps[i] = 1; // an absent control
    }
    p.clicks = true;
    const u32 i = static_cast<u32>(&w - waiting_players);
    w.saved = {s.id, kWaitingSaves[i].save, kWaitingLoads[i].load};
    p.saved = &w.saved;
    w.room = {s.id, 0, false, nullptr};
    w.block = w.give = w.banks = nullptr;
    w.tail = w.apart = 0;
}

// END waiting player

// A slot's factory (audio role). An activated slot gives the part's own voice objects, as a
// built-in synth's factory does. Before their memory goes, stock's voices get the silent object
// instead (leave). A slot that is not active (refused, turned off or resting)
// gives the silent object for the voice index: render writes zeros, every other method does
// nothing. Stock keeps one object per voice index (0-255) and asks the factory again before
// each note there (abi-1.2.1.md, synth voices), so one silent object per index, of the
// silent object's size (stock may own its other words).

// BEGIN silent voices
/// The object a voice gets for a slot that isn't active (audio role): it renders silence.
struct Silent {
    /// silent_vtable or silent_kit_vtable.
    const void* const* vtable;
    /// Not used by the loader; stock may write these words.
    u32 unused[2];
};
/// One silent object for each of stock's voice indexes, 0-255.
Silent silent[256];
/// Every method but the render: does nothing.
/// @return 0.
int silentMethod(void*, u32, u32)
{
    return 0;
}
/// The render: a block of silence.
/// @param output Receives block_frames zeros.
/// @return 0.
int silentRender(void*, opxy::i32* output, const opxy::i32*)
{
    for (u32 n = 0; n < opxy::block_frames; ++n) {
        output[n] = 0;
    }
    return 0;
}
/// A silent synth or sample engine voice's methods: method 2 renders.
const void* const silent_vtable[11] = {
    reinterpret_cast<const void*>(&silentMethod), reinterpret_cast<const void*>(&silentMethod),
    reinterpret_cast<const void*>(&silentRender), reinterpret_cast<const void*>(&silentMethod),
    reinterpret_cast<const void*>(&silentMethod), reinterpret_cast<const void*>(&silentMethod),
    reinterpret_cast<const void*>(&silentMethod), reinterpret_cast<const void*>(&silentMethod),
    reinterpret_cast<const void*>(&silentMethod), reinterpret_cast<const void*>(&silentMethod),
    opxy::platform::kVoiceDefaultMethod.pointer()};
/// A kit's: the drum renderer renders with method 3, (self, output, region, parameters), once the
/// kit's row is in, also for a voice made before it was.
const void* const silent_kit_vtable[11] = {
    reinterpret_cast<const void*>(&silentMethod), reinterpret_cast<const void*>(&silentMethod),
    reinterpret_cast<const void*>(&silentRender), reinterpret_cast<const void*>(&silentRender),
    reinterpret_cast<const void*>(&silentMethod), reinterpret_cast<const void*>(&silentMethod),
    reinterpret_cast<const void*>(&silentMethod), reinterpret_cast<const void*>(&silentMethod),
    reinterpret_cast<const void*>(&silentMethod), reinterpret_cast<const void*>(&silentMethod),
    opxy::platform::kVoiceDefaultMethod.pointer()};
/// The silent object for a voice.
/// @param kit True for a drum kit's voice.
/// @param index The voice index; its low 8 bits count.
/// @return The object, with the matching method table.
void* silentObject(bool kit, u32 index)
{
    Silent& o = silent[index & 255];
    o.vtable = kit ? silent_kit_vtable : silent_vtable;
    return &o;
}
/// Whether a slot's mod is a drum kit.
/// @param s The slot.
/// @return True for a kit.
bool isKit(const Slot& s);
/// The object stock gets for a slot (audio role): the machine's own when active, else a waiting
/// effect or a silent voice.
/// @param k The slot.
/// @param index The voice index or, for an effect, the address of the send's storage.
/// @param track The note's track, which only a whole machine's factory gets.
/// @return The object.
void* factoryOf(u32 k, u32 index, u32 track)
{
    if (k < slot_count && slots[k].active) {
        if (loaded::Machine* const m = loaded::bySlot[k]) {
            return loaded::factory(*m, index);
        }
        return slots[k].ownFactory(index, track);
    }
    if (k < slot_count && slots[k].effect) {
        return waitingEffect(k, index);
    }
    return silentObject(k < slot_count && isKit(slots[k]), index);
}

// END silent voices
/// A slot's factory as stock calls it, with the slot in its type.
/// @tparam K The slot.
/// @param index As factoryOf.
/// @param track As factoryOf.
/// @return As factoryOf.
template <u32 K> void* slotFactory(u32 index, u32 track)
{
    return factoryOf(K, index, track);
}
/// Each slot's factory, for its engine or effect record (prepareSlot).
const Factory kFactories[] = OPXY_LOAD_EACH(slotFactory);
static_assert(sizeof kFactories / sizeof kFactories[0] == kSlots, "One factory per slot");
} // namespace
