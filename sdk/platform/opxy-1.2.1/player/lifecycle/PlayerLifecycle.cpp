/// @file

// Note players' lifecycle: the player_lifecycle service, linked only in a loader
// base or with a player declaring resources.controlUpdates, lifecycle or saveShift (tooling/native.py).
// Every other build links neither this unit nor its hooks, and compiles Players.cpp and
// every player's own unit as it is without them.
//
// With the service the factory hook enters sdk_life_build and Maestro's turn hook
// sdk_life_turn (player_lifecycle_hooks.s), each in place of Players.cpp's entry,
// which it calls:
// - a build of an owned type sets the player's lifecycle words (Players.hpp
//   PlayerLife) to 0: not quiet, its controls not yet read. Players.cpp builds it as a
//   stock Maestro through the factory, whose entry is this hook again: that inner build
//   passes straight to Players.cpp, so the notes, count and restores below are the
//   outer build's alone;
// - lifecycle: reset and all-notes-off keep a copy of State and input per track and
//   owned type (player_keep_state), past the stock object in the track's 64 KiB slot.
//   Stock removes a track's player through 8d57ed9a (all-notes-off, then reset)
//   before it builds another, whether the player menu (8c0af2a4, the factory's flag
//   set) or the track update (8d57f004, a pattern whose player differs; no flag)
//   builds it. Every build of an owned type restores the copy kept when that type
//   last left the track this boot, so a player keeps what its reset keeps across a
//   switch in either place. A pattern with the same player on the track builds
//   nothing (8d57f004 calls all-notes-off and reset), so State stays there too;
// - lifecycle, the menu's defaults: after the build, the player menu stores the
//   catalog's eight default words through the parameter setter (the call at 8c0af380,
//   hooked to sdk_life_menu_parameter). For a track leaving a lifecycle player there,
//   each word the player had is kept with its copy before it is overwritten; for a
//   track getting one back whose words were kept so, the kept word is stored in
//   place of the default. Its settings come back with State;
// - lifecycle, project loads: once stock has published a newly active project (the
//   call at 8d598aaa, hooked to sdk_life_project), every SDK player is removed as
//   stock removes one (8d57ed9a) and every kept copy forgotten, then stock's track
//   update (8d57f004) runs again on each such track, which builds its pattern's player
//   from zero for the new project (with what the project saved for it): nothing carries
//   between projects, and every player is in place from boot as stock's own are;
// - saveShift: Shift + a turn on such a player edits parameter word 4 + k through
//   stock's player-parameter setter, which stores it in the pattern as it stores
//   the four controls, instead of the input beside State; the player's own unit
//   reads its shift row from those words (player_object.cpp.in).
#include "Players.hpp"
#include "PlayerControls.hpp"
#include "MachineRecord.hpp"
#include "CodeCache.hpp"
#include "Stock.hpp"

extern "C" {
void* sdk_player_build(opxy::u32 track, opxy::u32 type, opxy::u32 flag) __asm__("sdk_player_build");
opxy::u32 sdk_player_turn(opxy::u32 index, const opxy::i32* event) __asm__("sdk_player_turn");
void* sdk_life_build(opxy::u32 track, opxy::u32 type, opxy::u32 flag) __asm__("sdk_life_build");
opxy::u32 sdk_life_turn(opxy::u32 index, const opxy::i32* event) __asm__("sdk_life_turn");
void sdk_life_menu_parameter(opxy::u32 track, opxy::u32 k, opxy::i32 value) __asm__("sdk_life_menu_parameter");
opxy::u32 sdk_life_project() __asm__("sdk_life_project");
/// @brief Players' project state (PlayerProject.cpp, SDK 1.41), through startup.cpp: nothing in a build
///     without a player declaring projectState.
/// @param project Current project binding, invalidated on project change.
void sdk_project_players_publish(opxy::u32 project) __asm__("sdk_project_players_publish");
/// @brief Copy a retained payload into the newly active instance (player state).
/// @param track Zero-based stock track index.
/// @param type Firmware type discriminator.
/// @param object Borrowed object supplied by the current stock callback.
void sdk_project_players_restore(opxy::u32 track, opxy::u32 type, void* object) __asm__("sdk_project_players_restore");
/// @brief The published project's kept copies, installed once the old ones are forgotten.
void sdk_project_players_install() __asm__("sdk_project_players_install");
}

