// Host boundary double for the real GUI platform adapter, plus the public
// frame-to-frame event contract. No oscillator or machine behavior is tested.
#include <cstdio>
#include <cstdlib>
#include <NoteActivity.cpp>
#include <opxy/ui/MachineScreen.hpp>

namespace {
unsigned char gates[16 * 128];
unsigned calls;
void require(bool condition, const char* message) {
    if (!condition) { std::fprintf(stderr, "%s\n", message); std::exit(1); }
}
opxy::u32 clear_gate(opxy::u32 track, opxy::u32 note) {
    ++calls;
    if (track < 16 && note < 128) gates[track * 128 + note] = 0;
    return 0x1234;
}
void events(opxy::draw::NoteTracker& tracker, opxy::draw::Input& input, bool start, bool end, bool released) {
    const auto e = tracker.update(input);
    require(e.hold_started == start && e.hold_ended == end && e.note_released == released, "Wrong note events");
}
}

opxy::platform::Address opxy::platform::host_stock_address(opxy::platform::Address address) {
    if (address >= kNoteMap && address < kNoteMap + sizeof(gates))
        return reinterpret_cast<Address>(&gates[address - kNoteMap]);
    if (address == 0x8d5b7d2c) return reinterpret_cast<Address>(&clear_gate);
    std::abort();
}

int main() {
    using namespace opxy::draw;
    Input input = {}; NoteTracker tracker = {};
    events(tracker, input, false, false, false);
    input.held_notes = 2; events(tracker, input, true, false, false);
    input.held_notes = 1; input.note_off_serial = 1; events(tracker, input, false, false, true);
    events(tracker, input, false, false, false);
    input.held_notes = 0; input.note_off_serial = 2; events(tracker, input, false, true, true);
    // A whole tap between frames reports a release but fabricates no hold edge.
    ++input.note_off_serial; ++input.note_serial; events(tracker, input, false, false, true);
    require(input.note_on_serial == input.note_serial, "Start serial alias changed");
    input.track = 1; input.held_notes = 3; input.note_off_serial = 0xffffffffu;
    events(tracker, input, false, false, false);
    input.note_off_serial = 0; events(tracker, input, false, false, true);
    tracker.reset(); events(tracker, input, false, false, false);
    input.held_notes = notes_unavailable; events(tracker, input, false, false, false);
    input.held_notes = 0; events(tracker, input, false, false, false);

    gates[60] = gates[64] = gates[128 + 60] = 1;
    input.note_serial = 47;
    sdk_display_note_activity(0, &input);
    require(input.held_notes == 2 && !input.note_off_serial && input.note_serial == 47, "Gate snapshot changed other input");
    require(sdk_note_off(0,60) == 0x1234 && calls == 1 && !gates[60], "Stock release not preserved");
    sdk_display_note_activity(0, &input);
    require(input.held_notes == 1 && input.note_off_serial == 1, "Partial release lost");
    sdk_note_off(0,60); sdk_display_note_activity(0, &input);
    require(input.note_off_serial == 1 && calls == 2, "Duplicate release counted or swallowed");
    sdk_display_note_activity(1, &input);
    require(input.held_notes == 1 && !input.note_off_serial, "Tracks contaminated each other");
    releases[0] = 0xffffffffu;
    sdk_note_off(0,64); sdk_display_note_activity(0, &input);
    require(!input.held_notes && !input.note_off_serial, "Release counter did not wrap");
    gates[8*128 + 60] = 1;
    sdk_note_off(8,60); sdk_display_note_activity(8, &input);
    require(!input.held_notes && !input.note_off_serial && !gates[8*128+60] && calls == 4, "Non-instrument routing changed");
    sdk_display_note_activity(0xffffffffu, &input);
    require(!input.held_notes && !input.note_off_serial, "Invalid track read stock memory");
    for (unsigned note = 0; note < 128; ++note) gates[7*128+note] = 1;
    sdk_display_note_activity(7, &input); require(input.held_notes == 128, "Full polyphony truncated");

    // Exercise the public synth view over successive frames sharing one input.
    opxy::detail::abi::ScreenHistory history{};
    auto keyboard = [&](opxy::u32 track) {
        input.track = track;
        input.trigger_controls[detail::kHeldPitchWords] = detail::kRequestHeldPitches;
        sdk_display_note_activity(track, &input);
        return opxy::detail::abi::screen<opxy::SynthScreenInput, 0>(input, history);
    };
    const auto full = keyboard(7);
    for (unsigned pitch = 0; pitch < 128; ++pitch) {
        require(full.pitchHeld(pitch), "Full keyboard lost a pitch");
    }
    gates[3*128 + 40] = gates[3*128 + 64] = 1;
    const auto chord = keyboard(3);
    require(chord.pitchHeld(40) && chord.pitchHeld(64) && !chord.pitchHeld(60),
            "Keyboard leaked pitches across tracks");
    sdk_note_off(3, 40);
    const auto partial = keyboard(3);
    require(!partial.pitchHeld(40) && partial.pitchHeld(64) && partial.releaseSerial() == 1,
            "Release changed the wrong gate");
    sdk_note_off(3, 64);
    const auto empty = keyboard(3);
    require(empty.hasHeldPitches() && !empty.pitchHeld(64) && empty.heldNotes().value() == 0,
            "An empty keyboard is still available");
    require(!keyboard(8).hasHeldPitches(), "Aux track exposed a keyboard");

    // A kit uses the same storage for the played pad, not a keyboard request.
    auto& words = input.trigger_controls;
    for (int i = 0; i < 8; ++i) words[i] = 10 + i;
    sdk_display_note_activity(7, &input);
    for (int i = 0; i < 8; ++i) {
        require(words[i] == 10 + i, "Keyboard replaced a drum control");
    }

    // Each pitch's gate and release count, for the screen's pad attribution.
    opxy::u8 held[128], released[128];
    gates[2*128 + 40] = 1;
    sdk_note_pitches(2, held, released);
    require(held[40] && !held[41] && !released[40], "Pitch gates wrong");
    sdk_note_off(2,40); sdk_note_off(2,40); sdk_note_pitches(2, held, released);
    require(!held[40] && released[40] == 1 && !released[41], "Pitch release not counted once");
    sdk_note_pitches(9, held, released);
    require(!held[60] && !released[60], "Invalid track read stock memory");
    return 0;
}
