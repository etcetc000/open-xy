// Host boundary double for players' project state (SDK 1.41): the real companion writer and
// reader (project_companion.cpp) and the real player_project service (player_project.cpp),
// stock's newlib file calls on host stdio, stock's save and deserialize as known bytes, and
// three players: alpha and gamma keep their state with the project, beta does not.
//
// player_project save <song.xy>: saves the project with alpha on tracks 0 (300 bytes), 1 (an
//   answer of 2000: too large) and 3 (an answer of 0: nothing), beta on track 2, gamma on
//   track 5 (exactly 1024 bytes).
// player_project save <song.xy> busy: the same, with track 0's player inside a change of its
//   State (its writing count odd) throughout: track 0 is saved without state.
// player_project torn: a thread changes track 0's State as the sequencer does while the
//   save's copy runs again and again; every copy it keeps is one whole State.
// player_project load <song.xy> [other]: loads it, publishes it (or, with `other`, another
//   project) and builds each track's player again as the track update does, printing what
//   each build's load got: "<track>:<player>:<bytes>:<sum>" or "<track>:none".
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <project_companion.cpp>
#include "project_master.hpp"
#include <player_project.cpp>

// What startup.cpp gives a build without the control service or the step-lock handles.
extern "C" opxy::u32 sdk_project_kept(void*) { return 0; }
extern "C" void sdk_project_loaded(const char*) {}
extern "C" opxy::u32 sdk_project_locks_size(void*, opxy::u32) { return 0; }
extern "C" void sdk_project_locks_write(void*) {}
extern "C" void sdk_project_locks_begin() {}
extern "C" void sdk_project_locks_byte(opxy::u32) {}
extern "C" void sdk_project_locks_loaded(void*, opxy::u32) {}
// What startup.cpp gives a build with players' project state.
extern "C" opxy::u32 sdk_project_players_size() { return sdk_player_project_size(); }
extern "C" void sdk_project_players_write(void* f) { sdk_player_project_write(f); }
extern "C" void sdk_project_players_begin() { sdk_player_project_begin(); }
extern "C" void sdk_project_players_entry(opxy::u32 t) { sdk_player_project_entry(t); }
extern "C" void sdk_project_players_id(const char* i, opxy::u32 n) { sdk_player_project_id(i, n); }
extern "C" void sdk_project_players_state() { sdk_player_project_state(); }
extern "C" void sdk_project_players_byte(opxy::u32 b) { sdk_player_project_byte(b); }
extern "C" void sdk_project_players_end(opxy::u32 ok) { sdk_player_project_end(ok); }
extern "C" void sdk_project_players_loaded(void* p, opxy::u32 v) { sdk_player_project_loaded(p, v); }

using opxy::platform::Address;
using opxy::u32;
using opxy::u8;

namespace {
void* open_file(const char* path, const char* mode) { return std::fopen(path, mode); }
u32 read_file(void* data, u32 size, u32 count, void* file) {
    return static_cast<u32>(std::fread(data, size, count, static_cast<std::FILE*>(file)));
}
u32 write_file(const void* data, u32 size, u32 count, void* file) {
    return static_cast<u32>(std::fwrite(data, size, count, static_cast<std::FILE*>(file)));
}
int close_file(void* file) { return std::fclose(static_cast<std::FILE*>(file)); }
u32 stock_save(void*, const char* path) {
    std::FILE* file = std::fopen(path, "wb");
    if (!file) return 0;
    for (unsigned i = 0; i < 3000; ++i) std::fputc(static_cast<int>(i * 13 % 251), file);
    std::fclose(file);
    return 1;
}
u32 stock_deserialize(void*, const char*) { return 1; }

// Each track's player: its method table, and its State, whose first word is the byte
// count its save answers and whose bytes from 4 on are what it saves.
const void* tables[3][16];
const void* const* live[opxy::platform::kTracks];
// Each track's 64 KiB slot, State at 0x800 and the lifecycle words at 0x1080, as players.cpp lays it out.
alignas(16) u8 slots[opxy::platform::kTracks][0x10000];
u8* state_of(u32 track) { return slots[track] + 0x800; }
const char* loaded_by = nullptr;
u32 loaded_count = 0, loaded_sum = 0;

u32 save(const void* state, u8* out, u32 capacity) {
    const u8* s = static_cast<const u8*>(state);
    u32 want;
    std::memcpy(&want, s, 4);
    if (want > capacity) return want;  // does not fit: writes nothing
    std::memcpy(out, s + 4, want);
    return want;
}
bool load_named(const char* name, void* state, const u8* in, u32 size) {
    loaded_by = name;
    loaded_count = size;
    loaded_sum = 0;
    for (u32 i = 0; i < size; ++i) loaded_sum = loaded_sum * 31 + in[i];
    std::memcpy(static_cast<u8*>(state) + 4, in, size);
    return true;
}
bool load_alpha(void* state, const u8* in, u32 size) { return load_named("alpha", state, in, size); }
bool load_gamma(void* state, const u8* in, u32 size) { return load_named("gamma", state, in, size); }
const opxy::platform::PlayerSaved alpha_saved = {"alpha", save, load_alpha};
const opxy::platform::PlayerSaved gamma_saved = {"gamma", save, load_gamma};
const char* type_id(u32 n) { return reinterpret_cast<const char*>(static_cast<Address>(n)); }
const opxy::platform::Player alpha = {type_id(6), "Alpha", tables[0], nullptr, nullptr, {}, false, false, 0, nullptr, &alpha_saved};
const opxy::platform::Player beta = {type_id(7), "Beta", tables[1], nullptr, nullptr, {}, false, false, 0, nullptr, nullptr};
const opxy::platform::Player gamma_player = {type_id(8), "Gamma", tables[2], nullptr, nullptr, {}, false, false, 0, nullptr, &gamma_saved};
const opxy::platform::Player* first() { return &alpha; }
const opxy::platform::Player* second() { return &beta; }
const opxy::platform::Player* third() { return &gamma_player; }
const opxy::platform::PlayerEntry rows[3] = {{first}, {second}, {third}};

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
const opxy::platform::PlayerEntry* sdk_players = rows;
u32 sdk_player_count = 3;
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
}}

