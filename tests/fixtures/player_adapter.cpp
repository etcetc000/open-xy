// Execute the generated player methods through their actual vtable. The stock
// call boundary records releases instead of jumping into firmware on the host.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "player_object_probeplayer.cpp"

#define require(x) do { if (!(x)) { std::fprintf(stderr, "line %d\n", __LINE__); std::abort(); } } while (0)
namespace {
opxy::player::Controls controls = {};
opxy::player::Plan sounded = {};
opxy::u32 released = 0, releases = 0;
}
void stock_release(void*, opxy::u32 note) { released = note; ++releases; }
void stock_reset(void*) {}
const void* stock_address(opxy::u32 address) {
    using namespace opxy::platform;
    if (address == kMaestroRelease) return reinterpret_cast<const void*>(&stock_release);
    require(address == kMaestroReset || address == kMaestroAllOff || address == kMaestroStep);
    return reinterpret_cast<const void*>(&stock_reset);
}
namespace opxy { namespace platform {
void* player_state(void* object) { return static_cast<char*>(object) + 0x800; }
player::Controls player_controls(void*) { return controls; }
void play_plan(void*, u32, const player::Plan& plan) { sounded = plan; }
void update_plan(void*, const player::Update&) { require(false); }
void player_mute_gate(void*) {}
}}
extern "C" const char probeplayer_player_id[] = "";

int main() {
    const auto* vtable = probeplayer_player()->vtable;
    // Before this fix the inherited query reads the fourth control in stock.
    require(vtable[3] != reinterpret_cast<const void*>(0x8d57d4a4));
    auto mode = reinterpret_cast<opxy::u32(*)(void*)>(const_cast<void*>(vtable[3]));
    auto on = reinterpret_cast<opxy::u32(*)(void*, opxy::u32, opxy::u32, opxy::u32, opxy::u32)>(const_cast<void*>(vtable[5]));
    auto off = reinterpret_cast<void(*)(void*, opxy::u32)>(const_cast<void*>(vtable[6]));
    for (unsigned combinations = 0; combinations < 16; ++combinations) {
        alignas(8) char slot[0x1100] = {};
        auto& state = *static_cast<probeplayer::State*>(opxy::platform::player_state(slot));
        for (unsigned i = 0; i < 4; ++i)
            controls.value[i] = combinations & (1u << i) ? 0x7fffffff : 0;
        releases = 0;
        require(mode(slot) == 0);
        require(on(slot, 65, 0, 0, 91) == 1 && sounded.count == 0);
        require(on(slot, 53, 0, 0, 91) == 1 && sounded.count == 1);
        require(sounded.tones[0].pitch == (controls.value[3] ? 65 : 53));
        require(sounded.tones[0].velocity == 91);
        off(slot, 53);
        require(releases == 1 && released == 53);
        off(slot, 65);
        require(releases == 1 && !state.modifier);
    }
    std::puts("player controls never select the stock mode; root and modifier release routes ok");
}
