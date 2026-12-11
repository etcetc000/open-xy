// A note player's encoder turns (SDK 1.44) through its generated adapter
// (player_object.cpp.in): the test player (tests/test_players.py PlayerEncoderTurns),
// declaring encoderTurns, compiled with OPXY_PLAYER_TURNS and optionally
// OPXY_PLAYER_BUTTONS, OPXY_PLAYER_INSTRUMENT and OPXY_PLAYER_CONTROL_UPDATES. Its
// Controls carry, last, the turns players.cpp counts in the input beside State.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "player_object_probeturns.cpp"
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
void play_plan(void*,u32,const player::Plan&) {}
void update_plan(void*,const player::Update&) {}
void player_keep_state(void*,u32) {}
// players.cpp's controls (or the track instrument's), which carry neither presses nor
// turns: written in place up to the first member the adapter appends, a marker in the
// first word; past it the adapter's own.
void base(void* into) {
    ++base_calls;
#if OPXY_PLAYER_BUTTONS
    std::memset(into, 0, __builtin_offsetof(player::Controls, shift_presses));
#else
    std::memset(into, 0, __builtin_offsetof(player::Controls, turns));
#endif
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
extern "C" const char probeturns_player_id[]="";
int main() {
    using opxy::player::Controls;
    // turns is appended last: after clicks, instrument or shift_presses.
    const u32 before = 112
#if OPXY_PLAYER_INSTRUMENT
        + 4
#endif
#if OPXY_PLAYER_BUTTONS
        + 4
#endif
        ;
    require(__builtin_offsetof(Controls, turns)==before && __builtin_offsetof(Controls, built)==before+32 &&
            sizeof(Controls)==before+36);
    // The counts follow the input but are not part of it: the input, and so every kept
    // copy and the room past them, is as without the counts (player_lifecycle.cpp).
    static_assert(sizeof(opxy::platform::PlayerInput)==72, "input");
    static_assert(opxy::platform::kPlayerTurnsOffset==0x1048 && sizeof(opxy::platform::PlayerTurns)==40 &&
                  __builtin_offsetof(opxy::platform::PlayerTurns, events)==32 &&
                  __builtin_offsetof(opxy::platform::PlayerTurns, builds)==36, "turn counts");
    static_assert(__builtin_offsetof(opxy::platform::PlayerLife, turns_seen)==120 &&
                  sizeof(opxy::platform::PlayerLife)==124, "lifecycle words");
    const void* const* vt=probeturns_player_vtable;
    auto on=reinterpret_cast<u32(*)(void*,u32,u32,u32,u32)>(const_cast<void*>(vt[5]));
    probeturns::State& s=*reinterpret_cast<probeturns::State*>(slot+0x800);
    volatile opxy::platform::PlayerTurns* input=opxy::platform::player_turns(slot);
    input->turns[0]=-3; input->turns[7]=0x7fffffff;
    // A press sees the base's controls and the counted turns.
    require(on(slot,60,0,0,100)==1 && s.marker==0x1234 && s.first==-3 && s.last==0x7fffffff && base_calls>=1);
#if OPXY_PLAYER_CONTROL_UPDATES
    // With controlUpdates a turn counted while nothing is held drains update() at the next ask,
    // even when no control word moved (a word at its end): the turn events say so.
    auto active=reinterpret_cast<u32(*)(void*)>(const_cast<void*>(vt[11]));
    volatile opxy::platform::PlayerLife* life=opxy::platform::player_life(slot);
    life->seen=0;
    require(active(slot)==0);
    const u32 u=s.updates;
    require(active(slot)==0 && s.updates==u);
    input->turns[0]=-4; input->events=input->events+1;
    require(active(slot)==0 && s.updates==u+1 && s.first==-4);
    require(active(slot)==0 && s.updates==u+1);
    // A count the drain saw without its event (written between) still drains once the event lands.
    input->events=input->events+1;
    require(active(slot)==0 && s.updates==u+2);
    require(active(slot)==0 && s.updates==u+2);
#endif
    // The build generation arrives as Controls.built; a Stop (stock reset) and all-notes-off
    // leave it and the counts alone, so a player keeps its baselines across them.
    {
        volatile opxy::platform::PlayerTurns* counted=opxy::platform::player_turns(slot);
        counted->builds=41; counted->turns[0]=9;
        require(on(slot,60,0,0,100)==1 && s.built==41 && s.first==9);
        auto reset=reinterpret_cast<void(*)(void*)>(const_cast<void*>(vt[7]));
        auto all_off=reinterpret_cast<void(*)(void*)>(const_cast<void*>(vt[10]));
        reset(slot);
        all_off(slot);
        require(counted->builds==41 && counted->turns[0]==9);
        require(on(slot,60,0,0,100)==1 && s.built==41 && s.first==9);
    }
    // turns_only reaches the turn entry through the Player: the player's own, or 0 without one.
    {
        const opxy::platform::Player* p=probeturns_player();
        require(p->turns_only);
        s.only=0x5;
#if PROBE_NO_TURNS_ONLY
        require(p->turns_only(slot+0x800)==0);
#else
        require(p->turns_only(slot+0x800)==0x5);
#endif
    }
    std::puts("player encoder turns run through the generated adapter");
}
