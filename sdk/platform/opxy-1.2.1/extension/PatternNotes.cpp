// The pattern_notes capability (docs/extensions.md#patterns-from-pad-notes):
// a Launchpad note launches the pattern its grid cell names through the
// pattern_cc queue, or plays the mapped note in Keys mode. Pattern view:
// arrows select page (1..8, 9..16) and track bank (1..8, 9..16); the top four
// track-column buttons are dark (pattern length lives on the Keys top-corner
// bar page), the next two hold FX I/II send faders, the seventh holds the amber
// mixer for volume faders and bottom-row mutes, and the red bottom Shift pad
// remains the generic modifier. A tap on the mixer changes no mute. Scene/Song mode
// shows song slots and scenes; a scene tap plays/loops it, a song slot tap cues
// and plays from there, and the top right-column buttons are held Play,
// Insert, Replace and Label modifiers. Shift + long press on a used scene or
// song slot flashes it red; a second press deletes it (removing a scene's
// song entries). Keys mode maps an isomorphic note grid,
// with drum box, punch-in FX and column 8 controls on drum tracks. User mode sets
// root, scale, Brain, custom scale and seven custom scale save slots, launch
// quantization, new pattern length, scene launch quantization and scene order. On an instrument
// track Keys mode always starts on the keys page (hybrid 6x6 grid); pressing Keys again switches to
// expanded view. Note hooks run on the MIDI task; launches queue for the pattern_cc controller
// update and settings pad presses queue for settings_poll(). Stock COM/System menus are not
// touched. A mute affects the whole track, survives pattern changes and dims every lit grid pad
// while keeping any pulse.
#include "PatternNotes.hpp"

#include "NoteContainer.hpp"
#include "PatternCc.hpp"
#include "Stock.hpp"
#include "StockSample.hpp"

// The hooks and helpers the assembly stubs and the Launchpad extension call
// (pattern_notes_hooks.s, pattern_notes.cpp).
extern "C" {
opxy::u32 sdkPatternNotesNoteOn(opxy::u8* record) __asm__("sdk_pattern_notes_note_on");
opxy::u32 sdkPatternNotesNoteOff(opxy::u8* record) __asm__("sdk_pattern_notes_note_off");
void sdkPatternNotesControlChangeHook(opxy::u8* record) __asm__(
    "sdk_pattern_notes_control_change_hook");
void sdkPatternNotesUsbMidi(opxy::u8* request) __asm__("sdk_pattern_notes_usb_midi");
opxy::u32 sdkPatternNotesPage() __asm__("sdk_pattern_notes_page");
opxy::u32 sdkPatternNotesScenePage() __asm__("sdk_pattern_notes_scene_page");
opxy::u32 sdkPatternNotesSceneModifiers() __asm__("sdk_pattern_notes_scene_modifiers");
void sdkPatternNotesSetPage(opxy::u32 value) __asm__("sdk_pattern_notes_set_page");
opxy::u32 sdkPatternNotesTrackBank() __asm__("sdk_pattern_notes_track_bank");
void sdkPatternNotesSetTrackBank(opxy::u32 value) __asm__("sdk_pattern_notes_set_track_bank");
opxy::u32 sdkPatternNotesMode() __asm__("sdk_pattern_notes_mode");
void sdkPatternNotesSetMode(opxy::u32 value) __asm__("sdk_pattern_notes_set_mode");
void sdkPatternNotesSetLaunchpadPro(opxy::u32 enabled) __asm__(
    "sdk_pattern_notes_set_launchpad_pro");
opxy::u32 sdkPatternNotesKeysCorner() __asm__("sdk_pattern_notes_keys_corner");
opxy::u32 sdkPatternNotesSeqPage() __asm__("sdk_pattern_notes_seq_page");
opxy::u32 sdkPatternNotesSeqPageView() __asm__("sdk_pattern_notes_seq_page_view");
opxy::u32 sdkPatternNotesRightMode() __asm__("sdk_pattern_notes_right_mode");
opxy::u32 sdkPatternNotesRightTrackPage() __asm__("sdk_pattern_notes_right_track_page");
opxy::u32 sdkPatternNotesKeysMute() __asm__("sdk_pattern_notes_keys_mute");
opxy::u32 sdkPatternNotesKeysMuteAvailable() __asm__("sdk_pattern_notes_keys_mute_available");
opxy::u32 sdkPatternNotesPatternBarView() __asm__("sdk_pattern_notes_pattern_bar_view");
opxy::u32 sdkPatternNotesPatternMuteView() __asm__("sdk_pattern_notes_pattern_mute_view");
opxy::u32 sdkPatternNotesKeysPatternLaunch() __asm__("sdk_pattern_notes_keys_pattern_launch");
opxy::u32
sdkPatternNotesKeysPatternLaunchPage() __asm__("sdk_pattern_notes_keys_pattern_launch_page");
opxy::u32 sdkPatternNotesPatternRemainingTicks(opxy::u32 track) __asm__(
    "sdk_pattern_notes_pattern_remaining_ticks");
opxy::u32 sdkPatternNotesPatternRemainingUs(opxy::u32 track) __asm__(
    "sdk_pattern_notes_pattern_remaining_us");
opxy::u32 sdkPatternNotesKeysColumn8() __asm__("sdk_pattern_notes_keys_column8");
opxy::u32 sdkPatternNotesKeysColumn8Fader() __asm__("sdk_pattern_notes_keys_column8_fader");
opxy::u32 sdkPatternNotesPatternCreateShift() __asm__("sdk_pattern_notes_pattern_create_shift");
opxy::u32 sdkPatternNotesSelectedTrack() __asm__("sdk_pattern_notes_selected_track");
opxy::u32 sdkPatternNotesKeysTrack() __asm__("sdk_pattern_notes_keys_track");
opxy::u32 sdkPatternNotesKeysRecording() __asm__("sdk_pattern_notes_keys_recording");
opxy::u32 sdkPatternNotesActivePattern() __asm__("sdk_pattern_notes_active_pattern");
opxy::u32 sdkPatternNotesHeldPattern() __asm__("sdk_pattern_notes_held_pattern");
opxy::u32 sdkPatternNotesSendMode() __asm__("sdk_pattern_notes_send_mode");
opxy::u32 sdkPatternNotesSendFader(opxy::u32 track) __asm__("sdk_pattern_notes_send_fader");
opxy::u32 sdkPatternNotesPatternBars(opxy::u32 track,
                                     opxy::u32 pattern) __asm__("sdk_pattern_notes_pattern_bars");
opxy::u32
sdkPatternNotesPatternPlayingBar(opxy::u32 track) __asm__("sdk_pattern_notes_pattern_playing_bar");
opxy::u32
sdkPatternNotesCurrentPattern(opxy::u32 track) __asm__("sdk_pattern_notes_current_pattern");
opxy::u32 sdkPatternNotesTrackMuted(opxy::u32 track) __asm__("sdk_pattern_notes_track_muted");
opxy::u32 sdkPatternNotesPatternCount(opxy::u32 track) __asm__("sdk_pattern_notes_pattern_count");
opxy::u32
sdkPatternNotesPatternHasNotes(opxy::u32 track,
                               opxy::u32 pattern) __asm__("sdk_pattern_notes_pattern_has_notes");
opxy::u32 sdkPatternNotesPatternQueued(opxy::u32 track) __asm__("sdk_pattern_notes_pattern_queued");
opxy::u32 sdkPatternNotesKeyState(opxy::u32 column,
                                  opxy::u32 rowUp) __asm__("sdk_pattern_notes_key_state");
void sdkPatternNotesKeyStates(opxy::u32* states) __asm__("sdk_pattern_notes_key_states");
void sdkPatternNotesSettingsPoll(opxy::u32 nowUs) __asm__("sdk_pattern_notes_settings_poll");
opxy::u32 sdkPatternNotesEnabled() __asm__("sdk_pattern_notes_enabled");
opxy::u32 sdkPatternNotesPatternDeleteView() __asm__("sdk_pattern_notes_pattern_delete_view");
opxy::u32 sdkPatternNotesPatternDeleteHold() __asm__("sdk_pattern_notes_pattern_delete_hold");
opxy::u32 sdkPatternNotesPatternLengthHold() __asm__("sdk_pattern_notes_pattern_length_hold");
void sdkPatternNotesReset() __asm__("sdk_pattern_notes_reset");
opxy::u32 sdkPatternNotesBrainStart(opxy::u32 track, opxy::u32 note,
                                    const void* flags) __asm__("sdk_pattern_notes_brain_start");
opxy::u32 sdkPatternNotesBrainRemap(opxy::u32 track, opxy::u32 note,
                                    const void* flags) __asm__("sdk_pattern_notes_brain_remap");
opxy::u32 sdkPatternNotesProjectSize() __asm__("sdk_pattern_notes_project_size");
opxy::u32 sdkPatternNotesProjectByte(opxy::u32 index) __asm__("sdk_pattern_notes_project_byte");
void sdkPatternNotesProjectBegin() __asm__("sdk_pattern_notes_project_begin");
void sdkPatternNotesProjectByteIn(opxy::u32 byte) __asm__("sdk_pattern_notes_project_byte_in");
void sdkPatternNotesProjectApply() __asm__("sdk_pattern_notes_project_apply");
}

namespace opxy {
namespace platform {
namespace pattern_notes {
void projectBlobApply();
void releaseHeldNotes();
void setSelectedTrack(u32 value);
void syncKeysTrack();
void setMode(u32 value);
void setLaunchpadPro(u32 enabled);
bool heldOnTrack(u32 track, u32 note);
namespace {
i32 trackParameter(u32 track, u32 index);
void setStoredParameter(u32 track, u32 index, i32 value);
void setActivePattern(u32 track, u32 pattern);
bool arpOn(u32 track);
u32 keysCornerPageCurrent();
bool keysColumn8Active();
bool buttonHeldUs(u32 nowUs, u32 startUs);
u32 heldMapped(u8 code);
void arpLatchClear(u32 track, bool sendOffs, bool unheldOnly);
void arpLatchClearTrack(u32 track, bool sendOffs);
void clearSceneEdit();
void cancelSceneLabel();
void clearSceneColours();
bool sceneUsed(u32 project, u32 scene);
/// @brief K Player Note Off.
OPXY_STOCK_AT(kPlayerNoteOff, 8d57ed70);
/// Written by the MIDI task on a button press and by the extension at connect;
/// one byte each, so a read never sees a half-written value.
volatile u8 project_blob_pending;
/// @brief Current page.
volatile u8 current_page;
/// @brief Current bank.
volatile u8 current_bank;
/// @brief Current mode.
volatile u8 current_mode;
/// 1 when the attached pad is a Launchpad Pro MK3. The Pro uses the same page,
/// mode and grid logic through button translation and sends live pad velocity.
/// 0 keeps the Mini MK3 fixed-velocity behaviour.
volatile u8 launchpad_pro;
/// Pro transport buttons: physical Play (CC 20) and Record (CC 10) queue stock
/// key events (key 51 Play, key 50 Record) and settings_poll sends them to
/// stock's queued key dispatch. Each ring entry is key | (pressed << 8).
OPXY_STOCK_AT(kStockKeyDispatch, 8c0b5d58);
/// @brief K Key Input Enabled.
const u32 kKeyInputEnabled = 0x08023c48;
/// @brief K Stock Key Play.
const u32 kStockKeyPlay = 51;
/// @brief K Stock Key Record.
const u32 kStockKeyRecord = 50;
/// @brief Pro key head.
volatile u8 pro_key_head;
/// @brief Pro key tail.
volatile u8 pro_key_tail;
/// @brief Pro key queue.
volatile u16 pro_key_queue[8];
/// @brief Current track.
volatile u8 current_track;
/// Keys mode on an instrument track: 1 shows the keys page layout (6x6 grid,
/// pitch bend pads, Clear/Double pads, and arpeggiator, filter, synth and bar
/// length top-corner pages); 0 is the expanded view (8x8 grid only). Keys mode
/// always enters with 1; a second Keys press toggles it. Cleared when Keys mode
/// is left or reset.
volatile u8 keys_page_layout;
/// Keys column 8 view in drum/keys page Keys mode (kKeysColumn8*). Reset when
/// the layout or selected track changes and when Keys mode is left.
volatile u8 keys_column8_page;
/// Keys top-corner page in drum/keys page Keys mode (kKeysCornerBars is the
/// default, then kKeysCornerArp or kKeysCornerSnapshot). Left and Right arrows
/// cycle it; it resets to the pattern bar-length page on mode or layout
/// changes.
volatile u8 keys_corner_page;
/// Right-column alternative mode: kRightModePrimary, kRightModeRows (Session
/// row launcher: right-column pads launch grid rows on the current bank/page)
/// or kRightModeTracks (Keys track selector: right-column pads select a Keys
/// track, right_track_page 0 shows tracks 1..8 and 1 shows 9..16). Shift + Left
/// opens it, Right arrow closes it.
volatile u8 rightMode;
/// @brief Right Track Page.
volatile u8 rightTrackPage;
/// 64-step sequencer page (right-column pad CC 69 in Pattern view and Keys
/// mode): tap latches, hold is temporary. seq_page_view 0 shows bars 1..4 and
/// 1 shows bars 5..8.
volatile u8 seq_page_latched;
/// @brief Seq page down.
volatile u8 seq_page_down;
/// @brief Seq Page View.
volatile u8 seqPageView;
/// @brief Seq page press us.
volatile u32 seq_page_press_us;
/// Keys track selected through the Keys track selector: while keys_track_manual
/// is set, Keys mode keeps current_track even when it differs from the XY
/// selected track. It snaps back to the XY active track when the XY selects
/// another track (keys_track_manual_stock is the XY track seen at selection).
volatile u8 keys_track_manual;
/// @brief Keys track manual stock.
volatile u8 keys_track_manual_stock;
/// Right-column View pad (CC 79): in Pattern view it opens the bottom-row bar
/// length view, in Keys mode it opens the column 8 pattern launch overlay.
/// A tap toggles the latch; holding shows the view only while held.
volatile u8 pattern_bar_latched;
/// @brief Pattern bar down.
volatile u8 pattern_bar_down;
/// @brief Pattern bar press us.
volatile u32 pattern_bar_press_us;
/// @brief Keys launch latched.
volatile u8 keys_launch_latched;
/// @brief Keys launch down.
volatile u8 keys_launch_down;
/// @brief Keys launch press us.
volatile u32 keys_launch_press_us;
/// Right-column Mute pad (CC 59): while held or latched in Pattern view the
/// bottom grid row toggles each track's mute. In Keys mode on the drum page it
/// is a held or tap-latched modifier that mutes drum pads, replacing the old
/// Shift + drum pad gesture; on the instrument grid it does nothing.
volatile u8 pattern_mute_latched;
/// @brief Pattern mute down.
volatile u8 pattern_mute_down;
/// @brief Pattern mute press us.
volatile u32 pattern_mute_press_us;
/// @brief Keys mute latched.
volatile u8 keys_mute_latched;
/// @brief Keys mute down.
volatile u8 keys_mute_down;
/// @brief Keys mute press us.
volatile u32 keys_mute_press_us;
/// Pending Keys subpage name popup, emitted by settings_poll().
volatile u8 keys_corner_popup_pending;
/// @brief Keys corner popup page.
volatile u8 keys_corner_popup_page;
/// 64-step page held step: the held pad (0xff when none), its track, bar, step
/// and active pattern value, mode 1 while a short tap still toggles the last
/// note on release or 2 when the press toggled live notes, whether the normal
/// long press threshold passed, whether the double hold threshold passed (the
/// note-length span and later-step sustain are active) and whether the step was
/// edited while held. The stock bridge writes the held step to stock's own
/// held-step word so the XY highlights the notes in it; seq_seen_mask records
/// live pitches already handled and seq_pending_mask the presses waiting a poll
/// to see whether stock toggled the note itself. seq_last_note stores pitch + 1
/// per track (0 = none).
volatile u8 seq_hold_pad = 0xff;
/// @brief Seq hold step.
volatile u8 seq_hold_step;
/// @brief Seq hold bar.
volatile u8 seq_hold_bar;
/// @brief Seq hold mode.
volatile u8 seq_hold_mode;
/// @brief Seq hold long.
volatile u8 seq_hold_long;
/// @brief Seq hold length.
volatile u8 seq_hold_length;
/// @brief Seq hold modified.
volatile u8 seq_hold_modified;
/// @brief Seq hold track.
volatile u8 seq_hold_track;
/// @brief Seq hold active.
volatile u32 seq_hold_active;
/// @brief Seq hold press us.
volatile u32 seq_hold_press_us;
/// @brief Seq hold project.
volatile u32 seq_hold_project;
/// @brief Seq hold generation.
volatile u32 seq_hold_generation;
/// @brief Seq last note.
volatile u8 seq_last_note[kKeysTracks];
/// @brief Seq seen mask.
volatile u8 seq_seen_mask[4];
/// @brief Seq pending mask.
volatile u8 seq_pending_mask[4];
/// @brief Seq pending had.
volatile u8 seq_pending_had[4];
/// @brief Seq pending us.
volatile u32 seq_pending_us;
/// @brief Seq stock held.
volatile u8 seq_stock_held;
/// @brief Seq stock step.
volatile u8 seq_stock_step;
/// @brief Seq stock page.
volatile u8 seq_stock_page;
/// @brief Seq stock old page.
volatile u8 seq_stock_old_page;
/// Step-off memory: tapping a step with notes turns the whole step off and
/// remembers all its notes; tapping that empty step again restores them.
/// Keyed by project, generation, active pattern value, bar and step. Sixteen
/// off steps cover a full bar, and each entry holds every note slot of a
/// pattern so no note on the step is lost.
const u32 kSeqOffEntries = 16;
/// @brief K Seq Off Notes.
const u32 kSeqOffNotes = notes::capacity;
/// @brief Seq Off Note.
struct SeqOffNote {
    /// @brief Offset.
    i16 offset;
    /// @brief Length.
    u16 length;
    /// @brief Pitch.
    u8 pitch;
    /// @brief Velocity.
    u8 velocity;
};
/// @brief Seq Off Entry.
struct SeqOffEntry {
    /// @brief Project.
    u32 project;
    /// @brief Generation.
    u32 generation;
    /// @brief Active.
    u32 active;
    /// @brief Bar.
    u8 bar;
    /// @brief Step.
    u8 step;
    /// @brief Count.
    u8 count;
    /// @brief Valid.
    u8 valid;
    /// @brief Notes.
    SeqOffNote notes[kSeqOffNotes];
};
/// @brief Seq off cache.
SeqOffEntry seq_off_cache[kSeqOffEntries];
/// @brief Seq off next.
u8 seq_off_next;

/// Right-column Performance pad (CC 89): a tap enters Performance and keeps it
/// open, a hold enters only while held and returns on release. A tap while
/// already in Performance returns to the mode that opened it.
volatile u8 performance_down;
/// @brief Performance press in perf.
volatile u8 performance_press_in_perf;
/// @brief Performance return mode.
volatile u8 performance_return_mode;
/// @brief Performance press us.
volatile u32 performance_press_us;
/// Scene mode scene page (0..3, 32 scenes each) and the scene pad held now
/// (0xff when none), used to append that scene to the active song.
volatile u8 scene_page_index;
/// @brief Scene pad held.
volatile u8 scene_pad_held = 0xff;
/// @brief Scene pad hold pad.
volatile u8 scene_pad_hold_pad = 0xff;
/// @brief Scene pad appended.
volatile u8 scene_pad_appended;
/// Velocity column 8 view row 0 to 7 for notes sent to the Launchpad Keys
/// track in Keys mode. Defaults to row 7 (velocity 127). A drum track keeps its
/// own row so the velocity modifier pads can raise and lower the default hit.
volatile u8 keys_velocity_level = kKeysVelocityDefaultRow;
/// Custom scale edit: holding the custom scale pad shows the 12-note settings
/// keyboard and lets note pads toggle pitch classes off and on.
volatile u8 custom_edit_held;
/// Custom scale save slots: a long press on one of the seven pads in row 4 arms
/// it (the pad flashes), a second press saves the current custom scale there,
/// and any other pad cancels. A short tap recalls a saved slot. Shift + long
/// press on a saved slot arms it (flashing red); a second press deletes it and
/// any other pad cancels.
volatile u8 custom_slot_press_pad = 0xff;
/// @brief Custom slot press slot.
volatile u8 custom_slot_press_slot;
/// @brief Custom slot press us.
volatile u32 custom_slot_press_us;
/// @brief Custom slot armed pad.
volatile u8 custom_slot_armed_pad = 0xff;
/// @brief Custom slot armed slot.
volatile u8 custom_slot_armed_slot;
/// @brief Custom delete press pad.
volatile u8 custom_delete_press_pad = 0xff;
/// @brief Custom delete press slot.
volatile u8 custom_delete_press_slot;
/// @brief Custom delete press us.
volatile u32 custom_delete_press_us;
/// @brief Custom delete armed pad.
volatile u8 custom_delete_armed_pad = 0xff;
/// @brief Custom delete armed slot.
volatile u8 custom_delete_armed_slot;
/// Performance send previews: the top row (row_up 7, pink) sets Send 1 to
/// maximum and the second row (row_up 6, purple) sets Send 2 to maximum. Each
/// row/send keeps its own hold count and saved live value so releasing one row
/// leaves the other row's send untouched.
struct PerfSendHold {
    /// @brief Count1.
    u8 count1;
    /// @brief Count2.
    u8 count2;
    /// @brief Project.
    u32 project;
    /// @brief Generation.
    u32 generation;
    /// @brief Saved1.
    i32 saved1;
    /// @brief Saved2.
    i32 saved2;
};
/// @brief Perf send hold.
volatile PerfSendHold perf_send_hold[8];
/// @brief Perf send pad.
volatile u8 perf_send_pad[kPads];
/// Drum page: five green velocity level pads in column 7 rows 1..5 (row_up
/// 0..4, top = 127, bottom = 1); the selection is latched by a tap.
volatile u8 drum_velocity_option = kDrumVelocityDefaultLevel;
/// Track 9 Brain enable row: bit c controls whether Brain affects track c+1
/// (tracks 1..8). All tracks are controlled by default.
volatile u8 brain_track_mask = 0xff;
/// @brief Drum mute saved.
volatile i8 drum_mute_saved[kKeysTracks][kDrumNotes];
/// @brief Drum mute saved mask.
volatile u32 drum_mute_saved_mask[kKeysTracks];
/// @brief Drum mute project.
volatile u32 drum_mute_project;
/// @brief Drum mute generation.
volatile u32 drum_mute_generation;
/// Keys Clear notes/Clear parameters pads: the pad and action tracked for the
/// long press hold, and whether the hold is armed (the pad pulses until a second tap
/// of the same pad applies it or a tap of the other Clear pad cancels it).
volatile u8 clear_hold_pad = 0xff;
/// @brief Clear hold which.
volatile u8 clear_hold_which;
/// @brief Clear hold armed.
volatile u8 clear_hold_armed;
/// @brief Clear hold press us.
volatile u32 clear_hold_press_us;
/// @brief Clear hold project.
volatile u32 clear_hold_project;
/// @brief Clear hold generation.
volatile u32 clear_hold_generation;
/// Keys undo pad: long press and release to apply stock's single-track
/// undo. The pad pulses when the hold is armed.
volatile u8 undo_hold_pad = 0xff;
/// @brief Undo hold armed.
volatile u8 undo_hold_armed;
/// @brief Undo hold track.
volatile u8 undo_hold_track;
/// @brief Undo hold press us.
volatile u32 undo_hold_press_us;
/// @brief Undo hold project.
volatile u32 undo_hold_project;
/// @brief Undo hold generation.
volatile u32 undo_hold_generation;
/// Per-track Keys octaves; track 3 (index 2) starts one octave down.
volatile i8 key_octaves[kKeysTracks] = {0, 0, -1, 0, 0, 0, 0, 0};
/// Mapped MIDI note held by each pad (index row_up * 8 + column), stored as
/// note + 1 so 0 means none and MIDI note 0 is representable, and the fixed
/// track it plays on. kCurrentTrackPad means the selected track; Performance
/// pads store the punch-in FX track or the tape track.
volatile u8 held[kPads];
/// @brief Held track.
volatile u8 held_track[kPads];
/// 1 when this pad's press started a stock note, 0 when its note-on was
/// suppressed. A suppressed duplicate must not keep the note alive when the
/// pad that started the note releases.
volatile u8 held_owner[kPads];
/// @brief K Current Track Pad.
const u8 kCurrentTrackPad = 0xff;
/// @brief Held Track For.
/// @param pad Pad identifier or index.
/// @return Result of the operation.
u32 heldTrackFor(u32 pad)
{
    const u8 track = held_track[pad];
    return track == kCurrentTrackPad ? current_track : track;
}
/// @brief K No Pad.
const u8 kNoPad = 0xff;
/// Keys top-corner bar page: the bar pad held for the long press time sets
/// the active track's current pattern length. bar_hold_active is the pattern
/// value (track * 16 + pattern + 1) it applies to.
volatile u8 bar_hold_pad = 0xff;
/// @brief Bar hold bar.
volatile u8 bar_hold_bar;
/// @brief Bar hold active.
volatile u32 bar_hold_active;
/// @brief Bar hold us.
volatile u32 bar_hold_us;
/// @brief Bar hold project.
volatile u32 bar_hold_project;
/// @brief Bar hold generation.
volatile u32 bar_hold_generation;
/// Keys top-corner Double pad confirm press: a press is a candidate while held
/// (double_press_pad); after the long press time it arms (double_armed_pad) and
/// pulses red until a second press confirms or any other pad or button cancels.
volatile u8 double_press_pad = 0xff;
/// @brief Double armed pad.
volatile u8 double_armed_pad = 0xff;
/// @brief Double press active.
volatile u32 double_press_active;
/// @brief Double press us.
volatile u32 double_press_us;
/// @brief Double press project.
volatile u32 double_press_project;
/// @brief Double press generation.
volatile u32 double_press_generation;
/// @brief Double armed active.
volatile u32 double_armed_active;
/// @brief Double armed project.
volatile u32 double_armed_project;
/// @brief Double armed generation.
volatile u32 double_armed_generation;
/// Snapshot page: seven snapshot pads each for the filter (tracks 1..8 only)
/// and the active synth engine (all 16 tracks), per loaded project and track.
/// The filter bank stores the filter on/off byte, filter type and four filter
/// parameters; the parameter bank stores the eight M1 engine parameters (track
/// parameter words 0..7). A project change clears both banks.
volatile u8 snapshot_press_pad = 0xff;
/// @brief Snapshot press slot.
volatile u8 snapshot_press_slot;
/// @brief Snapshot press bank.
volatile u8 snapshot_press_bank;
/// @brief Snapshot press us.
volatile u32 snapshot_press_us;
/// @brief Snapshot armed pad.
volatile u8 snapshot_armed_pad = 0xff;
/// @brief Snapshot armed slot.
volatile u8 snapshot_armed_slot;
/// @brief Snapshot armed bank.
volatile u8 snapshot_armed_bank;
/// @brief Snapshot delete press pad.
volatile u8 snapshot_delete_press_pad = 0xff;
/// @brief Snapshot delete press slot.
volatile u8 snapshot_delete_press_slot;
/// @brief Snapshot delete press bank.
volatile u8 snapshot_delete_press_bank;
/// @brief Snapshot delete press us.
volatile u32 snapshot_delete_press_us;
/// @brief Snapshot delete armed pad.
volatile u8 snapshot_delete_armed_pad = 0xff;
/// @brief Snapshot delete armed slot.
volatile u8 snapshot_delete_armed_slot;
/// @brief Snapshot delete armed bank.
volatile u8 snapshot_delete_armed_bank;
/// @brief Snapshot project.
volatile u32 snapshot_project;
/// @brief Snapshot generation.
volatile u32 snapshot_generation;
/// @brief Filter snapshot valid.
volatile u16 filter_snapshot_valid[kSnapshotFilterTracks];
/// @brief Filter snapshot value.
volatile i32 filter_snapshot_value[kSnapshotFilterTracks][kSnapshotSlots][kFilterParamCount];
/// @brief Filter snapshot on.
volatile u8 filter_snapshot_on[kSnapshotFilterTracks][kSnapshotSlots];
/// @brief Filter snapshot type.
volatile u32 filter_snapshot_type[kSnapshotFilterTracks][kSnapshotSlots];
/// @brief Synth snapshot valid.
volatile u16 synth_snapshot_valid[kKeysTracks];
/// @brief Synth snapshot value.
volatile i32 synth_snapshot_value[kKeysTracks][kSnapshotSlots][kSnapshotSynthParams];
/// Level snapshot banks (2 tape mix, 3 FX I send, 4 FX II send): one set of
/// seven slots per bank with 8 tape levels or 16 send levels each.
volatile u8 level_snapshot_valid[kSnapshotBanks - kSnapshotTapeBank];
/// @brief Level snapshot value.
volatile i32 level_snapshot_value[kSnapshotBanks - kSnapshotTapeBank][kSnapshotSlots]
                                 [kSnapshotLevels];
/// Snapshot modulation state: one modulator pad per bank (0 filter, 1
/// parameter, 2..4 level banks). Pressing the modulator and a stored snapshot
/// transitions from the current live settings to that snapshot over the time
/// left in the playing pattern; the target pulses red while modulating. The
/// active snapshot in each bank is shown green.
volatile u8 snapshot_active_slot[kSnapshotBanks];
/// @brief Snapshot modulator pad.
volatile u8 snapshot_modulator_pad[kSnapshotBanks];
/// Per-bank transition start values captured from the live parameters when the
/// modulation begins, the target slot, and the timing/project identity.
volatile i32 snapshot_transition_start_value[kSnapshotBanks][kSnapshotLevels];
/// @brief Snapshot transition active.
volatile u8 snapshot_transition_active[kSnapshotBanks];
/// @brief Snapshot transition track.
volatile u8 snapshot_transition_track[kSnapshotBanks];
/// @brief Snapshot transition to.
volatile u8 snapshot_transition_to[kSnapshotBanks];
/// @brief Snapshot transition start us.
volatile u32 snapshot_transition_start_us[kSnapshotBanks];
/// @brief Snapshot transition duration us.
volatile u32 snapshot_transition_duration_us[kSnapshotBanks];
/// @brief Snapshot transition project.
volatile u32 snapshot_transition_project[kSnapshotBanks];
/// @brief Snapshot transition generation.
volatile u32 snapshot_transition_generation[kSnapshotBanks];
/// @brief Snapshot transition last step.
volatile u32 snapshot_transition_last_step[kSnapshotBanks];
/// Tracks 15..16 send-fader bank: 0 edits sends for tracks 1..8, 1 for
/// tracks 9..16 (Up/Down arrows).
volatile u8 fx_fader_bank;
/// Arpeggiator hold latch: Launchpad keys released while hold is on stay in the
/// stock arpeggiator key list and are recorded here (one bit per MIDI note).
/// Turning hold off sends stock's player note-off for latched notes that are
/// not physically held and clears the latch.
volatile u32 arp_latch[kKeysTracks][4];
/// Pattern copy chord: while a pattern pad is held, an empty pad in the same
/// track receives a copy. The pad index lets the physical release clear it.
volatile u8 pattern_copy_active;
/// @brief Pattern copy track.
volatile u8 pattern_copy_track;
/// @brief Pattern copy source.
volatile u8 pattern_copy_source;
/// @brief Pattern copy pad.
volatile u8 pattern_copy_pad = kNoPad;
/// Button holds and the generic Shift pad (the red bottom button of the
/// Launchpad track column, CC 19). This is not the OP-XY Shift key.
/// clock_us is the low 32 bits of motion time (microseconds).
volatile u8 scene_held;
/// @brief Shift pad held.
volatile u8 shift_pad_held;
/// @brief Scene saved during hold.
volatile u8 scene_saved_during_hold;
/// @brief Clock us.
volatile u32 clock_us;
/// Scene/Song modifiers held on the top four right-column buttons: bit 0
/// Play, bit 1 Insert, bit 2 Replace and bit 3 Label. Insert/Replace select
/// one used bottom scene first; Label is active only while held.
volatile u8 scene_mod_held;
/// @brief Scene edit scene.
volatile u8 scene_edit_scene = 0xff;
/// @brief Scene edit kind.
volatile u8 scene_edit_kind;
/// @brief Label pad.
volatile u8 label_pad = 0xff;
/// @brief Label scene.
volatile u8 label_scene = 0xff;
/// @brief Label long.
volatile u8 label_long;
/// @brief Label pulse scene.
volatile u8 label_pulse_scene = 0xff;
/// @brief Label press us.
volatile u32 label_press_us;
/// Scene colour labels (0 default, 1..7 palette), per loaded project.
volatile u8 scene_colour[kSceneUiScenes];
/// @brief Scene colour project.
volatile u32 scene_colour_project;
/// @brief Scene colour generation.
volatile u32 scene_colour_generation;
/// Scene/song-slot delete: Shift + long press on a used scene pad or song slot
/// arms it (pulsing red); a second press deletes it and any other pad cancels.
/// kind 1 is a scene, kind 2 a song slot.
volatile u8 scene_delete_press_pad = 0xff;
/// @brief Scene delete press target.
volatile u8 scene_delete_press_target;
/// @brief Scene delete press kind.
volatile u8 scene_delete_press_kind;
/// @brief Scene delete press us.
volatile u32 scene_delete_press_us;
/// @brief Scene delete pad.
volatile u8 scene_delete_pad = 0xff;
/// @brief Scene delete target.
volatile u8 scene_delete_target;
/// @brief Scene delete kind.
volatile u8 scene_delete_kind;
/// @brief Scene delete project.
volatile u32 scene_delete_project;
/// @brief Scene delete generation.
volatile u32 scene_delete_generation;
/// Pattern delete: Shift + long press on an existing pattern pad arms it
/// (pulsing red); a second press deletes it and any other pad cancels. While
/// armed == 0 and pad != kNoPad the press is a candidate waiting for the hold.
volatile u8 delete_hold_pad = kNoPad;
/// @brief Delete hold track.
volatile u8 delete_hold_track;
/// @brief Delete hold pattern.
volatile u8 delete_hold_pattern;
/// @brief Delete hold armed.
volatile u8 delete_hold_armed;
/// @brief Delete hold press us.
volatile u32 delete_hold_press_us;
/// @brief Delete hold project.
volatile u32 delete_hold_project;
/// @brief Delete hold generation.
volatile u32 delete_hold_generation;
/// Session selects Pattern view on release.
volatile u8 session_down;
/// Pattern view faders: pressing a send/mixer button immediately shows its
/// temporary fader page. A release without a value change latches the page with
/// persistent values; a value changed while held previews live and restores the
/// previous live words on release without latching.
volatile u8 fader_latch;
/// @brief Fader latch before.
volatile u8 fader_latch_before;
/// @brief Fader button.
volatile u8 fader_button;
/// Keys column 8 send/mixer hold: the button held (CC 29/39/49), the column 8
/// view to return to, and the temporary live target in fader_hold.
volatile u8 keys_fader_button;
/// @brief Keys fader before.
volatile u8 keys_fader_before;
/// @brief Fader press us.
volatile u32 fader_press_us;
/// @brief Keys fader press us.
volatile u32 keys_fader_press_us;
/// @brief Fader Hold.
struct FaderHold {
    /// @brief Mode.
    u8 mode;
    /// @brief Changed.
    u8 changed;
    /// @brief Project.
    u32 project;
    /// @brief Generation.
    u32 generation;
    /// @brief Saved.
    i32 saved[pattern_cc::kTracks];
    /// @brief Target.
    i32 target[pattern_cc::kTracks];
};
/// @brief Fader hold.
volatile FaderHold fader_hold;
/// The last pattern triggered from a pad; active_pattern() falls back to the
/// current pattern of stock's selected track when this is unset or stale.
volatile u8 active_pattern_valid;
/// @brief Active pattern track.
volatile u8 active_pattern_track;
/// @brief Active pattern index.
volatile u8 active_pattern_index;
/// @brief Active pattern project.
volatile u32 active_pattern_project;
/// The stock selected-track byte last seen; a track change clears the active
/// pattern cache so the bar display follows the newly selected track.
volatile u8 stock_track_seen;
/// Keys mode follows the XY's selected track (840a0534). current_track is the
/// active Keys track and changes when the XY selected track changes. Column 8
/// bars, bar page pads and keys page bars use its current pattern.
/// Stock's per-track 128-pitch note gate map (note_activity.cpp): set at
/// 8d5b7d54 on every note start, sequenced or live, and cleared at 8d5b7d2c on
/// note-off. It is a GUI-side snapshot, not an audio envelope.
OPXY_STOCK_AT(kNoteMap, 86bda258);
/// Stock's sounding-note table: 50 32-byte entries at controller + 0x2a08, count
/// at + 0x3048, track at entry + 0xc and pitch at + 0xd. Synthetic no-op
/// releases must avoid pitches in this table too: an entry can exist while the
/// GUI note gate map is clear, and releasing it would cut another live note.
/// @brief K Note Table.
OPXY_STOCK_AT(kNoteTable, 860c94e4);
/// @brief K Note Table Count.
OPXY_STOCK_AT(kNoteTableCount, 860c9b24);
/// @brief K Note Table Entries.
const u32 kNoteTableEntries = 50;
/// @brief K Note Table Bytes.
const u32 kNoteTableBytes = 32;
/// @brief Note Active.
/// @param track Track index (0 to 15).
/// @param note MIDI note number.
/// @return Result of the operation.
bool noteActive(u32 track, u32 note)
{
    return track < kKeysTracks && note < 128u &&
           byte(kNoteMap + static_cast<Address>(track) * 128u + note) != 0;
}
/// Stock's live-record flags beside the two play bytes: armed (recording latched
/// with Record+Play) and Record held. Either one means notes played now are
/// being recorded.
OPXY_STOCK_AT(kRecordArmed, 860c9b3b);
/// @brief K Record Held.
OPXY_STOCK_AT(kRecordHeld, 860c9b3c);
/// @brief Live Recording.
/// @return Result of the operation.
bool liveRecording()
{
    return byte(kRecordArmed) || byte(kRecordHeld);
}
/// @brief Note In Table.
/// @param track Track index (0 to 15).
/// @param note MIDI note number.
/// @return Result of the operation.
bool noteInTable(u32 track, u32 note)
{
    if (track >= kKeysTracks || note >= 128u) {
        return false;
    }
    u32 count = word(kNoteTableCount);
    if (count > kNoteTableEntries) {
        count = kNoteTableEntries;
    }
    for (u32 i = 0; i < count; ++i) {
        const u32 entry = kNoteTable + static_cast<Address>(i) * kNoteTableBytes;
        if (byte(entry + 0xc) == track && byte(entry + 0xd) == note) {
            return true;
        }
    }
    return false;
}
/// Keys page pitch bend pads: written by the MIDI task and ramped on the
/// controller path by apply_keys_bend(). keys_bend_cents follows the held pad
/// towards +/-200 cents at 600 cents a second and returns to 0 on release.
volatile u8 keys_bend_up;
/// @brief Keys bend down.
volatile u8 keys_bend_down;
/// @brief Keys bend track.
volatile u8 keys_bend_track = kNoPad;
/// @brief Keys bend sent.
volatile i32 keys_bend_sent;
/// @brief Keys bend ticked.
bool keys_bend_ticked;
/// @brief Keys bend last tick.
u32 keys_bend_last_tick;
/// @brief Keys bend carry.
u32 keys_bend_carry;
/// @brief Keys bend last send.
u32 keys_bend_last_send;
/// @brief Keys bend cents.
i32 keys_bend_cents;
/// Per-pad marker for a press that started no stock note and whose synthetic
/// release stock calls straight away. A mask per pad, not one shared marker, so
/// overlapping messages cannot clear or consume another pad's suppression.
volatile u8 suppress_pending[kPads];
/// @brief K Project Dirty.
OPXY_STOCK_AT(kProjectDirty, 8d585ee8);
/// @brief K Refresh Track.
OPXY_STOCK_AT(kRefreshTrack, 8d587668);
/// @brief K Publish Track.
OPXY_STOCK_AT(kPublishTrack, 8d597730);
/// kProject points to the current project data (scenes, patterns). Stock's GUI
/// parameter object is separate and fixed at kProjectBase; its live track words
/// start at kProjectBase + 0x4080, and 8d5acea8/8d5acf28 take kProjectBase.
OPXY_STOCK_AT(kProject, 840a0524);
/// @brief K Project Generation.
OPXY_STOCK_AT(kProjectGeneration, 840a0538);
/// @brief K Project Base.
OPXY_STOCK_AT(kProjectBase, 86bd027c);
/// @brief K Pad Level.
const u32 kPadLevel = 0x1d;
/// @brief K Publish Pad.
OPXY_STOCK_AT(kPublishPad, 8d4d5f18);
/// @brief K Scene Offset.
const u32 kSceneOffset = 0x98;
/// @brief K Scene Bytes.
const u32 kSceneBytes = 33;
/// @brief K Scene Byte.
const u32 kSceneByte = 6;
/// @brief K Flags Offset.
const u32 kFlagsOffset = 16;
/// @brief K Scene Used Offset.
const u32 kSceneUsedOffset = 32;
/// @brief K Scenes.
const u32 kScenes = (0xd7c - kSceneOffset) / kSceneBytes;
/// Stock song edit helpers: 8d5842a0(project) clears the Scene-mode bit
/// (project +7 bit 4), which also disables song playback; 8d585898(position,
/// scene) inserts an entry and shifts later entries forward; 8d5859f8(index)
/// removes one. Song cue playback is quantized in PatternCc.cpp.
OPXY_STOCK_AT(kSongModeClear, 8d5842a0);
/// @brief K Song Insert.
OPXY_STOCK_AT(kSongInsert, 8d585898);
/// @brief K Song Remove.
OPXY_STOCK_AT(kSongRemove, 8d5859f8);
/// Stock's 58-word track parameter block at the fixed base + 0x4080; FX I and
/// FX II sends are words 22 and 23 and track volume is word 41. The live setter
/// only changes the live word and publishes, so the send restore never changes
/// stored project data; settings_poll refreshes the held send live each update.
/// Volume uses the persistent setter so it stays changed.
OPXY_STOCK_AT(kProjectParameters, 86bd42fc);
/// @brief K Track Parameter Words.
const u32 kTrackParameterWords = 58;
/// @brief K Set Parameter Live.
OPXY_STOCK_AT(kSetParameterLive, 8d5acea8);
/// @brief K Set Parameter.
OPXY_STOCK_AT(kSetParameter, 8d5acf28);
/// Stock's track filter state: the track data block (8d587708) holds the filter
/// type word at +0x28 and the on byte at +0x2c. The setters mark the project
/// dirty; 8d4dc6dc(track, type, on) publishes the filter to the audio side (and
/// caches it on the GUI side).
OPXY_STOCK_AT(kFilterTypeGet, 8d5878d4);
/// @brief K Filter Type Set.
OPXY_STOCK_AT(kFilterTypeSet, 8d58789c);
/// @brief K Filter On Get.
OPXY_STOCK_AT(kFilterOnGet, 8d587970);
/// @brief K Filter On Set.
OPXY_STOCK_AT(kFilterOnSet, 8d587934);
/// @brief K Filter Publish.
OPXY_STOCK_AT(kFilterPublish, 8d4dc6dc);
/// Stock's mute setter (8d5934fc), called from stock's CC 9 handler at 8d58e7d2:
/// writes the scene flag (8d585394) and publishes it to the audio side (8d4dc8d2).
/// It ignores R0; pass stock's controller object as the handler does.
OPXY_STOCK_AT(kController, 860c6adc);
/// @brief K Mute.
OPXY_STOCK_AT(kMute, 8d5934fc);
/// Stock's pattern-parameter clear and single-track undo entries:
/// 8d587a68(pattern record) resets the lock-derived automation lists,
/// 8d591948(controller) clears the undo identities, and
/// 8d5929f0(controller) swaps the pattern notes and derived lists with the
/// snapshot (returns 1 for undo, 2 for redo). The undo identity fields are
/// controller + 0x4610 (track), +0x4614 (pattern) and +0x4618 (spent flag,
/// nonzero after an undo).
OPXY_STOCK_AT(kResetPatternAutomation, 8d587a68);
/// @brief K Clear Undo.
OPXY_STOCK_AT(kClearUndo, 8d591948);
/// @brief K Pattern Undo.
OPXY_STOCK_AT(kPatternUndo, 8d5929f0);
/// @brief K Undo Identity Track.
OPXY_STOCK_AT(kUndoIdentityTrack, 860cb0ec);
/// @brief K Undo Identity Pattern.
OPXY_STOCK_AT(kUndoIdentityPattern, 860cb0f0);
/// @brief K Undo Spent.
OPXY_STOCK_AT(kUndoSpent, 860cb0f4);
/// Stock's strip pitch-bend entry: 8d5974e0(controller, track, pressure, source)
/// with full deflection +/-8191 and 0 centered (as bend_keys uses it).
OPXY_STOCK_AT(kPitchBendContact, 8d5974e0);
/// @brief K Pitch Bend Full Pressure.
const i32 kPitchBendFullPressure = 8191;
/// @brief K Pitch Bend Range Cents.
const i32 kPitchBendRangeCents = 200;
/// @brief K Pitch Bend Cents Per Second.
const u32 kPitchBendCentsPerSecond = 600;
/// @brief K Pitch Bend Send Every Us.
const u32 kPitchBendSendEveryUs = 20000;
/// @brief K Pitch Bend Hold Every Us.
const u32 kPitchBendHoldEveryUs = 100000;
/// Stock's player record: type at +0x34 and on byte at +0x30, written by
/// stock's own setters (8d5861f0 and 8d5860a8). The arpeggio player is type 2;
/// 8d57ef3c builds a missing player object, 8d57f114 replaces it, 8d5863d8
/// returns the eight parameter words and 8d586474 writes one persistently.
OPXY_STOCK_AT(kPlayerType, 8d586298);
/// @brief K Set Player Type.
OPXY_STOCK_AT(kSetPlayerType, 8d5861f0);
/// @brief K Set Player On.
OPXY_STOCK_AT(kSetPlayerOn, 8d5860a8);
/// @brief K Player Ensure.
OPXY_STOCK_AT(kPlayerEnsure, 8d57ef3c);
/// @brief K Player Rebuild.
OPXY_STOCK_AT(kPlayerRebuild, 8d57f114);
/// @brief K Player Params.
OPXY_STOCK_AT(kPlayerParams, 8d5863d8);
/// @brief K Set Player Param.
OPXY_STOCK_AT(kSetPlayerParam, 8d586474);
/// @brief K Arp Player Type.
const u32 kArpPlayerType = 2;
/// Stock's resolved Brain triple at 860bf520. Stock's getter 8d58b324 reads
/// flags at +0 and +8 and copies a four-word triple's first three words from
/// +0x0c, +0x40 or +0x74. The words are the parent scale root, the song key
/// (the note stock's Brain display shows) and the parent family (0/1). The
/// parent root and family select the seven pitch classes stock's Brain uses
/// (8d5ab190); the key chooses the mode name (8d5aafcc, 8d5aaeb8).
OPXY_STOCK_AT(kBrainResolved, 860bf520);

/// Stock's note-off handler (8d58e44a), called to release held Keys notes on
/// the old track before a track change, while the old track is still selected.
OPXY_STOCK_AT(kNoteOffHandler, 8d58e44a);
/// @brief Releasing held.
volatile bool releasing_held;
/// @brief Releasing track.
volatile u8 releasing_track;

/// Stock's popup call (8d549168(text, line, 0, seconds_bits)); line 0 centers
/// the text and line 1 puts it at the top. 0x3f000000 is 2.0 seconds in
/// binary32 bits.
OPXY_STOCK_AT(kPopup, 8d549168);
/// @brief K Popup Line.
const u32 kPopupLine = 0;
/// @brief K Popup Seconds.
const u32 kPopupSeconds = 0x3f000000u;
/// @brief K Quant Labels.
const char* const kQuantLabels[pattern_cc::QuantizationChoices] = {
    "off",    "1/32",   "1/16",   "1/8",    "1/4",    "1/2",    "1 bar",  "2 bars",
    "3 bars", "4 bars", "5 bars", "6 bars", "7 bars", "8 bars", "pattern"};
/// @brief K Long Press Labels.
const char* const kLongPressLabels[pattern_cc::LongPressChoices] = {"short", "medium", "long"};
/// @brief K Track11 Labels.
const char* const kTrack11Labels[pattern_cc::Track11ModeChoices] = {"Keys", "Drums"};
/// @brief K Root Labels.
const char* const kRootLabels[12] = {"C",  "C#", "D",  "D#", "E",  "F",
                                     "F#", "G",  "G#", "A",  "A#", "B"};
/// @brief K Scale Labels.
const char* const kScaleLabels[pattern_cc::ScaleChoices] = {
    "chromatic", "major",  "minor",      "brain",   "dorian",
    "phrygian",  "lydian", "mixolydian", "locrian", "custom"};
/// @brief K Length Labels.
const char* const kLengthLabels[pattern_cc::kPatternBars] = {
    "1 bar", "2 bars", "3 bars", "4 bars", "5 bars", "6 bars", "7 bars", "8 bars"};
// The MIDI task queues settings actions; the controller path applies them and
// shows the popup in settings_poll().

/// @brief Copy Text.
/// @param out Output value.
/// @param text The text value.
/// @param size Buffer size in bytes.
void copyText(char* out, const char* text, u32 size)
{
    u32 i = 0;
    if (text) {
        for (; i + 1 < size && text[i]; ++i) {
            out[i] = text[i];
        }
    }
    out[i] = 0;
}

/// The Brain's stored key, seven-note pitch-class mask relative to that key,
/// and stock mode index (0 major .. 6 locrian).
/// @param root Root pitch class (0 to 11).
/// @param mask Pitch-class mask.
/// @param mode Mode to use.
/// @return Result of the operation.
bool brainState(u32& root, u32& mask, u32& mode)
{
    if (!word(kProject) || word(kProject + 4)) {
        return false;
    }
    const u32 source = kBrainResolved + (byte(kBrainResolved)       ? 0x0c
                                         : byte(kBrainResolved + 8) ? 0x40
                                                                    : 0x74);
    const u32 parentRoot = word(source);
    const u32 key = word(source + 4);
    const u32 family = word(source + 8);
    return brainMode(parentRoot, key, family, root, mask, mode);
}

/// Track 9 row 4 selects which of tracks 1..8 Brain controls.
/// @param track Track index (0 to 15).
/// @return Result of the operation.
bool brainControlsTrack(u32 track)
{
    if (!pattern_cc::brain()) {
        return false;
    }
    return track >= kSnapshotFilterTracks || (brain_track_mask & (1u << track)) != 0;
}

/// The resolved root and scale mask used by Keys mode. Mask 0 is chromatic.
/// @param mask Pitch-class mask.
/// @param track Track index (0 to 15).
/// @return Result of the operation.
u32 resolvedRoot(u32& mask, u32 track = 0xffffffffu)
{
    if (brainControlsTrack(track)) {
        u32 brainRoot = 0;
        u32 brainMask = 0;
        u32 brainScale = 0;
        if (brainState(brainRoot, brainMask, brainScale)) {
            mask = brainMask;
            return brainRoot;
        }
        mask = 0;
        return pattern_cc::rootNote();
    }
    if (pattern_cc::scale() == pattern_cc::ScaleCustom) {
        mask = pattern_cc::customMask();
        return pattern_cc::rootNote();
    }
    mask = pattern_cc::scaleMask(pattern_cc::scale());
    return pattern_cc::rootNote();
}

/// The selected key/scale as a root and pitch-class mask for the User settings
/// keyboard. limited is false for chromatic (all 12 notes lit); an unresolved
/// Brain shows only its saved root note.
struct SettingsScale {
    /// @brief Root.
    u32 root;
    /// @brief Mask.
    u32 mask;
    /// @brief Limited.
    bool limited;
};
/// @brief Settings Scale.
/// @return Result of the operation.
SettingsScale settingsScale()
{
    SettingsScale s = {pattern_cc::rootNote(), pattern_cc::kScaleCustomAll, false};
    if (pattern_cc::brain()) {
        u32 brainRoot = 0;
        u32 brainMask = 0;
        u32 brainScale = 0;
        if (brainState(brainRoot, brainMask, brainScale)) {
            s.root = brainRoot;
            s.mask = brainMask;
        } else {
            s.root = pattern_cc::rootNote();
            s.mask = 1u;
        }
        s.limited = true;
        return s;
    }
    const u32 scale = pattern_cc::scale();
    if (scale == pattern_cc::ScaleChromatic) {
        return s;
    }
    if (scale == pattern_cc::ScaleCustom) {
        s.mask = pattern_cc::customMask();
        s.limited = true;
        return s;
    }
    const u32 mask = pattern_cc::scaleMask(scale);
    if (mask) {
        s.mask = mask;
        s.limited = true;
    }
    return s;
}

/// @brief Append Text.
/// @param out Output value.
/// @param size Buffer size in bytes.
/// @param text The text value.
void appendText(char* out, u32 size, const char* text)
{
    u32 n = 0;
    while (n < size && out[n]) {
        ++n;
    }
    if (text) {
        copyText(out + n, text, n < size ? size - n : 0);
    }
}

/// @brief Popup Text.
/// @param out Output value.
/// @param size Buffer size in bytes.
/// @param prefix The prefix value.
/// @param label The label value.
void popupText(char* out, u32 size, const char* prefix, const char* label)
{
    copyText(out, prefix, size);
    if (label) {
        appendText(out, size, label);
    }
}

/// The MIDI task queues settings actions and the controller path drains them.
/// Each slot packs the action in the high nibble and its value in the low nibble.
enum SettingsAction {
    ActionRoot = 1,         ///< Action Root.
    ActionScale,            ///< Action Scale.
    ActionBrain,            ///< Action Brain.
    ActionQuant,            ///< Action Quant.
    ActionSceneOrder,       ///< Action Scene Order.
    ActionSceneQuant,       ///< Action Scene Quant.
    ActionNewPatternLength, ///< Action New Pattern Length.
    ActionToggleNote,       ///< Action Toggle Note.
    ActionSaveCustomSlot,   ///< Action Save Custom Slot.
    ActionRecallCustomSlot, ///< Action Recall Custom Slot.
    ActionDeleteCustomSlot, ///< Action Delete Custom Slot.
    ActionLongPress,        ///< Action Long Press.
    ActionAutoCapture,      ///< Action Auto Capture.
    ActionTrack11Mode,      ///< Action Track11 Mode.
};
/// @brief K Settings Queue.
const u32 kSettingsQueue = 16;
/// @brief Settings queue.
volatile u8 settings_queue[kSettingsQueue];
/// @brief Settings head.
volatile u8 settings_head;
/// @brief Settings tail.
volatile u8 settings_tail;
/// @brief Queue Action.
/// @param action Action to perform.
/// @param value Value to apply.
void queueAction(u8 action, u8 value)
{
    const u8 head = settings_head;
    const u8 next = static_cast<u8>((head + 1u) % kSettingsQueue);
    if (next == settings_tail) {
        return; // full: drop this action
    }
    settings_queue[head] = static_cast<u8>((action << 4) | (value & 0x0fu));
    settings_head = next;
}
/// @brief Clear Settings Queue.
void clearSettingsQueue()
{
    settings_head = settings_tail = 0;
}

void endFaderModes();
bool loadedProject(u32& project);
bool hybridKeysLayout();
void applyDefaultKeysLayout();
void clearSnapshotHolds();
void clearMorphState();
void seqStockRelease();
bool seqPageActive();
u32 seqTargetTrack();

/// @brief Clear Delete Hold.
void clearDeleteHold()
{
    delete_hold_pad = kNoPad;
    delete_hold_track = 0;
    delete_hold_pattern = 0;
    delete_hold_armed = 0;
    delete_hold_press_us = 0;
    delete_hold_project = 0;
    delete_hold_generation = 0;
}
/// @brief Project Generation Matches.
/// @param project Project record address.
/// @param generation Project generation counter.
/// @return Result of the operation.
bool projectGenerationMatches(u32 project, u32 generation)
{
    u32 current;
    return loadedProject(current) && current == project && word(kProjectGeneration) == generation;
}
/// True when now_us is past the long press time and the press started at
/// start_us (which is set to now_us when it was not stamped yet).
/// @param nowUs Current time in microseconds.
/// @param startUs Start time in microseconds.
/// @return Result of the operation.
bool holdTimePassed(u32 nowUs, volatile u32& startUs)
{
    if (!nowUs) {
        return false;
    }
    if (!startUs) {
        startUs = nowUs;
    }
    const u32 elapsed = nowUs - startUs;
    return elapsed >= buttonHoldUs() && elapsed < 0x80000000u;
}
/// @brief Clear Scene Delete.
void clearSceneDelete()
{
    scene_delete_press_pad = 0xff;
    scene_delete_press_target = 0;
    scene_delete_press_kind = 0;
    scene_delete_press_us = 0;
    scene_delete_pad = 0xff;
    scene_delete_target = 0;
    scene_delete_kind = 0;
    scene_delete_project = 0;
    scene_delete_generation = 0;
}
/// Confirm an armed pattern delete (second press on the pulsing pad).
/// @param pad Pad identifier or index.
void confirmDeleteHold(u32 pad)
{
    if (delete_hold_pad == kNoPad || delete_hold_pad != pad || !delete_hold_armed) {
        return;
    }
    u32 project;
    const u32 track = delete_hold_track;
    const u32 pattern = delete_hold_pattern;
    if (loadedProject(project) &&
        faderRestoreAllowed(project, word(kProjectGeneration), delete_hold_project,
                            delete_hold_generation) &&
        track < pattern_cc::kTracks && pattern < pattern_cc::patternCount(track)) {
        if (active_pattern_valid && active_pattern_track == track) {
            active_pattern_valid = 0;
        }
        pattern_cc::queueDelete(track, pattern);
    }
    clearDeleteHold();
}
/// Release of a delete candidate press: a short Shift tap launches the pattern
/// and an armed pad stays armed for its confirming second press.
/// @param pad Pad identifier or index.
void releaseDeleteHold(u32 pad)
{
    if (delete_hold_pad == kNoPad || delete_hold_pad != pad || delete_hold_armed) {
        return;
    }
    const u32 track = delete_hold_track;
    const u32 pattern = delete_hold_pattern;
    clearDeleteHold();
    if (track < pattern_cc::kTracks && pattern < pattern_cc::patternCount(track)) {
        setActivePattern(track, pattern);
        pattern_cc::controlChange(pattern_cc::kFirstCc + track, pattern + 1);
    }
}
/// Release of a scene/song-slot delete candidate press: a short Shift tap
/// selects the scene or cues the song slot; an armed pad stays armed for its
/// confirming second press. Any other grid press cancels the armed delete and
/// does nothing else.
/// @param pad Pad identifier or index.
void releaseSceneDeletePress(u32 pad)
{
    if (scene_delete_press_pad == 0xff || scene_delete_press_pad != pad) {
        return;
    }
    const u32 kind = scene_delete_press_kind;
    const u32 target = scene_delete_press_target;
    scene_delete_press_pad = 0xff;
    scene_delete_press_target = 0;
    scene_delete_press_kind = 0;
    scene_delete_press_us = 0;
    if (scene_mod_held & kSceneModifierLabel) {
        return;
    }
    u32 project;
    if (!loadedProject(project)) {
        return;
    }
    if (kind == 1 && target < kSceneUiScenes && sceneUsed(project, target)) {
        pattern_cc::queueScene(target);
    } else if (kind == 2) {
        pattern_cc::queueSong(target);
    }
}
/// @brief Clear Clear Hold.
void clearClearHold()
{
    clear_hold_pad = kNoPad;
    clear_hold_which = 0;
    clear_hold_armed = 0;
    clear_hold_press_us = 0;
    clear_hold_project = 0;
    clear_hold_generation = 0;
}
/// @brief Clear Undo Hold.
void clearUndoHold()
{
    undo_hold_pad = kNoPad;
    undo_hold_armed = 0;
    undo_hold_track = 0;
    undo_hold_press_us = 0;
    undo_hold_project = 0;
    undo_hold_generation = 0;
}
/// @brief Clear Bar Hold.
void clearBarHold()
{
    bar_hold_pad = 0xff;
    bar_hold_bar = 0;
    bar_hold_active = 0;
    bar_hold_us = 0;
    bar_hold_project = 0;
    bar_hold_generation = 0;
}
/// @brief Clear Seq Step Hold.
void clearSeqStepHold()
{
    if (seq_hold_pad != 0xff) {
        seqStockRelease();
    }
    seq_hold_pad = 0xff;
    seq_hold_step = 0;
    seq_hold_bar = 0;
    seq_hold_mode = 0;
    seq_hold_long = 0;
    seq_hold_length = 0;
    seq_hold_modified = 0;
    seq_hold_track = 0;
    seq_hold_active = 0;
    seq_hold_press_us = 0;
    seq_hold_project = 0;
    seq_hold_generation = 0;
    for (u32 i = 0; i < 4; ++i) {
        seq_seen_mask[i] = 0;
        seq_pending_mask[i] = 0;
        seq_pending_had[i] = 0;
    }
    seq_pending_us = 0;
}
/// @brief Clear Seq Page.
void clearSeqPage()
{
    seq_page_latched = 0;
    seq_page_down = 0;
    seqPageView = 0;
    seq_page_press_us = 0;
    clearSeqStepHold();
}
/// @brief Clear Right Mode.
void clearRightMode()
{
    rightMode = kRightModePrimary;
    rightTrackPage = 0;
}
/// @brief Clear Seq Stock Bridge.
void clearSeqStockBridge()
{
    seq_stock_held = 0;
    seq_stock_step = 0;
    seq_stock_page = 0;
    seq_stock_old_page = 0;
}
/// @brief Clear Double Press.
void clearDoublePress()
{
    double_press_pad = 0xff;
    double_press_active = 0;
    double_press_us = 0;
    double_press_project = 0;
    double_press_generation = 0;
}
/// @brief Clear Double State.
void clearDoubleState()
{
    clearDoublePress();
    double_armed_pad = 0xff;
    double_armed_active = 0;
    double_armed_project = 0;
    double_armed_generation = 0;
}
/// @brief Clear Custom Slot Hold.
void clearCustomSlotHold()
{
    custom_slot_press_pad = 0xff;
    custom_slot_press_slot = 0;
    custom_slot_press_us = 0;
    custom_slot_armed_pad = 0xff;
    custom_slot_armed_slot = 0;
    custom_delete_press_pad = 0xff;
    custom_delete_press_slot = 0;
    custom_delete_press_us = 0;
    custom_delete_armed_pad = 0xff;
    custom_delete_armed_slot = 0;
}
/// @brief Clear Snapshot Delete.
void clearSnapshotDelete()
{
    snapshot_delete_press_pad = 0xff;
    snapshot_delete_press_slot = 0;
    snapshot_delete_press_bank = 0;
    snapshot_delete_press_us = 0;
    snapshot_delete_armed_pad = 0xff;
    snapshot_delete_armed_slot = 0;
    snapshot_delete_armed_bank = 0;
}
/// @brief Clear Snapshot Holds.
void clearSnapshotHolds()
{
    snapshot_press_pad = 0xff;
    snapshot_press_slot = 0;
    snapshot_press_bank = 0;
    snapshot_press_us = 0;
    snapshot_armed_pad = 0xff;
    snapshot_armed_slot = 0;
    snapshot_armed_bank = 0;
    clearSnapshotDelete();
}
/// @brief Clear Morph State.
void clearMorphState()
{
    for (u32 bank = 0; bank < kSnapshotBanks; ++bank) {
        snapshot_active_slot[bank] = 0xff;
        snapshot_modulator_pad[bank] = 0xff;
    }
}
/// @brief Clear Snapshot Transition Bank.
/// @param bank Bank number.
void clearSnapshotTransitionBank(u32 bank)
{
    if (bank >= kSnapshotBanks) {
        return;
    }
    snapshot_transition_active[bank] = 0;
    snapshot_transition_track[bank] = 0;
    snapshot_transition_to[bank] = 0;
    snapshot_transition_start_us[bank] = 0;
    snapshot_transition_duration_us[bank] = 0;
    snapshot_transition_project[bank] = 0;
    snapshot_transition_generation[bank] = 0;
    snapshot_transition_last_step[bank] = 0;
    for (u32 i = 0; i < kSnapshotLevels; ++i) {
        snapshot_transition_start_value[bank][i] = 0;
    }
}
/// @brief Clear Snapshot Transition.
void clearSnapshotTransition()
{
    for (u32 bank = 0; bank < kSnapshotBanks; ++bank) {
        clearSnapshotTransitionBank(bank);
    }
}
/// @brief Clear Right Views.
void clearRightViews()
{
    pattern_bar_latched = 0;
    pattern_bar_down = 0;
    pattern_bar_press_us = 0;
    keys_launch_latched = 0;
    keys_launch_down = 0;
    keys_launch_press_us = 0;
    pattern_mute_latched = 0;
    pattern_mute_down = 0;
    pattern_mute_press_us = 0;
    keys_mute_latched = 0;
    keys_mute_down = 0;
    keys_mute_press_us = 0;
}
/// @brief Clear Performance Pad.
void clearPerformancePad()
{
    performance_down = 0;
    performance_press_in_perf = 0;
    performance_press_us = 0;
}
/// @brief Clear Snapshot Memory.
void clearSnapshotMemory()
{
    clearSnapshotHolds();
    clearMorphState();
    clearSnapshotTransition();
    snapshot_project = 0;
    snapshot_generation = 0;
    for (u32 track = 0; track < kKeysTracks; ++track) {
        synth_snapshot_valid[track] = 0;
        for (u32 slot = 0; slot < kSnapshotSlots; ++slot) {
            for (u32 i = 0; i < kSnapshotSynthParams; ++i) {
                synth_snapshot_value[track][slot][i] = 0;
            }
        }
    }
    for (u32 track = 0; track < kSnapshotFilterTracks; ++track) {
        filter_snapshot_valid[track] = 0;
        for (u32 slot = 0; slot < kSnapshotSlots; ++slot) {
            filter_snapshot_on[track][slot] = 0;
            filter_snapshot_type[track][slot] = 0;
            for (u32 i = 0; i < kFilterParamCount; ++i) {
                filter_snapshot_value[track][slot][i] = 0;
            }
        }
    }
    for (u32 bank = 0; bank < kSnapshotBanks - kSnapshotTapeBank; ++bank) {
        level_snapshot_valid[bank] = 0;
        for (u32 slot = 0; slot < kSnapshotSlots; ++slot) {
            for (u32 i = 0; i < kSnapshotLevels; ++i) {
                level_snapshot_value[bank][slot][i] = 0;
            }
        }
    }
    snapshot_project = 0;
    snapshot_generation = 0;
}
/// @brief Clear Arp Latches.
/// @param sendOffs The send offs value.
void clearArpLatches(bool sendOffs)
{
    for (u32 track = 0; track < kKeysTracks; ++track) {
        arpLatchClear(track, sendOffs, false);
    }
}
/// True when the snapshot banks belong to the loaded project. Read-only paths
/// use this so a project change never shows the old project's snapshots before
/// settings_poll clears them.
/// @param project Project record address.
/// @return Result of the operation.
bool snapshotProjectCurrent(u32& project)
{
    return loadedProject(project) && project == snapshot_project &&
           word(kProjectGeneration) == snapshot_generation;
}
/// Bind the snapshot banks to the loaded project, clearing them on a project
/// pointer or generation change. Returns false without a loaded project.
/// @param project Project record address.
/// @return Result of the operation.
bool snapshotEnsureProject(u32& project)
{
    if (!loadedProject(project)) {
        return false;
    }
    const u32 generation = word(kProjectGeneration);
    if (project != snapshot_project || generation != snapshot_generation) {
        clearSnapshotMemory();
        snapshot_project = project;
        snapshot_generation = generation;
    }
    return true;
}
/// @brief Snapshot Tracks.
/// @param bank Bank number.
/// @return Result of the operation.
u32 snapshotTracks(u32 bank)
{
    return bank == kSnapshotFilterBank ? kSnapshotFilterTracks : kKeysTracks;
}
/// @brief Snapshot Level Track Matches.
/// @param bank Bank number.
/// @param track Track index (0 to 15).
/// @return Result of the operation.
bool snapshotLevelTrackMatches(u32 bank, u32 track)
{
    return !snapshotLevelBankOk(bank) || snapshotLevelBank(track) == bank;
}
/// @brief Snapshot Stored.
/// @param bank Bank number.
/// @param track Track index (0 to 15).
/// @param slot Slot number.
/// @return Result of the operation.
bool snapshotStored(u32 bank, u32 track, u32 slot)
{
    if (bank >= kSnapshotBanks || slot >= kSnapshotSlots || track >= snapshotTracks(bank) ||
        !snapshotLevelTrackMatches(bank, track)) {
        return false;
    }
    u32 project;
    if (!snapshotProjectCurrent(project)) {
        return false;
    }
    if (snapshotLevelBankOk(bank)) {
        return (level_snapshot_valid[bank - kSnapshotTapeBank] & (1u << slot)) != 0;
    }
    const u16 mask =
        bank == kSnapshotFilterBank ? filter_snapshot_valid[track] : synth_snapshot_valid[track];
    return (mask & (1u << slot)) != 0;
}
/// @brief Clear Pattern Modifiers.
void clearPatternModifiers()
{
    clearBarHold();
    clearDoubleState();
    clearSnapshotHolds();
    clearCustomSlotHold();
    shift_pad_held = 0;
    clearDeleteHold();
    clearSceneDelete();
    clearSceneEdit();
    cancelSceneLabel();
    scene_mod_held = 0;
    clearClearHold();
    clearUndoHold();
    pattern_copy_active = 0;
    pattern_copy_track = 0;
    pattern_copy_source = 0;
    pattern_copy_pad = kNoPad;
    custom_edit_held = 0;
}
/// @brief Clear Pattern Controls.
void clearPatternControls()
{
    clearPatternModifiers();
    clearMorphState();
    clearSnapshotTransition();
    clearRightViews();
    clearSeqPage();
    clearRightMode();
    clearSeqStockBridge();
    keys_track_manual = 0;
    keys_track_manual_stock = 0;
    keys_corner_popup_pending = 0;
    keys_corner_popup_page = 0;
    clearPerformancePad();
    clearArpLatches(true);
    scene_saved_during_hold = 0;
    scene_pad_held = 0xff;
    scene_pad_hold_pad = 0xff;
    scene_pad_appended = 0;
    scene_page_index = 0;
    session_down = 0;
    keys_page_layout = 0;
    keys_column8_page = kKeysColumn8Blank;
    keys_corner_page = kKeysCornerBars;
    keys_bend_up = 0;
    keys_bend_down = 0;
    drum_velocity_option = kDrumVelocityDefaultLevel;
}
/// @brief Clear Pad Holds.
void clearPadHolds()
{
    for (u32 i = 0; i < kPads; ++i) {
        suppress_pending[i] = 0;
        held_track[i] = kCurrentTrackPad;
        held_owner[i] = 0;
    }
    keys_bend_up = 0;
    keys_bend_down = 0;
    drum_velocity_option = kDrumVelocityDefaultLevel;
    clearSnapshotHolds();
    clearSnapshotTransition();
    clearRightViews();
    clearPerformancePad();
    clearBarHold();
    clearDoubleState();
    clearDeleteHold();
    clearSceneDelete();
    clearSceneEdit();
    cancelSceneLabel();
    scene_mod_held = 0;
    clearClearHold();
    clearUndoHold();
    clearSeqStepHold();
}
/// @brief Clear Drum Mute Saved.
void clearDrumMuteSaved()
{
    for (u32 track = 0; track < kKeysTracks; ++track) {
        drum_mute_saved_mask[track] = 0;
        for (u32 i = 0; i < kDrumNotes; ++i) {
            drum_mute_saved[track][i] = 0;
        }
    }
}

/// @brief Keys Bend Ramp.
/// @param now The now value.
void keysBendRamp(u32 now)
{
    if (!keys_bend_ticked) {
        keys_bend_ticked = true;
        keys_bend_last_tick = now;
        return;
    }
    u32 elapsed = now - keys_bend_last_tick;
    if (elapsed > 1000000u) {
        elapsed = 1000000u; // a long gap moves one second at most
    }
    keys_bend_last_tick = now;
    const u32 centUs = 1000000u / kPitchBendCentsPerSecond;
    keys_bend_carry += elapsed;
    const i32 step = static_cast<i32>(keys_bend_carry / centUs);
    keys_bend_carry %= centUs;
    if (!step) {
        return;
    }
    const i32 direction = (keys_bend_up ? 1 : 0) - (keys_bend_down ? 1 : 0);
    if (direction) {
        keys_bend_cents += direction * step;
        if (keys_bend_cents > kPitchBendRangeCents) {
            keys_bend_cents = kPitchBendRangeCents;
        }
        if (keys_bend_cents < -kPitchBendRangeCents) {
            keys_bend_cents = -kPitchBendRangeCents;
        }
    } else if (keys_bend_cents > step) {
        keys_bend_cents -= step;
    } else if (keys_bend_cents < -step) {
        keys_bend_cents += step;
    } else {
        keys_bend_cents = 0;
    }
}

/// @brief Apply Keys Bend.
/// @param nowUs Current time in microseconds.
void applyKeysBend(u32 nowUs)
{
    keysBendRamp(nowUs);
    const u32 track = current_track;
    if (keys_bend_track != kNoPad && keys_bend_track != track) {
        if (keys_bend_sent) {
            stock<void(u32, u32, i32, u32)>(kPitchBendContact)(kController, keys_bend_track, 0, 0);
        }
        keys_bend_sent = 0;
        keys_bend_track = kNoPad;
    }
    if (keys_bend_track == kNoPad) {
        keys_bend_track = static_cast<u8>(track);
    }
    const i32 pressure = keys_bend_cents * kPitchBendFullPressure / kPitchBendRangeCents;
    if (pressure == keys_bend_sent) {
        if (!pressure || nowUs - keys_bend_last_send < kPitchBendHoldEveryUs) {
            return;
        }
    } else if (nowUs - keys_bend_last_send < kPitchBendSendEveryUs) {
        return;
    }
    keys_bend_sent = pressure;
    keys_bend_last_send = nowUs;
    stock<void(u32, u32, i32, u32)>(kPitchBendContact)(kController, track, pressure, 0);
}

/// @brief Release Keys Bend Now.
void releaseKeysBendNow()
{
    keys_bend_up = 0;
    keys_bend_down = 0;
    if (keys_bend_track != kNoPad && keys_bend_sent) {
        stock<void(u32, u32, i32, u32)>(kPitchBendContact)(kController, keys_bend_track, 0, 0);
    }
    keys_bend_track = kNoPad;
    keys_bend_sent = 0;
    keys_bend_cents = 0;
    keys_bend_carry = 0;
    keys_bend_ticked = false;
    keys_bend_last_tick = 0;
    keys_bend_last_send = 0;
}

void clearProKeyQueue();
/// @brief Reset Launchpad State.
void resetLaunchpadState()
{
    releaseKeysBendNow();
    endFaderModes();
    releaseHeldNotes();
    clearArpLatches(true);
    clearPadHolds();
    clearPatternControls();
    clearSnapshotMemory();
    clearSceneColours();
    scene_colour_project = 0;
    scene_colour_generation = 0;
    clearDrumMuteSaved();
    drum_mute_project = 0;
    drum_mute_generation = 0;
    for (u32 i = 0; i < kKeysTracks; ++i) {
        seq_last_note[i] = 0;
    }
    for (u32 i = 0; i < kSeqOffEntries; ++i) {
        seq_off_cache[i].valid = 0;
    }
    seq_off_next = 0;
    clearProKeyQueue();
    clearSeqPage();
    clearRightMode();
    clearSeqStockBridge();
    keys_track_manual = 0;
    keys_track_manual_stock = 0;
    keys_corner_popup_pending = 0;
    scene_held = 0;
    active_pattern_valid = 0;
    active_pattern_track = 0;
    active_pattern_index = 0;
    active_pattern_project = 0;
    current_page = 0;
    current_bank = 0;
    keys_velocity_level = kKeysVelocityDefaultRow;
    drum_velocity_option = kDrumVelocityDefaultLevel;
    brain_track_mask = 0xff;
    launchpad_pro = 0;
    clearProKeyQueue();
    for (u32 i = 0; i < kKeysTracks; ++i) {
        key_octaves[i] = static_cast<i8>(defaultKeyOctave(i));
    }
    fx_fader_bank = 0;
    const u32 track = byte(OPXY_STOCK(840a0534));
    stock_track_seen = static_cast<u8>(track < pattern_cc::kTracks ? track : 0xff);
    if (track < kKeysTracks) {
        current_track = static_cast<u8>(track);
    }
    applyDefaultKeysLayout();
}

/// Custom scale slot release: a release before the long press recalls the saved
/// scale (if the slot is filled); an armed save or delete slot keeps flashing
/// after release. Shift + tap still recalls.
/// @param pad Pad identifier or index.
void releaseCustomSlotPress(u32 pad)
{
    if (custom_delete_press_pad == pad) {
        const u32 slot = custom_delete_press_slot;
        custom_delete_press_pad = 0xff;
        custom_delete_press_slot = 0;
        custom_delete_press_us = 0;
        if (pattern_cc::customScaleSlot(slot)) {
            queueAction(ActionRecallCustomSlot, static_cast<u8>(slot));
        }
        return;
    }
    if (custom_slot_press_pad != pad) {
        return;
    }
    const u32 slot = custom_slot_press_slot;
    custom_slot_press_pad = 0xff;
    custom_slot_press_slot = 0;
    custom_slot_press_us = 0;
    if (pattern_cc::customScaleSlot(slot)) {
        queueAction(ActionRecallCustomSlot, static_cast<u8>(slot));
    }
}
/// @brief Refresh Custom Slot.
/// @param nowUs Current time in microseconds.
void refreshCustomSlot(u32 nowUs)
{
    if (custom_slot_press_pad != 0xff && holdTimePassed(nowUs, custom_slot_press_us)) {
        custom_slot_armed_pad = custom_slot_press_pad;
        custom_slot_armed_slot = custom_slot_press_slot;
        custom_slot_press_pad = 0xff;
        custom_slot_press_slot = 0;
        custom_slot_press_us = 0;
    }
    if (custom_delete_press_pad != 0xff && holdTimePassed(nowUs, custom_delete_press_us)) {
        custom_delete_armed_pad = custom_delete_press_pad;
        custom_delete_armed_slot = custom_delete_press_slot;
        custom_delete_press_pad = 0xff;
        custom_delete_press_slot = 0;
        custom_delete_press_us = 0;
    }
}

/// A User settings pad press (MIDI task): queue the change for settings_poll().
/// @param column Pad column (0 to 8).
/// @param rowUp Pad row counted from the bottom (0 to 8).
void settingsPad(u32 column, u32 rowUp)
{
    const u32 pad = rowUp * 8u + column;
    u32 value = 0;
    u32 slot = 0;
    // A flashing slot saves the current custom scale on its second press;
    // any other pad cancels the save and does nothing else.
    if (custom_slot_armed_pad != 0xff) {
        const bool same = custom_slot_armed_pad == pad &&
                          settingsCustomSlotCell(column, rowUp, slot) &&
                          slot == custom_slot_armed_slot;
        clearCustomSlotHold();
        if (same) {
            queueAction(ActionSaveCustomSlot, static_cast<u8>(slot));
        }
        return;
    }
    // A red flashing slot deletes its custom scale on its second press;
    // any other pad cancels the delete and does nothing else.
    if (custom_delete_armed_pad != 0xff) {
        const bool same = custom_delete_armed_pad == pad &&
                          settingsCustomSlotCell(column, rowUp, slot) &&
                          slot == custom_delete_armed_slot;
        clearCustomSlotHold();
        if (same) {
            queueAction(ActionDeleteCustomSlot, static_cast<u8>(slot));
        }
        return;
    }
    if (custom_slot_press_pad != 0xff && custom_slot_press_pad != pad) {
        custom_slot_press_pad = 0xff;
        custom_slot_press_slot = 0;
        custom_slot_press_us = 0;
    }
    if (custom_delete_press_pad != 0xff && custom_delete_press_pad != pad) {
        custom_delete_press_pad = 0xff;
        custom_delete_press_slot = 0;
        custom_delete_press_us = 0;
    }
    if (settingsCustomCell(column, rowUp)) {
        custom_edit_held = 1;
        queueAction(ActionScale, static_cast<u8>(pattern_cc::ScaleCustom));
        return;
    }
    if (custom_edit_held) {
        u32 pitch = 0;
        if (settingsRootCell(column, rowUp, pitch)) {
            const u32 root = pattern_cc::rootNote();
            const u32 offset = (pitch + 12u - root) % 12u;
            if (offset != 0) {
                queueAction(ActionToggleNote, static_cast<u8>(offset));
            }
        }
        return;
    }
    if (settingsCustomSlotCell(column, rowUp, slot)) {
        if (shift_pad_held && pattern_cc::customScaleSlot(slot)) {
            custom_delete_press_pad = static_cast<u8>(pad);
            custom_delete_press_slot = static_cast<u8>(slot);
            custom_delete_press_us = clock_us;
        } else {
            custom_slot_press_pad = static_cast<u8>(pad);
            custom_slot_press_slot = static_cast<u8>(slot);
            custom_slot_press_us = clock_us;
        }
        return;
    }
    if (settingsRootCell(column, rowUp, value)) {
        queueAction(ActionRoot, static_cast<u8>(value));
    } else if (settingsBrainCell(column, rowUp)) {
        queueAction(ActionBrain, 0);
    } else if (settingsScaleCell(column, rowUp, value)) {
        queueAction(ActionScale, static_cast<u8>(value));
    } else if (settingsQuantCell(column, rowUp)) {
        queueAction(ActionQuant, 0);
    } else if (settingsNewPatternLengthCell(column, rowUp)) {
        queueAction(ActionNewPatternLength, 0);
    } else if (settingsSceneQuantCell(column, rowUp)) {
        queueAction(ActionSceneQuant, 0);
    } else if (settingsSceneOrderCell(column, rowUp)) {
        queueAction(ActionSceneOrder, 0);
    } else if (settingsLongPressCell(column, rowUp)) {
        queueAction(ActionLongPress, 0);
    } else if (settingsAutoCaptureCell(column, rowUp)) {
        queueAction(ActionAutoCapture, 0);
    } else if (settingsTrack11Cell(column, rowUp)) {
        queueAction(ActionTrack11Mode, 0);
    }
}

/// User settings pad LEDs: bit 1 marks the selected pad, role bits tell the
/// extension how to colour the other pads.
/// @param role The role value.
/// @param selected The selected value.
/// @return Result of the operation.
u32 settingsState(u32 role, bool selected)
{
    return 1u | role | (selected ? 2u : 0u);
}

/// @brief Settings Key State.
/// @param column Pad column (0 to 8).
/// @param rowUp Pad row counted from the bottom (0 to 8).
/// @return Result of the operation.
u32 settingsKeyState(u32 column, u32 rowUp)
{
    const bool brain = pattern_cc::brain();
    u32 value = 0;
    const u32 root = pattern_cc::rootNote();
    if (custom_edit_held && settingsRootCell(column, rowUp, value)) {
        const u32 offset = (value + 12u - root) % 12u;
        const bool on = offset == 0 || (pattern_cc::customMask() & (1u << offset)) != 0;
        u32 state = 1u | (rowUp == 6 ? kLedWhiteKey : kLedBlackKey) | kLedCustomEdit;
        if (value == root) {
            state |= 2u;
        }
        if (!on) {
            state |= kLedCustomOff;
        }
        return state;
    }
    if (settingsRootCell(column, rowUp, value)) {
        u32 state =
            settingsState(rowUp == 6 ? kLedWhiteKey : kLedBlackKey, !brain && root == value);
        const SettingsScale selectedScale = settingsScale();
        if (selectedScale.limited && !pitchInMask(value, selectedScale.root, selectedScale.mask)) {
            state |= kLedOutOfScale;
        }
        return state;
    }
    if (settingsBrainCell(column, rowUp)) {
        return settingsState(kLedBrain, brain);
    }
    if (settingsCustomCell(column, rowUp)) {
        return settingsState(kLedScale, !brain && pattern_cc::scale() == pattern_cc::ScaleCustom);
    }
    if (settingsCustomSlotCell(column, rowUp, value)) {
        const u32 slotMask = pattern_cc::customScaleSlot(value);
        const u32 pad = rowUp * 8u + column;
        u32 state = 1u | kLedCustomSlot;
        if (custom_slot_armed_pad == static_cast<u8>(pad)) {
            state |= 4u;
        } else if (custom_delete_armed_pad == static_cast<u8>(pad)) {
            state |= 16u;
        } else if (!slotMask) {
            state |= kLedCustomOff;
        } else if (!brain && pattern_cc::scale() == pattern_cc::ScaleCustom &&
                   pattern_cc::customMask() == slotMask) {
            state |= 2u;
        }
        return state;
    }
    if (settingsScaleCell(column, rowUp, value)) {
        return settingsState(kLedScale, !brain && pattern_cc::scale() == value);
    }
    if (settingsQuantCell(column, rowUp)) {
        return settingsState(kLedQuant, pattern_cc::quantization() != pattern_cc::QuantOff);
    }
    if (settingsNewPatternLengthCell(column, rowUp)) {
        const u32 bars = pattern_cc::newPatternLength();
        return 1u | kLedNewPatternLength | ((bars - 1u) << 1);
    }
    if (settingsSceneQuantCell(column, rowUp)) {
        return settingsState(kLedSceneQuant,
                             pattern_cc::sceneQuantization() != pattern_cc::QuantOff);
    }
    if (settingsSceneOrderCell(column, rowUp)) {
        return settingsState(kLedSceneOrder, pattern_cc::sceneOrder() != 0);
    }
    if (settingsLongPressCell(column, rowUp)) {
        const u32 choice = pattern_cc::longPress();
        return 1u | kLedLongPress | ((choice & 3u) << 1);
    }
    if (settingsAutoCaptureCell(column, rowUp)) {
        return settingsState(kLedQuant, pattern_cc::autoCapture());
    }
    if (settingsTrack11Cell(column, rowUp)) {
        return 1u | kLedKeyMode | 16u |
               (pattern_cc::track11Mode() == pattern_cc::Track11ModeDrums ? 2u : 0u);
    }
    return 0;
}

/// Slot a four-byte record's stock channel: flag bit 0 selects the selected
/// track, otherwise the status low nibble.
/// @param record Record address or identifier.
/// @return Result of the operation.
u32 stockChannel(const u8* record)
{
    if (!record) {
        return 0;
    }
    if (record[0x11] & 1) {
        return byte(OPXY_STOCK(840a0534));
    }
    return record[0] & 0x0fu;
}

/// @brief Pad Index.
/// @param column Pad column (0 to 8).
/// @param rowUp Pad row counted from the bottom (0 to 8).
/// @return Result of the operation.
u32 padIndex(u32 column, u32 rowUp)
{
    return rowUp * 8u + column;
}
} // namespace

namespace {
/// @brief Drum Engine.
/// @param engine The engine value.
/// @return Result of the operation.
bool drumEngine(u32 engine)
{
    // Stock's drum predicate (8d5b79f0) is true for its drum sampler (3) and
    // Drumline/drum synth (4) engine IDs. Check the two stock drum engines
    // directly too, so Drumline always counts even if the drums hook is absent.
    return engine == 3u || engine == 4u || stock<u32(u32)>(OPXY_STOCK(8d5b79f0))(engine) != 0;
}
} // namespace

bool drumTrack()
{
    if (current_track == kRegularKeysTrack11) {
        return pattern_cc::track11Mode() == pattern_cc::Track11ModeDrums;
    }
    return drumEngine(track_engine(current_track));
}

namespace {
/// Instrument Keys tracks start on the hybrid keys page. A track whose machine
/// is named loopview uses this normal Keys view too; a dedicated loopview layout
/// is not implemented.
/// @return Result of the operation.
bool hybridKeysLayout()
{
    return current_mode == kModeKeys && !drumTrack() && !customKeysTrack(current_track);
}
/// @brief Apply Default Keys Layout.
void applyDefaultKeysLayout()
{
    keys_page_layout = hybridKeysLayout() ? 1 : 0;
}
} // namespace

namespace {
/// A sample drum key has a sample when stock's pad record exists and either
/// its frame count word (+0) is positive or its sample path (+0x20, 96 bytes)
/// is non-empty. A fresh project can hold the path before stock fills in the
/// frame count, so the path is the more reliable test. Drumline (4) and owned
/// synthesis drum kits have no per-key sample: all 24 pads stay available.
/// @param track Track index (0 to 15).
/// @param note MIDI note number.
/// @return Result of the operation.
bool drumNoteHasSample(u32 track, u32 note)
{
    const u32 engine = track_engine(track);
    if (engine != 3u && drumEngine(engine)) {
        return true;
    }
    const unsigned char* record = static_cast<const unsigned char*>(pad_region(track, note));
    if (!record) {
        return false;
    }
    if (static_cast<i32>(pad_word(record, pad_record::kFrames)) > 0) {
        return true;
    }
    const char* path = reinterpret_cast<const char*>(record + 0x20);
    for (u32 i = 0; i < 96u; ++i) {
        if (path[i] != '\0') {
            return true;
        }
    }
    return false;
}
/// Pattern record layout (docs/abi-1.2.1.md): track blocks hold 16 records of
/// 0x53f4 bytes; each record's note list starts at +0x457c, its step locks at
/// +0x258 (42 halfwords a step, 0x54 bytes, 128 steps), its 64-bit step masks at
/// +0x2c58, the mask union at +0x3058 and the slide byte at +0x3060.
const u32 kMutePatternsOffset = 0xd7c;
/// @brief K Mute Track Bytes.
const u32 kMuteTrackBytes = 0x53f44;
/// @brief K Mute Pattern Bytes.
const u32 kMutePatternBytes = 0x53f4;
/// @brief K Mute Notes Offset.
const u32 kMuteNotesOffset = 0x457c;
/// @brief K Record Edited Flag.
const u32 kRecordEditedFlag = 0x14;
/// @brief K Record Edited Bit.
const u32 kRecordEditedBit = 8;
/// @brief K Record Edit Page Mask.
const u32 kRecordEditPageMask = 7;
/// @brief K Record Locks.
const u32 kRecordLocks = 0x258;
/// @brief K Record Lock Step Bytes.
const u32 kRecordLockStepBytes = 0x54;
/// @brief K Record Lock Steps.
const u32 kRecordLockSteps = 128;
/// @brief K Record Masks.
const u32 kRecordMasks = 0x2c58;
/// @brief K Record Mask Bytes.
const u32 kRecordMaskBytes = 8;
/// @brief K Record Mask Union.
const u32 kRecordMaskUnion = 0x3058;
/// @brief K Record Slide.
const u32 kRecordSlide = 0x3060;

/// Sign-extend stock's per-key level byte without relying on the signedness of char.
/// @param value Value to apply.
/// @return Result of the operation.
i32 signedLevel(u8 value)
{
    return value < 0x80u ? static_cast<i32>(value) : static_cast<i32>(value) - 0x100;
}
/// Stock's signed per-key level byte for one drum note, or 0 dB when the key
/// has no pad record.
/// @param track Track index (0 to 15).
/// @param note MIDI note number.
/// @return Result of the operation.
i32 drumNoteLevel(u32 track, u32 note)
{
    const unsigned char* record = static_cast<const unsigned char*>(pad_region(track, note));
    return record ? signedLevel(record[kPadLevel]) : 0;
}
/// Write one drum pad's saved level byte and publish it, mirroring stock's own
/// per-key editor (8d4d5f18) and dirty marker (8d585ee8).
/// @param track Track index (0 to 15).
/// @param note MIDI note number.
/// @param db The db value.
void writeDrumLevel(u32 track, u32 note, i32 db)
{
    unsigned char* record = static_cast<unsigned char*>(pad_region(track, note));
    if (!record) {
        return;
    }
    const i32 current = signedLevel(record[kPadLevel]);
    if (current == db) {
        return;
    }
    record[kPadLevel] = static_cast<unsigned char>(static_cast<signed char>(db));
    stock<void()>(kProjectDirty)();
    stock<void(u32)>(kPublishPad)(note);
}
/// Hold the red mute pad and tap a drum pad: an unmuted pad saves its level and
/// goes to off/muted; a muted pad returns to the saved level (0 dB if none).
/// @param track Track index (0 to 15).
/// @param note MIDI note number.
void toggleDrumMute(u32 track, u32 note)
{
    if (track >= kKeysTracks || note < kDrumFirstNote || note >= kDrumFirstNote + kDrumNotes) {
        return;
    }
    const u32 project = word(kProject);
    const u32 generation = word(kProjectGeneration);
    if (project != drum_mute_project || generation != drum_mute_generation) {
        clearDrumMuteSaved();
        drum_mute_project = project;
        drum_mute_generation = generation;
    }
    const unsigned char* record = static_cast<const unsigned char*>(pad_region(track, note));
    if (!record) {
        return;
    }
    const u32 index = note - kDrumFirstNote;
    const u32 bit = 1u << index;
    const i32 current = signedLevel(record[kPadLevel]);
    if (volumeMuted(current)) {
        i32 restore = 0;
        if (drum_mute_saved_mask[track] & bit) {
            restore = signedLevel(static_cast<u8>(drum_mute_saved[track][index]));
        }
        writeDrumLevel(track, note, restore);
        drum_mute_saved_mask[track] &= ~bit;
    } else {
        drum_mute_saved[track][index] = static_cast<i8>(current);
        drum_mute_saved_mask[track] |= bit;
        writeDrumLevel(track, note, kVolumeMutedDb);
    }
}
} // namespace

bool enabled()
{
    return pattern_cc::enabled();
}

namespace {
/// @brief Loaded Project.
/// @param project Project record address.
/// @return Result of the operation.
bool loadedProject(u32& project)
{
    project = word(kProject);
    return project && !word(kProject + 4);
}
/// @brief Scene Live.
/// @param project Project record address.
/// @param live The live value.
/// @return Result of the operation.
bool sceneLive(u32 project, u32& live)
{
    const u32 scene = byte(project + kSceneByte);
    if (scene >= kScenes) {
        return false;
    }
    live = project + kSceneOffset + scene * kSceneBytes;
    return true;
}
/// @brief Set Active Pattern.
/// @param track Track index (0 to 15).
/// @param pattern Pattern index (0 to 15).
void setActivePattern(u32 track, u32 pattern)
{
    if (track >= pattern_cc::kTracks || pattern >= pattern_cc::kPatterns) {
        return;
    }
    const u32 active = track * 16u + pattern + 1u;
    if (bar_hold_pad != kNoPad && bar_hold_active != active) {
        clearBarHold();
    }
    if ((double_press_pad != kNoPad || double_armed_pad != kNoPad) &&
        double_press_active != active && double_armed_active != active) {
        clearDoubleState();
    }
    active_pattern_track = static_cast<u8>(track);
    active_pattern_index = static_cast<u8>(pattern);
    active_pattern_project = word(kProject);
    active_pattern_valid = 1;
}
/// Stock's player object table: each track's player object pointer, or null;
/// the object's method table has all-notes-off at entry 10 (+0x28).
OPXY_STOCK_AT(kPlayerObjects, 84efc768);
/// @brief Arp On.
/// @param track Track index (0 to 15).
/// @return Result of the operation.
bool arpOn(u32 track)
{
    return track < kKeysTracks && stock<u32(u32)>(kPlayerOn)(track) != 0;
}
/// @brief Arp Hold On.
/// @param track Track index (0 to 15).
/// @return Result of the operation.
bool arpHoldOn(u32 track)
{
    if (track >= kKeysTracks) {
        return false;
    }
    const i32* params = stock<const i32*(u32)>(kPlayerParams)(track);
    return params && params[3] != 0;
}
/// Stop the track player's sounding notes through its method table's
/// all-notes-off. Turning the arpeggiator off while a held note still triggers
/// it otherwise leaves that note sounding until the arpeggiator is turned back
/// on and another note is pressed and released.
/// @param track Track index (0 to 15).
void stopArpPlayer(u32 track)
{
    if (track >= kKeysTracks) {
        return;
    }
    void* object = *at<void*>(kPlayerObjects + static_cast<Address>(track) * 4u);
    if (!object) {
        return;
    }
    const void* const* vtable = *reinterpret_cast<const void* const* const*>(object);
    if (!vtable || !vtable[10]) {
        return;
    }
    union {
        const void* raw;
        void (*call)(void*);
    } entry{};
    entry.raw = vtable[10];
    entry.call(object);
}
/// Hybrid Keys arpeggiator button: turn the track's player on or off. Turning
/// it off stops the player's sounding notes first. Turning it on when the track
/// player is not already an arpeggiator selects type 2, rebuilds the player
/// object and writes stock's default arpeggio parameters. The arpeggiator
/// controls always follow the Launchpad Keys track, never stock's selected
/// (XY active) track.
void toggleHybridArp()
{
    const u32 track = keysTrack();
    if (track >= kKeysTracks) {
        return;
    }
    if (arpOn(track)) {
        arpLatchClearTrack(track, false);
        stopArpPlayer(track);
        stock<void(u32, u32)>(kSetPlayerOn)(track, 0);
        return;
    }
    arpLatchClearTrack(track, false);
    const u32 type = stock<u32(u32)>(kPlayerType)(track);
    if (type != kArpPlayerType) {
        stock<void(u32, u32)>(kSetPlayerType)(track, kArpPlayerType);
        stock<void(u32, u32, u32)>(kPlayerRebuild)(track, kArpPlayerType, 0);
        for (u32 slot = 0; slot < 8; ++slot) {
            const i32 word = (slot == 0 || slot == 4) ? static_cast<i32>(8000u << 16) : 0;
            stock<void(u32, u32, i32)>(kSetPlayerParam)(track, slot, word);
        }
    } else {
        stock<void(u32)>(kPlayerEnsure)(track);
    }
    stock<void(u32, u32)>(kSetPlayerOn)(track, 1);
}
/// Arpeggiator hold latch. A Launchpad key released while hold is on stays in
/// the stock arpeggiator key list: suppress its stock release and remember the
/// note. This also latches notes that were already playing when hold was
/// turned on. Turning hold off sends stock's player note-off for latched notes
/// that are not physically held, so they stop without pressing them again.
/// @param track Track index (0 to 15).
/// @param sendOffs The send offs value.
/// @param unheldOnly The unheld only value.
void arpLatchClear(u32 track, bool sendOffs, bool unheldOnly)
{
    if (track >= kKeysTracks) {
        return;
    }
    const bool on = arpOn(track);
    for (u32 wordIndex = 0; wordIndex < 4; ++wordIndex) {
        const u32 bits = arp_latch[track][wordIndex];
        if (bits && sendOffs && on) {
            for (u32 bit = 0; bit < 32; ++bit) {
                if (!(bits & (1u << bit))) {
                    continue;
                }
                const u32 note = wordIndex * 32u + bit;
                if (!unheldOnly || !heldOnTrack(track, note)) {
                    stock<void(u32, u32)>(kPlayerNoteOff)(track, note);
                }
            }
        }
        arp_latch[track][wordIndex] = 0;
    }
}
/// @brief Arp Latch Clear Track.
/// @param track Track index (0 to 15).
/// @param sendOffs The send offs value.
void arpLatchClearTrack(u32 track, bool sendOffs)
{
    arpLatchClear(track, sendOffs, false);
}
/// @brief Arp Latch Release Unheld.
/// @param track Track index (0 to 15).
void arpLatchReleaseUnheld(u32 track)
{
    arpLatchClear(track, true, true);
}
/// @brief Arp Hold Active.
/// @param track Track index (0 to 15).
/// @return Result of the operation.
bool arpHoldActive(u32 track)
{
    return track < kKeysTracks && arpOn(track) &&
           stock<u32(u32)>(kPlayerType)(track) == kArpPlayerType && arpHoldOn(track);
}
/// @brief Arp Capture Release.
/// @param track Track index (0 to 15).
/// @param note MIDI note number.
/// @return Result of the operation.
bool arpCaptureRelease(u32 track, u32 note)
{
    if (note >= 128u || !arpHoldActive(track)) {
        return false;
    }
    arp_latch[track][note >> 5] |= 1u << (note & 31u);
    return true;
}
/// Hold pad: toggle arpeggiator parameter word 3 between off (0) and on
/// (0x7fffffff), stock's hold toggle values, while the arpeggiator is on.
void toggleHybridArpHold()
{
    const u32 track = keysTrack();
    if (track >= kKeysTracks || !arpOn(track)) {
        return;
    }
    const i32* params = stock<const i32*(u32)>(kPlayerParams)(track);
    if (!params) {
        return;
    }
    const bool on = params[3] != 0;
    stock<void(u32, u32, i32)>(kSetPlayerParam)(track, 3, on ? 0 : kArpHoldOn);
    if (on) {
        arpLatchReleaseUnheld(track);
    }
}
/// Step controls: slot 0 rate (9 choices), slot 1 type (6 choices), slot 2
/// octaves (4 choices), up or down one choice with wrap, while the arpeggiator
/// is on.
/// @param slot Slot number.
/// @param up The up value.
void stepHybridArpOption(u32 slot, bool up)
{
    const u32 track = keysTrack();
    if (track >= kKeysTracks || slot > 2 || !arpOn(track)) {
        return;
    }
    const i32* params = stock<const i32*(u32)>(kPlayerParams)(track);
    if (!params) {
        return;
    }
    const u32 choices = slot == 0   ? kArpSpeedChoices
                        : slot == 1 ? kArpPatternChoices
                                    : kArpRangeChoices;
    const u32 current = arpOptionIndex(params[slot], choices);
    const u32 next = arpStepIndex(current, choices, up);
    stock<void(u32, u32, i32)>(kSetPlayerParam)(track, slot, arpOptionWord(next, choices));
}
/// @brief Track Pattern Value.
/// @param track Track index (0 to 15).
/// @return Result of the operation.
u32 trackPatternValue(u32 track)
{
    u32 project;
    u32 live;
    if (track >= pattern_cc::kTracks || !loadedProject(project) || !sceneLive(project, live)) {
        return 0;
    }
    const u32 pattern = byte(live + track);
    if (pattern >= pattern_cc::kPatterns || pattern >= pattern_cc::patternCount(track)) {
        return 0;
    }
    return track * 16u + pattern + 1u;
}
/// @brief Active Pattern Value.
/// @return Result of the operation.
u32 activePatternValue()
{
    u32 project;
    if (!loadedProject(project)) {
        return 0;
    }
    if (active_pattern_valid && active_pattern_project == project &&
        active_pattern_track < pattern_cc::kTracks) {
        const u32 track = active_pattern_track;
        if (active_pattern_index < pattern_cc::patternCount(track)) {
            return track * 16u + active_pattern_index + 1u;
        }
    }
    return trackPatternValue(byte(OPXY_STOCK(840a0534)));
}
/// Stock's single-track undo is available when the active track's current
/// pattern matches the snapshot identity and the undo is not spent (redo state).
/// @param track Track index (0 to 15).
/// @return Result of the operation.
bool undoAvailable(u32 track)
{
    if (track >= kKeysTracks) {
        return false;
    }
    const u32 active = trackPatternValue(track);
    if (!active) {
        return false;
    }
    const u32 index = active - 1u;
    if (index / 16u != track) {
        return false;
    }
    if (word(kUndoIdentityTrack) != track) {
        return false;
    }
    if (word(kUndoIdentityPattern) != index % 16u) {
        return false;
    }
    return byte(kUndoSpent) == 0;
}
/// @brief Apply Pattern Undo.
/// @param track Track index (0 to 15).
void applyPatternUndo(u32 track)
{
    if (!undoAvailable(track)) {
        return;
    }
    if (stock<u32(u32)>(kPatternUndo)(kController) != 1u) {
        return;
    }
    stock<void()>(kProjectDirty)();
    stock<void(u32)>(kRefreshTrack)(track);
    stock<void(u32, u32)>(kPublishTrack)(kController, track);
}
/// Clear notes deletes the active Keys-track pattern's notes and keeps its
/// parameter locks; Clear parameters zeroes its step locks, masks, union, slide
/// and the lock-derived automation lists, and keeps its notes.
/// @return Result of the operation.
bool clearActivePatternNotes()
{
    const u32 active = trackPatternValue(current_track);
    u32 project;
    if (!active || !loadedProject(project)) {
        return false;
    }
    const u32 index = active - 1u;
    const u32 track = index / 16u;
    const u32 pattern = index % 16u;
    const u32 record =
        project + kMutePatternsOffset + track * kMuteTrackBytes + pattern * kMutePatternBytes;
    notes::Container& list = *at<notes::Container>(record + kMuteNotesOffset);
    if (!notes::clear(list)) {
        return false;
    }
    *at<u8>(record + kRecordEditedFlag) &= static_cast<u8>(~kRecordEditedBit);
    stock<void(u32)>(kClearUndo)(kController);
    stock<void()>(kProjectDirty)();
    stock<void(u32)>(kRefreshTrack)(track);
    stock<void(u32, u32)>(kPublishTrack)(kController, track);
    return true;
}
/// @brief Clear Active Pattern Params.
/// @return Result of the operation.
bool clearActivePatternParams()
{
    const u32 active = trackPatternValue(current_track);
    u32 project;
    if (!active || !loadedProject(project)) {
        return false;
    }
    const u32 index = active - 1u;
    const u32 track = index / 16u;
    const u32 pattern = index % 16u;
    const u32 record =
        project + kMutePatternsOffset + track * kMuteTrackBytes + pattern * kMutePatternBytes;
    u8* values = at<u8>(record + kRecordLocks);
    for (u32 i = 0; i < kRecordLockSteps * kRecordLockStepBytes; ++i) {
        values[i] = 0;
    }
    u8* masks = at<u8>(record + kRecordMasks);
    for (u32 i = 0; i < kRecordLockSteps * kRecordMaskBytes; ++i) {
        masks[i] = 0;
    }
    u8* unionMask = at<u8>(record + kRecordMaskUnion);
    for (u32 i = 0; i < kRecordMaskBytes; ++i) {
        unionMask[i] = 0;
    }
    *at<u8>(record + kRecordSlide) = 0;
    // Stock's clear locks also resets the four lock-derived automation lists
    // (their count words are at record +0x4f04, +0x5108, +0x530c and +0x5390)
    // and clears the undo identities. Without the list reset, playback keeps
    // applying the old parameter locks after a clear.
    stock<void(u32)>(kResetPatternAutomation)(record);
    stock<void(u32)>(kClearUndo)(kController);
    stock<void()>(kProjectDirty)();
    stock<void(u32)>(kRefreshTrack)(track);
    stock<void(u32, u32)>(kPublishTrack)(kController, track);
    return true;
}
/// @brief Apply Clear Hold.
/// @param which The which value.
/// @param project Project record address.
/// @param generation Project generation counter.
void applyClearHold(u8 which, u32 project, u32 generation)
{
    if (!projectGenerationMatches(project, generation)) {
        return;
    }
    if (which == 1) {
        clearActivePatternNotes();
    } else if (which == 2) {
        clearActivePatternParams();
    }
}
/// First press starts tracking the long press hold; when the hold arms, the pad
/// pulses and stays armed after release. Pressing the same Clear pad again
/// applies the clear; pressing the other Clear pad cancels it (and starts a new
/// hold for the pressed pad).
/// @param pad Pad identifier or index.
/// @param which The which value.
void startClearHold(u32 pad, u32 which)
{
    u32 project;
    if (!loadedProject(project)) {
        return;
    }
    if (clear_hold_armed) {
        const u8 armedWhich = clear_hold_which;
        const u32 armedProject = clear_hold_project;
        const u32 armedGeneration = clear_hold_generation;
        const bool same = armedWhich == which;
        clearClearHold();
        if (same) {
            applyClearHold(armedWhich, armedProject, armedGeneration);
            return;
        }
    }
    clear_hold_pad = static_cast<u8>(pad);
    clear_hold_which = static_cast<u8>(which);
    clear_hold_armed = 0;
    clear_hold_press_us = clock_us;
    clear_hold_project = project;
    clear_hold_generation = word(kProjectGeneration);
}
/// @brief Release Clear Hold.
/// @param pad Pad identifier or index.
void releaseClearHold(u8 pad)
{
    if (clear_hold_pad != pad || clear_hold_armed) {
        return;
    }
    clearClearHold();
}
/// Double: a repeated press while armed confirms; pressing any other pad or
/// button cancels. The armed action doubles the active pattern when its loop
/// is 4 bars or less.
/// @param active Whether the item is active.
/// @param project Project record address.
/// @param generation Project generation counter.
void applyDouble(u32 active, u32 project, u32 generation)
{
    if (!projectGenerationMatches(project, generation)) {
        return;
    }
    const u32 current = trackPatternValue(current_track);
    if (!active || active != current) {
        return;
    }
    const u32 index = active - 1u;
    const u32 track = index / 16u;
    const u32 pattern = index % 16u;
    pattern_cc::queueDouble(track, pattern);
}
/// @brief Start Double Press.
/// @param pad Pad identifier or index.
void startDoublePress(u32 pad)
{
    if (double_armed_pad != 0xff) {
        const u8 armed = double_armed_pad;
        const u32 active = double_armed_active;
        const u32 project = double_armed_project;
        const u32 generation = double_armed_generation;
        clearDoubleState();
        if (armed == pad) {
            applyDouble(active, project, generation);
        }
        return;
    }
    if (double_press_pad == pad) {
        return;
    }
    u32 project;
    const u32 active = trackPatternValue(current_track);
    if (!loadedProject(project) || !active) {
        return;
    }
    const u32 index = active - 1u;
    const u32 bars = pattern_cc::patternBars(index / 16u, index % 16u);
    if (!bars || bars > 4u) {
        return;
    }
    clearDoubleState();
    double_press_pad = static_cast<u8>(pad);
    double_press_active = active;
    double_press_us = clock_us;
    double_press_project = project;
    double_press_generation = word(kProjectGeneration);
}
/// @brief Release Double Press.
/// @param pad Pad identifier or index.
void releaseDoublePress(u8 pad)
{
    if (double_press_pad == pad) {
        clearDoublePress();
    }
}
/// @brief Start Bar Hold.
/// @param pad Pad identifier or index.
/// @param bar The bar value.
void startBarHold(u32 pad, u32 bar)
{
    const u32 active = trackPatternValue(current_track);
    if (!active) {
        return;
    }
    if (bar_hold_pad == pad && bar_hold_active == active) {
        return;
    }
    clearBarHold();
    u32 project;
    if (!loadedProject(project)) {
        return;
    }
    bar_hold_pad = static_cast<u8>(pad);
    bar_hold_bar = static_cast<u8>(bar);
    bar_hold_active = active;
    bar_hold_us = clock_us;
    bar_hold_project = project;
    bar_hold_generation = word(kProjectGeneration);
}
/// @brief Release Bar Hold.
/// @param pad Pad identifier or index.
void releaseBarHold(u8 pad)
{
    if (bar_hold_pad == pad) {
        clearBarHold();
    }
}
/// @brief Start Undo Hold.
/// @param pad Pad identifier or index.
void startUndoHold(u32 pad)
{
    u32 project;
    if (!loadedProject(project) || !undoAvailable(current_track)) {
        return;
    }
    clearUndoHold();
    undo_hold_pad = static_cast<u8>(pad);
    undo_hold_armed = 0;
    undo_hold_press_us = clock_us;
    undo_hold_project = project;
    undo_hold_generation = word(kProjectGeneration);
    undo_hold_track = current_track;
}
/// @brief Release Undo Hold.
/// @param pad Pad identifier or index.
void releaseUndoHold(u8 pad)
{
    if (undo_hold_pad != pad) {
        return;
    }
    const bool armed = undo_hold_armed != 0;
    const u32 project = undo_hold_project;
    const u32 generation = undo_hold_generation;
    const u32 track = undo_hold_track;
    clearUndoHold();
    if (!armed || track != current_track) {
        return;
    }
    if (!projectGenerationMatches(project, generation)) {
        return;
    }
    applyPatternUndo(track);
}
/// @brief Snapshot Level Param.
/// @param bank Bank number.
/// @return Result of the operation.
u32 snapshotLevelParam(u32 bank)
{
    if (bank == kSnapshotTapeBank) {
        return kTapeMixParam;
    }
    return fxSendParam(bank == kSnapshotSend1Bank ? 14u : 15u);
}
/// @brief Snapshot Live Value.
/// @param bank Bank number.
/// @param track Track index (0 to 15).
/// @param index Index to select or inspect.
/// @return Result of the operation.
i32 snapshotLiveValue(u32 bank, u32 track, u32 index)
{
    if (bank == kSnapshotFilterBank) {
        return trackParameter(track, kFilterFirstParam + index);
    }
    if (bank == kSnapshotParameterBank) {
        return trackParameter(track, index);
    }
    return trackParameter(index, snapshotLevelParam(bank));
}
/// @brief Snapshot Apply Value.
/// @param bank Bank number.
/// @param track Track index (0 to 15).
/// @param index Index to select or inspect.
/// @param value Value to apply.
void snapshotApplyValue(u32 bank, u32 track, u32 index, i32 value)
{
    if (bank == kSnapshotFilterBank) {
        setStoredParameter(track, kFilterFirstParam + index, value);
    } else if (bank == kSnapshotParameterBank) {
        setStoredParameter(track, index, value);
    } else {
        setStoredParameter(index, snapshotLevelParam(bank), value);
    }
}
/// @brief Snapshot Value Count.
/// @param bank Bank number.
/// @return Result of the operation.
u32 snapshotValueCount(u32 bank)
{
    if (bank == kSnapshotFilterBank) {
        return kFilterParamCount;
    }
    if (bank == kSnapshotParameterBank) {
        return kSnapshotSynthParams;
    }
    return snapshotLevelCount(bank);
}
/// @brief Snapshot Param Value.
/// @param bank Bank number.
/// @param track Track index (0 to 15).
/// @param slot Slot number.
/// @param index Index to select or inspect.
/// @return Result of the operation.
i32 snapshotParamValue(u32 bank, u32 track, u32 slot, u32 index)
{
    if (bank == kSnapshotFilterBank) {
        return filter_snapshot_value[track][slot][index];
    }
    if (bank == kSnapshotParameterBank) {
        return synth_snapshot_value[track][slot][index];
    }
    return level_snapshot_value[bank - kSnapshotTapeBank][slot][index];
}
/// @brief Snapshot Index Valid.
/// @param bank Bank number.
/// @param track Track index (0 to 15).
/// @param slot Slot number.
/// @return Result of the operation.
bool snapshotIndexValid(u32 bank, u32 track, u32 slot)
{
    return bank < kSnapshotBanks && slot < kSnapshotSlots && track < snapshotTracks(bank) &&
           snapshotLevelTrackMatches(bank, track);
}
/// @brief Snapshot Store Slot.
/// @param bank Bank number.
/// @param track Track index (0 to 15).
/// @param slot Slot number.
void snapshotStoreSlot(u32 bank, u32 track, u32 slot)
{
    if (!snapshotIndexValid(bank, track, slot)) {
        return;
    }
    u32 project;
    if (!snapshotEnsureProject(project)) {
        return;
    }
    if (bank == kSnapshotFilterBank) {
        for (u32 i = 0; i < kFilterParamCount; ++i) {
            i32 value = trackParameter(track, kFilterFirstParam + i);
            if (value < 0) {
                value = 0;
            }
            filter_snapshot_value[track][slot][i] = value;
        }
        filter_snapshot_on[track][slot] = stock<u32(u32)>(kFilterOnGet)(track) ? 1u : 0u;
        filter_snapshot_type[track][slot] = stock<u32(u32)>(kFilterTypeGet)(track);
        filter_snapshot_valid[track] |= static_cast<u16>(1u << slot);
    } else if (bank == kSnapshotParameterBank) {
        for (u32 i = 0; i < kSnapshotSynthParams; ++i) {
            i32 value = trackParameter(track, i);
            if (value < 0) {
                value = 0;
            }
            synth_snapshot_value[track][slot][i] = value;
        }
        synth_snapshot_valid[track] |= static_cast<u16>(1u << slot);
    } else {
        const u32 local = bank - kSnapshotTapeBank;
        const u32 count = snapshotLevelCount(bank);
        for (u32 i = 0; i < count; ++i) {
            i32 value = snapshotLiveValue(bank, track, i);
            if (value < 0) {
                value = 0;
            }
            level_snapshot_value[local][slot][i] = value;
        }
        for (u32 i = count; i < kSnapshotLevels; ++i) {
            level_snapshot_value[local][slot][i] = 0;
        }
        level_snapshot_valid[local] |= static_cast<u8>(1u << slot);
    }
    stock<void()>(kProjectDirty)();
    if (snapshot_transition_active[bank] && snapshot_transition_track[bank] == track &&
        snapshot_transition_to[bank] == slot) {
        clearSnapshotTransitionBank(bank);
    }
}
/// Compare the live settings of a track against one stored snapshot in a bank.
/// @param bank Bank number.
/// @param track Track index (0 to 15).
/// @param slot Slot number.
/// @return Result of the operation.
bool snapshotSlotMatchesLive(u32 bank, u32 track, u32 slot)
{
    if (!snapshotStored(bank, track, slot)) {
        return false;
    }
    if (bank == kSnapshotFilterBank) {
        for (u32 i = 0; i < kFilterParamCount; ++i) {
            i32 live = trackParameter(track, kFilterFirstParam + i);
            if (live < 0) {
                live = 0;
            }
            if (live != snapshotParamValue(bank, track, slot, i)) {
                return false;
            }
        }
        const u32 on = stock<u32(u32)>(kFilterOnGet)(track) ? 1u : 0u;
        const u32 type = stock<u32(u32)>(kFilterTypeGet)(track);
        return on == filter_snapshot_on[track][slot] && type == filter_snapshot_type[track][slot];
    }
    const u32 count = snapshotValueCount(bank);
    for (u32 i = 0; i < count; ++i) {
        i32 live = snapshotLiveValue(bank, track, i);
        if (live < 0) {
            live = 0;
        }
        if (live != snapshotParamValue(bank, track, slot, i)) {
            return false;
        }
    }
    return true;
}
/// Auto Capture Settings: when modulating from live settings not already saved
/// in this bank, save the live starting settings to the next empty slot.
/// @param bank Bank number.
/// @param track Track index (0 to 15).
void snapshotMaybeAutoCapture(u32 bank, u32 track)
{
    if (bank >= kSnapshotBanks || track >= snapshotTracks(bank) ||
        !snapshotLevelTrackMatches(bank, track) || !pattern_cc::autoCapture()) {
        return;
    }
    for (u32 slot = 0; slot < kSnapshotSlots; ++slot) {
        if (snapshotSlotMatchesLive(bank, track, slot)) {
            return;
        }
    }
    for (u32 slot = 0; slot < kSnapshotSlots; ++slot) {
        if (snapshotStored(bank, track, slot)) {
            continue;
        }
        snapshotStoreSlot(bank, track, slot);
        return;
    }
}
/// @brief Snapshot Recall Slot.
/// @param bank Bank number.
/// @param track Track index (0 to 15).
/// @param slot Slot number.
void snapshotRecallSlot(u32 bank, u32 track, u32 slot)
{
    if (!snapshotIndexValid(bank, track, slot) || !snapshotStored(bank, track, slot)) {
        return;
    }
    snapshot_active_slot[bank] = static_cast<u8>(slot);
    if (bank == kSnapshotFilterBank) {
        u32 type = filter_snapshot_type[track][slot];
        if (type > 18u) {
            type = 0;
        }
        const u32 on = filter_snapshot_on[track][slot] ? 1u : 0u;
        stock<void(u32, u32)>(kFilterTypeSet)(track, type);
        stock<void(u32, u32)>(kFilterOnSet)(track, on);
        stock<void(u32, u32, u32)>(kFilterPublish)(track, type, on);
        for (u32 i = 0; i < kFilterParamCount; ++i) {
            i32 value = filter_snapshot_value[track][slot][i];
            if (value < 0) {
                value = 0;
            }
            setStoredParameter(track, kFilterFirstParam + i, value);
        }
    } else {
        const u32 count = snapshotValueCount(bank);
        for (u32 i = 0; i < count; ++i) {
            i32 value = snapshotParamValue(bank, track, slot, i);
            if (value < 0) {
                value = 0;
            }
            snapshotApplyValue(bank, track, i, value);
        }
    }
}
/// @brief Snapshot Clear Slot.
/// @param bank Bank number.
/// @param track Track index (0 to 15).
/// @param slot Slot number.
void snapshotClearSlot(u32 bank, u32 track, u32 slot)
{
    if (bank >= kSnapshotBanks || slot >= kSnapshotSlots || track >= snapshotTracks(bank)) {
        return;
    }
    if (bank == kSnapshotFilterBank) {
        filter_snapshot_valid[track] &= static_cast<u16>(~(1u << slot));
        filter_snapshot_on[track][slot] = 0;
        filter_snapshot_type[track][slot] = 0;
        for (u32 i = 0; i < kFilterParamCount; ++i) {
            filter_snapshot_value[track][slot][i] = 0;
        }
    } else if (bank == kSnapshotParameterBank) {
        synth_snapshot_valid[track] &= static_cast<u16>(~(1u << slot));
        for (u32 i = 0; i < kSnapshotSynthParams; ++i) {
            synth_snapshot_value[track][slot][i] = 0;
        }
    } else {
        const u32 local = bank - kSnapshotTapeBank;
        level_snapshot_valid[local] &= static_cast<u8>(~(1u << slot));
        for (u32 i = 0; i < kSnapshotLevels; ++i) {
            level_snapshot_value[local][slot][i] = 0;
        }
    }
    stock<void()>(kProjectDirty)();
    if (snapshot_armed_bank == bank && snapshot_armed_slot == slot) {
        snapshot_armed_pad = 0xff;
        snapshot_armed_slot = 0;
        snapshot_armed_bank = 0;
    }
    if (snapshot_delete_armed_bank == bank && snapshot_delete_armed_slot == slot) {
        snapshot_delete_armed_pad = 0xff;
        snapshot_delete_armed_slot = 0;
        snapshot_delete_armed_bank = 0;
    }
    if (snapshot_delete_press_bank == bank && snapshot_delete_press_slot == slot) {
        snapshot_delete_press_pad = 0xff;
        snapshot_delete_press_slot = 0;
        snapshot_delete_press_bank = 0;
        snapshot_delete_press_us = 0;
    }
    if (snapshot_transition_active[bank] && snapshot_transition_track[bank] == track &&
        snapshot_transition_to[bank] == slot) {
        clearSnapshotTransitionBank(bank);
    }
    if (snapshot_active_slot[bank] == slot) {
        snapshot_active_slot[bank] = 0xff;
    }
}
/// Ramp live parameters from their current values to snapshot `to` over the
/// time left in the active track's playing pattern. The target snapshot's
/// discrete filter type and on/off apply when the transition finishes.
/// @param bank Bank number.
/// @param track Track index (0 to 15).
/// @param to The to value.
void snapshotStartTransition(u32 bank, u32 track, u32 to)
{
    clearSnapshotTransitionBank(bank);
    if (!snapshotIndexValid(bank, track, to)) {
        return;
    }
    u32 project;
    if (!snapshotEnsureProject(project)) {
        return;
    }
    if (!snapshotStored(bank, track, to)) {
        return;
    }
    snapshotMaybeAutoCapture(bank, track);
    snapshot_active_slot[bank] = 0xff;
    const u32 count = snapshotValueCount(bank);
    for (u32 i = 0; i < count; ++i) {
        i32 value = snapshotLiveValue(bank, track, i);
        if (value < 0) {
            value = 0;
        }
        snapshot_transition_start_value[bank][i] = value;
    }
    // Shared timed-automation helper: time left until the playing pattern
    // loops. Other automated transitions can call pattern_remaining_us() too.
    const u32 duration = patternRemainingUs(track);
    if (!duration || duration < kMorphTickUs) {
        snapshotRecallSlot(bank, track, to);
        return;
    }
    snapshot_transition_active[bank] = 1;
    snapshot_transition_track[bank] = static_cast<u8>(track);
    snapshot_transition_to[bank] = static_cast<u8>(to);
    snapshot_transition_start_us[bank] = clock_us ? clock_us : 1u;
    snapshot_transition_duration_us[bank] = duration;
    snapshot_transition_project[bank] = project;
    snapshot_transition_generation[bank] = word(kProjectGeneration);
    snapshot_transition_last_step[bank] = 0;
}
/// @brief Refresh Snapshot Transition.
/// @param nowUs Current time in microseconds.
void refreshSnapshotTransition(u32 nowUs)
{
    for (u32 bank = 0; bank < kSnapshotBanks; ++bank) {
        if (!snapshot_transition_active[bank]) {
            continue;
        }
        const u32 track = snapshot_transition_track[bank];
        u32 project;
        if (track != current_track || keysCornerPageCurrent() != kKeysCornerSnapshot ||
            !snapshotProjectCurrent(project) || project != snapshot_transition_project[bank] ||
            word(kProjectGeneration) != snapshot_transition_generation[bank] ||
            !snapshotStored(bank, track, snapshot_transition_to[bank])) {
            clearSnapshotTransitionBank(bank);
            continue;
        }
        if (!nowUs) {
            continue;
        }
        const u32 start = snapshot_transition_start_us[bank];
        if (!start) {
            snapshot_transition_start_us[bank] = nowUs;
            continue;
        }
        const u32 elapsed = nowUs - start;
        if (elapsed >= snapshot_transition_duration_us[bank]) {
            const u32 to = snapshot_transition_to[bank];
            clearSnapshotTransitionBank(bank);
            snapshotRecallSlot(bank, track, to);
            continue;
        }
        u32 steps = snapshot_transition_duration_us[bank] / kMorphTickUs;
        if (!steps) {
            steps = 1;
        }
        u32 step = elapsed / kMorphTickUs;
        if (step > steps) {
            step = steps;
        }
        if (step == snapshot_transition_last_step[bank]) {
            continue;
        }
        snapshot_transition_last_step[bank] = step;
        const u32 to = snapshot_transition_to[bank];
        const u32 count = snapshotValueCount(bank);
        for (u32 i = 0; i < count; ++i) {
            i32 a = snapshot_transition_start_value[bank][i];
            i32 b = snapshotParamValue(bank, track, to, i);
            if (a < 0) {
                a = 0;
            }
            if (b < 0) {
                b = 0;
            }
            i32 value = a;
            if (b != a) {
                const u32 mag = b > a ? static_cast<u32>(b - a) : static_cast<u32>(a - b);
                const u32 base = mag / steps;
                const u32 rem = mag % steps;
                const u32 offset = base * step + (step * rem) / steps;
                value = b > a ? a + static_cast<i32>(offset) : a - static_cast<i32>(offset);
            }
            if (snapshotLiveValue(bank, track, i) != value) {
                snapshotApplyValue(bank, track, i, value);
            }
        }
    }
}
/// @brief Snapshot Modulator Press.
/// @param pad Pad identifier or index.
/// @param bank Bank number.
void snapshotModulatorPress(u32 pad, u32 bank)
{
    if (bank >= kSnapshotBanks) {
        return;
    }
    if (snapshot_press_pad != 0xff) {
        snapshot_press_pad = 0xff;
        snapshot_press_slot = 0;
        snapshot_press_bank = 0;
        snapshot_press_us = 0;
    }
    if (snapshot_armed_pad != 0xff) {
        snapshot_armed_pad = 0xff;
        snapshot_armed_slot = 0;
        snapshot_armed_bank = 0;
    }
    snapshot_modulator_pad[bank] = static_cast<u8>(pad);
}
/// @brief Snapshot Modulator Release.
/// @param pad Pad identifier or index.
void snapshotModulatorRelease(u8 pad)
{
    for (u32 bank = 0; bank < kSnapshotBanks; ++bank) {
        if (snapshot_modulator_pad[bank] == pad) {
            snapshot_modulator_pad[bank] = 0xff;
        }
    }
}
/// While the bank's modulator pad is held, pressing a stored snapshot starts
/// modulating from the current live settings to that snapshot. Returns true
/// when the press was consumed (including pressing an empty slot).
/// @param bank Bank number.
/// @param track Track index (0 to 15).
/// @param slot Slot number.
/// @return Result of the operation.
bool snapshotModulatorSelect(u32 bank, u32 track, u32 slot)
{
    if (bank >= kSnapshotBanks || snapshot_modulator_pad[bank] == 0xff) {
        return false;
    }
    if (track < snapshotTracks(bank) && snapshotStored(bank, track, slot)) {
        snapshotStartTransition(bank, track, slot);
    }
    return true;
}
/// @brief Snapshot Cell State.
/// @param bank Bank number.
/// @param track Track index (0 to 15).
/// @param slot Slot number.
/// @param pad Pad identifier or index.
/// @param state State machine value.
/// @return Result of the operation.
bool snapshotCellState(u32 bank, u32 track, u32 slot, u32 pad, u32& state)
{
    if (bank >= kSnapshotBanks || slot >= kSnapshotSlots) {
        return false;
    }
    if (track >= snapshotTracks(bank)) {
        state = 0;
        return true;
    }
    u32 role = kSnapshotRoleEmpty;
    bool special = false;
    if (snapshot_delete_armed_pad == pad && snapshot_delete_armed_bank == bank) {
        role = kSnapshotRoleDelete;
        special = true;
    } else if (snapshot_armed_pad == pad && snapshot_armed_bank == bank) {
        role = kSnapshotRoleArmed;
        special = true;
    } else if (snapshotStored(bank, track, slot)) {
        role = kSnapshotRoleStored;
    }
    state = 1u | kLedSnapshotPad | (role << kSnapshotRoleShift);
    if (bank == kSnapshotParameterBank) {
        state |= kLedSnapshotParameter;
    }
    if (snapshotLevelBankOk(bank)) {
        state |= opxy::pattern_notes::kLedSnapshotLevel;
    }
    if (!special && snapshotStored(bank, track, slot)) {
        if (snapshot_transition_active[bank] && snapshot_transition_track[bank] == track &&
            snapshot_transition_to[bank] == slot) {
            state |= kLedSnapshotMorphB;
        } else if (snapshot_active_slot[bank] == slot) {
            state |= kLedSnapshotMorphA;
        }
    }
    return true;
}
/// @brief Snapshot Press.
/// @param pad Pad identifier or index.
/// @param bank Bank number.
/// @param slot Slot number.
void snapshotPress(u32 pad, u32 bank, u32 slot)
{
    if (bank >= kSnapshotBanks || slot >= kSnapshotSlots) {
        return;
    }
    const u32 track = current_track;
    if (!snapshotIndexValid(bank, track, slot)) {
        return;
    }
    u32 project;
    if (!snapshotEnsureProject(project)) {
        return;
    }
    if (snapshot_delete_armed_pad != 0xff) {
        return;
    }
    if (snapshotModulatorSelect(bank, track, slot)) {
        return;
    }
    if (snapshot_armed_pad == pad && snapshot_armed_bank == bank) {
        snapshotStoreSlot(bank, track, slot);
        clearSnapshotHolds();
        return;
    }
    if (snapshot_armed_pad != 0xff) {
        snapshot_armed_pad = 0xff;
        snapshot_armed_slot = 0;
        snapshot_armed_bank = 0;
    }
    if (snapshot_press_pad != 0xff && snapshot_press_pad != static_cast<u8>(pad)) {
        snapshot_press_pad = 0xff;
        snapshot_press_slot = 0;
        snapshot_press_bank = 0;
        snapshot_press_us = 0;
    }
    if (snapshot_delete_press_pad != 0xff && snapshot_delete_press_pad != static_cast<u8>(pad)) {
        snapshot_delete_press_pad = 0xff;
        snapshot_delete_press_slot = 0;
        snapshot_delete_press_bank = 0;
        snapshot_delete_press_us = 0;
    }
    if (shift_pad_held) {
        snapshot_press_pad = 0xff;
        snapshot_press_slot = 0;
        snapshot_press_bank = 0;
        snapshot_press_us = 0;
        if (!snapshotStored(bank, track, slot)) {
            return;
        }
        snapshot_delete_press_pad = static_cast<u8>(pad);
        snapshot_delete_press_slot = static_cast<u8>(slot);
        snapshot_delete_press_bank = static_cast<u8>(bank);
        snapshot_delete_press_us = clock_us;
        return;
    }
    snapshot_press_pad = static_cast<u8>(pad);
    snapshot_press_slot = static_cast<u8>(slot);
    snapshot_press_bank = static_cast<u8>(bank);
    snapshot_press_us = clock_us;
}
/// @brief Release Snapshot Press.
/// @param pad Pad identifier or index.
void releaseSnapshotPress(u8 pad)
{
    if (snapshot_delete_press_pad == pad) {
        clearSnapshotDelete();
        return;
    }
    if (snapshot_press_pad != pad) {
        return;
    }
    const u32 bank = snapshot_press_bank;
    const u32 slot = snapshot_press_slot;
    snapshot_press_pad = 0xff;
    snapshot_press_slot = 0;
    snapshot_press_bank = 0;
    snapshot_press_us = 0;
    snapshotRecallSlot(bank, current_track, slot);
}
/// @brief Refresh Snapshot Hold.
/// @param nowUs Current time in microseconds.
void refreshSnapshotHold(u32 nowUs)
{
    if (snapshot_press_pad != 0xff && holdTimePassed(nowUs, snapshot_press_us)) {
        snapshot_armed_pad = snapshot_press_pad;
        snapshot_armed_slot = snapshot_press_slot;
        snapshot_armed_bank = snapshot_press_bank;
        snapshot_press_pad = 0xff;
        snapshot_press_slot = 0;
        snapshot_press_bank = 0;
        snapshot_press_us = 0;
    }
    if (snapshot_delete_press_pad != 0xff && holdTimePassed(nowUs, snapshot_delete_press_us)) {
        const u32 pad = snapshot_delete_press_pad;
        const u32 slot = snapshot_delete_press_slot;
        const u32 bank = snapshot_delete_press_bank;
        snapshot_delete_press_pad = 0xff;
        snapshot_delete_press_slot = 0;
        snapshot_delete_press_bank = 0;
        snapshot_delete_press_us = 0;
        if (snapshotStored(bank, current_track, slot)) {
            snapshot_delete_armed_pad = static_cast<u8>(pad);
            snapshot_delete_armed_slot = static_cast<u8>(slot);
            snapshot_delete_armed_bank = static_cast<u8>(bank);
            snapshot_armed_pad = 0xff;
            snapshot_armed_slot = 0;
            snapshot_armed_bank = 0;
        }
    }
}
/// @brief Keys Corner Page Current.
/// @return Result of the operation.
u32 keysCornerPageCurrent()
{
    if (customKeysTrack(current_track)) {
        if (current_track == kCustomKeysFirstTrack) {
            return kKeysCornerBars;
        }
        if (customMenuTrack(current_track)) {
            return keys_corner_page == kKeysCornerSnapshot ? kKeysCornerSnapshot : kKeysCornerBars;
        }
        return kKeysCornerNone;
    }
    if (keys_corner_page == kKeysCornerArp) {
        return kKeysCornerArp;
    }
    if (keys_corner_page == kKeysCornerSnapshot) {
        return kKeysCornerSnapshot;
    }
    return kKeysCornerBars;
}
/// Any grid pad press resolves an armed snapshot delete: the armed pad deletes
/// its snapshot, and any other pad cancels the delete and does nothing else.
/// @param pad Pad identifier or index.
/// @param column Pad column (0 to 8).
/// @param rowUp Pad row counted from the bottom (0 to 8).
/// @return Result of the operation.
bool consumeSnapshotDelete(u32 pad, u32 column, u32 rowUp)
{
    if (snapshot_delete_press_pad != 0xff && snapshot_delete_press_pad != static_cast<u8>(pad)) {
        snapshot_delete_press_pad = 0xff;
        snapshot_delete_press_slot = 0;
        snapshot_delete_press_bank = 0;
        snapshot_delete_press_us = 0;
    }
    if (snapshot_delete_armed_pad == 0xff) {
        return false;
    }
    const u32 armedBank = snapshot_delete_armed_bank;
    const u32 armedSlot = snapshot_delete_armed_slot;
    u32 cellBank = 0;
    u32 slot = 0;
    const bool same = armedBank < kSnapshotBanks &&
                      hybridSnapshotCell(column, rowUp, cellBank, slot) &&
                      snapshotCellBank(cellBank, current_track) == armedBank &&
                      pad == snapshot_delete_armed_pad && slot == armedSlot &&
                      current_track < snapshotTracks(armedBank);
    clearSnapshotDelete();
    if (same) {
        snapshotClearSlot(armedBank, current_track, armedSlot);
    }
    return true;
}
/// 64-step sequencer page (right-column pad CC 69 in Pattern view and Keys
/// mode). The grid shows four bars at a time and edits the target track's
/// current pattern: the XY selected track in Pattern view and the Keys track in
/// Keys mode. A tap toggles the last live note on a step, holding a key on the
/// XY and tapping a step adds it, holding a step and pressing XY keys toggles
/// those notes on the held step, and holding a step then pressing a later step
/// extends the held step's notes until that step.
/// @return Result of the operation.
u32 seqTargetTrack()
{
    if (current_mode == kModeKeys) {
        return current_track < kKeysTracks ? current_track : 0u;
    }
    return selectedTrack();
}
/// The track's current pattern index, or 0xffffffff when unavailable; active
/// receives the track * 16 + pattern + 1 value.
/// @param track Track index (0 to 15).
/// @param active Whether the item is active.
/// @return Result of the operation.
u32 seqActivePattern(u32 track, u32& active)
{
    active = 0;
    if (track >= pattern_cc::kTracks) {
        return 0xffffffffu;
    }
    const u32 value = trackPatternValue(track);
    if (!value || (value - 1u) / 16u != track) {
        return 0xffffffffu;
    }
    active = value;
    return (value - 1u) % 16u;
}
/// @brief Seq Page Active.
/// @return Result of the operation.
bool seqPageActive()
{
    return pattern_cc::enabled() && rightMode == kRightModePrimary &&
           (current_mode == kModePatterns || current_mode == kModeKeys) &&
           (seq_page_latched || seq_page_down);
}
/// Fill bar bits 0..3 of the shown view for the step LED mask: bit s of
/// bits[g] is set when bar (view * 4 + g + 1) step s has a note.
/// Nearest-step index: floor((position + 240) / 480), matching stock's lock
/// pass. Negative pickup positions near the loop end round to step 0 (the
/// first step), and a position in the last half of a step rounds up to the next
/// step. Positions at or past the pattern end clamp to the last step, so notes
/// recorded on the loop boundary cannot drop out of the display.
/// @param position The position value.
/// @return Result of the operation.
i32 seqRoundedStep(i32 position)
{
    const i32 scaled = position + 240;
    if (scaled >= 0) {
        return scaled / 480;
    }
    return -(((-scaled) + 479) / 480);
}
/// @brief Seq Pattern Steps.
/// @param track Track index (0 to 15).
/// @param pattern Pattern index (0 to 15).
/// @return Result of the operation.
u32 seqPatternSteps(u32 track, u32 pattern)
{
    if (track >= pattern_cc::kTracks || pattern >= pattern_cc::kPatterns) {
        return 0;
    }
    const u32 bars = pattern_cc::patternBars(track, pattern);
    return bars ? bars * 16u : 0u;
}
/// @brief Seq Position Step.
/// @param position The position value.
/// @param steps The steps value.
/// @return Result of the operation.
i32 seqPositionStep(i32 position, u32 steps)
{
    i32 index = seqRoundedStep(position);
    if (index < 0) {
        index = 0;
    }
    if (steps && index >= static_cast<i32>(steps)) {
        index = static_cast<i32>(steps) - 1;
    }
    return index;
}
/// @brief Seq Fill Step Bits.
/// @param view The view value.
/// @param track Track index (0 to 15).
/// @param pattern Pattern index (0 to 15).
/// @param bits The bits value.
void seqFillStepBits(u32 view, u32 track, u32 pattern, u32* bits)
{
    for (u32 i = 0; i < 4; ++i) {
        bits[i] = 0;
    }
    u32 project;
    if (!loadedProject(project) || track >= pattern_cc::kTracks ||
        pattern >= pattern_cc::kPatterns) {
        return;
    }
    const u32 steps = seqPatternSteps(track, pattern);
    if (!steps) {
        return;
    }
    const u32 record =
        project + kMutePatternsOffset + track * kMuteTrackBytes + pattern * kMutePatternBytes;
    const notes::Container& list = *at<const notes::Container>(record + kMuteNotesOffset);
    bool used[notes::capacity];
    if (!notes::valid(list, used)) {
        return;
    }
    for (u32 i = 0; i < notes::capacity; ++i) {
        if (!used[i]) {
            continue;
        }
        const i32 index = seqPositionStep(list.slots[i].note.position, steps);
        if (index < static_cast<i32>(view * 64u)) {
            continue;
        }
        const u32 rel = static_cast<u32>(index - static_cast<i32>(view * 64u));
        if (rel >= 64u) {
            continue;
        }
        bits[rel / 16u] |= 1u << (rel % 16u);
    }
}
/// Stock's held sequencer step word (GUI controller): 0xffffffff when no step
/// is held, otherwise step 0..15 in the record's edit page bar. Stock's step
/// highlight reads it (8d5b7e4c); writing it while a Launchpad step is held
/// makes the XY highlight the notes in that step. The old edit page is restored
/// when the held step is released.
OPXY_STOCK_AT(kStockHeldStep, 86bda0c8);
/// @brief Seq Stock Bind.
/// @param project Project record address.
/// @param track Track index (0 to 15).
/// @param pattern Pattern index (0 to 15).
/// @param bar The bar value.
/// @param step The step value.
void seqStockBind(u32 project, u32 track, u32 pattern, u32 bar, u32 step)
{
    seq_stock_held = 0;
    if (word(kStockHeldStep) != 0xffffffffu) {
        return; // XY holds its own step
    }
    const u32 record =
        project + kMutePatternsOffset + track * kMuteTrackBytes + pattern * kMutePatternBytes;
    seq_stock_old_page = static_cast<u8>(byte(record + kRecordEditedFlag) & kRecordEditPageMask);
    seq_stock_page = static_cast<u8>((bar - 1u) & kRecordEditPageMask);
    if (seq_stock_old_page != seq_stock_page) {
        u8 flags = byte(record + kRecordEditedFlag);
        flags = static_cast<u8>((flags & ~kRecordEditPageMask) | seq_stock_page);
        *at<u8>(record + kRecordEditedFlag) = flags;
    }
    seq_stock_step = static_cast<u8>(step);
    *at<u32>(kStockHeldStep) = step;
    seq_stock_held = 1;
    stock<void(u32)>(kRefreshTrack)(track);
}
/// @brief Seq Stock Release.
void seqStockRelease()
{
    if (!seq_stock_held) {
        return;
    }
    seq_stock_held = 0;
    if (word(kStockHeldStep) == seq_stock_step) {
        *at<u32>(kStockHeldStep) = 0xffffffffu;
    }
    u32 project;
    const u32 track = seq_hold_track;
    if (!seq_hold_active || track >= kKeysTracks || !loadedProject(project) ||
        project != seq_hold_project || word(kProjectGeneration) != seq_hold_generation) {
        return;
    }
    const u32 pattern = (seq_hold_active - 1u) % 16u;
    const u32 record =
        project + kMutePatternsOffset + track * kMuteTrackBytes + pattern * kMutePatternBytes;
    if (seq_stock_page != seq_stock_old_page &&
        (byte(record + kRecordEditedFlag) & kRecordEditPageMask) == seq_stock_page) {
        u8 flags = byte(record + kRecordEditedFlag);
        flags = static_cast<u8>((flags & ~kRecordEditPageMask) | seq_stock_old_page);
        *at<u8>(record + kRecordEditedFlag) = flags;
    }
    stock<void(u32)>(kRefreshTrack)(track);
}
/// Live (source 1) pitches held on a track, from stock's sounding-note table
/// (50 entries, track +0xc, pitch +0xd, source +0x11; count at +0x3048).
/// Sequenced notes are source 0, so only live XY keys and live input appear.
/// @param track Track index (0 to 15).
/// @param mask Pitch-class mask.
/// @param lastPitch The last pitch value.
void seqLiveNotes(u32 track, u32* mask, u32& lastPitch)
{
    for (u32 i = 0; i < 4; ++i) {
        mask[i] = 0;
    }
    lastPitch = 0xffu;
    if (track >= kKeysTracks) {
        return;
    }
    u32 count = word(kNoteTableCount);
    if (count > kNoteTableEntries) {
        count = kNoteTableEntries;
    }
    for (u32 i = 0; i < count; ++i) {
        const u32 entry = kNoteTable + static_cast<Address>(i) * kNoteTableBytes;
        if (byte(entry + 0x11) != 1) {
            continue;
        }
        if (byte(entry + 0xc) != track) {
            continue;
        }
        const u32 pitch = byte(entry + 0xd);
        if (pitch >= 128u) {
            continue;
        }
        mask[pitch >> 5] |= 1u << (pitch & 31u);
        lastPitch = pitch;
    }
}
/// @brief Seq Step Window.
struct SeqStepWindow {
    /// @brief Record.
    u32 record;
    /// @brief Start.
    i32 start;
    /// @brief End.
    i32 end;
    /// @brief Index.
    u32 index;
    /// @brief Steps.
    u32 steps;
};
/// @brief Seq Step Window.
/// @param project Project record address.
/// @param track Track index (0 to 15).
/// @param pattern Pattern index (0 to 15).
/// @param bar The bar value.
/// @param step The step value.
/// @param w The w value.
/// @return Result of the operation.
bool seqStepWindow(u32 project, u32 track, u32 pattern, u32 bar, u32 step, SeqStepWindow& w)
{
    if (track >= pattern_cc::kTracks || pattern >= pattern_cc::kPatterns || bar < 1u || bar > 8u ||
        step >= 16u) {
        return false;
    }
    const u32 steps = seqPatternSteps(track, pattern);
    if (!steps) {
        return false;
    }
    w.record =
        project + kMutePatternsOffset + track * kMuteTrackBytes + pattern * kMutePatternBytes;
    w.index = (bar - 1u) * 16u + step;
    if (w.index >= steps) {
        w.index = steps - 1u;
    }
    w.steps = steps;
    w.start = static_cast<i32>(w.index * 480u);
    w.end = w.start + 480;
    return true;
}
/// @brief Seq In Window.
/// @param position The position value.
/// @param w The w value.
/// @return Result of the operation.
bool seqInWindow(i32 position, const SeqStepWindow& w)
{
    return seqPositionStep(position, w.steps) == static_cast<i32>(w.index);
}
/// Same guard as notes::clearable(), without its out-of-line inline copy
/// colliding with the bar_dense_probe object in the Blackfin link.
/// @param record Record address or identifier.
/// @param used The used value.
/// @return Result of the operation.
notes::Container* seqNotesForEdit(u32 record, bool* used)
{
    notes::Container& list = *at<notes::Container>(record + kMuteNotesOffset);
    if (!notes::valid(list, used)) {
        return nullptr;
    }
    for (u32 i = 0; i < notes::capacity; ++i) {
        if (used[i] && (list.slots[i].note.flags & notes::held_flag)) {
            return nullptr;
        }
    }
    return &list;
}
/// @brief Seq Step Has Pitch.
/// @param list The list value.
/// @param used The used value.
/// @param w The w value.
/// @param pitch The pitch value.
/// @return Result of the operation.
bool seqStepHasPitch(const notes::Container& list, const bool* used, const SeqStepWindow& w,
                     u32 pitch)
{
    for (u32 i = 0; i < notes::capacity; ++i) {
        if (!used[i]) {
            continue;
        }
        const notes::Note& n = list.slots[i].note;
        if (seqInWindow(n.position, w) && n.pitch == pitch) {
            return true;
        }
    }
    return false;
}
/// @brief Seq Remove Pitch.
/// @param list The list value.
/// @param used The used value.
/// @param w The w value.
/// @param pitch The pitch value.
/// @return Result of the operation.
bool seqRemovePitch(notes::Container& list, const bool* used, const SeqStepWindow& w, u32 pitch)
{
    bool removed = false;
    for (u32 i = 0; i < notes::capacity; ++i) {
        if (!used[i]) {
            continue;
        }
        const notes::Note& n = list.slots[i].note;
        if (seqInWindow(n.position, w) && n.pitch == pitch) {
            notes::unlink(list, i);
            removed = true;
        }
    }
    return removed;
}
/// Insert one note at an exact position, length and velocity.
/// @param list The list value.
/// @param position The position value.
/// @param length Length in steps or bars.
/// @param pitch The pitch value.
/// @param velocity Note velocity.
/// @return Result of the operation.
bool seqInsertNote(notes::Container& list, i32 position, u32 length, u32 pitch, u8 velocity)
{
    if (pitch > 127u) {
        return false;
    }
    if (list.count >= static_cast<i32>(notes::capacity) || list.free < 0 ||
        !notes::index(list.free)) {
        return false;
    }
    const i32 slot = list.free;
    const i32 nextFree = list.slots[slot].next;
    i32 previous = -1;
    i32 current = list.head;
    while (current != -1 && notes::index(current) &&
           list.slots[current].note.position <= position) {
        previous = current;
        current = list.slots[current].next;
    }
    notes::Slot& entry = list.slots[slot];
    entry.previous = static_cast<i16>(previous);
    entry.next = static_cast<i16>(current);
    entry.note.position = position;
    entry.note.length = length;
    entry.note.pitch = static_cast<u8>(pitch);
    entry.note.velocity = velocity;
    entry.note.flags = 0;
    entry.note.padding = 0;
    if (previous == -1) {
        list.head = static_cast<i16>(slot);
    } else {
        list.slots[previous].next = static_cast<i16>(slot);
    }
    if (current == -1) {
        list.tail = static_cast<i16>(slot);
    } else {
        list.slots[current].previous = static_cast<i16>(slot);
    }
    list.free = static_cast<i16>(nextFree);
    ++list.count;
    return true;
}
/// @brief Seq Add Pitch.
/// @param list The list value.
/// @param used The used value.
/// @param w The w value.
/// @param pitch The pitch value.
/// @param velocity Note velocity.
/// @return Result of the operation.
bool seqAddPitch(notes::Container& list, const bool* used, const SeqStepWindow& w, u32 pitch,
                 u8 velocity)
{
    if (seqStepHasPitch(list, used, w, pitch)) {
        return false;
    }
    return seqInsertNote(list, w.start, 480u, pitch, velocity);
}
/// Step-off cache lookup. create selects the matching entry or claims a ring
/// slot; without create, only a valid matching entry is returned.
/// @param project Project record address.
/// @param generation Project generation counter.
/// @param active Whether the item is active.
/// @param bar The bar value.
/// @param step The step value.
/// @param create The create value.
/// @return Result of the operation.
SeqOffEntry* seqOffEntry(u32 project, u32 generation, u32 active, u32 bar, u32 step, bool create)
{
    for (u32 i = 0; i < kSeqOffEntries; ++i) {
        SeqOffEntry& e = seq_off_cache[i];
        if (e.valid && e.project == project && e.generation == generation && e.active == active &&
            e.bar == bar && e.step == step) {
            return &e;
        }
    }
    if (!create) {
        return nullptr;
    }
    SeqOffEntry& e = seq_off_cache[seq_off_next % kSeqOffEntries];
    seq_off_next = static_cast<u8>((seq_off_next + 1u) % kSeqOffEntries);
    e.project = project;
    e.generation = generation;
    e.active = active;
    e.bar = static_cast<u8>(bar);
    e.step = static_cast<u8>(step);
    e.count = 0;
    e.valid = 1;
    return &e;
}
/// Save every note of the step into the off cache and remove them.
/// @param list The list value.
/// @param used The used value.
/// @param w The w value.
/// @param project Project record address.
/// @param generation Project generation counter.
/// @param active Whether the item is active.
/// @param bar The bar value.
/// @param step The step value.
/// @return Result of the operation.
bool seqCacheStepOff(notes::Container& list, const bool* used, const SeqStepWindow& w, u32 project,
                     u32 generation, u32 active, u32 bar, u32 step)
{
    SeqOffEntry* entry = seqOffEntry(project, generation, active, bar, step, true);
    if (!entry) {
        return false;
    }
    entry->count = 0;
    for (u32 i = 0; i < notes::capacity; ++i) {
        if (!used[i]) {
            continue;
        }
        const notes::Note& n = list.slots[i].note;
        if (!seqInWindow(n.position, w)) {
            continue;
        }
        if (entry->count < kSeqOffNotes) {
            SeqOffNote& out = entry->notes[entry->count++];
            out.offset = static_cast<i16>(n.position - w.start);
            out.length = static_cast<u16>(n.length > 0xffffu ? 0xffffu : n.length);
            out.pitch = n.pitch;
            out.velocity = n.velocity;
        }
        notes::unlink(list, i);
    }
    return entry->count != 0;
}
/// Restore the saved notes of a step that was turned off.
/// @param list The list value.
/// @param used The used value.
/// @param w The w value.
/// @param project Project record address.
/// @param generation Project generation counter.
/// @param active Whether the item is active.
/// @param bar The bar value.
/// @param step The step value.
/// @return Result of the operation.
bool seqRestoreStepOff(notes::Container& list, bool* used, const SeqStepWindow& w, u32 project,
                       u32 generation, u32 active, u32 bar, u32 step)
{
    SeqOffEntry* entry = seqOffEntry(project, generation, active, bar, step, false);
    if (!entry || !entry->count) {
        return false;
    }
    bool restored = false;
    for (u32 i = 0; i < entry->count; ++i) {
        const SeqOffNote& in = entry->notes[i];
        if (seqStepHasPitch(list, used, w, in.pitch)) {
            continue;
        }
        if (!seqInsertNote(list, w.start + in.offset, in.length, in.pitch, in.velocity)) {
            continue;
        }
        restored = true;
        if (!notes::valid(list, used)) {
            break;
        }
    }
    entry->valid = 0;
    entry->count = 0;
    return restored;
}
/// @brief Seq Pattern Changed.
/// @param track Track index (0 to 15).
/// @param record Record address or identifier.
void seqPatternChanged(u32 track, u32 record)
{
    *at<u8>(record + kRecordEditedFlag) &= static_cast<u8>(~kRecordEditedBit);
    stock<void(u32)>(kClearUndo)(kController);
    stock<void()>(kProjectDirty)();
    stock<void(u32)>(kRefreshTrack)(track);
    stock<void(u32, u32)>(kPublishTrack)(kController, track);
}
/// @brief Seq Hold Live.
/// @return Result of the operation.
bool seqHoldLive()
{
    if (seq_hold_pad == 0xff || !seqPageActive()) {
        return false;
    }
    u32 project;
    if (!loadedProject(project) || project != seq_hold_project ||
        word(kProjectGeneration) != seq_hold_generation) {
        return false;
    }
    u32 active;
    if (seqActivePattern(seq_hold_track, active) > 15u) {
        return false;
    }
    return active == seq_hold_active;
}
/// While the double hold is active on a held step, set bit s of bits[g] for
/// each shown step covered by the longest note that starts on the held step.
/// @param view The view value.
/// @param bits The bits value.
void seqFillLengthBits(u32 view, u32* bits)
{
    for (u32 i = 0; i < 4; ++i) {
        bits[i] = 0;
    }
    if (!seq_hold_length || seq_hold_pad == 0xff || !seqHoldLive()) {
        return;
    }
    u32 project;
    if (!loadedProject(project)) {
        return;
    }
    const u32 track = seq_hold_track;
    const u32 pattern = (seq_hold_active - 1u) % 16u;
    SeqStepWindow held = {};
    if (!seqStepWindow(project, track, pattern, seq_hold_bar, seq_hold_step, held)) {
        return;
    }
    const notes::Container& list = *at<const notes::Container>(held.record + kMuteNotesOffset);
    bool used[notes::capacity];
    if (!notes::valid(list, used)) {
        return;
    }
    i32 end = held.start;
    for (u32 i = 0; i < notes::capacity; ++i) {
        if (!used[i]) {
            continue;
        }
        const notes::Note& n = list.slots[i].note;
        if (!seqInWindow(n.position, held)) {
            continue;
        }
        if (n.length) {
            const i32 noteEnd = n.position + static_cast<i32>(n.length);
            if (noteEnd > end) {
                end = noteEnd;
            }
        }
    }
    if (end <= held.start) {
        return;
    }
    const i32 first = static_cast<i32>(view * 4u * 7680u);
    for (u32 group = 0; group < 4; ++group) {
        const i32 barStart = first + static_cast<i32>(group) * 7680;
        for (u32 step = 0; step < 16; ++step) {
            const i32 t = barStart + static_cast<i32>(step) * 480;
            if (t >= held.start && t < end) {
                bits[group] |= 1u << step;
            }
        }
    }
}
/// @brief Seq Held Step Has Pitch.
/// @param pitch The pitch value.
/// @return Result of the operation.
bool seqHeldStepHasPitch(u32 pitch)
{
    u32 project;
    if (!loadedProject(project) || pitch > 127u) {
        return false;
    }
    SeqStepWindow w = {};
    if (!seqStepWindow(project, seq_hold_track, (seq_hold_active - 1u) % 16u, seq_hold_bar,
                       seq_hold_step, w)) {
        return false;
    }
    const notes::Container& list = *at<const notes::Container>(w.record + kMuteNotesOffset);
    bool used[notes::capacity];
    if (!notes::valid(list, used)) {
        return false;
    }
    return seqStepHasPitch(list, used, w, pitch);
}
/// Toggle one pitch on the held step (used for XY keys pressed while a step is
/// held when stock did not toggle the note itself).
/// @param pitch The pitch value.
void seqTogglePitchOnHeldStep(u32 pitch)
{
    if (pitch > 127u || !seqHoldLive()) {
        return;
    }
    u32 project;
    if (!loadedProject(project)) {
        return;
    }
    const u32 track = seq_hold_track;
    const u32 pattern = (seq_hold_active - 1u) % 16u;
    SeqStepWindow w = {};
    if (!seqStepWindow(project, track, pattern, seq_hold_bar, seq_hold_step, w)) {
        return;
    }
    bool used[notes::capacity];
    notes::Container* list = seqNotesForEdit(w.record, used);
    if (!list) {
        return;
    }
    bool changed;
    if (seqStepHasPitch(*list, used, w, pitch)) {
        changed = seqRemovePitch(*list, used, w, pitch);
    } else {
        changed = seqAddPitch(*list, used, w, pitch, 100u);
    }
    if (!changed) {
        return;
    }
    seq_hold_modified = 1;
    seqPatternChanged(track, w.record);
}
/// Tap a step: a step with notes turns off and its notes are remembered; a
/// tap on an empty step restores the remembered notes, or adds the last played
/// note when nothing was remembered for that step.
/// @param project Project record address.
/// @param track Track index (0 to 15).
/// @param pattern Pattern index (0 to 15).
/// @param bar The bar value.
/// @param step The step value.
/// @param active Whether the item is active.
void seqTapStep(u32 project, u32 track, u32 pattern, u32 bar, u32 step, u32 active)
{
    SeqStepWindow w = {};
    if (!seqStepWindow(project, track, pattern, bar, step, w)) {
        return;
    }
    bool used[notes::capacity];
    notes::Container* list = seqNotesForEdit(w.record, used);
    if (!list) {
        return;
    }
    u32 count = 0;
    for (u32 i = 0; i < notes::capacity; ++i) {
        if (used[i] && seqInWindow(list->slots[i].note.position, w)) {
            ++count;
        }
    }
    if (count) {
        if (seqCacheStepOff(*list, used, w, project, word(kProjectGeneration), active, bar, step)) {
            seqPatternChanged(track, w.record);
        }
        return;
    }
    if (seqRestoreStepOff(*list, used, w, project, word(kProjectGeneration), active, bar, step)) {
        seqPatternChanged(track, w.record);
        return;
    }
    u32 pitch;
    if (seq_last_note[track]) {
        pitch = seq_last_note[track] - 1u;
    } else {
        pitch = drumEngine(track_engine(track)) ? kDrumFirstNote : 60u;
    }
    if (seqAddPitch(*list, used, w, pitch, 100u)) {
        seqPatternChanged(track, w.record);
    }
}
/// Start holding a step: remember the pad, bind the step to stock's held-step
/// word so the XY highlights its notes, and toggle any live notes already held
/// on that step (a held XY key adds or removes that pitch).
/// @param column Pad column (0 to 8).
/// @param rowUp Pad row counted from the bottom (0 to 8).
/// @param bar The bar value.
/// @param step The step value.
void seqStepBegin(u32 column, u32 rowUp, u32 bar, u32 step)
{
    const u32 track = seqTargetTrack();
    u32 project;
    u32 active;
    if (track >= pattern_cc::kTracks || !loadedProject(project)) {
        return;
    }
    const u32 pattern = seqActivePattern(track, active);
    if (pattern > 15u) {
        return;
    }
    const u32 bars = pattern_cc::patternBars(track, pattern);
    if (!bars || bar < 1u || bar > bars || step >= 16u) {
        return;
    }
    SeqStepWindow w = {};
    if (!seqStepWindow(project, track, pattern, bar, step, w)) {
        return;
    }
    const u32 pad = padIndex(column, rowUp);
    seq_hold_pad = static_cast<u8>(pad);
    seq_hold_step = static_cast<u8>(step);
    seq_hold_bar = static_cast<u8>(bar);
    seq_hold_track = static_cast<u8>(track);
    seq_hold_mode = 1; // short tap toggles the last live note on release
    seq_hold_active = active;
    seq_hold_project = project;
    seq_hold_generation = word(kProjectGeneration);
    seq_hold_press_us = clock_us;
    seq_hold_long = 0;
    seq_hold_length = 0;
    seq_hold_modified = 0;
    for (u32 i = 0; i < 4; ++i) {
        seq_seen_mask[i] = 0;
        seq_pending_mask[i] = 0;
        seq_pending_had[i] = 0;
    }
    seq_pending_us = 0;
    seqStockBind(project, track, pattern, bar, step);
    u32 live[4];
    u32 lastPitch = 0;
    seqLiveNotes(track, live, lastPitch);
    bool haveLive = false;
    for (u32 i = 0; i < 4; ++i) {
        if (live[i]) {
            haveLive = true;
            seq_seen_mask[i] = static_cast<u8>(live[i]);
        }
    }
    if (!haveLive) {
        return;
    }
    seq_hold_mode = 2; // live notes were toggled; release does not toggle
    seq_hold_modified = 1;
    bool used[notes::capacity];
    notes::Container* list = seqNotesForEdit(w.record, used);
    if (!list) {
        return;
    }
    bool changed = false;
    for (u32 pitch = 0; pitch < 128u; ++pitch) {
        if (!(live[pitch >> 5] & (1u << (pitch & 31u)))) {
            continue;
        }
        if (seqStepHasPitch(*list, used, w, pitch)) {
            if (seqRemovePitch(*list, used, w, pitch)) {
                changed = true;
            }
        } else if (seqAddPitch(*list, used, w, pitch, 100u)) {
            changed = true;
        }
        notes::valid(*list, used);
    }
    if (changed) {
        seqPatternChanged(track, w.record);
    }
}
/// @brief Press Seq Step.
/// @param column Pad column (0 to 8).
/// @param rowUp Pad row counted from the bottom (0 to 8).
void pressSeqStep(u32 column, u32 rowUp)
{
    const u32 bar = seqPageBar(seqPageView, rowUp);
    const u32 step = seqPageStep(column, rowUp);
    const u32 track = seqTargetTrack();
    u32 active;
    const u32 pattern = seqActivePattern(track, active);
    if (pattern > 15u) {
        return;
    }
    const u32 bars = pattern_cc::patternBars(track, pattern);
    if (!bars || bar > bars) {
        return; // step beyond the pattern length: inert
    }
    if (seq_hold_pad != 0xff) {
        // A second step pressed while one is held extends the held step's
        // notes up to the pressed step when that step is later, but only
        // after the double long-press time has elapsed.
        if (!seqHoldLive()) {
            return;
        }
        seq_hold_modified = 1;
        if (!seq_hold_length) {
            return;
        }
        if (bar < seq_hold_bar || (bar == seq_hold_bar && step <= seq_hold_step)) {
            return;
        }
        u32 project;
        if (!loadedProject(project)) {
            return;
        }
        SeqStepWindow held = {};
        if (!seqStepWindow(project, track, pattern, seq_hold_bar, seq_hold_step, held)) {
            return;
        }
        const i32 target = static_cast<i32>((bar - 1u) * 7680u + step * 480u);
        const u32 length = static_cast<u32>(target - held.start);
        bool used[notes::capacity];
        notes::Container* list = seqNotesForEdit(held.record, used);
        if (!list) {
            return;
        }
        bool changed = false;
        for (u32 i = 0; i < notes::capacity; ++i) {
            if (!used[i]) {
                continue;
            }
            notes::Note& n = list->slots[i].note;
            if (seqInWindow(n.position, held) && n.length != length) {
                n.length = length;
                changed = true;
            }
        }
        if (changed) {
            seqPatternChanged(track, held.record);
        }
        return;
    }
    seqStepBegin(column, rowUp, bar, step);
}
/// @brief Release Seq Step.
/// @param pad Pad identifier or index.
void releaseSeqStep(u8 pad)
{
    if (seq_hold_pad != pad) {
        return;
    }
    const bool live = seqHoldLive();
    const u8 mode = seq_hold_mode;
    const bool longPress = seq_hold_long != 0 || buttonHeldUs(clock_us, seq_hold_press_us);
    const bool toggle = mode == 1 && !longPress && !seq_hold_modified;
    const u32 active = seq_hold_active;
    const u32 bar = seq_hold_bar;
    const u32 step = seq_hold_step;
    const u32 track = seq_hold_track;
    const u32 project = seq_hold_project;
    const u32 generation = seq_hold_generation;
    clearSeqStepHold();
    if (!live || !toggle || track >= kKeysTracks) {
        return;
    }
    u32 current;
    u32 currentActive;
    if (!loadedProject(current) || current != project || word(kProjectGeneration) != generation) {
        return;
    }
    const u32 pattern = seqActivePattern(track, currentActive);
    if (pattern > 15u || currentActive != active) {
        return;
    }
    seqTapStep(current, track, pattern, bar, step, active);
}
/// Poll the held step against the live keys on its track. A key counted in
/// stock's held step is left to stock; otherwise the firmware toggles the pitch
/// after a short wait so a stock toggle and the firmware toggle never happen
/// twice. Also remembers the last live pitch played on the target track; this
/// runs on every settings poll so the last-note memory is kept while the
/// 64-step page is closed.
const u32 kSeqStockWaitUs = 30000u;
/// @brief Seq Poll Notes.
void seqPollNotes()
{
    const u32 target = seqTargetTrack();
    if (target < kKeysTracks) {
        u32 targetLive[4];
        u32 lastPitch = 0;
        seqLiveNotes(target, targetLive, lastPitch);
        if (lastPitch < 128u) {
            seq_last_note[target] = static_cast<u8>(lastPitch + 1u);
        }
    }
    if (!seqHoldLive()) {
        return;
    }
    u32 live[4];
    u32 ignored = 0;
    seqLiveNotes(seq_hold_track, live, ignored);
    const bool haveClock = clock_us != 0;
    for (u32 wordIndex = 0; wordIndex < 4; ++wordIndex) {
        const u32 liveWord = live[wordIndex];
        u32 gone = (static_cast<u32>(seq_seen_mask[wordIndex]) |
                    static_cast<u32>(seq_pending_mask[wordIndex])) &
                   ~liveWord;
        seq_seen_mask[wordIndex] &= static_cast<u8>(~gone);
        seq_pending_mask[wordIndex] &= static_cast<u8>(~gone);
        seq_pending_had[wordIndex] &= static_cast<u8>(~gone);
        for (u32 bitIndex = 0; bitIndex < 32u; ++bitIndex) {
            const u32 bit = 1u << bitIndex;
            if (!(seq_pending_mask[wordIndex] & bit)) {
                continue;
            }
            const u32 pitch = wordIndex * 32u + bitIndex;
            const bool had = (seq_pending_had[wordIndex] & bit) != 0;
            if (seqHeldStepHasPitch(pitch) != had) {
                // Stock toggled the note on the XY's held step itself.
                seq_pending_mask[wordIndex] &= static_cast<u8>(~bit);
                seq_seen_mask[wordIndex] |= static_cast<u8>(bit);
                seq_hold_modified = 1;
                continue;
            }
            if (haveClock && (clock_us - seq_pending_us) < kSeqStockWaitUs) {
                continue;
            }
            seqTogglePitchOnHeldStep(pitch);
            seq_pending_mask[wordIndex] &= static_cast<u8>(~bit);
            seq_seen_mask[wordIndex] |= static_cast<u8>(bit);
        }
        const u32 fresh = liveWord & ~(static_cast<u32>(seq_seen_mask[wordIndex]) |
                                       static_cast<u32>(seq_pending_mask[wordIndex]));
        if (!fresh) {
            continue;
        }
        for (u32 bitIndex = 0; bitIndex < 32u; ++bitIndex) {
            const u32 bit = 1u << bitIndex;
            if (!(fresh & bit)) {
                continue;
            }
            seq_pending_mask[wordIndex] |= static_cast<u8>(bit);
            if (seqHeldStepHasPitch(wordIndex * 32u + bitIndex)) {
                seq_pending_had[wordIndex] |= static_cast<u8>(bit);
            } else {
                seq_pending_had[wordIndex] &= static_cast<u8>(~bit);
            }
        }
        seq_pending_us = clock_us;
    }
}
/// Right-column alternative modes and the 64-step page button.
/// @param row The row value.
void launchGridRow(u32 row)
{
    u32 project;
    if (!loadedProject(project) || row >= 8 || current_page >= kPages ||
        current_bank >= kTrackBanks) {
        return;
    }
    const u32 pattern = current_page * 8u + row;
    if (pattern >= pattern_cc::kPatterns) {
        return;
    }
    bool any = false;
    const u32 selected = selectedTrack();
    for (u32 column = 0; column < 8; ++column) {
        const u32 track = current_bank * 8u + column;
        if (track >= pattern_cc::kTracks) {
            continue;
        }
        if (pattern >= pattern_cc::patternCount(track)) {
            continue;
        }
        pattern_cc::controlChange(pattern_cc::kFirstCc + track, pattern + 1u);
        if (track == selected) {
            setActivePattern(track, pattern);
        }
        any = true;
    }
    (void)any;
}
/// @brief Select Keys Track.
/// @param track Track index (0 to 15).
void selectKeysTrack(u32 track)
{
    if (current_mode != kModeKeys || track >= kKeysTracks) {
        return;
    }
    const u32 stockTrack = byte(OPXY_STOCK(840a0534));
    setSelectedTrack(track);
    if (stockTrack < kKeysTracks && track == stockTrack) {
        keys_track_manual = 0;
        keys_track_manual_stock = 0;
    } else {
        keys_track_manual = 1;
        keys_track_manual_stock = static_cast<u8>(stockTrack < kKeysTracks ? stockTrack : 0xff);
    }
}
/// @brief Right Column Alt Press.
/// @param index Index to select or inspect.
void rightColumnAltPress(u32 index)
{
    if (index >= 8) {
        return;
    }
    if (rightMode == kRightModeRows && current_mode == kModePatterns) {
        launchGridRow(index);
    } else if (rightMode == kRightModeTracks && current_mode == kModeKeys) {
        selectKeysTrack(rightTrackPage * 8u + index);
    }
}
/// @brief Right Alt Arrow.
/// @param number MIDI controller number.
void rightAltArrow(u32 number)
{
    if (number == kArrowRight) {
        clearRightMode();
        return;
    }
    if (number == kArrowUp || number == kArrowDown) {
        if (rightMode == kRightModeRows && current_mode == kModePatterns) {
            setPage(pageAfter(number, 1u, current_page));
        } else if (rightMode == kRightModeTracks) {
            rightTrackPage = number == kArrowUp ? 0u : 1u;
        }
    }
}
/// @brief Right Mode Open.
void rightModeOpen()
{
    if (rightMode != kRightModePrimary) {
        return;
    }
    if (current_mode == kModePatterns) {
        rightMode = kRightModeRows;
    } else if (current_mode == kModeKeys) {
        rightMode = kRightModeTracks;
        rightTrackPage = current_track >= 8u ? 1u : 0u;
    } else {
        return;
    }
    endFaderModes();
    pattern_bar_latched = 0;
    pattern_bar_down = 0;
    pattern_mute_latched = 0;
    pattern_mute_down = 0;
    keys_launch_latched = 0;
    keys_launch_down = 0;
    keys_mute_latched = 0;
    keys_mute_down = 0;
    clearDeleteHold();
    clearDoubleState();
    clearSeqPage();
    clearBarHold();
}
/// @brief Seq Page Button.
/// @param value Value to apply.
void seqPageButton(u32 value)
{
    if (current_mode != kModePatterns && current_mode != kModeKeys) {
        return;
    }
    if (value) {
        if (seq_page_down) {
            return;
        }
        endFaderModes();
        pattern_bar_latched = 0;
        pattern_bar_down = 0;
        pattern_mute_latched = 0;
        pattern_mute_down = 0;
        keys_launch_latched = 0;
        keys_launch_down = 0;
        keys_mute_latched = 0;
        keys_mute_down = 0;
        clearDeleteHold();
        clearDoubleState();
        clearBarHold();
        seq_page_down = 1;
        seq_page_press_us = clock_us ? clock_us : 1u;
    } else if (seq_page_down) {
        seq_page_down = 0;
        const bool held = buttonHeldUs(clock_us, seq_page_press_us);
        seq_page_press_us = 0;
        if (!held) {
            seq_page_latched ^= 1;
        }
        if (!(seq_page_latched || seq_page_down)) {
            clearSeqPage();
        }
    }
}
/// @brief Seq Page View Switch.
/// @param number MIDI controller number.
void seqPageViewSwitch(u32 number)
{
    if (number != kArrowUp && number != kArrowDown) {
        return;
    }
    const u8 view = static_cast<u8>(number == kArrowUp ? 0u : 1u);
    if (view == seqPageView) {
        return;
    }
    seqPageView = view;
    clearSeqStepHold();
}
/// @brief Handle Hybrid Controls.
/// @param column Pad column (0 to 8).
/// @param rowUp Pad row counted from the bottom (0 to 8).
/// @return Result of the operation.
bool handleHybridControls(u32 column, u32 rowUp)
{
    const u32 page = keysCornerPageCurrent();
    // The red Undo pad is fixed at column 6 row_up 5 and works on every page.
    if (hybridUndoCell(column, rowUp)) {
        startUndoHold(padIndex(column, rowUp));
        return true;
    }
    if (page == kKeysCornerBars) {
        if (hybridClearNotesCell(column, rowUp)) {
            startClearHold(padIndex(column, rowUp), 1);
            return true;
        }
        if (hybridClearParamsCell(column, rowUp)) {
            startClearHold(padIndex(column, rowUp), 2);
            return true;
        }
        if (hybridDoubleCell(column, rowUp)) {
            startDoublePress(padIndex(column, rowUp));
            return true;
        }
        u32 bar = 0;
        if (hybridBarCell(column, rowUp, bar)) {
            startBarHold(padIndex(column, rowUp), bar);
            return true;
        }
        return false;
    }
    if (page == kKeysCornerArp) {
        if (hybridArpToggleCell(column, rowUp)) {
            toggleHybridArp();
            return true;
        }
        if (hybridArpHoldCell(column, rowUp)) {
            toggleHybridArpHold();
            return true;
        }
        ArpControl control = ArpRateDown;
        if (hybridArpControlCell(column, rowUp, control)) {
            const bool up = control == ArpRateUp || control == ArpTypeUp || control == ArpOctaveUp;
            const u32 slot = (control == ArpRateDown || control == ArpRateUp)   ? 0u
                             : (control == ArpTypeUp || control == ArpTypeDown) ? 1u
                                                                                : 2u;
            stepHybridArpOption(slot, up);
            return true;
        }
        return false;
    }
    if (page == kKeysCornerSnapshot) {
        u32 bank = 0;
        if (hybridSnapshotModulatorCell(column, rowUp, bank)) {
            snapshotModulatorPress(padIndex(column, rowUp), snapshotCellBank(bank, current_track));
            return true;
        }
        u32 slot = 0;
        if (hybridSnapshotCell(column, rowUp, bank, slot)) {
            snapshotPress(padIndex(column, rowUp), snapshotCellBank(bank, current_track), slot);
            return true;
        }
        return false;
    }
    return false;
}
/// Tracks 14..16 top 2x8 menu: Bars controls (no Undo pad) and Snapshot
/// page with parameter snapshots on the left and level snapshots on the right.
/// @param column Pad column (0 to 8).
/// @param rowUp Pad row counted from the bottom (0 to 8).
/// @return Result of the operation.
bool handleCustomMenu(u32 column, u32 rowUp)
{
    if (rowUp < 6) {
        return false;
    }
    const u32 page = keysCornerPageCurrent();
    if (page == kKeysCornerBars) {
        if (hybridClearNotesCell(column, rowUp)) {
            startClearHold(padIndex(column, rowUp), 1);
            return true;
        }
        if (hybridClearParamsCell(column, rowUp)) {
            startClearHold(padIndex(column, rowUp), 2);
            return true;
        }
        if (hybridDoubleCell(column, rowUp)) {
            startDoublePress(padIndex(column, rowUp));
            return true;
        }
        u32 bar = 0;
        if (hybridBarCell(column, rowUp, bar)) {
            startBarHold(padIndex(column, rowUp), bar);
        }
        return true;
    }
    if (page == kKeysCornerSnapshot) {
        u32 bank = 0;
        if (hybridSnapshotModulatorCell(column, rowUp, bank)) {
            snapshotModulatorPress(padIndex(column, rowUp), snapshotCellBank(bank, current_track));
            return true;
        }
        u32 slot = 0;
        if (hybridSnapshotCell(column, rowUp, bank, slot)) {
            snapshotPress(padIndex(column, rowUp), snapshotCellBank(bank, current_track), slot);
            return true;
        }
    }
    return true;
}
/// @brief Toggle Track Mute.
/// @param track Track index (0 to 15).
void toggleTrackMute(u32 track)
{
    u32 project;
    if (!loadedProject(project) || track >= pattern_cc::kTracks) {
        return;
    }
    u32 live;
    if (!sceneLive(project, live)) {
        return;
    }
    const u32 flags = byte(live + kFlagsOffset + track);
    stock<void(u32, u32, u32)>(kMute)(kController, track, muteAfter(flags));
}
/// Scene colour labels belong to the loaded project and clear on a change.
void clearSceneColours()
{
    for (u32 i = 0; i < kSceneUiScenes; ++i) {
        scene_colour[i] = 0;
    }
}
/// @brief Ensure Scene Colours.
/// @param project Project record address.
void ensureSceneColours(u32 project)
{
    const u32 generation = word(kProjectGeneration);
    if (project != scene_colour_project || generation != scene_colour_generation) {
        clearSceneColours();
        scene_colour_project = project;
        scene_colour_generation = generation;
    }
}
/// @brief Scene Colour For.
/// @param project Project record address.
/// @param scene Scene number.
/// @return Result of the operation.
u32 sceneColourFor(u32 project, u32 scene)
{
    if (scene >= kSceneUiScenes) {
        return 0;
    }
    if (project != scene_colour_project || word(kProjectGeneration) != scene_colour_generation) {
        return 0;
    }
    return scene_colour[scene] & 7u;
}
/// @brief Clear Scene Edit.
void clearSceneEdit()
{
    scene_edit_scene = 0xff;
    scene_edit_kind = 0;
}
/// @brief Cancel Scene Label.
void cancelSceneLabel()
{
    label_pad = 0xff;
    label_scene = 0xff;
    label_long = 0;
    label_press_us = 0;
    label_pulse_scene = 0xff;
}
/// @brief Start Scene Label.
/// @param pad Pad identifier or index.
/// @param scene Scene number.
void startSceneLabel(u32 pad, u32 scene)
{
    cancelSceneLabel();
    label_pad = static_cast<u8>(pad);
    label_scene = static_cast<u8>(scene);
    label_press_us = clock_us;
}
/// @brief Refresh Scene Label.
/// @param nowUs Current time in microseconds.
void refreshSceneLabel(u32 nowUs)
{
    if (label_pad == 0xff || label_long) {
        return;
    }
    if (holdTimePassed(nowUs, label_press_us)) {
        label_long = 1;
        label_pulse_scene = label_scene;
    }
}
/// @brief Release Scene Label.
/// @param pad Pad identifier or index.
void releaseSceneLabel(u32 pad)
{
    if (label_pad != pad) {
        return;
    }
    const u32 scene = label_scene;
    const bool cycle = !label_long && scene < kSceneUiScenes;
    cancelSceneLabel();
    if (!cycle) {
        return;
    }
    u32 project;
    if (!loadedProject(project)) {
        return;
    }
    ensureSceneColours(project);
    scene_colour[scene] = static_cast<u8>((scene_colour[scene] + 1u) & 7u);
}
/// @brief Start Scene Delete Press.
/// @param project Project record address.
/// @param pad Pad identifier or index.
/// @param kind The kind value.
/// @param target Target value.
void startSceneDeletePress(u32 project, u32 pad, u32 kind, u32 target)
{
    suppress_pending[pad] = 1;
    scene_delete_press_pad = static_cast<u8>(pad);
    scene_delete_press_target = static_cast<u8>(target);
    scene_delete_press_kind = static_cast<u8>(kind);
    scene_delete_press_us = clock_us;
    scene_delete_project = project;
    scene_delete_generation = word(kProjectGeneration);
}
/// A scene slot is used once stock's scene-used byte (+0x20) is set.
/// @param project Project record address.
/// @param scene Scene number.
/// @return Result of the operation.
bool sceneUsed(u32 project, u32 scene)
{
    return scene < kScenes &&
           byte(project + kSceneOffset + scene * kSceneBytes + kSceneUsedOffset) != 0;
}
/// Save the current live scene record (patterns and mutes) into one scene slot.
/// @param project Project record address.
/// @param target Target value.
/// @return Result of the operation.
bool saveSceneSlot(u32 project, u32 target)
{
    const u32 current = byte(project + kSceneByte);
    if (current >= kScenes || target >= kSceneUiScenes) {
        return false;
    }
    const u32 source = project + kSceneOffset + current * kSceneBytes;
    const u32 dest = project + kSceneOffset + target * kSceneBytes;
    for (u32 i = 0; i < kSceneBytes; ++i) {
        *at<u8>(dest + i) = byte(source + i);
    }
    *at<u8>(dest + kSceneUsedOffset) = 1;
    stock<void()>(kProjectDirty)();
    return true;
}
/// Save to the lowest scene slot (0..98) that is not used and not current.
/// @param project Project record address.
/// @return Result of the operation.
bool saveSceneLowest(u32 project)
{
    const u32 current = byte(project + kSceneByte);
    for (u32 scene = 0; scene < kSceneUiScenes; ++scene) {
        if (scene == current || sceneUsed(project, scene)) {
            continue;
        }
        return saveSceneSlot(project, scene);
    }
    return false;
}
/// @brief Scene For Pad Current.
/// @param column Pad column (0 to 8).
/// @param rowUp Pad row counted from the bottom (0 to 8).
/// @return Result of the operation.
u32 sceneForPadCurrent(u32 column, u32 rowUp)
{
    u32 scene = 0xffffffffu;
    if (!sceneForPad(column, rowUp, pattern_cc::sceneOrder(), scene_page_index, scene)) {
        return 0xffffffffu;
    }
    return scene;
}
/// Active song: project +7 low nibble is the song index, bit 4 clears song
/// playback. Songs are 0x68 bytes at project + 0x5401bc: 96 scene bytes, the
/// length word at +0x60. The controller's song position word (+0x3064) holds
/// the next entry stock reads, so the entry playing now is position - 1 once
/// playback has moved on, and entry 0 at position 0.
/// @param project Project record address.
/// @param song Song slot number.
/// @param length Length in steps or bars.
/// @return Result of the operation.
bool songSelected(u32 project, u32& song, u32& length)
{
    const u32 selector = byte(project + 7u);
    song = selector & 0x0fu;
    if (song >= kSongCount) {
        return false;
    }
    length = word(project + kSongOffset + song * kSongBytes + kSongLengthOffset);
    if (length > kSongEntries) {
        length = kSongEntries;
    }
    return true;
}
/// @brief Song Base.
/// @param project Project record address.
/// @param song Song slot number.
/// @return Result of the operation.
u32 songBase(u32 project, u32 song)
{
    return project + kSongOffset + song * kSongBytes;
}
/// @brief Song Entry At.
/// @param project Project record address.
/// @param slot Slot number.
/// @param scene Scene number.
/// @return Result of the operation.
bool songEntryAt(u32 project, u32 slot, u32& scene)
{
    u32 song = 0;
    u32 length = 0;
    if (!songSelected(project, song, length) || slot >= length || slot >= kSongEntries) {
        return false;
    }
    scene = byte(songBase(project, song) + slot);
    return true;
}
/// @brief Song Playhead Slot.
/// @param project Project record address.
/// @param slot Slot number.
/// @return Result of the operation.
bool songPlayheadSlot(u32 project, u32& slot)
{
    if (byte(project + 7u) & 0x10u) {
        return false;
    }
    u32 song = 0;
    u32 length = 0;
    if (!songSelected(project, song, length) || !length) {
        return false;
    }
    const u32 position = word(kSongPosition);
    if (position > length) {
        return false;
    }
    const u32 entry = position ? position - 1u : 0u;
    if (entry >= length || entry >= kSceneSongSlots) {
        return false;
    }
    slot = entry;
    return true;
}
/// Song edits go through stock's insert/remove helpers, which refuse edits while
/// project +7 bit 4 (Scene mode) is set. Clear it first so the edit also puts
/// the XY in Song mode and the song view can show the change.
/// @param project Project record address.
/// @param position The position value.
/// @param scene Scene number.
/// @return Result of the operation.
bool songInsertScene(u32 project, u32 position, u32 scene)
{
    u32 song = 0;
    u32 length = 0;
    if (!songSelected(project, song, length) || scene >= kScenes) {
        return false;
    }
    if (position > length || length >= kSongEntries || length >= kSceneSongSlots) {
        return false;
    }
    stock<void()>(kSongModeClear)();
    stock<void(u32, u32)>(kSongInsert)(position, scene);
    stock<void()>(kSongRedraw)();
    return true;
}
/// @brief Song Remove Slot.
/// @param project Project record address.
/// @param index Index to select or inspect.
/// @return Result of the operation.
bool songRemoveSlot(u32 project, u32 index)
{
    u32 song = 0;
    u32 length = 0;
    if (!songSelected(project, song, length) || index >= length) {
        return false;
    }
    stock<void()>(kSongModeClear)();
    stock<void(u32)>(kSongRemove)(index);
    stock<void()>(kSongRedraw)();
    return true;
}
/// Delete a saved scene: remove all its song entries, zero its record (so the
/// scene cannot come back) and clear its used byte.
/// @param project Project record address.
/// @param scene Scene number.
/// @return Result of the operation.
bool deleteSceneSlot(u32 project, u32 scene)
{
    if (scene >= kSceneUiScenes || !sceneUsed(project, scene)) {
        return false;
    }
    u32 song = 0;
    u32 length = 0;
    if (songSelected(project, song, length)) {
        const u32 base = songBase(project, song);
        for (u32 i = length; i-- > 0;) {
            if (byte(base + i) != scene) {
                continue;
            }
            stock<void()>(kSongModeClear)();
            stock<void(u32)>(kSongRemove)(i);
        }
    }
    const u32 record = project + kSceneOffset + scene * kSceneBytes;
    for (u32 i = 0; i < kSceneUsedOffset; ++i) {
        *at<u8>(record + i) = 0;
    }
    *at<u8>(record + kSceneUsedOffset) = 0;
    if (scene_colour_project == project && word(kProjectGeneration) == scene_colour_generation) {
        scene_colour[scene] = 0;
    }
    stock<void()>(kProjectDirty)();
    stock<void()>(kSongRedraw)();
    return true;
}
/// @brief Song Slot State For.
/// @param project Project record address.
/// @param column Pad column (0 to 8).
/// @param rowUp Pad row counted from the bottom (0 to 8).
/// @return Result of the operation.
u32 songSlotStateFor(u32 project, u32 column, u32 rowUp)
{
    u32 slot = 0;
    if (!songSlotCell(column, rowUp, slot)) {
        return 0;
    }
    u32 song = 0;
    u32 length = 0;
    if (!songSelected(project, song, length)) {
        return 0;
    }
    if (scene_delete_pad != 0xff && scene_delete_kind == 2 && scene_delete_target == slot &&
        slot < length) {
        return 1u | kLedSongSlot | kLedSceneDelete;
    }
    if (scene_pad_held != 0xff && slot == length && length < kSceneSongSlots &&
        length < kSongEntries) {
        return 1u | kLedSongSlot | kLedSongNext;
    }
    if (slot >= length) {
        return 0;
    }
    const u32 scene = byte(songBase(project, song) + slot);
    u32 state = 1u | kLedSongSlot;
    if (scene < kSceneUiScenes) {
        state |= sceneColourFor(project, scene) << kLedSceneColourShift;
        if (label_pulse_scene == scene) {
            state |= kLedScenePulse;
        }
    }
    const u32 queuedSong = pattern_cc::queuedSong();
    if (queuedSong && queuedSong == slot + 1u) {
        state |= kLedSceneQueued;
    }
    u32 playhead = 0;
    if (songPlayheadSlot(project, playhead) && playhead == slot) {
        state |= kLedSongPlayhead;
    }
    return state;
}
/// @brief Scene Pad State For.
/// @param project Project record address.
/// @param order The order value.
/// @param current The current value.
/// @param column Pad column (0 to 8).
/// @param rowUp Pad row counted from the bottom (0 to 8).
/// @return Result of the operation.
u32 scenePadStateFor(u32 project, u32 order, u32 current, u32 column, u32 rowUp)
{
    if (rowUp >= 4) {
        return songSlotStateFor(project, column, rowUp);
    }
    u32 scene = 0;
    if (column >= 8 || !sceneForPad(column, rowUp, order, scene_page_index, scene) ||
        scene >= kSceneUiScenes) {
        return 0;
    }
    const bool used = sceneUsed(project, scene);
    const u32 colour = sceneColourFor(project, scene) << kLedSceneColourShift;
    if (scene_delete_pad != 0xff && scene_delete_kind == 1 && scene == scene_delete_target) {
        return used ? (1u | kLedSceneUsed | kLedSceneDelete | colour) : 0u;
    }
    const bool queued = pattern_cc::queuedScene() == scene + 1u;
    if (queued) {
        return 1u | kLedSceneQueued | (used ? kLedSceneUsed : 0u) |
               (scene == current ? kLedSceneCurrent : 0u) | colour |
               (label_pulse_scene == scene ? kLedScenePulse : 0u);
    }
    if (!used) {
        return 0;
    }
    u32 state = sceneLedState(scene == current, true) | colour;
    if (label_pulse_scene == scene) {
        state |= kLedScenePulse;
    }
    return state;
}
/// @brief Scene Pad State.
/// @param column Pad column (0 to 8).
/// @param rowUp Pad row counted from the bottom (0 to 8).
/// @return Result of the operation.
u32 scenePadState(u32 column, u32 rowUp)
{
    u32 project;
    if (!loadedProject(project)) {
        return 0;
    }
    return scenePadStateFor(project, pattern_cc::sceneOrder(), byte(project + kSceneByte), column,
                            rowUp);
}
/// @brief Is Send Mode.
/// @param mode Mode to use.
/// @return Result of the operation.
bool isSendMode(u32 mode)
{
    return mode == kPatternSendModeFx1 || mode == kPatternSendModeFx2;
}
/// @brief Send Parameter Index.
/// @param mode Mode to use.
/// @return Result of the operation.
u32 sendParameterIndex(u32 mode)
{
    return mode == kPatternSendModeFx1 ? kPatternSend1Param : kPatternSend2Param;
}
/// @brief Fader Parameter Index.
/// @param mode Mode to use.
/// @return Result of the operation.
u32 faderParameterIndex(u32 mode)
{
    return isSendMode(mode) ? sendParameterIndex(mode) : kPatternVolumeParam;
}
/// @brief Track Parameter.
/// @param track Track index (0 to 15).
/// @param index Index to select or inspect.
/// @return Result of the operation.
i32 trackParameter(u32 track, u32 index)
{
    return *at<const volatile i32>(kProjectParameters +
                                   static_cast<Address>(track * kTrackParameterWords + index) * 4u);
}
/// @brief Set Live Parameter.
/// @param track Track index (0 to 15).
/// @param index Index to select or inspect.
/// @param value Value to apply.
void setLiveParameter(u32 track, u32 index, i32 value)
{
    stock<void(u32, u32, u32, i32)>(kSetParameterLive)(kProjectBase, track, index, value);
}
/// @brief Set Stored Parameter.
/// @param track Track index (0 to 15).
/// @param index Index to select or inspect.
/// @param value Value to apply.
void setStoredParameter(u32 track, u32 index, i32 value)
{
    stock<void(u32, u32, u32, i32)>(kSetParameter)(kProjectBase, track, index, value);
}
/// @brief Keys Column8 View For Mode.
/// @param mode Mode to use.
/// @return Result of the operation.
u32 keysColumn8ViewForMode(u32 mode)
{
    if (mode == kPatternSendModeFx1) {
        return kKeysColumn8Send1;
    }
    if (mode == kPatternSendModeFx2) {
        return kKeysColumn8Send2;
    }
    if (mode == kPatternSendModeVolume) {
        return kKeysColumn8Volume;
    }
    return kKeysColumn8Blank;
}
/// @brief Keys Column8 View For Cc.
/// @param number MIDI controller number.
/// @return Result of the operation.
u32 keysColumn8ViewForCc(u32 number)
{
    return keysColumn8ViewForMode(faderModeForCc(number));
}
/// @brief Keys Column8 Active.
/// @return Result of the operation.
bool keysColumn8Active()
{
    if (!pattern_cc::enabled() || current_mode != kModeKeys) {
        return false;
    }
    if (current_track >= kKeysTracks) {
        return false;
    }
    if (customKeysTrack(current_track)) {
        return true;
    }
    if (drumTrack()) {
        return true;
    }
    return keys_page_layout != 0;
}
/// Shift + Right cycles column 8 forward through its views.
/// @param direction The direction value.
void keysColumn8Cycle(i32 direction)
{
    if (!keysColumn8Active()) {
        return;
    }
    keys_column8_page = static_cast<u8>(keysColumn8Step(keysColumn8(), direction));
}
/// Patterns page shown by the Keys launch overlay: 0 for patterns 1..8, 1 for
/// patterns 9..16. The page follows the active pattern on the track (the
/// last-triggered pattern cache, or the track's current pattern when the cache
/// has no valid pattern for this track). While Shift is held and the track has
/// 8 to 15 patterns, it shows the page with the next create slot (patterns
/// 9..16) so pattern 9 and later can be added.
/// @param track Track index (0 to 15).
/// @return Result of the operation.
u32 keysLaunchPageFor(u32 track)
{
    const u32 count = pattern_cc::patternCount(track);
    if (shift_pad_held && count >= 8u && count < pattern_cc::kPatterns) {
        return 1u;
    }
    u32 active = 0;
    u32 project;
    if (loadedProject(project) && active_pattern_valid && active_pattern_project == project &&
        active_pattern_track == track && active_pattern_index < count) {
        active = track * 16u + active_pattern_index + 1u;
    } else {
        active = trackPatternValue(track);
    }
    if (!active || (active - 1u) / 16u != track) {
        return 0u;
    }
    return ((active - 1u) % 16u) >= 8u ? 1u : 0u;
}
/// @brief Keys Launch First Pattern.
/// @param track Track index (0 to 15).
/// @return Result of the operation.
u32 keysLaunchFirstPattern(u32 track)
{
    return keysLaunchPageFor(track) * 8u;
}
/// Launch a pattern from the Keys launch overlay (row_up 7 is the top row of
/// the shown page). With Shift held, the next pad creates and launches the next
/// pattern.
/// @param track Track index (0 to 15).
/// @param rowUp Pad row counted from the bottom (0 to 8).
void patternLaunchRow(u32 track, u32 rowUp)
{
    if (rowUp >= 8) {
        return;
    }
    const u32 pattern = keysLaunchFirstPattern(track) + (7u - rowUp);
    const u32 count = pattern_cc::patternCount(track);
    if (pattern < count) {
        setActivePattern(track, pattern);
        pattern_cc::controlChange(pattern_cc::kFirstCc + track, pattern + 1u);
    } else if (pattern == count && count < pattern_cc::kPatterns && shift_pad_held) {
        pattern_cc::queueCreate(track);
        setActivePattern(track, count);
    }
}
/// @brief Keys Column8 Press.
/// @param column Pad column (0 to 8).
/// @param rowUp Pad row counted from the bottom (0 to 8).
void keysColumn8Press(u32 column, u32 rowUp)
{
    if (column != 7 || rowUp >= 8) {
        return;
    }
    const u32 page = keysColumn8();
    if (page == kKeysColumn8None) {
        return;
    }
    if (page == kKeysColumn8Velocity) {
        if (drumTrack()) {
            drum_velocity_option = static_cast<u8>(drumVelocityLevelForRow(rowUp));
        } else {
            keys_velocity_level = static_cast<u8>(rowUp);
        }
        return;
    }
    u32 project;
    if (!loadedProject(project)) {
        return;
    }
    if (page == kKeysColumn8Volume) {
        setStoredParameter(current_track, kPatternVolumeParam, patternVolumeLevelWord(rowUp));
    } else if (page == kKeysColumn8Send1) {
        setStoredParameter(current_track, kPatternSend1Param, patternSendLevelWord(rowUp));
    } else if (page == kKeysColumn8Send2) {
        setStoredParameter(current_track, kPatternSend2Param, patternSendLevelWord(rowUp));
    }
}
/// @brief Clear Fader Hold.
void clearFaderHold()
{
    fader_hold.mode = 0;
    fader_hold.changed = 0;
    fader_hold.project = 0;
    fader_hold.generation = 0;
}
/// @brief Restore Fader Hold.
void restoreFaderHold()
{
    const u32 mode = fader_hold.mode;
    if (!mode) {
        return;
    }
    u32 project;
    if (loadedProject(project) && faderRestoreAllowed(project, word(kProjectGeneration),
                                                      fader_hold.project, fader_hold.generation)) {
        const u32 index = faderParameterIndex(mode);
        for (u32 track = 0; track < pattern_cc::kTracks; ++track) {
            if (trackParameter(track, index) != fader_hold.saved[track]) {
                setLiveParameter(track, index, fader_hold.saved[track]);
            }
        }
    }
    clearFaderHold();
}
/// Restore one saved send for a column when its row's hold count reaches zero.
/// @param column Pad column (0 to 8).
/// @param send1 The send1 value.
void restorePerfSendOne(u32 column, bool send1)
{
    volatile PerfSendHold& hold = perf_send_hold[column];
    const u32 project = hold.project;
    const u32 generation = hold.generation;
    const i32 saved = send1 ? hold.saved1 : hold.saved2;
    const u32 param = send1 ? kPatternSend1Param : kPatternSend2Param;
    if (!hold.count1 && !hold.count2) {
        hold.project = 0;
        hold.generation = 0;
    }
    u32 current;
    if (!loadedProject(current) ||
        !faderRestoreAllowed(current, word(kProjectGeneration), project, generation)) {
        return;
    }
    if (trackParameter(column, param) != saved) {
        setLiveParameter(column, param, saved);
    }
}
/// @brief Restore Perf Send Track.
/// @param column Pad column (0 to 8).
void restorePerfSendTrack(u32 column)
{
    if (column >= 8) {
        return;
    }
    volatile PerfSendHold& hold = perf_send_hold[column];
    if (!hold.count1 && !hold.count2 && !hold.project) {
        return;
    }
    const u32 project = hold.project;
    const u32 generation = hold.generation;
    const i32 saved1 = hold.saved1;
    const i32 saved2 = hold.saved2;
    hold.count1 = hold.count2 = 0;
    hold.project = 0;
    hold.generation = 0;
    u32 current;
    if (!loadedProject(current) ||
        !faderRestoreAllowed(current, word(kProjectGeneration), project, generation)) {
        return;
    }
    if (trackParameter(column, kPatternSend1Param) != saved1) {
        setLiveParameter(column, kPatternSend1Param, saved1);
    }
    if (trackParameter(column, kPatternSend2Param) != saved2) {
        setLiveParameter(column, kPatternSend2Param, saved2);
    }
}
/// @brief Restore Perf Send Hold.
/// @param pad Pad identifier or index.
void restorePerfSendHold(u32 pad)
{
    if (pad >= kPads || !perf_send_pad[pad]) {
        return;
    }
    perf_send_pad[pad] = 0;
    const u32 column = pad % 8u;
    const u32 rowUp = pad / 8u;
    if (rowUp == kPerformanceSendHighRow) {
        if (!perf_send_hold[column].count1) {
            return;
        }
        --perf_send_hold[column].count1;
        if (!perf_send_hold[column].count1) {
            restorePerfSendOne(column, true);
        }
    } else if (rowUp == kPerformanceSendLowRow) {
        if (!perf_send_hold[column].count2) {
            return;
        }
        --perf_send_hold[column].count2;
        if (!perf_send_hold[column].count2) {
            restorePerfSendOne(column, false);
        }
    }
}
/// @brief Restore Perf Send Holds.
void restorePerfSendHolds()
{
    for (u32 pad = 0; pad < kPads; ++pad) {
        perf_send_pad[pad] = 0;
    }
    for (u32 column = 0; column < 8; ++column) {
        restorePerfSendTrack(column);
    }
}
/// @brief End Fader Modes.
void endFaderModes()
{
    restoreFaderHold();
    restorePerfSendHolds();
    fader_latch = kPatternSendModeOff;
    fader_latch_before = kPatternSendModeOff;
    fader_button = 0;
    keys_fader_button = 0;
    keys_fader_before = 0;
    fader_press_us = 0;
    keys_fader_press_us = 0;
}
/// @brief Clear Pro Key Queue.
void clearProKeyQueue()
{
    pro_key_head = 0;
    pro_key_tail = 0;
}
/// @brief Queue Pro Key.
/// @param key Key number.
/// @param pressed The pressed value.
void queueProKey(u32 key, bool pressed)
{
    const u8 next = static_cast<u8>((pro_key_tail + 1u) % 8u);
    if (next == pro_key_head) {
        return;
    }
    pro_key_queue[pro_key_tail] = static_cast<u16>(key | (pressed ? 0x100u : 0u));
    pro_key_tail = next;
}
/// @brief Flush Pro Keys.
void flushProKeys()
{
    while (pro_key_head != pro_key_tail) {
        const u16 entry = pro_key_queue[pro_key_head];
        pro_key_head = static_cast<u8>((pro_key_head + 1u) % 8u);
        if (!byte(kKeyInputEnabled)) {
            continue;
        }
        u32 event[4] = {entry & 0xffu, (entry & 0x100u) ? 100u : 0u, 0u, 0u};
        stock<void(const u32*)>(kStockKeyDispatch)(event);
    }
}
/// @brief Fader Hold Valid.
/// @return Result of the operation.
bool faderHoldValid()
{
    if (!fader_hold.mode) {
        return false;
    }
    u32 project;
    if (loadedProject(project) && faderRestoreAllowed(project, word(kProjectGeneration),
                                                      fader_hold.project, fader_hold.generation)) {
        return true;
    }
    clearFaderHold(); // project changed: never restore old words
    return false;
}
/// @brief Begin Fader Hold.
/// @param mode Mode to use.
void beginFaderHold(u32 mode)
{
    u32 project;
    if (!loadedProject(project) || !mode) {
        return;
    }
    restoreFaderHold();
    const u32 index = faderParameterIndex(mode);
    fader_hold.project = project;
    fader_hold.generation = word(kProjectGeneration);
    fader_hold.mode = static_cast<u8>(mode);
    fader_hold.changed = 0;
    for (u32 track = 0; track < pattern_cc::kTracks; ++track) {
        const i32 value = trackParameter(track, index);
        fader_hold.saved[track] = value;
        fader_hold.target[track] = value;
    }
}
/// @brief Refresh Fader Hold.
void refreshFaderHold()
{
    if (!faderHoldValid()) {
        return;
    }
    const u32 index = faderParameterIndex(fader_hold.mode);
    for (u32 track = 0; track < pattern_cc::kTracks; ++track) {
        if (trackParameter(track, index) != fader_hold.target[track]) {
            setLiveParameter(track, index, fader_hold.target[track]);
        }
    }
}
/// @brief Fader Button Press.
/// @param number MIDI controller number.
void faderButtonPress(u32 number)
{
    if (fader_button) {
        return;
    }
    fader_button = static_cast<u8>(number);
    fader_latch_before = fader_latch;
    fader_latch = kPatternSendModeOff;
    fader_press_us = clock_us;
    beginFaderHold(faderModeForCc(number));
}
/// @brief Button Release Held.
/// @param nowUs Current time in microseconds.
/// @param pressUs Time in microseconds.
/// @return Result of the operation.
bool buttonReleaseHeld(u32 nowUs, u32 pressUs)
{
    if (!nowUs || !pressUs) {
        return false;
    }
    const u32 elapsed = nowUs - pressUs;
    return elapsed >= buttonHoldUs() && elapsed < 0x80000000u;
}
/// @brief Fader Button Release.
/// @param number MIDI controller number.
void faderButtonRelease(u32 number)
{
    if (fader_button != number) {
        return;
    }
    const bool changed = fader_hold.mode && fader_hold.changed;
    const bool held = buttonReleaseHeld(clock_us, fader_press_us);
    restoreFaderHold();
    // A short tap latches the page; holding the button shows the temporary
    // fader page and hides it again on release when nothing was changed.
    if (!changed && !held) {
        fader_latch = static_cast<u8>(faderToggleAfter(fader_latch_before, number));
    }
    fader_latch_before = kPatternSendModeOff;
    fader_button = 0;
    fader_press_us = 0;
}
/// @brief Handle Fader Button.
/// @param number MIDI controller number.
/// @param value Value to apply.
void handleFaderButton(u32 number, u32 value)
{
    if (value) {
        faderButtonPress(number);
    } else {
        faderButtonRelease(number);
    }
}
/// @brief Keys Fader Temp.
/// @return Result of the operation.
bool keysFaderTemp()
{
    return keys_fader_button && fader_hold.mode && faderHoldValid();
}
/// @brief Keys Fader Button Press.
/// @param number MIDI controller number.
void keysFaderButtonPress(u32 number)
{
    if (keys_fader_button || !keysColumn8Active()) {
        return;
    }
    const u32 mode = faderModeForCc(number);
    if (!mode) {
        return;
    }
    // Opening a Keys fader view closes a latched or held launch overlay, the
    // same rule as the Launchpad extension and emulator.
    keys_launch_latched = 0;
    keys_launch_down = 0;
    keys_launch_press_us = 0;
    keys_fader_button = static_cast<u8>(number);
    keys_fader_before = static_cast<u8>(keysColumn8());
    keys_fader_press_us = clock_us;
    beginFaderHold(mode);
    if (!fader_hold.mode) {
        keys_fader_button = 0;
        keys_fader_before = 0;
        keys_fader_press_us = 0;
    }
}
/// @brief Keys Fader Button Release.
/// @param number MIDI controller number.
void keysFaderButtonRelease(u32 number)
{
    if (keys_fader_button != number) {
        return;
    }
    const bool hadHold = fader_hold.mode != 0;
    const bool changed = hadHold && fader_hold.changed;
    const bool held = buttonReleaseHeld(clock_us, keys_fader_press_us);
    const u32 before = keys_fader_before;
    restoreFaderHold();
    if (hadHold && !changed && !held) {
        const u32 target = keysColumn8ViewForCc(number);
        keys_column8_page = static_cast<u8>(before == target ? kKeysColumn8Blank : target);
    } else {
        keys_column8_page = static_cast<u8>(before);
    }
    keys_fader_button = 0;
    keys_fader_before = 0;
    keys_fader_press_us = 0;
}
/// @brief Keys Handle Fader Button.
/// @param number MIDI controller number.
/// @param value Value to apply.
void keysHandleFaderButton(u32 number, u32 value)
{
    if (value) {
        keysFaderButtonPress(number);
    } else {
        keysFaderButtonRelease(number);
    }
}
/// @brief Apply Keys Fader Pad.
/// @param rowUp Pad row counted from the bottom (0 to 8).
void applyKeysFaderPad(u32 rowUp)
{
    if (!keys_fader_button || !fader_hold.mode) {
        return;
    }
    if (!keysColumn8Active() || current_track >= kKeysTracks) {
        return;
    }
    if (!faderHoldValid()) {
        return;
    }
    if (rowUp >= kPatternVolumeLevels) {
        return;
    }
    const i32 value = fader_hold.mode == kPatternSendModeVolume ? patternVolumeLevelWord(rowUp)
                                                                : patternSendLevelWord(rowUp);
    if (value != fader_hold.target[current_track]) {
        fader_hold.changed = 1;
    }
    fader_hold.target[current_track] = value;
    setLiveParameter(current_track, faderParameterIndex(fader_hold.mode), value);
}
/// @brief Keys Column8 Pad Press.
/// @param rowUp Pad row counted from the bottom (0 to 8).
void keysColumn8PadPress(u32 rowUp)
{
    if (keys_fader_button) {
        applyKeysFaderPad(rowUp);
        return;
    }
    keysColumn8Press(7, rowUp);
}
/// @brief Button Held Us.
/// @param nowUs Current time in microseconds.
/// @param startUs Start time in microseconds.
/// @return Result of the operation.
bool buttonHeldUs(u32 nowUs, u32 startUs)
{
    if (!nowUs || !startUs) {
        return false;
    }
    const u32 elapsed = nowUs - startUs;
    return elapsed >= buttonHoldUs() && elapsed < 0x80000000u;
}
/// @brief Pattern Bar View Active.
/// @return Result of the operation.
bool patternBarViewActive()
{
    return pattern_cc::enabled() &&
           (current_mode == kModePatterns || current_mode == kModeScenes) &&
           (pattern_bar_latched || pattern_bar_down);
}
/// @brief Pattern Mute View Active.
/// @return Result of the operation.
bool patternMuteViewActive()
{
    return pattern_cc::enabled() &&
           (current_mode == kModePatterns || current_mode == kModeScenes) &&
           (pattern_mute_latched || pattern_mute_down);
}
/// @brief Keys Pattern Launch Active.
/// @return Result of the operation.
bool keysPatternLaunchActive()
{
    return pattern_cc::enabled() && current_mode == kModeKeys && keysColumn8Active() &&
           (keys_launch_latched || keys_launch_down);
}
/// Launchpad Pro MK3 bottom-row Track Select buttons (CC 101..108). In the
/// mute view they toggle the mute of the matching track in the current bank;
/// in Keys mode they select that Keys track (Shift picks tracks 9..16).
/// @param index Index to select or inspect.
void proTrackSelect(u32 index)
{
    if (index >= 8) {
        return;
    }
    if (patternMuteViewActive() && current_bank < kTrackBanks) {
        const u32 track = current_bank * 8u + index;
        if (track < pattern_cc::kTracks) {
            toggleTrackMute(track);
        }
        return;
    }
    if (current_mode == kModeKeys) {
        selectKeysTrack((shift_pad_held ? 8u : 0u) + index);
    }
}
/// @brief Pattern Bottom Pad.
/// @param column Pad column (0 to 8).
void patternBottomPad(u32 column)
{
    if (column >= 8) {
        return;
    }
    if (patternBarViewActive()) {
        const u32 active = activePatternValue();
        if (!active) {
            return;
        }
        const u32 index = active - 1u;
        pattern_cc::queueLength(index / 16u, index % 16u, column + 1u);
        return;
    }
    if (patternMuteViewActive() && current_bank < kTrackBanks) {
        const u32 track = current_bank * 8u + column;
        if (track < pattern_cc::kTracks) {
            toggleTrackMute(track);
        }
    }
}
/// Right-column Performance pad: a quick tap opens and keeps Performance
/// open; holding opens it only while held. A tap while already in Performance
/// returns to the mode that opened it.
/// @param value Value to apply.
void performancePadButton(u32 value)
{
    if (current_mode == kModeSettings) {
        return;
    }
    if (value) {
        if (performance_down) {
            return;
        }
        if (current_mode == kModePerformance) {
            performance_press_in_perf = 1;
        } else {
            const u8 from = current_mode;
            setMode(kModePerformance);
            performance_return_mode = from;
            performance_press_in_perf = 0;
        }
        performance_down = 1;
        performance_press_us = clock_us ? clock_us : 1u;
        return;
    }
    if (!performance_down) {
        return;
    }
    performance_down = 0;
    const bool held = buttonHeldUs(clock_us, performance_press_us);
    const bool inPerfPress = performance_press_in_perf != 0;
    performance_press_in_perf = 0;
    performance_press_us = 0;
    if (current_mode != kModePerformance) {
        return;
    }
    if ((inPerfPress && !held) || (!inPerfPress && held)) {
        u8 back = performance_return_mode;
        if (back >= kModes || back == kModePerformance) {
            back = kModePatterns;
        }
        setMode(back);
    }
}
/// Right-column View pad: Pattern view toggles the bottom-row bar length view;
/// Keys mode toggles the column 8 pattern launch overlay. Tap latches, hold is
/// temporary. Opening it ends any fader page.
/// @param value Value to apply.
void rightViewPadButton(u32 value)
{
    if (current_mode == kModePatterns || current_mode == kModeScenes) {
        if (value) {
            if (pattern_bar_down) {
                return;
            }
            endFaderModes();
            pattern_mute_latched = 0;
            pattern_mute_down = 0;
            pattern_bar_down = 1;
            pattern_bar_press_us = clock_us ? clock_us : 1u;
        } else if (pattern_bar_down) {
            pattern_bar_down = 0;
            const bool held = buttonHeldUs(clock_us, pattern_bar_press_us);
            pattern_bar_press_us = 0;
            if (!held) {
                pattern_bar_latched ^= 1;
            }
        }
        return;
    }
    if (current_mode != kModeKeys) {
        return;
    }
    syncKeysTrack();
    if (!keysColumn8Active()) {
        return;
    }
    if (value) {
        if (keys_launch_down) {
            return;
        }
        endFaderModes();
        keys_launch_down = 1;
        keys_launch_press_us = clock_us ? clock_us : 1u;
    } else if (keys_launch_down) {
        keys_launch_down = 0;
        const bool held = buttonHeldUs(clock_us, keys_launch_press_us);
        keys_launch_press_us = 0;
        if (!held) {
            keys_launch_latched ^= 1;
        }
    }
}
/// Right-column Mute pad (Pattern view): tap latches or hold shows bottom-row
/// track mute pads.
/// @param value Value to apply.
void patternMutePadButton(u32 value)
{
    if (current_mode != kModePatterns && current_mode != kModeScenes) {
        return;
    }
    if (value) {
        if (pattern_mute_down) {
            return;
        }
        endFaderModes();
        pattern_bar_latched = 0;
        pattern_bar_down = 0;
        pattern_mute_down = 1;
        pattern_mute_press_us = clock_us ? clock_us : 1u;
    } else if (pattern_mute_down) {
        pattern_mute_down = 0;
        const bool held = buttonHeldUs(clock_us, pattern_mute_press_us);
        pattern_mute_press_us = 0;
        if (!held) {
            pattern_mute_latched ^= 1;
        }
    }
}
/// Right-column Mute pad (CC 59) in Keys mode: only the drum page uses it, as
/// a held or tap-latched modifier that mutes drum pads. It is inert on the
/// isomorphic instrument grid and in expanded view.
/// @return Result of the operation.
bool keysMutePageAvailable()
{
    return current_mode == kModeKeys && keysColumn8Active() && drumTrack();
}
/// @brief Keys Mute Active.
/// @return Result of the operation.
bool keysMuteActive()
{
    return keysMutePageAvailable() && (keys_mute_down || keys_mute_latched);
}
/// @brief Keys Mute Pad Button.
/// @param value Value to apply.
void keysMutePadButton(u32 value)
{
    if (!keysMutePageAvailable()) {
        return;
    }
    if (value) {
        if (keys_mute_down) {
            return;
        }
        keys_mute_down = 1;
        keys_mute_press_us = clock_us ? clock_us : 1u;
    } else if (keys_mute_down) {
        keys_mute_down = 0;
        const bool held = buttonHeldUs(clock_us, keys_mute_press_us);
        keys_mute_press_us = 0;
        if (!held) {
            keys_mute_latched ^= 1;
        }
    }
}
/// @brief Shift Pad Button.
/// @param value Value to apply.
void shiftPadButton(u32 value)
{
    shift_pad_held = value ? 1 : 0;
}
/// @brief Scene Button Press.
void sceneButtonPress()
{
    scene_held = 1;
}
/// @brief Scene Button Release.
void sceneButtonRelease()
{
    scene_held = 0;
    if (scene_saved_during_hold) {
        scene_saved_during_hold = 0;
        if (current_mode == kModeScenes) {
            setMode(kModePatterns);
        }
    }
}
/// Session selects Pattern view on release; Performance is on the right-column
/// Performance pad (CC 89).
void sessionButtonPress()
{
    session_down = 1;
}
/// @brief Session Button Release.
void sessionButtonRelease()
{
    if (!session_down) {
        return;
    }
    session_down = 0;
    setMode(sessionReleaseMode(current_mode));
}
/// A pad press on a latched fader page persists the value; on a held button it
/// changes every track column's live word only and is restored on release.
/// @param column Pad column (0 to 8).
/// @param rowUp Pad row counted from the bottom (0 to 8).
void applyFaderPad(u32 column, u32 rowUp)
{
    if (current_bank >= kTrackBanks) {
        return;
    }
    const u32 track = current_bank * 8u + column;
    if (track >= pattern_cc::kTracks) {
        return;
    }
    if (fader_hold.mode) {
        if (!faderHoldValid()) {
            return;
        }
        if (rowUp >= kPatternVolumeLevels) {
            return;
        }
        const i32 value = fader_hold.mode == kPatternSendModeVolume ? patternVolumeLevelWord(rowUp)
                                                                    : patternSendLevelWord(rowUp);
        if (value != fader_hold.target[track]) {
            fader_hold.changed = 1;
        }
        fader_hold.target[track] = value;
        setLiveParameter(track, faderParameterIndex(fader_hold.mode), value);
        return;
    }
    const u32 mode = fader_latch;
    if (!mode) {
        return;
    }
    u32 project;
    if (!loadedProject(project)) {
        return;
    }
    if (mode == kPatternSendModeVolume) {
        if (rowUp >= kPatternVolumeLevels) {
            return;
        }
        setStoredParameter(track, kPatternVolumeParam, patternVolumeLevelWord(rowUp));
        return;
    }
    if (!isSendMode(mode)) {
        return;
    }
    setStoredParameter(track, sendParameterIndex(mode), patternSendLevelWord(rowUp));
}
/// @brief Send Fader Value.
/// @param track Track index (0 to 15).
/// @return Result of the operation.
u32 sendFaderValue(u32 track)
{
    if (track >= pattern_cc::kTracks) {
        return 0xffffffffu;
    }
    if (fader_hold.mode) {
        if (!faderHoldValid()) {
            return 0xffffffffu;
        }
        const i32 value = fader_hold.target[track];
        const u32 word = value < 0 ? 0u : static_cast<u32>(value);
        return fader_hold.mode == kPatternSendModeVolume ? patternVolumeFaderRow(word)
                                                         : patternSendFaderRow(word);
    }
    const u32 mode = fader_latch;
    if (!mode) {
        return 0xffffffffu;
    }
    u32 project;
    if (!loadedProject(project)) {
        return 0xffffffffu;
    }
    const i32 value = trackParameter(track, faderParameterIndex(mode));
    const u32 word = value < 0 ? 0u : static_cast<u32>(value);
    return mode == kPatternSendModeVolume ? patternVolumeFaderRow(word) : patternSendFaderRow(word);
}

/// @brief Held Code.
/// @param note MIDI note number.
/// @return Result of the operation.
u8 heldCode(u32 note)
{
    return static_cast<u8>(note + 1u);
}
/// @brief Held Mapped.
/// @param code The code value.
/// @return Result of the operation.
u32 heldMapped(u8 code)
{
    return code ? static_cast<u32>(code) - 1u : 0xffffffffu;
}
/// True when any held pad maps to this pitch on this track. Used to pick a
/// safe no-op release pitch that cannot collide with a physically held pad.
/// @param pad Pad identifier or index.
/// @param track Track index (0 to 15).
/// @param note MIDI note number.
/// @return Result of the operation.
bool heldPitchElsewhere(u32 pad, u32 track, u32 note)
{
    for (u32 i = 0; i < kPads; ++i) {
        if (i == pad) {
            continue;
        }
        const u8 code = held[i];
        if (!code || heldMapped(code) != note) {
            continue;
        }
        if (heldTrackFor(i) == track) {
            return true;
        }
    }
    return false;
}
/// True when another held pad on this track owns a sounding stock note for the
/// same pitch. Suppressed duplicate pads do not own a note, so they never block
/// a new press on the same pitch.
/// @param pad Pad identifier or index.
/// @param track Track index (0 to 15).
/// @param note MIDI note number.
/// @return Result of the operation.
bool pitchOwnedElsewhere(u32 pad, u32 track, u32 note)
{
    for (u32 i = 0; i < kPads; ++i) {
        if (i == pad || !held_owner[i]) {
            continue;
        }
        const u8 code = held[i];
        if (!code || heldMapped(code) != note) {
            continue;
        }
        if (heldTrackFor(i) == track) {
            return true;
        }
    }
    return false;
}
/// A release that should do nothing still reaches stock's release handler. Use
/// a pitch that is neither active nor held on the selected track so the stock
/// note-off is a no-op; if every pitch is active, 0xff is never a stock note.
/// @return Result of the operation.
u32 safeReleasePitch()
{
    for (u32 note = 128; note-- > 0;) {
        if (noteActive(current_track, note)) {
            continue;
        }
        if (noteInTable(current_track, note)) {
            continue;
        }
        if (heldPitchElsewhere(kPads, current_track, note)) {
            continue;
        }
        return note;
    }
    // Every pitch is active or held. Stay inside 0..127: 0xff would make
    // stock's gate-map clear touch the next track's byte.
    return 127u;
}
/// @brief Suppress Release.
/// @param record Record address or identifier.
void suppressRelease(u8* record)
{
    record[1] = static_cast<u8>(safeReleasePitch());
    record[0x11] = static_cast<u8>(record[0x11] | 1u);
}
/// @brief Silence Note.
/// @param record Record address or identifier.
void silenceNote(u8* record)
{
    record[2] = 0;
    record[0x11] = static_cast<u8>(record[0x11] & 0xfe);
}
/// @brief Suppress Note On.
/// @param record Record address or identifier.
/// @param pad Pad identifier or index.
/// @return Result of the operation.
u32 suppressNoteOn(u8* record, u32 pad)
{
    // Velocity 0 sends stock down its release path; note_off recognises the
    // pad's pending marker and turns that synthetic release into a no-op.
    suppress_pending[pad] = 1;
    silenceNote(record);
    return current_track;
}
} // namespace

bool heldOnTrack(u32 track, u32 note)
{
    for (u32 i = 0; i < kPads; ++i) {
        if (!held_owner[i]) {
            continue;
        }
        const u8 code = held[i];
        if (!code || heldMapped(code) != note) {
            continue;
        }
        if (heldTrackFor(i) == track) {
            return true;
        }
    }
    return false;
}

u32 keysCorner()
{
    if (!keysColumn8Active()) {
        return kKeysCornerNone;
    }
    return keysCornerPageCurrent();
}
u32 keysMute()
{
    return keysMuteActive() ? 1u : 0u;
}
u32 keysMuteAvailable()
{
    return keysMutePageAvailable() ? 1u : 0u;
}
u32 patternBarView()
{
    return patternBarViewActive() ? 1u : 0u;
}
u32 patternMuteView()
{
    return patternMuteViewActive() ? 1u : 0u;
}
u32 keysPatternLaunch()
{
    return keysPatternLaunchActive() ? 1u : 0u;
}
u32 keysPatternLaunchPage()
{
    if (!keysPatternLaunchActive()) {
        return 0u;
    }
    return keysLaunchPageFor(current_track);
}
u32 patternRemainingTicks(u32 track)
{
    return pattern_cc::patternRemainingTicks(track);
}
u32 patternRemainingUs(u32 track)
{
    const u32 ticks = pattern_cc::patternRemainingTicks(track);
    const u32 bpm = project_bpm_x10();
    if (!ticks || !bpm) {
        return 0u;
    }
    // ticks * 3125 fits u32 for an 8-bar pattern; / bpm then * 100 gives
    // microseconds without overflowing the 32-bit toolchain.
    return ((ticks * 3125u) / bpm) * 100u;
}
u32 keysColumn8()
{
    if (!keysColumn8Active()) {
        return kKeysColumn8None;
    }
    if (keysFaderTemp()) {
        return keysColumn8ViewForMode(fader_hold.mode);
    }
    const u32 page = keys_column8_page;
    if (page == kKeysColumn8Velocity || page == kKeysColumn8Volume || page == kKeysColumn8Send1 ||
        page == kKeysColumn8Send2) {
        return page;
    }
    return kKeysColumn8Blank;
}
u32 patternCreateShift()
{
    if (!pattern_cc::enabled()) {
        return 0;
    }
    if (current_mode == kModePatterns) {
        return shift_pad_held ? 1u : 0u;
    }
    if (current_mode == kModeKeys && keysPatternLaunchActive()) {
        return shift_pad_held ? 1u : 0u;
    }
    return 0;
}
u32 keysColumn8Fader()
{
    if (!keysColumn8Active() || current_track >= kKeysTracks) {
        return kKeysColumn8None;
    }
    const u32 page = keysColumn8();
    if (page == kKeysColumn8Velocity) {
        return drumTrack() ? drumVelocityFaderRow(drum_velocity_option) : keys_velocity_level;
    }
    u32 index;
    if (page == kKeysColumn8Volume) {
        index = kPatternVolumeParam;
    } else if (page == kKeysColumn8Send1) {
        index = kPatternSend1Param;
    } else if (page == kKeysColumn8Send2) {
        index = kPatternSend2Param;
    } else {
        return kKeysColumn8None;
    }
    i32 value = 0;
    if (keysFaderTemp()) {
        value = fader_hold.target[current_track];
    } else {
        u32 project;
        if (!loadedProject(project)) {
            return kKeysColumn8None;
        }
        value = trackParameter(current_track, index);
    }
    const u32 word = value < 0 ? 0u : static_cast<u32>(value);
    return page == kKeysColumn8Volume ? patternVolumeFaderRow(word) : patternSendFaderRow(word);
}

u32 brainNote(u32 track, u32 note, const void* flags)
{
    // Stock's Brain map (8d58c250) snaps live notes to the Brain scale. Drum
    // tracks play non-tonal sample notes, and Launchpad-held notes must keep
    // their mapped pitch so the release always matches: both stay unchanged.
    u32 result;
    if (pattern_cc::enabled()) {
        // Track 9 row 4 selects which of tracks 1..8 Brain controls.
        const bool filtered =
            track < kSnapshotFilterTracks && !(brain_track_mask & static_cast<u8>(1u << track));
        const bool held = track < pattern_cc::kTracks && heldOnTrack(track, note);
        const bool drum =
            track < pattern_cc::kTracks && stock<u32(u32)>(OPXY_STOCK(8d5b79f0))(
                                               stock<u32(u32)>(OPXY_STOCK(8d58781c))(track)) != 0;
        if (filtered || held || drum) {
            result = note & 0xffu;
        } else {
            result = stock<u32(u32, u32, const void*)>(OPXY_STOCK(8d58c250))(track, note, flags);
        }
    } else {
        result = stock<u32(u32, u32, const void*)>(OPXY_STOCK(8d58c250))(track, note, flags);
    }
    return result;
}

void releaseScenePadHold(u32 pad)
{
    if (scene_pad_hold_pad != pad) {
        return;
    }
    const u32 scene = scene_pad_held;
    scene_pad_held = 0xff;
    scene_pad_hold_pad = 0xff;
    u32 project;
    if (!scene_pad_appended && !(scene_mod_held & kSceneModifierLabel) && scene < kSceneUiScenes &&
        loadedProject(project) && sceneUsed(project, scene)) {
        pattern_cc::queueScene(scene);
    }
    scene_pad_appended = 0;
}
void releaseHybridPad(u32 pad, u32 column, u32 rowUp)
{
    bool bendUp = false;
    if (!drumTrack() && keys_page_layout && hybridBendCell(column, rowUp, bendUp)) {
        if (bendUp) {
            keys_bend_up = 0;
        } else {
            keys_bend_down = 0;
        }
    }
    snapshotModulatorRelease(static_cast<u8>(pad));
    releaseSnapshotPress(static_cast<u8>(pad));
}
// The mode handlers are separate noinline functions so GCC does not reorder
// one large note handler into a short conditional jump over 1 KiB, which
// bfin-elf-as rejects (pcrel too far). Keep them separate and noinline.
static __attribute__((noinline)) u32 noteOnRelease(u8* record, u32 column, u32 rowUp, u32 pad)
{
    // A Launchpad release (note on, velocity 0): stock takes its release
    // path and calls the note-off handler, which maps the held note back.
    releaseSeqStep(static_cast<u8>(pad));
    if (current_mode == kModeKeys) {
        releaseHybridPad(pad, column, rowUp);
    }
    releaseSceneLabel(pad);
    releaseClearHold(pad);
    releaseUndoHold(pad);
    releaseDoublePress(static_cast<u8>(pad));
    releaseBarHold(static_cast<u8>(pad));
    if (settingsCustomCell(column, rowUp)) {
        custom_edit_held = 0;
    }
    releaseCustomSlotPress(pad);
    releaseSceneDeletePress(pad);
    restorePerfSendHold(pad);
    releaseDeleteHold(pad);
    if (pattern_copy_active && pad == pattern_copy_pad) {
        pattern_copy_active = 0;
        pattern_copy_pad = kNoPad;
        pattern_copy_track = 0;
        pattern_copy_source = 0;
    }
    if (suppress_pending[pad]) {
        suppress_pending[pad] = 0;
    }
    record[0x11] = static_cast<u8>(record[0x11] & 0xfe);
    return current_track;
}
static __attribute__((noinline)) u32 noteOnPerformance(u8* record, u32 column, u32 rowUp, u32 pad)
{
    u32 note = 0;
    i32 sendWord = 0;
    if (performanceCell(column, rowUp, note)) {
        if (held[pad]) {
            return suppressNoteOn(record, pad);
        }
        held[pad] = heldCode(note);
        held_track[pad] = static_cast<u8>(kPunchInTrack);
        held_owner[pad] = 1;
        record[1] = static_cast<u8>(note);
        return kPunchInTrack;
    }
    if (performanceTapeCell(column, rowUp, note)) {
        if (held[pad]) {
            return suppressNoteOn(record, pad);
        }
        held[pad] = heldCode(note);
        held_track[pad] = static_cast<u8>(kTapeTrack);
        held_owner[pad] = 1;
        record[1] = static_cast<u8>(note);
        // The Pro's velocity-sensitive pads play tape keys with live velocity.
        if (launchpad_pro) {
            record[0x11] = static_cast<u8>(record[0x11] & 0xfe);
        }
        return kTapeTrack;
    }
    if (performanceSendCell(column, rowUp, sendWord)) {
        if (perf_send_pad[pad]) {
            return suppressNoteOn(record, pad);
        }
        u32 project;
        if (loadedProject(project)) {
            volatile PerfSendHold& hold = perf_send_hold[column];
            if (!hold.count1 && !hold.count2) {
                hold.project = project;
                hold.generation = word(kProjectGeneration);
                hold.saved1 = trackParameter(column, kPatternSend1Param);
                hold.saved2 = trackParameter(column, kPatternSend2Param);
            }
            perf_send_pad[pad] = 1;
            if (rowUp == kPerformanceSendHighRow) {
                ++hold.count1;
                setLiveParameter(column, kPatternSend1Param, sendWord);
            } else {
                ++hold.count2;
                setLiveParameter(column, kPatternSend2Param, sendWord);
            }
        }
        return suppressNoteOn(record, pad);
    }
    silenceNote(record);
    return current_track;
}
// Tracks 9..16 custom Keys pages.
static __attribute__((noinline)) u32 noteOnCustomKeys(u8* record, u32 column, u32 rowUp, u32 pad)
{
    const u8 liveVelocity = record[2];
    const u32 track = current_track;
    if (!customMenuTrack(track) && column == 7 && keysPatternLaunchActive()) {
        patternLaunchRow(track, rowUp);
        return suppressNoteOn(record, pad);
    }
    if (!customMenuTrack(track) && column == 7 &&
        (keysFaderTemp() || keysColumn8() != kKeysColumn8Blank)) {
        keysColumn8PadPress(rowUp);
        return suppressNoteOn(record, pad);
    }
    if (customMenuTrack(track) && rowUp >= 6) {
        handleCustomMenu(column, rowUp);
        return suppressNoteOn(record, pad);
    }
    if (track == kCustomKeysFirstTrack) {
        // Track 9: Bars controls, Brain enable row, F keyboard and bends.
        if (handleHybridControls(column, rowUp)) {
            return suppressNoteOn(record, pad);
        }
        if (brainTrackCell(column, rowUp)) {
            brain_track_mask ^= static_cast<u8>(1u << column);
            return suppressNoteOn(record, pad);
        }
        u32 note = 0;
        bool black = false;
        if (!brainKeysCell(column, rowUp, static_cast<i32>(key_octaves[track]), note, black)) {
            return suppressNoteOn(record, pad);
        }
        seq_last_note[track] = heldCode(note);
        if (held[pad]) {
            return suppressNoteOn(record, pad);
        }
        held[pad] = heldCode(note);
        held_track[pad] = kCurrentTrackPad;
        held_owner[pad] = 0;
        if (pitchOwnedElsewhere(pad, track, note)) {
            return suppressNoteOn(record, pad);
        }
        held_owner[pad] = 1;
        record[1] = static_cast<u8>(note);
        if (launchpad_pro) {
            if (keysColumn8() == kKeysColumn8Velocity) {
                record[2] = keysVelocityValue(keys_velocity_level);
            } else {
                record[2] = liveVelocity;
            }
        } else {
            record[2] = keysVelocityValue(keys_velocity_level);
        }
        record[0x11] = static_cast<u8>(record[0x11] & 0xfe);
        return track;
    }
    if (track == kCustomKeysFirstTrack + 1u) {
        // Track 10: bottom three rows copy Performance mode's punch-in FX.
        u32 note = 0;
        if (!performanceCell(column, rowUp, note)) {
            return suppressNoteOn(record, pad);
        }
        if (held[pad]) {
            return suppressNoteOn(record, pad);
        }
        seq_last_note[track] = heldCode(note);
        held[pad] = heldCode(note);
        held_track[pad] = static_cast<u8>(kPunchInTrack);
        held_owner[pad] = 1;
        record[1] = static_cast<u8>(note);
        return kPunchInTrack;
    }
    if (track == kCustomKeysFirstTrack + 5u) {
        // Track 14: bottom three rows are the tape keys, rows 3..5 are the
        // three-step tape mix faders for tracks 1..8.
        u32 note = 0;
        if (customTapeKeyCell(column, rowUp, note)) {
            if (held[pad]) {
                return suppressNoteOn(record, pad);
            }
            seq_last_note[track] = heldCode(note);
            held[pad] = heldCode(note);
            held_track[pad] = static_cast<u8>(kTapeTrack);
            held_owner[pad] = 1;
            record[1] = static_cast<u8>(note);
            if (launchpad_pro) {
                record[0x11] = static_cast<u8>(record[0x11] & 0xfe);
            }
            return kTapeTrack;
        }
        u32 step = 0;
        if (tapeMixCell(column, rowUp, step)) {
            u32 project;
            if (loadedProject(project)) {
                setStoredParameter(column, kTapeMixParam, tapeMixLevelWord(step));
            }
        }
        return suppressNoteOn(record, pad);
    }
    if (track == kCustomKeysFirstTrack + 6u || track == kCustomKeysFirstTrack + 7u) {
        // Tracks 15..16: bottom six rows are FX I / FX II send faders for the
        // eight tracks of the selected bank.
        u32 step = 0;
        if (fxSendCell(column, rowUp, step)) {
            u32 project;
            if (loadedProject(project)) {
                const u32 source = static_cast<u32>(fx_fader_bank) * 8u + column;
                if (source < pattern_cc::kTracks) {
                    setStoredParameter(source, fxSendParam(track), fxSendLevelWord(step));
                }
            }
        }
        return suppressNoteOn(record, pad);
    }
    return suppressNoteOn(record, pad);
}
static __attribute__((noinline)) u32 noteOnKeys(u8* record, u32 column, u32 rowUp, u32 pad)
{
    const u8 liveVelocity = record[2];
    if (seqPageActive()) {
        pressSeqStep(column, rowUp);
        return suppressNoteOn(record, pad);
    }
    if (double_armed_pad != 0xff && double_armed_pad != pad) {
        // Any other pad cancels an armed Double and does nothing else.
        clearDoubleState();
        return suppressNoteOn(record, pad);
    }
    if (double_press_pad != 0xff && double_press_pad != pad) {
        clearDoublePress();
    }
    if (bar_hold_pad != 0xff && bar_hold_pad != pad) {
        clearBarHold();
    }
    if (consumeSnapshotDelete(pad, column, rowUp)) {
        return suppressNoteOn(record, pad);
    }
    u32 mapped;
    u32 track = current_track;
    if (customKeysTrack(track)) {
        return noteOnCustomKeys(record, column, rowUp, pad);
    }
    // Column 8 overlays (pattern launch and the mixer/send/velocity faders)
    // cover the two snapshot pads in column 8 while they are active.
    if (column == 7 && keysPatternLaunchActive()) {
        patternLaunchRow(current_track, rowUp);
        return suppressNoteOn(record, pad);
    }
    if (column == 7 && (keysFaderTemp() || keysColumn8() != kKeysColumn8Blank)) {
        keysColumn8PadPress(rowUp);
        return suppressNoteOn(record, pad);
    }
    const bool drum = drumTrack();
    if (drum) {
        if (handleHybridControls(column, rowUp)) {
            return suppressNoteOn(record, pad);
        }
        u32 velocityLevel = 0;
        if (drumVelocityCell(column, rowUp, velocityLevel)) {
            drum_velocity_option = static_cast<u8>(velocityLevel);
            return suppressNoteOn(record, pad);
        }
        // The right-column Mute modifier + drum pad mutes or restores
        // that pad's saved level.
        if (keysMuteActive()) {
            if (drumCell(column, rowUp, mapped) && drumNoteHasSample(track, mapped)) {
                toggleDrumMute(track, mapped);
            }
            return suppressNoteOn(record, pad);
        }
        if (!drumCell(column, rowUp, mapped) || !drumNoteHasSample(track, mapped)) {
            return suppressNoteOn(record, pad);
        }
        if (volumeMuted(drumNoteLevel(track, mapped))) {
            return suppressNoteOn(record, pad);
        }
        seq_last_note[track] = heldCode(mapped);
    } else if (keys_page_layout) {
        if (handleHybridControls(column, rowUp)) {
            return suppressNoteOn(record, pad);
        }
        bool bendUp = false;
        if (hybridBendCell(column, rowUp, bendUp)) {
            if (bendUp) {
                keys_bend_up = 1;
            } else {
                keys_bend_down = 1;
            }
            return suppressNoteOn(record, pad);
        }
        if (!hybridGridCell(column, rowUp)) {
            return suppressNoteOn(record, pad);
        }
        {
            u32 mask = 0;
            const u32 root = resolvedRoot(mask, current_track);
            mapped = keyNoteMask(column, rowUp, root, mask,
                                 static_cast<i32>(key_octaves[current_track]));
            if (mapped > 127u) {
                return suppressNoteOn(record, pad);
            }
        }
    } else {
        u32 mask = 0;
        const u32 root = resolvedRoot(mask, current_track);
        mapped =
            keyNoteMask(column, rowUp, root, mask, static_cast<i32>(key_octaves[current_track]));
        if (mapped > 127u) {
            return suppressNoteOn(record, pad);
        }
    }
    seq_last_note[track] = heldCode(mapped);
    if (held[pad]) {
        return suppressNoteOn(record, pad);
    }
    held[pad] = heldCode(mapped);
    held_track[pad] = kCurrentTrackPad;
    held_owner[pad] = 0;
    if (pitchOwnedElsewhere(pad, track, mapped)) {
        return suppressNoteOn(record, pad);
    }
    held_owner[pad] = 1;
    record[1] = static_cast<u8>(mapped);
    // Drum hits use the selected absolute velocity level from the five-pad
    // column 7 selector (top = maximum, bottom = very low) on both models.
    // Instrument notes: the Mini uses the fixed column 8 velocity level; the
    // Pro is velocity sensitive and uses live velocity unless the column 8
    // Velocity view is open. Clear the fixed-velocity flag so stock uses the
    // record velocity.
    if (drum) {
        record[2] = static_cast<u8>(drumVelocityValue(drum_velocity_option));
    } else if (launchpad_pro) {
        if (keysColumn8() == kKeysColumn8Velocity) {
            record[2] = keysVelocityValue(keys_velocity_level);
        } else {
            record[2] = liveVelocity;
        }
    } else {
        record[2] = keysVelocityValue(keys_velocity_level);
    }
    record[0x11] = static_cast<u8>(record[0x11] & 0xfe);
    return track;
}
static __attribute__((noinline)) u32 noteOnScenes(u8* record, u32 column, u32 rowUp, u32 pad)
{
    suppress_pending[pad] = 1;
    silenceNote(record);
    u32 project;
    if (!loadedProject(project)) {
        return current_track;
    }
    if ((scene_delete_press_pad != 0xff || scene_delete_pad != 0xff) &&
        !projectGenerationMatches(scene_delete_project, scene_delete_generation)) {
        clearSceneDelete();
    }
    u32 slot = 0;
    const bool songSlot = songSlotCell(column, rowUp, slot);
    // Any Scene pad press resolves an armed or pending delete first: the
    // same pad confirms, any other pad cancels and does nothing else.
    if (scene_delete_press_pad != 0xff && scene_delete_press_pad != static_cast<u8>(pad)) {
        clearSceneDelete();
        return current_track;
    }
    if (scene_delete_pad != 0xff) {
        if (songSlot) {
            if (scene_delete_kind == 2 && scene_delete_target == slot &&
                scene_delete_pad == static_cast<u8>(pad)) {
                songRemoveSlot(project, slot);
            }
        } else {
            const u32 scene = sceneForPadCurrent(column, rowUp);
            if (scene_delete_kind == 1 && scene < kSceneUiScenes && scene_delete_target == scene &&
                scene_delete_pad == static_cast<u8>(pad) && sceneUsed(project, scene)) {
                deleteSceneSlot(project, scene);
            }
        }
        clearSceneDelete();
        return current_track;
    }
    // Faders and the bottom-row bar length / mute views work in Scene
    // mode exactly as in Pattern view.
    if (fader_hold.mode || fader_latch) {
        applyFaderPad(column, rowUp);
        return current_track;
    }
    if ((patternBarViewActive() || (patternMuteViewActive() && launchpad_pro == 0)) && rowUp == 0) {
        patternBottomPad(column);
        return current_track;
    }
    // Label blocks play and edits. A tap cycles the scene colour on
    // release; a hold pulses every instance in the song half.
    if (scene_mod_held & kSceneModifierLabel) {
        u32 scene = kSceneUiScenes;
        u32 entry = 0;
        if (songSlot) {
            if (songEntryAt(project, slot, entry) && entry < kSceneUiScenes) {
                scene = entry;
            }
        } else {
            scene = sceneForPadCurrent(column, rowUp);
            if (scene < kSceneUiScenes && !sceneUsed(project, scene)) {
                scene = kSceneUiScenes;
            }
        }
        if (scene < kSceneUiScenes) {
            startSceneLabel(pad, scene);
        }
        return current_track;
    }
    if (songSlot) {
        u32 entry = 0;
        const bool occupied = songEntryAt(project, slot, entry);
        if (shift_pad_held && occupied) {
            startSceneDeletePress(project, pad, 2, slot);
            return current_track;
        }
        if (scene_pad_held != 0xff) {
            if (sceneUsed(project, scene_pad_held) &&
                songInsertScene(project, slot, scene_pad_held)) {
                scene_pad_appended = 1;
            }
            return current_track;
        }
        if (occupied) {
            pattern_cc::queueSong(slot);
        }
        return current_track;
    }
    const u32 scene = sceneForPadCurrent(column, rowUp);
    if (scene >= kSceneUiScenes) {
        return current_track;
    }
    if (scene_held && !sceneUsed(project, scene)) {
        if (saveSceneSlot(project, scene)) {
            scene_saved_during_hold = 1;
        }
    } else if (shift_pad_held && sceneUsed(project, scene)) {
        startSceneDeletePress(project, pad, 1, scene);
    } else {
        scene_pad_held = static_cast<u8>(scene);
        scene_pad_hold_pad = static_cast<u8>(pad);
        scene_pad_appended = 0;
    }
    return current_track;
}
static __attribute__((noinline)) u32 noteOnPatterns(u8* record, u32 column, u32 rowUp, u32 pad)
{
    suppress_pending[pad] = 1;
    silenceNote(record);
    u32 project;
    if (!loadedProject(project)) {
        return current_track;
    }
    if (delete_hold_pad != kNoPad) {
        if (delete_hold_pad == pad) {
            confirmDeleteHold(pad);
            return current_track;
        }
        // Another pad cancels an armed pattern delete and does nothing else.
        if (delete_hold_armed) {
            clearDeleteHold();
            return current_track;
        }
        clearDeleteHold();
    }
    if (seqPageActive()) {
        pressSeqStep(column, rowUp);
        return current_track;
    }
    if (fader_hold.mode || fader_latch) {
        applyFaderPad(column, rowUp);
        return current_track;
    }
    if ((patternBarViewActive() || (patternMuteViewActive() && launchpad_pro == 0)) && rowUp == 0) {
        patternBottomPad(column);
        return current_track;
    }
    u32 track = 0;
    u32 pattern = 0;
    if (!requestForBank(record[1], current_page, current_bank, track, pattern)) {
        return current_track;
    }
    const u32 count = pattern_cc::patternCount(track);
    // Shift + long press on an existing pattern pad arms its deletion. A short
    // Shift tap launches the pattern on release.
    if (shift_pad_held && pattern < count) {
        delete_hold_pad = static_cast<u8>(pad);
        delete_hold_track = static_cast<u8>(track);
        delete_hold_pattern = static_cast<u8>(pattern);
        delete_hold_armed = 0;
        delete_hold_press_us = clock_us;
        delete_hold_project = project;
        delete_hold_generation = word(kProjectGeneration);
        return current_track;
    }
    if (pattern_copy_active && pattern_copy_track == track && pattern != pattern_copy_source) {
        const bool emptyTarget = (pattern == count && count < pattern_cc::kPatterns) ||
                                 (pattern < count && pattern_cc::patternEmpty(track, pattern));
        if (emptyTarget) {
            pattern_cc::queueCopy(track, pattern_copy_source, pattern);
            return current_track;
        }
    }
    if (pattern >= count) {
        // With the Shift pad held, only the next pattern pad (at the count)
        // is green and creates and launches the next pattern.
        if (shift_pad_held && pattern == count && count < pattern_cc::kPatterns) {
            pattern_cc::queueCreate(track);
            setActivePattern(track, count);
        }
        return current_track;
    }
    pattern_copy_active = 1;
    pattern_copy_track = static_cast<u8>(track);
    pattern_copy_source = static_cast<u8>(pattern);
    pattern_copy_pad = static_cast<u8>(pad);
    setActivePattern(track, pattern);
    pattern_cc::controlChange(pattern_cc::kFirstCc + track, pattern + 1);
    return current_track;
}
u32 noteOnImpl(u8* record)
{
    // Launch XY off: MIDI behaves as stock, except User settings mode stays
    // reachable so Launch XY can be turned on again.
    if (!record) {
        return stockChannel(record);
    }
    if (!pattern_cc::enabled() && current_mode != kModeSettings) {
        return stockChannel(record);
    }
    // The message record: status at +0, note at +1, velocity at +2, and the
    // note handler's flags at +0x11 (bit 0 uses velocity 0x7f whatever the
    // record holds). Only a channel 1 note on (0x90) can be a pad.
    if (record[0] != 0x90) {
        return stockChannel(record);
    }
    u32 column;
    u32 rowUp;
    if (!gridCell(record[1], column, rowUp)) {
        return stockChannel(record);
    }
    if (current_mode == kModeKeys) {
        syncKeysTrack();
    }
    const u32 pad = padIndex(column, rowUp);
    const u8 velocity = record[2];
    if (!velocity) {
        return noteOnRelease(record, column, rowUp, pad);
    }
    if (current_mode == kModeSettings) {
        settingsPad(column, rowUp);
        return suppressNoteOn(record, pad);
    }
    if (current_mode == kModePerformance) {
        return noteOnPerformance(record, column, rowUp, pad);
    }
    if (current_mode == kModeKeys) {
        return noteOnKeys(record, column, rowUp, pad);
    }
    if (current_mode == kModeScenes) {
        return noteOnScenes(record, column, rowUp, pad);
    }
    return noteOnPatterns(record, column, rowUp, pad);
}

u32 noteOffImpl(u8* record)
{
    if (!record) {
        return stockChannel(record);
    }
    if (!pattern_cc::enabled() && current_mode != kModeSettings) {
        return stockChannel(record);
    }
    // Launchpad sends releases as note-on status 0x90 with velocity 0, and
    // stock's note-on handler passes that same record to the release handler.
    const bool release = record[0] == 0x80 || (record[0] == 0x90 && record[2] == 0);
    if (!release) {
        return stockChannel(record);
    }
    if (releasing_held) {
        return releasing_track;
    }
    u32 column;
    u32 rowUp;
    if (!gridCell(record[1], column, rowUp)) {
        return stockChannel(record);
    }
    const u32 pad = padIndex(column, rowUp);
    if (current_mode == kModeKeys && !suppress_pending[pad]) {
        releaseHybridPad(pad, column, rowUp);
    }
    if (current_mode == kModeScenes) {
        releaseScenePadHold(pad);
        releaseSceneLabel(pad);
    }
    if (suppress_pending[pad]) {
        // Synthetic release of a press that started no stock note.
        suppress_pending[pad] = 0;
        suppressRelease(record);
        return current_track;
    }
    releaseSeqStep(static_cast<u8>(pad));
    releaseDeleteHold(pad);
    releaseSceneDeletePress(pad);
    releaseClearHold(pad);
    releaseUndoHold(pad);
    releaseDoublePress(static_cast<u8>(pad));
    releaseBarHold(static_cast<u8>(pad));
    if (settingsCustomCell(column, rowUp)) {
        custom_edit_held = 0;
    }
    releaseCustomSlotPress(pad);
    if (current_mode == kModePerformance) {
        restorePerfSendHold(pad);
    }
    if (current_mode == kModePatterns && pattern_copy_active && pad == pattern_copy_pad) {
        pattern_copy_active = 0;
        pattern_copy_pad = kNoPad;
        pattern_copy_track = 0;
        pattern_copy_source = 0;
    }
    const u8 code = held[pad];
    if (!code) {
        // Not a held Keys pad in this table: a duplicate release copy or a pad
        // that started no note. Release nothing on stock.
        suppressRelease(record);
        return current_track;
    }
    const u32 mapped = heldMapped(code);
    const u8 fixedTrack = held_track[pad];
    const bool owner = held_owner[pad] != 0;
    held[pad] = 0;
    held_track[pad] = kCurrentTrackPad;
    held_owner[pad] = 0;
    record[1] = static_cast<u8>(mapped);
    if (!owner) {
        // This pad's note-on was suppressed because another pad owned the
        // pitch. Its release must not cut that note or a newer note.
        suppressRelease(record);
        return current_track;
    }
    if (fixedTrack != kCurrentTrackPad) {
        // Release a punch-in FX or tape key note on its fixed track.
        record[0x11] = static_cast<u8>(record[0x11] & 0xfe);
        return fixedTrack;
    }
    if (current_mode == kModeKeys && arpCaptureRelease(current_track, mapped)) {
        suppressRelease(record);
        return current_track;
    }
    // The pad that started the note always releases it, even if a suppressed
    // duplicate pad still maps to the same pitch (and its release is missing).
    // Keep the selected-track path so the stub sets P1 to 840a0534, as
    // stock's 8d58e2fa does for a track-routed record.
    record[0x11] = static_cast<u8>(record[0x11] | 1u);
    return current_track;
}

u32 noteOff(u8* record)
{
    return noteOffImpl(record);
}

u32 noteOn(u8* record)
{
    return noteOnImpl(record);
}

u32 page()
{
    return current_page;
}
u32 scenePage()
{
    return scene_page_index;
}
u32 sceneModifiers()
{
    return scene_mod_held;
}

void setPage(u32 value)
{
    if (value < kPages) {
        current_page = static_cast<u8>(value);
    }
}

u32 trackBank()
{
    return current_bank;
}

void setTrackBank(u32 value)
{
    if (value < kTrackBanks) {
        current_bank = static_cast<u8>(value);
    }
}

u32 mode()
{
    return current_mode;
}

void setLaunchpadPro(u32 enabled)
{
    const u8 pro = enabled ? 1 : 0;
    if (launchpad_pro == pro) {
        return;
    }
    launchpad_pro = pro;
    clearProKeyQueue();
    shift_pad_held = 0;
}

void setMode(u32 value)
{
    if (value >= kModes || value == current_mode) {
        return;
    }
    endFaderModes();
    releaseHeldNotes();
    clearPatternControls();
    current_mode = static_cast<u8>(value);
    keys_page_layout = 0;
    keys_track_manual = 0;
    keys_track_manual_stock = 0;
    if (current_mode == kModeKeys) {
        syncKeysTrack();
        // Instrument tracks always enter on the hybrid keys page; expanded
        // view is reached only by pressing Keys again in Keys mode.
        applyDefaultKeysLayout();
    }
    clearSettingsQueue();
}

u32 selectedTrack()
{
    const u32 track = byte(OPXY_STOCK(840a0534));
    return track < pattern_cc::kTracks ? track : current_track;
}

u32 keysTrack()
{
    return current_track < kKeysTracks ? current_track : 0;
}

void syncKeysTrack()
{
    if (current_mode != kModeKeys) {
        return;
    }
    const u32 track = byte(OPXY_STOCK(840a0534));
    if (keys_track_manual) {
        // A new XY active track snaps Keys mode back to it and closes the
        // track selector.
        if (track < kKeysTracks && track != keys_track_manual_stock) {
            keys_track_manual = 0;
            keys_track_manual_stock = 0;
            if (rightMode == kRightModeTracks) {
                clearRightMode();
            }
            if (track != current_track) {
                setSelectedTrack(track);
            }
        }
        return;
    }
    if (track < kKeysTracks && track != current_track) {
        setSelectedTrack(track);
    }
}

u32 keysRecording()
{
    return liveRecording() ? 1u : 0u;
}

void releaseHeldNotes()
{
    u8 record[0x14] = {};
    record[0] = 0x80;
    releasing_held = true;
    for (u32 i = 0; i < kPads; ++i) {
        const u8 code = held[i];
        if (!code) {
            continue;
        }
        const u8 mapped = static_cast<u8>(heldMapped(code));
        const u8 fixedTrack = held_track[i];
        const bool owner = held_owner[i] != 0;
        held[i] = 0;
        held_track[i] = kCurrentTrackPad;
        held_owner[i] = 0;
        if (!owner) {
            continue;
        }
        record[1] = mapped;
        record[0x11] = fixedTrack == kCurrentTrackPad ? 1 : 0;
        releasing_track = fixedTrack == kCurrentTrackPad ? current_track : fixedTrack;
        stock<void(u8*)>(kNoteOffHandler)(record);
    }
    releasing_held = false;
}

void setSelectedTrack(u32 value)
{
    if (value >= kKeysTracks) {
        return;
    }
    const bool changed = value != current_track;
    if (changed) {
        endFaderModes();
        releaseHeldNotes();
        clearPadHolds();
        keys_column8_page = kKeysColumn8Blank;
        clearSnapshotHolds();
        clearMorphState();
        clearSnapshotTransition();
        clearRightViews();
        clearSeqStepHold();
        keys_corner_popup_pending = 0;
    }
    current_track = static_cast<u8>(value);
    // A newly selected instrument track starts on the hybrid keys page, not in
    // expanded view.
    if (changed) {
        applyDefaultKeysLayout();
    }
}

u32 activePattern()
{
    return activePatternValue();
}

// Compatibility alias: early extensions asked for the held pattern. The
// active pattern is now always available without holding a pad.
u32 heldPattern()
{
    return activePatternValue();
}

u32 patternBars(u32 track, u32 pattern)
{
    return pattern_cc::patternBars(track, pattern);
}
u32 patternPlayingBar(u32 track)
{
    return pattern_cc::patternPlayingBar(track);
}
u32 currentPattern(u32 track)
{
    const u32 value = trackPatternValue(track);
    return value ? (value - 1u) % 16u : 0xffffffffu;
}
u32 trackMuted(u32 track)
{
    u32 project;
    u32 live;
    if (track >= pattern_cc::kTracks || !loadedProject(project) || !sceneLive(project, live)) {
        return 0;
    }
    return (byte(live + kFlagsOffset + track) & 0x02u) ? 1u : 0u;
}
u32 patternCount(u32 track)
{
    return pattern_cc::patternCount(track);
}
u32 patternHasNotes(u32 track, u32 pattern)
{
    if (track >= pattern_cc::kTracks || pattern >= pattern_cc::kPatterns) {
        return 0;
    }
    if (pattern >= pattern_cc::patternCount(track)) {
        return 0;
    }
    return pattern_cc::patternEmpty(track, pattern) ? 0u : 1u;
}
u32 patternQueued(u32 track)
{
    return pattern_cc::queued(track);
}
u32 sendMode()
{
    if (!pattern_cc::enabled() || (current_mode != kModePatterns && current_mode != kModeScenes)) {
        return kPatternSendModeOff;
    }
    if (fader_hold.mode && faderHoldValid()) {
        return fader_hold.mode;
    }
    return fader_latch;
}
u32 sendFader(u32 track)
{
    if (!pattern_cc::enabled() || (current_mode != kModePatterns && current_mode != kModeScenes)) {
        return 0xffffffffu;
    }
    if (fader_hold.mode && !faderHoldValid()) {
        return 0xffffffffu;
    }
    return sendFaderValue(track);
}
void reset()
{
    resetLaunchpadState();
}

// Kept for compatibility: pattern delete no longer uses a separate view. The
// armed pad pulses red in the normal Pattern view.
u32 patternDeleteView()
{
    return 0;
}
u32 patternDeleteHold()
{
    if (delete_hold_pad == kNoPad || !delete_hold_armed) {
        return 0;
    }
    return static_cast<u32>(delete_hold_track) * 16u + static_cast<u32>(delete_hold_pattern) + 1u;
}
u32 patternLengthHold()
{
    // Pattern length moved to the Keys top-corner bar page; the right-column
    // bars are gone, so there is no armed right-column target to report.
    return 0;
}

u32 keyOctave()
{
    if (current_track >= kKeysTracks) {
        return 0;
    }
    return static_cast<u32>(static_cast<i32>(key_octaves[current_track]));
}

namespace {
/// @brief Key Frame.
struct KeyFrame {
    /// @brief Drum.
    bool drum;
    /// @brief Hybrid.
    bool hybrid;
    /// @brief Custom.
    bool custom;
    /// @brief Track.
    u32 track;
    /// @brief Octave.
    i32 octave;
    /// @brief Root.
    u32 root;
    /// @brief Mask.
    u32 mask;
    /// @brief Muted Mask.
    u32 mutedMask;
    /// @brief Chromatic.
    bool chromatic;
    /// @brief Brain Valid.
    bool brainValid;
    /// @brief Brain Root.
    u32 brainRoot;
    /// @brief Brain Mask.
    u32 brainMask;
    /// @brief Seq Page.
    bool seqPage;
    /// @brief Seq View.
    u8 seqView;
    /// @brief Seq Bars.
    u8 seqBars;
    /// @brief Seq Playing Bar.
    u8 seqPlayingBar;
    /// @brief Seq Playing Step.
    u8 seqPlayingStep;
    /// @brief Seq Bits.
    u32 seqBits[4];
    /// @brief Seq Length Bits.
    u32 seqLengthBits[4];
};
/// @brief Prepare Key Frame.
/// @param frame The frame value.
void prepareKeyFrame(KeyFrame& frame)
{
    frame.track = current_track;
    frame.drum = drumTrack();
    frame.custom = customKeysTrack(frame.track);
    frame.hybrid = !frame.drum && !frame.custom && keys_page_layout != 0;
    frame.octave = current_track < kKeysTracks ? static_cast<i32>(key_octaves[current_track])
                                               : defaultKeyOctave(frame.track);
    frame.root = frame.mask = frame.mutedMask = 0;
    frame.chromatic = false;
    frame.brainValid = false;
    frame.brainRoot = frame.brainMask = 0;
    frame.seqPage = seqPageActive();
    frame.seqView = static_cast<u8>(seqPageView & 1u);
    frame.seqBars = frame.seqPlayingBar = frame.seqPlayingStep = 0;
    for (u32 i = 0; i < 4; ++i) {
        frame.seqBits[i] = 0;
        frame.seqLengthBits[i] = 0;
    }
    if (frame.seqPage) {
        u32 active = 0;
        const u32 track = seqTargetTrack();
        const u32 pattern = seqActivePattern(track, active);
        frame.track = track;
        if (pattern <= 15u) {
            const u32 bars = pattern_cc::patternBars(track, pattern);
            frame.seqBars = static_cast<u8>(bars > 8u ? 8u : bars);
            seqFillStepBits(frame.seqView, track, pattern, frame.seqBits);
            seqFillLengthBits(frame.seqView, frame.seqLengthBits);
            const u32 playing = pattern_cc::patternPlayingBar(track);
            if (playing) {
                frame.seqPlayingBar = static_cast<u8>(playing);
                frame.seqPlayingStep = static_cast<u8>(pattern_cc::patternPlayingStep(track));
            }
        }
        return;
    }
    if (!frame.drum) {
        const bool brainOn = brainControlsTrack(frame.track);
        frame.root = resolvedRoot(frame.mask, frame.track);
        if (brainOn && !frame.mask) {
            // Brain has no resolved scale: use the saved root and show only the
            // root notes, leaving every chromatic pad dark.
            frame.chromatic = true;
            frame.brainValid = true;
            frame.brainRoot = frame.root;
            frame.brainMask = 1u;
        } else {
            frame.chromatic = !brainOn && pattern_cc::scale() == pattern_cc::ScaleChromatic;
            if (frame.chromatic) {
                u32 mode = 0;
                frame.brainValid = brainState(frame.brainRoot, frame.brainMask, mode);
            }
        }
        return;
    }
    for (u32 i = 0; i < kDrumNotes; ++i) {
        if (frame.track < kKeysTracks &&
            volumeMuted(drumNoteLevel(frame.track, kDrumFirstNote + i))) {
            frame.mutedMask |= 1u << i;
        }
    }
}
/// Tracks 14..16 top 2x8 menu state: Bars page (no Undo pad) and Snapshot page
/// with the right group mapped to that track's level snapshot bank.
/// @param frame The frame value.
/// @param column Pad column (0 to 8).
/// @param rowUp Pad row counted from the bottom (0 to 8).
/// @return Result of the operation.
u32 customMenuState(const KeyFrame& frame, u32 column, u32 rowUp)
{
    if (rowUp < 6) {
        return 0;
    }
    const u32 page = keysCornerPageCurrent();
    if (page == kKeysCornerBars) {
        if (hybridClearNotesCell(column, rowUp) || hybridClearParamsCell(column, rowUp)) {
            u32 state = 1u | kLedClear;
            if (clear_hold_pad == padIndex(column, rowUp) && clear_hold_armed) {
                state |= 4u;
            }
            return state;
        }
        if (hybridDoubleCell(column, rowUp)) {
            u32 state = 1u | kLedDouble;
            u32 active = trackPatternValue(frame.track);
            if (active) {
                const u32 index = active - 1u;
                const u32 bars = pattern_cc::patternBars(index / 16u, index % 16u);
                if (bars >= 1u && bars <= 4u) {
                    state |= 2u;
                }
            }
            if (double_armed_pad == padIndex(column, rowUp)) {
                state |= 4u;
            }
            return state;
        }
        u32 bar = 0;
        if (!hybridBarCell(column, rowUp, bar)) {
            return 0;
        }
        u32 active = trackPatternValue(frame.track);
        u32 bars = 0;
        if (active) {
            const u32 index = active - 1u;
            bars = pattern_cc::patternBars(index / 16u, index % 16u);
        }
        u32 state = 1u | kLedPatternBar;
        if (bars && bar <= bars) {
            state |= 2u;
        }
        if (bars && bar <= bars && pattern_cc::patternPlayingBar(frame.track) == bar) {
            state |= 4u;
        }
        return state;
    }
    if (page == kKeysCornerSnapshot) {
        u32 bank = 0;
        if (hybridSnapshotModulatorCell(column, rowUp, bank)) {
            bank = snapshotCellBank(bank, frame.track);
            if (frame.track >= snapshotTracks(bank)) {
                return 0;
            }
            u32 state = 1u | kLedSnapshotTransition;
            if (bank == kSnapshotParameterBank) {
                state |= 8u;
            }
            if (snapshotLevelBankOk(bank)) {
                state |= opxy::pattern_notes::kLedSnapshotLevel;
            }
            if (snapshot_modulator_pad[bank] != 0xff ||
                (snapshot_transition_active[bank] &&
                 snapshot_transition_track[bank] == frame.track)) {
                state |= 4u;
            }
            return state;
        }
        u32 slot = 0;
        if (!hybridSnapshotCell(column, rowUp, bank, slot)) {
            return 0;
        }
        bank = snapshotCellBank(bank, frame.track);
        u32 state = 0;
        snapshotCellState(bank, frame.track, slot, padIndex(column, rowUp), state);
        return state;
    }
    return 0;
}
/// Clear, arpeggiator and filter controls shared by hybrid instrument Keys mode
/// and the drum page. The Clear pads work only on the Bars page; Undo works on
/// every Keys subpage.
/// @param frame The frame value.
/// @param column Pad column (0 to 8).
/// @param rowUp Pad row counted from the bottom (0 to 8).
/// @param state State machine value.
/// @return Result of the operation.
bool keyControlState(const KeyFrame& frame, u32 column, u32 rowUp, u32& state)
{
    const u32 page = keysCornerPageCurrent();
    // The red Undo pad is fixed at column 6 row_up 5 on every Keys subpage.
    if (hybridUndoCell(column, rowUp)) {
        const bool pad = undo_hold_pad == padIndex(column, rowUp);
        state = 1u | kLedUndo;
        if (undoAvailable(frame.track)) {
            state |= 2u;
        }
        if (pad && undo_hold_armed) {
            state |= 4u;
        }
        return true;
    }
    if (page == kKeysCornerBars) {
        if (hybridClearNotesCell(column, rowUp) || hybridClearParamsCell(column, rowUp)) {
            state = 1u | kLedClear;
            if (clear_hold_pad == padIndex(column, rowUp) && clear_hold_armed) {
                state |= 4u;
            }
            return true;
        }
        if (hybridDoubleCell(column, rowUp)) {
            state = 1u | kLedDouble;
            u32 active = trackPatternValue(frame.track);
            if (active) {
                const u32 index = active - 1u;
                const u32 bars = pattern_cc::patternBars(index / 16u, index % 16u);
                if (bars >= 1u && bars <= 4u) {
                    state |= 2u;
                }
            }
            if (double_armed_pad == padIndex(column, rowUp)) {
                state |= 4u;
            }
            return true;
        }
        u32 bar = 0;
        if (!hybridBarCell(column, rowUp, bar)) {
            return false;
        }
        u32 active = trackPatternValue(frame.track);
        u32 bars = 0;
        if (active) {
            const u32 index = active - 1u;
            bars = pattern_cc::patternBars(index / 16u, index % 16u);
        }
        state = 1u | kLedPatternBar;
        if (bars && bar <= bars) {
            state |= 2u;
        }
        if (bars && bar <= bars && pattern_cc::patternPlayingBar(frame.track) == bar) {
            state |= 4u;
        }
        return true;
    }
    if (page == kKeysCornerArp) {
        const bool on = arpOn(frame.track);
        if (hybridArpToggleCell(column, rowUp)) {
            state = 1u | kLedArpToggle;
            if (on) {
                state |= 2u;
            }
            return true;
        }
        if (hybridArpHoldCell(column, rowUp)) {
            // kLedArpOption with bit 4 when the arp is on; bit 2 marks hold.
            state = 1u | kLedArpOption;
            if (on) {
                state |= 16u;
                if (arpHoldOn(frame.track)) {
                    state |= 2u;
                }
            }
            return true;
        }
        ArpControl control = ArpRateDown;
        if (hybridArpControlCell(column, rowUp, control)) {
            state = 1u | kLedArpOption;
            if (on) {
                state |= 2u | 16u;
            }
            return true;
        }
        return false;
    }
    if (page == kKeysCornerSnapshot) {
        u32 bank = 0;
        if (hybridSnapshotModulatorCell(column, rowUp, bank)) {
            bank = snapshotCellBank(bank, frame.track);
            if (bank >= kSnapshotBanks || frame.track >= snapshotTracks(bank)) {
                state = 0;
                return true;
            }
            // Always bright in the bank colour: blue-green for the filter
            // modulator, yellow for the parameter modulator. Pulse while the
            // modulator is held or a transition runs on this track.
            state = 1u | kLedSnapshotTransition;
            if (bank == kSnapshotParameterBank) {
                state |= 8u;
            }
            if (snapshotLevelBankOk(bank)) {
                state |= opxy::pattern_notes::kLedSnapshotLevel;
            }
            if (snapshot_modulator_pad[bank] != 0xff ||
                (snapshot_transition_active[bank] &&
                 snapshot_transition_track[bank] == frame.track)) {
                state |= 4u;
            }
            return true;
        }
        u32 slot = 0;
        if (!hybridSnapshotCell(column, rowUp, bank, slot)) {
            return false;
        }
        bank = snapshotCellBank(bank, frame.track);
        return snapshotCellState(bank, frame.track, slot, padIndex(column, rowUp), state);
    }
    return false;
}
/// Tracks 9..16 custom Keys pages (see the platform Geometry helpers).
/// @param frame The frame value.
/// @param column Pad column (0 to 8).
/// @param rowUp Pad row counted from the bottom (0 to 8).
/// @return Result of the operation.
u32 customKeyState(const KeyFrame& frame, u32 column, u32 rowUp)
{
    const u32 track = frame.track;
    const u32 pad = padIndex(column, rowUp);
    if (track == kCustomKeysFirstTrack) {
        u32 controlState = 0;
        if (keyControlState(frame, column, rowUp, controlState)) {
            return controlState;
        }
        if (brainTrackCell(column, rowUp)) {
            u32 state = 1u | kLedBrainTrack;
            if (brain_track_mask & (1u << column)) {
                state |= 2u;
            }
            return state;
        }
        u32 note = 0;
        bool black = false;
        if (!brainKeysCell(column, rowUp, static_cast<i32>(key_octaves[track]), note, black)) {
            return 0;
        }
        u32 state =
            1u | (black ? opxy::pattern_notes::kLedBlackKey : opxy::pattern_notes::kLedWhiteKey);
        if (held[pad]) {
            state |= 4u;
        }
        if (noteActive(track, note)) {
            state |= 256u;
        }
        return state;
    }
    if (track == kCustomKeysFirstTrack + 1u) {
        u32 note = 0;
        if (!performanceCell(column, rowUp, note)) {
            return 0;
        }
        bool instrument = false;
        performancePadGroup(column, rowUp, instrument);
        u32 state = 1u | 16u | (instrument ? 0u : kLedPerformancePercussion);
        if (held[pad]) {
            state |= 4u;
        }
        if (noteActive(kPunchInTrack, note)) {
            state |= 256u;
        }
        return state;
    }
    if (track == kCustomKeysFirstTrack + 5u) {
        if (rowUp >= 6) {
            return customMenuState(frame, column, rowUp);
        }
        u32 note = 0;
        if (customTapeKeyCell(column, rowUp, note)) {
            u32 state = 1u | opxy::pattern_notes::kLedPerformanceTape;
            if (held[pad]) {
                state |= 4u;
            }
            if (noteActive(kTapeTrack, note)) {
                state |= 256u;
            }
            return state;
        }
        u32 step = 0;
        if (tapeMixCell(column, rowUp, step)) {
            u32 project;
            if (!loadedProject(project)) {
                return 0;
            }
            i32 value = trackParameter(column, kTapeMixParam);
            const u32 row = value < 0 ? 0u : tapeMixFaderRow(static_cast<u32>(value));
            u32 state = 1u | kLedTapeMix;
            if (row == step) {
                state |= 4u;
            }
            if (row == 0 && step == 0) {
                state |= 8u;
            } else if (step < row) {
                state |= 2u;
            }
            return state;
        }
        return 0;
    }
    if (track == kCustomKeysFirstTrack + 6u || track == kCustomKeysFirstTrack + 7u) {
        if (rowUp >= 6) {
            return customMenuState(frame, column, rowUp);
        }
        u32 step = 0;
        if (fxSendCell(column, rowUp, step)) {
            u32 project;
            if (!loadedProject(project)) {
                return 0;
            }
            const u32 source = static_cast<u32>(fx_fader_bank) * 8u + column;
            if (source >= pattern_cc::kTracks) {
                return 0;
            }
            i32 value = trackParameter(source, fxSendParam(track));
            const u32 row = value < 0 ? 0u : fxSendFaderRow(static_cast<u32>(value));
            u32 state = 1u | kLedTapeMix;
            if (row == step) {
                state |= 4u;
            }
            if (row == 0 && step == 0) {
                state |= 8u;
            } else if (step < row) {
                state |= 2u;
            }
            return state;
        }
        return 0;
    }
    return 0;
}
/// @brief Key State For.
/// @param frame The frame value.
/// @param column Pad column (0 to 8).
/// @param rowUp Pad row counted from the bottom (0 to 8).
/// @return Result of the operation.
u32 keyStateFor(const KeyFrame& frame, u32 column, u32 rowUp)
{
    if (column >= 8 || rowUp >= 8) {
        return 0;
    }
    const u32 pad = padIndex(column, rowUp);
    if (frame.seqPage) {
        const u32 group = (7u - rowUp) / 2u;
        const u32 bar = static_cast<u32>(frame.seqView) * 4u + group + 1u;
        const u32 step = seqPageStep(column, rowUp);
        if (bar > frame.seqBars) {
            return 0;
        }
        u32 state = 1u | kLedSeqStep;
        if (frame.seqBits[group] & (1u << step)) {
            state |= 2u;
        }
        if (frame.seqLengthBits[group] & (1u << step)) {
            state |= opxy::pattern_notes::kLedSeqLength;
        }
        if (seq_hold_pad == pad && seqHoldLive()) {
            state |= 4u;
        }
        if (frame.seqPlayingBar == bar && frame.seqPlayingStep == step) {
            state |= kLedSeqPlaying;
        }
        return state;
    }
    if (frame.custom) {
        return customKeyState(frame, column, rowUp);
    }
    if (frame.drum) {
        u32 controlState = 0;
        if (keyControlState(frame, column, rowUp, controlState)) {
            return controlState;
        }
        u32 velocityLevel = 0;
        if (drumVelocityCell(column, rowUp, velocityLevel)) {
            u32 state = 1u | kLedPitchBendUp;
            if (velocityLevel == drum_velocity_option) {
                state |= 4u;
            }
            return state;
        }
        u32 note = 0;
        if (!drumCell(column, rowUp, note) || !drumNoteHasSample(frame.track, note)) {
            return 0;
        }
        u32 state = 1u | 8u;
        if (held[pad]) {
            state |= 4u;
        }
        if (frame.mutedMask & (1u << (note - kDrumFirstNote))) {
            state |= 32u;
        }
        if (noteActive(frame.track, note)) {
            state |= 256u;
        }
        return state;
    }
    if (frame.hybrid) {
        u32 controlState = 0;
        if (keyControlState(frame, column, rowUp, controlState)) {
            return controlState;
        }
        bool bendUp = false;
        if (hybridBendCell(column, rowUp, bendUp)) {
            u32 state = 1u | (bendUp ? kLedPitchBendUp : kLedPitchBendDown);
            if (bendUp ? keys_bend_up : keys_bend_down) {
                state |= 4u;
            }
            return state;
        }
        if (!hybridGridCell(column, rowUp)) {
            return 0;
        }
    }
    const u32 note = keyNoteMask(column, rowUp, frame.root, frame.mask, frame.octave);
    if (note > 127u) {
        return 0;
    }
    u32 state = 1u;
    const bool root = note % 12u == frame.root;
    if (root) {
        state |= 2u;
    }
    if (held[pad]) {
        state |= 4u;
    }
    if (noteActive(frame.track, note)) {
        state |= 256u;
    }
    if (frame.chromatic && !root && frame.brainValid &&
        !pitchInMask(note, frame.brainRoot, frame.brainMask)) {
        state |= kLedOutOfScale;
    }
    return state;
}
} // namespace

u32 performanceState(u32 column, u32 rowUp)
{
    const u32 pad = padIndex(column, rowUp);
    u32 note = 0;
    if (performanceCell(column, rowUp, note)) {
        bool instrument = false;
        performancePadGroup(column, rowUp, instrument);
        u32 state = 1u | 16u | (instrument ? 0u : kLedPerformancePercussion);
        if (held[pad]) {
            state |= 4u;
        }
        if (noteActive(kPunchInTrack, note)) {
            state |= 256u;
        }
        return state;
    }
    if (performanceTapeCell(column, rowUp, note)) {
        u32 state = 1u | opxy::pattern_notes::kLedPerformanceTape;
        if (held[pad]) {
            state |= 4u;
        }
        if (noteActive(kTapeTrack, note)) {
            state |= 256u;
        }
        return state;
    }
    i32 word = 0;
    if (performanceSendCell(column, rowUp, word)) {
        return 1u | 16u |
               (rowUp == kPerformanceSendHighRow ? opxy::pattern_notes::kLedPerformanceSendHigh
                                                 : opxy::pattern_notes::kLedPerformanceSendLow);
    }
    return 0;
}
u32 keyState(u32 column, u32 rowUp)
{
    if (current_mode == kModeScenes) {
        return scenePadState(column, rowUp);
    }
    if (current_mode == kModeSettings) {
        return settingsKeyState(column, rowUp);
    }
    if (current_mode == kModePerformance) {
        return performanceState(column, rowUp);
    }
    KeyFrame frame{};
    prepareKeyFrame(frame);
    return keyStateFor(frame, column, rowUp);
}

void keyStates(u32* states)
{
    if (!states) {
        return;
    }
    if (current_mode == kModeScenes) {
        u32 project;
        if (!loadedProject(project)) {
            for (u32 i = 0; i < kPads; ++i) {
                states[i] = 0;
            }
            return;
        }
        const u32 order = pattern_cc::sceneOrder();
        const u32 current = byte(project + kSceneByte);
        for (u32 rowUp = 0; rowUp < 8; ++rowUp) {
            for (u32 column = 0; column < 8; ++column) {
                states[rowUp * 8u + column] =
                    scenePadStateFor(project, order, current, column, rowUp);
            }
        }
        return;
    }
    if (current_mode == kModeSettings) {
        for (u32 rowUp = 0; rowUp < 8; ++rowUp) {
            for (u32 column = 0; column < 8; ++column) {
                states[rowUp * 8u + column] = settingsKeyState(column, rowUp);
            }
        }
        return;
    }
    if (current_mode == kModePerformance) {
        for (u32 rowUp = 0; rowUp < 8; ++rowUp) {
            for (u32 column = 0; column < 8; ++column) {
                states[rowUp * 8u + column] = performanceState(column, rowUp);
            }
        }
        return;
    }
    KeyFrame frame{};
    prepareKeyFrame(frame);
    for (u32 rowUp = 0; rowUp < 8; ++rowUp) {
        for (u32 column = 0; column < 8; ++column) {
            states[rowUp * 8u + column] = keyStateFor(frame, column, rowUp);
        }
    }
}

void settingsPoll(u32 nowUs)
{
    clock_us = nowUs;
    flushProKeys();
    if (project_blob_pending) {
        projectBlobApply();
    }
    // A project reload cancels any pending or armed hold started in the old
    // project so stale pulses do not survive the switch.
    u32 holdProject;
    if (clear_hold_pad != kNoPad &&
        !projectGenerationMatches(clear_hold_project, clear_hold_generation)) {
        clearClearHold();
    }
    if (undo_hold_pad != kNoPad &&
        !projectGenerationMatches(undo_hold_project, undo_hold_generation)) {
        clearUndoHold();
    }
    if (delete_hold_pad != kNoPad &&
        !projectGenerationMatches(delete_hold_project, delete_hold_generation)) {
        clearDeleteHold();
    }
    if ((scene_delete_press_pad != 0xff || scene_delete_pad != 0xff) &&
        !projectGenerationMatches(scene_delete_project, scene_delete_generation)) {
        clearSceneDelete();
    }
    if (!loadedProject(holdProject)) {
        if (snapshot_project || snapshot_generation) {
            clearSnapshotMemory();
        }
        if (scene_colour_project || scene_colour_generation) {
            clearSceneColours();
            scene_colour_project = 0;
            scene_colour_generation = 0;
        }
    } else {
        const u32 generation = word(kProjectGeneration);
        if (holdProject != snapshot_project || generation != snapshot_generation) {
            clearSnapshotMemory();
            snapshot_project = holdProject;
            snapshot_generation = generation;
        }
        if (holdProject != scene_colour_project || generation != scene_colour_generation) {
            clearSceneEdit();
            cancelSceneLabel();
        }
        ensureSceneColours(holdProject);
    }
    const u32 stockTrack = byte(OPXY_STOCK(840a0534));
    if (stockTrack < pattern_cc::kTracks) {
        if (stockTrack != stock_track_seen) {
            stock_track_seen = static_cast<u8>(stockTrack);
            active_pattern_valid = 0;
        }
    } else {
        stock_track_seen = 0xff;
    }
    syncKeysTrack();
    // Keep stock's sequencer edit page inside the loop after any length
    // change (including changes made from the XY itself), following the bar
    // that actually plays on a current pattern.
    if (pattern_cc::enabled()) {
        pattern_cc::repairEditPages();
    }
    // Bars page: a bar pad held for the long press time sets the active
    // track's current pattern length right away.
    if (bar_hold_pad != 0xff) {
        const u32 active = trackPatternValue(current_track);
        if (current_mode != kModeKeys || !keysColumn8Active() ||
            keysCornerPageCurrent() != kKeysCornerBars || !active || active != bar_hold_active ||
            !projectGenerationMatches(bar_hold_project, bar_hold_generation)) {
            clearBarHold();
        } else if (nowUs && holdTimePassed(nowUs, bar_hold_us)) {
            const u32 index = active - 1u;
            pattern_cc::queueLength(index / 16u, index % 16u, bar_hold_bar);
            clearBarHold();
        }
    }
    // 64-step page held step: clear it when the page, track, pattern or
    // project no longer matches; after the long press threshold the step is a
    // hold highlight and no longer toggles the last note on release. Poll live
    // XY keys for the held step and the last-note memory while the page is
    // open.
    if (seq_hold_pad != 0xff) {
        u32 project = 0;
        const u32 track = seq_hold_track;
        u32 active = 0;
        if (!seqPageActive() || !loadedProject(project) || project != seq_hold_project ||
            word(kProjectGeneration) != seq_hold_generation || track != seqTargetTrack() ||
            seqActivePattern(track, active) > 15u || active != seq_hold_active) {
            clearSeqStepHold();
        } else if (!seq_hold_long && nowUs && holdTimePassed(nowUs, seq_hold_press_us)) {
            seq_hold_long = 1;
        }
        if (seq_hold_pad != 0xff && !seq_hold_length && nowUs && seq_hold_press_us) {
            const u32 elapsed = nowUs - seq_hold_press_us;
            if (elapsed >= 2u * buttonHoldUs() && elapsed < 0x80000000u) {
                seq_hold_length = 1;
            }
        }
    }
    seqPollNotes();
    // Double: a long press arms the pad (pulsing red); a release before the
    // threshold cancels it. The armed pad stays until confirmed or cancelled.
    if (double_press_pad != 0xff) {
        const u32 active = trackPatternValue(current_track);
        if (current_mode != kModeKeys || !active || active != double_press_active ||
            !projectGenerationMatches(double_press_project, double_press_generation)) {
            clearDoubleState();
        } else if (nowUs && holdTimePassed(nowUs, double_press_us)) {
            double_armed_pad = double_press_pad;
            double_armed_active = double_press_active;
            double_armed_project = double_press_project;
            double_armed_generation = double_press_generation;
            clearDoublePress();
        }
    }
    if (double_armed_pad != 0xff) {
        const u32 active = trackPatternValue(current_track);
        if (current_mode != kModeKeys || !active || active != double_armed_active ||
            !projectGenerationMatches(double_armed_project, double_armed_generation)) {
            clearDoubleState();
        }
    }
    refreshFaderHold();
    applyKeysBend(nowUs);
    refreshSnapshotHold(nowUs);
    refreshSnapshotTransition(nowUs);
    if (current_mode == kModeSettings) {
        refreshCustomSlot(nowUs);
    }
    if (current_mode == kModeScenes) {
        refreshSceneLabel(nowUs);
        // Shift + long press on a used scene or song slot arms its delete.
        if (scene_delete_press_pad != 0xff && holdTimePassed(nowUs, scene_delete_press_us)) {
            scene_delete_pad = scene_delete_press_pad;
            scene_delete_target = scene_delete_press_target;
            scene_delete_kind = scene_delete_press_kind;
            scene_delete_press_pad = 0xff;
            scene_delete_press_target = 0;
            scene_delete_press_kind = 0;
            scene_delete_press_us = 0;
        }
    }
    // Shift + long press on an existing pattern arms its delete (pulsing red).
    if (current_mode == kModePatterns && delete_hold_pad != kNoPad && !delete_hold_armed &&
        holdTimePassed(nowUs, delete_hold_press_us)) {
        delete_hold_armed = 1;
    }
    if (clear_hold_pad != kNoPad && !clear_hold_armed &&
        holdTimePassed(nowUs, clear_hold_press_us)) {
        clear_hold_armed = 1;
    }
    if (undo_hold_pad != kNoPad && !undo_hold_armed && holdTimePassed(nowUs, undo_hold_press_us)) {
        undo_hold_armed = 1;
    }
    pattern_cc::ensureSettings();
    // Subpage name reminder popup when Left/Right changes the Keys top-corner
    // page (emitted through stock's popup so the XY screen shows it; names
    // match the top-corner pages exactly).
    if (keys_corner_popup_pending) {
        const u8 page = keys_corner_popup_page;
        keys_corner_popup_pending = 0;
        if (current_mode == kModeKeys && keysColumn8Active()) {
            static const char* const pageNames[3] = {"BAR", "ARP", "SNAPSHOT"};
            char text[32] = {};
            if (page < 3u) {
                copyText(text, pageNames[page], sizeof(text));
            }
            stock<void(const char*, u32, u32, u32)>(kPopup)(text, kPopupLine, 0, kPopupSeconds);
        }
    }
    if (current_mode != kModeSettings) {
        clearSettingsQueue();
        return;
    }
    char text[48] = {};
    bool havePopup = false;
    for (u32 count = 0; count < kSettingsQueue; ++count) {
        if (current_mode != kModeSettings) {
            clearSettingsQueue();
            return;
        }
        const u8 tail = settings_tail;
        if (tail == settings_head) {
            break;
        }
        const u8 packed = settings_queue[tail];
        settings_tail = static_cast<u8>((tail + 1u) % kSettingsQueue);
        const u8 action = packed >> 4;
        const u8 value = packed & 0x0fu;
        switch (action) {
            case ActionRoot:
                pattern_cc::setRootNote(value);
                popupText(text, sizeof(text),
                          "root note: ", value < 12 ? kRootLabels[value] : nullptr);
                break;
            case ActionScale:
                if (value == pattern_cc::ScaleCustom && pattern_cc::brain()) {
                    u32 brainRoot = 0;
                    u32 brainMask = 0;
                    u32 brainScale = 0;
                    if (brainState(brainRoot, brainMask, brainScale)) {
                        pattern_cc::setCustomKey(brainRoot, brainMask);
                    } else {
                        pattern_cc::setScale(value);
                    }
                } else {
                    pattern_cc::setScale(value);
                }
                popupText(text, sizeof(text), "scale: ",
                          value < pattern_cc::ScaleChoices ? kScaleLabels[value] : nullptr);
                break;
            case ActionToggleNote: {
                if (value != 0) {
                    const u32 mask = pattern_cc::customMask();
                    const u32 next = (mask ^ (1u << value)) | 1u;
                    if (next != mask) {
                        pattern_cc::setCustomMask(next);
                    }
                }
                continue;
            }
            case ActionSaveCustomSlot:
                if (value < pattern_cc::kCustomScaleSlots) {
                    pattern_cc::saveCustomScaleSlot(value, pattern_cc::customMask());
                    copyText(text, "custom scale: saved", sizeof(text));
                } else {
                    continue;
                }
                break;
            case ActionRecallCustomSlot: {
                const u32 mask =
                    value < pattern_cc::kCustomScaleSlots ? pattern_cc::customScaleSlot(value) : 0u;
                if (!mask) {
                    continue;
                }
                pattern_cc::setCustomScale(mask);
                copyText(text, "scale: custom", sizeof(text));
                break;
            }
            case ActionDeleteCustomSlot:
                if (value < pattern_cc::kCustomScaleSlots &&
                    pattern_cc::deleteCustomScaleSlot(value)) {
                    copyText(text, "custom scale: deleted", sizeof(text));
                } else {
                    continue;
                }
                break;
            case ActionBrain:
                pattern_cc::setBrain(true);
                copyText(text, "key/scale: brain", sizeof(text));
                break;
            case ActionQuant: {
                const u32 next =
                    (pattern_cc::quantization() + 1u) % pattern_cc::QuantizationChoices;
                pattern_cc::setQuantization(next);
                popupText(text, sizeof(text), "launch quantization: ",
                          next < pattern_cc::QuantizationChoices ? kQuantLabels[next] : nullptr);
                break;
            }
            case ActionSceneQuant: {
                const u32 next =
                    (pattern_cc::sceneQuantization() + 1u) % pattern_cc::QuantizationChoices;
                pattern_cc::setSceneQuantization(next);
                popupText(text, sizeof(text), "scene launch quantize: ",
                          next < pattern_cc::QuantizationChoices ? kQuantLabels[next] : nullptr);
                break;
            }
            case ActionNewPatternLength: {
                const u32 next = (pattern_cc::newPatternLength() % pattern_cc::kPatternBars) + 1u;
                pattern_cc::setNewPatternLength(next);
                popupText(text, sizeof(text), "new pattern length: ",
                          next >= 1u && next <= pattern_cc::kPatternBars ? kLengthLabels[next - 1u]
                                                                         : nullptr);
                break;
            }
            case ActionSceneOrder: {
                const u32 next = pattern_cc::sceneOrder() ? 0u : 1u;
                pattern_cc::setSceneOrder(next);
                copyText(text, next ? "scenes: ascending" : "scenes: descending", sizeof(text));
                break;
            }
            case ActionLongPress: {
                const u32 next = (pattern_cc::longPress() + 1u) % pattern_cc::LongPressChoices;
                pattern_cc::setLongPress(next);
                popupText(text, sizeof(text), "long press: ",
                          next < pattern_cc::LongPressChoices ? kLongPressLabels[next] : nullptr);
                break;
            }
            case ActionAutoCapture: {
                const bool next = !pattern_cc::autoCapture();
                pattern_cc::setAutoCapture(next);
                copyText(text, next ? "auto capture: on" : "auto capture: off", sizeof(text));
                break;
            }
            case ActionTrack11Mode: {
                const u32 next = (pattern_cc::track11Mode() + 1u) % pattern_cc::Track11ModeChoices;
                pattern_cc::setTrack11Mode(next);
                popupText(text, sizeof(text), "Track 11: ", kTrack11Labels[next]);
                break;
            }
            default:
                continue;
        }
        havePopup = true;
    }
    if (havePopup) {
        stock<void(const char*, u32, u32, u32)>(kPopup)(text, kPopupLine, 0, kPopupSeconds);
    }
}

// Stock's USB-MIDI parser stops at the first packet with a non-zero cable
// nibble. The Launchpad sends a cable 1 duplicate after each cable 0 event, so
// a 16-byte transfer with two events loses the second event. Keep only cable 0
// packets and put a cable 1 sentinel after them so stock stops after the kept
// events.
void compactUsbMidiPackets(u8* data, u32 length)
{
    if (!data || length < 4u || (length & 3u) != 0u) {
        return;
    }
    const u32 packets = length / 4u;
    u32 kept = 0;
    for (u32 i = 0; i < packets; ++i) {
        const u8* src = data + static_cast<__SIZE_TYPE__>(i) * 4u;
        if ((src[0] >> 4) != 0u) {
            continue;
        }
        if (kept != i) {
            u8* dst = data + static_cast<__SIZE_TYPE__>(kept) * 4u;
            dst[0] = src[0];
            dst[1] = src[1];
            dst[2] = src[2];
            dst[3] = src[3];
        }
        ++kept;
    }
    if (kept < packets) {
        u8* sentinel = data + static_cast<__SIZE_TYPE__>(kept) * 4u;
        sentinel[0] = 0x19;
        sentinel[1] = 0;
        sentinel[2] = 0;
        sentinel[3] = 0;
    }
}

void filterUsbMidiPackets(u8* request)
{
#if defined(__bfin__)
    if (!request) {
        return;
    }
    const u32 base = reinterpret_cast<u32>(request);
    if (word(base + 0x10u) != 0u) {
        return;
    }
    u32 actual = word(base + 0x18u);
    const u32 buffer = word(base + 0x2cu);
    if (!buffer || actual < 4u) {
        return;
    }
    if (actual > 64u) {
        actual = 64u;
    }
    compactUsbMidiPackets(reinterpret_cast<u8*>(static_cast<u32>(buffer)), actual);
#else
    (void)request;
#endif
}

// Per-project settings and snapshot blob (open-xy.launchpad version 2).
// Layout: magic "LX", version 1, 28 settings bytes (root, scale, brain,
// quantization, scene quantization, new pattern bars, scene order, long press,
// auto capture, track 11 mode, enabled, custom slot valid bits, custom mask
// u16, seven custom slot masks u16), then synth valid words (16 u16) and values
// (16x7x8 i32), filter valid words (8 u16), on bytes (8x7), type bytes (8x7) and
// values (8x7x4 i32), then level bank valid bytes (3) and values (3x7x16 i32).
const u32 kProjectBlobBytes = 6018;
u8 project_blob_buf[kProjectBlobBytes];
u32 project_blob_length;

u16 blobU16Get(u32 offset)
{
    return static_cast<u16>(project_blob_buf[offset] |
                            (static_cast<u16>(project_blob_buf[offset + 1]) << 8));
}
void blobU16Put(u32 offset, u32 value)
{
    project_blob_buf[offset] = static_cast<u8>(value & 0xffu);
    project_blob_buf[offset + 1] = static_cast<u8>((value >> 8) & 0xffu);
}
u32 blobI32Get(u32 offset)
{
    return static_cast<u32>(project_blob_buf[offset]) |
           (static_cast<u32>(project_blob_buf[offset + 1]) << 8) |
           (static_cast<u32>(project_blob_buf[offset + 2]) << 16) |
           (static_cast<u32>(project_blob_buf[offset + 3]) << 24);
}
void blobI32Put(u32 offset, i32 value)
{
    const u32 bits = static_cast<u32>(value < 0 ? 0 : value);
    project_blob_buf[offset] = static_cast<u8>(bits & 0xffu);
    project_blob_buf[offset + 1] = static_cast<u8>((bits >> 8) & 0xffu);
    project_blob_buf[offset + 2] = static_cast<u8>((bits >> 16) & 0xffu);
    project_blob_buf[offset + 3] = static_cast<u8>((bits >> 24) & 0xffu);
}
u32 projectBlobSize()
{
    u32 settings[pattern_cc::kProjectStateWords];
    const u32 count = pattern_cc::projectState(settings);
    project_blob_buf[0] = 'L';
    project_blob_buf[1] = 'X';
    project_blob_buf[2] = 1;
    if (count < pattern_cc::kProjectStateWords) {
        return 0;
    }
    project_blob_buf[3] = static_cast<u8>(settings[0]);
    project_blob_buf[4] = static_cast<u8>(settings[1]);
    project_blob_buf[5] = static_cast<u8>(settings[2]);
    project_blob_buf[6] = static_cast<u8>(settings[4]);
    project_blob_buf[7] = static_cast<u8>(settings[5]);
    project_blob_buf[8] = static_cast<u8>(settings[6]);
    project_blob_buf[9] = static_cast<u8>(settings[7]);
    project_blob_buf[10] = static_cast<u8>(settings[8]);
    project_blob_buf[11] = static_cast<u8>(settings[9]);
    project_blob_buf[12] = static_cast<u8>(settings[10]);
    project_blob_buf[13] = static_cast<u8>(settings[11]);
    project_blob_buf[14] = static_cast<u8>(settings[12]);
    blobU16Put(15, settings[3]);
    for (u32 i = 0; i < pattern_cc::kCustomScaleSlots; ++i) {
        blobU16Put(17 + i * 2, settings[13 + i]);
    }
    u32 offset = 31;
    for (u32 track = 0; track < kKeysTracks; ++track) {
        blobU16Put(offset + track * 2, synth_snapshot_valid[track]);
        for (u32 slot = 0; slot < kSnapshotSlots; ++slot) {
            for (u32 i = 0; i < kSnapshotSynthParams; ++i) {
                blobI32Put(offset + 32 +
                               ((track * kSnapshotSlots + slot) * kSnapshotSynthParams + i) * 4,
                           synth_snapshot_value[track][slot][i]);
            }
        }
    }
    offset += 32 + kKeysTracks * kSnapshotSlots * kSnapshotSynthParams * 4;
    for (u32 track = 0; track < kSnapshotFilterTracks; ++track) {
        blobU16Put(offset + track * 2, filter_snapshot_valid[track]);
    }
    offset += 16;
    for (u32 track = 0; track < kSnapshotFilterTracks; ++track) {
        for (u32 slot = 0; slot < kSnapshotSlots; ++slot) {
            project_blob_buf[offset++] = filter_snapshot_on[track][slot];
        }
    }
    for (u32 track = 0; track < kSnapshotFilterTracks; ++track) {
        for (u32 slot = 0; slot < kSnapshotSlots; ++slot) {
            project_blob_buf[offset++] = static_cast<u8>(filter_snapshot_type[track][slot]);
        }
    }
    for (u32 track = 0; track < kSnapshotFilterTracks; ++track) {
        for (u32 slot = 0; slot < kSnapshotSlots; ++slot) {
            for (u32 i = 0; i < kFilterParamCount; ++i) {
                blobI32Put(offset + ((track * kSnapshotSlots + slot) * kFilterParamCount + i) * 4,
                           filter_snapshot_value[track][slot][i]);
            }
        }
    }
    offset += kSnapshotFilterTracks * kSnapshotSlots * kFilterParamCount * 4;
    const u32 levelBanks = kSnapshotBanks - kSnapshotTapeBank;
    for (u32 bank = 0; bank < levelBanks; ++bank) {
        project_blob_buf[offset + bank] = level_snapshot_valid[bank];
    }
    offset += levelBanks;
    for (u32 bank = 0; bank < levelBanks; ++bank) {
        for (u32 slot = 0; slot < kSnapshotSlots; ++slot) {
            for (u32 i = 0; i < kSnapshotLevels; ++i) {
                blobI32Put(offset + ((bank * kSnapshotSlots + slot) * kSnapshotLevels + i) * 4,
                           level_snapshot_value[bank][slot][i]);
            }
        }
    }
    offset += levelBanks * kSnapshotSlots * kSnapshotLevels * 4;
    project_blob_length = offset;
    return offset;
}
u32 projectBlobByte(u32 index)
{
    return index < project_blob_length ? project_blob_buf[index] : 0u;
}
void projectBlobBegin()
{
    project_blob_length = 0;
}
void projectBlobByteIn(u32 byte)
{
    if (project_blob_length < kProjectBlobBytes) {
        project_blob_buf[project_blob_length++] = static_cast<u8>(byte);
    } else {
        project_blob_length = kProjectBlobBytes + 1u;
    }
}
u8 projectBlobValid()
{
    return project_blob_length == kProjectBlobBytes && project_blob_buf[0] == 'L' &&
                   project_blob_buf[1] == 'X' && project_blob_buf[2] == 1
               ? 1u
               : 0u;
}
bool projectBlobDecodeApply(u32 project, u32 generation)
{
    if (!projectBlobValid()) {
        return false;
    }
    u32 settings[pattern_cc::kProjectStateWords];
    for (u32 i = 0; i < pattern_cc::kProjectStateWords; ++i) {
        settings[i] = 0;
    }
    settings[0] = project_blob_buf[3];
    settings[1] = project_blob_buf[4];
    settings[2] = project_blob_buf[5];
    settings[4] = project_blob_buf[6];
    settings[5] = project_blob_buf[7];
    settings[6] = project_blob_buf[8];
    settings[7] = project_blob_buf[9];
    settings[8] = project_blob_buf[10];
    settings[9] = project_blob_buf[11];
    settings[10] = project_blob_buf[12];
    settings[11] = project_blob_buf[13];
    settings[12] = project_blob_buf[14];
    settings[3] = blobU16Get(15);
    for (u32 i = 0; i < pattern_cc::kCustomScaleSlots; ++i) {
        settings[13 + i] = blobU16Get(17 + i * 2);
    }
    if (!pattern_cc::validRoot(settings[0]) || !pattern_cc::validScale(settings[1]) ||
        settings[2] > 1u || !pattern_cc::validQuantization(settings[4]) ||
        !pattern_cc::validQuantization(settings[5]) || !pattern_cc::validPatternBars(settings[6]) ||
        !pattern_cc::validSceneOrder(settings[7]) || !pattern_cc::validLongPress(settings[8]) ||
        settings[9] > 1u || !pattern_cc::validTrack11Mode(settings[10]) || settings[11] > 1u ||
        settings[12] > 0x7fu || !(settings[3] & 1u)) {
        return false;
    }
    clearSnapshotMemory();
    u32 offset = 31;
    for (u32 track = 0; track < kKeysTracks; ++track) {
        synth_snapshot_valid[track] = blobU16Get(offset + track * 2) & 0x7fu;
        for (u32 slot = 0; slot < kSnapshotSlots; ++slot) {
            for (u32 i = 0; i < kSnapshotSynthParams; ++i) {
                synth_snapshot_value[track][slot][i] = static_cast<i32>(
                    blobI32Get(offset + 32 +
                               ((track * kSnapshotSlots + slot) * kSnapshotSynthParams + i) * 4));
            }
        }
    }
    offset += 32 + kKeysTracks * kSnapshotSlots * kSnapshotSynthParams * 4;
    for (u32 track = 0; track < kSnapshotFilterTracks; ++track) {
        filter_snapshot_valid[track] = blobU16Get(offset + track * 2) & 0x7fu;
    }
    offset += 16;
    for (u32 track = 0; track < kSnapshotFilterTracks; ++track) {
        for (u32 slot = 0; slot < kSnapshotSlots; ++slot) {
            filter_snapshot_on[track][slot] = project_blob_buf[offset++] ? 1u : 0u;
        }
    }
    for (u32 track = 0; track < kSnapshotFilterTracks; ++track) {
        for (u32 slot = 0; slot < kSnapshotSlots; ++slot) {
            u32 type = project_blob_buf[offset++];
            filter_snapshot_type[track][slot] = type <= 18u ? type : 0u;
        }
    }
    for (u32 track = 0; track < kSnapshotFilterTracks; ++track) {
        for (u32 slot = 0; slot < kSnapshotSlots; ++slot) {
            for (u32 i = 0; i < kFilterParamCount; ++i) {
                filter_snapshot_value[track][slot][i] = static_cast<i32>(blobI32Get(
                    offset + ((track * kSnapshotSlots + slot) * kFilterParamCount + i) * 4));
            }
        }
    }
    offset += kSnapshotFilterTracks * kSnapshotSlots * kFilterParamCount * 4;
    const u32 levelBanks = kSnapshotBanks - kSnapshotTapeBank;
    for (u32 bank = 0; bank < levelBanks; ++bank) {
        level_snapshot_valid[bank] = project_blob_buf[offset + bank] & 0x7fu;
    }
    offset += levelBanks;
    for (u32 bank = 0; bank < levelBanks; ++bank) {
        for (u32 slot = 0; slot < kSnapshotSlots; ++slot) {
            for (u32 i = 0; i < kSnapshotLevels; ++i) {
                level_snapshot_value[bank][slot][i] = static_cast<i32>(blobI32Get(
                    offset + ((bank * kSnapshotSlots + slot) * kSnapshotLevels + i) * 4));
            }
        }
    }
    pattern_cc::projectSetState(settings);
    snapshot_project = project;
    snapshot_generation = generation;
    return true;
}
void projectBlobApply()
{
    u32 project;
    if (!loadedProject(project)) {
        project_blob_pending = 1;
        return;
    }
    projectBlobDecodeApply(project, word(kProjectGeneration));
    project_blob_pending = 0;
}

} // namespace pattern_notes
} // namespace platform
} // namespace opxy

// 8d58e452, stock's note release handler: our hook replaces its call to the
// channel helper and returns the track/channel after mapping the pad note back.
opxy::u32 sdkPatternNotesNoteOff(opxy::u8* record)
{
    return opxy::platform::pattern_notes::noteOff(record);
}

// 8d58e4b6, stock's note-on hook: returns the channel/track to use.
opxy::u32 sdkPatternNotesNoteOn(opxy::u8* record)
{
    return opxy::platform::pattern_notes::noteOn(record);
}

// 8c06a5a0, stock's USB-MIDI bulk IN completion: drop cable 1 duplicates
// before stock's parser sees them.
void sdkPatternNotesUsbMidi(opxy::u8* request)
{
#if defined(__bfin__)
    opxy::platform::pattern_notes::filterUsbMidiPackets(request);
#else
    (void)request;
#endif
}

// 8d58ec90, stock's dispatcher call of its control-change handler (8d58e708):
// the record pointer is in R0. Launch XY consumes the mode buttons, arrows and
// right-column CCs so they do not also reach stock's parameter path. Other CCs
// pass through unchanged, including pattern_cc's CC 108 to 123.
void sdkPatternNotesControlChangeHook(opxy::u8* record)
{
    using namespace opxy::platform::pattern_notes;
    bool consumed = false;
    if (record && record[0] == 0xb0) {
        const opxy::u32 physical = record[1];
        const opxy::u32 value = record[2];
        const bool pro = launchpad_pro != 0;
        opxy::u32 number =
            pro ? proLogicalCc(physical, current_mode, rightMode != kRightModePrimary) : physical;
        const bool enabled = opxy::platform::pattern_cc::enabled();
        if (!enabled) {
            if (number == kUser) {
                consumed = true;
                if (value && current_mode != kModeSettings) {
                    setMode(kModeSettings);
                }
            } else if (pro && proButtonCc(physical)) {
                consumed = true;
            }
        } else {
            // On the Pro, consume its physical buttons (including unused ones)
            // so stock never sees them; other CCs, such as pattern_cc's CC 109
            // to 123 from another controller, still pass through.
            consumed = pro ? proButtonCc(physical) : launchpadCc(number);
            if (pro && physical >= kProTrackSelectFirstCc && physical <= kProTrackSelectLastCc) {
                consumed = true;
                if (value) {
                    proTrackSelect(physical - kProTrackSelectFirstCc);
                }
            } else if (pro && physical == kProPlayCc) {
                consumed = true;
                if (value) {
                    queueProKey(kStockKeyPlay, true);
                    queueProKey(kStockKeyPlay, false);
                }
            } else if (pro && physical == kProRecordCc) {
                consumed = true;
                queueProKey(kStockKeyRecord, value != 0);
            } else if (pro && number == kProVelocityViewLogical) {
                consumed = true;
                if (value && current_mode == kModeKeys && keysColumn8Active()) {
                    endFaderModes();
                    keys_launch_latched = 0;
                    keys_launch_down = 0;
                    keys_launch_press_us = 0;
                    keys_column8_page = keys_column8_page == kKeysColumn8Velocity
                                            ? static_cast<opxy::u8>(kKeysColumn8Blank)
                                            : static_cast<opxy::u8>(kKeysColumn8Velocity);
                }
            }
            if (value && (snapshot_delete_armed_pad != 0xff || snapshot_delete_press_pad != 0xff)) {
                clearSnapshotDelete();
            }
            // Any top-row button press cancels an armed or pending Double and
            // a bars-page long press.
            if (value) {
                if (double_press_pad != 0xff || double_armed_pad != 0xff) {
                    clearDoubleState();
                }
                clearBarHold();
            }
            // The Shift pad works in every mode: Pattern view, Keys mode,
            // Scene mode and User settings. On the Pro, physical CC 19 is the
            // inert Print button, so only physical CC 90 toggles Shift.
            if (number == kPatternShiftPadCc && (!pro || physical == kProShiftCc)) {
                shiftPadButton(value);
            }
            // Alternative right-column modes (Shift + Left opens, Right arrow
            // closes) and the 64-step page (right-column pad CC 69).
            const bool altPad = rightColumnCc(number) && rightMode != kRightModePrimary;
            const bool altArrow =
                rightMode != kRightModePrimary && (number == kArrowUp || number == kArrowDown ||
                                                   number == kArrowLeft || number == kArrowRight);
            const bool seqOpen = seqPageActive();
            const bool seqPad = number == kPatternSeqCc &&
                                (current_mode == kModePatterns || current_mode == kModeKeys) &&
                                rightMode == kRightModePrimary;
            const bool seqArrow = seqOpen && (number == kArrowUp || number == kArrowDown ||
                                              number == kArrowLeft || number == kArrowRight);
            const bool openAlt = value && number == kArrowLeft && shift_pad_held &&
                                 rightMode == kRightModePrimary &&
                                 (current_mode == kModePatterns || current_mode == kModeKeys);
            // A second Shift + Left while the Keys track selector is open
            // toggles between tracks 1..8 and tracks 9..16.
            const bool altPageToggle = value && number == kArrowLeft && shift_pad_held &&
                                       rightMode == kRightModeTracks && current_mode == kModeKeys;
            const bool customCc =
                altPad || altArrow || openAlt || altPageToggle || seqPad || seqArrow;
            if (altPad) {
                if (value) {
                    rightColumnAltPress((kTrackTopCc - number) / kTrackStep);
                }
            } else if (altPageToggle) {
                rightTrackPage = rightTrackPage ? 0u : 1u;
            } else if (altArrow) {
                if (value) {
                    rightAltArrow(number);
                }
            } else if (openAlt) {
                rightModeOpen();
            } else if (seqPad) {
                seqPageButton(value);
            } else if (seqArrow) {
                if (value) {
                    seqPageViewSwitch(number);
                }
            }
            if (customCc) {
                if (current_mode == kModeKeys) {
                    syncKeysTrack();
                }
            } else {
                // Scene/Song mode: the third right-column button is the held
                // Label modifier; releasing it cancels the label press.
                if (current_mode == kModeScenes && sceneModifierBit(number)) {
                    const opxy::u32 bit = sceneModifierBit(number);
                    if (value) {
                        scene_mod_held = static_cast<opxy::u8>(scene_mod_held | bit);
                    } else {
                        scene_mod_held = static_cast<opxy::u8>(scene_mod_held & ~bit);
                    }
                    if (bit == kSceneModifierLabel && !value) {
                        cancelSceneLabel();
                    }
                }
                bool sceneSaveChord = false;
                if (number == kScene) {
                    if (value) {
                        sceneButtonPress();
                    } else {
                        sceneButtonRelease();
                    }
                }
                if (number == kSession) {
                    if (value && scene_held) {
                        opxy::u32 project;
                        if (loadedProject(project) && saveSceneLowest(project)) {
                            scene_saved_during_hold = 1;
                        }
                        sceneSaveChord = true;
                    } else if (value) {
                        sessionButtonPress();
                    } else {
                        sessionButtonRelease();
                    }
                }
                if (!sceneSaveChord && number != kSession && value) {
                    const opxy::u32 selected = modeAfter(number, value, current_mode);
                    if (selected != current_mode) {
                        setMode(selected);
                    } else if (current_mode == kModeKeys) {
                        syncKeysTrack();
                        if (number == kKeys) {
                            if (hybridKeysLayout()) {
                                endFaderModes();
                                keys_page_layout = keys_page_layout ? 0 : 1;
                                keys_column8_page = kKeysColumn8Blank;
                                keys_corner_page = kKeysCornerBars;
                                clearBarHold();
                                clearDoubleState();
                                clearClearHold();
                                clearSnapshotHolds();
                                clearMorphState();
                                clearSnapshotTransition();
                                clearRightViews();
                                clearSeqStepHold();
                                clearSeqPage();
                                clearRightMode();
                                keys_corner_popup_pending = 0;
                                releaseHeldNotes();
                                keys_bend_up = 0;
                                keys_bend_down = 0;
                                drum_velocity_option = kDrumVelocityDefaultLevel;
                            }
                        } else if (number == kArrowLeft || number == kArrowRight) {
                            const opxy::i32 direction = number == kArrowRight ? 1 : -1;
                            if (shift_pad_held && number == kArrowRight && keysColumn8Active() &&
                                !customMenuTrack(current_track)) {
                                keysColumn8Cycle(direction);
                            } else if (customMenuTrack(current_track)) {
                                keys_corner_page = static_cast<opxy::u8>(
                                    customCornerStep(keys_corner_page, direction));
                                keys_corner_popup_page = static_cast<opxy::u8>(
                                    keys_corner_page == kKeysCornerSnapshot ? kKeysCornerSnapshot
                                                                            : kKeysCornerBars);
                                keys_corner_popup_pending = 1;
                                clearBarHold();
                                clearClearHold();
                                clearSnapshotHolds();
                                clearMorphState();
                                clearSnapshotTransition();
                                clearSeqStepHold();
                            } else if (keysColumn8Active() && !customKeysTrack(current_track)) {
                                keys_corner_page = static_cast<opxy::u8>(
                                    keysCornerStep(keys_corner_page, direction));
                                keys_corner_popup_page = keys_corner_page;
                                keys_corner_popup_pending = 1;
                                clearBarHold();
                                clearClearHold();
                                clearSnapshotHolds();
                                clearMorphState();
                                clearSnapshotTransition();
                                clearSeqStepHold();
                            }
                        } else if (number == kArrowUp || number == kArrowDown) {
                            if (customMenuTrack(current_track) &&
                                current_track >= kFxSendFirstTrack) {
                                fx_fader_bank = number == kArrowUp ? 0u : 1u;
                            } else if (current_track < kKeysTracks) {
                                key_octaves[current_track] = static_cast<opxy::i8>(
                                    octaveAfter(number, value, key_octaves[current_track]));
                            }
                        }
                    } else if (current_mode == kModeScenes) {
                        if (number == kArrowLeft || number == kArrowRight) {
                            if (shift_pad_held) {
                                current_bank =
                                    static_cast<opxy::u8>(bankAfter(number, value, current_bank));
                            } else {
                                const opxy::i32 direction = number == kArrowRight ? 1 : -1;
                                scene_page_index = static_cast<opxy::u8>(
                                    scenePageStep(scene_page_index, direction));
                            }
                        }
                    } else if (current_mode == kModePatterns) {
                        current_bank =
                            static_cast<opxy::u8>(bankAfter(number, value, current_bank));
                        setPage(pageAfter(number, value, current_page));
                    }
                }
                if (current_mode == kModeKeys) {
                    syncKeysTrack();
                }
                if (number == kPatternPerformanceCc) {
                    if (current_mode != kModeSettings) {
                        performancePadButton(value);
                    }
                } else if (number == kPatternViewCc) {
                    rightViewPadButton(value);
                } else if (number == kPatternMuteCc) {
                    if (current_mode == kModeKeys) {
                        keysMutePadButton(value);
                    } else {
                        patternMutePadButton(value);
                    }
                }
                if (current_mode == kModePatterns || current_mode == kModeScenes ||
                    current_mode == kModeKeys) {
                    if (number == kPatternMixerCc || number == kPatternSend1Cc ||
                        number == kPatternSend2Cc) {
                        if (current_mode == kModeKeys) {
                            keysHandleFaderButton(number, value);
                        } else {
                            handleFaderButton(number, value);
                        }
                    } else if (number == kPatternShiftPadCc) {
                        // Handled above for every mode.
                    }
                    // The right-column top four buttons no longer set pattern
                    // length; pattern length lives on the Keys bar page.
                }
            }
        }
    }
    if (!consumed) {
        opxy::platform::stock<void(const void*)>(OPXY_STOCK(8d58e708))(record);
    }
}

opxy::u32 sdkPatternNotesPage()
{
    return opxy::platform::pattern_notes::page();
}
opxy::u32 sdkPatternNotesScenePage()
{
    return opxy::platform::pattern_notes::scenePage();
}
opxy::u32 sdkPatternNotesSceneModifiers()
{
    return opxy::platform::pattern_notes::sceneModifiers();
}
void sdkPatternNotesSetPage(opxy::u32 value)
{
    opxy::platform::pattern_notes::setPage(value);
}
opxy::u32 sdkPatternNotesTrackBank()
{
    return opxy::platform::pattern_notes::trackBank();
}
void sdkPatternNotesSetTrackBank(opxy::u32 value)
{
    opxy::platform::pattern_notes::setTrackBank(value);
}
opxy::u32 sdkPatternNotesMode()
{
    return opxy::platform::pattern_notes::mode();
}
void sdkPatternNotesSetMode(opxy::u32 value)
{
    opxy::platform::pattern_notes::setMode(value);
}
void sdkPatternNotesSetLaunchpadPro(opxy::u32 enabled)
{
    opxy::platform::pattern_notes::setLaunchpadPro(enabled);
}
opxy::u32 sdkPatternNotesKeysColumn8()
{
    return opxy::platform::pattern_notes::keysColumn8();
}
opxy::u32 sdkPatternNotesKeysCorner()
{
    return opxy::platform::pattern_notes::keysCorner();
}
opxy::u32 sdkPatternNotesSeqPage()
{
    return opxy::platform::pattern_notes::seqPageActive() ? 1u : 0u;
}
opxy::u32 sdkPatternNotesSeqPageView()
{
    return opxy::platform::pattern_notes::seqPageView & 1u;
}
opxy::u32 sdkPatternNotesRightMode()
{
    return opxy::platform::pattern_notes::rightMode;
}
opxy::u32 sdkPatternNotesRightTrackPage()
{
    return opxy::platform::pattern_notes::rightTrackPage;
}
opxy::u32 sdkPatternNotesKeysMute()
{
    return opxy::platform::pattern_notes::keysMute();
}
opxy::u32 sdkPatternNotesKeysMuteAvailable()
{
    return opxy::platform::pattern_notes::keysMuteAvailable();
}
opxy::u32 sdkPatternNotesPatternBarView()
{
    return opxy::platform::pattern_notes::patternBarView();
}
opxy::u32 sdkPatternNotesPatternMuteView()
{
    return opxy::platform::pattern_notes::patternMuteView();
}
opxy::u32 sdkPatternNotesKeysPatternLaunch()
{
    return opxy::platform::pattern_notes::keysPatternLaunch();
}
opxy::u32 sdkPatternNotesKeysPatternLaunchPage()
{
    return opxy::platform::pattern_notes::keysPatternLaunchPage();
}
opxy::u32 sdkPatternNotesPatternRemainingTicks(opxy::u32 track)
{
    return opxy::platform::pattern_notes::patternRemainingTicks(track);
}
opxy::u32 sdkPatternNotesPatternRemainingUs(opxy::u32 track)
{
    return opxy::platform::pattern_notes::patternRemainingUs(track);
}
opxy::u32 sdkPatternNotesPatternCreateShift()
{
    return opxy::platform::pattern_notes::patternCreateShift();
}
opxy::u32 sdkPatternNotesKeysColumn8Fader()
{
    return opxy::platform::pattern_notes::keysColumn8Fader();
}
opxy::u32 sdkPatternNotesSelectedTrack()
{
    return opxy::platform::pattern_notes::selectedTrack();
}
opxy::u32 sdkPatternNotesKeysTrack()
{
    return opxy::platform::pattern_notes::keysTrack();
}
opxy::u32 sdkPatternNotesKeysRecording()
{
    return opxy::platform::pattern_notes::keysRecording();
}
opxy::u32 sdkPatternNotesActivePattern()
{
    return opxy::platform::pattern_notes::activePattern();
}
opxy::u32 sdkPatternNotesHeldPattern()
{
    return opxy::platform::pattern_notes::heldPattern();
}
opxy::u32 sdkPatternNotesSendMode()
{
    return opxy::platform::pattern_notes::sendMode();
}
opxy::u32 sdkPatternNotesSendFader(opxy::u32 track)
{
    return opxy::platform::pattern_notes::sendFader(track);
}
opxy::u32 sdkPatternNotesPatternBars(opxy::u32 track, opxy::u32 pattern)
{
    return opxy::platform::pattern_notes::patternBars(track, pattern);
}
opxy::u32 sdkPatternNotesPatternPlayingBar(opxy::u32 track)
{
    return opxy::platform::pattern_notes::patternPlayingBar(track);
}
opxy::u32 sdkPatternNotesCurrentPattern(opxy::u32 track)
{
    return opxy::platform::pattern_notes::currentPattern(track);
}
opxy::u32 sdkPatternNotesTrackMuted(opxy::u32 track)
{
    return opxy::platform::pattern_notes::trackMuted(track);
}
opxy::u32 sdkPatternNotesPatternCount(opxy::u32 track)
{
    return opxy::platform::pattern_notes::patternCount(track);
}
opxy::u32 sdkPatternNotesPatternHasNotes(opxy::u32 track, opxy::u32 pattern)
{
    return opxy::platform::pattern_notes::patternHasNotes(track, pattern);
}
opxy::u32 sdkPatternNotesPatternQueued(opxy::u32 track)
{
    return opxy::platform::pattern_notes::patternQueued(track);
}
opxy::u32 sdkPatternNotesKeyState(opxy::u32 column, opxy::u32 rowUp)
{
    return opxy::platform::pattern_notes::keyState(column, rowUp);
}
void sdkPatternNotesKeyStates(opxy::u32* states)
{
    opxy::platform::pattern_notes::keyStates(states);
}
opxy::u32 sdkPatternNotesEnabled()
{
    return opxy::platform::pattern_notes::enabled() ? 1u : 0u;
}
opxy::u32 sdkPatternNotesBrainStart(opxy::u32 track, opxy::u32 note, const void* flags)
{
    return opxy::platform::pattern_notes::brainNote(track, note, flags);
}
opxy::u32 sdkPatternNotesBrainRemap(opxy::u32 track, opxy::u32 note, const void* flags)
{
    return opxy::platform::pattern_notes::brainNote(track, note, flags);
}
void sdkPatternNotesSettingsPoll(opxy::u32 nowUs)
{
    opxy::platform::pattern_notes::settingsPoll(nowUs);
}
opxy::u32 sdkPatternNotesProjectSize()
{
    return opxy::platform::pattern_notes::projectBlobSize();
}
opxy::u32 sdkPatternNotesProjectByte(opxy::u32 index)
{
    return opxy::platform::pattern_notes::projectBlobByte(index);
}
void sdkPatternNotesProjectBegin()
{
    opxy::platform::pattern_notes::projectBlobBegin();
}
void sdkPatternNotesProjectByteIn(opxy::u32 byte)
{
    opxy::platform::pattern_notes::projectBlobByteIn(byte);
}
void sdkPatternNotesProjectApply()
{
    opxy::platform::pattern_notes::projectBlobApply();
}
void sdkPatternNotesReset()
{
    opxy::platform::pattern_notes::reset();
}
opxy::u32 sdkPatternNotesPatternDeleteView()
{
    return opxy::platform::pattern_notes::patternDeleteView();
}
opxy::u32 sdkPatternNotesPatternDeleteHold()
{
    return opxy::platform::pattern_notes::patternDeleteHold();
}
opxy::u32 sdkPatternNotesPatternLengthHold()
{
    return opxy::platform::pattern_notes::patternLengthHold();
}
