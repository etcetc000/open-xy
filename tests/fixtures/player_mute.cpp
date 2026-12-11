// Track mute for SDK players (players.hpp player_mute_gate), through the player's generated
// adapter (player_object.cpp.in) and the SDK's own chord-record edits (player_plans.hpp), over
// a model of stock's Maestro step and release (OS 1.2.1):
// - step (8d57d8cc, each record through 8d57d5e8): a tone whose delay is 0 starts (note start
//   8d595738), and every tone's delay counts down by one; a record left with no tones goes;
// - release (8d57d744, each record of the root through 8d57d6d0): every tone at or below 0
//   ends (8d595420), and the record is emptied.
// The gate here is players.cpp's: the scene flag stock reads for the track (8d584474), muted at
// 2, then player_park_due on the object's records. The test player (mute_probe_player.cpp)
// plays its key every 4 steps; each run is compared with one that is never muted.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "player_object_probemute.cpp"
#include <player_plans.hpp>
#define require(x) do { if (!(x)) { std::fprintf(stderr,"line %d: %s\n",__LINE__,#x); std::abort(); } } while(0)
using opxy::u32;
using opxy::i32;
using opxy::platform::PlayerChord;
namespace {
const u32 kRecords = 0x10c, kHeld = 0x34c, kTrack = 2, kTicks = 48;
alignas(8) char slot[0x1100];
u32 flags[8];                       // the current scene's flags per track; 2 is muted
int sounding[128];
u32 ons[kTicks], offs[kTicks];      // per tick, the pitch's note-ons and note-offs
u32 tick;
PlayerChord* records() { return reinterpret_cast<PlayerChord*>(slot + kRecords); }
volatile u32& held() { return *reinterpret_cast<volatile u32*>(slot + kHeld); }
void note_on(u32 pitch) { require(pitch < 128 && sounding[pitch] == 0); ++sounding[pitch]; ++ons[tick]; }
void note_off(u32 pitch) { require(pitch < 128 && sounding[pitch] == 1); --sounding[pitch]; ++offs[tick]; }
void release_stock(void* object, u32 root) {
    require(object == slot);
    for (u32 i = 0; i < held(); ++i) {
        PlayerChord& r = records()[i];
        if (r.root != root) continue;
        for (u32 j = 0; j < r.count; ++j)
            if (r.tones[j].delay <= 0) note_off(r.tones[j].pitch);
        r.count = 0;
    }
}
void step_stock(void* object) {
    require(object == slot);
    for (u32 i = 0; i < held();) {
        PlayerChord& r = records()[i];
        for (u32 j = 0; j < r.count; ++j) {
            if (r.tones[j].delay == 0) note_on(r.tones[j].pitch);
            r.tones[j].delay = r.tones[j].delay - 1;
        }
        if (r.count) { ++i; continue; }
        for (u32 k = i; k + 1 < held(); ++k) records()[k] = records()[k + 1];
        held() = held() - 1;
    }
}
u32 active_stock(void*) { return held() != 0; }
void reset_stock(void*) { require(false); }
void all_off_stock(void*) { require(false); }
}  // namespace
bool fake_gui = false;
const void* stock_address(u32 address) {
    using namespace opxy::platform;
    if (address == kMaestroActive) return reinterpret_cast<const void*>(&active_stock);
    if (address == kMaestroReset) return reinterpret_cast<const void*>(&reset_stock);
    if (address == kMaestroAllOff) return reinterpret_cast<const void*>(&all_off_stock);
    if (address == kMaestroStep) return reinterpret_cast<const void*>(&step_stock);
    require(address == kMaestroRelease);
    return reinterpret_cast<const void*>(&release_stock);
}
namespace opxy { namespace platform {
void* player_state(void* object) { return static_cast<char*>(object) + 0x800; }
player::Controls player_controls(void*) { return player::Controls{}; }
void player_keep_state(void*, u32) {}
void play_plan(void* object, u32 root, const player::Plan& plan) {
    if (!plan.count) return;
    player_store(records(), held(), root, plan, false, false, [object](u32 note) { release_stock(object, note); });
}
void update_plan(void* object, const player::Update& u) {
    player_store(records(), held(), u.root, u.plan, true, u.mode == player::Add,
                 [object](u32 note) { release_stock(object, note); });
}
// players.cpp's gate, with the fixture's scene flags for stock's getter.
void player_mute_gate(void* object) {
    const u32 track = *reinterpret_cast<const volatile u32*>(static_cast<char*>(object) + 4);
    if (track >= 8 || flags[track] != 2) return;
    player_park_due(records(), held());
}
}}
extern "C" u32 sdk_life_routing(void*) { return 0; }
extern "C" const char probemute_player_id[] = "";

