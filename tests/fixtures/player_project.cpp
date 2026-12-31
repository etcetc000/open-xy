// Host boundary double for players' project state (SDK 1.41): the real companion writer and
// reader (ProjectCompanion.cpp) and the real player_project service (PlayerProject.cpp),
// stock's newlib file calls on host stdio, stock's save and deserialize as known bytes, and
// three players: alpha and gamma keep their state with the project, beta does not.
//
// player_project save <song.xy>: saves the project with alpha on tracks 0 (300 bytes), 1 (an
//   answer of 2000: too large) and 3 (an answer of 0: nothing), beta on track 2, gamma on
//   track 5 (exactly 1024 bytes).
// player_project save <song.xy> busy: saves once, then again with track 0's State changed
//   and its player inside a change (its writing count odd) throughout: track 0 keeps the
//   bytes the first save wrote. With busy-first, only the second save: track 0 is left out.
// player_project copies: the save's copy, one core as on the device: the sequencer runs a
//   whole change, a rebuild or a player swap at a chosen point of the copy; prints
//   "<case>:kept:<byte>" (a uniform copy of that byte) or "<case>:refused".
// player_project full <file> [<n>]: eight tracks of a player with the longest ID saving the full
//   size, the first <n> of them alpha saving <bytes> instead (`full <file> <n> <bytes>`); writes the
//   section to <file> and prints "written:<n> size:<size()>".
// Compiled with OPXY_PLAYER_PROJECT_SIZES (tests/test_projects.py PlayerProjectRoom), alpha declares
// more room than the default (resources.projectStateBytes); FIXTURE_ALPHA_ROOM then gives it the
// buffers its adapter holds for a room above the default.
// player_project load <song.xy> [other|moved]: loads it, publishes it (or, with `other`,
//   another project; with `moved`, the same buffer holding other patterns) and builds each
//   track's player again as the track update does, printing what each build's load got:
//   "<track>:<player>:<bytes>:<sum>" or "<track>:none".
// player_project kept save <song.xy>: Kept copies of other players: track 0 has alpha, keeping
//   gamma (40 bytes and words 1..8) and delta (its words only); track 4 has beta, keeping
//   alpha (1024 bytes, no words) and gamma (an answer of 2000, too large: its words only).
// player_project kept load <song.xy> [other]: loads, publishes and installs the copies,
//   printing each installed one: "<track>:<id>:state:<bytes>:<sum>" and
//   "<track>:<id>:words:<w0>..<w7>".
// player_project kept room <room>: the same copies, saved with the kept object given <room>
//   bytes: prints "room:<answer> written:<section bytes> size:<size()>".
// player_project extras [swapped]: compiled with OPXY_PLAYER_PROJECT_EXTRAS naming alpha (extra
//   state, stateExtraBytes), alpha on tracks 0 and 3 and kept on track 4 (beta's), each track's
//   extra bytes opening with its State's byte 4; alpha's save checks the extra bytes it is given
//   (its bank for the save's copy) open with its copy's byte 4. Saves the section, the kept
//   copies with room for all, and prints
//   "saves:<n> mismatched:<m>"; with `swapped`, tracks 0 and 3 hold each other's extra bytes.
// player_project big save <song.xy>: alpha on track 0 saving 3000 bytes, beta on tracks 4 and 5 keeping alpha (2500
//   bytes; 3000 and its words); with FIXTURE_ALPHA_ROOM=3000 (alpha built in with that room).
// player_project big load <song.xy> [<case> <again.xy>]: loads, publishes, builds track 0's alpha and installs the
//   kept copies, printing "0:<player>:<bytes>:<sum>" (or "0:none") and, for tracks 4 and 5, "kept<t>:<bytes>:<sum of what
//   its State holds>:<last word>" (or "kept<t>:none"). Compiled
//   with OPXY_PLAYER_PROJECT_LOADED (alpha loaded from its file, its room the stub loader's below), <case> is what the
//   loader has: `room` (its file states 3000 and the heap has room), `nomem` (it states 3000, the heap refuses the
//   room), `unknown` (its file states nothing), `nospill` (no room and no spill either); the project is then saved
//   again to <again.xy>, and "refused:<n> spills:<n> blocks:<spilled blocks not given back>" printed.
// player_project big switch <song.xy> <other.xy> <again.xy>: compiled with OPXY_PLAYER_PROJECT_LOADED, alpha's file
//   missing: loads song.xy for a project stock then refuses, then for the one it opens, then other.xy, printing
//   "blocks:<n>" after each, and saves to <again.xy>.
// player_project types save <song.xy>: alpha on track 0 (300 bytes), keeping gamma (40 bytes and words 1..8), gamma
//   on track 5 (1024 bytes). FIXTURE_TYPES=<alpha>,<beta>,<gamma>,<delta> gives the players'
//   types (6, 7, 8, 9 by default), PLAYERS (player_machines.hpp) what the companion lists.
// player_project types load <song.xy> [<again.xy>]: stock's deserialize gives the patterns FIXTURE_PATTERNS ("<track>:<type>,...;
//   ..." in the saving build's numbers, each track's first pattern current); loads, prints each such track's types
//   ("types<t>:..."), publishes, installs the kept copies and builds each track's player of its current pattern's
//   type, printing as `load` and `kept load` do; then, given <again.xy>, saves the project there.
// player_project big forget <song.xy>: compiled with OPXY_PLAYER_PROJECT_LOADED, reads track 0's entry and track 4's
//   kept copy by hand, the loader taking alpha's room back in the middle of each; then as `big load`.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>
#include <ProjectCompanion.cpp>
#include "player_machines.hpp"
#include "project_master.hpp"
// The sequencer's turn in the middle of the save's copy (PlayerProject.cpp copy_state).
void preempt(unsigned point);
#define OPXY_PLAYER_PROJECT_POINT(n) preempt(n)
#include <PlayerProject.cpp>
#ifdef FIXTURE_ALPHA_ROOM
// alpha's adapter's buffers for its big room (player_object.cpp.in, OPXY_PLAYER_PROJECT_ROOM).
alignas(4) opxy::u8 alpha_project_room[opxy::player::project_room_bytes(FIXTURE_ALPHA_ROOM)];
#define FIXTURE_ALPHA_BUFFERS alpha_project_room
#else
#define FIXTURE_ALPHA_BUFFERS nullptr
#endif
#ifdef OPXY_PLAYER_PROJECT_EXTRAS
// alpha's adapter's extra bytes (player_object.cpp.in): one bank a track, then the save's copy.
opxy::u8 alpha_extra[opxy::platform::kTracks + 1][16];
opxy::u8* alpha_state_extra_bank(opxy::u32 index) {
    return alpha_extra[index < opxy::platform::kTracks ? index : opxy::platform::kTracks];
}
#define FIXTURE_ALPHA_BANKS alpha_state_extra_bank
#else
#define FIXTURE_ALPHA_BANKS nullptr
#endif

