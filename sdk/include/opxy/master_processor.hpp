// One selectable stereo master processor; independent of its algorithm or UI.
#pragma once
#include <opxy/audio.hpp>
#include <opxy/transport.hpp>
namespace opxy { namespace master {
const u32 frames = block_frames, sample_rate = 44100;
// prepare() reads the eight parameter slots, then the shift row's four choices
// as stepped words (slots 8..11, 0 beyond the declared ones).
const u32 shift_controls = 4, prepared_slots = parameter_slots + shift_controls;
struct Processor {
    const char* label;
    void (*reset)(); // Audio role, bounded/no allocation: discard all retained audio.
    void (*prepare)(Parameters parameters);
    void (*process)(i32* left, i32* right);
    // Optional (null when omitted): the audio clock's tempo and transport,
    // called on the audio role before prepare() in every block.
    void (*transport)(const Transport& transport);
};
// GUI role only (a master panel's display): the project's tempo in tenths of
// BPM, 0 when unknown. Never call it from an audio callback.
u32 project_bpm_x10();
}} // namespace opxy::master
