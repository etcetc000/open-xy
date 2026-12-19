#pragma once
#include <opxy/ui/Frame.hpp>

namespace opxy {
namespace draw {
// The track's stock amplitude envelope as Q31 words, 0..0x7fffffff, on the
// scale of slots: a larger attack or decay is a longer stage, but a larger
// release is a shorter one (stock reads it mirrored). Sustain is a linear
// gain. These are control positions, not times; stock uses only word >> 24.
struct Envelope {
    i32 attack, decay, sustain, release;
};
struct Input {
    i32 parameters[page_controls];
    i32 elapsed; // Q10 seconds; the author clamps late/invalid frames.
    u32 track;   // Track identity, not a device address.
    union {
        u32 note_serial;
        u32 note_on_serial;
    }; // Same note-start counter; wraps modulo 2^32.
    u32 reduced_motion;
    u8 shown[page_controls]; // Declared parameter shown at each position: its own or an alternate.
    i32 slots[parameter_slots]; // Every declared parameter's value, 0 beyond the declared ones.
    u32 held_notes;      // Distinct gated MIDI pitches, 0..128; notes_unavailable if unknown.
    u32 note_off_serial; // Gate closures, excluding duplicate releases and audio release tails.
    // While Shift is held: 1, and each Shift control's choice, 0 beyond the
    // declared ones (an effect's shift row, SDK 1.7; a drum kit's, SDK 1.8).
    // A drum kit's choices are its selected key's model group, its model in
    // the group and its choke group, or without groups its model and choke
    // group; they hold at all times, shift only while Shift is held. A padMix
    // kit gives the same, though its first Shift row differs: read model, pan and
    // level (its second, pad). A padVolume kit's third choice is its key's volume
    // as dB + 30 (0..50, 30 unity), in the choke group's place with groups; a
    // padRandom kit's fourth its key's random in percent (0..100), SDK 1.23.
    u32 shift;
    u8 choices[4];
    u32 model; // A drum kit's selected key's model (its machine); 0 for other kinds.
    Envelope
        amp; // The track's amp envelope (SDK 1.10); every word envelope_unavailable if unknown.
    // A padMix drum kit's selected key (SDK 1.10): its pan, -100..100 with 0
    // centred, and its level in whole dB, -30..0, as it plays; 0 otherwise.
    // line: the row the encoders (and on a padMix kit Shift) edit, 0 the first
    // and 1 the second. The key's choke group stays in choices.
    // selected_key: a drum kit declaring SDK 1.23 or later, its selected key,
    // 0..23 for pad 53 + n; 0 otherwise (before SDK 1.23 a reserved 0).
    i8 pan;
    i8 level;
    u8 line;
    u8 selected_key;
    // A padMix drum kit's selected key's pad fields (SDK 1.10): its pad
    // controls (resources.padControls) in 0 and 1, a signed one negative below
    // 0, then FX I and FX II, 0 when it follows the track's send: for a kit
    // declaring SDK 1.15 or later its percent + 1 (1..101), for an older one
    // its step 1..7 (0, 17, 33, 50, 67, 83, 100; an amount as its nearest); 0
    // when neutral, not declared, and for other machines.
    i8 pad[4];
    // A drum kit declaring SDK 1.21 or later (drawing ABI 7); zero otherwise.
    // Latest played drum pad; zero when unavailable. Read when note_serial changes.
    // Controls reflect the GUI snapshot and current offsets, not past step locks.
    u32 trigger_key, trigger_model;
    i32 trigger_controls[parameter_slots];
};
const u32 notes_unavailable = 0xffffffffu;
const i32 envelope_unavailable = -1;
static inline bool envelope_known(const Envelope& envelope)
{
    return envelope.attack >= 0 && envelope.decay >= 0 && envelope.sustain >= 0 &&
           envelope.release >= 0;
}
static_assert(
    sizeof(Input) == 152 && __builtin_offsetof(Input, pan) == 104 &&
        __builtin_offsetof(Input, level) == 105 && __builtin_offsetof(Input, line) == 106 &&
        __builtin_offsetof(Input, selected_key) == 107 && __builtin_offsetof(Input, pad) == 108 &&
        __builtin_offsetof(Input, elapsed) == 16 && __builtin_offsetof(Input, track) == 20 &&
        __builtin_offsetof(Input, note_serial) == 24 &&
        __builtin_offsetof(Input, reduced_motion) == 28 && __builtin_offsetof(Input, shown) == 32 &&
        __builtin_offsetof(Input, slots) == 36 && __builtin_offsetof(Input, held_notes) == 68 &&
        __builtin_offsetof(Input, note_off_serial) == 72 &&
        __builtin_offsetof(Input, shift) == 76 && __builtin_offsetof(Input, choices) == 80 &&
        __builtin_offsetof(Input, model) == 84 && __builtin_offsetof(Input, amp) == 88 &&
        __builtin_offsetof(Input, trigger_key) == 112 &&
        __builtin_offsetof(Input, trigger_model) == 116 &&
        __builtin_offsetof(Input, trigger_controls) == 120,
    "Drawing input layout (display.mjs)");
} // namespace draw
} // namespace opxy

#if defined(OPXY_SDK_V2)
#include <opxy/ui/MachineScreen.hpp>
#endif