// What startup.cpp gives a build without the control service or the step-lock handles.
extern "C" opxy::u32 sdk_project_kept(void*) { return 0; }
extern "C" void sdk_project_loaded(const char*) {}
// With FIXTURE_LOCKS (the worst mode), open-xy.locks at its most: the step-lock pool's whole
// saved form (LockPool.hpp kSavedBytes, 24 KiB), as LockHandles.cpp writes it, given its budget.
#ifdef FIXTURE_LOCKS
const char kLocksOpen[] = "    \"open-xy.locks\": {\n      \"pool\": \"";
const char kLocksClose[] = "\",\n      \"version\": 1\n    },\n";
const opxy::u32 kLocksPool = 24 * 1024;
const opxy::u32 kLocksSection = (sizeof kLocksOpen - 1) + (sizeof kLocksClose - 1) + kLocksPool / 3 * 4;
opxy::u32 locks_written, locks_read, locks_valid = 2;
bool no_locks;  // the worst mode's "small" and "grow": projects without step locks
extern "C" opxy::u32 sdk_project_locks_size(void*, opxy::u32 budget) {
    locks_written = !no_locks && budget >= kLocksSection ? kLocksSection : 0;  // whole, or (as LockHandles.cpp) less
    return locks_written;
}
extern "C" void sdk_project_locks_write(void* file) {
    if (!locks_written) return;
    std::fputs(kLocksOpen, static_cast<std::FILE*>(file));
    for (opxy::u32 i = 0; i < kLocksPool / 3 * 4; ++i) std::fputc("ABCD"[i % 4], static_cast<std::FILE*>(file));
    std::fputs(kLocksClose, static_cast<std::FILE*>(file));
}
extern "C" void sdk_project_locks_begin() { locks_read = 0; }
extern "C" void sdk_project_locks_byte(opxy::u32) { ++locks_read; }
extern "C" void sdk_project_locks_loaded(void*, opxy::u32 valid) { locks_valid = valid; }
#else
extern "C" opxy::u32 sdk_project_locks_size(void*, opxy::u32) { return 0; }
extern "C" void sdk_project_locks_write(void*) {}
extern "C" void sdk_project_locks_begin() {}
extern "C" void sdk_project_locks_byte(opxy::u32) {}
extern "C" void sdk_project_locks_loaded(void*, opxy::u32) {}
#endif
// What startup.cpp gives a build with players' project state.
extern "C" opxy::u32 sdk_project_players_size() { return sdk_player_project_size(); }
extern "C" opxy::u32 sdk_project_players_write(void* f) { return sdk_player_project_write(f); }
extern "C" void sdk_project_players_begin() { sdk_player_project_begin(); }
extern "C" void sdk_project_players_entry(opxy::u32 t) { sdk_player_project_entry(t); }
extern "C" void sdk_project_players_id(const char* i, opxy::u32 n) { sdk_player_project_id(i, n); }
extern "C" void sdk_project_players_state() { sdk_player_project_state(); }
extern "C" void sdk_project_players_byte(opxy::u32 b) { sdk_player_project_byte(b); }
extern "C" void sdk_project_players_end(opxy::u32 ok) { sdk_player_project_end(ok); }
extern "C" void sdk_project_players_loaded(void* p, opxy::u32 v) { sdk_player_project_loaded(p, v); }
extern "C" opxy::u32 sdk_project_players_room(opxy::u32 r) { return sdk_player_project_room(r); }
extern "C" void sdk_project_players_part(opxy::u32 n) { sdk_player_project_part(n); }
extern "C" void sdk_project_players_kept(opxy::u32 t, const char* i, opxy::u32 n) { sdk_player_project_kept(t, i, n); }
extern "C" void sdk_project_players_words() { sdk_player_project_words(); }

using opxy::platform::Address;
using opxy::u32;
using opxy::u8;

