#include "Players.hpp"

// One snapshot copied from the same prefix on every capability combination.
using namespace opxy;
using namespace opxy::player;

namespace opxy::platform {
PlayerInput input{};
volatile PlayerInput* player_input(void*) { return &input; }
void player_base_controls(void*, void* into) {
    auto& base = *static_cast<opxy::player::v1::Controls*>(into);
    base = {};
    base.shift = 1;
    base.lowest_key = 53;
    base.shift_value[5] = 10;
    base.clicks[3] = 9;
}
#if OPXY_PLAYER_INSTRUMENT
void sdk_instrument_controls_into(void* object, void* into) {
    player_base_controls(object, into);
    static_cast<opxy::player::v1::Controls*>(into)->instrument = 1;
}
#endif
}
int main() {
    static_assert(sizeof(Controls) == 188);
    static_assert(hasTrackInstrument() == bool(OPXY_PLAYER_FEATURES & 1));
    static_assert(hasShiftButtons() == bool(OPXY_PLAYER_FEATURES & 2));
    static_assert(hasEncoderTurns() == bool(OPXY_PLAYER_FEATURES & 4));
    static_assert(hasNoteSource() == bool(OPXY_PLAYER_FEATURES & 8));
    struct Storage {
        char pad[platform::kPlayerTurnsOffset];
        platform::PlayerTurns turns;
    } data{};
    platform::input.shift_presses[3] = 12;
    data.turns.turns[2] = 11;
    data.turns.read[2] = 15;
    auto controls = platform::controls_with_presses(&data);
    return !(controls.isShiftHeld() && controls.lowest_key == 53 && controls.clicks[3] == 9 &&
             controls.shift_value[5] == 10 &&
             controls.instrument == (hasTrackInstrument() ? InstrumentKind::DrumInstrument : InstrumentKind::OtherInstrument) &&
             controls.shift_presses[3] == (hasShiftButtons() ? 12 : 0) &&
             controls.turns[2] == (hasEncoderTurns() ? 11 : 0) &&
             controls.turned[2] == (hasEncoderTurns() ? -4 : 0) &&
             controls.note_source == (hasNoteSource() ? NoteSource::OtherNote : NoteSource::SequencedNote));
}
