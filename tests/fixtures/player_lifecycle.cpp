// A note player's lifecycle options (SDK 1.38) through its generated adapter
// (player_object.cpp.in): the test player (tests/test_players.py PlayerLifecycle)
// compiled with the defines a player declaring controlUpdates, lifecycle and saveShift
// gets (a two-entry shift row), or with none, as a player declaring none.
#include <cstdio>
#include <cstdlib>
#include "player_object_probelife.cpp"
#define require(x) do { if (!(x)) { std::fprintf(stderr,"line %d\n",__LINE__); std::abort(); } } while(0)
using opxy::u32;
using opxy::i32;
namespace {
u32 holds=0, resets=0, offs=0, steps=0, kept=0, kept_type=0;
// The object in its track's slot: State at 0x800, the lifecycle words at 0x1080.
alignas(8) char slot[0x1100];
opxy::player::Controls controls{};
}
bool fake_gui=false;
u32 active_stock(void*) { return holds; }
void reset_stock(void*) { ++resets; }
void all_off_stock(void*) { ++offs; }
void step_stock(void*) { ++steps; }
void release_stock(void*,u32) {}
const void* stock_address(u32 address) {
    using namespace opxy::platform;
    if(address==kMaestroActive) return reinterpret_cast<const void*>(&active_stock);
    if(address==kMaestroReset) return reinterpret_cast<const void*>(&reset_stock);
    if(address==kMaestroAllOff) return reinterpret_cast<const void*>(&all_off_stock);
    if(address==kMaestroStep) return reinterpret_cast<const void*>(&step_stock);
    require(address==kMaestroRelease); return reinterpret_cast<const void*>(&release_stock);
}
namespace opxy { namespace platform {
void* player_state(void* object) {
#if defined(TEST_TIMED_TAP) && OPXY_PLAYER_PROJECT_STATE
    // Project saves may only copy a settled State, including during a timed step.
    require(player_life(object)->writing & 1);
#endif
    return static_cast<char*>(object)+0x800;
}
player::Controls player_controls(void*) { return controls; }
void release_root(void* object, u32 root) { stock<void(void*, u32)>(kMaestroRelease)(object, root); }
void play_plan(void*,u32,const player::Plan&) {}
void update_plan(void*,const player::Update&) {}
void player_mute_gate(void*) {}
void player_keep_state(void*,u32 type) { ++kept; kept_type=type; }
}}
extern "C" u32 sdk_life_routing(void*) { return 0; }
extern "C" const char probelife_player_id[]="";
int main() {
    const void* const* vt=probelife_player_vtable;
    auto on=reinterpret_cast<u32(*)(void*,u32,u32,u32,u32)>(const_cast<void*>(vt[5]));
    auto reset=reinterpret_cast<void(*)(void*)>(const_cast<void*>(vt[7]));
    auto alloff=reinterpret_cast<void(*)(void*)>(const_cast<void*>(vt[10]));
    auto step=reinterpret_cast<void(*)(void*)>(const_cast<void*>(vt[13]));
    (void)step;
    probelife::State& s=*reinterpret_cast<probelife::State*>(slot+0x800);
    volatile opxy::platform::PlayerLife* life=opxy::platform::player_life(slot);
    require(reinterpret_cast<char*>(const_cast<opxy::platform::PlayerLife*>(life))==slot+0x1080);
    // The service's build sets the words to 0 (player_lifecycle_service.cpp checks it).
    life->quiet=0; life->seen=0;
#if OPXY_PLAYER_CONTROL_UPDATES || OPXY_PLAYER_LIFECYCLE
    auto active=reinterpret_cast<u32(*)(void*)>(const_cast<void*>(vt[11]));
    require(vt[11]!=reinterpret_cast<const void*>(0x8d57d464));
#else
    require(vt[11]==reinterpret_cast<const void*>(0x8d57d464));
#endif
#ifdef TEST_TIMED_TAP
    auto release=reinterpret_cast<void(*)(void*,u32)>(const_cast<void*>(vt[6]));
    require(on(slot,60,0,0,97)==1 && holds==0 && s.elapsed==0);
    for (u32 t=1;t<=67;++t) {
        require(active(slot)==1);
        controls.value[0]=t;
        if(t==8) release(slot,60);
        step(slot);
#if OPXY_PLAYER_PROJECT_STATE
        require(!(life->writing & 1));
#endif
#if OPXY_PLAYER_TIMED_STEP
        require(s.elapsed==t && s.attack==(t>=60) && s.off==(t>=67));
#else
        require(s.elapsed==0 && !s.attack && !s.off);
#endif
    }
#if OPXY_PLAYER_TIMED_STEP
    require(active(slot)==0);
    // Quiet from a reset or an all-notes-off until the next press: a step from stock then
    // leaves State alone, even a State whose step() would advance.
    require(on(slot,60,0,0,97)==1 && life->quiet==0);
    step(slot); require(s.elapsed==1);
    reset(slot); require(life->quiet==1 && s.elapsed==0);
    s.run=1; s.elapsed=5; step(slot); require(s.elapsed==5);
    require(on(slot,60,0,0,97)==1 && life->quiet==0 && s.elapsed==0);
    step(slot); require(s.elapsed==1);
    alloff(slot); require(life->quiet==1 && s.elapsed==0);
    s.run=1; s.elapsed=5; step(slot); require(s.elapsed==5);
    // The next press ends the quiet.
    require(on(slot,60,0,0,97)==1); step(slot); require(s.elapsed==1);
#endif
    return 0;
#endif
#if OPXY_PLAYER_CONTROL_UPDATES
    // Stock asks +0x2c once a tick: the first ask after the build drains update() once,
    // with nothing held and nothing changed, and answers stock's (no record: 0).
    require(active(slot)==0 && s.updates==1 && life->seen==1 && steps==0);
    require(active(slot)==0 && s.updates==1);
    // Every control the player reads drains once when it changes: a click, a turn of a
    // control, a Shift value, a Shift turn. No step is added: stock's answer stands.
    controls.clicks[2]=1; require(active(slot)==0 && s.updates==2);
    controls.value[1]=5; require(active(slot)==0 && s.updates==3);
    controls.shift_turns[3]=-2; require(active(slot)==0 && s.updates==4);
    controls.shift_value[3]=7; require(active(slot)==0 && s.updates==5);
    require(active(slot)==0 && s.updates==5 && steps==0);
    // The device's clock asks on the GUI processor (its sequencer thread runs there): the
    // ask drains whatever the role flag says.
    fake_gui=true; controls.clicks[0]=1; require(active(slot)==0 && s.updates==6);
    fake_gui=false; require(active(slot)==0 && s.updates==6);
    // While stock steps the player (a record held) the ask never drains: an update then could
    // release tones off the step. step_player drains right before the step, as without the option.
    holds=1; controls.clicks[0]=2; require(active(slot)==1 && s.updates==6);
    step(slot); require(steps==1 && s.updates==7); holds=0;
    require(active(slot)==0 && s.updates==7);
    controls.clicks[0]=3; holds=1; require(active(slot)==1 && s.updates==7); holds=0;
    require(active(slot)==0 && s.updates==8);
    // A press's drain reads the controls too, and a step's.
    controls.clicks[1]=4; require(on(slot,60,0,0,100)==1 && s.updates==9);
    require(active(slot)==0 && s.updates==9);
    controls.clicks[1]=5; step(slot); require(steps==2 && s.updates==10 && active(slot)==0 && s.updates==10);
#endif
#if OPXY_PLAYER_SAVE_SHIFT
    // The shift row (two entries) is parameter words 4 and 5; past the row, the input's words.
    require(vt[3]==reinterpret_cast<const void*>(&sdk_life_routing));
    controls.value[4]=0x11110000; controls.value[5]=0x22220000; controls.value[6]=0x33330000;
    controls.shift_value[0]=1; controls.shift_value[1]=2; controls.shift_value[2]=3;
    require(on(slot,61,0,0,100)==1 && s.shift[0]==0x11110000 && s.shift[1]==0x22220000 && s.shift[2]==3);
#else
    require(vt[3]!=reinterpret_cast<const void*>(&sdk_life_routing));
    controls.value[4]=0x11110000; controls.shift_value[0]=1;
    require(on(slot,61,0,0,100)==1 && s.shift[0]==1);
#endif
    const u32 type=static_cast<u32>(reinterpret_cast<__UINTPTR_TYPE__>(probelife_player_id));
#if OPXY_PLAYER_LIFECYCLE
    // running() keeps it stepping without a record.
    s.run=1; require(active(slot)==1);
#if OPXY_PLAYER_CONTROL_UPDATES
    // A running player is stepped: its drains stay before its steps, never in the ask.
    { const u32 u=s.updates; controls.clicks[3]=7; require(active(slot)==1 && s.updates==u);
      step(slot); require(s.updates==u+1 && active(slot)==1 && s.updates==u+1); }
#endif
    // Stock's clock keeps its started byte (+0x08) while +0x2c stays true. A taken press with
    // no record clears it, so the clock restarts at the press as for a stock press; with a
    // record held the clock is already the press's, as stock's is.
    slot[8]=1; holds=1; require(on(slot,64,0,0,100)==1 && slot[8]==1);
    holds=0; require(on(slot,65,0,0,100)==1 && slot[8]==0);
    // All-notes-off: stock's, then stock's reset clears the chord records; quiet until
    // the next press, and State as reset left it kept for the player menu.
    const u32 r0=resets, o0=offs;
    alloff(slot);
    require(offs==o0+1 && resets==r0+1 && life->quiet==1 && kept==1 && kept_type==type && s.run==0 && s.keep==1);
    s.run=1; require(active(slot)==0);   // quiet: not asked to run
    holds=1; require(active(slot)==1); holds=0;
    require(on(slot,62,0,0,100)==1 && life->quiet==0 && active(slot)==1);
    reset(slot); require(resets==r0+2 && life->quiet==1 && kept==2 && active(slot)==0);
#else
    // Without lifecycle a press leaves stock's clock alone.
    slot[8]=1; require(on(slot,64,0,0,100)==1 && slot[8]==1);
    const u32 r0=resets;
    alloff(slot); require(offs==1 && resets==r0 && kept==0);
    reset(slot); require(resets==r0+1 && kept==0);
    (void)type;
#endif
    std::puts("player lifecycle options run through the generated adapter");
}