Address opxy::platform::host_stock_address(Address address) {
    switch (address) {
    case 0x8fed0348: return reinterpret_cast<Address>(&open_file);
    case 0x8fed05bc: return reinterpret_cast<Address>(&read_file);
    case 0x8fed0780: return reinterpret_cast<Address>(&write_file);
    case 0x8fed00ae: return reinterpret_cast<Address>(&close_file);
    case 0x8d599074: return reinterpret_cast<Address>(&stock_save);
    case 0x8d599b10: return reinterpret_cast<Address>(&stock_deserialize);
    }
    std::abort();
}

// The sequencer's side: each change of State inside an odd writing count (the adapter's
// Writing), every byte of the change the same value. A copy the save keeps must be uniform.
int torn() {
    std::memset(slots[0], 0, sizeof slots[0]);
    volatile u32* writing = &opxy::platform::player_life(slots[0])->writing;
    volatile bool stop = false;
    std::thread sequencer([&] {
        for (u32 value = 1; !stop; ++value) {
            *writing = *writing + 1;
            __asm__ volatile("" ::: "memory");
            for (u32 i = 0; i < opxy::player::state_bytes; ++i)
                static_cast<volatile u8*>(state_of(0))[i] = static_cast<u8>(value);
            __asm__ volatile("" ::: "memory");
            *writing = *writing + 1;
        }
    });
    u32 kept = 0, refused = 0;
    for (u32 n = 0; n < 200000; ++n) {
        if (!opxy::platform::player_project::copy_state(slots[0])) { ++refused; continue; }
        ++kept;
        const u8* copy = opxy::platform::player_project::snapshot;
        for (u32 i = 1; i < opxy::player::state_bytes; ++i)
            if (copy[i] != copy[0]) { stop = true; sequencer.join(); std::printf("torn\n"); return 1; }
    }
    stop = true;
    sequencer.join();
    std::printf("kept:%u refused:%u\n", kept ? 1u : 0u, refused ? 1u : 0u);
    return 0;
}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    // A buffer of stock's project size: the reader maps machine numbers in its patterns.
    u8* project = static_cast<u8*>(std::calloc(0x54076c, 1));
    if (!project) return 2;
    if (!std::strcmp(argv[1], "save") && argc > 2) {
        place(0, alpha, 300, 1);
        place(1, alpha, 2000, 2);
        place(2, beta, 50, 3);
        place(3, alpha, 0, 4);
        place(5, gamma_player, opxy::player::project_state_bytes, 5);
        if (argc > 3 && !std::strcmp(argv[3], "busy")) opxy::platform::player_life(slots[0])->writing = 1;
        return sdk_project_save(project, argv[2]) ? 0 : 1;
    }
    if (!std::strcmp(argv[1], "torn")) return torn();
    if (argc < 3) return 2;
    if (std::strcmp(argv[1], "load")) return 2;
    if (!sdk_project_load(project, argv[2])) return 1;
    static u8 other[16];  // another project's address
    const bool elsewhere = argc > 3 && !std::strcmp(argv[3], "other");
    sdk_player_project_publish(static_cast<u32>(reinterpret_cast<Address>(elsewhere ? other : project)));
    // The track update builds each track's player again, from a zeroed State.
    const opxy::platform::Player* built[opxy::platform::kTracks] = {&alpha, &alpha, &beta, &alpha, nullptr, &gamma_player, nullptr, nullptr};
    for (u32 track = 0; track < opxy::platform::kTracks; ++track) {
        if (!built[track]) continue;
        std::memset(state_of(track), 0, opxy::player::state_bytes);
        loaded_by = nullptr;
        sdk_player_project_restore(track, built[track]->type(), slots[track]);
        if (loaded_by) std::printf("%u:%s:%u:%u\n", track, loaded_by, loaded_count, loaded_sum);
        else std::printf("%u:none\n", track);
    }
    // A second build on a track gets nothing: the bytes went to the first.
    loaded_by = nullptr;
    sdk_player_project_restore(0, alpha.type(), slots[0]);
    std::printf("again:%s\n", loaded_by ? loaded_by : "none");
    return 0;
}
