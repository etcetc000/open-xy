// Exercise the generated callbacks. Stock calls are replaced by a clock that
// only dispatches with held records and compacts empty records on every step.
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include "player_object_probeplayer.cpp"
#include <player_plans.hpp>
#define require(x) do { if (!(x)) { std::fprintf(stderr, "line %d\n", __LINE__); std::abort(); } } while (0)
using namespace opxy;
using namespace opxy::platform;
namespace {
struct Track {
    probeplayer::State state;
    PlayerChord records[kPlayerChords];
    u32 held;
};
void compact(void* object) {
    Track& t = *static_cast<Track*>(object);
    u32 used = 0;
    for (u32 i = 0; i < t.held; ++i)
        if (t.records[i].count) t.records[used++] = t.records[i];
    t.held = used;
}
void stock_release(void* object, u32 note) {
    Track& t = *static_cast<Track*>(object);
    for (u32 i = 0; i < t.held; ++i)
        if (t.records[i].root == note) t.records[i].count = 0;
}
void stock_clear(void* object) {
    Track& t = *static_cast<Track*>(object);
    require(!t.held || t.records[0].count); // The adapter retired the silent record.
    t.held = 0;
}
}
const void* stock_address(u32 address) {
    if (address == kMaestroStep) return reinterpret_cast<const void*>(&compact);
    if (address == kMaestroRelease) return reinterpret_cast<const void*>(&stock_release);
    require(address == kMaestroReset || address == kMaestroAllOff);
    return reinterpret_cast<const void*>(&stock_clear);
}
namespace opxy { namespace platform {
void* player_state(void* object) { return &static_cast<Track*>(object)->state; }
player::Controls player_controls(void*) { return {}; }
void player_clock_pending(void* object, bool pending) {
    Track& t = *static_cast<Track*>(object);
    player_clock_record(t.records, t.held, pending);
}
void play_plan(void* object, u32 root, const player::Plan& plan) {
    Track& t = *static_cast<Track*>(object);
    if (plan.count) player_store(t.records, t.held, root, plan, false, false,
                                 [object](u32 note) { stock_release(object, note); });
}
void update_plan(void*, const player::Update&) { require(false); }
}}
extern "C" const char probeplayer_player_id[] = "";
int main() {
    Track t = {};
    auto vt = probeplayer_player()->vtable;
    auto on = reinterpret_cast<u32(*)(void*,u32,u32,u32,u32)>(const_cast<void*>(vt[5]));
    auto off = reinterpret_cast<void(*)(void*,u32)>(const_cast<void*>(vt[6]));
    auto step = reinterpret_cast<void(*)(void*)>(const_cast<void*>(vt[13]));
#ifdef LEGACY_CLOCK_TEST
    on(&t, 80, 0, 0, 96);
    off(&t, 80);
    step(&t);
    require(!t.held && !t.state.ticks && t.state.remaining == 3);
#else
    for (unsigned stop : {7u, 10u}) {
        require(on(&t, 80, 0, 0, 96) && t.held == 1 && !t.records[0].count);
        off(&t, 80);
        for (u32 i = 0; i < 10; ++i) if (t.held) step(&t);
        require(t.state.ticks == 3 && !t.held);
        on(&t, 80, 0, 0, 96);
        reinterpret_cast<void(*)(void*)>(const_cast<void*>(vt[stop]))(&t);
        require(!t.state.remaining && !t.state.ticks && !t.held);
    }
    // Key-up clears the last real chord before the delayed work is due.
    on(&t, 60, 0, 0, 96);
    on(&t, 80, 0, 0, 96);
    off(&t, 60);
    off(&t, 80);
    for (u32 i = 0; i < 10; ++i) if (t.held) step(&t);
    require(!t.held && t.state.ticks == 3);
    reinterpret_cast<void(*)(void*)>(const_cast<void*>(vt[7]))(&t);
    on(&t, 80, 0, 0, 96);
    for (u32 n = 0; n < 8; ++n) on(&t, n, 0, 0, 90 + n);
    for (u32 i = 0; i < 4; ++i) step(&t);
    require(t.state.ticks == 3 && t.held == 8);
    for (u32 n = 0; n < 8; ++n) {
        require(t.records[n].count == 1 && t.records[n].root == n);
        require(t.records[n].tones[0].velocity == 90 + n);
        off(&t, n);
    }
    step(&t);
    require(!t.held && t.state.ticks == 3);
#endif
}
