// A note player's note source (SDK 1.46, resources.noteSource) through its generated adapter
// (player_object.cpp.in), compiled as a player declaring noteSource and tonePitch compiles its
// own units (OPXY_PLAYER_NOTE_SOURCE, OPXY_PLAYER_TONE_PITCH). The fixture player
// (tests/fixtures/machines/probetones) ignores a key of the OP-XY's own keyboard while its
// Latch is on and plays every other note with its Offset control's semitones. sdk_player_note_source is what
// the service's stub (player_source_hooks.s) writes before stock calls the player's note-on;
// press reads it into Controls.note_source, and only press: the rest of Controls is the
// player's as Players.cpp builds it, its note_source OtherNote.
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include "player_object_probetones.cpp"
#define require(x) do { if (!(x)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #x); std::abort(); } } while (0)
using opxy::u32;
using opxy::u8;
namespace {
alignas(8) char slot[0x1100];
opxy::player::Controls controls;
u32 plays, played_root, played_count, played_pitch;
int played_offset;
u32 unexpected(void*) { require(false); return 0; }
}
bool fake_gui = false;
const void* stock_address(u32) { return reinterpret_cast<const void*>(&unexpected); }
namespace opxy { namespace platform {
volatile u8 sdk_player_note_source;  // the stub's byte, declared extern "C" by Players.hpp
void* player_state(void* object) { return static_cast<char*>(object) + 0x800; }
// Players.cpp's Controls up to clicks; the note source after them is Players.hpp's.
void player_base_controls(void*, void* into) { std::memcpy(into, &controls, offsetof(player::Controls, note_source)); }
void player_keep_state(void*, u32) {}
void release_root(void* object, u32 root) { stock<void(void*, u32)>(kMaestroRelease)(object, root); }
void play_plan(void*, u32, const player::Plan&) { require(false); }
void update_plan(void*, const player::Update&) { require(false); }
void player_mute_gate(void*) {}
void player_output(void*, player::Display&) {}
// The tone pitch service's entries (TonePitch.cpp; host-tested by tone_pitch_service.cpp).
void tone_play(void* object, u32 root, const player::Plan& plan) {
    require(object == slot);
    played_root = root; played_count = plan.count;
    if (!plan.count) return;  // a press taking its note without a tone (play_plan stores nothing)
    ++plays;
    played_pitch = plan.tones[0].pitch; played_offset = plan.offset[0];
}
void tone_update(void*, const player::Update&) { require(false); }
void tone_step(void*) { require(false); }
}}
extern "C" u32 sdk_life_routing(void*) { return 0; }
extern "C" const char probetones_player_id[] = "";

static_assert(sizeof(opxy::player::Controls) == 116, "Controls.note_source is appended after clicks");
static_assert(offsetof(opxy::player::Controls, note_source) == 112, "note_source follows clicks");
static_assert(opxy::player::SequencedNote == 0 && opxy::player::KeyboardNote == 1 && opxy::player::MidiNote == 2 &&
              opxy::player::OtherNote == 3, "the note sources' values");

int main() {
    const void* const* vt = probetones_player_vtable;
    auto on = reinterpret_cast<u32 (*)(void*, u32, u32, u32, u32)>(const_cast<void*>(vt[5]));
    const auto state = reinterpret_cast<probetones::State*>(slot + 0x800);
    // Outside press (update, display, a lifecycle callback) a declaring player reads OtherNote.
    std::memset(&controls, 0x5a, sizeof controls);
    require(opxy::platform::controls_with_presses(slot).note_source == opxy::player::OtherNote);
    std::memset(&controls, 0, sizeof controls);
    controls.value[1] = 0x7fffffff;                  // Offset: +12
    for (u32 latch : {0u, 1u})
        for (u32 source = 0; source < 4; ++source) {
            controls.value[0] = latch ? 0x7fffffff : 0;
            opxy::platform::sdk_player_note_source = static_cast<u8>(source);
            plays = 0;
            require(on(slot, 60 + source, 0, source == 1, 99) == 1);
            require(state->last_source == source);
            const bool ignored = latch && source == opxy::player::KeyboardNote;
            require(plays == (ignored ? 0u : 1u));
            if (!ignored)
                require(played_root == 60 + source && played_count == 1 && played_pitch == 60 + source &&
                        played_offset == 12);
        }
    std::puts("player note source passed");
    return 0;
}