namespace {
// With FIXTURE_SHORT_PART=<n> in the environment, a players' part opened for writing takes only
// its first <n> bytes, as a card that fills part way: each later write writes nothing. Only the
// first part opened: a later save has room.
void* short_file = nullptr;
unsigned long short_left = 0;
bool short_used = false;
void* open_file(const char* path, const char* mode) {
    std::FILE* file = std::fopen(path, mode);
    // FIXTURE_SHORT_COMPANION=<n>: the same for the companion.
    const bool whole = std::getenv("FIXTURE_SHORT_COMPANION") != nullptr;
    const char* limit = std::getenv(whole ? "FIXTURE_SHORT_COMPANION" : "FIXTURE_SHORT_PART");
    const char* const ending = whole ? "song.oxy" : "@players.oxy";
    const std::size_t length = std::strlen(path), name = std::strlen(ending);
    if (file && limit && !short_used && mode[0] == 'w' && length >= name &&
        !std::strcmp(path + length - name, ending)) {
        short_used = true;
        short_file = file;
        short_left = std::strtoul(limit, nullptr, 10);
    }
    return file;
}
u32 read_file(void* data, u32 size, u32 count, void* file) {
    return static_cast<u32>(std::fread(data, size, count, static_cast<std::FILE*>(file)));
}
u32 write_file(const void* data, u32 size, u32 count, void* file) {
    if (file == short_file) {
        const unsigned long want = static_cast<unsigned long>(size) * count;
        const unsigned long some = want < short_left ? want : short_left;
        std::fwrite(data, 1, some, static_cast<std::FILE*>(file));
        short_left -= some;
        return some == want ? count : 0;
    }
    return static_cast<u32>(std::fwrite(data, size, count, static_cast<std::FILE*>(file)));
}
int close_file(void* file) {
    if (file == short_file) short_file = nullptr;
    return std::fclose(static_cast<std::FILE*>(file));
}
// Stock's popup: busy for the GUI frames popup_busy counts down; a notice prints
// "popup:<text>:<frame>", the frame it was shown in.
u32 popup_busy = 0, frame = 0;
int popup_active() { return popup_busy ? (--popup_busy, 1) : 0; }
void popup(const char* text, u32 kind, u32, u32 seconds) {
    std::printf("popup:%s:%u:%u:%08x\n", text, frame, kind, seconds);
}
u32 stock_save(void*, const char* path) {
    std::FILE* file = std::fopen(path, "wb");
    if (!file) return 0;
    for (unsigned i = 0; i < 3000; ++i) std::fputc(static_cast<int>(i * 13 % 251), file);
    std::fclose(file);
    return 1;
}
// FIXTURE_PATTERNS: the patterns' player types stock's deserialize gives (the `types` mode).
u8* deserialized = nullptr;
u32 stock_deserialize(void* project, const char*) {
    const char* at = std::getenv("FIXTURE_PATTERNS");
    deserialized = static_cast<u8*>(project);
    while (at && *at) {
        char* end = nullptr;
        const u32 track = static_cast<u32>(std::strtoul(at, &end, 10));
        u32 patterns = 0;
        while (*end == ':' || *end == ',') {
            const u32 type = static_cast<u32>(std::strtoul(end + 1, &end, 10));
            std::memcpy(deserialized + 0xd7c + track * 0x53f44 + patterns++ * 0x53f4 + 0x34, &type, 4);
        }
        std::memcpy(deserialized + 0xd7c + track * 0x53f44 + 0x53f40, &patterns, 4);
        at = *end == ';' ? end + 1 : end;
    }
    return 1;
}

// Each track's player: its method table, and its State, whose first word is the byte
// count its save answers and whose bytes from 4 on are what it saves.
const void* tables[4][16];
const void* const* live[opxy::platform::kTracks];
// Each track's 64 KiB slot, State at 0x800 and the lifecycle words at 0x1080, as Players.cpp lays it out.
alignas(16) u8 slots[opxy::platform::kTracks][0x10000];
u8* state_of(u32 track) { return slots[track] + 0x800; }
// Kept copies of other players, as PlayerLifecycle.cpp lays them out in the slot.
u32 kept_bits[opxy::platform::kTracks], kept_word_bits[opxy::platform::kTracks];
const u32 kKeptOffset = 0x1100,
          kKeptStride = (opxy::player::state_bytes + sizeof(opxy::platform::PlayerInput) + 32 + 15) & ~15u;
u8* kept_area(u32 track, u32 type) { return slots[track] + kKeptOffset + (type - 6) * kKeptStride; }
opxy::i32* kept_words_of(u32 track, u32 type) {
    return reinterpret_cast<opxy::i32*>(kept_area(track, type) + opxy::player::state_bytes + sizeof(opxy::platform::PlayerInput));
}
const char* loaded_by = nullptr;
u32 loaded_count = 0, loaded_sum = 0;

// Past what State holds (a big room), the bytes go on as State's run: byte i is s[4] + 7i.
const u32 kHeld = opxy::player::state_bytes - 4;
u8* kept_area_of_gamma(u32 track) { return kept_area(track, 8); }
u32 save(const void* state, u8* out, u32 capacity) {
    const u8* s = static_cast<const u8*>(state);
    u32 want;
    std::memcpy(&want, s, 4);
    if (want > capacity) return want;  // does not fit: writes nothing
    std::memcpy(out, s + 4, want < kHeld ? want : kHeld);
    for (u32 i = kHeld; i < want; ++i) out[i] = static_cast<u8>(s[4] + i * 7);
    return want;
}
bool load_named(const char* name, void* state, const u8* in, u32 size) {
    loaded_by = name;
    loaded_count = size;
    loaded_sum = 0;
    for (u32 i = 0; i < size; ++i) loaded_sum = loaded_sum * 31 + in[i];
    std::memcpy(static_cast<u8*>(state) + 4, in, size < kHeld ? size : kHeld);
    std::memcpy(state, &size, 4);  // what its save answers again
    return true;
}
bool load_alpha(void* state, const u8* in, u32 size) { return load_named("alpha", state, in, size); }
bool load_gamma(void* state, const u8* in, u32 size) { return load_named("gamma", state, in, size); }
#ifdef OPXY_PLAYER_PROJECT_EXTRAS
u32 extra_saves = 0, extra_mismatched = 0;
u32 save_alpha(const void* state, u8* out, u32 capacity) {
    ++extra_saves;
    if (alpha_state_extra_bank(opxy::platform::kTracks)[0] != static_cast<const u8*>(state)[4]) ++extra_mismatched;
    return save(state, out, capacity);
}
#else
u32 save_alpha(const void* state, u8* out, u32 capacity) { return save(state, out, capacity); }
#endif
// alpha's calls, with its buffers and banks when compiled with them (Players.hpp PlayerSavedMore).
const opxy::platform::PlayerSavedMore alpha_more = {{"alpha", save_alpha, load_alpha}, FIXTURE_ALPHA_BUFFERS, FIXTURE_ALPHA_BANKS};
const opxy::platform::PlayerSaved& alpha_saved = alpha_more.saved;
// The worst mode's "grow": after gamma's first save (the companion measuring its kept copies),
// track 1's kept gamma grows from 40 to 1024 bytes, as a build between measuring and writing can.
// With grow_again, track 2's does too, after gamma's save number grow_again.
bool grow_gamma = false;
u32 gamma_saves = 0, grow_again = 0;
u32 save_gamma(const void* state, u8* out, u32 capacity) {
    const u32 count = save(state, out, capacity);
    const u32 more = opxy::player::project_state_bytes;
    ++gamma_saves;
    if (grow_gamma) {
        grow_gamma = false;
        std::memcpy(kept_area_of_gamma(1), &more, 4);
    }
    if (grow_again && gamma_saves == grow_again) std::memcpy(kept_area_of_gamma(2), &more, 4);
    return count;
}
const opxy::platform::PlayerSaved gamma_saved = {"gamma", save_gamma, load_gamma};
const opxy::platform::PlayerSaved delta_saved = {"longest-machine", save, load_gamma};  // 15 characters
const char* type_id(u32 n) { return reinterpret_cast<const char*>(static_cast<Address>(n)); }
// The i-th player's type: FIXTURE_TYPES's, else `type`.
u32 fixture_type(u32 i, u32 type) {
    const char* at = std::getenv("FIXTURE_TYPES");
    for (u32 k = 0; at && *at; ++k) {
        char* end = nullptr;
        const u32 n = static_cast<u32>(std::strtoul(at, &end, 10));
        if (k == i) return n;
        at = *end == ',' ? end + 1 : end;
    }
    return type;
}
const opxy::platform::Player alpha = {type_id(fixture_type(0, 6)), "Alpha", tables[0], nullptr, nullptr, {}, false, false, 0, nullptr, &alpha_saved};
const opxy::platform::Player beta = {type_id(fixture_type(1, 7)), "Beta", tables[1], nullptr, nullptr, {}, false, false, 0, nullptr, nullptr};
const opxy::platform::Player gamma_player = {type_id(fixture_type(2, 8)), "Gamma", tables[2], nullptr, nullptr, {}, false, false, 0, nullptr, &gamma_saved};
const opxy::platform::Player delta = {type_id(fixture_type(3, 9)), "Delta", tables[3], nullptr, nullptr, {}, false, false, 0, nullptr, &delta_saved};
const opxy::platform::Player* first() { return &alpha; }
const opxy::platform::Player* second() { return &beta; }
const opxy::platform::Player* third() { return &gamma_player; }
const opxy::platform::Player* fourth() { return &delta; }
const opxy::platform::PlayerEntry rows[4] = {{first}, {second}, {third}, {fourth}};

void place(u32 track, const opxy::platform::Player& p, u32 want, u8 seed) {
    live[track] = p.vtable;
    std::memset(slots[track], 0, sizeof slots[track]);
    std::memcpy(state_of(track), &want, 4);
    for (u32 i = 4; i < opxy::player::state_bytes; ++i) state_of(track)[i] = static_cast<u8>(seed + i * 7);
}
}