namespace {
struct Run { u32 ons[kTicks], offs[kTicks], steps, played; };
// Presses the key at tick 0 and releases it at tick 2, with the track's flags `scene` from tick
// `from` to `to`; stock's clock steps the player on every tick it answers active.
Run run(u32 from, u32 to, u32 scene) {
    std::memset(slot, 0, sizeof slot);
    std::memset(sounding, 0, sizeof sounding);
    std::memset(ons, 0, sizeof ons);
    std::memset(offs, 0, sizeof offs);
    *reinterpret_cast<u32*>(slot + 4) = kTrack;
    const void* const* vt = probemute_player_vtable;
    auto on = reinterpret_cast<u32(*)(void*, u32, u32, u32, u32)>(const_cast<void*>(vt[5]));
    auto off = reinterpret_cast<void(*)(void*, u32)>(const_cast<void*>(vt[6]));
    auto active = reinterpret_cast<u32(*)(void*)>(const_cast<void*>(vt[11]));
    auto step = reinterpret_cast<void(*)(void*)>(const_cast<void*>(vt[13]));
    Run r = {};
    for (tick = 0; tick < kTicks; ++tick) {
        flags[kTrack] = tick >= from && tick < to ? scene : 0;
        flags[kTrack + 1] = 2;  // another track's mute is not this one's
        if (tick == 0) require(on(slot, 60, 0, 0, 100) == 1);
        if (tick == 2) off(slot, 60);
        if (active(slot)) step(slot);
    }
    std::memcpy(r.ons, ons, sizeof ons);
    std::memcpy(r.offs, offs, sizeof offs);
    r.steps = reinterpret_cast<probemute::State*>(slot + 0x800)->steps;
    for (u32 t = 0; t < kTicks; ++t) r.played += ons[t];
    return r;
}
}  // namespace

int main() {
    const Run plain = run(0, 0, 0);
    // Never muted: the key sounds every 4 steps and ends 2 steps after each start.
    require(plain.played >= 10);
    u32 first = 0;
    while (!plain.ons[first]) ++first;
    for (u32 t = first; t < kTicks; ++t) {
        require(plain.ons[t] == ((t - first) % 4 == 0 ? 1u : 0u));
        require(plain.offs[t] == (t >= first + 2 && (t - first - 2) % 4 == 0 ? 1u : 0u));
    }
    // Muted from the tick after a start (the key sounding) until 5 starts later.
    const u32 from = first + 8 + 1, to = from + 20;
    const Run muted = run(from, to, 2);
    for (u32 t = 0; t < kTicks; ++t) {
        // No note starts while muted; outside the mute, every start is where it is unmuted, so
        // the player kept its time and resumes on its own grid with the first tone due after.
        require(muted.ons[t] == (t >= from && t < to ? 0u : plain.ons[t]));
        // The note sounding when the mute came ends at its own release, as it does unmuted; a
        // dropped note (due 2 ticks before its release) is never ended: note_off requires a
        // sounding pitch.
        const bool dropped = t >= 2 && t - 2 >= from && t - 2 < to;
        require(muted.offs[t] == (dropped ? 0u : plain.offs[t]));
    }
    require(muted.offs[from + 1] == 1);
    require(muted.steps == plain.steps);  // the player ran through the mute
    require(muted.played < plain.played);
    // Stock's muted is the flag byte at 2 exactly (8d584474 compared with 2): other flags play.
    const Run other = run(from, to, 3);
    for (u32 t = 0; t < kTicks; ++t) require(other.ons[t] == plain.ons[t] && other.offs[t] == plain.offs[t]);
    // Muted for the whole run, from the press: nothing sounds and nothing ends, and the
    // player still steps.
    const Run silent = run(0, kTicks, 2);
    require(silent.played == 0 && silent.steps == plain.steps);
    for (u32 t = 0; t < kTicks; ++t) require(silent.offs[t] == 0);
    std::puts("a muted track's player keeps time, drops the notes due, lets sounding notes end and resumes on unmute");
}
