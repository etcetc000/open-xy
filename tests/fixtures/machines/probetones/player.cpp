#include <opxy/player.hpp>
// Test fixture for Controls.note_source (resources.noteSource) and Plan.offset (resources.tonePitch),
// as a player porting a hardware sequencer uses them: while Latch is on, a key of the OP-XY's own
// keyboard is taken without sounding, while a MIDI-in note and a sequenced note still play; each
// note that plays starts its own key (a drum track's pad keeps its sample) moved by Offset's
// semitones.
namespace probetones {
struct State { opxy::u32 last_source; };
bool press(State& state, const opxy::player::Controls& controls, opxy::u32 note, opxy::u32 velocity,
           opxy::player::Plan& plan) {
    state.last_source = controls.note_source;
    plan.count = 0;
    if (opxy::player::choice(controls.value[0], 2) && controls.note_source == opxy::player::KeyboardNote)
        return true;
    plan.count = 1;
    plan.tones[0].pitch = static_cast<opxy::u8>(note);
    plan.tones[0].velocity = static_cast<opxy::u8>(velocity);
    plan.tones[0].delay = 0;
    plan.offset[0] = static_cast<opxy::i8>(static_cast<opxy::i32>(opxy::player::choice(controls.value[1], 25)) - 12);
    return true;
}
bool release(State&, opxy::u32) { return false; }
void display(const State& state, const opxy::player::Controls&, opxy::player::Display& display) {
    static const char* const names[4] = {"seq", "keys", "midi", "other"};
    const char* text = names[state.last_source < 4 ? state.last_source : 3];
    for (opxy::u32 i = 0; text[i]; ++i) display.text[i] = text[i];
}
}