static const opxy::platform::CompanionMachine companion_rows[] = {{"karplus", type_id(41), type_id(90), false},
                                                                  {nullptr, nullptr, nullptr, false}};
const opxy::platform::CompanionMachine* sdk_companion_machines = companion_rows;
#ifdef FIXTURE_MACHINES
// FIXTURE_MACHINES machines listed in the companion (m000, m001, ...), each at its own engine number.
char machine_ids[FIXTURE_MACHINES][8];
opxy::platform::CompanionMachine machine_rows[FIXTURE_MACHINES + 1];
struct ListMachines {
    ListMachines() {
        for (unsigned i = 0; i < FIXTURE_MACHINES; ++i) {
            std::snprintf(machine_ids[i], sizeof machine_ids[i], "m%03u", i);
            machine_rows[i] = {machine_ids[i], type_id(i + 1), type_id(90), false};
        }
        machine_rows[FIXTURE_MACHINES] = {nullptr, nullptr, nullptr, false};
        sdk_companion_machines = machine_rows;
    }
} list_machines;
#endif
const opxy::platform::PlayerEntry* sdk_players = rows;
u32 sdk_player_count = 4;
extern "C" void sdk_machine_tables() __asm__("sdk_machine_tables");
void sdk_machine_tables() {}

namespace opxy { namespace platform {
void* player_state(void* object) { return static_cast<u8*>(object) + 0x800; }
void* player_object(u32 track, const void* const* vtable) {
    return track < kTracks && live[track] == vtable ? slots[track] : nullptr;
}
const Player* player_owned(u32 type) {
    for (u32 i = 0; i < sdk_player_count; ++i)
        if (sdk_players[i].player()->type() == type) return sdk_players[i].player();
    return nullptr;
}
bool player_kept(u32 track, u32 type, const void** state, const i32** words) {
    *state = track < kTracks && kept_bits[track] >> type & 1 ? kept_area(track, type) : nullptr;
    *words = track < kTracks && kept_word_bits[track] >> type & 1 ? kept_words_of(track, type) : nullptr;
    return *state || *words;
}
void* player_kept_install(u32 track, u32 type) {
    std::memset(kept_area(track, type), 0, opxy::player::state_bytes);
    kept_bits[track] |= 1u << type;
    return kept_area(track, type);
}
void player_kept_install_words(u32 track, u32 type, const i32* words) {
    std::memcpy(kept_words_of(track, type), words, 32);
    kept_word_bits[track] |= 1u << type;
}
u8* player_kept_pool(u32 track, u32& size) {
    const u32 offset = kKeptOffset + 26 * kKeptStride;
    size = track < kTracks ? 0x10000 - offset : 0;
    return size ? slots[track] + offset : nullptr;
}
void* player_track_slot(u32 track) { return track < kTracks ? slots[track] : nullptr; }
}}

Address opxy::platform::host_stock_address(Address address) {
    switch (address) {
    case 0x8fed0348: return reinterpret_cast<Address>(&open_file);
    case 0x8fed05bc: return reinterpret_cast<Address>(&read_file);
    case 0x8fed0780: return reinterpret_cast<Address>(&write_file);
    case 0x8fed00ae: return reinterpret_cast<Address>(&close_file);
    case 0x8d599074: return reinterpret_cast<Address>(&stock_save);
    case 0x8d599b10: return reinterpret_cast<Address>(&stock_deserialize);
    case 0x8d5492b0: return reinterpret_cast<Address>(&popup_active);
    case 0x8d549168: return reinterpret_cast<Address>(&popup);
    }
    std::abort();
}

// One core, as on the device: the GUI's copy stops at a point and the sequencer runs whole.
// `at` is the copy point (0..3) the sequencer's action takes, `times` how many copies it
// interrupts (each attempt passes every point once).
enum Action { kNothing, kChange, kRebuild, kSwap };
Action sequencer_action = kNothing;
unsigned at = 0, times = 0;
u8 sequenced = 0;
void fill(u32 track, u8 byte) { std::memset(state_of(track), byte, opxy::player::state_bytes); }
// The adapter's Writing around a change of State.
void change(u32 track, u8 byte) {
    volatile u32* count = &opxy::platform::player_life(slots[track])->writing;
    *count = *count + 1;
    std::memset(state_of(track), byte, opxy::player::state_bytes / 2);  // a change runs in steps:
    std::memset(state_of(track) + opxy::player::state_bytes / 2, byte, opxy::player::state_bytes / 2);
    *count = *count + 1;
}
void preempt(unsigned point) {
    if (sequencer_action == kNothing || point != at || !times) return;
    --times;
    ++sequenced;
    if (sequencer_action == kChange) {
        change(0, sequenced);
    } else if (sequencer_action == kRebuild) {
        // The same player built again on the slot (PlayerLifecycle.cpp sdk_life_build): the
        // bracket around stock's factory, which here writes over the whole slot, count too.
        const u32 base = opxy::platform::player_rebuild_begin(slots[0]);
        std::memset(slots[0], 0, sizeof slots[0]);
        fill(0, sequenced);
        opxy::platform::player_rebuild_end(slots[0], base, slots[0]);
    } else {
        // Stock removes the player (its all-notes-off and reset, each counted) and builds a
        // stock player in the slot (not counted).
        change(0, sequenced);
        change(0, sequenced);
        live[0] = tables[1];
        fill(0, static_cast<u8>(sequenced + 100));
    }
}
void copy_case(const char* name, Action a, unsigned point, unsigned count, u32 start = 0) {
    live[0] = alpha.vtable;
    std::memset(slots[0], 0, sizeof slots[0]);
    opxy::platform::player_life(slots[0])->writing = start;
    sequenced = 7;
    fill(0, sequenced);
    sequencer_action = a;
    at = point;
    times = count;
    const bool kept = opxy::platform::player_project::copy_state(0, alpha.vtable, slots[0]);
    sequencer_action = kNothing;
    const u8* copy = opxy::platform::player_project::snapshot;
    bool uniform = true;
    for (u32 i = 1; i < opxy::player::state_bytes; ++i) uniform = uniform && copy[i] == copy[0];
    if (!kept) std::printf("%s:refused\n", name);
    else if (!uniform) std::printf("%s:torn\n", name);
    else std::printf("%s:kept:%u\n", name, static_cast<unsigned>(copy[0]));
}
int copies() {
    copy_case("still", kNothing, 0, 0);
    for (unsigned point = 0; point < 4; ++point) {
        char name[16];
        std::snprintf(name, sizeof name, "change%u", point);
        copy_case(name, kChange, point, 1);
    }
    copy_case("changing", kChange, 2, 8);      // a change in every attempt's middle
    copy_case("odd", kNothing, 0, 0, 1);       // inside a change throughout
    copy_case("rebuild", kRebuild, 2, 1);      // the same player rebuilt in the middle
    copy_case("rebuild0", kRebuild, 2, 1, 0);  // ... its factory writing the count back to 0
    copy_case("rebuilt", kRebuild, 0, 1);      // rebuilt before the copy: its new State
    copy_case("swap", kSwap, 2, 1);            // another player in the middle
    copy_case("swapped", kSwap, 0, 1);         // another player before the copy
    return 0;
}

