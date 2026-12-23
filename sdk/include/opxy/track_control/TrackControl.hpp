/// @file
// A controller runs control() once per GUI tick while it owns the Aux track
// in resources.trackControl.aux. Legacy synth declarations use the same service.
// It reads every track's live parameters and may overlay other instrument
// tracks' values for that tick. A step's parameter lock always plays as written:
// no overlay is written over a parameter a lock holds.
// Overlays never reach the saved project: stock keeps its own values, and a
// parameter the machine stops overlaying returns to them. A stored write
// (store) changes stock's own value instead, as an encoder edit does.
//
// Controllers require "unique": true. Only the active controller on the
// supported Aux track (CV) receives ticks. It has one copy of its state.
#pragma once
#include <opxy/core/Types.hpp>
#include <opxy/detail/abi/TrackControl.hpp>
#include <opxy/hardware/Track.hpp>
#include <opxy/hardware/TrackParameter.hpp>
#include <opxy/time/Transport.hpp>
namespace opxy {
namespace control {
/// Live parameter word count per track.
const u32 track_parameters = hardware::kTrackWords;
/// Maximum edits or events accepted in one control tick.
const u32 overlay_capacity = 64;
// Stored writes a machine may make in one tick (store).
/// Maximum edits or events accepted in one control tick.
const u32 store_capacity = 16;
// Words the machine passes to its own display each tick (Overlay::display).
/// 32-bit slots made available to the control display.
const u32 display_words = 16;
// Notes a machine may start in one tick, and notes every machine together
// may hold sounding; the longest a note sounds.
/// Maximum edits or events accepted in one control tick.
const u32 note_capacity = 32;
/// Maximum simultaneous held inputs.
const u32 held_capacity = 32;
/// Maximum forwarded note length in microseconds.
const u32 longest_note_us = 8000000;
// Turns of the machine's own encoders one tick can deliver.
/// Maximum edits or events accepted in one control tick.
const u32 turn_capacity = 16;
// Live input is bounded per GUI tick; overflow means later events were dropped.
/// Maximum edits or events accepted in one control tick.
const u32 input_note_capacity = 32;
/// Note edge observed in the current GUI tick.
struct InputNote {
    u8 pitch,     ///< Note or playback pitch supplied by the current event.
        velocity; ///< Note intensity, zero on release.
    /// True on a down transition, false on release.
    bool pressed;
    /// Reserved for the binary layout. Leave unchanged.
    u8 reserved;
};
// A machine that declares resources.trackControl.savedBytes (1..saved_capacity)
// keeps data with each project, on the GUI side, through two more functions:
//   u32 control_save(const ControlState&, u8* data, u32 capacity);
// writes at most `capacity` (its savedBytes) bytes when stock saves a project,
// the workspace included, and returns how many; and
//   void control_load(ControlState&, const u8* data, u32 bytes);
// gets them back after stock loads a project saved with them, or `bytes` 0
// after it loads a project without them.
/// Maximum saved words queued per tick.
const u32 saved_capacity = hardware::kTrackSavedBytes;

// One parameter of an instrument track: an overlay entry or a stored write.
/// One track word targeted by the control overlay.
struct Entry {
    u8 track,  ///< Track identity for this callback, independent of the selected page.
        index; ///< Zero-based position within the current record.
    /// Reserved for the binary layout. Leave unchanged.
    u16 reserved;
    /// Parameter word requested by the controller.
    i32 value;
};
// A note to play on instrument track `track` (0..7): MIDI pitch 0..127,
// velocity 1..127, sounding for length_us.
/// Request a sustained gate until the scheduled release.
constexpr u8 note_held = 1;
/// Scheduled instrument note with a duration in microseconds.
struct Note {
    u8 track,     ///< Track identity for this callback, independent of the selected page.
        pitch,    ///< Note or playback pitch supplied by the current event.
        velocity, ///< Note intensity, zero on release.
        reserved; ///< Zero for ordinary playback or note_held for a sustained gate.
    /// Duration in microseconds.
    u32 length_us;
};
// A turn of one of the machine's own encoders: the parameter slot its page
// position shows (0..7) and the detents it covers, signed: +1 or -1 for a slow
// detent, up to 8 either way when turned fast.
/// Signed movement of one captured encoder since the last tick.
struct Turn {
    u8 slot,      ///< Destination parameter position.
        reserved; ///< Reserved for the binary layout. Leave unchanged.
    /// Signed encoder movement.
    i16 direction;
};

/// Read-only track snapshot collected before overlays are applied.
struct Input {
    /// Track identity for this callback, independent of the selected page.
    u32 track; // the aux track this machine holds (zero-based)
    // Each track's live values as stock sets them (sequenced, locked or
    // edited), without any machine's overlay.
    /// Current values in declaration order.
    i32 values[all_tracks][track_parameters];
    // Microseconds since the previous tick (0 on the first after a reset, at
    // most one second), for anything that runs in real time.
    /// Microseconds since the preceding GUI tick.
    u32 elapsed_us;
    // The project's tempo and the song position (96 ticks per quarter note,
    // advancing only while playing), for anything that follows the music.
    /// Borrow the latest sequencer clock and tempo.
    Transport transport;
    // Last directly handled page key since the last tick: 1..4 for M1..M4,
    // or 0. M1 selects the machine page; M2/M3 leave the current page alone.
    // With sharedLfo enabled, M4 belongs to the shared LFO and is not delivered.
    /// Module key delivered this tick, or zero.
    u32 page_key;
    // 1 while the machine's track is muted in the current scene (aux + track
    // key, or the mixer). As stock's brain does nothing while muted, none of
    // its overlays apply then; it still runs, so its page
    // can say so.
    /// Stock mute state for this track.
    u32 muted;
    // 1 while Shift is held.
    /// Modifier state captured for this update.
    u32 shift;
    // While this copy takes its own turns (Overlay::own_turns): turns of
    // its track's encoders since the last tick, oldest first. Only the last
    // track turned keeps its turns between ticks.
    /// Valid encoder events in the active prefix.
    u32 turn_count;
    /// Encoder movements collected since the previous tick.
    Turn turns[turn_capacity];
    // Live note input for this selected aux track, in arrival order, when the
    // machine declares trackControl.inputNotes. Note IDs are integer stock
    // input values; pitch wheel values are not included. Velocity is 0 on release.
    /// Valid notes in the active prefix.
    u32 note_count;
    /// True when a bounded input queue dropped a note.
    u32 note_overflow;
    /// Note events in arrival order.
    InputNote notes[input_note_capacity];
    /// during control(), read one saved word of the current instrument pattern. On
    ///     failure, leave value untouched.
    bool (*read_stored)(u32 track, u32 index, i32& value);
};

// What the machine returns each tick. An overlay entry for the machine's own
// track, or outside tracks x track_parameters, is ignored; a later entry for
// the same parameter replaces an earlier one, and of two machines overlaying
// one parameter, the one on the later track wins; negative values are treated
// as 0.
/// Bounded set of edits, routing changes and notes for the current tick.
struct Overlay {
    /// Valid elements in the active prefix.
    u32 count; // 0 on entry; at most overlay_capacity
    /// Active track edits in submission order.
    Entry entries[overlay_capacity];
    // 0 on entry: words for the machine's own display, which reads them with
    // from_control. The control and display are separate code, so this is
    // how the display shows what the control worked out.
    /// Scratch words passed to the machine display.
    i32 display[display_words];
    // 0 on entry; at most store_capacity. Stored writes (store), applied in
    // order after control() returns.
    /// Number of requested writes to the pattern.
    u32 stored_count;
    /// Pending parameter writes for the active pattern.
    Entry stored[store_capacity];
    // 0 on entry: notes to start now, through stock's live note-on, as a
    // track's keyboard would play them but never recorded. Each ends after
    // its length (at most longest_note_us), when the sequencer stops, or when
    // the copy leaves its track; one on a track and pitch this copy already
    // holds ends that one first. A note outside the ranges, of length 0, or
    // beyond held_capacity sounding notes from every machine (or while stock's
    // table of sounding notes is that full), is dropped.
    /// Valid notes in the active prefix.
    u32 note_count;
    /// Note events in arrival order.
    Note notes[note_capacity];
    // 0 on entry. 1 asks for the next tick's turns of the machine's own
    // encoders: while it is in effect they edit nothing and arrive in
    // Input::turns instead.
    /// Capture physical movement for the machine.
    u32 own_turns;
    // Route live input to instrument track 1..8, or 0 to disable.
    // Releases follow their corresponding press; routing stops when deselected.
    /// Destination instrument for forwarded notes.
    u32 input_route;
};

// GUI side, for a display: how many tracks hold the same machine as `track`,
// `track` included. A unique machine runs only while exactly one does.
// Browser previews answer 1.
/// @brief Count tracks holding this controller in the current layout.
/// @param track Track receiving this operation.
/// @return Number of tracks with a copy of this controller.
inline u32 copies(u32 track)
{
    return sdk_control_copies(track);
}
// GUI side, for a display: word `index` of what the control on the selected
// track last returned in Overlay::display, or 0 when it did not run then.
// Browser previews answer 0.
/// @param index Zero-based position within the declared capacity.
/// @return One of the controller words published to the GUI.
inline i32 from_control(u32 index)
{
    return sdk_control_display(index);
}

/// @brief Queue an instrument word overlay for the current tick.
/// @param overlay Pending controller edits.
/// @param track Track receiving this operation.
/// @param index Zero-based position within the declared capacity.
/// @param value Source word before conversion.
inline void add(Overlay& overlay, u32 track, u32 index, i32 value)
{
    if (overlay.count >= overlay_capacity || track >= tracks || index >= track_parameters) {
        return;
    }
    Entry& entry = overlay.entries[overlay.count++];
    entry.track = static_cast<u8>(track);
    entry.index = static_cast<u8>(index);
    entry.reserved = 0;
    entry.value = value;
}

// Sets parameter `index` of instrument track `track` (0..7) to `value` as stock
// keeps it: the stored value of the track's current pattern, which the project
// saves and the page shows, as an encoder edit sets it. Applied after control()
// returns, in order; `values` holds it from the next tick. False, and nothing
// is written, when this tick already holds store_capacity stored writes or the
// parameter is outside tracks x track_parameters. The SDK ignores a write to
// the machine's own track, and every write while the machine's track is muted;
// a negative value counts as 0. Under an overlay, the write is what the overlay's
// release restores. A step's lock on the parameter plays on; stock's next step
// plays the stored value.
/// @brief Request a persistent edit to one track word.
/// @param overlay Pending controller edits.
/// @param track Track receiving this operation.
/// @param index Zero-based position within the declared capacity.
/// @param value Source word before conversion.
/// @return True if the write fit the queue and the target was accepted.
inline bool store(Overlay& overlay, u32 track, u32 index, i32 value)
{
    if (overlay.stored_count >= store_capacity || track >= tracks || index >= track_parameters) {
        return false;
    }
    Entry& entry = overlay.stored[overlay.stored_count++];
    entry.track = static_cast<u8>(track);
    entry.index = static_cast<u8>(index);
    entry.reserved = 0;
    entry.value = value;
    return true;
}

/// @brief Schedule a bounded note on the target instrument.
/// @param overlay Pending controller edits.
/// @param track Track receiving this operation.
/// @param pitch Note number to trigger.
/// @param velocity Note intensity.
/// @param length_us Note duration in microseconds.
inline void play(Overlay& overlay, u32 track, u32 pitch, u32 velocity, u32 length_us)
{
    if (overlay.note_count >= note_capacity) {
        return;
    }
    Note& note = overlay.notes[overlay.note_count++];
    note.track = static_cast<u8>(track < 256 ? track : 255);
    note.pitch = static_cast<u8>(pitch < 256 ? pitch : 255);
    note.velocity = static_cast<u8>(velocity < 256 ? velocity : 255);
    note.reserved = 0;
    note.length_us = length_us;
}
/// @brief Request a sustained gate with the same release limits as play().
/// @param overlay Pending controller requests.
/// @param track Zero-based instrument track.
/// @param pitch MIDI note, 0 to 127.
/// @param velocity Attack velocity, 1 to 127.
/// @param length_us Requested duration in microseconds, capped at longest_note_us.
inline void play_held(Overlay& overlay, u32 track, u32 pitch, u32 velocity, u32 length_us)
{
    const u32 index = overlay.note_count;
    play(overlay, track, pitch, velocity, length_us);
    if (index < overlay.note_count) {
        overlay.notes[index].reserved = note_held;
    }
}
} // namespace control
} // namespace opxy

#if defined(OPXY_SDK_V2)
#include <opxy/track_control/Views.hpp>
#endif
