// Note players' lifecycle (SDK 1.38): the player_lifecycle service, linked only with a
// player declaring resources.controlUpdates, lifecycle or saveShift (tooling/native.py).
// Every other build links neither this unit nor its hooks, and compiles players.cpp and
// every player's own unit as it is without them.
//
// With the service the factory hook enters sdk_life_build and Maestro's turn hook
// sdk_life_turn (player_lifecycle_hooks.s), each in place of players.cpp's entry,
// which it calls:
// - a build of an owned type sets the player's lifecycle words (players.hpp
//   PlayerLife) to 0: not quiet, its controls not yet read;
// - lifecycle: reset and all-notes-off keep a copy of State and input per track and
//   owned type (player_keep_state), past the stock object in the track's 64 KiB slot.
//   Stock removes a track's player through 8d57ed9a (all-notes-off, then reset)
//   before it builds another, whether the player menu (8c0af2a4, the factory's flag
//   set) or the track update (8d57f004, a pattern whose player differs; no flag)
//   builds it. Every build of an owned type restores the copy kept when that type
//   last left the track this boot, so a player keeps what its reset keeps across a
//   switch in either place. A pattern with the same player on the track builds
//   nothing (8d57f004 calls all-notes-off and reset), so State stays there too;
// - saveShift: Shift + a turn on such a player edits parameter word 4 + k through
//   stock's player-parameter setter, which stores it in the pattern as it stores
//   the four controls, instead of the input beside State; the player's own unit
//   reads its shift row from those words (player_object.cpp.in).
#include "players.hpp"
#include "player_controls.hpp"
#include "machine_record.hpp"
#include "stock.hpp"

extern "C" {
void* sdk_player_build(opxy::u32 track, opxy::u32 type, opxy::u32 flag) __asm__("sdk_player_build");
opxy::u32 sdk_player_turn(opxy::u32 index, const opxy::i32* event) __asm__("sdk_player_turn");
void* sdk_life_build(opxy::u32 track, opxy::u32 type, opxy::u32 flag) __asm__("sdk_life_build");
opxy::u32 sdk_life_turn(opxy::u32 index, const opxy::i32* event) __asm__("sdk_life_turn");
}

namespace opxy { namespace platform {
namespace {
const u32 kSelectedType = 0x8d57efb8;  // the selected track's live or stored type
const u32 kParameters = 0x8d5863d8;    // (track) -> the track's eight parameter words
const u32 kSetParameter = 0x8d586474;  // (track, slot, word): live parameter and pattern
const u32 kContinue = 0xffffffffu;
const u32 kPlayerSlots = 16;           // one per track
// players.cpp's layout of a track's slot: the stock object below 0x480, State at
// 0x800, the input after it; then the lifecycle words and, from 0x1100, one kept
// copy of State and input per owned type (6..31, the profile's player range).
const u32 kStateOffset = 0x800;
const u32 kInputEnd = kStateOffset + opxy::player::state_bytes + sizeof(PlayerInput);
static_assert(kInputEnd <= kPlayerLifeOffset, "Player lifecycle words overlap the input");
const u32 kKeptOffset = 0x1100, kKeptBytes = opxy::player::state_bytes + sizeof(PlayerInput);
const u32 kKeptStride = (kKeptBytes + 15) & ~15u, kFirstOwned = 6, kOwnedTypes = 26;
static_assert(kPlayerLifeOffset + sizeof(PlayerLife) <= kKeptOffset, "Player lifecycle words overlap the kept copies");
static_assert(kKeptOffset + kOwnedTypes * kKeptStride <= 0x10000, "Kept player states exceed the stock slot");
// Which types' copies hold this boot's state, per track (zero at boot).
u32 kept[kPlayerSlots];

bool keepable(u32 track, u32 type) {
    return track < kPlayerSlots && type >= kFirstOwned && type - kFirstOwned < kOwnedTypes;
}
char* kept_area(void* object, u32 type) {
    return static_cast<char*>(object) + kKeptOffset + (type - kFirstOwned) * kKeptStride;
}
const Player* owned(u32 type) {
    sdk_machine_tables();
    for (u32 i = 0; i < sdk_player_count; ++i) {
        const Player* p = sdk_players[i].player();
        if (p && p->type() == type) return p;
    }
    return nullptr;
}
}

void player_keep_state(void* object, u32 type) {
    const u32 track = *reinterpret_cast<const u32*>(static_cast<const char*>(object) + 4);
    if (!keepable(track, type)) return;
    __builtin_memcpy(kept_area(object, type), player_state(object), opxy::player::state_bytes);
    __builtin_memcpy(kept_area(object, type) + opxy::player::state_bytes,
                     const_cast<const PlayerInput*>(player_input(object)), sizeof(PlayerInput));
    kept[track] |= 1u << (type - kFirstOwned);
}
}}

using namespace opxy::platform;
using opxy::u32;

u32 sdk_life_routing(void*) { return 0; }

void* sdk_life_build(u32 track, u32 type, u32 flag) {
    void* object = sdk_player_build(track, type, flag);
    if (object == reinterpret_cast<void*>(kContinue) || !object) return object;
    volatile PlayerLife* life = player_life(object);
    life->quiet = 0;
    life->seen = 0;
    if (keepable(track, type) && (kept[track] >> (type - kFirstOwned) & 1)) {
        __builtin_memcpy(player_state(object), kept_area(object, type), opxy::player::state_bytes);
        __builtin_memcpy(const_cast<PlayerInput*>(player_input(object)),
                         kept_area(object, type) + opxy::player::state_bytes, sizeof(PlayerInput));
    }
    return object;
}

// players.cpp's Shift branch, for a saveShift player (one page, so row 0): the turn
// adds its detents to shift_turns as there, and edits entry k's word 4 + k one
// choice a detent through stock's setter. Every other turn is players.cpp's.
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