namespace opxy { namespace platform {
namespace {
/// The selected track's live or stored type.
OPXY_STOCK_AT(kSelectedType, 8d57efb8);
/// (track) -> the track's eight parameter words.
OPXY_STOCK_AT(kParameters, 8d5863d8);
/// (track, slot, word): live parameter and pattern.
OPXY_STOCK_AT(kSetParameter, 8d586474);
/// Stock address for continue in this firmware profile.
const u32 kContinue = 0xffffffffu;
/// One per track.
const u32 kPlayerSlots = 16;
// Players.cpp's layout of a track's slot: the stock object below 0x480, State at
// 0x800, the input after it, the turn counts (PlayerTurns, 0x1048..0x107c, SDK 1.44);
// then the lifecycle words (0x1080..0x10fc) and, from 0x1100, one kept copy of State
// and input for each of the first kKeptPlayers players a project has on the track (the counts are not kept).
/// Profile layout value for state offset in player activation and reset.
const u32 kStateOffset = 0x800;
/// Profile constant for input end in player activation and reset.
const u32 kInputEnd = kStateOffset + opxy::player::state_bytes + sizeof(PlayerInput);
static_assert(kInputEnd <= kPlayerLifeOffset, "Player lifecycle words overlap the input");
/// Each copy ends with the eight parameter words the menu's defaults overwrote.
const u32 kWords = 8;
const u32 kKeptOffset = 0x1100, /**< Profile layout value for kept offset in player activation and reset. */
    kKeptBytes = opxy::player::state_bytes + sizeof(PlayerInput) + kWords * 4; /**< Byte budget for kept in player activation and reset. */
const u32 kKeptStride = (kKeptBytes + 15) & ~15u, /**< Profile constant for kept stride in player activation and reset. */
    kFirstOwned = 6; /**< Profile constant for first owned in player activation and reset. */
static_assert(kPlayerLifeOffset + sizeof(PlayerLife) <= kKeptOffset, "Player lifecycle words overlap the kept copies");
static_assert(kKeptOffset + kKeptPlayers * kKeptStride <= 0x10000, "Kept player states exceed the stock slot");
/// (track): stock's removal, all-notes-off and reset first.
OPXY_STOCK_AT(kRemove, 8d57ed9a);
/// () -> the active project.
OPXY_STOCK_AT(kActiveProject, 8d584210);
/// (track): stock's track update, which builds the pattern's player when the track has none and the player
///     is on there (8d57f004, which stock ran just before publishing).
OPXY_STOCK_AT(kTrackUpdate, 8d57f004);
/// Whose copy each of a track's areas holds, by type, in the order the project's players first needed one; 0 for none.
u32 kept_type[kPlayerSlots][kKeptPlayers];
// Which areas hold this boot's state, per track (zero at boot), and which
// of them hold the parameter words the player menu overwrote.
u32 kept[kPlayerSlots], /**< Fixed storage for kept in player activation and reset. */
    kept_words[kPlayerSlots]; /**< 32-bit slots used by kept. */
// Per track: the lifecycle type whose copy the last reset or all-notes-off
// kept, until the next build; the menu build's leaving and arriving types (each 0 for none);
// and the slot, which never moves.
u32 leaving[kPlayerSlots], /**< Fixed storage for leaving in player activation and reset. */
    menu_from[kPlayerSlots], /**< Fixed storage for menu from in player activation and reset. */
    menu_to[kPlayerSlots]; /**< Fixed storage for menu to in player activation and reset. */
/// Reference to slot of used by player activation and reset.
void* slot_of[kPlayerSlots];
// Per track: 1 while a build entered here is in Players.cpp. Players.cpp builds an owned
// type as a stock Maestro through stock's factory, whose entry is this service's hook, so
// that inner build (type 4, no flag) enters sdk_life_build again from inside the outer
// one; it must leave the outer build's notes, count and restores alone.
/// Per track: 1 while a build entered here is in Players.cpp.
u8 building[kPlayerSlots];
/// Each track's slot: stock's factory builds every player of the track at this address.
OPXY_STOCK_AT(kSlotBase, 84efc7a8);
/// @brief Resolve slot base for player activation and reset.
/// @param track Zero-based stock track index.
/// @return The encoded result `stock<char>(kSlotBase + (track << 16))`.
char* slot_base(u32 track) { return stock<char>(kSlotBase + (track << 16)); }
/// Byte displacement to pool in the stock record.
const u32 kPoolOffset = kKeptOffset + kKeptPlayers * kKeptStride;
static_assert(kPoolOffset <= 0x10000 && (kPoolOffset & 3) == 0, "No room for a project's copies past the kept ones");
// What tooling/definitions.py KEPT_POOL_BYTES holds every collection's projectState players within.
static_assert(0x10000 - kPoolOffset == 5024, "tooling/definitions.py KEPT_POOL_BYTES");

/// @brief Check the keepable condition for player activation and reset.
/// @param track Zero-based stock track index.
/// @param type Firmware type discriminator.
/// @return Whether the keepable check succeeded.
bool keepable(u32 track, u32 type) { return track < kPlayerSlots && type >= kFirstOwned; }
/// @brief Find the area a player's copy on a track is in.
/// @param track Zero-based stock track index.
/// @param type Firmware type discriminator.
/// @param take Give it a free area when it has none.
/// @return Its index, or kKeptPlayers for none.
u32 area_of(u32 track, u32 type, bool take = false) {
    if (!keepable(track, type)) return kKeptPlayers;
    const InterruptsMasked masked;  // the worker installs a project's while the sequencer resets a player
    for (u32 i = 0; i < kKeptPlayers; ++i) {
        u32& here = kept_type[track][i];
        if (here && here != type) continue;
        if (!here && !take) return kKeptPlayers;
        here = type;
        return i;
    }
    return kKeptPlayers;
}
/// @brief Whether an area's copy is kept.
/// @param bits kept or kept_words.
/// @param track Zero-based stock track index.
/// @param area From area_of.
/// @return False for kKeptPlayers.
bool holds(const u32* bits, u32 track, u32 area) { return area < kKeptPlayers && (bits[track] >> area & 1); }
/// @brief Resolve kept area for player activation and reset.
/// @param object Borrowed object supplied by the current stock callback.
/// @param area From area_of.
/// @return Pointer into the storage used for player activation and reset.
char* kept_area(void* object, u32 area) { return static_cast<char*>(object) + kKeptOffset + area * kKeptStride; }
/// @brief Resolve kept word for player activation and reset.
/// @param object Borrowed object supplied by the current stock callback.
/// @param area From area_of.
/// @param k Key or position being inspected.
/// @return Pointer into the storage used for player activation and reset.
opxy::i32* kept_word(void* object, u32 area, u32 k) {
    return reinterpret_cast<opxy::i32*>(kept_area(object, area) + opxy::player::state_bytes + sizeof(PlayerInput)) + k;
}
/// @brief Resolve owned for player activation and reset.
/// @param type Firmware type discriminator.
/// @return Borrowed pointer, null if no matching record is available.
const Player* owned(u32 type) {
    sdk_machine_tables();
    for (u32 i = 0; i < sdk_player_count; ++i) {
        const Player* p = sdk_players[i].player();
        if (p && p->type() == type) return p;
    }
    return nullptr;
}
}

/// @brief Check the player kept condition for player activation and reset.
/// @param track Zero-based stock track index.
/// @param type Firmware type discriminator.
/// @param state Bookkeeping preserved between calls.
/// @param words Contiguous words in firmware order.
/// @return Whether the player kept check succeeded.
bool player_kept(u32 track, u32 type, const void** state, const i32** words) {
    *state = nullptr;
    *words = nullptr;
    const u32 area = area_of(track, type);
    if (holds(kept, track, area)) *state = kept_area(slot_base(track), area);
    if (holds(kept_words, track, area)) *words = kept_word(slot_base(track), area, 0);
    return *state || *words;
}

/// @brief List the players a track keeps something of.
/// @param track Zero-based stock track index.
/// @param area 0 to kKeptPlayers - 1.
/// @return The type of the one in that area, or 0.
u32 player_kept_type(u32 track, u32 area) {
    return holds(kept, track, area) || holds(kept_words, track, area) ? kept_type[track][area] : 0;
}

/// @brief Resolve player kept install for player activation and reset.
/// @param track Zero-based stock track index.
/// @param type Firmware type discriminator.
/// @return Borrowed pointer, null if no matching record is available.
void* player_kept_install(u32 track, u32 type) {
    const Player* p = owned(type);
    const u32 at = p ? area_of(track, type, true) : kKeptPlayers;
    if (at == kKeptPlayers) return nullptr;
    char* slot = slot_base(track);
    char* area = kept_area(slot, at);
    __builtin_memset(area, 0, opxy::player::state_bytes);
    PlayerInput input;
    __builtin_memset(&input, 0, sizeof input);
    for (u32 i = 0; i < 8; ++i) input.shift_value[i] = p->shift && i < p->shift->count ? p->shift->defaults[i] : 0;
    __builtin_memcpy(area + opxy::player::state_bytes, &input, sizeof input);
    kept[track] |= 1u << at;
    slot_of[track] = slot;
    return area;
}

/// @brief Handle player kept install words during player activation and reset.
/// @param track Zero-based stock track index.
/// @param type Firmware type discriminator.
/// @param words Contiguous words in firmware order.
void player_kept_install_words(u32 track, u32 type, const i32* words) {
    const u32 area = area_of(track, type, true);
    if (area == kKeptPlayers) return;
    char* slot = slot_base(track);
    for (u32 k = 0; k < kWords; ++k) *kept_word(slot, area, k) = words[k];
    kept_words[track] |= 1u << area;
    slot_of[track] = slot;
}

/// @brief Resolve player track slot for player activation and reset.
/// @param track Zero-based stock track index.
/// @return The encoded result `track < kTracks ? slot_base(track) : nullptr`.
void* player_track_slot(u32 track) { return track < kTracks ? slot_base(track) : nullptr; }

/// @brief Resolve player kept pool for player activation and reset.
/// @param track Zero-based stock track index.
/// @param size Extent of the supplied storage.
/// @return Borrowed pointer, null if no matching record is available.
u8* player_kept_pool(u32 track, u32& size) {
    size = track < kTracks ? 0x10000 - kPoolOffset : 0;
    return size ? reinterpret_cast<u8*>(slot_base(track) + kPoolOffset) : nullptr;
}

/// @brief Handle player keep state during player activation and reset.
/// @param object Borrowed object supplied by the current stock callback.
/// @param type Firmware type discriminator.
void player_keep_state(void* object, u32 type) {
    const u32 track = *reinterpret_cast<const u32*>(static_cast<const char*>(object) + 4);
    const u32 area = area_of(track, type, true);
    if (area == kKeptPlayers) return;
    __builtin_memcpy(kept_area(object, area), player_state(object), opxy::player::state_bytes);
    __builtin_memcpy(kept_area(object, area) + opxy::player::state_bytes,
                     const_cast<const PlayerInput*>(player_input(object)), sizeof(PlayerInput));
    kept[track] |= 1u << area;
    leaving[track] = type;
    slot_of[track] = object;
}
}}

