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
/// Keyboard keys a machine's page takes (Overlay::own_keys), a tick's worth.
const u32 key_capacity = 16;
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

/// A key on the machine's page: a keyboard key (Overlay::own_keys) with `pitch` as stock would play it and
/// `position` the key counted from the keyboard's lowest (0..23 at the keyboard's default octave: the pitch's
/// distance from F 53, wrapped to two octaves); or a track key (Overlay::own_track_keys), position
/// track_key_position + 0..7 and pitch 0; or Record (Overlay::own_record_key), position record_key_position and
/// pitch 0; or Play (Overlay::own_play_key), position play_key_position and pitch 0; or Stop (Overlay::own_stop_key),
/// position stop_key_position and pitch 0; or minus and plus (Overlay::own_octave_keys), positions minus_key_position
/// and plus_key_position, pitch 0. `pressed` 1 or 0 (released), `shift` 1 while Shift was held.
struct Key {
    u8 pitch,     ///< A keyboard key's pitch, else 0.
        position, ///< Which key it is.
        pressed,  ///< 1 pressed, 0 released.
        shift;    ///< 1 while Shift was held.
};
const u32 track_key_position = 24;  ///< Key::position of track key 1; the other seven follow.
const u32 record_key_position = 32; ///< Key::position of Record.
const u32 play_key_position = 33;   ///< Key::position of Play.
const u32 stop_key_position = 34;   ///< Key::position of Stop.
const u32 minus_key_position = 35;  ///< Key::position of minus.
const u32 plus_key_position = 36;   ///< Key::position of plus.
/// The encoders' presses (Overlay::own_encoder_keys), E1..E4.
const u32 encoder_key_position = 37;
const u32 step_key_position = 41; ///< 16 steps on the page that owns them. Position 57 cancels a lost release.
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
#ifndef OPXY_NO_PAGE_KEYS  // the rest needs trackControl.pageKeys
    /// While this copy takes the keyboard (Overlay::own_keys) or lets it play another track
    /// (Overlay::play_keys_on): presses and releases since the last
    /// tick, oldest first. Needs the extensions service in the build (the live-note hooks); without it, none.
    u32 key_count;
    Key keys[key_capacity]; ///< Those keys.
    /// The instrument track (0..7) selected last before this one, for Overlay::play_keys_on:
    /// only a track no track control machine runs on counts (a machine's own track never: its page
    /// redirects or takes the keyboard), followed on every tick a track is selected, not only at a key press; tracks
    /// (8) while none has been selected yet this boot.
    u32 last_instrument;
    /// 1 once the queued-key hook has run this boot (a build with an extension or Shift buttons links
    /// it; any key that isn't a keyboard key passes it), so Overlay::own_record_key takes Record; 0 leaves Record
    /// with stock.
    u32 record_key_owned;
    /// 1 while the machine's page is shown (its track selected, the instrument/aux screen with nothing
    /// over it, no project loading): exactly while its own keys, own Record and play_keys_on are in effect. A page
    /// can let go of what only its page should start (an armed recording, say) when this goes to 0.
    u32 page_shown;
    /// 1 on the tick after the SDK gave up a Play this copy asked for (Overlay::play): the sequencer
    /// wasn't seen playing after play_tries presses play_retry_ms apart; else 0.
    u32 play_refused;
    /// M1 to M4 still held by this page. Bit 0 is M1. A short tap can end before this tick.
    u32 page_held;