// The longest section: eight tracks, the longest ID, the full size; or the first `sized` of them
// alpha saving `bytes`.
int full(const char* path, u32 sized, u32 bytes) {
    for (u32 track = 0; track < opxy::platform::kTracks; ++track)
        place(track, track < sized ? alpha : delta, track < sized ? bytes : opxy::player::project_state_bytes,
              static_cast<u8>(track));
    std::FILE* file = std::fopen(path, "wb");
    if (!file) return 2;
    const u32 size = sdk_player_project_size();
    sdk_player_project_write(file);
    const long written = std::ftell(file);
    std::fclose(file);
    std::printf("written:%ld size:%u\n", written, size);
    return 0;
}

// Track 0's and 4's kept copies (the kept modes above).
void keep(u32 track, const opxy::platform::Player& p, u32 want, u8 seed, bool state, bool words) {
    if (state) {
        u8* area = kept_area(track, p.type());
        std::memcpy(area, &want, 4);
        for (u32 i = 4; i < opxy::player::state_bytes; ++i) area[i] = static_cast<u8>(seed + i * 7);
        kept_bits[track] |= 1u << p.type();
    }
    if (words) {
        for (u32 k = 0; k < 8; ++k) kept_words_of(track, p.type())[k] = static_cast<opxy::i32>((k + 1) << 16);
        kept_word_bits[track] |= 1u << p.type();
    }
}
void keep_all() {
    place(0, alpha, 300, 1);
    place(4, beta, 50, 3);
    keep(0, gamma_player, 40, 9, true, true);
    keep(0, delta, 0, 0, false, true);
    keep(4, alpha, opxy::player::project_state_bytes, 11, true, false);
    keep(4, gamma_player, 2000, 12, true, true);
}
int kept(int argc, char** argv, u8* project) {
    if (argc < 4) return 2;
    if (!std::strcmp(argv[2], "save")) {
        keep_all();
        return sdk_project_save(project, argv[3]) ? 0 : 1;
    }
    if (!std::strcmp(argv[2], "room")) {
        keep_all();
        std::FILE* file = std::fopen("kept-room.txt", "wb");
        if (!file) return 2;
        const u32 size = sdk_player_project_size();
        const u32 room = sdk_player_project_room(static_cast<u32>(std::strtoul(argv[3], nullptr, 10)));
        sdk_player_project_write(file);
        const long written = std::ftell(file);
        std::fclose(file);
        std::printf("room:%u written:%ld size:%u\n", room, written, size);
        return 0;
    }
    if (std::strcmp(argv[2], "load")) return 2;
    std::memset(kept_bits, 0, sizeof kept_bits);
    std::memset(kept_word_bits, 0, sizeof kept_word_bits);
    if (!sdk_project_load(project, argv[3])) return 1;
    static u8 other[16];
    const bool elsewhere = argc > 4 && !std::strcmp(argv[4], "other");
    sdk_player_project_publish(static_cast<u32>(reinterpret_cast<Address>(elsewhere ? other : project)));
    sdk_player_project_install();
    for (u32 track = 0; track < opxy::platform::kTracks; ++track)
        for (u32 i = 0; i < sdk_player_count; ++i) {
            const opxy::platform::Player* p = sdk_players[i].player();
            if (!p->saved) continue;
            const void* state;
            const opxy::i32* words;
            loaded_by = nullptr;
            if (!opxy::platform::player_kept(track, p->type(), &state, &words)) continue;
            if (state) {
                const u8* bytes = static_cast<const u8*>(state);
                u32 count, sum = 0;
                std::memcpy(&count, bytes, 4);
                for (u32 b = 0; b < count && b + 4 < opxy::player::state_bytes; ++b) sum = sum * 31 + bytes[4 + b];
                std::printf("%u:%s:state:%u:%u\n", track, p->saved->id, count, sum);
            }
            if (words) {
                std::printf("%u:%s:words", track, p->saved->id);
                for (u32 k = 0; k < 8; ++k) std::printf(":%d", static_cast<int>(words[k]));
                std::printf("\n");
            }
        }
    return 0;
}