using namespace opxy::platform;
/// Local name for `__UINT32_TYPE__` in player activation and reset.
using opxy::u32;

u32 sdk_life_routing(void*) { return 0; }

/// @brief Carry eligible player state across a rebuild.
/// @param track Zero-based stock track index.
/// @param type Firmware type discriminator.
/// @param flag Bit or state controlling this operation.
/// @return Borrowed pointer, null if no matching record is available.
void* sdk_life_build(u32 track, u32 type, u32 flag) {
    // Players.cpp's own Maestro build, inside an owned type's: straight to Players.cpp,
    // which continues stock. Only the outer build notes the menu's players (else the
    // inner one would clear them before the menu's defaults), counts the rebuild and
    // restores (else the inner one would take the project's bytes for the track).
    if (track < kPlayerSlots && building[track]) return sdk_player_build(track, type, flag);
    if (track < kPlayerSlots) {
        // The player menu's defaults follow this build: note the player that left
        // (its reset kept a copy since its own build) and the one that arrives.
        menu_from[track] = flag ? leaving[track] : 0;
        menu_to[track] = flag && keepable(track, type) ? type : 0;
        leaving[track] = 0;
    }
    // State changes from here until both restores are done: the project save's copy
    // (PlayerProject.cpp) must see the count move (Players.hpp player_rebuild_begin).
    void* slot = track < kPlayerSlots ? slot_of[track] : nullptr;
    const u32 base = player_rebuild_begin(slot);
    if (track < kPlayerSlots) building[track] = 1;
    void* object = sdk_player_build(track, type, flag);
    if (track < kPlayerSlots) building[track] = 0;
    if (object == reinterpret_cast<void*>(kContinue) || !object) {
        sdk_project_players_restore(track, type, nullptr);  // a stock player: the track's saved bytes go
        player_rebuild_end(slot, base, nullptr);
        return object;
    }
    if (track < kPlayerSlots) slot_of[track] = object;
    volatile PlayerLife* life = player_life(object);
    life->quiet = 0;
    life->seen = 0;
    player_roots(object).clear(); // Ownership is transient, even when restoring a kept state.
    life->global_seen = 0;  // globalState: the stored bytes again (PlayerGlobal.cpp)
    life->turns_seen = 0;   // encoderTurns: the build zeroed the turn counts' events (Players.cpp)
    if (const u32 area = area_of(track, type); holds(kept, track, area)) {
        __builtin_memcpy(player_state(object), kept_area(object, area), opxy::player::state_bytes);
        __builtin_memcpy(const_cast<PlayerInput*>(player_input(object)),
                         kept_area(object, area) + opxy::player::state_bytes, sizeof(PlayerInput));
    }
    // The first build on the track since its project was published: the bytes the
    // project saved for this player, if any (PlayerProject.cpp).
    sdk_project_players_restore(track, type, object);
    player_rebuild_end(slot, base, object);
    return object;
}

