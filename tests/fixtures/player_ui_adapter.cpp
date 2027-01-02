// Exercise the generated adapter's actual idle-poll path, without stock firmware.
#include <cassert>
#include "player_object_probeuiclock.cpp"
using opxy::u32;
bool fake_gui = false;
namespace {
alignas(8) char slot[0x1100];
u32 frame_number, focus_epoch, focused, stock_holds, stock_steps;
}
u32 stock_active(void*) { return stock_holds; }
void stock_step(void*) { ++stock_steps; }
void stock_reset(void*) {}
void stock_release(void*, u32) {}
const void* stock_address(u32 address) {
    using namespace opxy::platform;
    if (address == kMaestroActive) return reinterpret_cast<const void*>(&stock_active);
    if (address == kMaestroStep) return reinterpret_cast<const void*>(&stock_step);
    if (address == kMaestroRelease) return reinterpret_cast<const void*>(&stock_release);
    assert(address == kMaestroReset || address == kMaestroAllOff);
    return reinterpret_cast<const void*>(&stock_reset);
}
namespace opxy { namespace platform {
void* player_state(void* object) { return static_cast<char*>(object) + 0x800; }
volatile PlayerInput* player_input(void* object) {
    return reinterpret_cast<volatile PlayerInput*>(static_cast<char*>(object) + 0x800 + player::state_bytes);
}
void play_plan(void*, u32, const player::Plan&) {}
void update_plan(void*, const player::v1::Update&) { assert(false); }
void player_mute_gate(void*) {}
void player_base_controls(void*, void* into) { __builtin_memset(into, 0, 112); }
void player_ui_controls(void*, u32, u32* f, u32* e, u32* a) {
    *f = frame_number; *e = focus_epoch; *a = focused;
}
}}
extern "C" const char probeuiclock_player_id[] = "";
int main() {
    auto& s = *reinterpret_cast<probeuiclock::State*>(slot + 0x800);
    auto vt = probeuiclock_player_vtable;
    auto poll = reinterpret_cast<u32(*)(void*)>(const_cast<void*>(vt[11]));
    auto step = reinterpret_cast<void(*)(void*)>(const_cast<void*>(vt[13]));
    assert(poll(slot) == 0 && s.updates == 1); // first idle poll
    frame_number = 10;
    assert(poll(slot) == 0 && s.updates == 1); // hidden, no new drain
    focused = 1; focus_epoch = 1;
    assert(poll(slot) == 0 && s.updates == 2 && s.focused == 1 && s.epoch == 1);
    assert(poll(slot) == 0 && s.updates == 2); // duplicate poll
    ++frame_number;
    assert(poll(slot) == 0 && s.updates == 3 && s.frame == 11);
    ++frame_number; focused = 0; ++focus_epoch;
    assert(poll(slot) == 0 && s.updates == 4 && s.focused == 0 && s.epoch == 2);
    ++frame_number;
    assert(poll(slot) == 0 && s.updates == 4);
    ++frame_number; focused = 1; ++focus_epoch;
    assert(poll(slot) == 0 && s.updates == 5 && s.epoch == 3);
    stock_holds = 1; ++frame_number;
    assert(poll(slot) == 1 && s.updates == 5); // active path delegates to step
    step(slot);
    assert(s.updates == 6 && s.frame == frame_number && stock_steps == 1);
    stock_holds = 0;
    assert(poll(slot) == 0 && s.updates == 6);
    frame_number = 0xffffffffu;
    assert(poll(slot) == 0 && s.updates == 7);
    ++frame_number;
    assert(poll(slot) == 0 && s.updates == 8 && s.frame == 0);
}
