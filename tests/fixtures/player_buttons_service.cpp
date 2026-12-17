// The player_buttons service (player_buttons.cpp, SDK 1.39) against doubles of
// players.cpp and stock: which queued key events it takes for the selected track's
// player, and where the rest go: the extensions' router when the build links it
// (FIXTURE_EXTENSIONS), else stock's dispatcher.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "buttons_under_test.cpp"
#define require(x) do { if (!(x)) { std::fprintf(stderr,"line %d\n",__LINE__); std::abort(); } } while(0)
using opxy::u32;
namespace {
// Two tracks' 64 KiB slots: the stock object, State at 0x800, the input after it.
char* slots;
char* slot(u32 track) { return slots + 0x10000 * track; }
// Type 7 takes minus only; type 8 both; type 9 none (an SDK player without the option).
const void* minus_table[16], * both_table[16], * none_table[16];
const opxy::platform::Player minus_player={reinterpret_cast<const char*>(7),"Minus",minus_table,nullptr,nullptr,{},false,false,1,nullptr};
const opxy::platform::Player both_player={reinterpret_cast<const char*>(8),"Both",both_table,nullptr,nullptr,{},false,false,3,nullptr};
const opxy::platform::Player none_player={reinterpret_cast<const char*>(9),"None",none_table,nullptr,nullptr,{},false,false};
const opxy::platform::Player* const players[3]={&minus_player,&both_player,&none_player};
u32 selected=8, dispatched=0, routed=0, last_key=0, last_pressed=0;
const void* const* tables[2];
void dispatch(const u32* event) { ++dispatched; last_key=event[0]; last_pressed=event[1]; }
u32 selected_type() { return selected; }
}
// The GUI's screen word: 8 while the player page's controller is on top (stock's seq manager).
u32 fake_track=1, fake_input=1, fake_screen=8;
bool fake_shift=false;
extern "C" int kit_absent() { return 0; }
#if FIXTURE_EXTENSIONS
extern "C" void sdk_extensions_key(const u32* event) { ++routed; last_key=event[0]; last_pressed=event[1]; }
#else
// No extensions: the link resolves their router to kit_absent (tooling.native.service_fallbacks).
// Bind the two assembler labels to the same address, including on Mach-O.
__asm__(".globl sdk_extensions_key\n.set sdk_extensions_key, kit_absent");
#endif
const void* stock_address(u32 address) {
    if(address==0x8d57efb8) return reinterpret_cast<const void*>(&selected_type);
    require(address==0x8c0b5d58); return reinterpret_cast<const void*>(&dispatch);
}
namespace opxy { namespace platform {
volatile u32 player_page_selected=kMaestroPage;
const Player* player_owned(u32 type) {
    for (const Player* p : players) if (p->type()==type) return p;
    return nullptr;
}
volatile PlayerInput* player_input(void* object) {
    return reinterpret_cast<volatile PlayerInput*>(static_cast<char*>(object)+0x800+player::state_bytes);
}
void* player_object(u32 track, const void* const* vtable) {
    return track<2 && tables[track]==vtable ? slot(track) : nullptr;
}
}}
namespace {
u32 forwarded() {
#if FIXTURE_EXTENSIONS
    require(dispatched==0);
    return routed;
#else
    require(routed==0);
    return dispatched;
#endif
}
// One queued event through the hook's entry: it always answers stock's queue address.
void key(u32 code, u32 pressed) {
    const u32 event[4]={code, pressed, 0, 0};
    require(sdk_buttons_key_queue(event)==0x08023c78);
}
volatile opxy::platform::PlayerInput* input(u32 track) { return opxy::platform::player_input(slot(track)); }
}
int main() {
    slots=static_cast<char*>(std::calloc(2, 0x10000));
    require(slots);
    tables[1]=both_table;
    using opxy::player::minus_button;
    using opxy::player::plus_button;
    // Without Shift every press, repeat and release is stock's (the octave keys).
    key(53,1); key(53,1); key(53,0);
    require(forwarded()==3 && last_key==53 && last_pressed==0 && input(1)->shift_presses[minus_button]==0);
    // Shift + minus, Shift + plus on the player's page: counted, and stock sees none of the
    // press, its repeats or its release, even if Shift is let go first.
    fake_shift=true;
    key(53,1); require(forwarded()==3 && input(1)->shift_presses[minus_button]==1);
    key(53,1); require(forwarded()==3 && input(1)->shift_presses[minus_button]==1);
    fake_shift=false;
    key(53,0); require(forwarded()==3);
    fake_shift=true;
    key(54,1); key(54,0); require(forwarded()==3 && input(1)->shift_presses[plus_button]==1);
    // The count wraps as a byte.
    input(1)->shift_presses[plus_button]=255;
    key(54,1); key(54,0); require(input(1)->shift_presses[plus_button]==0 && forwarded()==3);
    // Other keys, Record among them, are never taken.
    key(50,1); key(50,0); key(1,1); key(1,0); require(forwarded()==7);
    // A press stock received keeps its repeats and release with stock, Shift or not.
    fake_shift=false; key(53,1); fake_shift=true; key(53,1); key(53,0);
    require(forwarded()==10 && input(1)->shift_presses[minus_button]==1);
    // Another page shown: stock's.
    opxy::platform::player_page_selected=12;
    key(53,1); key(53,0); require(forwarded()==12 && input(1)->shift_presses[minus_button]==1);
    opxy::platform::player_page_selected=opxy::platform::kMaestroPage;
    // Key input disabled: stock's (which ignores it).
    fake_input=0; key(53,1); key(53,0); require(forwarded()==14); fake_input=1;
    // The instrument screen (0), or a menu or overlay over the page (its own mode): stock's.
    fake_screen=0; key(53,1); key(53,0); require(forwarded()==16);
    fake_screen=9; key(53,1); key(53,0); require(forwarded()==18);
    fake_screen=8; key(53,1); key(53,0); require(forwarded()==18 && input(1)->shift_presses[minus_button]==2);
    // A player claiming minus only: plus stays stock's.
    selected=7; tables[1]=minus_table;
    key(54,1); key(54,0); require(forwarded()==20);
    key(53,1); key(53,0); require(forwarded()==20 && input(1)->shift_presses[minus_button]==3);
    // A player declaring none, an unowned type, a track without the player object, a track
    // outside the eight: stock's.
    selected=9; tables[1]=none_table; key(53,1); key(53,0); require(forwarded()==22);
    selected=3; key(53,1); key(53,0); require(forwarded()==24);
    selected=8; tables[1]=nullptr; key(53,1); key(53,0); require(forwarded()==26);
    tables[1]=both_table; fake_track=9; key(53,1); key(53,0); require(forwarded()==28);
    // Only the selected track's player counts.
    fake_track=0; tables[0]=both_table; key(54,1); key(54,0);
    require(input(0)->shift_presses[plus_button]==1 && input(1)->shift_presses[plus_button]==0 && forwarded()==28);
    std::free(slots);
    std::puts("player Shift buttons take only their own presses");
}
