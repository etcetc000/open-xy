#include "players.hpp"
#include <cassert>
#include <cstddef>
using namespace opxy;
using namespace opxy::platform;
using opxy::player::Controls;
namespace opxy { namespace platform {
void player_base_controls(void*, void* into) {
    __builtin_memset(into, 0, 112);
    auto* words = static_cast<i32*>(into);
    for (u32 i = 0; i < 8; ++i) words[i] = i + 12;
}
#if OPXY_PLAYER_INSTRUMENT
void sdk_instrument_controls_into(void* object, void* into) {
    player_base_controls(object, into);
    static_cast<Controls*>(into)->instrument = 1;
}
#endif
volatile PlayerInput* player_input(void*) {
    static PlayerInput input{};
    input.shift_presses[0] = 5;
    return &input;
}
}}
constexpr unsigned prefix = 112 + 4 * OPXY_PLAYER_INSTRUMENT +
    4 * OPXY_PLAYER_BUTTONS + 64 * OPXY_PLAYER_TURNS;
#if OPXY_PLAYER_UI_CLOCK
static_assert(sizeof(Controls) == prefix + 12, "UI fields append only");
static_assert(offsetof(Controls, ui_frame) == prefix, "prefix preserved");
#else
static_assert(sizeof(Controls) == prefix, "legacy layout unchanged");
#endif
int main() {
#if OPXY_PLAYER_UI_CLOCK
    alignas(4) char object[kPlayerTurnsOffset + sizeof(PlayerTurns)]{};
    player_turns(object)->turns[0] = 12;
    player_turns(object)->read[0] = 4;
    auto c = controls_with_presses(object);
    assert(c.value[0] == 12 && c.value[7] == 19);
    assert(c.ui_frame == 0 && c.ui_focus_epoch == 0 && c.ui_focused == 0);
#if OPXY_PLAYER_INSTRUMENT
    assert(c.instrument == 1);
#endif
#if OPXY_PLAYER_BUTTONS
    assert(c.shift_presses[0] == 5);
#endif
#if OPXY_PLAYER_TURNS
    assert(c.turns[0] == 12 && c.turned[0] == 8);
#endif
#endif
}