#ifdef FIXTURE_LOCKS
// The worst a build of alpha at FIXTURE_ALPHA_ROOM can save: alpha on all eight tracks saving
// its whole room, each track keeping gamma (1024 bytes and its words), and
// open-xy.locks at its most. `save`: saves (shapes: worst; kept, every track's kept copies alone;
// small, track 0 alone and no step locks; grow, track 0 alone and a kept copy growing; middle,
// tracks 0..5 and every kept copy, no step locks; race, tracks 0..5 and two kept copies growing
// (the second after gamma's save FIXTURE_GROW_AGAIN), no step locks), then runs GUI frames, stock's
// popup busy for the first two (or FIXTURE_POPUP_BUSY) and two more. `load`: loads, publishes,
// builds each track's alpha and installs the kept copies, printing
// "<track>:<bytes>:<sum>" for each load, "<track>:<id>:<state bytes>:<words>" for each kept copy
// and "locks:<bytes read>:<valid>".
int worst(const char* how, const char* path, u8* project, const char* shape) {
    if (!std::strcmp(how, "save")) {
        for (u32 track = 0; track < opxy::platform::kTracks; ++track) {
            if (!std::strcmp(shape, "kept")) {  // kept copies alone: a stock-like player on each track
                place(track, beta, 50, 3);
                keep(track, alpha, FIXTURE_ALPHA_ROOM, static_cast<u8>(13 * track + 2), true, true);
            } else if (!std::strcmp(shape, "worst")) {
                place(track, alpha, FIXTURE_ALPHA_ROOM, static_cast<u8>(17 * track + 1));
            } else if (!std::strcmp(shape, "middle") || !std::strcmp(shape, "race")) {
                if (track < 6) place(track, alpha, FIXTURE_ALPHA_ROOM, static_cast<u8>(17 * track + 1));
                else place(track, beta, 50, 3);
            } else {  // small, grow: track 0 alone, 300 bytes
                if (track == 0) place(track, alpha, 300, 1);
                else place(track, beta, 50, 3);
            }
            if (std::strcmp(shape, "small") && std::strcmp(shape, "grow") && std::strcmp(shape, "race"))
                keep(track, gamma_player, opxy::player::project_state_bytes, static_cast<u8>(31 * track + 5), true, true);
        }
        no_locks = !std::strcmp(shape, "small") || !std::strcmp(shape, "grow") || !std::strcmp(shape, "middle") ||
                   !std::strcmp(shape, "race");
        if (!std::strcmp(shape, "grow") || !std::strcmp(shape, "race")) {
            keep(1, gamma_player, 40, 9, true, true);
            grow_gamma = true;
        }
        if (!std::strcmp(shape, "race")) {
            keep(2, gamma_player, 40, 11, true, true);
            const char* at = std::getenv("FIXTURE_GROW_AGAIN");
            grow_again = at ? static_cast<u32>(std::strtoul(at, nullptr, 10)) : 0;
        }
        if (!sdk_project_save(project, path)) return 1;
        // FIXTURE_SAVE_TWICE: saved again before any GUI frame.
        if (std::getenv("FIXTURE_SAVE_TWICE") && !sdk_project_save(project, path)) return 1;
        std::printf("gamma-saves:%u\n", gamma_saves);
        // FIXTURE_POPUP_BUSY=<n>: stock's popup up for <n> frames (2 by default); frames run until
        // two after it goes.
        const char* busy = std::getenv("FIXTURE_POPUP_BUSY");
        popup_busy = busy ? static_cast<u32>(std::strtoul(busy, nullptr, 10)) : 2;
        const u32 frames = popup_busy + 2;
        for (frame = 0; frame < frames; ++frame) sdk_project_notice_frame();
        return 0;
    }
    std::memset(kept_bits, 0, sizeof kept_bits);
    std::memset(kept_word_bits, 0, sizeof kept_word_bits);
    if (!sdk_project_load(project, path)) return 1;
    sdk_player_project_publish(static_cast<u32>(reinterpret_cast<Address>(project)));
    for (u32 track = 0; track < opxy::platform::kTracks; ++track) {
        std::memset(state_of(track), 0, opxy::player::state_bytes);
        loaded_by = nullptr;
        sdk_player_project_restore(track, alpha.type(), slots[track]);
        if (loaded_by) std::printf("%u:%u:%u\n", track, loaded_count, loaded_sum);
        else std::printf("%u:none\n", track);
    }
    sdk_player_project_install();
    for (u32 track = 0; track < opxy::platform::kTracks; ++track)
        for (const opxy::platform::Player* p : {&alpha, &gamma_player}) {
            const void* state;
            const opxy::i32* words;
            if (!opxy::platform::player_kept(track, p->type(), &state, &words)) continue;
            u32 count = 0;
            if (state) std::memcpy(&count, state, 4);
            std::printf("%u:%s:%u:%d\n", track, p->saved->id, count, words ? static_cast<int>(words[7]) : -1);
        }
    std::printf("locks:%u:%u\n", locks_read, locks_valid);
    return 0;
}
#endif

// The loader's answers for alpha, loaded from its file (LoadRooms.hpp): its room (stub_stated, 0: its file stated
// nothing), whether the heap gives the room and spilled blocks, and what it refused.
#ifdef OPXY_PLAYER_PROJECT_LOADED
u32 stub_stated = 0, stub_refused = 0, stub_spills = 0, stub_blocks = 0;
bool stub_heap = true, stub_spill = true;
u8* stub_block = nullptr;
opxy::platform::PlayerRoom stub_room = {"alpha", 0, false, nullptr};
bool is_alpha(const char* id, u32 length) { return length == 5 && !std::memcmp(id, "alpha", 5); }
const opxy::platform::PlayerRoom* sdk_loader_player_room(const char* id, u32 length, u32 make) {
    if (!is_alpha(id, length)) return nullptr;
    if (!stub_block && make && stub_stated > opxy::player::project_state_bytes) {
        if (stub_heap) {
            stub_block = static_cast<u8*>(std::calloc(opxy::player::project_room_bytes(stub_stated), 1));
            stub_room = {"alpha", stub_stated, true, stub_block};
        } else {
            ++stub_refused;
        }
    }
    if (stub_block) return &stub_room;
    if (!stub_stated || stub_stated == opxy::player::project_state_bytes) return nullptr;
    stub_room = {"alpha", stub_stated, stub_stated > opxy::player::project_state_bytes, nullptr};
    return &stub_room;
}
u32 sdk_loader_player_extra(const opxy::platform::Player*, u32, const u8**, u8**) { return 0; }
u8* sdk_loader_player_spill(const char* id, u32 length, u8* old, u32 bytes) {
    u32* was = old ? reinterpret_cast<u32*>(old) - 1 : nullptr;
    if (!bytes) {
        stub_blocks -= was != nullptr;
        std::free(was);
        return nullptr;
    }
    if (!is_alpha(id, length)) return nullptr;
    if (!stub_spill) {
        ++stub_refused;
        return nullptr;
    }
    u32* block = static_cast<u32*>(std::malloc(bytes + 4));
    *block = bytes;
    if (was) std::memcpy(block + 1, old, *was < bytes ? *was : bytes);
    stub_blocks += was == nullptr;
    std::free(was);
    ++stub_spills;
    return reinterpret_cast<u8*>(block + 1);
}
// The loader gives alpha's room back (LoadRooms.hpp freeRoom).
void stub_forget() {
    sdk_player_project_forget(&stub_room);
    std::free(stub_block);
    stub_block = nullptr;
    stub_room.room = nullptr;
}
#endif