#endif
};
/// Overlay::play: presses handed to stock before Input::play_refused.
const u32 play_tries = 3;
/// Overlay::play: the wait for the sequencer after each press.
const u32 play_retry_ms = 250;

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
#ifndef OPXY_NO_PAGE_KEYS  // the rest needs trackControl.pageKeys
    /// 0 on entry. 1 asks for the keyboard while the machine's page is shown (the instrument/aux
    /// screen with its track selected): its keys then play nothing (no note, nothing recorded) and arrive in
    /// Input::keys instead. A key pressed before keeps its release with stock.
    u32 own_keys;
    /// 0 on entry. 1 + an instrument track (0..7): while the machine's page is shown, the keyboard plays
    /// that track's instrument instead of the machine's track, through that track's player when it is on, and
    /// never recorded into any pattern. Ignored while own_keys takes the keyboard. Its presses and releases also arrive in Input::keys
    /// (as own_keys's do), so the page can act on a key it lets play. On an aux track the player key then opens that
    /// track's player and selects it.
    u32 play_keys_on;
    /// 0 on entry. 1 asks for the track keys while the machine's page is shown: track keys 1-8 then
    /// select nothing and arrive in Input::keys (track_key_position + 0..7), Shift held or not. A second press of
    /// the same track key within a third of a second goes to stock instead, so a double press leaves the page;
    /// never one with Shift held (both presses arrive), nor one of a key keep_double_press names.
    /// On an aux track's page the aux key then goes back to the last aux track whose page leaves them to stock.
    u32 own_track_keys;
    /// 0 on entry. With own_track_keys: bit i (0..7) keeps a double press of track key i + 1 with the page
    /// (both presses arrive in Input::keys), for a key whose function a quick second press repeats.
    u32 keep_double_press;
    /// 0 on entry. 1 asks for Record while the machine's page is shown: its presses and releases then
    /// arrive in Input::keys (record_key_position, Shift held or not) and stock never sees them, so Record does
    /// nothing of stock's there (no sequencer record: Record + Play records nothing into a pattern, the step
    /// lights stay as they are). A Record pressed before the page showed keeps its release with stock. In effect
    /// while Input::record_key_owned is 1.
    u32 own_record_key;
    /// 0 on entry. 1 asks for Play while the machine's page is shown, as own_record_key does for Record:
    /// its presses and releases arrive in Input::keys (play_key_position) and stock never sees them, so the
    /// sequencer doesn't start. Ask only while the page has a use for Play (it is read each tick); in effect while
    /// Input::record_key_owned is 1. 2 only watches Play: its presses and releases (Shift held or not) arrive in
    /// Input::keys as with 1, and stock still gets them, so the sequencer starts as ever: the page sees how long Play
    /// is held, and a Play with Shift held, which stock ignores (the page can start the sequencer then: play).
    u32 own_play_key;
    /// 0 on entry. 1 starts stock's transport as Play does, after control() returns: the SDK hands stock's
    /// key handler a Play press now and its release on the next tick, as an unshifted Play even while Shift is held
    /// (stock ignores a shifted Play). Until the sequencer is seen playing it presses again play_retry_ms after each
    /// press, while it isn't playing, up to play_tries presses; then Input::play_refused tells the page. A Play or
    /// Stop pressed meanwhile ends the retries. For a page that took Play (own_play_key) and starts the sequencer
    /// later itself.
    u32 play;
    /// 0 on entry. 1 asks for Stop while the machine's page is shown and the sequencer is stopped: its
    /// presses and releases then arrive in Input::keys (stop_key_position) and stock never sees them. While the
    /// sequencer plays (at the press), Stop stays stock's and stops it. In effect while Input::record_key_owned is 1.
    u32 own_stop_key;
    /// 0 on entry . 1 asks for minus and plus (the octave keys) while the machine's page is shown:
    /// their presses and releases (Shift held or not) then arrive in Input::keys (minus_key_position,
    /// plus_key_position) and stock never sees them, so the keyboard's octave doesn't change on that page. A key
    /// pressed before the page showed keeps its release with stock. In effect while Input::record_key_owned is 1.
    /// Set 3 instead of 1 for one update to show the stock octave indicator for play_octaves.
    /// This requires a redirected keyboard. The instrument's stored octave stays unchanged.
    u32 own_octave_keys;
    /// 0 on entry . 1 asks for the page keys M1..M4 while the machine's page is shown on an
    /// instrument track (trackControl.instrument): their presses then arrive as Input::page_key (1..4) and stock never
    /// sees them, so the page stays the machine's (M2/M3 don't open the envelope or filter, M4 not the LFO). Shift +
    /// M1 stays stock's (the engine list), Shift + M2..M4 arrive with Input::shift. While the page key word shows
    /// another page of the track (the page stock had for the track selected before), the SDK puts the engine page
    /// back. In effect while Input::record_key_owned is 1.
    /// A Tape page may also claim Shift + M1 (bit 1) and request the native
    /// filter for this track on this tick (bit 2). Bit 0 must be set for both.
    u32 own_page_keys;
    /// 1 takes the encoders' presses, E1..E4 (queued keys 10..13): each press and release arrives
    /// in Input::keys (encoder_key_position + 0..3, Shift held or not) and stock never sees them, so no click, no
    /// alternate's switch and no Shift action happen. A turn is still a turn. In effect while the page shows.
    u32 own_encoder_keys;
    ///, 0 on entry: with own_track_keys, the double press's window in ms (a second plain press
    /// of a key within it goes to stock); 0 keeps a third of a second (330).
    u32 double_press_ms;
    ///, 0 on entry: 1 + a track key (0..7): leave the page as stock's press of that key does
    /// (it selects that track): the SDK hands stock's key handler its press now and its release on the next tick.
    /// Only while the page shows. For a held track key that leaves.
    u32 leave_by_key;
    /// On an instrument page, plain 1-8 returns to the preceding instrument track.
    /// Without history use the keyboard destination. Shift + 1-8 stays with stock.
    u32 return_on_instrument;
    /// While visible, take the sixteen step buttons and their lights together.
    /// A press stays with its original owner through release. Step 1 is bit zero.
    u32 own_steps;
    u32 step_lights; ///< The steps lit.
    u32 step_focus; ///< The steps lit brighter.
    u32 step_red; ///< Select red instead of white on these steps. Brightness follows lights and focus.
    /// Take a stopped Play arriving in the same key batch as Record before
    /// the next tick can update own_play_key. Ordinary Play remains watched.
    u32 take_record_play;
    /// Live-key preview only. Whole octaves (-4..4) for new presses
    /// routed with play_keys_on. Each release follows its original pitch.
    i32 play_octaves;
    /// An aux keyboard can use the destination instrument's stock octave
    /// instead of play_octaves. A signed step is consumed on this tick only.
    u32 follow_instrument_octave;
    i32 instrument_octave_step; ///< That step: -1, 0 or 1.
#endif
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
// GUI side, for a control: the open project's name, as the project screen shows it. It follows a
// rename. Copies at most `capacity` - 1 characters and a zero, and returns how many; 0 and an
// empty name while a project loads, so keep the last name until there is one again. Each call asks
// stock: a few times a second is enough. Needs a base with interface 1.4.
/// @param out Receives the name and a zero.
/// @param capacity Bytes in out.
/// @return Characters copied.
inline u32 project_name(char* out, u32 capacity)
{
    return sdk_control_project_name(out, capacity);
}
// Inside control_load only: whether the project is a copy of one that is still there, made by duplicating it, by
// copying its files or by saving it under another name. 0 when it is not. Else a number that is this copy's: the same
// each time the copy is opened until it is saved, another one for any other copy. A machine that keeps something
// outside the project, a file say, that the two mustn't share makes its own from it, and saves which that is. A machine
// that is off when the copy is first opened hears it when it is on. Needs a base with interface 1.8.
/// @return 0, or this copy's number.
inline u32 project_copied()
{
    return sdk_control_project_copied();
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
