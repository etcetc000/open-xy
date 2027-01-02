// Host boundary double for players' pattern loops (SDK 1.44): the real player_loops service
// (PlayerLoops.cpp), the song position on a host word, stock's lock pass as a recorder, and
// two players: alpha tells loops, beta does not. Prints, for each sequenced note it plays
// through the service's hook entry, "<track>:<position>:<ticks>" and then "loop:<track>"
// whenever the service called alpha's loop on that track for a new pass, "start:<track>" for
// a transport start.
#include <cstdio>
#include <cstdlib>
#include <PlayerLoops.cpp>

using opxy::platform::Address;
using opxy::u32;

namespace {
u32 ticks96 = 0, passes = 0;
u32 lock_pass(u32, u32, u32) { ++passes; return 7; }
const void* tables[2][16];
const void* const* live[opxy::platform::kTracks];
alignas(16) unsigned char slots[opxy::platform::kTracks][64];
void loop_alpha(void* object, u32 start) {
    for (u32 t = 0; t < opxy::platform::kTracks; ++t)
        if (object == slots[t]) std::printf("%s:%u\n", start ? "start" : "loop", t);
}
const char* type_id(u32 n) { return reinterpret_cast<const char*>(static_cast<Address>(n)); }
const opxy::platform::Player alpha = {type_id(6), "Alpha", tables[0], nullptr, nullptr, {}, false, false, 0, nullptr, nullptr, &loop_alpha};
const opxy::platform::Player beta = {type_id(7), "Beta", tables[1], nullptr, nullptr, {}, false, false, 0, nullptr, nullptr, nullptr};
const opxy::platform::Player* first() { return &alpha; }
const opxy::platform::Player* second() { return &beta; }
const opxy::platform::PlayerEntry rows[2] = {{first}, {second}};
}

// No sdk_players: a note goes over no table of players.
namespace opxy { namespace platform {
void* player_object(u32 track, const void* const* vtable) {
    return track < kTracks && live[track] == vtable ? slots[track] : nullptr;
}
const Player* player_on(u32 track, void*& object) {
    for (const PlayerEntry& row : rows)
        if ((object = player_object(track, row.player()->vtable))) return row.player();
    return nullptr;
}
}}

Address opxy::platform::host_stock_address(Address address) {
    if (address == opxy::platform::kTicks96) return reinterpret_cast<Address>(&ticks96);
    if (address == 0x8d5936c0) return reinterpret_cast<Address>(&lock_pass);
    std::abort();
}

void note(u32 track, u32 position, u32 ticks) {
    ticks96 = ticks;
    std::printf("%u:%u:%u\n", track, position, ticks);
    if (sdk_loop_step(0, track, position) != 7) std::abort();
}

int main() {
    live[0] = alpha.vtable;
    live[1] = beta.vtable;
    live[2] = alpha.vtable;
    // Track 0: a two-step pattern of 4 steps (480 a step, 96 ticks a quarter, a step a 16th:
    // 24 ticks), played three times, a chord on its first step; then a transport restart.
    for (u32 pass = 0; pass < 3; ++pass) {
        const u32 base = pass * 96;
        note(0, 0, base);
        note(0, 0, base);          // the chord's second note: the same step
        note(0, 2 * 480, base + 48);
    }
    note(0, 2 * 480, 0 + 48);      // transport restarted, its first note on step 3: a start
    // Track 2: one note a pass, always at the same place.
    note(2, 480, 24);
    note(2, 480, 120);
    // Track 3: the song position standing still (read late): an earlier step is still a pass.
    live[3] = alpha.vtable;
    note(3, 0, 500);
    note(3, 960, 500);
    note(3, 0, 500);
    // Track 1: beta tells nothing.
    note(1, 0, 0);
    note(1, 0, 96);
    // Track 9 (no instrument track): nothing.
    note(9, 0, 0);
    std::printf("passes:%u\n", passes);
    return 0;
}
