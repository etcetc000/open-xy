// Main-thread WebAssembly drawing transport. Separate from audio scheduling.
#include "display_binding.hpp"
#include <opxy/sample_overview.hpp>
#include <opxy/synth_shift.hpp>
namespace {
opxy::binding::DisplayState state;
opxy::draw::Input input;
opxy::binding::Frame frame;
// The overview a sample engine's screen reads; the host writes it (empty until then).
// Its gain starts unavailable, as on the device while a track holds no sample.
opxy::draw::SampleOverview sample = {0, 0, 0, 0, 0, 0, 0, 0, 0, {}, {}, opxy::draw::gain_unavailable};
// A synth's Shift row (opxy/synth_shift.hpp); the host writes it (zeros until then).
opxy::draw::ShiftRow shift_row = {0, 0, {}};
}
const opxy::draw::SampleOverview* opxy_sample_overview() { return &sample; }
const opxy::draw::ShiftRow* opxy_synth_shift(opxy::u32) { return &shift_row; }
extern "C" {
// A preview shows one machine on one track.
opxy::u32 sdk_control_copies(opxy::u32) { return 1; }
opxy::i32 sdk_control_display(opxy::u32) { return 0; }
opxy::u32 sdk_control_project_name(char* out, opxy::u32 capacity) { if (out && capacity) out[0] = 0; return 0; }
opxy::u32 sdk_control_project_copied() { return 0; }
static opxy::u32 meterTrack;
static opxy::i32 meterInput, meterOutput;
void opxy_display_set_send(opxy::u32 track, opxy::i32 inputValue, opxy::i32 outputValue) {
    meterTrack = track;
    meterInput = inputValue;
    meterOutput = outputValue;
}
bool opxy_display_send_levels(opxy::u32 track, opxy::i32* in, opxy::i32* out) {
    if (track != meterTrack || track < 14 || track > 15) return false;
    *in = meterInput;
    *out = meterOutput;
    return true;
}
static opxy::u32 displayTempo;
opxy::u32 opxy_display_tempo() { return displayTempo; }
void opxy_display_set_tempo(opxy::u32 value) { displayTempo = value; }
opxy::u32 opxy_display_abi() { return 7; }
opxy::u32 opxy_display_state_bytes() { return sizeof(state); }
opxy::u32 opxy_display_input_bytes() { return sizeof(input); }
opxy::u32 opxy_display_frame_bytes() { return sizeof(frame); }
opxy::binding::DisplayState* opxy_display_state() { return &state; }
opxy::draw::Input* opxy_display_input() { return &input; }
opxy::binding::Frame* opxy_display_frame() { return &frame; }
void opxy_display_reset() { opxy::binding::display_reset(&state, &frame); }
void opxy_display_render() { opxy::binding::display_render(&state, &input, &frame); }
opxy::u32 opxy_display_valid() { return opxy::binding::display_valid(&frame); }
opxy::draw::SampleOverview* opxy_display_sample() { return &sample; }
opxy::draw::ShiftRow* opxy_display_shift() { return &shift_row; }
}
