// A note player's Shift buttons (SDK 1.39) through its generated adapter
// (player_object.cpp.in): the test player (tests/test_players.py PlayerShiftButtons),
// declaring shiftButtons, compiled with OPXY_PLAYER_BUTTONS and optionally
// OPXY_PLAYER_INSTRUMENT and OPXY_PLAYER_CONTROL_UPDATES. Its Controls carry the
// presses the service counts in the input beside State; its record names its buttons.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "player_object_probebuttons.cpp"
#define require(x) do { if (!(x)) { std::fprintf(stderr,"line %d\n",__LINE__); std::abort(); } } while(0)
using opxy::u32;
using opxy::i32;
namespace {
// The object in its track's slot: State at 0x800, the input after it, the lifecycle words at 0x1080.
alignas(8) char slot[0x1100];
u32 holds=0, base_calls=0;
}
u32 active_stock(void*) { return holds; }
void stock_method(void*) {}
void release_stock(void*,u32) {}
const void* stock_address(u32 address) {
    using namespace opxy::platform;
    if(address==kMaestroActive) return reinterpret_cast<const void*>(&active_stock);
    if(address==kMaestroRelease) return reinterpret_cast<const void*>(&release_stock);
    require(address==kMaestroReset || address==kMaestroAllOff || address==kMaestroStep);
    return reinterpret_cast<const void*>(&stock_method);
}
namespace opxy { namespace platform {
void* player_state(void* object) { return static_cast<char*>(object)+0x800; }
volatile PlayerInput* player_input(void* object) {
    return reinterpret_cast<volatile PlayerInput*>(static_cast<char*>(object)+0x800+player::state_bytes);
}
void release_root(void* object, u32 root) { stock<void(void*, u32)>(kMaestroRelease)(object, root); }
void play_plan(void*,u32,const player::Plan&) {}
void update_plan(void*,const player::Update&) {}
void player_mute_gate(void*) {}
void player_keep_state(void*,u32) {}
// Players.cpp's controls (or the track instrument's), which carry no presses: written
// in place up to shift_presses, a marker in the first word; past them the adapter's own.
void base(void* into) {
    ++base_calls;
    std::memset(into, 0, __builtin_offsetof(player::Controls, shift_presses));
    const u32 marker = 0x1234;
    std::memcpy(into, &marker, 4);
}
#if OPXY_PLAYER_INSTRUMENT
void sdk_instrument_controls_into(void*, void* into) { base(into); }
#else
void player_base_controls(void*, void* into) { base(into); }
#endif
}}
extern "C" u32 sdk_life_routing(void*) { return 0; }
extern "C" const char probebuttons_player_id[]="";
int main() {
    using opxy::player::Controls;
    // shift_presses is appended last: after clicks, or after instrument.
#if OPXY_PLAYER_INSTRUMENT
    static_assert(sizeof(Controls)==120 && __builtin_offsetof(Controls, shift_presses)==116, "layout");
#else
    static_assert(sizeof(Controls)==116 && __builtin_offsetof(Controls, shift_presses)==112, "layout");
#endif
    static_assert(sizeof(opxy::platform::PlayerInput)==72, "input");
    static_assert(__builtin_offsetof(opxy::platform::PlayerInput, shift_presses)==68, "input presses");
    // The record names the buttons it takes (minus and plus here) where padding was.
    const opxy::platform::Player* p=probebuttons_player();
    require(p->shift_buttons==3 && p->shift==nullptr);
    const void* const* vt=probebuttons_player_vtable;
    auto on=reinterpret_cast<u32(*)(void*,u32,u32,u32,u32)>(const_cast<void*>(vt[5]));
    probebuttons::State& s=*reinterpret_cast<probebuttons::State*>(slot+0x800);
    volatile opxy::platform::PlayerInput* input=opxy::platform::player_input(slot);
    input->shift_presses[0]=3; input->shift_presses[1]=250;
    // A press sees the base's controls and the counted presses.
    require(on(slot,60,0,0,100)==1 && s.marker==0x1234 && s.minus==3 && s.plus==250 && base_calls>=1);
#if OPXY_PLAYER_CONTROL_UPDATES
    // With controlUpdates a press counted while nothing is held drains update() at the next ask.
    auto active=reinterpret_cast<u32(*)(void*)>(const_cast<void*>(vt[11]));
    volatile opxy::platform::PlayerLife* life=opxy::platform::player_life(slot);
    life->seen=0;
    require(active(slot)==0);
    const u32 u=s.updates;
    require(active(slot)==0 && s.updates==u);
    input->shift_presses[1]=251; require(active(slot)==0 && s.updates==u+1 && s.plus==251);
    require(active(slot)==0 && s.updates==u+1);
    input->shift_presses[0]=4; require(active(slot)==0 && s.updates==u+2 && s.minus==4);
#endif
    std::puts("player Shift buttons run through the generated adapter");
}