int big(int argc, char** argv, u8* project) {
    if (argc < 4) return 2;
    if (!std::strcmp(argv[2], "save")) {
        place(0, alpha, 3000, 1);
        place(4, beta, 50, 3);
        place(5, beta, 60, 4);
        keep(4, alpha, 2500, 11, true, false);
        keep(5, alpha, 3000, 13, true, true);
        return sdk_project_save(project, argv[3]) ? 0 : 1;
    }
    std::memset(kept_bits, 0, sizeof kept_bits);
    std::memset(kept_word_bits, 0, sizeof kept_word_bits);
    live[0] = alpha.vtable;
    live[4] = live[5] = beta.vtable;
    // Loaded, published (for this project, or another one stock opens) and built, its kept copies installed.
    const auto open = [&](const char* path, bool ours) {
        if (!sdk_project_load(project, path)) return false;
        static u8 elsewhere[16];
        sdk_player_project_publish(static_cast<u32>(reinterpret_cast<Address>(ours ? project : elsewhere)));
        std::memset(state_of(0), 0, opxy::player::state_bytes);
        loaded_by = nullptr;
        sdk_player_project_restore(0, alpha.type(), slots[0]);
        sdk_player_project_install();
        return true;
    };
    (void)open;
#ifdef OPXY_PLAYER_PROJECT_LOADED
    if (!std::strcmp(argv[2], "switch") && argc > 5) {
        stub_stated = 0;
        if (!open(argv[3], false)) return 1;
        std::printf("blocks:%u\n", stub_blocks);
        if (!open(argv[3], true)) return 1;
        std::printf("blocks:%u\n", stub_blocks);
        if (!open(argv[4], true)) return 1;
        std::printf("blocks:%u\n", stub_blocks);
        return sdk_project_save(project, argv[5]) ? 0 : 1;
    }
#endif
#ifdef OPXY_PLAYER_PROJECT_LOADED
    const char* how = argc > 4 ? argv[4] : "room";
    stub_stated = std::strcmp(how, "unknown") ? 3000 : 0;
    stub_heap = !std::strcmp(how, "room");
    stub_spill = std::strcmp(how, "nospill") != 0;
    if (!std::strcmp(argv[2], "forget")) {
        stub_stated = 3000;
        sdk_player_project_begin();
        sdk_player_project_entry(0);
        sdk_player_project_id("alpha", 5);
        sdk_player_project_state();
        for (u32 i = 0; i < 3000; ++i) {
            if (i == 1500) stub_forget();
            sdk_player_project_byte(i & 0xff);
        }
        sdk_player_project_end(1);
        sdk_player_project_kept(4, "alpha", 5);
        sdk_player_project_state();
        for (u32 i = 0; i < 2500; ++i) {
            if (i == 1500) stub_forget();
            sdk_player_project_byte(i & 0xff);
        }
        sdk_player_project_end(1);
        sdk_player_project_loaded(project, 1);
    } else if (!sdk_project_load(project, argv[3])) {
        return 1;
    }
#else
    if (!sdk_project_load(project, argv[3])) return 1;
#endif
    sdk_player_project_publish(static_cast<u32>(reinterpret_cast<Address>(project)));
    std::memset(state_of(0), 0, opxy::player::state_bytes);
    loaded_by = nullptr;
    sdk_player_project_restore(0, alpha.type(), slots[0]);
    if (loaded_by) std::printf("0:%s:%u:%u\n", loaded_by, loaded_count, loaded_sum);
    else std::printf("0:none\n");
    sdk_player_project_install();
    for (u32 track = 4; track < 6; ++track) {
        const void* state;
        const opxy::i32* words;
        if (!opxy::platform::player_kept(track, alpha.type(), &state, &words) || !state) {
            std::printf("kept%u:none\n", track);
            continue;
        }
        const u8* bytes = static_cast<const u8*>(state);
        u32 count, sum = 0;
        std::memcpy(&count, bytes, 4);
        for (u32 b = 0; b < count && b < kHeld; ++b) sum = sum * 31 + bytes[4 + b];
        std::printf("kept%u:%u:%u:%d\n", track, count, sum, words ? static_cast<int>(words[7]) : -1);
    }
#ifdef OPXY_PLAYER_PROJECT_LOADED
    if (argc > 5 && !sdk_project_save(project, argv[5])) return 1;
    std::printf("refused:%u spills:%u blocks:%u\n", stub_refused, stub_spills, stub_blocks);
#endif
    return 0;
}

#ifdef OPXY_PLAYER_PROJECT_EXTRAS
int extras(bool swapped) {
    place(0, alpha, 300, 0x21);
    place(3, alpha, 200, 0x40);
    place(4, beta, 50, 3);
    keep(4, alpha, 100, 0x50, true, false);
    std::memset(alpha_extra, 0xff, sizeof alpha_extra);
    alpha_extra[0][0] = state_of(0)[4];
    alpha_extra[3][0] = state_of(3)[4];
    alpha_extra[4][0] = kept_area(4, alpha.type())[4];
    if (swapped) std::swap(alpha_extra[0][0], alpha_extra[3][0]);
    std::FILE* file = std::fopen("extras.txt", "wb");
    if (!file) return 2;
    sdk_player_project_size();
    sdk_player_project_room(100000);
    sdk_player_project_write(file);
    std::fclose(file);
    std::printf("saves:%u mismatched:%u\n", extra_saves, extra_mismatched);
    return 0;
}
#endif

