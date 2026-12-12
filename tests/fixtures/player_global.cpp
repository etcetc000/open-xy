// Host boundary double for players' device-wide state (SDK 1.44): the real player_global
// service (player_global.cpp) on host stdio, run in a folder holding user/, and two tracks of
// one declaring player ("probeglobal"), whose State's first word is how many bytes its
// save_global answers and whose bytes from 4 on are what it saves; load_global writes them
// back there. Each run prints what it saw, a line each:
//   player_global boot: the first frame, then each track's take: "take:<track>:<count>:<sum>".
//   player_global edit: boot, track 0 edits, frames pass: "generation:<g>", track 1's take,
//     and "file:<n>:<bytes>" for each file once written.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <player_global.cpp>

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

const void* table[16];
alignas(16) u8 slots[opxy::platform::kTracks][0x2000];
const void* const* live[opxy::platform::kTracks];
u8* state_of(u32 track) { return slots[track] + 0x800; }
u32 save(const void* state, u8* out, u32 capacity) {
    u32 want;
    std::memcpy(&want, state, 4);
    if (want > capacity) return want;
    std::memcpy(out, static_cast<const u8*>(state) + 4, want);
    return want;
}
void load(void* state, const u8* in, u32 size) {
    std::memcpy(state, &size, 4);
    std::memcpy(static_cast<u8*>(state) + 4, in, size);
}
const opxy::platform::PlayerGlobal global = {"probeglobal", save, load};
const char* type_id(u32 n) { return reinterpret_cast<const char*>(static_cast<Address>(n)); }
const opxy::platform::Player player = {type_id(6), "Global", table, nullptr, nullptr, {}, false, false, 0, nullptr,
                                       nullptr, nullptr, &global};
const opxy::platform::Player* first() { return &player; }
const opxy::platform::PlayerEntry rows[1] = {{first}};
}

const opxy::platform::PlayerEntry* sdk_players = rows;
u32 sdk_player_count = 1;
extern "C" void sdk_machine_tables() __asm__("sdk_machine_tables");
void sdk_machine_tables() {}

namespace opxy { namespace platform {
void* player_state(void* object) { return static_cast<u8*>(object) + 0x800; }
void* player_object(u32 track, const void* const* vtable) {
    return track < kTracks && live[track] == vtable ? slots[track] : nullptr;
}
}}

Address opxy::platform::host_stock_address(Address address) {
    switch (address) {
    case 0x8fed0348: return reinterpret_cast<Address>(&open_file);
    case 0x8fed05bc: return reinterpret_cast<Address>(&read_file);
    case 0x8fed0780: return reinterpret_cast<Address>(&write_file);
    case 0x8fed00ae: return reinterpret_cast<Address>(&close_file);
    }
    std::abort();
}

// What the adapter does before a press or a drain (player_object.cpp.in take_global).
void take(u32 track) {
    volatile opxy::platform::PlayerLife* life = opxy::platform::player_life(slots[track]);
    u32 count, generation;
    const u8* bytes = opxy::platform::player_global_bytes(player.type(), count, generation);
    if (!generation || life->global_seen == generation) return;
    load(state_of(track), bytes, count);
    life->global_seen = generation;
    u32 sum = 0;
    for (u32 i = 0; i < count; ++i) sum = sum * 31 + bytes[i];
    std::printf("take:%u:%u:%u\n", track, count, sum);
}
void frames(u32 n) { for (u32 i = 0; i < n; ++i) sdk_player_global_frame(); }
void file(u32 n) {
    char path[] = "user/probeglobal.g0";
    path[sizeof path - 2] = static_cast<char>('0' + n);
    std::FILE* f = std::fopen(path, "rb");
    if (!f) return;
    std::fseek(f, 0, SEEK_END);
    std::printf("file:%u:%ld\n", n, std::ftell(f));
    std::fclose(f);
}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    live[0] = live[1] = player.vtable;
    frames(1);
    take(0);
    take(1);
    take(0);  // nothing new: no second take
    if (!std::strcmp(argv[1], "boot")) return 0;
    if (std::strcmp(argv[1], "edit")) return 2;
    // Track 0's player edits its device-wide part: 300 bytes.
    const u32 want = 300;
    std::memcpy(state_of(0), &want, 4);
    for (u32 i = 0; i < want; ++i) state_of(0)[4 + i] = static_cast<u8>(i * 7 + 1);
    // A change in the middle of a copy is never kept: the writing count odd throughout.
    opxy::platform::player_life(slots[0])->writing = 1;
    frames(30);
    u32 count, generation;
    opxy::platform::player_global_bytes(player.type(), count, generation);
    std::printf("generation:%u\n", generation);
    opxy::platform::player_life(slots[0])->writing = 2;
    frames(30);
    opxy::platform::player_global_bytes(player.type(), count, generation);
    std::printf("generation:%u\n", generation);
    // Track 1 still holds the older bytes: it is not asked until it took the new ones.
    std::memcpy(state_of(1), "\x05\0\0\0stale", 9);
    frames(30);
    opxy::platform::player_global_bytes(player.type(), count, generation);
    std::printf("generation:%u\n", generation);
    take(1);
    take(0);  // its own bytes back: the same
    file(0);
    file(1);
    frames(30);  // a second after the change: written
    file(0);
    file(1);
    return 0;
}