/// @brief The player menu's store of default word k for the track it just built (8c0af380): a leaving
///     lifecycle player's word k is kept with its copy first; an arriving one whose words a menu switch kept
///     gets its own word back instead of the default.
/// @param track Zero-based stock track index.
/// @param k Key or position being inspected.
/// @param value Source value in the caller's representation.
void sdk_life_menu_parameter(u32 track, u32 k, opxy::i32 value) {
    void* slot = track < kTracks && k < kWords ? slot_of[track] : nullptr;
    if (slot) {
        const u32 from = menu_from[track], to = menu_to[track];
        const u32 left = area_of(track, from), arrives = area_of(track, to);
        if (holds(kept, track, left)) {
            const opxy::i32 own = stock<const opxy::i32*(u32)>(kParameters)(track)[k];
            *kept_word(slot, left, k) = own;
            if (k == kWords - 1) kept_words[track] |= 1u << left;
            if (from == to) value = own;  // the same player chosen again keeps its words
        }
        if (to != from && holds(kept_words, track, arrives)) value = *kept_word(slot, arrives, k);
        if (k == kWords - 1) menu_from[track] = menu_to[track] = 0;
    }
    stock<void(u32, u32, opxy::i32)>(kSetParameter)(track, k, value);
}

// Stock's publication of a newly active project (8d598aaa, after its track updates):
// every SDK player is removed as stock removes one, and every copy forgotten; then each
// such track's update runs again and builds its player from zero for this project. Stock
// would not run it again until the pattern's player changes or the player button builds
// one, so without it every SDK player stayed off after boot or a project load.
/// @brief Update player ownership after a project change.
/// @return Value of `project` on completion.
u32 sdk_life_project() {
    sdk_machine_tables();
    // What was loaded for this project waits for each track's next build before any
    // player is removed, so no build the removal leads to can miss it.
    const u32 project = stock<u32()>(kActiveProject)();
    sdk_project_players_publish(project);
    u32 removed = 0;
    for (u32 track = 0; track < kPlayerSlots; ++track) {
        for (u32 i = 0; i < sdk_player_count; ++i) {
            const Player* p = sdk_players[i].player();
            if (p && player_object(track, p->vtable)) {
                stock<void(u32)>(kRemove)(track);
                removed |= 1u << track;
                break;
            }
        }
        kept[track] = kept_words[track] = 0;
        for (u32& type : kept_type[track]) type = 0;
        leaving[track] = menu_from[track] = menu_to[track] = 0;
    }
    // The project's own copies of the players its tracks had (PlayerProject.cpp), if any.
    sdk_project_players_install();
    // Each track whose player went: built again now, as stock's update just did, from zero.
    for (u32 track = 0; track < kPlayerSlots; ++track)
        if (removed >> track & 1) stock<void(u32)>(kTrackUpdate)(track);
    return project;
}