// The `types` mode (above).
void print_kept(u32 track) {
    for (u32 i = 0; i < sdk_player_count; ++i) {
        const opxy::platform::Player* p = sdk_players[i].player();
        const void* state;
        const opxy::i32* words;
        if (!p->saved || !opxy::platform::player_kept(track, p->type(), &state, &words)) continue;
        if (state) {
            const u8* bytes = static_cast<const u8*>(state);
            u32 count, sum = 0;
            std::memcpy(&count, bytes, 4);
            for (u32 b = 0; b < count && b + 4 < opxy::player::state_bytes; ++b) sum = sum * 31 + bytes[4 + b];
            std::printf("%u:%s:state:%u:%u\n", track, p->saved->id, count, sum);
        }
        if (words) std::printf("%u:%s:words:%d\n", track, p->saved->id, static_cast<int>(words[7]));
    }
}
int types(int argc, char** argv, u8* project) {
    if (argc < 4) return 2;
    if (!std::strcmp(argv[2], "save")) {
        place(0, alpha, 300, 1);
        place(5, gamma_player, opxy::player::project_state_bytes, 5);
        keep(0, gamma_player, 40, 9, true, true);
        return sdk_project_save(project, argv[3]) ? 0 : 1;
    }
    if (std::strcmp(argv[2], "load")) return 2;
    std::memset(kept_bits, 0, sizeof kept_bits);
    std::memset(kept_word_bits, 0, sizeof kept_word_bits);
    if (!sdk_project_load(project, argv[3])) return 1;
    for (u32 track = 0; track < opxy::platform::kTracks; ++track) {
        u32 patterns;
        std::memcpy(&patterns, project + 0xd7c + track * 0x53f44 + 0x53f40, 4);
        if (!patterns) continue;
        std::printf("types%u:", track);
        for (u32 k = 0; k < patterns; ++k) {
            u32 type;
            std::memcpy(&type, project + 0xd7c + track * 0x53f44 + k * 0x53f4 + 0x34, 4);
            std::printf(k ? ",%u" : "%u", type);
        }
        std::printf("\n");
    }
    sdk_player_project_publish(static_cast<u32>(reinterpret_cast<Address>(project)));
    sdk_player_project_install();
    for (u32 track = 0; track < opxy::platform::kTracks; ++track) {
        u32 patterns, type;
        std::memcpy(&patterns, project + 0xd7c + track * 0x53f44 + 0x53f40, 4);
        std::memcpy(&type, project + 0xd7c + track * 0x53f44 + 0x34, 4);
        const opxy::platform::Player* p = patterns ? opxy::platform::player_owned(type) : nullptr;
        if (p) {
            live[track] = p->vtable;
            std::memset(state_of(track), 0, opxy::player::state_bytes);
            loaded_by = nullptr;
            sdk_player_project_restore(track, type, slots[track]);
            if (loaded_by) std::printf("%u:%s:%u:%u\n", track, loaded_by, loaded_count, loaded_sum);
            else std::printf("%u:none\n", track);
        }
        print_kept(track);
    }
    return argc > 4 && !sdk_project_save(project, argv[4]) ? 1 : 0;
}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
#ifdef OPXY_PLAYER_PROJECT_EXTRAS
    if (!std::strcmp(argv[1], "extras")) return extras(argc > 2 && !std::strcmp(argv[2], "swapped"));
#endif
    // A buffer of stock's project size: the reader maps machine numbers in its patterns.
    u8* project = static_cast<u8*>(std::calloc(0x54076c, 1));
    if (!project) return 2;
    if (!std::strcmp(argv[1], "save") && argc > 2) {
        place(0, alpha, 300, 1);
        place(1, alpha, 2000, 2);
        place(2, beta, 50, 3);
        place(3, alpha, 0, 4);
        place(5, gamma_player, opxy::player::project_state_bytes, 5);
        const bool busy = argc > 3 && !std::strcmp(argv[3], "busy");
        if (busy && !sdk_project_save(project, argv[2])) return 1;  // the first save keeps track 0's bytes
        if (busy || (argc > 3 && !std::strcmp(argv[3], "busy-first"))) {
            for (u32 i = 4; i < opxy::player::state_bytes; ++i) state_of(0)[i] = static_cast<u8>(i * 3);
            opxy::platform::player_life(slots[0])->writing = 1;
        }
        return sdk_project_save(project, argv[2]) ? 0 : 1;
    }
    if (!std::strcmp(argv[1], "copies")) return copies();
#ifdef FIXTURE_LOCKS
    if (!std::strcmp(argv[1], "worst") && argc > 3) return worst(argv[2], argv[3], project, argc > 4 ? argv[4] : "worst");
#endif
    if (!std::strcmp(argv[1], "kept")) return kept(argc, argv, project);
    if (!std::strcmp(argv[1], "types")) return types(argc, argv, project);
    if (!std::strcmp(argv[1], "big")) return big(argc, argv, project);
    if (!std::strcmp(argv[1], "full") && argc > 2)
        return full(argv[2], argc > 4 ? static_cast<u32>(std::strtoul(argv[3], nullptr, 10)) : 0,
                    argc > 4 ? static_cast<u32>(std::strtoul(argv[4], nullptr, 10)) : 0);
    if (argc < 3) return 2;
    if (std::strcmp(argv[1], "load")) return 2;
    if (!sdk_project_load(project, argv[2])) return 1;
    static u8 other[16];  // another project's address
    const bool elsewhere = argc > 3 && !std::strcmp(argv[3], "other");
    if (argc > 3 && !std::strcmp(argv[3], "moved"))  // stock refused it; another project there now
        *reinterpret_cast<u32*>(project + 0xd7c + 0x53f40) = 3;
    sdk_player_project_publish(static_cast<u32>(reinterpret_cast<Address>(elsewhere ? other : project)));
    // The track update builds each track's player again, from a zeroed State.
    const opxy::platform::Player* built[opxy::platform::kTracks] = {&alpha, &alpha, &beta, &alpha, nullptr, &gamma_player, nullptr, nullptr};
    for (u32 track = 0; track < opxy::platform::kTracks; ++track) {
        if (!built[track]) continue;
        // What a kept copy restored first may leave: load still gets a zeroed State.
        std::memset(state_of(track), 0xab, opxy::player::state_bytes);
        loaded_by = nullptr;
        sdk_player_project_restore(track, built[track]->type(), slots[track]);
        bool zeroed = true;
        for (u32 i = 4 + loaded_count; loaded_by && i < opxy::player::state_bytes; ++i) zeroed = zeroed && !state_of(track)[i];
        if (loaded_by && !zeroed) std::printf("%u:dirty\n", track);
        else if (loaded_by) std::printf("%u:%s:%u:%u\n", track, loaded_by, loaded_count, loaded_sum);
        else std::printf("%u:none\n", track);
    }
    // A second build on a track gets nothing: the bytes went to the first.
    loaded_by = nullptr;
    sdk_player_project_restore(0, alpha.type(), slots[0]);
    std::printf("again:%s\n", loaded_by ? loaded_by : "none");
    return 0;
}

// What a build without pattern_cc or pattern_notes gives the companion's launchpad section.
extern "C" void sdk_pattern_cc_project_reset() {}
extern "C" opxy::u32 sdk_pattern_cc_project_get(opxy::u32*) { return 0; }
extern "C" void sdk_pattern_cc_project_set(opxy::u32, opxy::u32, opxy::u32, opxy::u32) {}
extern "C" opxy::u32 sdk_pattern_notes_project_size() { return 0; }
extern "C" opxy::u32 sdk_pattern_notes_project_byte(opxy::u32) { return 0; }
extern "C" void sdk_pattern_notes_project_begin() {}
extern "C" void sdk_pattern_notes_project_byte_in(opxy::u32) {}
extern "C" void sdk_pattern_notes_project_apply() {}
