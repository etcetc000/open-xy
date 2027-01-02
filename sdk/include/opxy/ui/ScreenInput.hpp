/// @file
#pragma once
#include <opxy/detail/abi/DisplayReadings.hpp>
#include <opxy/ui/Frame.hpp>

namespace opxy {
namespace draw {
/// @brief Read the project tempo during a display callback.
/// @return Tenths of BPM in the range 200 to 3000, or zero when unavailable.
inline u32 projectTempoX10()
{
    return opxy_display_tempo();
}

/// Meter readings for one send on the GUI processor.
struct SendLevels {
    i32 input;      ///< Send input in signed Q31.
    i32 output;     ///< Effect return in signed Q31.
    bool available; ///< True even for silence if the meters were read.
};
/// @brief Read the send and return meters while drawing an effect.
/// @param track Firmware track from the display input.
/// @return Both words or zeroes with available false.
inline SendLevels sendLevels(u32 track)
{
    SendLevels levels{};
    levels.available = opxy_display_send_levels(track, &levels.input, &levels.output);
    return levels;
}

// The track's stock amplitude envelope as Q31 words, 0..0x7fffffff, on the
// scale of slots: a larger attack or decay is a longer stage, but a larger
// release is a shorter one (stock reads it mirrored). Sustain is a linear
// gain. These are control positions, not times; stock uses only word >> 24.
/// Stock amplitude controls in Q31. Release runs in the opposite direction to attack.
struct Envelope {
    i32 attack,  ///< Attack control position. Higher values take longer.
        decay,   ///< Decay control position. Higher values take longer.
        sustain, ///< Linear sustain gain in Q31.
        release; ///< Mirrored release position. Higher values fade sooner.
};
/// Wire record shared by the device and browser. Machines receive a typed view.
struct Input {
    /// Normalized control words for the current callback.
    i32 parameters[page_controls];
    /// Q10 seconds since the previous display update.
    i32 elapsed; // Q10 seconds; the author clamps late/invalid frames.
    /// Track identity for this callback, independent of the selected page.
    u32 track; // Track identity, not a device address.
    /// Alternate spellings for the same note-start counter.
    union {
        /// Wrapping start counter for the current track.
        u32 note_serial;
        /// Wrapping note-start counter. Several hits can coalesce between frames.
        u32 note_on_serial;
    }; // Same note-start counter; wraps modulo 2^32.
    /// Host request to limit display animation.
    u32 reduced_motion;
    /// Saved slot associated with each physical position.
    u8 shown[page_controls]; // Declared parameter shown at each position: its own or an alternate.
    /// Parameter words in saved order, independent of the visible row.
    i32 slots[parameter_slots]; // Every declared parameter's value, 0 beyond the declared ones.
    /// Number of keys currently down, with values above 128 indicating unavailable data.
    u32 held_notes; // Distinct gated MIDI pitches, 0..128; notes_unavailable if unknown.
    /// Wrapping release counter for the current track.
    u32 note_off_serial; // Gate closures, excluding duplicate releases and audio release tails.
    // While Shift is held: 1, and each Shift control's choice, 0 beyond the
    // declared ones (an effect's shift row; a drum kit's).
    // A drum kit's choices are its selected key's model group, its model in
    // the group and its choke group, or without groups its model and choke
    // group; they hold at all times, shift only while Shift is held. A padMix
    // kit gives the same, though its first Shift row differs: read model, pan and
    // level (its second, pad). A padVolume kit's third choice is its key's volume
    // as dB + 30 (0..50, 30 unity), in the choke group's place with groups; a
    // padRandom kit's fourth its key's random in percent (0..100).
    /// Modifier state delivered to the current page.
    u32 shift;
    /// Choice labels or indices in the order declared by the machine.
    u8 choices[4];
    /// Sound model assigned to the selected key.
    u32 model; // A drum kit's selected key's model (its machine); 0 for other kinds.
    Envelope
        /// Amplitude envelope captured from the track.
        amp; // The track's amp envelope; every word envelope_unavailable if unknown.
    // A padMix drum kit's selected key: its pan, -100..100 with 0
    // centred, and its level in whole dB, -30..0, as it plays; 0 otherwise.
    // line: the row the encoders (and on a padMix kit Shift) edit, 0 the first
    // and 1 the second. The key's choke group stays in choices.
    // selected_key: a drum kit’s selected key,
    // 0..23 for pad 53 + n; 0 otherwise.
    /// Selected pad balance from -100 through 100.
    i8 pan;
    /// Selected pad level in whole dB.
    i8 level;
    /// Zero-based row currently edited by the four encoders.
    u8 line;
    /// Index of the selected drum pad from zero through 23.
    u8 selected_key;
    // A padMix drum kit's selected key's pad fields: its pad
    // controls (resources.padControls) in 0 and 1, a signed one negative below
    // 0, then FX I and FX II, 0 when it follows the track's send: a percent plus one (1..101), zero
    // when neutral, not declared, and for other machines.
    /// Selected key's two pad controls followed by send overrides.
    i8 pad[4];
    // Played pad on a drum kit (drawing ABI 7); zero otherwise.
    // Latest played drum pad; zero when unavailable. Read when note_serial changes.
    // Controls reflect the GUI snapshot and current offsets, not past step locks.
    u32 trigger_key,   ///< Most recent played pad, 53 through 76 or zero if unavailable.
        trigger_model; ///< Model resolved for the played pad.
    /// Eight controls captured for the latest played pad.
    i32 trigger_controls[parameter_slots];
};
/// Value outside the valid held-note count range.
const u32 notes_unavailable = 0xffffffffu;
/// Sentinel used when stock envelope words cannot be read.
const i32 envelope_unavailable = -1;
/// @brief Check whether stock supplied usable envelope controls.
/// @param envelope Captured stock amplitude settings.
/// @return True when the track has a usable envelope snapshot.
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