// Players.cpp's Shift branch, for a saveShift player (one page, so row 0): the turn
// adds its detents to shift_turns as there, and edits entry k's word 4 + k one
// choice a detent through stock's setter. Every other turn is Players.cpp's.
/// @brief Players.cpp's Shift branch, for a saveShift player (one page, so row 0): the turn adds its detents
///     to shift_turns as there, and edits entry k's word 4 + k one choice a detent through stock's setter.
/// @param index Zero-based position in the selected table.
/// @param event Incoming event borrowed until return.
/// @return Whether the gesture was handled by this path.
u32 sdk_life_turn(u32 index, const opxy::i32* event) {
    if (index < 8 && event && shift_held()) {
        const u32 track = selected_track();
        const Player* p = owned(stock<u32()>(kSelectedType)());
        void* object = p && p->shift && track < kTracks ? player_object(track, p->vtable) : nullptr;
        if (object && p->vtable[3] == reinterpret_cast<const void*>(&sdk_life_routing)) {
            const u32 k = index & 3;
            volatile PlayerInput* input = player_input(object);
            input->shift_turns[k] = static_cast<opxy::i32>(static_cast<u32>(input->shift_turns[k]) +
                                                           static_cast<u32>(event[1]));
            if (k < p->shift->count && event[1]) {
                const opxy::i32 value = stock<const opxy::i32*(u32)>(kParameters)(track)[4 + k];
                stock<void(u32, u32, opxy::i32)>(kSetParameter)(track, 4 + k,
                    player_enum_turn(value, p->shift->choices[k], event[1]));
            }
            return 1;
        }
    }
    return sdk_player_turn(index, event);
}
