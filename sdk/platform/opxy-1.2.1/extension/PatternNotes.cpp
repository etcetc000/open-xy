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
// quantization, new pattern length, scene launch quantization and scene order. On an instrument track Keys mode always starts
// on the keys page (hybrid 6x6 grid); pressing Keys again switches to expanded
// view. Note hooks run on the MIDI task; launches queue for the
// pattern_cc controller update and settings pad presses queue for
// settings_poll(). Stock COM/System menus are not touched. A mute affects the
// whole track, survives pattern changes and dims every lit grid pad while
// keeping any pulse.
#include "PatternNotes.hpp"
#include "PatternCc.hpp"
#include "NoteContainer.hpp"
#include "Stock.hpp"
#include "StockSample.hpp"

// The hooks and helpers the assembly stubs and the Launchpad extension call
// (pattern_notes_hooks.s, pattern_notes.cpp).
extern "C" {
opxy::u32 sdk_pattern_notes_note_on(opxy::u8* record) __asm__("sdk_pattern_notes_note_on");
opxy::u32 sdk_pattern_notes_note_off(opxy::u8* record) __asm__("sdk_pattern_notes_note_off");
void sdk_pattern_notes_control_change_hook(opxy::u8* record)
    __asm__("sdk_pattern_notes_control_change_hook");
void sdk_pattern_notes_midi_in(opxy::u8* record) __asm__("sdk_pattern_notes_midi_in");
void sdk_pattern_notes_usb_midi(opxy::u8* request) __asm__("sdk_pattern_notes_usb_midi");
opxy::u32 sdk_pattern_notes_page() __asm__("sdk_pattern_notes_page");
opxy::u32 sdk_pattern_notes_scene_page() __asm__("sdk_pattern_notes_scene_page");
opxy::u32 sdk_pattern_notes_scene_modifiers() __asm__("sdk_pattern_notes_scene_modifiers");
void sdk_pattern_notes_set_page(opxy::u32 value) __asm__("sdk_pattern_notes_set_page");
opxy::u32 sdk_pattern_notes_track_bank() __asm__("sdk_pattern_notes_track_bank");
void sdk_pattern_notes_set_track_bank(opxy::u32 value)
    __asm__("sdk_pattern_notes_set_track_bank");
opxy::u32 sdk_pattern_notes_mode() __asm__("sdk_pattern_notes_mode");
void sdk_pattern_notes_set_mode(opxy::u32 value) __asm__("sdk_pattern_notes_set_mode");
void sdk_pattern_notes_set_launchpad_pro(opxy::u32 enabled)
    __asm__("sdk_pattern_notes_set_launchpad_pro");
opxy::u32 sdk_pattern_notes_keys_corner() __asm__("sdk_pattern_notes_keys_corner");
opxy::u32 sdk_pattern_notes_seq_page() __asm__("sdk_pattern_notes_seq_page");
opxy::u32 sdk_pattern_notes_seq_page_view() __asm__("sdk_pattern_notes_seq_page_view");
opxy::u32 sdk_pattern_notes_right_mode() __asm__("sdk_pattern_notes_right_mode");
opxy::u32 sdk_pattern_notes_right_track_page()
    __asm__("sdk_pattern_notes_right_track_page");
opxy::u32 sdk_pattern_notes_keys_mute() __asm__("sdk_pattern_notes_keys_mute");
opxy::u32 sdk_pattern_notes_keys_mute_available()
    __asm__("sdk_pattern_notes_keys_mute_available");
opxy::u32 sdk_pattern_notes_pattern_bar_view()
    __asm__("sdk_pattern_notes_pattern_bar_view");
opxy::u32 sdk_pattern_notes_pattern_mute_view()
    __asm__("sdk_pattern_notes_pattern_mute_view");
opxy::u32 sdk_pattern_notes_keys_pattern_launch()
    __asm__("sdk_pattern_notes_keys_pattern_launch");
opxy::u32 sdk_pattern_notes_keys_pattern_launch_page()
    __asm__("sdk_pattern_notes_keys_pattern_launch_page");
opxy::u32 sdk_pattern_notes_pattern_remaining_ticks(opxy::u32 track)
    __asm__("sdk_pattern_notes_pattern_remaining_ticks");
opxy::u32 sdk_pattern_notes_pattern_remaining_us(opxy::u32 track)
    __asm__("sdk_pattern_notes_pattern_remaining_us");
opxy::u32 sdk_pattern_notes_keys_column8() __asm__("sdk_pattern_notes_keys_column8");
opxy::u32 sdk_pattern_notes_keys_column8_fader()
    __asm__("sdk_pattern_notes_keys_column8_fader");
opxy::u32 sdk_pattern_notes_pattern_create_shift()
    __asm__("sdk_pattern_notes_pattern_create_shift");
opxy::u32 sdk_pattern_notes_selected_track() __asm__("sdk_pattern_notes_selected_track");
opxy::u32 sdk_pattern_notes_keys_track() __asm__("sdk_pattern_notes_keys_track");
opxy::u32 sdk_pattern_notes_keys_recording() __asm__("sdk_pattern_notes_keys_recording");
opxy::u32 sdk_pattern_notes_active_pattern() __asm__("sdk_pattern_notes_active_pattern");
opxy::u32 sdk_pattern_notes_held_pattern() __asm__("sdk_pattern_notes_held_pattern");
opxy::u32 sdk_pattern_notes_send_mode() __asm__("sdk_pattern_notes_send_mode");
opxy::u32 sdk_pattern_notes_send_fader(opxy::u32 track)
    __asm__("sdk_pattern_notes_send_fader");
opxy::u32 sdk_pattern_notes_pattern_bars(opxy::u32 track, opxy::u32 pattern)
    __asm__("sdk_pattern_notes_pattern_bars");
opxy::u32 sdk_pattern_notes_pattern_playing_bar(opxy::u32 track)
    __asm__("sdk_pattern_notes_pattern_playing_bar");
opxy::u32 sdk_pattern_notes_playing() __asm__("sdk_pattern_notes_playing");
opxy::u32 sdk_pattern_notes_current_pattern(opxy::u32 track)
    __asm__("sdk_pattern_notes_current_pattern");
opxy::u32 sdk_pattern_notes_track_muted(opxy::u32 track)
    __asm__("sdk_pattern_notes_track_muted");
opxy::u32 sdk_pattern_notes_pattern_count(opxy::u32 track)
    __asm__("sdk_pattern_notes_pattern_count");
opxy::u32 sdk_pattern_notes_pattern_has_notes(opxy::u32 track, opxy::u32 pattern)
    __asm__("sdk_pattern_notes_pattern_has_notes");
opxy::u32 sdk_pattern_notes_pattern_queued(opxy::u32 track)
    __asm__("sdk_pattern_notes_pattern_queued");
opxy::u32 sdk_pattern_notes_key_state(opxy::u32 column, opxy::u32 row_up)
    __asm__("sdk_pattern_notes_key_state");
void sdk_pattern_notes_key_states(opxy::u32* states) __asm__("sdk_pattern_notes_key_states");
void sdk_pattern_notes_settings_poll(opxy::u32 now_us) __asm__("sdk_pattern_notes_settings_poll");
opxy::u32 sdk_pattern_notes_enabled() __asm__("sdk_pattern_notes_enabled");
opxy::u32 sdk_pattern_notes_pattern_delete_view()
    __asm__("sdk_pattern_notes_pattern_delete_view");
opxy::u32 sdk_pattern_notes_pattern_delete_hold()
    __asm__("sdk_pattern_notes_pattern_delete_hold");
opxy::u32 sdk_pattern_notes_pattern_length_hold()
    __asm__("sdk_pattern_notes_pattern_length_hold");
void sdk_pattern_notes_reset() __asm__("sdk_pattern_notes_reset");
opxy::u32 sdk_pattern_notes_brain_start(opxy::u32 track, opxy::u32 note,
                                         const void* flags)
    __asm__("sdk_pattern_notes_brain_start");
opxy::u32 sdk_pattern_notes_brain_remap(opxy::u32 track, opxy::u32 note,
                                         const void* flags)
    __asm__("sdk_pattern_notes_brain_remap");
opxy::u32 sdk_pattern_notes_project_size() __asm__("sdk_pattern_notes_project_size");
opxy::u32 sdk_pattern_notes_project_byte(opxy::u32 index) __asm__("sdk_pattern_notes_project_byte");
void sdk_pattern_notes_project_begin() __asm__("sdk_pattern_notes_project_begin");
void sdk_pattern_notes_project_byte_in(opxy::u32 byte) __asm__("sdk_pattern_notes_project_byte_in");
void sdk_pattern_notes_project_apply() __asm__("sdk_pattern_notes_project_apply");
}

namespace opxy { namespace platform { namespace pattern_notes {
void project_blob_apply();
void release_held_notes();
void set_selected_track(u32 value);
void sync_keys_track();
void set_mode(u32 value);
void set_launchpad_pro(u32 enabled);
bool held_on_track(u32 track, u32 note);
namespace {
i32 track_parameter(u32 track, u32 index);
void set_stored_parameter(u32 track, u32 index, i32 value);
void set_active_pattern(u32 track, u32 pattern);
bool arp_on(u32 track);
u32 keys_corner_page_current();
bool keys_column8_active();
bool button_held_us(u32 now_us, u32 start_us);
u32 held_mapped(u8 code);
void arp_latch_clear(u32 track, bool send_offs, bool unheld_only);
void arp_latch_clear_track(u32 track, bool send_offs);
void clear_scene_edit();
void cancel_scene_label();
void clear_scene_colours();
bool scene_used(u32 project, u32 scene);
const u32 kPlayerNoteOff = 0x8d57ed70;
// Written by the MIDI task on a button press and by the extension at connect;
// one byte each, so a read never sees a half-written value.
volatile u8 project_blob_pending;
volatile u8 current_page;
volatile u8 current_bank;
volatile u8 current_mode;
// 1 when the attached pad is a Launchpad Pro MK3. The Pro uses the same page,
// mode and grid logic through button translation and sends live pad velocity.
// 0 keeps the Mini MK3 fixed-velocity behaviour.
volatile u8 launchpad_pro;
// Pro transport buttons: physical Play (CC 20) and Record (CC 10) queue stock
// key events (key 51 Play, key 50 Record) and settings_poll sends them to
// stock's queued key dispatch. Each ring entry is key | (pressed << 8).
const u32 kStockKeyDispatch = 0x8c0b5d58, kKeyInputEnabled = 0x08023c48;
const u32 kStockKeyPlay = 51, kStockKeyRecord = 50;
volatile u8 pro_key_head, pro_key_tail;
volatile u16 pro_key_queue[8];
volatile u8 current_track;
// Keys mode on an instrument track: 1 shows the keys page layout (6x6 grid,
// pitch bend pads, Clear/Double pads, and arpeggiator, filter, synth and bar
// length top-corner pages); 0 is the expanded view (8x8 grid only). Keys mode
// always enters with 1; a second Keys press toggles it. Cleared when Keys mode
// is left or reset.
volatile u8 keys_page_layout;
// Keys column 8 view in drum/keys page Keys mode (kKeysColumn8*). Reset when
// the layout or selected track changes and when Keys mode is left.
volatile u8 keys_column8_page;
// Keys top-corner page in drum/keys page Keys mode (kKeysCornerBars is the
// default, then kKeysCornerArp or kKeysCornerSnapshot). Left and Right arrows
// cycle it; it resets to the pattern bar-length page on mode or layout
// changes.
volatile u8 keys_corner_page;
// Right-column alternative mode: kRightModePrimary, kRightModeRows (Session
// row launcher: right-column pads launch grid rows on the current bank/page)
// or kRightModeTracks (Keys track selector: right-column pads select a Keys
// track, right_track_page 0 shows tracks 1..8 and 1 shows 9..16). Shift + Left
// opens it, Right arrow closes it.
volatile u8 right_mode, right_track_page;
// 64-step sequencer page (right-column pad CC 69 in Pattern view and Keys
// mode): tap latches, hold is temporary. seq_page_view 0 shows bars 1..4 and
// 1 shows bars 5..8.
volatile u8 seq_page_latched, seq_page_down, seq_page_view;
volatile u32 seq_page_press_us;
// Keys track selected through the Keys track selector: while keys_track_manual
// is set, Keys mode keeps current_track even when it differs from the XY
// selected track. It snaps back to the XY active track when the XY selects
// another track (keys_track_manual_stock is the XY track seen at selection).
volatile u8 keys_track_manual, keys_track_manual_stock;
// Right-column View pad (CC 79): in Pattern view it opens the bottom-row bar
// length view, in Keys mode it opens the column 8 pattern launch overlay.
// A tap toggles the latch; holding shows the view only while held.
volatile u8 pattern_bar_latched, pattern_bar_down;
volatile u32 pattern_bar_press_us;
volatile u8 keys_launch_latched, keys_launch_down;
volatile u32 keys_launch_press_us;
// Right-column Mute pad (CC 59): while held or latched in Pattern view the
// bottom grid row toggles each track's mute. In Keys mode on the drum page it
// is a held or tap-latched modifier that mutes drum pads, replacing the old
// Shift + drum pad gesture; on the instrument grid it does nothing.
volatile u8 pattern_mute_latched, pattern_mute_down;
volatile u32 pattern_mute_press_us;
volatile u8 keys_mute_latched, keys_mute_down;
volatile u32 keys_mute_press_us;
// Pending Keys subpage name popup, emitted by settings_poll().
volatile u8 keys_corner_popup_pending, keys_corner_popup_page;
// 64-step page held step: the held pad (0xff when none), its track, bar, step
// and active pattern value, mode 1 while a short tap still toggles the last
// note on release or 2 when the press toggled live notes, whether the normal
// long press threshold passed, whether the double hold threshold passed (the
// note-length span and later-step sustain are active) and whether the step was
// edited while held. The stock bridge writes the held step to stock's own
// held-step word so the XY highlights the notes in it; seq_seen_mask records
// live pitches already handled and seq_pending_mask the presses waiting a poll
// to see whether stock toggled the note itself. seq_last_note stores pitch + 1
// per track (0 = none).
volatile u8 seq_hold_pad = 0xff, seq_hold_step, seq_hold_bar, seq_hold_mode;
volatile u8 seq_hold_long, seq_hold_length, seq_hold_modified, seq_hold_track;
volatile u32 seq_hold_active, seq_hold_press_us, seq_hold_project,
            seq_hold_generation;
volatile u8 seq_last_note[kKeysTracks];
volatile u8 seq_seen_mask[4], seq_pending_mask[4], seq_pending_had[4];
volatile u32 seq_pending_us;
volatile u8 seq_stock_held, seq_stock_step, seq_stock_page, seq_stock_old_page;
// Step-off memory: tapping a step with notes turns the whole step off and
// remembers all its notes; tapping that empty step again restores them.
// Keyed by project, generation, active pattern value, bar and step. Sixteen
// off steps cover a full bar, and each entry holds every note slot of a
// pattern so no note on the step is lost.
const u32 kSeqOffEntries = 16, kSeqOffNotes = notes::capacity;
struct SeqOffNote { i16 offset; u16 length; u8 pitch, velocity; };
struct SeqOffEntry {
    u32 project, generation, active;
    u8 bar, step, count, valid;
    SeqOffNote notes[kSeqOffNotes];
};
SeqOffEntry seq_off_cache[kSeqOffEntries];
u8 seq_off_next;

// Right-column Performance pad (CC 89): a tap enters Performance and keeps it
// open, a hold enters only while held and returns on release. A tap while
// already in Performance returns to the mode that opened it.
volatile u8 performance_down, performance_press_in_perf, performance_return_mode;
volatile u32 performance_press_us;
// Scene mode scene page (0..3, 32 scenes each) and the scene pad held now
// (0xff when none), used to append that scene to the active song.
volatile u8 scene_page_index;
volatile u8 scene_pad_held = 0xff, scene_pad_hold_pad = 0xff;
volatile u8 scene_pad_appended;
// Velocity column 8 view row 0 to 7 for notes sent to the Launchpad Keys
// track in Keys mode. Defaults to row 7 (velocity 127). A drum track keeps its
// own row so the velocity modifier pads can raise and lower the default hit.
volatile u8 keys_velocity_level = kKeysVelocityDefaultRow;
// Custom scale edit: holding the custom scale pad shows the 12-note settings
// keyboard and lets note pads toggle pitch classes off and on.
volatile u8 custom_edit_held;
// Custom scale save slots: a long press on one of the seven pads in row 4 arms
// it (the pad flashes), a second press saves the current custom scale there,
// and any other pad cancels. A short tap recalls a saved slot. Shift + long
// press on a saved slot arms it (flashing red); a second press deletes it and
// any other pad cancels.
volatile u8 custom_slot_press_pad = 0xff, custom_slot_press_slot;
volatile u32 custom_slot_press_us;
volatile u8 custom_slot_armed_pad = 0xff, custom_slot_armed_slot;
volatile u8 custom_delete_press_pad = 0xff, custom_delete_press_slot;
volatile u32 custom_delete_press_us;
volatile u8 custom_delete_armed_pad = 0xff, custom_delete_armed_slot;
// Performance send previews: the top row (row_up 7, pink) sets Send 1 to
// maximum and the second row (row_up 6, purple) sets Send 2 to maximum. Each
// row/send keeps its own hold count and saved live value so releasing one row
// leaves the other row's send untouched.
struct PerfSendHold {
    u8 count1, count2;
    u32 project, generation;
    i32 saved1, saved2;
};
volatile PerfSendHold perf_send_hold[8];
volatile u8 perf_send_pad[kPads];
// Drum page: five green velocity level pads in column 7 rows 1..5 (row_up
// 0..4, top = 127, bottom = 1); the selection is latched by a tap.
volatile u8 drum_velocity_option = kDrumVelocityDefaultLevel;
// Track 9 Brain enable row: bit c controls whether Brain affects track c+1
// (tracks 1..8). All tracks are controlled by default.
volatile u8 brain_track_mask = 0xff;
volatile i8 drum_mute_saved[kKeysTracks][kDrumNotes];
volatile u32 drum_mute_saved_mask[kKeysTracks];
volatile u32 drum_mute_project, drum_mute_generation;
// Keys Clear notes/Clear parameters pads: the pad and action tracked for the
// long press hold, and whether the hold is armed (the pad pulses until a second tap
// of the same pad applies it or a tap of the other Clear pad cancels it).
volatile u8 clear_hold_pad = 0xff, clear_hold_which, clear_hold_armed;
volatile u32 clear_hold_press_us, clear_hold_project, clear_hold_generation;
// Keys undo pad: long press and release to apply stock's single-track
// undo. The pad pulses when the hold is armed.
volatile u8 undo_hold_pad = 0xff, undo_hold_armed, undo_hold_track;
volatile u32 undo_hold_press_us, undo_hold_project, undo_hold_generation;
// Per-track Keys octaves; track 3 (index 2) starts one octave down.
volatile i8 key_octaves[kKeysTracks] = {0, 0, -1, 0, 0, 0, 0, 0};
// Mapped MIDI note held by each pad (index row_up * 8 + column), stored as
// note + 1 so 0 means none and MIDI note 0 is representable, and the fixed
// track it plays on. kCurrentTrackPad means the selected track; Performance
// pads store the punch-in FX track or the tape track.
volatile u8 held[kPads];
volatile u8 held_track[kPads];
// 1 when this pad's press started a stock note, 0 when its note-on was
// suppressed. A suppressed duplicate must not keep the note alive when the
// pad that started the note releases.
volatile u8 held_owner[kPads];
const u8 kCurrentTrackPad = 0xff;
u32 held_track_for(u32 pad) {
    const u8 track = held_track[pad];
    return track == kCurrentTrackPad ? current_track : track;
}
const u8 kNoPad = 0xff;
// Keys top-corner bar page: the bar pad held for the long press time sets
// the active track's current pattern length. bar_hold_active is the pattern
// value (track * 16 + pattern + 1) it applies to.
volatile u8 bar_hold_pad = 0xff, bar_hold_bar;
volatile u32 bar_hold_active, bar_hold_us, bar_hold_project, bar_hold_generation;
// Keys top-corner Double pad confirm press: a press is a candidate while held
// (double_press_pad); after the long press time it arms (double_armed_pad) and
// pulses red until a second press confirms or any other pad or button cancels.
volatile u8 double_press_pad = 0xff, double_armed_pad = 0xff;
volatile u32 double_press_active, double_press_us, double_press_project,
            double_press_generation;
volatile u32 double_armed_active, double_armed_project, double_armed_generation;
// Snapshot page: seven snapshot pads each for the filter (tracks 1..8 only)
// and the active synth engine (all 16 tracks), per loaded project and track.
// The filter bank stores the filter on/off byte, filter type and four filter
// parameters; the parameter bank stores the eight M1 engine parameters (track
// parameter words 0..7). A project change clears both banks.
volatile u8 snapshot_press_pad = 0xff, snapshot_press_slot, snapshot_press_bank;
volatile u32 snapshot_press_us;
volatile u8 snapshot_armed_pad = 0xff, snapshot_armed_slot, snapshot_armed_bank;
volatile u8 snapshot_delete_press_pad = 0xff, snapshot_delete_press_slot,
            snapshot_delete_press_bank;
volatile u32 snapshot_delete_press_us;
volatile u8 snapshot_delete_armed_pad = 0xff, snapshot_delete_armed_slot,
            snapshot_delete_armed_bank;
volatile u32 snapshot_project, snapshot_generation;
volatile u16 filter_snapshot_valid[kSnapshotFilterTracks];
volatile i32 filter_snapshot_value[kSnapshotFilterTracks][kSnapshotSlots][kFilterParamCount];
volatile u8 filter_snapshot_on[kSnapshotFilterTracks][kSnapshotSlots];
volatile u32 filter_snapshot_type[kSnapshotFilterTracks][kSnapshotSlots];
volatile u16 synth_snapshot_valid[kKeysTracks];
volatile i32 synth_snapshot_value[kKeysTracks][kSnapshotSlots][kSnapshotSynthParams];
// Level snapshot banks (2 tape mix, 3 FX I send, 4 FX II send): one set of
// seven slots per bank with 8 tape levels or 16 send levels each.
volatile u8 level_snapshot_valid[kSnapshotBanks - kSnapshotTapeBank];
volatile i32 level_snapshot_value[kSnapshotBanks - kSnapshotTapeBank][kSnapshotSlots][kSnapshotLevels];
// Snapshot modulation state: one modulator pad per bank (0 filter, 1
// parameter, 2..4 level banks). Pressing the modulator and a stored snapshot
// transitions from the current live settings to that snapshot over the time
// left in the playing pattern; the target pulses red while modulating. The
// active snapshot in each bank is shown green.
volatile u8 snapshot_active_slot[kSnapshotBanks];
volatile u8 snapshot_modulator_pad[kSnapshotBanks];
// Per-bank transition start values captured from the live parameters when the
// modulation begins, the target slot, and the timing/project identity.
volatile i32 snapshot_transition_start_value[kSnapshotBanks][kSnapshotLevels];
volatile u8 snapshot_transition_active[kSnapshotBanks],
            snapshot_transition_track[kSnapshotBanks],
            snapshot_transition_to[kSnapshotBanks];
volatile u32 snapshot_transition_start_us[kSnapshotBanks],
            snapshot_transition_duration_us[kSnapshotBanks],
            snapshot_transition_project[kSnapshotBanks],
            snapshot_transition_generation[kSnapshotBanks],
            snapshot_transition_last_step[kSnapshotBanks];
// Tracks 15..16 send-fader bank: 0 edits sends for tracks 1..8, 1 for
// tracks 9..16 (Up/Down arrows).
volatile u8 fx_fader_bank;
// Arpeggiator hold latch: Launchpad keys released while hold is on stay in the
// stock arpeggiator key list and are recorded here (one bit per MIDI note).
// Turning hold off sends stock's player note-off for latched notes that are
// not physically held and clears the latch.
volatile u32 arp_latch[kKeysTracks][4];
// Pattern copy chord: while a pattern pad is held, an empty pad in the same
// track receives a copy. The pad index lets the physical release clear it.
volatile u8 pattern_copy_active, pattern_copy_track, pattern_copy_source,
            pattern_copy_pad = kNoPad;
// Button holds and the generic Shift pad (the red bottom button of the
// Launchpad track column, CC 19). This is not the OP-XY Shift key.
// clock_us is the low 32 bits of motion time (microseconds).
volatile u8 scene_held, shift_pad_held, scene_saved_during_hold;
volatile u32 clock_us;
// Scene/Song modifiers held on the top four right-column buttons: bit 0
// Play, bit 1 Insert, bit 2 Replace and bit 3 Label. Insert/Replace select
// one used bottom scene first; Label is active only while held.
volatile u8 scene_mod_held;
volatile u8 scene_edit_scene = 0xff, scene_edit_kind;
volatile u8 label_pad = 0xff, label_scene = 0xff, label_long, label_pulse_scene = 0xff;
volatile u32 label_press_us;
// Scene colour labels (0 default, 1..7 palette), per loaded project.
volatile u8 scene_colour[kSceneUiScenes];
volatile u32 scene_colour_project, scene_colour_generation;
// Scene/song-slot delete: Shift + long press on a used scene pad or song slot
// arms it (pulsing red); a second press deletes it and any other pad cancels.
// kind 1 is a scene, kind 2 a song slot.
volatile u8 scene_delete_press_pad = 0xff, scene_delete_press_target,
            scene_delete_press_kind;
volatile u32 scene_delete_press_us;
volatile u8 scene_delete_pad = 0xff, scene_delete_target, scene_delete_kind;
volatile u32 scene_delete_project, scene_delete_generation;
// Pattern delete: Shift + long press on an existing pattern pad arms it
// (pulsing red); a second press deletes it and any other pad cancels. While
// armed == 0 and pad != kNoPad the press is a candidate waiting for the hold.
volatile u8 delete_hold_pad = kNoPad, delete_hold_track, delete_hold_pattern,
            delete_hold_armed;
volatile u32 delete_hold_press_us, delete_hold_project, delete_hold_generation;
// Session selects Pattern view on release.
volatile u8 session_down;
// Pattern view faders: pressing a send/mixer button immediately shows its
// temporary fader page. A release without a value change latches the page with
// persistent values; a value changed while held previews live and restores the
// previous live words on release without latching.
volatile u8 fader_latch, fader_latch_before, fader_button;
// Keys column 8 send/mixer hold: the button held (CC 29/39/49), the column 8
// view to return to, and the temporary live target in fader_hold.
volatile u8 keys_fader_button, keys_fader_before;
volatile u32 fader_press_us, keys_fader_press_us;
struct FaderHold {
    u8 mode, changed;
    u32 project, generation;
    i32 saved[pattern_cc::kTracks];
    i32 target[pattern_cc::kTracks];
};
volatile FaderHold fader_hold;
// The last pattern triggered from a pad; active_pattern() falls back to the
// current pattern of stock's selected track when this is unset or stale.
volatile u8 active_pattern_valid, active_pattern_track, active_pattern_index;
volatile u32 active_pattern_project;
// The stock selected-track byte last seen; a track change clears the active
// pattern cache so the bar display follows the newly selected track.
volatile u8 stock_track_seen;
// Keys mode follows the XY's selected track (840a0534). current_track is the
// active Keys track and changes when the XY selected track changes. Column 8
// bars, bar page pads and keys page bars use its current pattern.
// Stock's per-track 128-pitch note gate map (note_activity.cpp): set at
// 8d5b7d54 on every note start, sequenced or live, and cleared at 8d5b7d2c on
// note-off. It is a GUI-side snapshot, not an audio envelope.
const u32 kNoteMap = 0x86bda258u;
// Stock's sounding-note table: 50 32-byte entries at controller + 0x2a08, count
// at + 0x3048, track at entry + 0xc and pitch at + 0xd. Synthetic no-op
// releases must avoid pitches in this table too: an entry can exist while the
// GUI note gate map is clear, and releasing it would cut another live note.
const u32 kNoteController = 0x860c6adcu;
const u32 kNoteTable = kNoteController + 0x2a08, kNoteTableCount = kNoteController + 0x3048;
const u32 kNoteTableEntries = 50, kNoteTableBytes = 32;
bool note_active(u32 track, u32 note) {
    return track < kKeysTracks && note < 128u &&
           byte(kNoteMap + track * 128u + note) != 0;
}
// Stock's live-record flags beside the two play bytes: armed (recording latched
// with Record+Play) and Record held. Either one means notes played now are
// being recorded.
const u32 kRecordArmed = 0x860c9b3bu, kRecordHeld = 0x860c9b3cu;
bool live_recording() { return byte(kRecordArmed) || byte(kRecordHeld); }
bool note_in_table(u32 track, u32 note) {
    if (track >= kKeysTracks || note >= 128u) return false;
    u32 count = word(kNoteTableCount);
    if (count > kNoteTableEntries) count = kNoteTableEntries;
    for (u32 i = 0; i < count; ++i) {
        const u32 entry = kNoteTable + i * kNoteTableBytes;
        if (byte(entry + 0xc) == track && byte(entry + 0xd) == note) return true;
    }
    return false;
}
// Keys page pitch bend pads: written by the MIDI task and ramped on the
// controller path by apply_keys_bend(). keys_bend_cents follows the held pad
// towards +/-200 cents at 600 cents a second and returns to 0 on release.
volatile u8 keys_bend_up, keys_bend_down, keys_bend_track = kNoPad;
volatile i32 keys_bend_sent;
bool keys_bend_ticked;
u32 keys_bend_last_tick, keys_bend_carry, keys_bend_last_send;
i32 keys_bend_cents;
// Per-pad marker for a press that started no stock note and whose synthetic
// release stock calls straight away. A mask per pad, not one shared marker, so
// overlapping messages cannot clear or consume another pad's suppression.
volatile u8 suppress_pending[kPads];
const u32 kProjectDirty = 0x8d585ee8;
const u32 kRefreshTrack = 0x8d587668, kPublishTrack = 0x8d597730;
// kProject points to the current project data (scenes, patterns). Stock's GUI
// parameter object is separate and fixed at kProjectBase; its live track words
// start at kProjectBase + 0x4080, and 8d5acea8/8d5acf28 take kProjectBase.
const u32 kProject = 0x840a0524, kProjectGeneration = 0x840a0538;
const u32 kProjectBase = 0x86bd027c, kPadLevel = 0x1d, kPublishPad = 0x8d4d5f18;
const u32 kSceneOffset = 0x98, kSceneBytes = 33, kSceneByte = 6, kFlagsOffset = 16;
const u32 kSceneUsedOffset = 32;
const u32 kScenes = (0xd7c - kSceneOffset) / kSceneBytes;
// Stock song edit helpers: 8d5842a0(project) clears the Scene-mode bit
// (project +7 bit 4), which also disables song playback; 8d585898(position,
// scene) inserts an entry and shifts later entries forward; 8d5859f8(index)
// removes one. Song cue playback is quantized in PatternCc.cpp.
const u32 kSongModeClear = 0x8d5842a0;
const u32 kSongInsert = 0x8d585898, kSongRemove = 0x8d5859f8;
// Stock's 58-word track parameter block at the fixed base + 0x4080; FX I and
// FX II sends are words 22 and 23 and track volume is word 41. The live setter
// only changes the live word and publishes, so the send restore never changes
// stored project data; settings_poll refreshes the held send live each update.
// Volume uses the persistent setter so it stays changed.
const u32 kProjectParameters = kProjectBase + 0x4080, kTrackParameterWords = 58;
const u32 kSetParameterLive = 0x8d5acea8, kSetParameter = 0x8d5acf28;
// Stock's track filter state: the track data block (8d587708) holds the filter
// type word at +0x28 and the on byte at +0x2c. The setters mark the project
// dirty; 8d4dc6dc(track, type, on) publishes the filter to the audio side (and
// caches it on the GUI side).
const u32 kFilterTypeGet = 0x8d5878d4, kFilterTypeSet = 0x8d58789c;
const u32 kFilterOnGet = 0x8d587970, kFilterOnSet = 0x8d587934;
const u32 kFilterPublish = 0x8d4dc6dc;
// Stock's mute setter (8d5934fc), called from stock's CC 9 handler at 8d58e7d2:
// writes the scene flag (8d585394) and publishes it to the audio side (8d4dc8d2).
// It ignores R0; pass stock's controller object as the handler does.
const u32 kController = 0x860c6adc, kMute = 0x8d5934fc;
// Stock's pattern-parameter clear and single-track undo entries:
// 8d587a68(pattern record) resets the lock-derived automation lists,
// 8d591948(controller) clears the undo identities, and
// 8d5929f0(controller) swaps the pattern notes and derived lists with the
// snapshot (returns 1 for undo, 2 for redo). The undo identity fields are
// controller + 0x4610 (track), +0x4614 (pattern) and +0x4618 (spent flag,
// nonzero after an undo).
const u32 kResetPatternAutomation = 0x8d587a68, kClearUndo = 0x8d591948,
          kPatternUndo = 0x8d5929f0;
const u32 kUndoIdentityTrack = kController + 0x4610;
const u32 kUndoIdentityPattern = kController + 0x4614;
const u32 kUndoSpent = kController + 0x4618;
// Stock's strip pitch-bend entry: 8d5974e0(controller, track, pressure, source)
// with full deflection +/-8191 and 0 centered (as bend_keys uses it).
const u32 kPitchBendContact = 0x8d5974e0;
const i32 kPitchBendFullPressure = 8191;
const i32 kPitchBendRangeCents = 200;
const u32 kPitchBendCentsPerSecond = 600;
const u32 kPitchBendSendEveryUs = 20000;
const u32 kPitchBendHoldEveryUs = 100000;
// Stock's player record: type at +0x34 and on byte at +0x30, written by
// stock's own setters (8d5861f0 and 8d5860a8). The arpeggio player is type 2;
// 8d57ef3c builds a missing player object, 8d57f114 replaces it, 8d5863d8
// returns the eight parameter words and 8d586474 writes one persistently.
const u32 kPlayerType = 0x8d586298, kSetPlayerType = 0x8d5861f0;
const u32 kSetPlayerOn = 0x8d5860a8;
const u32 kPlayerEnsure = 0x8d57ef3c, kPlayerRebuild = 0x8d57f114;
const u32 kPlayerParams = 0x8d5863d8, kSetPlayerParam = 0x8d586474;
const u32 kArpPlayerType = 2;
// Stock's resolved Brain triple at 860bf520. Stock's getter 8d58b324 reads
// flags at +0 and +8 and copies a four-word triple's first three words from
// +0x0c, +0x40 or +0x74. The words are the parent scale root, the song key
// (the note stock's Brain display shows) and the parent family (0/1). The
// parent root and family select the seven pitch classes stock's Brain uses
// (8d5ab190); the key chooses the mode name (8d5aafcc, 8d5aaeb8).
const u32 kBrainResolved = 0x860bf520;

// Stock's note-off handler (8d58e44a), called to release held Keys notes on
// the old track before a track change, while the old track is still selected.
const u32 kNoteOffHandler = 0x8d58e44a;
volatile bool releasing_held;
volatile u8 releasing_track;

// Stock's popup call (8d549168(text, line, 0, seconds_bits)); line 0 centers
// the text and line 1 puts it at the top. 0x3f000000 is 2.0 seconds in
// binary32 bits.
const u32 kPopup = 0x8d549168, kPopupLine = 0, kPopupSeconds = 0x3f000000u;
const char* const kQuantLabels[pattern_cc::kQuantizationChoices] = {
    "off", "1/32", "1/16", "1/8", "1/4", "1/2", "1 bar",
    "2 bars", "3 bars", "4 bars", "5 bars", "6 bars", "7 bars", "8 bars",
    "pattern"
};
const char* const kLongPressLabels[pattern_cc::kLongPressChoices] = {
    "short", "medium", "long"
};
const char* const kTrack11Labels[pattern_cc::kTrack11ModeChoices] = {
    "Keys", "Drums"
};
const char* const kRootLabels[12] = {
    "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"
};
const char* const kScaleLabels[pattern_cc::kScaleChoices] = {
    "chromatic", "major", "minor", "brain", "dorian", "phrygian",
    "lydian", "mixolydian", "locrian", "custom"
};
const char* const kLengthLabels[pattern_cc::kPatternBars] = {
    "1 bar", "2 bars", "3 bars", "4 bars",
    "5 bars", "6 bars", "7 bars", "8 bars"
};
// The MIDI task queues settings actions; the controller path applies them and
// shows the popup in settings_poll().

void copy_text(char* out, const char* text, u32 size) {
    u32 i = 0;
    if (text) for (; i + 1 < size && text[i]; ++i) out[i] = text[i];
    out[i] = 0;
}

// The Brain's stored key, seven-note pitch-class mask relative to that key,
// and stock mode index (0 major .. 6 locrian).
bool brain_state(u32& root, u32& mask, u32& mode) {
    if (!word(kProject) || word(kProject + 4)) return false;
    const u32 source = kBrainResolved +
        (byte(kBrainResolved) ? 0x0c : byte(kBrainResolved + 8) ? 0x40 : 0x74);
    const u32 parent_root = word(source), key = word(source + 4), family = word(source + 8);
    return brain_mode(parent_root, key, family, root, mask, mode);
}

// Track 9 row 4 selects which of tracks 1..8 Brain controls.
bool brain_controls_track(u32 track) {
    if (!pattern_cc::brain()) return false;
    return track >= kSnapshotFilterTracks ||
           (brain_track_mask & (1u << track)) != 0;
}

// The resolved root and scale mask used by Keys mode. Mask 0 is chromatic.
u32 resolved_root(u32& mask, u32 track = 0xffffffffu) {
    if (brain_controls_track(track)) {
        u32 brain_root = 0, brain_mask = 0, brain_scale = 0;
        if (brain_state(brain_root, brain_mask, brain_scale)) {
            mask = brain_mask;
            return brain_root;
        }
        mask = 0;
        return pattern_cc::root_note();
    }
    if (pattern_cc::scale() == pattern_cc::kScaleCustom) {
        mask = pattern_cc::custom_mask();
        return pattern_cc::root_note();
    }
    mask = pattern_cc::scale_mask(pattern_cc::scale());
    return pattern_cc::root_note();
}

// The selected key/scale as a root and pitch-class mask for the User settings
// keyboard. limited is false for chromatic (all 12 notes lit); an unresolved
// Brain shows only its saved root note.
struct SettingsScale {
    u32 root, mask;
    bool limited;
};
SettingsScale settings_scale() {
    SettingsScale s = {pattern_cc::root_note(), pattern_cc::kScaleCustomAll, false};
    if (pattern_cc::brain()) {
        u32 brain_root = 0, brain_mask = 0, brain_scale = 0;
        if (brain_state(brain_root, brain_mask, brain_scale)) {
            s.root = brain_root;
            s.mask = brain_mask;
        } else {
            s.root = pattern_cc::root_note();
            s.mask = 1u;
        }
        s.limited = true;
        return s;
    }
    const u32 scale = pattern_cc::scale();
    if (scale == pattern_cc::kScaleChromatic) return s;
    if (scale == pattern_cc::kScaleCustom) {
        s.mask = pattern_cc::custom_mask();
        s.limited = true;
        return s;
    }
    const u32 mask = pattern_cc::scale_mask(scale);
    if (mask) {
        s.mask = mask;
        s.limited = true;
    }
    return s;
}

void append_text(char* out, u32 size, const char* text) {
    u32 n = 0;
    while (n < size && out[n]) ++n;
    if (text) copy_text(out + n, text, n < size ? size - n : 0);
}

void popup_text(char* out, u32 size, const char* prefix, const char* label) {
    copy_text(out, prefix, size);
    if (label) append_text(out, size, label);
}

// The MIDI task queues settings actions and the controller path drains them.
// Each slot packs the action in the high nibble and its value in the low nibble.
enum SettingsAction {
    kActionRoot = 1, kActionScale, kActionBrain, kActionQuant,
    kActionSceneOrder, kActionSceneQuant, kActionNewPatternLength,
    kActionToggleNote, kActionSaveCustomSlot, kActionRecallCustomSlot,
    kActionDeleteCustomSlot, kActionLongPress, kActionAutoCapture,
    kActionTrack11Mode
};
const u32 kSettingsQueue = 16;
volatile u8 settings_queue[kSettingsQueue];
volatile u8 settings_head, settings_tail;
void queue_action(u8 action, u8 value) {
    const u8 head = settings_head;
    const u8 next = static_cast<u8>((head + 1u) % kSettingsQueue);
    if (next == settings_tail) return;  // full: drop this action
    settings_queue[head] = static_cast<u8>((action << 4) | (value & 0x0fu));
    settings_head = next;
}
void clear_settings_queue() {
    settings_head = settings_tail = 0;
}

void end_fader_modes();
bool loaded_project(u32& project);
bool hybrid_keys_layout();
void apply_default_keys_layout();
void clear_snapshot_holds();
void clear_morph_state();
void seq_stock_release();
bool seq_page_active();
u32 seq_target_track();

void clear_delete_hold() {
    delete_hold_pad = kNoPad;
    delete_hold_track = 0;
    delete_hold_pattern = 0;
    delete_hold_armed = 0;
    delete_hold_press_us = 0;
    delete_hold_project = 0;
    delete_hold_generation = 0;
}
bool project_generation_matches(u32 project, u32 generation) {
    u32 current;
    return loaded_project(current) && current == project &&
           word(kProjectGeneration) == generation;
}
// True when now_us is past the long press time and the press started at
// start_us (which is set to now_us when it was not stamped yet).
bool hold_time_passed(u32 now_us, volatile u32& start_us) {
    if (!now_us) return false;
    if (!start_us) start_us = now_us;
    const u32 elapsed = now_us - start_us;
    return elapsed >= button_hold_us() && elapsed < 0x80000000u;
}
void clear_scene_delete() {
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
// Confirm an armed pattern delete (second press on the pulsing pad).
void confirm_delete_hold(u32 pad) {
    if (delete_hold_pad == kNoPad || delete_hold_pad != pad || !delete_hold_armed) return;
    u32 project;
    const u32 track = delete_hold_track, pattern = delete_hold_pattern;
    if (loaded_project(project) &&
        fader_restore_allowed(project, word(kProjectGeneration),
                              delete_hold_project, delete_hold_generation) &&
        track < pattern_cc::kTracks &&
        pattern < pattern_cc::pattern_count(track)) {
        if (active_pattern_valid && active_pattern_track == track) active_pattern_valid = 0;
        pattern_cc::queue_delete(track, pattern);
    }
    clear_delete_hold();
}
// Release of a delete candidate press: a short Shift tap launches the pattern
// and an armed pad stays armed for its confirming second press.
void release_delete_hold(u32 pad) {
    if (delete_hold_pad == kNoPad || delete_hold_pad != pad || delete_hold_armed) return;
    const u32 track = delete_hold_track, pattern = delete_hold_pattern;
    clear_delete_hold();
    if (track < pattern_cc::kTracks && pattern < pattern_cc::pattern_count(track)) {
        set_active_pattern(track, pattern);
        pattern_cc::control_change(pattern_cc::kFirstCc + track, pattern + 1);
    }
}
// Release of a scene/song-slot delete candidate press: a short Shift tap
// selects the scene or cues the song slot; an armed pad stays armed for its
// confirming second press. Any other grid press cancels the armed delete and
// does nothing else.
void release_scene_delete_press(u32 pad) {
    if (scene_delete_press_pad == 0xff || scene_delete_press_pad != pad) return;
    const u32 kind = scene_delete_press_kind, target = scene_delete_press_target;
    scene_delete_press_pad = 0xff;
    scene_delete_press_target = 0;
    scene_delete_press_kind = 0;
    scene_delete_press_us = 0;
    if (scene_mod_held & kSceneModifierLabel) return;
    u32 project;
    if (!loaded_project(project)) return;
    if (kind == 1 && target < kSceneUiScenes && scene_used(project, target))
        pattern_cc::queue_scene(target);
    else if (kind == 2)
        pattern_cc::queue_song(target);
}
void clear_clear_hold() {
    clear_hold_pad = kNoPad;
    clear_hold_which = 0;
    clear_hold_armed = 0;
    clear_hold_press_us = 0;
    clear_hold_project = 0;
    clear_hold_generation = 0;
}
void clear_undo_hold() {
    undo_hold_pad = kNoPad;
    undo_hold_armed = 0;
    undo_hold_track = 0;
    undo_hold_press_us = 0;
    undo_hold_project = 0;
    undo_hold_generation = 0;
}
void clear_bar_hold() {
    bar_hold_pad = 0xff;
    bar_hold_bar = 0;
    bar_hold_active = 0;
    bar_hold_us = 0;
    bar_hold_project = 0;
    bar_hold_generation = 0;
}
void clear_seq_step_hold() {
    if (seq_hold_pad != 0xff) seq_stock_release();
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
void clear_seq_page() {
    seq_page_latched = 0;
    seq_page_down = 0;
    seq_page_view = 0;
    seq_page_press_us = 0;
    clear_seq_step_hold();
}
void clear_right_mode() {
    right_mode = kRightModePrimary;
    right_track_page = 0;
}
void clear_seq_stock_bridge() {
    seq_stock_held = 0;
    seq_stock_step = 0;
    seq_stock_page = 0;
    seq_stock_old_page = 0;
}
void clear_double_press() {
    double_press_pad = 0xff;
    double_press_active = 0;
    double_press_us = 0;
    double_press_project = 0;
    double_press_generation = 0;
}
void clear_double_state() {
    clear_double_press();
    double_armed_pad = 0xff;
    double_armed_active = 0;
    double_armed_project = 0;
    double_armed_generation = 0;
}
void clear_custom_slot_hold() {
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
void clear_snapshot_delete() {
    snapshot_delete_press_pad = 0xff;
    snapshot_delete_press_slot = 0;
    snapshot_delete_press_bank = 0;
    snapshot_delete_press_us = 0;
    snapshot_delete_armed_pad = 0xff;
    snapshot_delete_armed_slot = 0;
    snapshot_delete_armed_bank = 0;
}
void clear_snapshot_holds() {
    snapshot_press_pad = 0xff;
    snapshot_press_slot = 0;
    snapshot_press_bank = 0;
    snapshot_press_us = 0;
    snapshot_armed_pad = 0xff;
    snapshot_armed_slot = 0;
    snapshot_armed_bank = 0;
    clear_snapshot_delete();
}
void clear_morph_state() {
    for (u32 bank = 0; bank < kSnapshotBanks; ++bank) {
        snapshot_active_slot[bank] = 0xff;
        snapshot_modulator_pad[bank] = 0xff;
    }
}
void clear_snapshot_transition_bank(u32 bank) {
    if (bank >= kSnapshotBanks) return;
    snapshot_transition_active[bank] = 0;
    snapshot_transition_track[bank] = 0;
    snapshot_transition_to[bank] = 0;
    snapshot_transition_start_us[bank] = 0;
    snapshot_transition_duration_us[bank] = 0;
    snapshot_transition_project[bank] = 0;
    snapshot_transition_generation[bank] = 0;
    snapshot_transition_last_step[bank] = 0;
    for (u32 i = 0; i < kSnapshotLevels; ++i)
        snapshot_transition_start_value[bank][i] = 0;
}
void clear_snapshot_transition() {
    for (u32 bank = 0; bank < kSnapshotBanks; ++bank)
        clear_snapshot_transition_bank(bank);
}
void clear_right_views() {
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
void clear_performance_pad() {
    performance_down = 0;
    performance_press_in_perf = 0;
    performance_press_us = 0;
}
void clear_snapshot_memory() {
    clear_snapshot_holds();
    clear_morph_state();
    clear_snapshot_transition();
    snapshot_project = 0;
    snapshot_generation = 0;
    for (u32 track = 0; track < kKeysTracks; ++track) {
        synth_snapshot_valid[track] = 0;
        for (u32 slot = 0; slot < kSnapshotSlots; ++slot)
            for (u32 i = 0; i < kSnapshotSynthParams; ++i)
                synth_snapshot_value[track][slot][i] = 0;
    }
    for (u32 track = 0; track < kSnapshotFilterTracks; ++track) {
        filter_snapshot_valid[track] = 0;
        for (u32 slot = 0; slot < kSnapshotSlots; ++slot) {
            filter_snapshot_on[track][slot] = 0;
            filter_snapshot_type[track][slot] = 0;
            for (u32 i = 0; i < kFilterParamCount; ++i)
                filter_snapshot_value[track][slot][i] = 0;
        }
    }
    for (u32 bank = 0; bank < kSnapshotBanks - kSnapshotTapeBank; ++bank) {
        level_snapshot_valid[bank] = 0;
        for (u32 slot = 0; slot < kSnapshotSlots; ++slot)
            for (u32 i = 0; i < kSnapshotLevels; ++i)
                level_snapshot_value[bank][slot][i] = 0;
    }
    snapshot_project = 0;
    snapshot_generation = 0;
}
void clear_arp_latches(bool send_offs) {
    for (u32 track = 0; track < kKeysTracks; ++track)
        arp_latch_clear(track, send_offs, false);
}
// True when the snapshot banks belong to the loaded project. Read-only paths
// use this so a project change never shows the old project's snapshots before
// settings_poll clears them.
bool snapshot_project_current(u32& project) {
    return loaded_project(project) && project == snapshot_project &&
           word(kProjectGeneration) == snapshot_generation;
}
// Bind the snapshot banks to the loaded project, clearing them on a project
// pointer or generation change. Returns false without a loaded project.
bool snapshot_ensure_project(u32& project) {
    if (!loaded_project(project)) return false;
    const u32 generation = word(kProjectGeneration);
    if (project != snapshot_project || generation != snapshot_generation) {
        clear_snapshot_memory();
        snapshot_project = project;
        snapshot_generation = generation;
    }
    return true;
}
u32 snapshot_tracks(u32 bank) {
    return bank == kSnapshotFilterBank ? kSnapshotFilterTracks : kKeysTracks;
}
bool snapshot_level_track_matches(u32 bank, u32 track) {
    return !snapshot_level_bank_ok(bank) || snapshot_level_bank(track) == bank;
}
bool snapshot_stored(u32 bank, u32 track, u32 slot) {
    if (bank >= kSnapshotBanks || slot >= kSnapshotSlots ||
        track >= snapshot_tracks(bank) || !snapshot_level_track_matches(bank, track))
        return false;
    u32 project;
    if (!snapshot_project_current(project)) return false;
    if (snapshot_level_bank_ok(bank))
        return (level_snapshot_valid[bank - kSnapshotTapeBank] & (1u << slot)) != 0;
    const u16 mask = bank == kSnapshotFilterBank ? filter_snapshot_valid[track]
                                                 : synth_snapshot_valid[track];
    return (mask & (1u << slot)) != 0;
}
void clear_pattern_modifiers() {
    clear_bar_hold();
    clear_double_state();
    clear_snapshot_holds();
    clear_custom_slot_hold();
    shift_pad_held = 0;
    clear_delete_hold();
    clear_scene_delete();
    clear_scene_edit();
    cancel_scene_label();
    scene_mod_held = 0;
    clear_clear_hold();
    clear_undo_hold();
    pattern_copy_active = 0;
    pattern_copy_track = 0;
    pattern_copy_source = 0;
    pattern_copy_pad = kNoPad;
    custom_edit_held = 0;
}
void clear_pattern_controls() {
    clear_pattern_modifiers();
    clear_morph_state();
    clear_snapshot_transition();
    clear_right_views();
    clear_seq_page();
    clear_right_mode();
    clear_seq_stock_bridge();
    keys_track_manual = 0;
    keys_track_manual_stock = 0;
    keys_corner_popup_pending = 0;
    keys_corner_popup_page = 0;
    clear_performance_pad();
    clear_arp_latches(true);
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
void clear_pad_holds() {
    for (u32 i = 0; i < kPads; ++i) {
        suppress_pending[i] = 0;
        held_track[i] = kCurrentTrackPad;
        held_owner[i] = 0;
    }
    keys_bend_up = 0;
    keys_bend_down = 0;
    drum_velocity_option = kDrumVelocityDefaultLevel;
    clear_snapshot_holds();
    clear_snapshot_transition();
    clear_right_views();
    clear_performance_pad();
    clear_bar_hold();
    clear_double_state();
    clear_delete_hold();
    clear_scene_delete();
    clear_scene_edit();
    cancel_scene_label();
    scene_mod_held = 0;
    clear_clear_hold();
    clear_undo_hold();
    clear_seq_step_hold();
}
void clear_drum_mute_saved() {
    for (u32 track = 0; track < kKeysTracks; ++track) {
        drum_mute_saved_mask[track] = 0;
        for (u32 i = 0; i < kDrumNotes; ++i) drum_mute_saved[track][i] = 0;
    }
}

void keys_bend_ramp(u32 now) {
    if (!keys_bend_ticked) {
        keys_bend_ticked = true;
        keys_bend_last_tick = now;
        return;
    }
    u32 elapsed = now - keys_bend_last_tick;
    if (elapsed > 1000000u) elapsed = 1000000u;  // a long gap moves one second at most
    keys_bend_last_tick = now;
    const u32 cent_us = 1000000u / kPitchBendCentsPerSecond;
    keys_bend_carry += elapsed;
    const i32 step = static_cast<i32>(keys_bend_carry / cent_us);
    keys_bend_carry %= cent_us;
    if (!step) return;
    const i32 direction = (keys_bend_up ? 1 : 0) - (keys_bend_down ? 1 : 0);
    if (direction) {
        keys_bend_cents += direction * step;
        if (keys_bend_cents > kPitchBendRangeCents) keys_bend_cents = kPitchBendRangeCents;
        if (keys_bend_cents < -kPitchBendRangeCents) keys_bend_cents = -kPitchBendRangeCents;
    } else if (keys_bend_cents > step) {
        keys_bend_cents -= step;
    } else if (keys_bend_cents < -step) {
        keys_bend_cents += step;
    } else {
        keys_bend_cents = 0;
    }
}

void apply_keys_bend(u32 now_us) {
    keys_bend_ramp(now_us);
    const u32 track = current_track;
    if (keys_bend_track != kNoPad && keys_bend_track != track) {
        if (keys_bend_sent)
            stock<void(u32, u32, i32, u32)>(kPitchBendContact)(
                kController, keys_bend_track, 0, 0);
        keys_bend_sent = 0;
        keys_bend_track = kNoPad;
    }
    if (keys_bend_track == kNoPad) keys_bend_track = static_cast<u8>(track);
    const i32 pressure = keys_bend_cents * kPitchBendFullPressure / kPitchBendRangeCents;
    if (pressure == keys_bend_sent) {
        if (!pressure || now_us - keys_bend_last_send < kPitchBendHoldEveryUs) return;
    } else if (now_us - keys_bend_last_send < kPitchBendSendEveryUs) {
        return;
    }
    keys_bend_sent = pressure;
    keys_bend_last_send = now_us;
    stock<void(u32, u32, i32, u32)>(kPitchBendContact)(
        kController, track, pressure, 0);
}

void release_keys_bend_now() {
    keys_bend_up = 0;
    keys_bend_down = 0;
    if (keys_bend_track != kNoPad && keys_bend_sent)
        stock<void(u32, u32, i32, u32)>(kPitchBendContact)(
            kController, keys_bend_track, 0, 0);
    keys_bend_track = kNoPad;
    keys_bend_sent = 0;
    keys_bend_cents = 0;
    keys_bend_carry = 0;
    keys_bend_ticked = false;
    keys_bend_last_tick = 0;
    keys_bend_last_send = 0;
}

void clear_pro_key_queue();
void reset_launchpad_state() {
    release_keys_bend_now();
    end_fader_modes();
    release_held_notes();
    clear_arp_latches(true);
    clear_pad_holds();
    clear_pattern_controls();
    clear_snapshot_memory();
    clear_scene_colours();
    scene_colour_project = 0;
    scene_colour_generation = 0;
    clear_drum_mute_saved();
    drum_mute_project = 0;
    drum_mute_generation = 0;
    for (u32 i = 0; i < kKeysTracks; ++i) seq_last_note[i] = 0;
    for (u32 i = 0; i < kSeqOffEntries; ++i) seq_off_cache[i].valid = 0;
    seq_off_next = 0;
    clear_pro_key_queue();
    clear_seq_page();
    clear_right_mode();
    clear_seq_stock_bridge();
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
    clear_pro_key_queue();
    for (u32 i = 0; i < kKeysTracks; ++i)
        key_octaves[i] = static_cast<i8>(default_key_octave(i));
    fx_fader_bank = 0;
    const u32 track = byte(0x840a0534);
    stock_track_seen = static_cast<u8>(track < pattern_cc::kTracks ? track : 0xff);
    if (track < kKeysTracks) current_track = static_cast<u8>(track);
    apply_default_keys_layout();
}

// Custom scale slot release: a release before the long press recalls the saved
// scale (if the slot is filled); an armed save or delete slot keeps flashing
// after release. Shift + tap still recalls.
void release_custom_slot_press(u32 pad) {
    if (custom_delete_press_pad == pad) {
        const u32 slot = custom_delete_press_slot;
        custom_delete_press_pad = 0xff;
        custom_delete_press_slot = 0;
        custom_delete_press_us = 0;
        if (pattern_cc::custom_scale_slot(slot))
            queue_action(kActionRecallCustomSlot, static_cast<u8>(slot));
        return;
    }
    if (custom_slot_press_pad != pad) return;
    const u32 slot = custom_slot_press_slot;
    custom_slot_press_pad = 0xff;
    custom_slot_press_slot = 0;
    custom_slot_press_us = 0;
    if (pattern_cc::custom_scale_slot(slot))
        queue_action(kActionRecallCustomSlot, static_cast<u8>(slot));
}
void refresh_custom_slot(u32 now_us) {
    if (custom_slot_press_pad != 0xff &&
        hold_time_passed(now_us, custom_slot_press_us)) {
        custom_slot_armed_pad = custom_slot_press_pad;
        custom_slot_armed_slot = custom_slot_press_slot;
        custom_slot_press_pad = 0xff;
        custom_slot_press_slot = 0;
        custom_slot_press_us = 0;
    }
    if (custom_delete_press_pad != 0xff &&
        hold_time_passed(now_us, custom_delete_press_us)) {
        custom_delete_armed_pad = custom_delete_press_pad;
        custom_delete_armed_slot = custom_delete_press_slot;
        custom_delete_press_pad = 0xff;
        custom_delete_press_slot = 0;
        custom_delete_press_us = 0;
    }
}

// A User settings pad press (MIDI task): queue the change for settings_poll().
void settings_pad(u32 column, u32 row_up) {
    const u32 pad = row_up * 8u + column;
    u32 value = 0, slot = 0;
    // A flashing slot saves the current custom scale on its second press;
    // any other pad cancels the save and does nothing else.
    if (custom_slot_armed_pad != 0xff) {
        const bool same = custom_slot_armed_pad == pad &&
            settings_custom_slot_cell(column, row_up, slot) &&
            slot == custom_slot_armed_slot;
        clear_custom_slot_hold();
        if (same) queue_action(kActionSaveCustomSlot, static_cast<u8>(slot));
        return;
    }
    // A red flashing slot deletes its custom scale on its second press;
    // any other pad cancels the delete and does nothing else.
    if (custom_delete_armed_pad != 0xff) {
        const bool same = custom_delete_armed_pad == pad &&
            settings_custom_slot_cell(column, row_up, slot) &&
            slot == custom_delete_armed_slot;
        clear_custom_slot_hold();
        if (same) queue_action(kActionDeleteCustomSlot, static_cast<u8>(slot));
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
    if (settings_custom_cell(column, row_up)) {
        custom_edit_held = 1;
        queue_action(kActionScale, static_cast<u8>(pattern_cc::kScaleCustom));
        return;
    }
    if (custom_edit_held) {
        u32 pitch = 0;
        if (settings_root_cell(column, row_up, pitch)) {
            const u32 root = pattern_cc::root_note();
            const u32 offset = (pitch + 12u - root) % 12u;
            if (offset != 0) queue_action(kActionToggleNote, static_cast<u8>(offset));
        }
        return;
    }
    if (settings_custom_slot_cell(column, row_up, slot)) {
        if (shift_pad_held && pattern_cc::custom_scale_slot(slot)) {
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
    if (settings_root_cell(column, row_up, value)) {
        queue_action(kActionRoot, static_cast<u8>(value));
    } else if (settings_brain_cell(column, row_up)) {
        queue_action(kActionBrain, 0);
    } else if (settings_scale_cell(column, row_up, value)) {
        queue_action(kActionScale, static_cast<u8>(value));
    } else if (settings_quant_cell(column, row_up)) {
        queue_action(kActionQuant, 0);
    } else if (settings_new_pattern_length_cell(column, row_up)) {
        queue_action(kActionNewPatternLength, 0);
    } else if (settings_scene_quant_cell(column, row_up)) {
        queue_action(kActionSceneQuant, 0);
    } else if (settings_scene_order_cell(column, row_up)) {
        queue_action(kActionSceneOrder, 0);
    } else if (settings_long_press_cell(column, row_up)) {
        queue_action(kActionLongPress, 0);
    } else if (settings_auto_capture_cell(column, row_up)) {
        queue_action(kActionAutoCapture, 0);
    } else if (settings_track11_cell(column, row_up)) {
        queue_action(kActionTrack11Mode, 0);
    }
}

// User settings pad LEDs: bit 1 marks the selected pad, role bits tell the
// extension how to colour the other pads.
u32 settings_state(u32 role, bool selected) {
    return 1u | role | (selected ? 2u : 0u);
}

u32 settings_key_state(u32 column, u32 row_up) {
    const bool brain = pattern_cc::brain();
    u32 value = 0;
    const u32 root = pattern_cc::root_note();
    if (custom_edit_held && settings_root_cell(column, row_up, value)) {
        const u32 offset = (value + 12u - root) % 12u;
        const bool on = offset == 0 || (pattern_cc::custom_mask() & (1u << offset)) != 0;
        u32 state = 1u | (row_up == 6 ? kLedWhiteKey : kLedBlackKey) | kLedCustomEdit;
        if (value == root) state |= 2u;
        if (!on) state |= kLedCustomOff;
        return state;
    }
    if (settings_root_cell(column, row_up, value)) {
        u32 state = settings_state(row_up == 6 ? kLedWhiteKey : kLedBlackKey,
                                   !brain && root == value);
        const SettingsScale selected_scale = settings_scale();
        if (selected_scale.limited &&
            !pitch_in_mask(value, selected_scale.root, selected_scale.mask))
            state |= kLedOutOfScale;
        return state;
    }
    if (settings_brain_cell(column, row_up))
        return settings_state(kLedBrain, brain);
    if (settings_custom_cell(column, row_up))
        return settings_state(kLedScale,
                              !brain && pattern_cc::scale() == pattern_cc::kScaleCustom);
    if (settings_custom_slot_cell(column, row_up, value)) {
        const u32 slot_mask = pattern_cc::custom_scale_slot(value);
        const u32 pad = row_up * 8u + column;
        u32 state = 1u | kLedCustomSlot;
        if (custom_slot_armed_pad == static_cast<u8>(pad))
            state |= 4u;
        else if (custom_delete_armed_pad == static_cast<u8>(pad))
            state |= 16u;
        else if (!slot_mask)
            state |= kLedCustomOff;
        else if (!brain && pattern_cc::scale() == pattern_cc::kScaleCustom &&
                 pattern_cc::custom_mask() == slot_mask)
            state |= 2u;
        return state;
    }
    if (settings_scale_cell(column, row_up, value))
        return settings_state(kLedScale, !brain && pattern_cc::scale() == value);
    if (settings_quant_cell(column, row_up))
        return settings_state(kLedQuant, pattern_cc::quantization() != pattern_cc::kQuantOff);
    if (settings_new_pattern_length_cell(column, row_up)) {
        const u32 bars = pattern_cc::new_pattern_length();
        return 1u | kLedNewPatternLength | ((bars - 1u) << 1);
    }
    if (settings_scene_quant_cell(column, row_up))
        return settings_state(kLedSceneQuant, pattern_cc::scene_quantization() != pattern_cc::kQuantOff);
    if (settings_scene_order_cell(column, row_up))
        return settings_state(kLedSceneOrder, pattern_cc::scene_order() != 0);
    if (settings_long_press_cell(column, row_up)) {
        const u32 choice = pattern_cc::long_press();
        return 1u | kLedLongPress | ((choice & 3u) << 1);
    }
    if (settings_auto_capture_cell(column, row_up))
        return settings_state(kLedQuant, pattern_cc::auto_capture());
    if (settings_track11_cell(column, row_up))
        return 1u | kLedKeyMode | 16u |
               (pattern_cc::track11_mode() == pattern_cc::kTrack11ModeDrums ? 2u : 0u);
    return 0;
}

// Slot a four-byte record's stock channel: flag bit 0 selects the selected
// track, otherwise the status low nibble.
u32 stock_channel(const u8* record) {
    if (!record) return 0;
    if (record[0x11] & 1) return byte(0x840a0534);
    return record[0] & 0x0fu;
}

u32 pad_index(u32 column, u32 row_up) { return row_up * 8u + column; }
}

namespace {
bool drum_engine(u32 engine) {
    // Stock's drum predicate (8d5b79f0) is true for its drum sampler (3) and
    // Drumline/drum synth (4) engine IDs. Check the two stock drum engines
    // directly too, so Drumline always counts even if the drums hook is absent.
    return engine == 3u || engine == 4u ||
           stock<u32(u32)>(0x8d5b79f0)(engine) != 0;
}
}

bool drum_track() {
    if (current_track == kRegularKeysTrack11)
        return pattern_cc::track11_mode() == pattern_cc::kTrack11ModeDrums;
    return drum_engine(track_engine(current_track));
}

namespace {
// Instrument Keys tracks start on the hybrid keys page. A track whose machine
// is named loopview uses this normal Keys view too; a dedicated loopview layout
// is not implemented.
bool hybrid_keys_layout() {
    return current_mode == kModeKeys && !drum_track() &&
           !custom_keys_track(current_track);
}
void apply_default_keys_layout() {
    keys_page_layout = hybrid_keys_layout() ? 1 : 0;
}
}

namespace {
// A sample drum key has a sample when stock's pad record exists and either
// its frame count word (+0) is positive or its sample path (+0x20, 96 bytes)
// is non-empty. A fresh project can hold the path before stock fills in the
// frame count, so the path is the more reliable test. Drumline (4) and owned
// synthesis drum kits have no per-key sample: all 24 pads stay available.
bool drum_note_has_sample(u32 track, u32 note) {
    const u32 engine = track_engine(track);
    if (engine != 3u && drum_engine(engine)) return true;
    const unsigned char* record = static_cast<const unsigned char*>(pad_region(track, note));
    if (!record) return false;
    if (static_cast<i32>(pad_word(record, pad_record::kFrames)) > 0) return true;
    const char* path = reinterpret_cast<const char*>(record + 0x20);
    for (u32 i = 0; i < 96u; ++i) {
        if (path[i] != '\0') return true;
    }
    return false;
}
// Pattern record layout (docs/abi-1.2.1.md): track blocks hold 16 records of
// 0x53f4 bytes; each record's note list starts at +0x457c, its step locks at
// +0x258 (42 halfwords a step, 0x54 bytes, 128 steps), its 64-bit step masks at
// +0x2c58, the mask union at +0x3058 and the slide byte at +0x3060.
const u32 kMutePatternsOffset = 0xd7c, kMuteTrackBytes = 0x53f44;
const u32 kMutePatternBytes = 0x53f4, kMuteNotesOffset = 0x457c;
const u32 kRecordEditedFlag = 0x14, kRecordEditedBit = 8,
          kRecordEditPageMask = 7;
const u32 kRecordLocks = 0x258, kRecordLockStepBytes = 0x54, kRecordLockSteps = 128;
const u32 kRecordMasks = 0x2c58, kRecordMaskBytes = 8;
const u32 kRecordMaskUnion = 0x3058, kRecordSlide = 0x3060;

// Stock's signed per-key level byte for one drum note, or 0 dB when the key
// has no pad record.
i32 drum_note_level(u32 track, u32 note) {
    const unsigned char* record = static_cast<const unsigned char*>(pad_region(track, note));
    return record ? static_cast<signed char>(record[kPadLevel]) : 0;
}
// Write one drum pad's saved level byte and publish it, mirroring stock's own
// per-key editor (8d4d5f18) and dirty marker (8d585ee8).
void write_drum_level(u32 track, u32 note, i32 db) {
    unsigned char* record = static_cast<unsigned char*>(pad_region(track, note));
    if (!record) return;
    const i32 current = static_cast<signed char>(record[kPadLevel]);
    if (current == db) return;
    record[kPadLevel] = static_cast<unsigned char>(static_cast<signed char>(db));
    stock<void()>(kProjectDirty)();
    stock<void(u32)>(kPublishPad)(note);
}
// Hold the red mute pad and tap a drum pad: an unmuted pad saves its level and
// goes to off/muted; a muted pad returns to the saved level (0 dB if none).
void toggle_drum_mute(u32 track, u32 note) {
    if (track >= kKeysTracks || note < kDrumFirstNote ||
        note >= kDrumFirstNote + kDrumNotes) return;
    const u32 project = word(kProject);
    const u32 generation = word(kProjectGeneration);
    if (project != drum_mute_project || generation != drum_mute_generation) {
        clear_drum_mute_saved();
        drum_mute_project = project;
        drum_mute_generation = generation;
    }
    const unsigned char* record = static_cast<const unsigned char*>(pad_region(track, note));
    if (!record) return;
    const u32 index = note - kDrumFirstNote;
    const u32 bit = 1u << index;
    const i32 current = static_cast<signed char>(record[kPadLevel]);
    if (volume_muted(current)) {
        i32 restore = 0;
        if (drum_mute_saved_mask[track] & bit)
            restore = static_cast<signed char>(drum_mute_saved[track][index]);
        write_drum_level(track, note, restore);
        drum_mute_saved_mask[track] &= ~bit;
    } else {
        drum_mute_saved[track][index] = static_cast<i8>(static_cast<signed char>(current));
        drum_mute_saved_mask[track] |= bit;
        write_drum_level(track, note, kVolumeMutedDb);
    }
}
}


bool enabled() { return pattern_cc::enabled(); }

namespace {
bool loaded_project(u32& project) {
    project = word(kProject);
    return project && !word(kProject + 4);
}
bool scene_live(u32 project, u32& live) {
    const u32 scene = byte(project + kSceneByte);
    if (scene >= kScenes) return false;
    live = project + kSceneOffset + scene * kSceneBytes;
    return true;
}
void set_active_pattern(u32 track, u32 pattern) {
    if (track >= pattern_cc::kTracks || pattern >= pattern_cc::kPatterns) return;
    const u32 active = track * 16u + pattern + 1u;
    if (bar_hold_pad != kNoPad && bar_hold_active != active) clear_bar_hold();
    if ((double_press_pad != kNoPad || double_armed_pad != kNoPad) &&
        double_press_active != active && double_armed_active != active)
        clear_double_state();
    active_pattern_track = static_cast<u8>(track);
    active_pattern_index = static_cast<u8>(pattern);
    active_pattern_project = word(kProject);
    active_pattern_valid = 1;
}
// Stock's player object table: each track's player object pointer, or null;
// the object's method table has all-notes-off at entry 10 (+0x28).
const u32 kPlayerObjects = 0x84efc768;
bool arp_on(u32 track) {
    return track < kKeysTracks && stock<u32(u32)>(kPlayerOn)(track) != 0;
}
bool arp_hold_on(u32 track) {
    if (track >= kKeysTracks) return false;
    const i32* params = stock<const i32*(u32)>(kPlayerParams)(track);
    return params && params[3] != 0;
}
// Stop the track player's sounding notes through its method table's
// all-notes-off. Turning the arpeggiator off while a held note still triggers
// it otherwise leaves that note sounding until the arpeggiator is turned back
// on and another note is pressed and released.
void stop_arp_player(u32 track) {
    if (track >= kKeysTracks) return;
    void* object = *at<void*>(kPlayerObjects + track * 4u);
    if (!object) return;
    const void* const* vtable = *reinterpret_cast<const void* const* const*>(object);
    if (!vtable || !vtable[10]) return;
    union { const void* raw; void (*call)(void*); } entry;
    entry.raw = vtable[10];
    entry.call(object);
}
// Hybrid Keys arpeggiator button: turn the track's player on or off. Turning
// it off stops the player's sounding notes first. Turning it on when the track
// player is not already an arpeggiator selects type 2, rebuilds the player
// object and writes stock's default arpeggio parameters. The arpeggiator
// controls always follow the Launchpad Keys track, never stock's selected
// (XY active) track.
void toggle_hybrid_arp() {
    const u32 track = keys_track();
    if (track >= kKeysTracks) return;
    if (arp_on(track)) {
        arp_latch_clear_track(track, false);
        stop_arp_player(track);
        stock<void(u32, u32)>(kSetPlayerOn)(track, 0);
        return;
    }
    arp_latch_clear_track(track, false);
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
// Arpeggiator hold latch. A Launchpad key released while hold is on stays in
// the stock arpeggiator key list: suppress its stock release and remember the
// note. This also latches notes that were already playing when hold was
// turned on. Turning hold off sends stock's player note-off for latched notes
// that are not physically held, so they stop without pressing them again.
void arp_latch_clear(u32 track, bool send_offs, bool unheld_only) {
    if (track >= kKeysTracks) return;
    const bool on = arp_on(track);
    for (u32 word_index = 0; word_index < 4; ++word_index) {
        const u32 bits = arp_latch[track][word_index];
        if (bits && send_offs && on) {
            for (u32 bit = 0; bit < 32; ++bit) {
                if (!(bits & (1u << bit))) continue;
                const u32 note = word_index * 32u + bit;
                if (!unheld_only || !held_on_track(track, note))
                    stock<void(u32, u32)>(kPlayerNoteOff)(track, note);
            }
        }
        arp_latch[track][word_index] = 0;
    }
}
void arp_latch_clear_track(u32 track, bool send_offs) {
    arp_latch_clear(track, send_offs, false);
}
void arp_latch_release_unheld(u32 track) {
    arp_latch_clear(track, true, true);
}
bool arp_hold_active(u32 track) {
    return track < kKeysTracks && arp_on(track) &&
           stock<u32(u32)>(kPlayerType)(track) == kArpPlayerType &&
           arp_hold_on(track);
}
bool arp_capture_release(u32 track, u32 note) {
    if (note >= 128u || !arp_hold_active(track)) return false;
    arp_latch[track][note >> 5] |= 1u << (note & 31u);
    return true;
}
// Hold pad: toggle arpeggiator parameter word 3 between off (0) and on
// (0x7fffffff), stock's hold toggle values, while the arpeggiator is on.
void toggle_hybrid_arp_hold() {
    const u32 track = keys_track();
    if (track >= kKeysTracks || !arp_on(track)) return;
    const i32* params = stock<const i32*(u32)>(kPlayerParams)(track);
    if (!params) return;
    const bool on = params[3] != 0;
    stock<void(u32, u32, i32)>(kSetPlayerParam)(track, 3, on ? 0 : kArpHoldOn);
    if (on) arp_latch_release_unheld(track);
}
// Step controls: slot 0 rate (9 choices), slot 1 type (6 choices), slot 2
// octaves (4 choices), up or down one choice with wrap, while the arpeggiator
// is on.
void step_hybrid_arp_option(u32 slot, bool up) {
    const u32 track = keys_track();
    if (track >= kKeysTracks || slot > 2 || !arp_on(track)) return;
    const i32* params = stock<const i32*(u32)>(kPlayerParams)(track);
    if (!params) return;
    const u32 choices = slot == 0 ? kArpSpeedChoices
                      : slot == 1 ? kArpPatternChoices : kArpRangeChoices;
    const u32 current = arp_option_index(params[slot], choices);
    const u32 next = arp_step_index(current, choices, up);
    stock<void(u32, u32, i32)>(kSetPlayerParam)(track, slot, arp_option_word(next, choices));
}
u32 track_pattern_value(u32 track) {
    u32 project, live;
    if (track >= pattern_cc::kTracks || !loaded_project(project) || !scene_live(project, live))
        return 0;
    const u32 pattern = byte(live + track);
    if (pattern >= pattern_cc::kPatterns || pattern >= pattern_cc::pattern_count(track))
        return 0;
    return track * 16u + pattern + 1u;
}
u32 active_pattern_value() {
    u32 project;
    if (!loaded_project(project)) return 0;
    if (active_pattern_valid && active_pattern_project == project &&
        active_pattern_track < pattern_cc::kTracks) {
        const u32 track = active_pattern_track;
        if (active_pattern_index < pattern_cc::pattern_count(track))
            return track * 16u + active_pattern_index + 1u;
    }
    return track_pattern_value(byte(0x840a0534));
}
// Stock's single-track undo is available when the active track's current
// pattern matches the snapshot identity and the undo is not spent (redo state).
bool undo_available(u32 track) {
    if (track >= kKeysTracks) return false;
    const u32 active = track_pattern_value(track);
    if (!active) return false;
    const u32 index = active - 1u;
    if (index / 16u != track) return false;
    if (word(kUndoIdentityTrack) != track) return false;
    if (word(kUndoIdentityPattern) != index % 16u) return false;
    return byte(kUndoSpent) == 0;
}
void apply_pattern_undo(u32 track) {
    if (!undo_available(track)) return;
    if (stock<u32(u32)>(kPatternUndo)(kController) != 1u) return;
    stock<void()>(kProjectDirty)();
    stock<void(u32)>(kRefreshTrack)(track);
    stock<void(u32, u32)>(kPublishTrack)(kController, track);
}
// Clear notes deletes the active Keys-track pattern's notes and keeps its
// parameter locks; Clear parameters zeroes its step locks, masks, union, slide
// and the lock-derived automation lists, and keeps its notes.
bool clear_active_pattern_notes() {
    const u32 active = track_pattern_value(current_track);
    u32 project;
    if (!active || !loaded_project(project)) return false;
    const u32 index = active - 1u, track = index / 16u, pattern = index % 16u;
    const u32 record = project + kMutePatternsOffset + track * kMuteTrackBytes +
                       pattern * kMutePatternBytes;
    notes::Container& list = *at<notes::Container>(record + kMuteNotesOffset);
    if (!notes::clear(list)) return false;
    *at<u8>(record + kRecordEditedFlag) &= static_cast<u8>(~kRecordEditedBit);
    stock<void(u32)>(kClearUndo)(kController);
    stock<void()>(kProjectDirty)();
    stock<void(u32)>(kRefreshTrack)(track);
    stock<void(u32, u32)>(kPublishTrack)(kController, track);
    return true;
}
bool clear_active_pattern_params() {
    const u32 active = track_pattern_value(current_track);
    u32 project;
    if (!active || !loaded_project(project)) return false;
    const u32 index = active - 1u, track = index / 16u, pattern = index % 16u;
    const u32 record = project + kMutePatternsOffset + track * kMuteTrackBytes +
                       pattern * kMutePatternBytes;
    u8* values = at<u8>(record + kRecordLocks);
    for (u32 i = 0; i < kRecordLockSteps * kRecordLockStepBytes; ++i)
        values[i] = 0;
    u8* masks = at<u8>(record + kRecordMasks);
    for (u32 i = 0; i < kRecordLockSteps * kRecordMaskBytes; ++i)
        masks[i] = 0;
    u8* union_mask = at<u8>(record + kRecordMaskUnion);
    for (u32 i = 0; i < kRecordMaskBytes; ++i)
        union_mask[i] = 0;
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
void apply_clear_hold(u8 which, u32 project, u32 generation) {
    if (!project_generation_matches(project, generation)) return;
    if (which == 1) clear_active_pattern_notes();
    else if (which == 2) clear_active_pattern_params();
}
// First press starts tracking the long press hold; when the hold arms, the pad
// pulses and stays armed after release. Pressing the same Clear pad again
// applies the clear; pressing the other Clear pad cancels it (and starts a new
// hold for the pressed pad).
void start_clear_hold(u32 pad, u32 which) {
    u32 project;
    if (!loaded_project(project)) return;
    if (clear_hold_armed) {
        const u8 armed_which = clear_hold_which;
        const u32 armed_project = clear_hold_project;
        const u32 armed_generation = clear_hold_generation;
        const bool same = armed_which == which;
        clear_clear_hold();
        if (same) {
            apply_clear_hold(armed_which, armed_project, armed_generation);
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
void release_clear_hold(u8 pad) {
    if (clear_hold_pad != pad || clear_hold_armed) return;
    clear_clear_hold();
}
// Double: a repeated press while armed confirms; pressing any other pad or
// button cancels. The armed action doubles the active pattern when its loop
// is 4 bars or less.
void apply_double(u32 active, u32 project, u32 generation) {
    if (!project_generation_matches(project, generation)) return;
    const u32 current = track_pattern_value(current_track);
    if (!active || active != current) return;
    const u32 index = active - 1u, track = index / 16u, pattern = index % 16u;
    pattern_cc::queue_double(track, pattern);
}
void start_double_press(u32 pad) {
    if (double_armed_pad != 0xff) {
        const u8 armed = double_armed_pad;
        const u32 active = double_armed_active, project = double_armed_project;
        const u32 generation = double_armed_generation;
        clear_double_state();
        if (armed == pad) apply_double(active, project, generation);
        return;
    }
    if (double_press_pad == pad) return;
    u32 project;
    const u32 active = track_pattern_value(current_track);
    if (!loaded_project(project) || !active) return;
    const u32 index = active - 1u;
    const u32 bars = pattern_cc::pattern_bars(index / 16u, index % 16u);
    if (!bars || bars > 4u) return;
    clear_double_state();
    double_press_pad = static_cast<u8>(pad);
    double_press_active = active;
    double_press_us = clock_us;
    double_press_project = project;
    double_press_generation = word(kProjectGeneration);
}
void release_double_press(u8 pad) {
    if (double_press_pad == pad) clear_double_press();
}
void start_bar_hold(u32 pad, u32 bar) {
    const u32 active = track_pattern_value(current_track);
    if (!active) return;
    if (bar_hold_pad == pad && bar_hold_active == active) return;
    clear_bar_hold();
    u32 project;
    if (!loaded_project(project)) return;
    bar_hold_pad = static_cast<u8>(pad);
    bar_hold_bar = static_cast<u8>(bar);
    bar_hold_active = active;
    bar_hold_us = clock_us;
    bar_hold_project = project;
    bar_hold_generation = word(kProjectGeneration);
}
void release_bar_hold(u8 pad) {
    if (bar_hold_pad == pad) clear_bar_hold();
}
void start_undo_hold(u32 pad) {
    u32 project;
    if (!loaded_project(project) || !undo_available(current_track)) return;
    clear_undo_hold();
    undo_hold_pad = static_cast<u8>(pad);
    undo_hold_armed = 0;
    undo_hold_press_us = clock_us;
    undo_hold_project = project;
    undo_hold_generation = word(kProjectGeneration);
    undo_hold_track = current_track;
}
void release_undo_hold(u8 pad) {
    if (undo_hold_pad != pad) return;
    const bool armed = undo_hold_armed != 0;
    const u32 project = undo_hold_project, generation = undo_hold_generation;
    const u32 track = undo_hold_track;
    clear_undo_hold();
    if (!armed || track != current_track) return;
    if (!project_generation_matches(project, generation)) return;
    apply_pattern_undo(track);
}
u32 snapshot_level_param(u32 bank) {
    if (bank == kSnapshotTapeBank) return kTapeMixParam;
    return fx_send_param(bank == kSnapshotSend1Bank ? 14u : 15u);
}
i32 snapshot_live_value(u32 bank, u32 track, u32 index) {
    if (bank == kSnapshotFilterBank)
        return track_parameter(track, kFilterFirstParam + index);
    if (bank == kSnapshotParameterBank)
        return track_parameter(track, index);
    return track_parameter(index, snapshot_level_param(bank));
}
void snapshot_apply_value(u32 bank, u32 track, u32 index, i32 value) {
    if (bank == kSnapshotFilterBank)
        set_stored_parameter(track, kFilterFirstParam + index, value);
    else if (bank == kSnapshotParameterBank)
        set_stored_parameter(track, index, value);
    else
        set_stored_parameter(index, snapshot_level_param(bank), value);
}
u32 snapshot_value_count(u32 bank) {
    if (bank == kSnapshotFilterBank) return kFilterParamCount;
    if (bank == kSnapshotParameterBank) return kSnapshotSynthParams;
    return snapshot_level_count(bank);
}
i32 snapshot_param_value(u32 bank, u32 track, u32 slot, u32 index) {
    if (bank == kSnapshotFilterBank) return filter_snapshot_value[track][slot][index];
    if (bank == kSnapshotParameterBank) return synth_snapshot_value[track][slot][index];
    return level_snapshot_value[bank - kSnapshotTapeBank][slot][index];
}
bool snapshot_index_valid(u32 bank, u32 track, u32 slot) {
    return bank < kSnapshotBanks && slot < kSnapshotSlots &&
           track < snapshot_tracks(bank) && snapshot_level_track_matches(bank, track);
}
void snapshot_store_slot(u32 bank, u32 track, u32 slot) {
    if (!snapshot_index_valid(bank, track, slot)) return;
    u32 project;
    if (!snapshot_ensure_project(project)) return;
    if (bank == kSnapshotFilterBank) {
        for (u32 i = 0; i < kFilterParamCount; ++i) {
            i32 value = track_parameter(track, kFilterFirstParam + i);
            if (value < 0) value = 0;
            filter_snapshot_value[track][slot][i] = value;
        }
        filter_snapshot_on[track][slot] =
            stock<u32(u32)>(kFilterOnGet)(track) ? 1u : 0u;
        filter_snapshot_type[track][slot] =
            stock<u32(u32)>(kFilterTypeGet)(track);
        filter_snapshot_valid[track] |= static_cast<u16>(1u << slot);
    } else if (bank == kSnapshotParameterBank) {
        for (u32 i = 0; i < kSnapshotSynthParams; ++i) {
            i32 value = track_parameter(track, i);
            if (value < 0) value = 0;
            synth_snapshot_value[track][slot][i] = value;
        }
        synth_snapshot_valid[track] |= static_cast<u16>(1u << slot);
    } else {
        const u32 local = bank - kSnapshotTapeBank;
        const u32 count = snapshot_level_count(bank);
        for (u32 i = 0; i < count; ++i) {
            i32 value = snapshot_live_value(bank, track, i);
            if (value < 0) value = 0;
            level_snapshot_value[local][slot][i] = value;
        }
        for (u32 i = count; i < kSnapshotLevels; ++i)
            level_snapshot_value[local][slot][i] = 0;
        level_snapshot_valid[local] |= static_cast<u8>(1u << slot);
    }
    stock<void()>(kProjectDirty)();
    if (snapshot_transition_active[bank] && snapshot_transition_track[bank] == track &&
        snapshot_transition_to[bank] == slot)
        clear_snapshot_transition_bank(bank);
}
// Compare the live settings of a track against one stored snapshot in a bank.
bool snapshot_slot_matches_live(u32 bank, u32 track, u32 slot) {
    if (!snapshot_stored(bank, track, slot)) return false;
    if (bank == kSnapshotFilterBank) {
        for (u32 i = 0; i < kFilterParamCount; ++i) {
            i32 live = track_parameter(track, kFilterFirstParam + i);
            if (live < 0) live = 0;
            if (live != snapshot_param_value(bank, track, slot, i)) return false;
        }
        const u32 on = stock<u32(u32)>(kFilterOnGet)(track) ? 1u : 0u;
        const u32 type = stock<u32(u32)>(kFilterTypeGet)(track);
        return on == filter_snapshot_on[track][slot] &&
               type == filter_snapshot_type[track][slot];
    }
    const u32 count = snapshot_value_count(bank);
    for (u32 i = 0; i < count; ++i) {
        i32 live = snapshot_live_value(bank, track, i);
        if (live < 0) live = 0;
        if (live != snapshot_param_value(bank, track, slot, i)) return false;
    }
    return true;
}
// Auto Capture Settings: when modulating from live settings not already saved
// in this bank, save the live starting settings to the next empty slot.
void snapshot_maybe_auto_capture(u32 bank, u32 track) {
    if (bank >= kSnapshotBanks || track >= snapshot_tracks(bank) ||
        !snapshot_level_track_matches(bank, track) || !pattern_cc::auto_capture()) return;
    for (u32 slot = 0; slot < kSnapshotSlots; ++slot)
        if (snapshot_slot_matches_live(bank, track, slot)) return;
    for (u32 slot = 0; slot < kSnapshotSlots; ++slot) {
        if (snapshot_stored(bank, track, slot)) continue;
        snapshot_store_slot(bank, track, slot);
        return;
    }
}
void snapshot_recall_slot(u32 bank, u32 track, u32 slot) {
    if (!snapshot_index_valid(bank, track, slot) ||
        !snapshot_stored(bank, track, slot)) return;
    snapshot_active_slot[bank] = static_cast<u8>(slot);
    if (bank == kSnapshotFilterBank) {
        u32 type = filter_snapshot_type[track][slot];
        if (type > 18u) type = 0;
        const u32 on = filter_snapshot_on[track][slot] ? 1u : 0u;
        stock<void(u32, u32)>(kFilterTypeSet)(track, type);
        stock<void(u32, u32)>(kFilterOnSet)(track, on);
        stock<void(u32, u32, u32)>(kFilterPublish)(track, type, on);
        for (u32 i = 0; i < kFilterParamCount; ++i) {
            i32 value = filter_snapshot_value[track][slot][i];
            if (value < 0) value = 0;
            set_stored_parameter(track, kFilterFirstParam + i, value);
        }
    } else {
        const u32 count = snapshot_value_count(bank);
        for (u32 i = 0; i < count; ++i) {
            i32 value = snapshot_param_value(bank, track, slot, i);
            if (value < 0) value = 0;
            snapshot_apply_value(bank, track, i, value);
        }
    }
}
void snapshot_clear_slot(u32 bank, u32 track, u32 slot) {
    if (bank >= kSnapshotBanks || slot >= kSnapshotSlots || track >= snapshot_tracks(bank)) return;
    if (bank == kSnapshotFilterBank) {
        filter_snapshot_valid[track] &= static_cast<u16>(~(1u << slot));
        filter_snapshot_on[track][slot] = 0;
        filter_snapshot_type[track][slot] = 0;
        for (u32 i = 0; i < kFilterParamCount; ++i)
            filter_snapshot_value[track][slot][i] = 0;
    } else if (bank == kSnapshotParameterBank) {
        synth_snapshot_valid[track] &= static_cast<u16>(~(1u << slot));
        for (u32 i = 0; i < kSnapshotSynthParams; ++i)
            synth_snapshot_value[track][slot][i] = 0;
    } else {
        const u32 local = bank - kSnapshotTapeBank;
        level_snapshot_valid[local] &= static_cast<u8>(~(1u << slot));
        for (u32 i = 0; i < kSnapshotLevels; ++i)
            level_snapshot_value[local][slot][i] = 0;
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
        snapshot_transition_to[bank] == slot)
        clear_snapshot_transition_bank(bank);
    if (snapshot_active_slot[bank] == slot)
        snapshot_active_slot[bank] = 0xff;
}
// Ramp live parameters from their current values to snapshot `to` over the
// time left in the active track's playing pattern. The target snapshot's
// discrete filter type and on/off apply when the transition finishes.
void snapshot_start_transition(u32 bank, u32 track, u32 to) {
    clear_snapshot_transition_bank(bank);
    if (!snapshot_index_valid(bank, track, to)) return;
    u32 project;
    if (!snapshot_ensure_project(project)) return;
    if (!snapshot_stored(bank, track, to)) return;
    snapshot_maybe_auto_capture(bank, track);
    snapshot_active_slot[bank] = 0xff;
    const u32 count = snapshot_value_count(bank);
    for (u32 i = 0; i < count; ++i) {
        i32 value = snapshot_live_value(bank, track, i);
        if (value < 0) value = 0;
        snapshot_transition_start_value[bank][i] = value;
    }
    // Shared timed-automation helper: time left until the playing pattern
    // loops. Other automated transitions can call pattern_remaining_us() too.
    const u32 duration = pattern_remaining_us(track);
    if (!duration || duration < kMorphTickUs) {
        snapshot_recall_slot(bank, track, to);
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
void refresh_snapshot_transition(u32 now_us) {
    for (u32 bank = 0; bank < kSnapshotBanks; ++bank) {
        if (!snapshot_transition_active[bank]) continue;
        const u32 track = snapshot_transition_track[bank];
        u32 project;
        if (track != current_track ||
            keys_corner_page_current() != kKeysCornerSnapshot ||
            !snapshot_project_current(project) ||
            project != snapshot_transition_project[bank] ||
            word(kProjectGeneration) != snapshot_transition_generation[bank] ||
            !snapshot_stored(bank, track, snapshot_transition_to[bank])) {
            clear_snapshot_transition_bank(bank);
            continue;
        }
        if (!now_us) continue;
        const u32 start = snapshot_transition_start_us[bank];
        if (!start) { snapshot_transition_start_us[bank] = now_us; continue; }
        const u32 elapsed = now_us - start;
        if (elapsed >= snapshot_transition_duration_us[bank]) {
            const u32 to = snapshot_transition_to[bank];
            clear_snapshot_transition_bank(bank);
            snapshot_recall_slot(bank, track, to);
            continue;
        }
        u32 steps = snapshot_transition_duration_us[bank] / kMorphTickUs;
        if (!steps) steps = 1;
        u32 step = elapsed / kMorphTickUs;
        if (step > steps) step = steps;
        if (step == snapshot_transition_last_step[bank]) continue;
        snapshot_transition_last_step[bank] = step;
        const u32 to = snapshot_transition_to[bank];
        const u32 count = snapshot_value_count(bank);
        for (u32 i = 0; i < count; ++i) {
            i32 a = snapshot_transition_start_value[bank][i];
            i32 b = snapshot_param_value(bank, track, to, i);
            if (a < 0) a = 0;
            if (b < 0) b = 0;
            i32 value = a;
            if (b != a) {
                const u32 mag = b > a ? static_cast<u32>(b - a) : static_cast<u32>(a - b);
                const u32 base = mag / steps, rem = mag % steps;
                const u32 offset = base * step + (step * rem) / steps;
                value = b > a ? a + static_cast<i32>(offset)
                              : a - static_cast<i32>(offset);
            }
            if (snapshot_live_value(bank, track, i) != value)
                snapshot_apply_value(bank, track, i, value);
        }
    }
}
void snapshot_modulator_press(u32 pad, u32 bank) {
    if (bank >= kSnapshotBanks) return;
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
void snapshot_modulator_release(u8 pad) {
    for (u32 bank = 0; bank < kSnapshotBanks; ++bank)
        if (snapshot_modulator_pad[bank] == pad) snapshot_modulator_pad[bank] = 0xff;
}
// While the bank's modulator pad is held, pressing a stored snapshot starts
// modulating from the current live settings to that snapshot. Returns true
// when the press was consumed (including pressing an empty slot).
bool snapshot_modulator_select(u32 bank, u32 track, u32 slot) {
    if (bank >= kSnapshotBanks || snapshot_modulator_pad[bank] == 0xff) return false;
    if (track < snapshot_tracks(bank) && snapshot_stored(bank, track, slot))
        snapshot_start_transition(bank, track, slot);
    return true;
}
bool snapshot_cell_state(u32 bank, u32 track, u32 slot, u32 pad, u32& state) {
    if (bank >= kSnapshotBanks || slot >= kSnapshotSlots) return false;
    if (track >= snapshot_tracks(bank)) { state = 0; return true; }
    u32 role = kSnapshotRoleEmpty;
    bool special = false;
    if (snapshot_delete_armed_pad == pad && snapshot_delete_armed_bank == bank) {
        role = kSnapshotRoleDelete;
        special = true;
    } else if (snapshot_armed_pad == pad && snapshot_armed_bank == bank) {
        role = kSnapshotRoleArmed;
        special = true;
    } else if (snapshot_stored(bank, track, slot)) {
        role = kSnapshotRoleStored;
    }
    state = 1u | kLedSnapshotPad | (role << kSnapshotRoleShift);
    if (bank == kSnapshotParameterBank) state |= kLedSnapshotParameter;
    if (snapshot_level_bank_ok(bank)) state |= opxy::pattern_notes::kLedSnapshotLevel;
    if (!special && snapshot_stored(bank, track, slot)) {
        if (snapshot_transition_active[bank] &&
            snapshot_transition_track[bank] == track &&
            snapshot_transition_to[bank] == slot)
            state |= kLedSnapshotMorphB;
        else if (snapshot_active_slot[bank] == slot)
            state |= kLedSnapshotMorphA;
    }
    return true;
}
void snapshot_press(u32 pad, u32 bank, u32 slot) {
    if (bank >= kSnapshotBanks || slot >= kSnapshotSlots) return;
    const u32 track = current_track;
    if (!snapshot_index_valid(bank, track, slot)) return;
    u32 project;
    if (!snapshot_ensure_project(project)) return;
    if (snapshot_delete_armed_pad != 0xff) return;
    if (snapshot_modulator_select(bank, track, slot)) return;
    if (snapshot_armed_pad == pad && snapshot_armed_bank == bank) {
        snapshot_store_slot(bank, track, slot);
        clear_snapshot_holds();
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
    if (snapshot_delete_press_pad != 0xff &&
        snapshot_delete_press_pad != static_cast<u8>(pad)) {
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
        if (!snapshot_stored(bank, track, slot)) return;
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
void release_snapshot_press(u8 pad) {
    if (snapshot_delete_press_pad == pad) {
        clear_snapshot_delete();
        return;
    }
    if (snapshot_press_pad != pad) return;
    const u32 bank = snapshot_press_bank, slot = snapshot_press_slot;
    snapshot_press_pad = 0xff;
    snapshot_press_slot = 0;
    snapshot_press_bank = 0;
    snapshot_press_us = 0;
    snapshot_recall_slot(bank, current_track, slot);
}
void refresh_snapshot_hold(u32 now_us) {
    if (snapshot_press_pad != 0xff && hold_time_passed(now_us, snapshot_press_us)) {
        snapshot_armed_pad = snapshot_press_pad;
        snapshot_armed_slot = snapshot_press_slot;
        snapshot_armed_bank = snapshot_press_bank;
        snapshot_press_pad = 0xff;
        snapshot_press_slot = 0;
        snapshot_press_bank = 0;
        snapshot_press_us = 0;
    }
    if (snapshot_delete_press_pad != 0xff &&
        hold_time_passed(now_us, snapshot_delete_press_us)) {
        const u32 pad = snapshot_delete_press_pad;
        const u32 slot = snapshot_delete_press_slot;
        const u32 bank = snapshot_delete_press_bank;
        snapshot_delete_press_pad = 0xff;
        snapshot_delete_press_slot = 0;
        snapshot_delete_press_bank = 0;
        snapshot_delete_press_us = 0;
        if (snapshot_stored(bank, current_track, slot)) {
            snapshot_delete_armed_pad = static_cast<u8>(pad);
            snapshot_delete_armed_slot = static_cast<u8>(slot);
            snapshot_delete_armed_bank = static_cast<u8>(bank);
            snapshot_armed_pad = 0xff;
            snapshot_armed_slot = 0;
            snapshot_armed_bank = 0;
        }
    }
}
u32 keys_corner_page_current() {
    if (custom_keys_track(current_track)) {
        if (current_track == kCustomKeysFirstTrack) return kKeysCornerBars;
        if (custom_menu_track(current_track))
            return keys_corner_page == kKeysCornerSnapshot ? kKeysCornerSnapshot
                                                          : kKeysCornerBars;
        return kKeysCornerNone;
    }
    if (keys_corner_page == kKeysCornerArp) return kKeysCornerArp;
    if (keys_corner_page == kKeysCornerSnapshot) return kKeysCornerSnapshot;
    return kKeysCornerBars;
}
// Any grid pad press resolves an armed snapshot delete: the armed pad deletes
// its snapshot, and any other pad cancels the delete and does nothing else.
bool consume_snapshot_delete(u32 pad, u32 column, u32 row_up) {
    if (snapshot_delete_press_pad != 0xff &&
        snapshot_delete_press_pad != static_cast<u8>(pad)) {
        snapshot_delete_press_pad = 0xff;
        snapshot_delete_press_slot = 0;
        snapshot_delete_press_bank = 0;
        snapshot_delete_press_us = 0;
    }
    if (snapshot_delete_armed_pad == 0xff) return false;
    const u32 armed_bank = snapshot_delete_armed_bank;
    const u32 armed_slot = snapshot_delete_armed_slot;
    u32 cell_bank = 0, slot = 0;
    const bool same = armed_bank < kSnapshotBanks &&
        hybrid_snapshot_cell(column, row_up, cell_bank, slot) &&
        snapshot_cell_bank(cell_bank, current_track) == armed_bank &&
        pad == snapshot_delete_armed_pad &&
        slot == armed_slot &&
        current_track < snapshot_tracks(armed_bank);
    clear_snapshot_delete();
    if (same) snapshot_clear_slot(armed_bank, current_track, armed_slot);
    return true;
}
// 64-step sequencer page (right-column pad CC 69 in Pattern view and Keys
// mode). The grid shows four bars at a time and edits the target track's
// current pattern: the XY selected track in Pattern view and the Keys track in
// Keys mode. A tap toggles the last live note on a step, holding a key on the
// XY and tapping a step adds it, holding a step and pressing XY keys toggles
// those notes on the held step, and holding a step then pressing a later step
// extends the held step's notes until that step.
u32 seq_target_track() {
    if (current_mode == kModeKeys)
        return current_track < kKeysTracks ? current_track : 0u;
    return selected_track();
}
// The track's current pattern index, or 0xffffffff when unavailable; active
// receives the track * 16 + pattern + 1 value.
u32 seq_active_pattern(u32 track, u32& active) {
    active = 0;
    if (track >= pattern_cc::kTracks) return 0xffffffffu;
    const u32 value = track_pattern_value(track);
    if (!value || (value - 1u) / 16u != track) return 0xffffffffu;
    active = value;
    return (value - 1u) % 16u;
}
bool seq_page_active() {
    return pattern_cc::enabled() && right_mode == kRightModePrimary &&
           (current_mode == kModePatterns || current_mode == kModeKeys) &&
           (seq_page_latched || seq_page_down);
}
// Fill bar bits 0..3 of the shown view for the step LED mask: bit s of
// bits[g] is set when bar (view * 4 + g + 1) step s has a note.
// Nearest-step index: floor((position + 240) / 480), matching stock's lock
// pass. Negative pickup positions near the loop end round to step 0 (the
// first step), and a position in the last half of a step rounds up to the next
// step. Positions at or past the pattern end clamp to the last step, so notes
// recorded on the loop boundary cannot drop out of the display.
i32 seq_rounded_step(i32 position) {
    const i32 scaled = position + 240;
    if (scaled >= 0) return scaled / 480;
    return -(((-scaled) + 479) / 480);
}
u32 seq_pattern_steps(u32 track, u32 pattern) {
    if (track >= pattern_cc::kTracks || pattern >= pattern_cc::kPatterns) return 0;
    const u32 bars = pattern_cc::pattern_bars(track, pattern);
    return bars ? bars * 16u : 0u;
}
i32 seq_position_step(i32 position, u32 steps) {
    i32 index = seq_rounded_step(position);
    if (index < 0) index = 0;
    if (steps && index >= static_cast<i32>(steps))
        index = static_cast<i32>(steps) - 1;
    return index;
}
void seq_fill_step_bits(u32 view, u32 track, u32 pattern, u32* bits) {
    for (u32 i = 0; i < 4; ++i) bits[i] = 0;
    u32 project;
    if (!loaded_project(project) || track >= pattern_cc::kTracks ||
        pattern >= pattern_cc::kPatterns) return;
    const u32 steps = seq_pattern_steps(track, pattern);
    if (!steps) return;
    const u32 record = project + kMutePatternsOffset + track * kMuteTrackBytes +
                       pattern * kMutePatternBytes;
    const notes::Container& list = *at<const notes::Container>(record + kMuteNotesOffset);
    bool used[notes::capacity];
    if (!notes::valid(list, used)) return;
    for (u32 i = 0; i < notes::capacity; ++i) {
        if (!used[i]) continue;
        const i32 index = seq_position_step(list.slots[i].note.position, steps);
        if (index < static_cast<i32>(view * 64u)) continue;
        const u32 rel = static_cast<u32>(index - static_cast<i32>(view * 64u));
        if (rel >= 64u) continue;
        bits[rel / 16u] |= 1u << (rel % 16u);
    }
}
// Stock's held sequencer step word (GUI controller): 0xffffffff when no step
// is held, otherwise step 0..15 in the record's edit page bar. Stock's step
// highlight reads it (8d5b7e4c); writing it while a Launchpad step is held
// makes the XY highlight the notes in that step. The old edit page is restored
// when the held step is released.
const u32 kStockHeldStep = 0x86bda0c8u;
void seq_stock_bind(u32 project, u32 track, u32 pattern, u32 bar, u32 step) {
    seq_stock_held = 0;
    if (word(kStockHeldStep) != 0xffffffffu) return;  // XY holds its own step
    const u32 record = project + kMutePatternsOffset + track * kMuteTrackBytes +
                       pattern * kMutePatternBytes;
    seq_stock_old_page = static_cast<u8>(byte(record + kRecordEditedFlag) &
                                          kRecordEditPageMask);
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
void seq_stock_release() {
    if (!seq_stock_held) return;
    seq_stock_held = 0;
    if (word(kStockHeldStep) == seq_stock_step)
        *at<u32>(kStockHeldStep) = 0xffffffffu;
    u32 project;
    const u32 track = seq_hold_track;
    if (!seq_hold_active || track >= kKeysTracks || !loaded_project(project) ||
        project != seq_hold_project ||
        word(kProjectGeneration) != seq_hold_generation) return;
    const u32 pattern = (seq_hold_active - 1u) % 16u;
    const u32 record = project + kMutePatternsOffset + track * kMuteTrackBytes +
                       pattern * kMutePatternBytes;
    if (seq_stock_page != seq_stock_old_page &&
        (byte(record + kRecordEditedFlag) & kRecordEditPageMask) == seq_stock_page) {
        u8 flags = byte(record + kRecordEditedFlag);
        flags = static_cast<u8>((flags & ~kRecordEditPageMask) | seq_stock_old_page);
        *at<u8>(record + kRecordEditedFlag) = flags;
    }
    stock<void(u32)>(kRefreshTrack)(track);
}
// Live (source 1) pitches held on a track, from stock's sounding-note table
// (50 entries, track +0xc, pitch +0xd, source +0x11; count at +0x3048).
// Sequenced notes are source 0, so only live XY keys and live input appear.
void seq_live_notes(u32 track, u32* mask, u32& last_pitch) {
    for (u32 i = 0; i < 4; ++i) mask[i] = 0;
    last_pitch = 0xffu;
    if (track >= kKeysTracks) return;
    u32 count = word(kNoteTableCount);
    if (count > kNoteTableEntries) count = kNoteTableEntries;
    for (u32 i = 0; i < count; ++i) {
        const u32 entry = kNoteTable + i * kNoteTableBytes;
        if (byte(entry + 0x11) != 1) continue;
        if (byte(entry + 0xc) != track) continue;
        const u32 pitch = byte(entry + 0xd);
        if (pitch >= 128u) continue;
        mask[pitch >> 5] |= 1u << (pitch & 31u);
        last_pitch = pitch;
    }
}
struct SeqStepWindow {
    u32 record;
    i32 start, end;
    u32 index, steps;
};
bool seq_step_window(u32 project, u32 track, u32 pattern, u32 bar, u32 step,
                     SeqStepWindow& w) {
    if (track >= pattern_cc::kTracks || pattern >= pattern_cc::kPatterns ||
        bar < 1u || bar > 8u || step >= 16u) return false;
    const u32 steps = seq_pattern_steps(track, pattern);
    if (!steps) return false;
    w.record = project + kMutePatternsOffset + track * kMuteTrackBytes +
               pattern * kMutePatternBytes;
    w.index = (bar - 1u) * 16u + step;
    if (w.index >= steps) w.index = steps - 1u;
    w.steps = steps;
    w.start = static_cast<i32>(w.index * 480u);
    w.end = w.start + 480;
    return true;
}
bool seq_in_window(i32 position, const SeqStepWindow& w) {
    return seq_position_step(position, w.steps) == static_cast<i32>(w.index);
}
// Same guard as notes::clearable(), without its out-of-line inline copy
// colliding with the bar_dense_probe object in the Blackfin link.
notes::Container* seq_notes_for_edit(u32 record, bool* used) {
    notes::Container& list = *at<notes::Container>(record + kMuteNotesOffset);
    if (!notes::valid(list, used)) return nullptr;
    for (u32 i = 0; i < notes::capacity; ++i)
        if (used[i] && (list.slots[i].note.flags & notes::held_flag)) return nullptr;
    return &list;
}
bool seq_step_has_pitch(const notes::Container& list, const bool* used,
                        const SeqStepWindow& w, u32 pitch) {
    for (u32 i = 0; i < notes::capacity; ++i) {
        if (!used[i]) continue;
        const notes::Note& n = list.slots[i].note;
        if (seq_in_window(n.position, w) && n.pitch == pitch)
            return true;
    }
    return false;
}
bool seq_remove_pitch(notes::Container& list, const bool* used,
                      const SeqStepWindow& w, u32 pitch) {
    bool removed = false;
    for (u32 i = 0; i < notes::capacity; ++i) {
        if (!used[i]) continue;
        const notes::Note& n = list.slots[i].note;
        if (seq_in_window(n.position, w) && n.pitch == pitch) {
            notes::unlink(list, i);
            removed = true;
        }
    }
    return removed;
}
// Insert one note at an exact position, length and velocity.
bool seq_insert_note(notes::Container& list, i32 position, u32 length,
                     u32 pitch, u8 velocity) {
    if (pitch > 127u) return false;
    if (list.count >= static_cast<i32>(notes::capacity) || list.free < 0 ||
        !notes::index(list.free)) return false;
    const i32 slot = list.free;
    const i32 next_free = list.slots[slot].next;
    i32 previous = -1, current = list.head;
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
    if (previous == -1) list.head = static_cast<i16>(slot);
    else list.slots[previous].next = static_cast<i16>(slot);
    if (current == -1) list.tail = static_cast<i16>(slot);
    else list.slots[current].previous = static_cast<i16>(slot);
    list.free = static_cast<i16>(next_free);
    ++list.count;
    return true;
}
bool seq_add_pitch(notes::Container& list, const bool* used,
                   const SeqStepWindow& w, u32 pitch, u8 velocity) {
    if (seq_step_has_pitch(list, used, w, pitch)) return false;
    return seq_insert_note(list, w.start, 480u, pitch, velocity);
}
// Step-off cache lookup. create selects the matching entry or claims a ring
// slot; without create, only a valid matching entry is returned.
SeqOffEntry* seq_off_entry(u32 project, u32 generation, u32 active, u32 bar,
                           u32 step, bool create) {
    for (u32 i = 0; i < kSeqOffEntries; ++i) {
        SeqOffEntry& e = seq_off_cache[i];
        if (e.valid && e.project == project && e.generation == generation &&
            e.active == active && e.bar == bar && e.step == step) return &e;
    }
    if (!create) return nullptr;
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
// Save every note of the step into the off cache and remove them.
bool seq_cache_step_off(notes::Container& list, const bool* used,
                        const SeqStepWindow& w, u32 project, u32 generation,
                        u32 active, u32 bar, u32 step) {
    SeqOffEntry* entry = seq_off_entry(project, generation, active, bar, step, true);
    if (!entry) return false;
    entry->count = 0;
    for (u32 i = 0; i < notes::capacity; ++i) {
        if (!used[i]) continue;
        const notes::Note& n = list.slots[i].note;
        if (!seq_in_window(n.position, w)) continue;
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
// Restore the saved notes of a step that was turned off.
bool seq_restore_step_off(notes::Container& list, bool* used,
                          const SeqStepWindow& w, u32 project, u32 generation,
                          u32 active, u32 bar, u32 step) {
    SeqOffEntry* entry = seq_off_entry(project, generation, active, bar, step, false);
    if (!entry || !entry->count) return false;
    bool restored = false;
    for (u32 i = 0; i < entry->count; ++i) {
        const SeqOffNote& in = entry->notes[i];
        if (seq_step_has_pitch(list, used, w, in.pitch)) continue;
        if (!seq_insert_note(list, w.start + in.offset, in.length, in.pitch,
                             in.velocity)) continue;
        restored = true;
        if (!notes::valid(list, used)) break;
    }
    entry->valid = 0;
    entry->count = 0;
    return restored;
}
void seq_pattern_changed(u32 track, u32 record) {
    *at<u8>(record + kRecordEditedFlag) &= static_cast<u8>(~kRecordEditedBit);
    stock<void(u32)>(kClearUndo)(kController);
    stock<void()>(kProjectDirty)();
    stock<void(u32)>(kRefreshTrack)(track);
    stock<void(u32, u32)>(kPublishTrack)(kController, track);
}
bool seq_hold_live() {
    if (seq_hold_pad == 0xff || !seq_page_active()) return false;
    u32 project;
    if (!loaded_project(project) || project != seq_hold_project ||
        word(kProjectGeneration) != seq_hold_generation) return false;
    u32 active;
    if (seq_active_pattern(seq_hold_track, active) > 15u) return false;
    return active == seq_hold_active;
}
// While the double hold is active on a held step, set bit s of bits[g] for
// each shown step covered by the longest note that starts on the held step.
void seq_fill_length_bits(u32 view, u32* bits) {
    for (u32 i = 0; i < 4; ++i) bits[i] = 0;
    if (!seq_hold_length || seq_hold_pad == 0xff || !seq_hold_live()) return;
    u32 project;
    if (!loaded_project(project)) return;
    const u32 track = seq_hold_track;
    const u32 pattern = (seq_hold_active - 1u) % 16u;
    SeqStepWindow held = {};
    if (!seq_step_window(project, track, pattern, seq_hold_bar, seq_hold_step, held))
        return;
    const notes::Container& list =
        *at<const notes::Container>(held.record + kMuteNotesOffset);
    bool used[notes::capacity];
    if (!notes::valid(list, used)) return;
    i32 end = held.start;
    for (u32 i = 0; i < notes::capacity; ++i) {
        if (!used[i]) continue;
        const notes::Note& n = list.slots[i].note;
        if (!seq_in_window(n.position, held)) continue;
        if (n.length) {
            const i32 note_end = n.position + static_cast<i32>(n.length);
            if (note_end > end) end = note_end;
        }
    }
    if (end <= held.start) return;
    const i32 first = static_cast<i32>(view * 4u * 7680u);
    for (u32 group = 0; group < 4; ++group) {
        const i32 bar_start = first + static_cast<i32>(group) * 7680;
        for (u32 step = 0; step < 16; ++step) {
            const i32 t = bar_start + static_cast<i32>(step) * 480;
            if (t >= held.start && t < end) bits[group] |= 1u << step;
        }
    }
}
bool seq_held_step_has_pitch(u32 pitch) {
    u32 project;
    if (!loaded_project(project) || pitch > 127u) return false;
    SeqStepWindow w = {};
    if (!seq_step_window(project, seq_hold_track, (seq_hold_active - 1u) % 16u,
                         seq_hold_bar, seq_hold_step, w)) return false;
    const notes::Container& list =
        *at<const notes::Container>(w.record + kMuteNotesOffset);
    bool used[notes::capacity];
    if (!notes::valid(list, used)) return false;
    return seq_step_has_pitch(list, used, w, pitch);
}
// Toggle one pitch on the held step (used for XY keys pressed while a step is
// held when stock did not toggle the note itself).
void seq_toggle_pitch_on_held_step(u32 pitch) {
    if (pitch > 127u || !seq_hold_live()) return;
    u32 project;
    if (!loaded_project(project)) return;
    const u32 track = seq_hold_track;
    const u32 pattern = (seq_hold_active - 1u) % 16u;
    SeqStepWindow w = {};
    if (!seq_step_window(project, track, pattern, seq_hold_bar, seq_hold_step, w))
        return;
    bool used[notes::capacity];
    notes::Container* list = seq_notes_for_edit(w.record, used);
    if (!list) return;
    bool changed;
    if (seq_step_has_pitch(*list, used, w, pitch))
        changed = seq_remove_pitch(*list, used, w, pitch);
    else
        changed = seq_add_pitch(*list, used, w, pitch, 100u);
    if (!changed) return;
    seq_hold_modified = 1;
    seq_pattern_changed(track, w.record);
}
// Tap a step: a step with notes turns off and its notes are remembered; a
// tap on an empty step restores the remembered notes, or adds the last played
// note when nothing was remembered for that step.
void seq_tap_step(u32 project, u32 track, u32 pattern, u32 bar, u32 step,
                  u32 active) {
    SeqStepWindow w = {};
    if (!seq_step_window(project, track, pattern, bar, step, w)) return;
    bool used[notes::capacity];
    notes::Container* list = seq_notes_for_edit(w.record, used);
    if (!list) return;
    u32 count = 0;
    for (u32 i = 0; i < notes::capacity; ++i)
        if (used[i] && seq_in_window(list->slots[i].note.position, w))
            ++count;
    if (count) {
        if (seq_cache_step_off(*list, used, w, project,
                               word(kProjectGeneration), active, bar, step))
            seq_pattern_changed(track, w.record);
        return;
    }
    if (seq_restore_step_off(*list, used, w, project,
                             word(kProjectGeneration), active, bar, step)) {
        seq_pattern_changed(track, w.record);
        return;
    }
    u32 pitch;
    if (seq_last_note[track]) pitch = seq_last_note[track] - 1u;
    else pitch = drum_engine(track_engine(track)) ? kDrumFirstNote : 60u;
    if (seq_add_pitch(*list, used, w, pitch, 100u))
        seq_pattern_changed(track, w.record);
}
// Start holding a step: remember the pad, bind the step to stock's held-step
// word so the XY highlights its notes, and toggle any live notes already held
// on that step (a held XY key adds or removes that pitch).
void seq_step_begin(u32 column, u32 row_up, u32 bar, u32 step) {
    const u32 track = seq_target_track();
    u32 project, active;
    if (track >= pattern_cc::kTracks || !loaded_project(project)) return;
    const u32 pattern = seq_active_pattern(track, active);
    if (pattern > 15u) return;
    const u32 bars = pattern_cc::pattern_bars(track, pattern);
    if (!bars || bar < 1u || bar > bars || step >= 16u) return;
    SeqStepWindow w = {};
    if (!seq_step_window(project, track, pattern, bar, step, w)) return;
    const u32 pad = pad_index(column, row_up);
    seq_hold_pad = static_cast<u8>(pad);
    seq_hold_step = static_cast<u8>(step);
    seq_hold_bar = static_cast<u8>(bar);
    seq_hold_track = static_cast<u8>(track);
    seq_hold_mode = 1;  // short tap toggles the last live note on release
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
    seq_stock_bind(project, track, pattern, bar, step);
    u32 live[4];
    u32 last_pitch = 0;
    seq_live_notes(track, live, last_pitch);
    bool have_live = false;
    for (u32 i = 0; i < 4; ++i)
        if (live[i]) { have_live = true; seq_seen_mask[i] = static_cast<u8>(live[i]); }
    if (!have_live) return;
    seq_hold_mode = 2;      // live notes were toggled; release does not toggle
    seq_hold_modified = 1;
    bool used[notes::capacity];
    notes::Container* list = seq_notes_for_edit(w.record, used);
    if (!list) return;
    bool changed = false;
    for (u32 pitch = 0; pitch < 128u; ++pitch) {
        if (!(live[pitch >> 5] & (1u << (pitch & 31u)))) continue;
        if (seq_step_has_pitch(*list, used, w, pitch)) {
            if (seq_remove_pitch(*list, used, w, pitch)) changed = true;
        } else if (seq_add_pitch(*list, used, w, pitch, 100u)) {
            changed = true;
        }
        notes::valid(*list, used);
    }
    if (changed) seq_pattern_changed(track, w.record);
}
void press_seq_step(u32 column, u32 row_up) {
    const u32 bar = seq_page_bar(seq_page_view, row_up);
    const u32 step = seq_page_step(column, row_up);
    const u32 track = seq_target_track();
    u32 active;
    const u32 pattern = seq_active_pattern(track, active);
    if (pattern > 15u) return;
    const u32 bars = pattern_cc::pattern_bars(track, pattern);
    if (!bars || bar > bars) return;  // step beyond the pattern length: inert
    if (seq_hold_pad != 0xff) {
        // A second step pressed while one is held extends the held step's
        // notes up to the pressed step when that step is later, but only
        // after the double long-press time has elapsed.
        if (!seq_hold_live()) return;
        seq_hold_modified = 1;
        if (!seq_hold_length) return;
        if (bar < seq_hold_bar || (bar == seq_hold_bar && step <= seq_hold_step))
            return;
        u32 project;
        if (!loaded_project(project)) return;
        SeqStepWindow held = {};
        if (!seq_step_window(project, track, pattern, seq_hold_bar,
                             seq_hold_step, held)) return;
        const i32 target = static_cast<i32>((bar - 1u) * 7680u + step * 480u);
        const u32 length = static_cast<u32>(target - held.start);
        bool used[notes::capacity];
        notes::Container* list = seq_notes_for_edit(held.record, used);
        if (!list) return;
        bool changed = false;
        for (u32 i = 0; i < notes::capacity; ++i) {
            if (!used[i]) continue;
            notes::Note& n = list->slots[i].note;
            if (seq_in_window(n.position, held) && n.length != length) {
                n.length = length;
                changed = true;
            }
        }
        if (changed) seq_pattern_changed(track, held.record);
        return;
    }
    seq_step_begin(column, row_up, bar, step);
}
void release_seq_step(u8 pad) {
    if (seq_hold_pad != pad) return;
    const bool live = seq_hold_live();
    const u8 mode = seq_hold_mode;
    const bool long_press = seq_hold_long != 0 ||
        button_held_us(clock_us, seq_hold_press_us);
    const bool toggle = mode == 1 && !long_press && !seq_hold_modified;
    const u32 active = seq_hold_active, bar = seq_hold_bar, step = seq_hold_step;
    const u32 track = seq_hold_track;
    const u32 project = seq_hold_project, generation = seq_hold_generation;
    clear_seq_step_hold();
    if (!live || !toggle || track >= kKeysTracks) return;
    u32 current, current_active;
    if (!loaded_project(current) || current != project ||
        word(kProjectGeneration) != generation) return;
    const u32 pattern = seq_active_pattern(track, current_active);
    if (pattern > 15u || current_active != active) return;
    seq_tap_step(current, track, pattern, bar, step, active);
}
// Poll the held step against the live keys on its track. A key counted in
// stock's held step is left to stock; otherwise the firmware toggles the pitch
// after a short wait so a stock toggle and the firmware toggle never happen
// twice. Also remembers the last live pitch played on the target track; this
// runs on every settings poll so the last-note memory is kept while the
// 64-step page is closed.
const u32 kSeqStockWaitUs = 30000u;
void seq_poll_notes() {
    const u32 target = seq_target_track();
    if (target < kKeysTracks) {
        u32 target_live[4];
        u32 last_pitch = 0;
        seq_live_notes(target, target_live, last_pitch);
        if (last_pitch < 128u)
            seq_last_note[target] = static_cast<u8>(last_pitch + 1u);
    }
    if (!seq_hold_live()) return;
    u32 live[4];
    u32 ignored = 0;
    seq_live_notes(seq_hold_track, live, ignored);
    const bool have_clock = clock_us != 0;
    for (u32 word_index = 0; word_index < 4; ++word_index) {
        const u32 live_word = live[word_index];
        u32 gone = (static_cast<u32>(seq_seen_mask[word_index]) |
                    static_cast<u32>(seq_pending_mask[word_index])) & ~live_word;
        seq_seen_mask[word_index] &= static_cast<u8>(~gone);
        seq_pending_mask[word_index] &= static_cast<u8>(~gone);
        seq_pending_had[word_index] &= static_cast<u8>(~gone);
        for (u32 bit_index = 0; bit_index < 32u; ++bit_index) {
            const u32 bit = 1u << bit_index;
            if (!(seq_pending_mask[word_index] & bit)) continue;
            const u32 pitch = word_index * 32u + bit_index;
            const bool had = (seq_pending_had[word_index] & bit) != 0;
            if (seq_held_step_has_pitch(pitch) != had) {
                // Stock toggled the note on the XY's held step itself.
                seq_pending_mask[word_index] &= static_cast<u8>(~bit);
                seq_seen_mask[word_index] |= static_cast<u8>(bit);
                seq_hold_modified = 1;
                continue;
            }
            if (have_clock && (clock_us - seq_pending_us) < kSeqStockWaitUs)
                continue;
            seq_toggle_pitch_on_held_step(pitch);
            seq_pending_mask[word_index] &= static_cast<u8>(~bit);
            seq_seen_mask[word_index] |= static_cast<u8>(bit);
        }
        const u32 fresh = live_word &
            ~(static_cast<u32>(seq_seen_mask[word_index]) |
              static_cast<u32>(seq_pending_mask[word_index]));
        if (!fresh) continue;
        for (u32 bit_index = 0; bit_index < 32u; ++bit_index) {
            const u32 bit = 1u << bit_index;
            if (!(fresh & bit)) continue;
            seq_pending_mask[word_index] |= static_cast<u8>(bit);
            if (seq_held_step_has_pitch(word_index * 32u + bit_index))
                seq_pending_had[word_index] |= static_cast<u8>(bit);
            else
                seq_pending_had[word_index] &= static_cast<u8>(~bit);
        }
        seq_pending_us = clock_us;
    }
}
// Right-column alternative modes and the 64-step page button.
void launch_grid_row(u32 row) {
    u32 project;
    if (!loaded_project(project) || row >= 8 || current_page >= kPages ||
        current_bank >= kTrackBanks) return;
    const u32 pattern = current_page * 8u + row;
    if (pattern >= pattern_cc::kPatterns) return;
    bool any = false;
    const u32 selected = selected_track();
    for (u32 column = 0; column < 8; ++column) {
        const u32 track = current_bank * 8u + column;
        if (track >= pattern_cc::kTracks) continue;
        if (pattern >= pattern_cc::pattern_count(track)) continue;
        pattern_cc::control_change(pattern_cc::kFirstCc + track, pattern + 1u);
        if (track == selected) set_active_pattern(track, pattern);
        any = true;
    }
    (void)any;
}
void select_keys_track(u32 track) {
    if (current_mode != kModeKeys || track >= kKeysTracks) return;
    const u32 stock_track = byte(0x840a0534);
    set_selected_track(track);
    if (stock_track < kKeysTracks && track == stock_track) {
        keys_track_manual = 0;
        keys_track_manual_stock = 0;
    } else {
        keys_track_manual = 1;
        keys_track_manual_stock = static_cast<u8>(stock_track < kKeysTracks ? stock_track : 0xff);
    }
}
void right_column_alt_press(u32 index) {
    if (index >= 8) return;
    if (right_mode == kRightModeRows && current_mode == kModePatterns) {
        launch_grid_row(index);
    } else if (right_mode == kRightModeTracks && current_mode == kModeKeys) {
        select_keys_track(right_track_page * 8u + index);
    }
}
void right_alt_arrow(u32 number) {
    if (number == kArrowRight) { clear_right_mode(); return; }
    if (number == kArrowUp || number == kArrowDown) {
        if (right_mode == kRightModeRows && current_mode == kModePatterns)
            set_page(page_after(number, 1u, current_page));
        else if (right_mode == kRightModeTracks)
            right_track_page = number == kArrowUp ? 0u : 1u;
    }
}
void right_mode_open() {
    if (right_mode != kRightModePrimary) return;
    if (current_mode == kModePatterns) {
        right_mode = kRightModeRows;
    } else if (current_mode == kModeKeys) {
        right_mode = kRightModeTracks;
        right_track_page = current_track >= 8u ? 1u : 0u;
    } else {
        return;
    }
    end_fader_modes();
    pattern_bar_latched = 0;
    pattern_bar_down = 0;
    pattern_mute_latched = 0;
    pattern_mute_down = 0;
    keys_launch_latched = 0;
    keys_launch_down = 0;
    keys_mute_latched = 0;
    keys_mute_down = 0;
    clear_delete_hold();
    clear_double_state();
    clear_seq_page();
    clear_bar_hold();
}
void seq_page_button(u32 value) {
    if (current_mode != kModePatterns && current_mode != kModeKeys) return;
    if (value) {
        if (seq_page_down) return;
        end_fader_modes();
        pattern_bar_latched = 0;
        pattern_bar_down = 0;
        pattern_mute_latched = 0;
        pattern_mute_down = 0;
        keys_launch_latched = 0;
        keys_launch_down = 0;
        keys_mute_latched = 0;
        keys_mute_down = 0;
        clear_delete_hold();
        clear_double_state();
        clear_bar_hold();
        seq_page_down = 1;
        seq_page_press_us = clock_us ? clock_us : 1u;
    } else if (seq_page_down) {
        seq_page_down = 0;
        const bool held = button_held_us(clock_us, seq_page_press_us);
        seq_page_press_us = 0;
        if (!held) seq_page_latched ^= 1;
        if (!(seq_page_latched || seq_page_down)) clear_seq_page();
    }
}
void seq_page_view_switch(u32 number) {
    if (number != kArrowUp && number != kArrowDown) return;
    const u8 view = static_cast<u8>(number == kArrowUp ? 0u : 1u);
    if (view == seq_page_view) return;
    seq_page_view = view;
    clear_seq_step_hold();
}
bool handle_hybrid_controls(u32 column, u32 row_up) {
    const u32 page = keys_corner_page_current();
    // The red Undo pad is fixed at column 6 row_up 5 and works on every page.
    if (hybrid_undo_cell(column, row_up)) {
        start_undo_hold(pad_index(column, row_up));
        return true;
    }
    if (page == kKeysCornerBars) {
        if (hybrid_clear_notes_cell(column, row_up)) {
            start_clear_hold(pad_index(column, row_up), 1);
            return true;
        }
        if (hybrid_clear_params_cell(column, row_up)) {
            start_clear_hold(pad_index(column, row_up), 2);
            return true;
        }
        if (hybrid_double_cell(column, row_up)) {
            start_double_press(pad_index(column, row_up));
            return true;
        }
        u32 bar = 0;
        if (hybrid_bar_cell(column, row_up, bar)) {
            start_bar_hold(pad_index(column, row_up), bar);
            return true;
        }
        return false;
    }
    if (page == kKeysCornerArp) {
        if (hybrid_arp_toggle_cell(column, row_up)) {
            toggle_hybrid_arp();
            return true;
        }
        if (hybrid_arp_hold_cell(column, row_up)) {
            toggle_hybrid_arp_hold();
            return true;
        }
        ArpControl control = kArpRateDown;
        if (hybrid_arp_control_cell(column, row_up, control)) {
            const bool up = control == kArpRateUp || control == kArpTypeUp ||
                            control == kArpOctaveUp;
            const u32 slot = (control == kArpRateDown || control == kArpRateUp) ? 0u
                           : (control == kArpTypeUp || control == kArpTypeDown) ? 1u : 2u;
            step_hybrid_arp_option(slot, up);
            return true;
        }
        return false;
    }
    if (page == kKeysCornerSnapshot) {
        u32 bank = 0;
        if (hybrid_snapshot_modulator_cell(column, row_up, bank)) {
            snapshot_modulator_press(pad_index(column, row_up),
                                     snapshot_cell_bank(bank, current_track));
            return true;
        }
        u32 slot = 0;
        if (hybrid_snapshot_cell(column, row_up, bank, slot)) {
            snapshot_press(pad_index(column, row_up),
                           snapshot_cell_bank(bank, current_track), slot);
            return true;
        }
        return false;
    }
    return false;
}
// Tracks 14..16 top 2x8 menu: Bars controls (no Undo pad) and Snapshot
// page with parameter snapshots on the left and level snapshots on the right.
bool handle_custom_menu(u32 column, u32 row_up) {
    if (row_up < 6) return false;
    const u32 page = keys_corner_page_current();
    if (page == kKeysCornerBars) {
        if (hybrid_clear_notes_cell(column, row_up)) {
            start_clear_hold(pad_index(column, row_up), 1);
            return true;
        }
        if (hybrid_clear_params_cell(column, row_up)) {
            start_clear_hold(pad_index(column, row_up), 2);
            return true;
        }
        if (hybrid_double_cell(column, row_up)) {
            start_double_press(pad_index(column, row_up));
            return true;
        }
        u32 bar = 0;
        if (hybrid_bar_cell(column, row_up, bar))
            start_bar_hold(pad_index(column, row_up), bar);
        return true;
    }
    if (page == kKeysCornerSnapshot) {
        u32 bank = 0;
        if (hybrid_snapshot_modulator_cell(column, row_up, bank)) {
            snapshot_modulator_press(pad_index(column, row_up),
                                     snapshot_cell_bank(bank, current_track));
            return true;
        }
        u32 slot = 0;
        if (hybrid_snapshot_cell(column, row_up, bank, slot)) {
            snapshot_press(pad_index(column, row_up),
                           snapshot_cell_bank(bank, current_track), slot);
            return true;
        }
    }
    return true;
}
void toggle_track_mute(u32 track) {
    u32 project;
    if (!loaded_project(project) || track >= pattern_cc::kTracks) return;
    u32 live;
    if (!scene_live(project, live)) return;
    const u32 flags = byte(live + kFlagsOffset + track);
    stock<void(u32, u32, u32)>(kMute)(kController, track, mute_after(flags));
}
// Scene colour labels belong to the loaded project and clear on a change.
void clear_scene_colours() {
    for (u32 i = 0; i < kSceneUiScenes; ++i) scene_colour[i] = 0;
}
void ensure_scene_colours(u32 project) {
    const u32 generation = word(kProjectGeneration);
    if (project != scene_colour_project || generation != scene_colour_generation) {
        clear_scene_colours();
        scene_colour_project = project;
        scene_colour_generation = generation;
    }
}
u32 scene_colour_for(u32 project, u32 scene) {
    if (scene >= kSceneUiScenes) return 0;
    if (project != scene_colour_project ||
        word(kProjectGeneration) != scene_colour_generation) return 0;
    return scene_colour[scene] & 7u;
}
void clear_scene_edit() {
    scene_edit_scene = 0xff;
    scene_edit_kind = 0;
}
void cancel_scene_label() {
    label_pad = 0xff;
    label_scene = 0xff;
    label_long = 0;
    label_press_us = 0;
    label_pulse_scene = 0xff;
}
void start_scene_label(u32 pad, u32 scene) {
    cancel_scene_label();
    label_pad = static_cast<u8>(pad);
    label_scene = static_cast<u8>(scene);
    label_press_us = clock_us;
}
void refresh_scene_label(u32 now_us) {
    if (label_pad == 0xff || label_long) return;
    if (hold_time_passed(now_us, label_press_us)) {
        label_long = 1;
        label_pulse_scene = label_scene;
    }
}
void release_scene_label(u32 pad) {
    if (label_pad != pad) return;
    const u32 scene = label_scene;
    const bool cycle = !label_long && scene < kSceneUiScenes;
    cancel_scene_label();
    if (!cycle) return;
    u32 project;
    if (!loaded_project(project)) return;
    ensure_scene_colours(project);
    scene_colour[scene] = static_cast<u8>((scene_colour[scene] + 1u) & 7u);
}
void start_scene_delete_press(u32 project, u32 pad, u32 kind, u32 target) {
    suppress_pending[pad] = 1;
    scene_delete_press_pad = static_cast<u8>(pad);
    scene_delete_press_target = static_cast<u8>(target);
    scene_delete_press_kind = static_cast<u8>(kind);
    scene_delete_press_us = clock_us;
    scene_delete_project = project;
    scene_delete_generation = word(kProjectGeneration);
}
// A scene slot is used once stock's scene-used byte (+0x20) is set.
bool scene_used(u32 project, u32 scene) {
    return scene < kScenes &&
           byte(project + kSceneOffset + scene * kSceneBytes + kSceneUsedOffset) != 0;
}
// Save the current live scene record (patterns and mutes) into one scene slot.
bool save_scene_slot(u32 project, u32 target) {
    const u32 current = byte(project + kSceneByte);
    if (current >= kScenes || target >= kSceneUiScenes) return false;
    const u32 source = project + kSceneOffset + current * kSceneBytes;
    const u32 dest = project + kSceneOffset + target * kSceneBytes;
    for (u32 i = 0; i < kSceneBytes; ++i) *at<u8>(dest + i) = byte(source + i);
    *at<u8>(dest + kSceneUsedOffset) = 1;
    stock<void()>(kProjectDirty)();
    return true;
}
// Save to the lowest scene slot (0..98) that is not used and not current.
bool save_scene_lowest(u32 project) {
    const u32 current = byte(project + kSceneByte);
    for (u32 scene = 0; scene < kSceneUiScenes; ++scene) {
        if (scene == current || scene_used(project, scene)) continue;
        return save_scene_slot(project, scene);
    }
    return false;
}
u32 scene_for_pad_current(u32 column, u32 row_up) {
    u32 scene = 0xffffffffu;
    if (!scene_for_pad(column, row_up, pattern_cc::scene_order(), scene_page_index, scene))
        return 0xffffffffu;
    return scene;
}
// Active song: project +7 low nibble is the song index, bit 4 clears song
// playback. Songs are 0x68 bytes at project + 0x5401bc: 96 scene bytes, the
// length word at +0x60. The controller's song position word (+0x3064) holds
// the next entry stock reads, so the entry playing now is position - 1 once
// playback has moved on, and entry 0 at position 0.
bool song_selected(u32 project, u32& song, u32& length) {
    const u32 selector = byte(project + 7u);
    song = selector & 0x0fu;
    if (song >= kSongCount) return false;
    length = word(project + kSongOffset + song * kSongBytes + kSongLengthOffset);
    if (length > kSongEntries) length = kSongEntries;
    return true;
}
u32 song_base(u32 project, u32 song) {
    return project + kSongOffset + song * kSongBytes;
}
bool song_entry_at(u32 project, u32 slot, u32& scene) {
    u32 song = 0, length = 0;
    if (!song_selected(project, song, length) || slot >= length || slot >= kSongEntries)
        return false;
    scene = byte(song_base(project, song) + slot);
    return true;
}
bool song_playhead_slot(u32 project, u32& slot) {
    if (byte(project + 7u) & 0x10u) return false;
    u32 song = 0, length = 0;
    if (!song_selected(project, song, length) || !length) return false;
    const u32 position = word(kSongPosition);
    if (position > length) return false;
    const u32 entry = position ? position - 1u : 0u;
    if (entry >= length || entry >= kSceneSongSlots) return false;
    slot = entry;
    return true;
}
// Song edits go through stock's insert/remove helpers, which refuse edits while
// project +7 bit 4 (Scene mode) is set. Clear it first so the edit also puts
// the XY in Song mode and the song view can show the change.
bool song_insert_scene(u32 project, u32 position, u32 scene) {
    u32 song = 0, length = 0;
    if (!song_selected(project, song, length) || scene >= kScenes) return false;
    if (position > length || length >= kSongEntries || length >= kSceneSongSlots)
        return false;
    stock<void()>(kSongModeClear)();
    stock<void(u32, u32)>(kSongInsert)(position, scene);
    stock<void()>(kSongRedraw)();
    return true;
}
bool song_remove_slot(u32 project, u32 index) {
    u32 song = 0, length = 0;
    if (!song_selected(project, song, length) || index >= length) return false;
    stock<void()>(kSongModeClear)();
    stock<void(u32)>(kSongRemove)(index);
    stock<void()>(kSongRedraw)();
    return true;
}
// Delete a saved scene: remove all its song entries, zero its record (so the
// scene cannot come back) and clear its used byte.
bool delete_scene_slot(u32 project, u32 scene) {
    if (scene >= kSceneUiScenes || !scene_used(project, scene)) return false;
    u32 song = 0, length = 0;
    if (song_selected(project, song, length)) {
        const u32 base = song_base(project, song);
        for (u32 i = length; i-- > 0;) {
            if (byte(base + i) != scene) continue;
            stock<void()>(kSongModeClear)();
            stock<void(u32)>(kSongRemove)(i);
        }
    }
    const u32 record = project + kSceneOffset + scene * kSceneBytes;
    for (u32 i = 0; i < kSceneUsedOffset; ++i) *at<u8>(record + i) = 0;
    *at<u8>(record + kSceneUsedOffset) = 0;
    if (scene_colour_project == project &&
        word(kProjectGeneration) == scene_colour_generation)
        scene_colour[scene] = 0;
    stock<void()>(kProjectDirty)();
    stock<void()>(kSongRedraw)();
    return true;
}
u32 song_slot_state_for(u32 project, u32 column, u32 row_up) {
    u32 slot = 0;
    if (!song_slot_cell(column, row_up, slot)) return 0;
    u32 song = 0, length = 0;
    if (!song_selected(project, song, length)) return 0;
    if (scene_delete_pad != 0xff && scene_delete_kind == 2 &&
        scene_delete_target == slot && slot < length)
        return 1u | kLedSongSlot | kLedSceneDelete;
    if (scene_pad_held != 0xff && slot == length &&
        length < kSceneSongSlots && length < kSongEntries)
        return 1u | kLedSongSlot | kLedSongNext;
    if (slot >= length) return 0;
    const u32 scene = byte(song_base(project, song) + slot);
    u32 state = 1u | kLedSongSlot;
    if (scene < kSceneUiScenes) {
        state |= scene_colour_for(project, scene) << kLedSceneColourShift;
        if (label_pulse_scene == scene) state |= kLedScenePulse;
    }
    const u32 queued_song = pattern_cc::queued_song();
    if (queued_song && queued_song == slot + 1u) state |= kLedSceneQueued;
    u32 playhead = 0;
    if (song_playhead_slot(project, playhead) && playhead == slot)
        state |= kLedSongPlayhead;
    return state;
}
u32 scene_pad_state_for(u32 project, u32 order, u32 current, u32 column, u32 row_up) {
    if (row_up >= 4) return song_slot_state_for(project, column, row_up);
    u32 scene = 0;
    if (column >= 8 || !scene_for_pad(column, row_up, order, scene_page_index, scene) ||
        scene >= kSceneUiScenes) return 0;
    const bool used = scene_used(project, scene);
    const u32 colour = scene_colour_for(project, scene) << kLedSceneColourShift;
    if (scene_delete_pad != 0xff && scene_delete_kind == 1 &&
        scene == scene_delete_target)
        return used ? (1u | kLedSceneUsed | kLedSceneDelete | colour) : 0u;
    const bool queued = pattern_cc::queued_scene() == scene + 1u;
    if (queued)
        return 1u | kLedSceneQueued | (used ? kLedSceneUsed : 0u) |
               (scene == current ? kLedSceneCurrent : 0u) | colour |
               (label_pulse_scene == scene ? kLedScenePulse : 0u);
    if (!used) return 0;
    u32 state = scene_led_state(scene == current, true) | colour;
    if (label_pulse_scene == scene) state |= kLedScenePulse;
    return state;
}
u32 scene_pad_state(u32 column, u32 row_up) {
    u32 project;
    if (!loaded_project(project)) return 0;
    return scene_pad_state_for(project, pattern_cc::scene_order(),
                               byte(project + kSceneByte), column, row_up);
}
bool is_send_mode(u32 mode) {
    return mode == kPatternSendModeFx1 || mode == kPatternSendModeFx2;
}
u32 send_parameter_index(u32 mode) {
    return mode == kPatternSendModeFx1 ? kPatternSend1Param : kPatternSend2Param;
}
u32 fader_parameter_index(u32 mode) {
    return is_send_mode(mode) ? send_parameter_index(mode) : kPatternVolumeParam;
}
i32 track_parameter(u32 track, u32 index) {
    return *at<const volatile i32>(
        kProjectParameters + (track * kTrackParameterWords + index) * 4u);
}
void set_live_parameter(u32 track, u32 index, i32 value) {
    stock<void(u32, u32, u32, i32)>(kSetParameterLive)(kProjectBase, track, index, value);
}
void set_stored_parameter(u32 track, u32 index, i32 value) {
    stock<void(u32, u32, u32, i32)>(kSetParameter)(kProjectBase, track, index, value);
}
u32 keys_column8_view_for_mode(u32 mode) {
    if (mode == kPatternSendModeFx1) return kKeysColumn8Send1;
    if (mode == kPatternSendModeFx2) return kKeysColumn8Send2;
    if (mode == kPatternSendModeVolume) return kKeysColumn8Volume;
    return kKeysColumn8Blank;
}
u32 keys_column8_view_for_cc(u32 number) {
    return keys_column8_view_for_mode(fader_mode_for_cc(number));
}
bool keys_column8_active() {
    if (!pattern_cc::enabled() || current_mode != kModeKeys) return false;
    if (current_track >= kKeysTracks) return false;
    if (custom_keys_track(current_track)) return true;
    if (drum_track()) return true;
    return keys_page_layout != 0;
}
// Shift + Right cycles column 8 forward through its views.
void keys_column8_cycle(i32 direction) {
    if (!keys_column8_active()) return;
    keys_column8_page = static_cast<u8>(keys_column8_step(keys_column8(), direction));
}
// Patterns page shown by the Keys launch overlay: 0 for patterns 1..8, 1 for
// patterns 9..16. The page follows the active pattern on the track (the
// last-triggered pattern cache, or the track's current pattern when the cache
// has no valid pattern for this track). While Shift is held and the track has
// 8 to 15 patterns, it shows the page with the next create slot (patterns
// 9..16) so pattern 9 and later can be added.
u32 keys_launch_page_for(u32 track) {
    const u32 count = pattern_cc::pattern_count(track);
    if (shift_pad_held && count >= 8u && count < pattern_cc::kPatterns) return 1u;
    u32 active = 0;
    u32 project;
    if (loaded_project(project) && active_pattern_valid &&
        active_pattern_project == project && active_pattern_track == track &&
        active_pattern_index < count)
        active = track * 16u + active_pattern_index + 1u;
    else
        active = track_pattern_value(track);
    if (!active || (active - 1u) / 16u != track) return 0u;
    return ((active - 1u) % 16u) >= 8u ? 1u : 0u;
}
u32 keys_launch_first_pattern(u32 track) {
    return keys_launch_page_for(track) * 8u;
}
// Launch a pattern from the Keys launch overlay (row_up 7 is the top row of
// the shown page). With Shift held, the next pad creates and launches the next
// pattern.
void pattern_launch_row(u32 track, u32 row_up) {
    if (row_up >= 8) return;
    const u32 pattern = keys_launch_first_pattern(track) + (7u - row_up);
    const u32 count = pattern_cc::pattern_count(track);
    if (pattern < count) {
        set_active_pattern(track, pattern);
        pattern_cc::control_change(pattern_cc::kFirstCc + track, pattern + 1u);
    } else if (pattern == count && count < pattern_cc::kPatterns && shift_pad_held) {
        pattern_cc::queue_create(track);
        set_active_pattern(track, count);
    }
}
void keys_column8_press(u32 column, u32 row_up) {
    if (column != 7 || row_up >= 8) return;
    const u32 page = keys_column8();
    if (page == kKeysColumn8None) return;
    if (page == kKeysColumn8Velocity) {
        if (drum_track())
            drum_velocity_option = static_cast<u8>(drum_velocity_level_for_row(row_up));
        else keys_velocity_level = static_cast<u8>(row_up);
        return;
    }
    u32 project;
    if (!loaded_project(project)) return;
    if (page == kKeysColumn8Volume) {
        set_stored_parameter(current_track, kPatternVolumeParam,
                             pattern_volume_level_word(row_up));
    } else if (page == kKeysColumn8Send1) {
        set_stored_parameter(current_track, kPatternSend1Param,
                             pattern_send_level_word(row_up));
    } else if (page == kKeysColumn8Send2) {
        set_stored_parameter(current_track, kPatternSend2Param,
                             pattern_send_level_word(row_up));
    }
}
void clear_fader_hold() {
    fader_hold.mode = 0;
    fader_hold.changed = 0;
    fader_hold.project = 0;
    fader_hold.generation = 0;
}
void restore_fader_hold() {
    const u32 mode = fader_hold.mode;
    if (!mode) return;
    u32 project;
    if (loaded_project(project) &&
        fader_restore_allowed(project, word(kProjectGeneration),
                              fader_hold.project, fader_hold.generation)) {
        const u32 index = fader_parameter_index(mode);
        for (u32 track = 0; track < pattern_cc::kTracks; ++track) {
            if (track_parameter(track, index) != fader_hold.saved[track])
                set_live_parameter(track, index, fader_hold.saved[track]);
        }
    }
    clear_fader_hold();
}
// Restore one saved send for a column when its row's hold count reaches zero.
void restore_perf_send_one(u32 column, bool send1) {
    volatile PerfSendHold& hold = perf_send_hold[column];
    const u32 project = hold.project, generation = hold.generation;
    const i32 saved = send1 ? hold.saved1 : hold.saved2;
    const u32 param = send1 ? kPatternSend1Param : kPatternSend2Param;
    if (!hold.count1 && !hold.count2) {
        hold.project = 0;
        hold.generation = 0;
    }
    u32 current;
    if (!loaded_project(current) ||
        !fader_restore_allowed(current, word(kProjectGeneration), project, generation))
        return;
    if (track_parameter(column, param) != saved)
        set_live_parameter(column, param, saved);
}
void restore_perf_send_track(u32 column) {
    if (column >= 8) return;
    volatile PerfSendHold& hold = perf_send_hold[column];
    if (!hold.count1 && !hold.count2 && !hold.project) return;
    const u32 project = hold.project, generation = hold.generation;
    const i32 saved1 = hold.saved1, saved2 = hold.saved2;
    hold.count1 = hold.count2 = 0;
    hold.project = 0;
    hold.generation = 0;
    u32 current;
    if (!loaded_project(current) ||
        !fader_restore_allowed(current, word(kProjectGeneration), project, generation))
        return;
    if (track_parameter(column, kPatternSend1Param) != saved1)
        set_live_parameter(column, kPatternSend1Param, saved1);
    if (track_parameter(column, kPatternSend2Param) != saved2)
        set_live_parameter(column, kPatternSend2Param, saved2);
}
void restore_perf_send_hold(u32 pad) {
    if (pad >= kPads || !perf_send_pad[pad]) return;
    perf_send_pad[pad] = 0;
    const u32 column = pad % 8u;
    const u32 row_up = pad / 8u;
    if (row_up == kPerformanceSendHighRow) {
        if (!perf_send_hold[column].count1) return;
        --perf_send_hold[column].count1;
        if (!perf_send_hold[column].count1) restore_perf_send_one(column, true);
    } else if (row_up == kPerformanceSendLowRow) {
        if (!perf_send_hold[column].count2) return;
        --perf_send_hold[column].count2;
        if (!perf_send_hold[column].count2) restore_perf_send_one(column, false);
    }
}
void restore_perf_send_holds() {
    for (u32 pad = 0; pad < kPads; ++pad) perf_send_pad[pad] = 0;
    for (u32 column = 0; column < 8; ++column) restore_perf_send_track(column);
}
void end_fader_modes() {
    restore_fader_hold();
    restore_perf_send_holds();
    fader_latch = kPatternSendModeOff;
    fader_latch_before = kPatternSendModeOff;
    fader_button = 0;
    keys_fader_button = 0;
    keys_fader_before = 0;
    fader_press_us = 0;
    keys_fader_press_us = 0;
}
void clear_pro_key_queue() {
    pro_key_head = 0;
    pro_key_tail = 0;
}
void queue_pro_key(u32 key, bool pressed) {
    const u8 next = static_cast<u8>((pro_key_tail + 1u) % 8u);
    if (next == pro_key_head) return;
    pro_key_queue[pro_key_tail] = static_cast<u16>(key | (pressed ? 0x100u : 0u));
    pro_key_tail = next;
}
void flush_pro_keys() {
    while (pro_key_head != pro_key_tail) {
        const u16 entry = pro_key_queue[pro_key_head];
        pro_key_head = static_cast<u8>((pro_key_head + 1u) % 8u);
        if (!byte(kKeyInputEnabled)) continue;
        u32 event[4] = {entry & 0xffu, (entry & 0x100u) ? 100u : 0u, 0u, 0u};
        stock<void(const u32*)>(kStockKeyDispatch)(event);
    }
}
bool fader_hold_valid() {
    if (!fader_hold.mode) return false;
    u32 project;
    if (loaded_project(project) &&
        fader_restore_allowed(project, word(kProjectGeneration),
                              fader_hold.project, fader_hold.generation)) return true;
    clear_fader_hold();  // project changed: never restore old words
    return false;
}
void begin_fader_hold(u32 mode) {
    u32 project;
    if (!loaded_project(project) || !mode) return;
    restore_fader_hold();
    const u32 index = fader_parameter_index(mode);
    fader_hold.project = project;
    fader_hold.generation = word(kProjectGeneration);
    fader_hold.mode = static_cast<u8>(mode);
    fader_hold.changed = 0;
    for (u32 track = 0; track < pattern_cc::kTracks; ++track) {
        const i32 value = track_parameter(track, index);
        fader_hold.saved[track] = value;
        fader_hold.target[track] = value;
    }
}
void refresh_fader_hold() {
    if (!fader_hold_valid()) return;
    const u32 index = fader_parameter_index(fader_hold.mode);
    for (u32 track = 0; track < pattern_cc::kTracks; ++track) {
        if (track_parameter(track, index) != fader_hold.target[track])
            set_live_parameter(track, index, fader_hold.target[track]);
    }
}
void fader_button_press(u32 number) {
    if (fader_button) return;
    fader_button = static_cast<u8>(number);
    fader_latch_before = fader_latch;
    fader_latch = kPatternSendModeOff;
    fader_press_us = clock_us;
    begin_fader_hold(fader_mode_for_cc(number));
}
bool button_release_held(u32 now_us, u32 press_us) {
    if (!now_us || !press_us) return false;
    const u32 elapsed = now_us - press_us;
    return elapsed >= button_hold_us() && elapsed < 0x80000000u;
}
void fader_button_release(u32 number) {
    if (fader_button != number) return;
    const bool changed = fader_hold.mode && fader_hold.changed;
    const bool held = button_release_held(clock_us, fader_press_us);
    restore_fader_hold();
    // A short tap latches the page; holding the button shows the temporary
    // fader page and hides it again on release when nothing was changed.
    if (!changed && !held)
        fader_latch = static_cast<u8>(fader_toggle_after(fader_latch_before, number));
    fader_latch_before = kPatternSendModeOff;
    fader_button = 0;
    fader_press_us = 0;
}
void handle_fader_button(u32 number, u32 value) {
    if (value) fader_button_press(number);
    else fader_button_release(number);
}
bool keys_fader_temp() {
    return keys_fader_button && fader_hold.mode && fader_hold_valid();
}
void keys_fader_button_press(u32 number) {
    if (keys_fader_button || !keys_column8_active()) return;
    const u32 mode = fader_mode_for_cc(number);
    if (!mode) return;
    // Opening a Keys fader view closes a latched or held launch overlay, the
    // same rule as the Launchpad extension and emulator.
    keys_launch_latched = 0;
    keys_launch_down = 0;
    keys_launch_press_us = 0;
    keys_fader_button = static_cast<u8>(number);
    keys_fader_before = static_cast<u8>(keys_column8());
    keys_fader_press_us = clock_us;
    begin_fader_hold(mode);
    if (!fader_hold.mode) {
        keys_fader_button = 0;
        keys_fader_before = 0;
        keys_fader_press_us = 0;
    }
}
void keys_fader_button_release(u32 number) {
    if (keys_fader_button != number) return;
    const bool had_hold = fader_hold.mode != 0;
    const bool changed = had_hold && fader_hold.changed;
    const bool held = button_release_held(clock_us, keys_fader_press_us);
    const u32 before = keys_fader_before;
    restore_fader_hold();
    if (had_hold && !changed && !held) {
        const u32 target = keys_column8_view_for_cc(number);
        keys_column8_page = static_cast<u8>(before == target ? kKeysColumn8Blank : target);
    } else {
        keys_column8_page = static_cast<u8>(before);
    }
    keys_fader_button = 0;
    keys_fader_before = 0;
    keys_fader_press_us = 0;
}
void keys_handle_fader_button(u32 number, u32 value) {
    if (value) keys_fader_button_press(number);
    else keys_fader_button_release(number);
}
void apply_keys_fader_pad(u32 row_up) {
    if (!keys_fader_button || !fader_hold.mode) return;
    if (!keys_column8_active() || current_track >= kKeysTracks) return;
    if (!fader_hold_valid()) return;
    if (row_up >= kPatternVolumeLevels) return;
    const i32 value = fader_hold.mode == kPatternSendModeVolume
        ? pattern_volume_level_word(row_up) : pattern_send_level_word(row_up);
    if (value != fader_hold.target[current_track]) fader_hold.changed = 1;
    fader_hold.target[current_track] = value;
    set_live_parameter(current_track, fader_parameter_index(fader_hold.mode), value);
}
void keys_column8_pad_press(u32 row_up) {
    if (keys_fader_button) {
        apply_keys_fader_pad(row_up);
        return;
    }
    keys_column8_press(7, row_up);
}
bool button_held_us(u32 now_us, u32 start_us) {
    if (!now_us || !start_us) return false;
    const u32 elapsed = now_us - start_us;
    return elapsed >= button_hold_us() && elapsed < 0x80000000u;
}
bool pattern_bar_view_active() {
    return pattern_cc::enabled() &&
           (current_mode == kModePatterns || current_mode == kModeScenes) &&
           (pattern_bar_latched || pattern_bar_down);
}
bool pattern_mute_view_active() {
    return pattern_cc::enabled() &&
           (current_mode == kModePatterns || current_mode == kModeScenes) &&
           (pattern_mute_latched || pattern_mute_down);
}
bool keys_pattern_launch_active() {
    return pattern_cc::enabled() && current_mode == kModeKeys &&
           keys_column8_active() && (keys_launch_latched || keys_launch_down);
}
// Launchpad Pro MK3 bottom-row Track Select buttons (CC 101..108). In the
// mute view they toggle the mute of the matching track in the current bank;
// in Keys mode they select that Keys track (Shift picks tracks 9..16).
void pro_track_select(u32 index) {
    if (index >= 8) return;
    if (pattern_mute_view_active() && current_bank < kTrackBanks) {
        const u32 track = current_bank * 8u + index;
        if (track < pattern_cc::kTracks) toggle_track_mute(track);
        return;
    }
    if (current_mode == kModeKeys)
        select_keys_track((shift_pad_held ? 8u : 0u) + index);
}
void pattern_bottom_pad(u32 column) {
    if (column >= 8) return;
    if (pattern_bar_view_active()) {
        const u32 active = active_pattern_value();
        if (!active) return;
        const u32 index = active - 1u;
        pattern_cc::queue_length(index / 16u, index % 16u, column + 1u);
        return;
    }
    if (pattern_mute_view_active() && current_bank < kTrackBanks) {
        const u32 track = current_bank * 8u + column;
        if (track < pattern_cc::kTracks) toggle_track_mute(track);
    }
}
// Right-column Performance pad: a quick tap opens and keeps Performance
// open; holding opens it only while held. A tap while already in Performance
// returns to the mode that opened it.
void performance_pad_button(u32 value) {
    if (current_mode == kModeSettings) return;
    if (value) {
        if (performance_down) return;
        if (current_mode == kModePerformance) {
            performance_press_in_perf = 1;
        } else {
            const u8 from = current_mode;
            set_mode(kModePerformance);
            performance_return_mode = from;
            performance_press_in_perf = 0;
        }
        performance_down = 1;
        performance_press_us = clock_us ? clock_us : 1u;
        return;
    }
    if (!performance_down) return;
    performance_down = 0;
    const bool held = button_held_us(clock_us, performance_press_us);
    const bool in_perf_press = performance_press_in_perf != 0;
    performance_press_in_perf = 0;
    performance_press_us = 0;
    if (current_mode != kModePerformance) return;
    if ((in_perf_press && !held) || (!in_perf_press && held)) {
        u8 back = performance_return_mode;
        if (back >= kModes || back == kModePerformance) back = kModePatterns;
        set_mode(back);
    }
}
// Right-column View pad: Pattern view toggles the bottom-row bar length view;
// Keys mode toggles the column 8 pattern launch overlay. Tap latches, hold is
// temporary. Opening it ends any fader page.
void right_view_pad_button(u32 value) {
    if (current_mode == kModePatterns || current_mode == kModeScenes) {
        if (value) {
            if (pattern_bar_down) return;
            end_fader_modes();
            pattern_mute_latched = 0;
            pattern_mute_down = 0;
            pattern_bar_down = 1;
            pattern_bar_press_us = clock_us ? clock_us : 1u;
        } else if (pattern_bar_down) {
            pattern_bar_down = 0;
            const bool held = button_held_us(clock_us, pattern_bar_press_us);
            pattern_bar_press_us = 0;
            if (!held) pattern_bar_latched ^= 1;
        }
        return;
    }
    if (current_mode != kModeKeys) return;
    sync_keys_track();
    if (!keys_column8_active()) return;
    if (value) {
        if (keys_launch_down) return;
        end_fader_modes();
        keys_launch_down = 1;
        keys_launch_press_us = clock_us ? clock_us : 1u;
    } else if (keys_launch_down) {
        keys_launch_down = 0;
        const bool held = button_held_us(clock_us, keys_launch_press_us);
        keys_launch_press_us = 0;
        if (!held) keys_launch_latched ^= 1;
    }
}
// Right-column Mute pad (Pattern view): tap latches or hold shows bottom-row
// track mute pads.
void pattern_mute_pad_button(u32 value) {
    if (current_mode != kModePatterns && current_mode != kModeScenes) return;
    if (value) {
        if (pattern_mute_down) return;
        end_fader_modes();
        pattern_bar_latched = 0;
        pattern_bar_down = 0;
        pattern_mute_down = 1;
        pattern_mute_press_us = clock_us ? clock_us : 1u;
    } else if (pattern_mute_down) {
        pattern_mute_down = 0;
        const bool held = button_held_us(clock_us, pattern_mute_press_us);
        pattern_mute_press_us = 0;
        if (!held) pattern_mute_latched ^= 1;
    }
}
// Right-column Mute pad (CC 59) in Keys mode: only the drum page uses it, as
// a held or tap-latched modifier that mutes drum pads. It is inert on the
// isomorphic instrument grid and in expanded view.
bool keys_mute_page_available() {
    return current_mode == kModeKeys && keys_column8_active() && drum_track();
}
bool keys_mute_active() {
    return keys_mute_page_available() && (keys_mute_down || keys_mute_latched);
}
void keys_mute_pad_button(u32 value) {
    if (!keys_mute_page_available()) return;
    if (value) {
        if (keys_mute_down) return;
        keys_mute_down = 1;
        keys_mute_press_us = clock_us ? clock_us : 1u;
    } else if (keys_mute_down) {
        keys_mute_down = 0;
        const bool held = button_held_us(clock_us, keys_mute_press_us);
        keys_mute_press_us = 0;
        if (!held) keys_mute_latched ^= 1;
    }
}
void shift_pad_button(u32 value) {
    shift_pad_held = value ? 1 : 0;
}
void scene_button_press() {
    scene_held = 1;
}
void scene_button_release() {
    scene_held = 0;
    if (scene_saved_during_hold) {
        scene_saved_during_hold = 0;
        if (current_mode == kModeScenes) set_mode(kModePatterns);
    }
}
// Session selects Pattern view on release; Performance is on the right-column
// Performance pad (CC 89).
void session_button_press() {
    session_down = 1;
}
void session_button_release() {
    if (!session_down) return;
    session_down = 0;
    set_mode(session_release_mode(current_mode));
}
// A pad press on a latched fader page persists the value; on a held button it
// changes every track column's live word only and is restored on release.
void apply_fader_pad(u32 column, u32 row_up) {
    if (current_bank >= kTrackBanks) return;
    const u32 track = current_bank * 8u + column;
    if (track >= pattern_cc::kTracks) return;
    if (fader_hold.mode) {
        if (!fader_hold_valid()) return;
        if (row_up >= kPatternVolumeLevels) return;
        const i32 value = fader_hold.mode == kPatternSendModeVolume
            ? pattern_volume_level_word(row_up) : pattern_send_level_word(row_up);
        if (value != fader_hold.target[track]) fader_hold.changed = 1;
        fader_hold.target[track] = value;
        set_live_parameter(track, fader_parameter_index(fader_hold.mode), value);
        return;
    }
    const u32 mode = fader_latch;
    if (!mode) return;
    u32 project;
    if (!loaded_project(project)) return;
    if (mode == kPatternSendModeVolume) {
        if (row_up >= kPatternVolumeLevels) return;
        set_stored_parameter(track, kPatternVolumeParam, pattern_volume_level_word(row_up));
        return;
    }
    if (!is_send_mode(mode)) return;
    set_stored_parameter(track, send_parameter_index(mode), pattern_send_level_word(row_up));
}
u32 send_fader_value(u32 track) {
    if (track >= pattern_cc::kTracks) return 0xffffffffu;
    if (fader_hold.mode) {
        if (!fader_hold_valid()) return 0xffffffffu;
        const i32 value = fader_hold.target[track];
        const u32 word = value < 0 ? 0u : static_cast<u32>(value);
        return fader_hold.mode == kPatternSendModeVolume ? pattern_volume_fader_row(word)
                                                         : pattern_send_fader_row(word);
    }
    const u32 mode = fader_latch;
    if (!mode) return 0xffffffffu;
    u32 project;
    if (!loaded_project(project)) return 0xffffffffu;
    const i32 value = track_parameter(track, fader_parameter_index(mode));
    const u32 word = value < 0 ? 0u : static_cast<u32>(value);
    return mode == kPatternSendModeVolume ? pattern_volume_fader_row(word)
                                          : pattern_send_fader_row(word);
}

u8 held_code(u32 note) { return static_cast<u8>(note + 1u); }
u32 held_mapped(u8 code) { return code ? static_cast<u32>(code) - 1u : 0xffffffffu; }
// True when any held pad maps to this pitch on this track. Used to pick a
// safe no-op release pitch that cannot collide with a physically held pad.
bool held_pitch_elsewhere(u32 pad, u32 track, u32 note) {
    for (u32 i = 0; i < kPads; ++i) {
        if (i == pad) continue;
        const u8 code = held[i];
        if (!code || held_mapped(code) != note) continue;
        if (held_track_for(i) == track) return true;
    }
    return false;
}
// True when another held pad on this track owns a sounding stock note for the
// same pitch. Suppressed duplicate pads do not own a note, so they never block
// a new press on the same pitch.
bool pitch_owned_elsewhere(u32 pad, u32 track, u32 note) {
    for (u32 i = 0; i < kPads; ++i) {
        if (i == pad || !held_owner[i]) continue;
        const u8 code = held[i];
        if (!code || held_mapped(code) != note) continue;
        if (held_track_for(i) == track) return true;
    }
    return false;
}
// A release that should do nothing still reaches stock's release handler. Use
// a pitch that is neither active nor held on the selected track so the stock
// note-off is a no-op; if every pitch is active, 0xff is never a stock note.
u32 safe_release_pitch() {
    for (u32 note = 128; note-- > 0;) {
        if (note_active(current_track, note)) continue;
        if (note_in_table(current_track, note)) continue;
        if (held_pitch_elsewhere(kPads, current_track, note)) continue;
        return note;
    }
    // Every pitch is active or held. Stay inside 0..127: 0xff would make
    // stock's gate-map clear touch the next track's byte.
    return 127u;
}
void suppress_release(u8* record) {
    record[1] = static_cast<u8>(safe_release_pitch());
    record[0x11] = static_cast<u8>(record[0x11] | 1u);
}
void silence_note(u8* record) {
    record[2] = 0;
    record[0x11] = static_cast<u8>(record[0x11] & 0xfe);
}
u32 suppress_note_on(u8* record, u32 pad) {
    // Velocity 0 sends stock down its release path; note_off recognises the
    // pad's pending marker and turns that synthetic release into a no-op.
    suppress_pending[pad] = 1;
    silence_note(record);
    return current_track;
}
}

bool held_on_track(u32 track, u32 note) {
    for (u32 i = 0; i < kPads; ++i) {
        if (!held_owner[i]) continue;
        const u8 code = held[i];
        if (!code || held_mapped(code) != note) continue;
        if (held_track_for(i) == track) return true;
    }
    return false;
}
// --- STUCK-NOTE PROBE -------------------------------------------------------
// Keys-mode stuck-note probe: writes user/keys_probe.txt and nothing else.
// This is a permanent diagnostic; keep this block and its probe:: calls.
#if defined(__bfin__)
namespace probe {
const u32 kFileOpen = 0x8fed0348, kFileWrite = 0x8fed0780, kFileClose = 0x8fed00ae;
const char kPath[] = "user/keys_probe.txt";
const u32 kPlaying = 0x860c9b39;
const u32 kRingSize = 64, kRingMask = 63, kBufferSize = 8192;
enum Kind { kNoteOn = 1, kNoteOff = 2, kBrain = 3, kMidiIn = 4, kUsbMidi = 5 };
struct Event {
    u8 kind, mode, selected, pad;
    u8 held_before, held_after, htr_before, htr_after;
    u8 in_status, in_note, in_vel, in_flags;
    u8 out_note, out_vel, out_flags, ret;
    u8 map_before, tbl_before, brain_held, flags10;
    u32 clock, seq;
};
struct NotePre {
    u8 mode, selected, pad, held_before, htr_before;
    u8 in_status, in_note, in_vel, in_flags;
};
volatile Event ring[kRingSize];
volatile u8 head, tail;
volatile u32 seq_no, dropped;
char text[kBufferSize];
u32 used, boot_us, last_snap_us, last_flush_us;
u8 last_mode = 0xff, last_sel = 0xff, last_play = 0xff, last_stock_sel = 0xff;
bool started, dirty;
struct Line {
    char b[360];
    u32 n;
    Line() : n(0) {}
    void ch(char c) { if (n + 1 < sizeof b) b[n++] = c; }
    void str(const char* s) { while (*s) ch(*s++); }
    void num(u32 v) {
        char d[10];
        u32 k = 0;
        if (!v) ch('0');
        else {
            while (v) { d[k++] = static_cast<char>('0' + v % 10u); v /= 10u; }
            while (k) ch(d[--k]);
        }
    }
    void hex(u32 v, u32 digits) {
        static const char digits_text[] = "0123456789abcdef";
        for (u32 i = digits; i--;) ch(digits_text[(v >> (4u * i)) & 15u]);
    }
    void key(const char* name) { ch(' '); str(name); ch('='); }
};
void append(const Line& l) {
    if (l.n + 1u > kBufferSize) return;
    if (used + l.n + 1u > kBufferSize) {
        // Rolling window: drop the oldest lines so the newest stay in RAM.
        const u32 target = kBufferSize / 2u;
        u32 drop = 0;
        while (drop < used && drop < target) {
            while (drop < used && text[drop] != '\n') ++drop;
            if (drop < used) ++drop;
        }
        if (drop == 0 || drop >= used) drop = used;
        for (u32 i = drop; i < used; ++i) text[i - drop] = text[i];
        used -= drop;
    }
    if (used + l.n + 1u > kBufferSize) return;
    for (u32 i = 0; i < l.n; ++i) text[used++] = l.b[i];
    text[used++] = '\n';
    dirty = true;
}
void label_ms(Line& l, u32 now) { l.key("ms"); l.num((now - boot_us) / 1000u); }
u32 playing_now() { return (byte(kPlaying) || byte(kPlaying + 1u)) ? 1u : 0u; }
void push(const Event& e) {
    const u8 h = head;
    const u8 next = static_cast<u8>((h + 1u) & kRingMask);
    if (next == tail) { ++dropped; return; }
    volatile Event& slot = ring[h];
    slot.kind = e.kind; slot.mode = e.mode; slot.selected = e.selected; slot.pad = e.pad;
    slot.held_before = e.held_before; slot.held_after = e.held_after;
    slot.htr_before = e.htr_before; slot.htr_after = e.htr_after;
    slot.in_status = e.in_status; slot.in_note = e.in_note;
    slot.in_vel = e.in_vel; slot.in_flags = e.in_flags;
    slot.out_note = e.out_note; slot.out_vel = e.out_vel; slot.out_flags = e.out_flags;
    slot.ret = e.ret; slot.map_before = e.map_before; slot.tbl_before = e.tbl_before;
    slot.brain_held = e.brain_held;
    slot.flags10 = e.flags10;
    slot.clock = clock_us;
    slot.seq = ++seq_no;
    head = next;
}
NotePre pre_note(const u8* record) {
    NotePre p = {};
    p.mode = current_mode;
    p.selected = current_track;
    p.pad = 0xff;
    p.htr_before = kCurrentTrackPad;
    if (!record) return p;
    p.in_status = record[0]; p.in_note = record[1];
    p.in_vel = record[2]; p.in_flags = record[0x11];
    u32 column, row_up;
    if ((p.in_status == 0x90 || p.in_status == 0x80) &&
        grid_cell(p.in_note, column, row_up)) {
        const u32 pad = pad_index(column, row_up);
        p.pad = static_cast<u8>(pad);
        p.held_before = held[pad];
        p.htr_before = held_track[pad];
    }
    return p;
}
void post_note(u8 kind, const NotePre& pre, const u8* record, u32 track) {
    if (!record || !pattern_cc::enabled()) return;
    const bool release = pre.in_status == 0x80 ||
        (pre.in_status == 0x90 && pre.in_vel == 0);
    if (kind == kNoteOn && pre.in_status != 0x90) return;
    if (kind == kNoteOff && !release) return;
    if (pre.mode != kModeKeys && pre.mode != kModePerformance && pre.pad == 0xff)
        return;
    Event e = {};
    e.kind = kind;
    e.mode = pre.mode; e.selected = pre.selected; e.pad = pre.pad;
    e.held_before = pre.held_before;
    e.htr_before = pre.htr_before;
    e.htr_after = kCurrentTrackPad;
    if (pre.pad < kPads) {
        e.held_after = held[pre.pad];
        e.htr_after = held_track[pre.pad];
    }
    e.in_status = pre.in_status; e.in_note = pre.in_note;
    e.in_vel = pre.in_vel; e.in_flags = pre.in_flags;
    e.out_note = record[1]; e.out_vel = record[2]; e.out_flags = record[0x11];
    e.ret = track < 16u ? static_cast<u8>(track) : 0xff;
    if (kind == kNoteOff && track < 16u) {
        e.map_before = note_active(track, record[1]) ? 1u : 0u;
        e.tbl_before = note_in_table(track, record[1]) ? 1u : 0u;
    }
    push(e);
}
Event current_event(u8 kind) {
    Event e = {};
    e.kind = kind;
    e.mode = current_mode;
    e.selected = current_track;
    e.pad = 0xff;
    e.htr_before = kCurrentTrackPad;
    e.htr_after = kCurrentTrackPad;
    return e;
}
void midi_in(const u8* record) {
    if (!record) return;
    Event e = current_event(kMidiIn);
    e.in_status = record[0];
    e.in_note = record[1];
    e.in_vel = record[2];
    e.flags10 = record[0x10];
    e.in_flags = record[0x11];
    u32 column, row_up;
    if ((e.in_status == 0x90 || e.in_status == 0x80) &&
        grid_cell(e.in_note, column, row_up))
        e.pad = static_cast<u8>(pad_index(column, row_up));
    push(e);
}
void usb_midi(const u8* request) {
    if (!request) return;
    const u32 base = reinterpret_cast<u32>(request);
    const u32 status = word(base + 0x10u);
    u32 actual = word(base + 0x18u);
    const u32 buffer = word(base + 0x2cu);
    if (actual > 64u) actual = 64u;
    if (status != 0u || !buffer || actual == 0u) {
        Event e = current_event(kUsbMidi);
        e.out_note = static_cast<u8>(status & 0xffu);
        e.out_vel = static_cast<u8>(actual);
        e.ret = 0xff;
        e.flags10 = 1;
        push(e);
        return;
    }
    const u8* data = reinterpret_cast<const u8*>(static_cast<u32>(buffer));
    const u32 packets = actual / 4u;
    for (u32 i = 0; i < packets; ++i) {
        Event e = current_event(kUsbMidi);
        e.in_status = data[i * 4u];
        e.in_note = data[i * 4u + 1u];
        e.in_vel = data[i * 4u + 2u];
        e.in_flags = data[i * 4u + 3u];
        e.out_vel = static_cast<u8>(actual);
        e.ret = static_cast<u8>(i);
        push(e);
    }
    if (actual % 4u) {
        Event e = current_event(kUsbMidi);
        e.out_vel = static_cast<u8>(actual);
        e.ret = 0xfe;
        e.flags10 = static_cast<u8>(actual % 4u);
        push(e);
    }
}
u32 brain_last_in[16], brain_last_out[16];
u8 brain_last_held[16], brain_valid[16];
void brain_event(u32 track, u32 note_in, u32 note_out) {
    if (track >= 16u) return;
    const u8 held_now = held_on_track(track, note_in) ? 1u : 0u;
    if (brain_valid[track] && brain_last_in[track] == note_in &&
        brain_last_out[track] == note_out && brain_last_held[track] == held_now) return;
    brain_valid[track] = 1;
    brain_last_in[track] = note_in; brain_last_out[track] = note_out;
    brain_last_held[track] = held_now;
    Event e = current_event(kBrain);
    e.in_note = note_in; e.out_note = note_out;
    e.ret = static_cast<u8>(track); e.brain_held = held_now;
    push(e);
}
void format_event(Line& l, const Event& e) {
    if (e.kind == kUsbMidi) {
        l.str("kp usb");
        label_ms(l, e.clock);
        l.key("s"); l.num(e.seq);
        l.key("len"); l.num(e.out_vel);
        if (e.ret == 0xff) {
            l.key("err"); l.hex(e.out_note, 2);
            return;
        }
        if (e.ret == 0xfe) {
            l.key("tail"); l.num(e.flags10);
            return;
        }
        l.key("i"); l.num(e.ret);
        l.key("b"); l.hex(e.in_status, 2); l.ch(' ');
        l.hex(e.in_note, 2); l.ch(' ');
        l.hex(e.in_vel, 2); l.ch(' ');
        l.hex(e.in_flags, 2);
        return;
    }
    if (e.kind == kMidiIn) {
        l.str("kp midi");
        label_ms(l, e.clock);
        l.key("s"); l.num(e.seq);
        l.key("m"); l.num(e.mode);
        l.key("sel"); l.num(e.selected);
        l.key("st"); l.hex(e.in_status, 2);
        l.key("d1"); l.num(e.in_note);
        l.key("d2"); l.num(e.in_vel);
        l.key("f10"); l.hex(e.flags10, 2);
        l.key("f11"); l.hex(e.in_flags, 2);
        l.key("pad");
        if (e.pad < kPads) {
            l.num(e.pad); l.ch('('); l.num(e.pad % 8u); l.ch(',');
            l.num(e.pad / 8u); l.ch(')');
        } else l.str("-");
        return;
    }
    l.str("kp ev ");
    if (e.kind == kNoteOn) l.str("on");
    else if (e.kind == kNoteOff) l.str("off");
    else l.str("brain");
    label_ms(l, e.clock);
    l.key("s"); l.num(e.seq);
    l.key("m"); l.num(e.mode);
    l.key("sel"); l.num(e.selected);
    if (e.kind == kBrain) {
        l.key("in"); l.num(e.in_note);
        l.key("out"); l.num(e.out_note);
        l.key("tr"); l.num(e.ret);
        l.key("held"); l.num(e.brain_held);
        return;
    }
    l.key("st"); l.hex(e.in_status, 2);
    l.key("in"); l.num(e.in_note);
    l.key("v"); l.num(e.in_vel);
    l.key("f"); l.hex(e.in_flags, 2);
    l.key("out"); l.num(e.out_note);
    l.key("ov"); l.num(e.out_vel);
    l.key("of"); l.hex(e.out_flags, 2);
    l.key("ret"); if (e.ret < 16u) l.num(e.ret); else l.str("?");
    l.key("pad");
    if (e.pad < kPads) {
        l.num(e.pad); l.ch('('); l.num(e.pad % 8u); l.ch(','); l.num(e.pad / 8u); l.ch(')');
    } else l.str("-");
    l.key("held");
    if (e.held_before) l.num(static_cast<u32>(e.held_before) - 1u); else l.str("-");
    l.ch('>');
    if (e.held_after) l.num(static_cast<u32>(e.held_after) - 1u); else l.str("-");
    l.key("htr");
    if (e.htr_before == kCurrentTrackPad) l.str("sel"); else l.num(e.htr_before);
    l.ch('>');
    if (e.htr_after == kCurrentTrackPad) l.str("sel"); else l.num(e.htr_after);
    if (e.kind == kNoteOff) {
        l.key("map"); l.num(e.map_before);
        l.key("tbl"); l.num(e.tbl_before);
    }
}
u32 map_count(u32 track) {
    if (track >= kKeysTracks) return 0;
    u32 count = 0;
    for (u32 note = 0; note < 128u; ++note)
        if (note_active(track, note)) ++count;
    return count;
}
u32 table_count(u32 track, u32 all_count) {
    u32 count = 0;
    for (u32 i = 0; i < all_count; ++i) {
        const u32 entry = kNoteTable + i * kNoteTableBytes;
        if (byte(entry + 0xcu) == track && byte(entry + 0xdu) < 128u) ++count;
    }
    return count;
}
void snapshot(u32 now) {
    Line l;
    l.str("kp snap");
    label_ms(l, now);
    l.key("m"); l.num(current_mode);
    l.key("sel"); l.num(current_track);
    l.key("stockSel"); l.num(byte(0x840a0534));
    l.key("play"); l.num(playing_now());
    l.key("ptr"); l.hex(word(kProject), 8);
    l.key("gen"); l.hex(word(kProjectGeneration), 8);
    l.key("held");
    u32 held_count = 0;
    for (u32 i = 0; i < kPads; ++i) {
        if (!held[i]) continue;
        if (held_count < 6u) {
            l.ch(' '); l.num(i); l.ch(':'); l.num(held_track_for(i)); l.ch(':');
            l.num(held_mapped(held[i])); l.ch(':');
            l.num(held_owner[i] ? 1u : 0u);
        }
        ++held_count;
    }
    if (!held_count) l.ch('-');
    else if (held_count > 6u) { l.ch('+'); l.num(held_count); }
    const u32 sel = current_track;
    l.key("map");
    u32 selected_map = 0;
    if (sel < kKeysTracks) {
        for (u32 note = 0; note < 128u; ++note) {
            if (!note_active(sel, note)) continue;
            if (selected_map < 6u) { l.ch(' '); l.num(note); }
            ++selected_map;
        }
    }
    if (!selected_map) l.ch('-');
    else if (selected_map > 6u) { l.ch('+'); l.num(selected_map); }
    u32 all_count = word(kNoteTableCount);
    if (all_count > kNoteTableEntries) all_count = kNoteTableEntries;
    l.key("tbl");
    u32 selected_table = 0;
    if (sel < kKeysTracks) {
        for (u32 i = 0; i < all_count; ++i) {
            const u32 entry = kNoteTable + i * kNoteTableBytes;
            if (byte(entry + 0xcu) != sel || byte(entry + 0xdu) >= 128u) continue;
            if (selected_table < 6u) { l.ch(' '); l.num(byte(entry + 0xdu)); }
            ++selected_table;
        }
    }
    if (!selected_table) l.ch('-');
    else if (selected_table > 6u) { l.ch('+'); l.num(selected_table); }
    l.key("mapTr");
    bool any_map = false;
    for (u32 t = 0; t < kKeysTracks; ++t) {
        const u32 count = map_count(t);
        if (!count) continue;
        l.ch(' '); l.num(t); l.ch(':'); l.num(count);
        any_map = true;
    }
    if (!any_map) l.ch('-');
    l.key("tblTr");
    bool any_table = false;
    for (u32 t = 0; t < kKeysTracks; ++t) {
        const u32 count = table_count(t, all_count);
        if (!count) continue;
        l.ch(' '); l.num(t); l.ch(':'); l.num(count);
        any_table = true;
    }
    if (!any_table) l.ch('-');
    l.key("tblAll"); l.num(all_count);
    l.key("drop"); l.num(dropped);
    append(l);
}
bool state_active() {
    for (u32 i = 0; i < kPads; ++i) if (held[i]) return true;
    u32 all_count = word(kNoteTableCount);
    if (all_count > kNoteTableEntries) all_count = kNoteTableEntries;
    for (u32 t = 0; t < kKeysTracks; ++t)
        if (map_count(t) || table_count(t, all_count)) return true;
    return false;
}
void flush(u32 now, bool force) {
    if (!dirty || !used) return;
    const u32 since = now - last_flush_us;
    if (!force && since < 1000000u && since < 0x80000000u) return;
    void* file = stock<void*(const char*, const char*)>(kFileOpen)(kPath, "wb");
    if (!file) { last_flush_us = now; return; }
    stock<u32(const void*, u32, u32, void*)>(kFileWrite)(text, 1, used, file);
    stock<int(void*)>(kFileClose)(file);
    dirty = false;
    last_flush_us = now;
}
void tick(u32 now_us) {
    if (!started) {
        started = true;
        boot_us = now_us;
        last_snap_us = now_us;
        last_flush_us = now_us;
        last_mode = current_mode; last_sel = current_track;
        last_play = static_cast<u8>(playing_now());
        last_stock_sel = byte(0x840a0534);
        Line l;
        l.str("kp start v6");
        label_ms(l, now_us);
        l.key("m"); l.num(current_mode);
        l.key("sel"); l.num(current_track);
        l.key("play"); l.num(playing_now());
        l.key("ptr"); l.hex(word(kProject), 8);
        l.key("gen"); l.hex(word(kProjectGeneration), 8);
        append(l);
    }
    for (;;) {
        const u8 t = tail;
        if (t == head) break;
        volatile Event& slot = ring[t];
        Event e = {};
        e.kind = slot.kind; e.mode = slot.mode; e.selected = slot.selected; e.pad = slot.pad;
        e.held_before = slot.held_before; e.held_after = slot.held_after;
        e.htr_before = slot.htr_before; e.htr_after = slot.htr_after;
        e.in_status = slot.in_status; e.in_note = slot.in_note;
        e.in_vel = slot.in_vel; e.in_flags = slot.in_flags;
        e.out_note = slot.out_note; e.out_vel = slot.out_vel; e.out_flags = slot.out_flags;
        e.ret = slot.ret; e.map_before = slot.map_before; e.tbl_before = slot.tbl_before;
        e.brain_held = slot.brain_held; e.flags10 = slot.flags10;
        e.clock = slot.clock; e.seq = slot.seq;
        tail = static_cast<u8>((t + 1u) & kRingMask);
        Line l;
        format_event(l, e);
        append(l);
    }
    const u8 play = static_cast<u8>(playing_now());
    const u8 stock_sel = byte(0x840a0534);
    const bool changed = current_mode != last_mode || current_track != last_sel ||
        play != last_play || stock_sel != last_stock_sel;
    if (changed) {
        last_mode = current_mode; last_sel = current_track;
        last_play = play; last_stock_sel = stock_sel;
    }
    bool do_snapshot = changed;
    if (!do_snapshot && state_active()) {
        const u32 since = now_us - last_snap_us;
        if (since >= 1000000u && since < 0x80000000u) do_snapshot = true;
    }
    if (do_snapshot) {
        snapshot(now_us);
        last_snap_us = now_us;
    }
    flush(now_us, changed);
}
}
#endif

u32 keys_corner() {
    if (!keys_column8_active()) return kKeysCornerNone;
    return keys_corner_page_current();
}
u32 keys_mute() { return keys_mute_active() ? 1u : 0u; }
u32 keys_mute_available() { return keys_mute_page_available() ? 1u : 0u; }
u32 pattern_bar_view() { return pattern_bar_view_active() ? 1u : 0u; }
u32 pattern_mute_view() { return pattern_mute_view_active() ? 1u : 0u; }
u32 keys_pattern_launch() { return keys_pattern_launch_active() ? 1u : 0u; }
u32 keys_pattern_launch_page() {
    if (!keys_pattern_launch_active()) return 0u;
    return keys_launch_page_for(current_track);
}
u32 pattern_remaining_ticks(u32 track) {
    return pattern_cc::pattern_remaining_ticks(track);
}
u32 pattern_remaining_us(u32 track) {
    const u32 ticks = pattern_cc::pattern_remaining_ticks(track);
    const u32 bpm = project_bpm_x10();
    if (!ticks || !bpm) return 0u;
    // ticks * 3125 fits u32 for an 8-bar pattern; / bpm then * 100 gives
    // microseconds without overflowing the 32-bit toolchain.
    return ((ticks * 3125u) / bpm) * 100u;
}
u32 keys_column8() {
    if (!keys_column8_active()) return kKeysColumn8None;
    if (keys_fader_temp()) return keys_column8_view_for_mode(fader_hold.mode);
    const u32 page = keys_column8_page;
    if (page == kKeysColumn8Velocity || page == kKeysColumn8Volume ||
        page == kKeysColumn8Send1 || page == kKeysColumn8Send2)
        return page;
    return kKeysColumn8Blank;
}
u32 pattern_create_shift() {
    if (!pattern_cc::enabled()) return 0;
    if (current_mode == kModePatterns) return shift_pad_held ? 1u : 0u;
    if (current_mode == kModeKeys && keys_pattern_launch_active())
        return shift_pad_held ? 1u : 0u;
    return 0;
}
u32 keys_column8_fader() {
    if (!keys_column8_active() || current_track >= kKeysTracks)
        return kKeysColumn8None;
    const u32 page = keys_column8();
    if (page == kKeysColumn8Velocity)
        return drum_track() ? drum_velocity_fader_row(drum_velocity_option)
                            : keys_velocity_level;
    u32 index;
    if (page == kKeysColumn8Volume) index = kPatternVolumeParam;
    else if (page == kKeysColumn8Send1) index = kPatternSend1Param;
    else if (page == kKeysColumn8Send2) index = kPatternSend2Param;
    else return kKeysColumn8None;
    i32 value = 0;
    if (keys_fader_temp()) {
        value = fader_hold.target[current_track];
    } else {
        u32 project;
        if (!loaded_project(project)) return kKeysColumn8None;
        value = track_parameter(current_track, index);
    }
    const u32 word = value < 0 ? 0u : static_cast<u32>(value);
    return page == kKeysColumn8Volume ? pattern_volume_fader_row(word)
                                      : pattern_send_fader_row(word);
}

u32 brain_note(u32 track, u32 note, const void* flags) {
    // Stock's Brain map (8d58c250) snaps live notes to the Brain scale. Drum
    // tracks play non-tonal sample notes, and Launchpad-held notes must keep
    // their mapped pitch so the release always matches: both stay unchanged.
    u32 result;
    if (pattern_cc::enabled()) {
        // Track 9 row 4 selects which of tracks 1..8 Brain controls.
        if (track < kSnapshotFilterTracks &&
            !(brain_track_mask & static_cast<u8>(1u << track)))
            result = note & 0xffu;
        else if (track < pattern_cc::kTracks && held_on_track(track, note)) result = note & 0xffu;
        else if (track < pattern_cc::kTracks &&
                 stock<u32(u32)>(0x8d5b79f0)(stock<u32(u32)>(0x8d58781c)(track)) != 0)
            result = note & 0xffu;
        else result = stock<u32(u32, u32, const void*)>(0x8d58c250)(track, note, flags);
    } else {
        result = stock<u32(u32, u32, const void*)>(0x8d58c250)(track, note, flags);
    }
#if defined(__bfin__)
    probe::brain_event(track, note, result);
#endif
    return result;
}

void release_scene_pad_hold(u32 pad) {
    if (scene_pad_hold_pad != pad) return;
    const u32 scene = scene_pad_held;
    scene_pad_held = 0xff;
    scene_pad_hold_pad = 0xff;
    u32 project;
    if (!scene_pad_appended && !(scene_mod_held & kSceneModifierLabel) &&
        scene < kSceneUiScenes && loaded_project(project) &&
        scene_used(project, scene))
        pattern_cc::queue_scene(scene);
    scene_pad_appended = 0;
}
void release_hybrid_pad(u32 pad, u32 column, u32 row_up) {
    bool bend_up = false;
    if (!drum_track() && keys_page_layout && hybrid_bend_cell(column, row_up, bend_up)) {
        if (bend_up) keys_bend_up = 0;
        else keys_bend_down = 0;
    }
    snapshot_modulator_release(static_cast<u8>(pad));
    release_snapshot_press(static_cast<u8>(pad));
}
// The mode handlers are separate noinline functions so GCC does not reorder
// one large note handler into a short conditional jump over 1 KiB, which
// bfin-elf-as rejects (pcrel too far). Keep them separate and noinline.
static __attribute__((noinline)) u32 note_on_release(u8* record, u32 column,
                                                     u32 row_up, u32 pad) {
    // A Launchpad release (note on, velocity 0): stock takes its release
    // path and calls the note-off handler, which maps the held note back.
    release_seq_step(static_cast<u8>(pad));
    if (current_mode == kModeKeys) release_hybrid_pad(pad, column, row_up);
    release_scene_label(pad);
    release_clear_hold(pad);
    release_undo_hold(pad);
    release_double_press(static_cast<u8>(pad));
    release_bar_hold(static_cast<u8>(pad));
    if (settings_custom_cell(column, row_up)) custom_edit_held = 0;
    release_custom_slot_press(pad);
    release_scene_delete_press(pad);
    restore_perf_send_hold(pad);
    release_delete_hold(pad);
    if (pattern_copy_active && pad == pattern_copy_pad) {
        pattern_copy_active = 0;
        pattern_copy_pad = kNoPad;
        pattern_copy_track = 0;
        pattern_copy_source = 0;
    }
    if (suppress_pending[pad]) suppress_pending[pad] = 0;
    record[0x11] = static_cast<u8>(record[0x11] & 0xfe);
    return current_track;
}
static __attribute__((noinline)) u32 note_on_performance(u8* record, u32 column,
                                                         u32 row_up, u32 pad) {
    u32 note = 0;
    i32 send_word = 0;
    if (performance_cell(column, row_up, note)) {
        if (held[pad]) return suppress_note_on(record, pad);
        held[pad] = held_code(note);
        held_track[pad] = static_cast<u8>(kPunchInTrack);
        held_owner[pad] = 1;
        record[1] = static_cast<u8>(note);
        return kPunchInTrack;
    }
    if (performance_tape_cell(column, row_up, note)) {
        if (held[pad]) return suppress_note_on(record, pad);
        held[pad] = held_code(note);
        held_track[pad] = static_cast<u8>(kTapeTrack);
        held_owner[pad] = 1;
        record[1] = static_cast<u8>(note);
        // The Pro's velocity-sensitive pads play tape keys with live velocity.
        if (launchpad_pro)
            record[0x11] = static_cast<u8>(record[0x11] & 0xfe);
        return kTapeTrack;
    }
    if (performance_send_cell(column, row_up, send_word)) {
        if (perf_send_pad[pad]) return suppress_note_on(record, pad);
        u32 project;
        if (loaded_project(project)) {
            volatile PerfSendHold& hold = perf_send_hold[column];
            if (!hold.count1 && !hold.count2) {
                hold.project = project;
                hold.generation = word(kProjectGeneration);
                hold.saved1 = track_parameter(column, kPatternSend1Param);
                hold.saved2 = track_parameter(column, kPatternSend2Param);
            }
            perf_send_pad[pad] = 1;
            if (row_up == kPerformanceSendHighRow) {
                ++hold.count1;
                set_live_parameter(column, kPatternSend1Param, send_word);
            } else {
                ++hold.count2;
                set_live_parameter(column, kPatternSend2Param, send_word);
            }
        }
        return suppress_note_on(record, pad);
    }
    silence_note(record);
    return current_track;
}
// Tracks 9..16 custom Keys pages.
static __attribute__((noinline)) u32 note_on_custom_keys(u8* record, u32 column,
                                                         u32 row_up, u32 pad) {
    const u8 live_velocity = record[2];
    const u32 track = current_track;
    if (!custom_menu_track(track) && column == 7 && keys_pattern_launch_active()) {
        pattern_launch_row(track, row_up);
        return suppress_note_on(record, pad);
    }
    if (!custom_menu_track(track) && column == 7 && (keys_fader_temp() ||
                        keys_column8() != kKeysColumn8Blank)) {
        keys_column8_pad_press(row_up);
        return suppress_note_on(record, pad);
    }
    if (custom_menu_track(track) && row_up >= 6) {
        handle_custom_menu(column, row_up);
        return suppress_note_on(record, pad);
    }
    if (track == kCustomKeysFirstTrack) {
        // Track 9: Bars controls, Brain enable row, F keyboard and bends.
        if (handle_hybrid_controls(column, row_up))
            return suppress_note_on(record, pad);
        if (brain_track_cell(column, row_up)) {
            brain_track_mask ^= static_cast<u8>(1u << column);
            return suppress_note_on(record, pad);
        }
        u32 note = 0;
        bool black = false;
        if (!brain_keys_cell(column, row_up,
                             static_cast<i32>(key_octaves[track]), note, black))
            return suppress_note_on(record, pad);
        seq_last_note[track] = held_code(note);
        if (held[pad]) return suppress_note_on(record, pad);
        held[pad] = held_code(note);
        held_track[pad] = kCurrentTrackPad;
        held_owner[pad] = 0;
        if (pitch_owned_elsewhere(pad, track, note))
            return suppress_note_on(record, pad);
        held_owner[pad] = 1;
        record[1] = static_cast<u8>(note);
        if (launchpad_pro) {
            if (keys_column8() == kKeysColumn8Velocity)
                record[2] = keys_velocity_value(keys_velocity_level);
            else record[2] = live_velocity;
        } else {
            record[2] = keys_velocity_value(keys_velocity_level);
        }
        record[0x11] = static_cast<u8>(record[0x11] & 0xfe);
        return track;
    }
    if (track == kCustomKeysFirstTrack + 1u) {
        // Track 10: bottom three rows copy Performance mode's punch-in FX.
        u32 note = 0;
        if (!performance_cell(column, row_up, note))
            return suppress_note_on(record, pad);
        if (held[pad]) return suppress_note_on(record, pad);
        seq_last_note[track] = held_code(note);
        held[pad] = held_code(note);
        held_track[pad] = static_cast<u8>(kPunchInTrack);
        held_owner[pad] = 1;
        record[1] = static_cast<u8>(note);
        return kPunchInTrack;
    }
    if (track == kCustomKeysFirstTrack + 5u) {
        // Track 14: bottom three rows are the tape keys, rows 3..5 are the
        // three-step tape mix faders for tracks 1..8.
        u32 note = 0;
        if (custom_tape_key_cell(column, row_up, note)) {
            if (held[pad]) return suppress_note_on(record, pad);
            seq_last_note[track] = held_code(note);
            held[pad] = held_code(note);
            held_track[pad] = static_cast<u8>(kTapeTrack);
            held_owner[pad] = 1;
            record[1] = static_cast<u8>(note);
            if (launchpad_pro)
                record[0x11] = static_cast<u8>(record[0x11] & 0xfe);
            return kTapeTrack;
        }
        u32 step = 0;
        if (tape_mix_cell(column, row_up, step)) {
            u32 project;
            if (loaded_project(project))
                set_stored_parameter(column, kTapeMixParam,
                                     tape_mix_level_word(step));
        }
        return suppress_note_on(record, pad);
    }
    if (track == kCustomKeysFirstTrack + 6u || track == kCustomKeysFirstTrack + 7u) {
        // Tracks 15..16: bottom six rows are FX I / FX II send faders for the
        // eight tracks of the selected bank.
        u32 step = 0;
        if (fx_send_cell(column, row_up, step)) {
            u32 project;
            if (loaded_project(project)) {
                const u32 source = static_cast<u32>(fx_fader_bank) * 8u + column;
                if (source < pattern_cc::kTracks)
                    set_stored_parameter(source, fx_send_param(track),
                                         fx_send_level_word(step));
            }
        }
        return suppress_note_on(record, pad);
    }
    return suppress_note_on(record, pad);
}
static __attribute__((noinline)) u32 note_on_keys(u8* record, u32 column,
                                                  u32 row_up, u32 pad) {
    const u8 live_velocity = record[2];
    if (seq_page_active()) {
        press_seq_step(column, row_up);
        return suppress_note_on(record, pad);
    }
    if (double_armed_pad != 0xff && double_armed_pad != pad) {
        // Any other pad cancels an armed Double and does nothing else.
        clear_double_state();
        return suppress_note_on(record, pad);
    }
    if (double_press_pad != 0xff && double_press_pad != pad)
        clear_double_press();
    if (bar_hold_pad != 0xff && bar_hold_pad != pad) clear_bar_hold();
    if (consume_snapshot_delete(pad, column, row_up))
        return suppress_note_on(record, pad);
    u32 mapped, track = current_track;
    if (custom_keys_track(track))
        return note_on_custom_keys(record, column, row_up, pad);
    // Column 8 overlays (pattern launch and the mixer/send/velocity faders)
    // cover the two snapshot pads in column 8 while they are active.
    if (column == 7 && keys_pattern_launch_active()) {
        pattern_launch_row(current_track, row_up);
        return suppress_note_on(record, pad);
    }
    if (column == 7 && (keys_fader_temp() ||
                        keys_column8() != kKeysColumn8Blank)) {
        keys_column8_pad_press(row_up);
        return suppress_note_on(record, pad);
    }
    const bool drum = drum_track();
    if (drum) {
        if (handle_hybrid_controls(column, row_up))
            return suppress_note_on(record, pad);
        u32 velocity_level = 0;
        if (drum_velocity_cell(column, row_up, velocity_level)) {
            drum_velocity_option = static_cast<u8>(velocity_level);
            return suppress_note_on(record, pad);
        }
        // The right-column Mute modifier + drum pad mutes or restores
        // that pad's saved level.
        if (keys_mute_active()) {
            if (drum_cell(column, row_up, mapped) &&
                drum_note_has_sample(track, mapped))
                toggle_drum_mute(track, mapped);
            return suppress_note_on(record, pad);
        }
        if (!drum_cell(column, row_up, mapped) ||
            !drum_note_has_sample(track, mapped)) {
            return suppress_note_on(record, pad);
        }
        if (volume_muted(drum_note_level(track, mapped)))
            return suppress_note_on(record, pad);
        seq_last_note[track] = held_code(mapped);
    } else if (keys_page_layout) {
        if (handle_hybrid_controls(column, row_up))
            return suppress_note_on(record, pad);
        bool bend_up = false;
        if (hybrid_bend_cell(column, row_up, bend_up)) {
            if (bend_up) keys_bend_up = 1; else keys_bend_down = 1;
            return suppress_note_on(record, pad);
        }
        if (!hybrid_grid_cell(column, row_up))
            return suppress_note_on(record, pad);
        {
            u32 mask = 0;
            const u32 root = resolved_root(mask, current_track);
            mapped = key_note_mask(column, row_up, root, mask,
                                   static_cast<i32>(key_octaves[current_track]));
            if (mapped > 127u) return suppress_note_on(record, pad);
        }
    } else {
        u32 mask = 0;
        const u32 root = resolved_root(mask, current_track);
        mapped = key_note_mask(column, row_up, root, mask,
                               static_cast<i32>(key_octaves[current_track]));
        if (mapped > 127u) return suppress_note_on(record, pad);
    }
    seq_last_note[track] = held_code(mapped);
    if (held[pad]) return suppress_note_on(record, pad);
    held[pad] = held_code(mapped);
    held_track[pad] = kCurrentTrackPad;
    held_owner[pad] = 0;
    if (pitch_owned_elsewhere(pad, track, mapped))
        return suppress_note_on(record, pad);
    held_owner[pad] = 1;
    record[1] = static_cast<u8>(mapped);
    // Drum hits use the selected absolute velocity level from the five-pad
    // column 7 selector (top = maximum, bottom = very low) on both models.
    // Instrument notes: the Mini uses the fixed column 8 velocity level; the
    // Pro is velocity sensitive and uses live velocity unless the column 8
    // Velocity view is open. Clear the fixed-velocity flag so stock uses the
    // record velocity.
    if (drum) {
        record[2] = static_cast<u8>(drum_velocity_value(drum_velocity_option));
    } else if (launchpad_pro) {
        if (keys_column8() == kKeysColumn8Velocity)
            record[2] = keys_velocity_value(keys_velocity_level);
        else record[2] = live_velocity;
    } else {
        record[2] = keys_velocity_value(keys_velocity_level);
    }
    record[0x11] = static_cast<u8>(record[0x11] & 0xfe);
    return track;
}
static __attribute__((noinline)) u32 note_on_scenes(u8* record, u32 column,
                                                    u32 row_up, u32 pad) {
    suppress_pending[pad] = 1;
    silence_note(record);
    u32 project;
    if (!loaded_project(project)) return current_track;
    if ((scene_delete_press_pad != 0xff || scene_delete_pad != 0xff) &&
        !project_generation_matches(scene_delete_project,
                                    scene_delete_generation))
        clear_scene_delete();
    u32 slot = 0;
    const bool song_slot = song_slot_cell(column, row_up, slot);
    // Any Scene pad press resolves an armed or pending delete first: the
    // same pad confirms, any other pad cancels and does nothing else.
    if (scene_delete_press_pad != 0xff &&
        scene_delete_press_pad != static_cast<u8>(pad)) {
        clear_scene_delete();
        return current_track;
    }
    if (scene_delete_pad != 0xff) {
        if (song_slot) {
            if (scene_delete_kind == 2 && scene_delete_target == slot &&
                scene_delete_pad == static_cast<u8>(pad))
                song_remove_slot(project, slot);
        } else {
            const u32 scene = scene_for_pad_current(column, row_up);
            if (scene_delete_kind == 1 && scene < kSceneUiScenes &&
                scene_delete_target == scene &&
                scene_delete_pad == static_cast<u8>(pad) &&
                scene_used(project, scene))
                delete_scene_slot(project, scene);
        }
        clear_scene_delete();
        return current_track;
    }
    // Faders and the bottom-row bar length / mute views work in Scene
    // mode exactly as in Pattern view.
    if (fader_hold.mode || fader_latch) {
        apply_fader_pad(column, row_up);
        return current_track;
    }
    if ((pattern_bar_view_active() ||
         (pattern_mute_view_active() && launchpad_pro == 0)) && row_up == 0) {
        pattern_bottom_pad(column);
        return current_track;
    }
    // Label blocks play and edits. A tap cycles the scene colour on
    // release; a hold pulses every instance in the song half.
    if (scene_mod_held & kSceneModifierLabel) {
        u32 scene = kSceneUiScenes, entry = 0;
        if (song_slot) {
            if (song_entry_at(project, slot, entry) && entry < kSceneUiScenes)
                scene = entry;
        } else {
            scene = scene_for_pad_current(column, row_up);
            if (scene < kSceneUiScenes && !scene_used(project, scene))
                scene = kSceneUiScenes;
        }
        if (scene < kSceneUiScenes) start_scene_label(pad, scene);
        return current_track;
    }
    if (song_slot) {
        u32 entry = 0;
        const bool occupied = song_entry_at(project, slot, entry);
        if (shift_pad_held && occupied) {
            start_scene_delete_press(project, pad, 2, slot);
            return current_track;
        }
        if (scene_pad_held != 0xff) {
            if (scene_used(project, scene_pad_held) &&
                song_insert_scene(project, slot, scene_pad_held))
                scene_pad_appended = 1;
            return current_track;
        }
        if (occupied) pattern_cc::queue_song(slot);
        return current_track;
    }
    const u32 scene = scene_for_pad_current(column, row_up);
    if (scene >= kSceneUiScenes) return current_track;
    if (scene_held && !scene_used(project, scene)) {
        if (save_scene_slot(project, scene)) scene_saved_during_hold = 1;
    } else if (shift_pad_held && scene_used(project, scene)) {
        start_scene_delete_press(project, pad, 1, scene);
    } else {
        scene_pad_held = static_cast<u8>(scene);
        scene_pad_hold_pad = static_cast<u8>(pad);
        scene_pad_appended = 0;
    }
    return current_track;
}
static __attribute__((noinline)) u32 note_on_patterns(u8* record, u32 column,
                                                      u32 row_up, u32 pad) {
    suppress_pending[pad] = 1;
    silence_note(record);
    u32 project;
    if (!loaded_project(project)) return current_track;
    if (delete_hold_pad != kNoPad) {
        if (delete_hold_pad == pad) {
            confirm_delete_hold(pad);
            return current_track;
        }
        // Another pad cancels an armed pattern delete and does nothing else.
        if (delete_hold_armed) {
            clear_delete_hold();
            return current_track;
        }
        clear_delete_hold();
    }
    if (seq_page_active()) {
        press_seq_step(column, row_up);
        return current_track;
    }
    if (fader_hold.mode || fader_latch) {
        apply_fader_pad(column, row_up);
        return current_track;
    }
    if ((pattern_bar_view_active() ||
         (pattern_mute_view_active() && launchpad_pro == 0)) && row_up == 0) {
        pattern_bottom_pad(column);
        return current_track;
    }
    u32 track = 0, pattern = 0;
    if (!request_for_bank(record[1], current_page, current_bank, track, pattern))
        return current_track;
    const u32 count = pattern_cc::pattern_count(track);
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
    if (pattern_copy_active && pattern_copy_track == track &&
        pattern != pattern_copy_source) {
        const bool empty_target =
            (pattern == count && count < pattern_cc::kPatterns) ||
            (pattern < count && pattern_cc::pattern_empty(track, pattern));
        if (empty_target) {
            pattern_cc::queue_copy(track, pattern_copy_source, pattern);
            return current_track;
        }
    }
    if (pattern >= count) {
        // With the Shift pad held, only the next pattern pad (at the count)
        // is green and creates and launches the next pattern.
        if (shift_pad_held && pattern == count && count < pattern_cc::kPatterns) {
            pattern_cc::queue_create(track);
            set_active_pattern(track, count);
        }
        return current_track;
    }
    pattern_copy_active = 1;
    pattern_copy_track = static_cast<u8>(track);
    pattern_copy_source = static_cast<u8>(pattern);
    pattern_copy_pad = static_cast<u8>(pad);
    set_active_pattern(track, pattern);
    pattern_cc::control_change(pattern_cc::kFirstCc + track, pattern + 1);
    return current_track;
}
u32 note_on_impl(u8* record) {
    // Launch XY off: MIDI behaves as stock, except User settings mode stays
    // reachable so Launch XY can be turned on again.
    if (!record) return stock_channel(record);
    if (!pattern_cc::enabled() && current_mode != kModeSettings) return stock_channel(record);
    // The message record: status at +0, note at +1, velocity at +2, and the
    // note handler's flags at +0x11 (bit 0 uses velocity 0x7f whatever the
    // record holds). Only a channel 1 note on (0x90) can be a pad.
    if (record[0] != 0x90) return stock_channel(record);
    u32 column, row_up;
    if (!grid_cell(record[1], column, row_up)) return stock_channel(record);
    if (current_mode == kModeKeys) sync_keys_track();
    const u32 pad = pad_index(column, row_up);
    const u8 velocity = record[2];
    if (!velocity) return note_on_release(record, column, row_up, pad);
    if (current_mode == kModeSettings) {
        settings_pad(column, row_up);
        return suppress_note_on(record, pad);
    }
    if (current_mode == kModePerformance)
        return note_on_performance(record, column, row_up, pad);
    if (current_mode == kModeKeys)
        return note_on_keys(record, column, row_up, pad);
    if (current_mode == kModeScenes)
        return note_on_scenes(record, column, row_up, pad);
    return note_on_patterns(record, column, row_up, pad);
}

u32 note_off_impl(u8* record) {
    if (!record) return stock_channel(record);
    if (!pattern_cc::enabled() && current_mode != kModeSettings) return stock_channel(record);
    // Launchpad sends releases as note-on status 0x90 with velocity 0, and
    // stock's note-on handler passes that same record to the release handler.
    const bool release = record[0] == 0x80 || (record[0] == 0x90 && record[2] == 0);
    if (!release) return stock_channel(record);
    if (releasing_held) return releasing_track;
    u32 column, row_up;
    if (!grid_cell(record[1], column, row_up)) return stock_channel(record);
    const u32 pad = pad_index(column, row_up);
    if (current_mode == kModeKeys && !suppress_pending[pad])
        release_hybrid_pad(pad, column, row_up);
    if (current_mode == kModeScenes) {
        release_scene_pad_hold(pad);
        release_scene_label(pad);
    }
    if (suppress_pending[pad]) {
        // Synthetic release of a press that started no stock note.
        suppress_pending[pad] = 0;
        suppress_release(record);
        return current_track;
    }
    release_seq_step(static_cast<u8>(pad));
    release_delete_hold(pad);
    release_scene_delete_press(pad);
    release_clear_hold(pad);
    release_undo_hold(pad);
    release_double_press(static_cast<u8>(pad));
    release_bar_hold(static_cast<u8>(pad));
    if (settings_custom_cell(column, row_up)) custom_edit_held = 0;
    release_custom_slot_press(pad);
    if (current_mode == kModePerformance) restore_perf_send_hold(pad);
    if (current_mode == kModePatterns && pattern_copy_active &&
        pad == pattern_copy_pad) {
        pattern_copy_active = 0;
        pattern_copy_pad = kNoPad;
        pattern_copy_track = 0;
        pattern_copy_source = 0;
    }
    const u8 code = held[pad];
    if (!code) {
        // Not a held Keys pad in this table: a duplicate release copy or a pad
        // that started no note. Release nothing on stock.
        suppress_release(record);
        return current_track;
    }
    const u32 mapped = held_mapped(code);
    const u8 fixed_track = held_track[pad];
    const bool owner = held_owner[pad] != 0;
    held[pad] = 0;
    held_track[pad] = kCurrentTrackPad;
    held_owner[pad] = 0;
    record[1] = static_cast<u8>(mapped);
    if (!owner) {
        // This pad's note-on was suppressed because another pad owned the
        // pitch. Its release must not cut that note or a newer note.
        suppress_release(record);
        return current_track;
    }
    if (fixed_track != kCurrentTrackPad) {
        // Release a punch-in FX or tape key note on its fixed track.
        record[0x11] = static_cast<u8>(record[0x11] & 0xfe);
        return fixed_track;
    }
    if (current_mode == kModeKeys && arp_capture_release(current_track, mapped)) {
        suppress_release(record);
        return current_track;
    }
    // The pad that started the note always releases it, even if a suppressed
    // duplicate pad still maps to the same pitch (and its release is missing).
    // Keep the selected-track path so the stub sets P1 to 840a0534, as
    // stock's 8d58e2fa does for a track-routed record.
    record[0x11] = static_cast<u8>(record[0x11] | 1u);
    return current_track;
}

u32 note_off(u8* record) {
#if defined(__bfin__)
    const probe::NotePre pre = probe::pre_note(record);
#endif
    const u32 track = note_off_impl(record);
#if defined(__bfin__)
    probe::post_note(probe::kNoteOff, pre, record, track);
#endif
    return track;
}

u32 note_on(u8* record) {
#if defined(__bfin__)
    const probe::NotePre pre = probe::pre_note(record);
#endif
    const u32 track = note_on_impl(record);
#if defined(__bfin__)
    probe::post_note(probe::kNoteOn, pre, record, track);
#endif
    return track;
}

u32 page() { return current_page; }
u32 scene_page() { return scene_page_index; }
u32 scene_modifiers() { return scene_mod_held; }

void set_page(u32 value) {
    if (value < kPages) current_page = static_cast<u8>(value);
}

u32 track_bank() { return current_bank; }

void set_track_bank(u32 value) {
    if (value < kTrackBanks) current_bank = static_cast<u8>(value);
}

u32 mode() { return current_mode; }

void set_launchpad_pro(u32 enabled) {
    const u8 pro = enabled ? 1 : 0;
    if (launchpad_pro == pro) return;
    launchpad_pro = pro;
    clear_pro_key_queue();
    shift_pad_held = 0;
}

void set_mode(u32 value) {
    if (value >= kModes || value == current_mode) return;
    end_fader_modes();
    release_held_notes();
    clear_pattern_controls();
    current_mode = static_cast<u8>(value);
    keys_page_layout = 0;
    keys_track_manual = 0;
    keys_track_manual_stock = 0;
    if (current_mode == kModeKeys) {
        sync_keys_track();
        // Instrument tracks always enter on the hybrid keys page; expanded
        // view is reached only by pressing Keys again in Keys mode.
        apply_default_keys_layout();
    }
    clear_settings_queue();
}

u32 selected_track() {
    const u32 track = byte(0x840a0534);
    return track < pattern_cc::kTracks ? track : current_track;
}

u32 keys_track() {
    return current_track < kKeysTracks ? current_track : 0;
}

void sync_keys_track() {
    if (current_mode != kModeKeys) return;
    const u32 track = byte(0x840a0534);
    if (keys_track_manual) {
        // A new XY active track snaps Keys mode back to it and closes the
        // track selector.
        if (track < kKeysTracks && track != keys_track_manual_stock) {
            keys_track_manual = 0;
            keys_track_manual_stock = 0;
            if (right_mode == kRightModeTracks) clear_right_mode();
            if (track != current_track) set_selected_track(track);
        }
        return;
    }
    if (track < kKeysTracks && track != current_track)
        set_selected_track(track);
}

u32 keys_recording() { return live_recording() ? 1u : 0u; }

void release_held_notes() {
    u8 record[0x14] = {};
    record[0] = 0x80;
    releasing_held = true;
    for (u32 i = 0; i < kPads; ++i) {
        const u8 code = held[i];
        if (!code) continue;
        const u8 mapped = static_cast<u8>(held_mapped(code));
        const u8 fixed_track = held_track[i];
        const bool owner = held_owner[i] != 0;
        held[i] = 0;
        held_track[i] = kCurrentTrackPad;
        held_owner[i] = 0;
        if (!owner) continue;
        record[1] = mapped;
        record[0x11] = fixed_track == kCurrentTrackPad ? 1 : 0;
        releasing_track = fixed_track == kCurrentTrackPad ? current_track : fixed_track;
        stock<void(u8*)>(kNoteOffHandler)(record);
    }
    releasing_held = false;
}

void set_selected_track(u32 value) {
    if (value >= kKeysTracks) return;
    const bool changed = value != current_track;
    if (changed) {
        end_fader_modes();
        release_held_notes();
        clear_pad_holds();
        keys_column8_page = kKeysColumn8Blank;
        clear_snapshot_holds();
        clear_morph_state();
        clear_snapshot_transition();
        clear_right_views();
        clear_seq_step_hold();
        keys_corner_popup_pending = 0;
    }
    current_track = static_cast<u8>(value);
    // A newly selected instrument track starts on the hybrid keys page, not in
    // expanded view.
    if (changed) apply_default_keys_layout();
}

u32 active_pattern() { return active_pattern_value(); }

// Compatibility alias: early extensions asked for the held pattern. The
// active pattern is now always available without holding a pad.
u32 held_pattern() { return active_pattern_value(); }

u32 pattern_bars(u32 track, u32 pattern) {
    return pattern_cc::pattern_bars(track, pattern);
}
u32 pattern_playing_bar(u32 track) {
    return pattern_cc::pattern_playing_bar(track);
}
u32 playing() {
    return (byte(0x860c9b39u) || byte(0x860c9b39u + 1u)) ? 1u : 0u;
}
u32 current_pattern(u32 track) {
    const u32 value = track_pattern_value(track);
    return value ? (value - 1u) % 16u : 0xffffffffu;
}
u32 track_muted(u32 track) {
    u32 project, live;
    if (track >= pattern_cc::kTracks || !loaded_project(project) || !scene_live(project, live))
        return 0;
    return (byte(live + kFlagsOffset + track) & 0x02u) ? 1u : 0u;
}
u32 pattern_count(u32 track) { return pattern_cc::pattern_count(track); }
u32 pattern_has_notes(u32 track, u32 pattern) {
    if (track >= pattern_cc::kTracks || pattern >= pattern_cc::kPatterns)
        return 0;
    if (pattern >= pattern_cc::pattern_count(track)) return 0;
    return pattern_cc::pattern_empty(track, pattern) ? 0u : 1u;
}
u32 pattern_queued(u32 track) { return pattern_cc::queued(track); }
u32 send_mode() {
    if (!pattern_cc::enabled() ||
        (current_mode != kModePatterns && current_mode != kModeScenes))
        return kPatternSendModeOff;
    if (fader_hold.mode && fader_hold_valid()) return fader_hold.mode;
    return fader_latch;
}
u32 send_fader(u32 track) {
    if (!pattern_cc::enabled() ||
        (current_mode != kModePatterns && current_mode != kModeScenes))
        return 0xffffffffu;
    if (fader_hold.mode && !fader_hold_valid()) return 0xffffffffu;
    return send_fader_value(track);
}
void reset() { reset_launchpad_state(); }

// Kept for compatibility: pattern delete no longer uses a separate view. The
// armed pad pulses red in the normal Pattern view.
u32 pattern_delete_view() { return 0; }
u32 pattern_delete_hold() {
    if (delete_hold_pad == kNoPad || !delete_hold_armed) return 0;
    return static_cast<u32>(delete_hold_track) * 16u +
           static_cast<u32>(delete_hold_pattern) + 1u;
}
u32 pattern_length_hold() {
    // Pattern length moved to the Keys top-corner bar page; the right-column
    // bars are gone, so there is no armed right-column target to report.
    return 0;
}

u32 key_octave() {
    if (current_track >= kKeysTracks) return 0;
    return static_cast<u32>(static_cast<i32>(key_octaves[current_track]));
}

namespace {
struct KeyFrame {
    bool drum;
    bool hybrid;
    bool custom;
    u32 track;
    i32 octave;
    u32 root, mask, muted_mask;
    bool chromatic;
    bool brain_valid;
    u32 brain_root, brain_mask;
    bool seq_page;
    u8 seq_view, seq_bars, seq_playing_bar, seq_playing_step;
    u32 seq_bits[4], seq_length_bits[4];
};
void prepare_key_frame(KeyFrame& frame) {
    frame.track = current_track;
    frame.drum = drum_track();
    frame.custom = custom_keys_track(frame.track);
    frame.hybrid = !frame.drum && !frame.custom && keys_page_layout != 0;
    frame.octave = current_track < kKeysTracks
        ? static_cast<i32>(key_octaves[current_track]) : default_key_octave(frame.track);
    frame.root = frame.mask = frame.muted_mask = 0;
    frame.chromatic = false;
    frame.brain_valid = false;
    frame.brain_root = frame.brain_mask = 0;
    frame.seq_page = seq_page_active();
    frame.seq_view = static_cast<u8>(seq_page_view & 1u);
    frame.seq_bars = frame.seq_playing_bar = frame.seq_playing_step = 0;
    for (u32 i = 0; i < 4; ++i) {
        frame.seq_bits[i] = 0;
        frame.seq_length_bits[i] = 0;
    }
    if (frame.seq_page) {
        u32 active = 0;
        const u32 track = seq_target_track();
        const u32 pattern = seq_active_pattern(track, active);
        frame.track = track;
        if (pattern <= 15u) {
            const u32 bars = pattern_cc::pattern_bars(track, pattern);
            frame.seq_bars = static_cast<u8>(bars > 8u ? 8u : bars);
            seq_fill_step_bits(frame.seq_view, track, pattern, frame.seq_bits);
            seq_fill_length_bits(frame.seq_view, frame.seq_length_bits);
            const u32 playing = pattern_cc::pattern_playing_bar(track);
            if (playing) {
                frame.seq_playing_bar = static_cast<u8>(playing);
                frame.seq_playing_step =
                    static_cast<u8>(pattern_cc::pattern_playing_step(track));
            }
        }
        return;
    }
    if (!frame.drum) {
        const bool brain_on = brain_controls_track(frame.track);
        frame.root = resolved_root(frame.mask, frame.track);
        if (brain_on && !frame.mask) {
            // Brain has no resolved scale: use the saved root and show only the
            // root notes, leaving every chromatic pad dark.
            frame.chromatic = true;
            frame.brain_valid = true;
            frame.brain_root = frame.root;
            frame.brain_mask = 1u;
        } else {
            frame.chromatic = !brain_on &&
                pattern_cc::scale() == pattern_cc::kScaleChromatic;
            if (frame.chromatic) {
                u32 mode = 0;
                frame.brain_valid = brain_state(frame.brain_root, frame.brain_mask, mode);
            }
        }
        return;
    }
    for (u32 i = 0; i < kDrumNotes; ++i)
        if (frame.track < kKeysTracks &&
            volume_muted(drum_note_level(frame.track, kDrumFirstNote + i)))
            frame.muted_mask |= 1u << i;
}
// Tracks 14..16 top 2x8 menu state: Bars page (no Undo pad) and Snapshot page
// with the right group mapped to that track's level snapshot bank.
u32 custom_menu_state(const KeyFrame& frame, u32 column, u32 row_up) {
    if (row_up < 6) return 0;
    const u32 page = keys_corner_page_current();
    if (page == kKeysCornerBars) {
        if (hybrid_clear_notes_cell(column, row_up) ||
            hybrid_clear_params_cell(column, row_up)) {
            u32 state = 1u | kLedClear;
            if (clear_hold_pad == pad_index(column, row_up) && clear_hold_armed)
                state |= 4u;
            return state;
        }
        if (hybrid_double_cell(column, row_up)) {
            u32 state = 1u | kLedDouble;
            u32 active = track_pattern_value(frame.track);
            if (active) {
                const u32 index = active - 1u;
                const u32 bars = pattern_cc::pattern_bars(index / 16u, index % 16u);
                if (bars >= 1u && bars <= 4u) state |= 2u;
            }
            if (double_armed_pad == pad_index(column, row_up)) state |= 4u;
            return state;
        }
        u32 bar = 0;
        if (!hybrid_bar_cell(column, row_up, bar)) return 0;
        u32 active = track_pattern_value(frame.track);
        u32 bars = 0;
        if (active) {
            const u32 index = active - 1u;
            bars = pattern_cc::pattern_bars(index / 16u, index % 16u);
        }
        u32 state = 1u | kLedPatternBar;
        if (bars && bar <= bars) state |= 2u;
        if (bars && bar <= bars && pattern_cc::pattern_playing_bar(frame.track) == bar)
            state |= 4u;
        return state;
    }
    if (page == kKeysCornerSnapshot) {
        u32 bank = 0;
        if (hybrid_snapshot_modulator_cell(column, row_up, bank)) {
            bank = snapshot_cell_bank(bank, frame.track);
            if (frame.track >= snapshot_tracks(bank)) return 0;
            u32 state = 1u | kLedSnapshotTransition;
            if (bank == kSnapshotParameterBank) state |= 8u;
            if (snapshot_level_bank_ok(bank)) state |= opxy::pattern_notes::kLedSnapshotLevel;
            if (snapshot_modulator_pad[bank] != 0xff ||
                (snapshot_transition_active[bank] &&
                 snapshot_transition_track[bank] == frame.track))
                state |= 4u;
            return state;
        }
        u32 slot = 0;
        if (!hybrid_snapshot_cell(column, row_up, bank, slot)) return 0;
        bank = snapshot_cell_bank(bank, frame.track);
        u32 state = 0;
        snapshot_cell_state(bank, frame.track, slot, pad_index(column, row_up), state);
        return state;
    }
    return 0;
}
// Clear, arpeggiator and filter controls shared by hybrid instrument Keys mode
// and the drum page. The Clear pads work only on the Bars page; Undo works on
// every Keys subpage.
bool key_control_state(const KeyFrame& frame, u32 column, u32 row_up, u32& state) {
    const u32 page = keys_corner_page_current();
    // The red Undo pad is fixed at column 6 row_up 5 on every Keys subpage.
    if (hybrid_undo_cell(column, row_up)) {
        const bool pad = undo_hold_pad == pad_index(column, row_up);
        state = 1u | kLedUndo;
        if (undo_available(frame.track)) state |= 2u;
        if (pad && undo_hold_armed) state |= 4u;
        return true;
    }
    if (page == kKeysCornerBars) {
        if (hybrid_clear_notes_cell(column, row_up) || hybrid_clear_params_cell(column, row_up)) {
            state = 1u | kLedClear;
            if (clear_hold_pad == pad_index(column, row_up) && clear_hold_armed)
                state |= 4u;
            return true;
        }
        if (hybrid_double_cell(column, row_up)) {
            state = 1u | kLedDouble;
            u32 active = track_pattern_value(frame.track);
            if (active) {
                const u32 index = active - 1u;
                const u32 bars = pattern_cc::pattern_bars(index / 16u, index % 16u);
                if (bars >= 1u && bars <= 4u) state |= 2u;
            }
            if (double_armed_pad == pad_index(column, row_up)) state |= 4u;
            return true;
        }
        u32 bar = 0;
        if (!hybrid_bar_cell(column, row_up, bar)) return false;
        u32 active = track_pattern_value(frame.track);
        u32 bars = 0;
        if (active) {
            const u32 index = active - 1u;
            bars = pattern_cc::pattern_bars(index / 16u, index % 16u);
        }
        state = 1u | kLedPatternBar;
        if (bars && bar <= bars) state |= 2u;
        if (bars && bar <= bars && pattern_cc::pattern_playing_bar(frame.track) == bar)
            state |= 4u;
        return true;
    }
    if (page == kKeysCornerArp) {
        const bool on = arp_on(frame.track);
        if (hybrid_arp_toggle_cell(column, row_up)) {
            state = 1u | kLedArpToggle;
            if (on) state |= 2u;
            return true;
        }
        if (hybrid_arp_hold_cell(column, row_up)) {
            // kLedArpOption with bit 4 when the arp is on; bit 2 marks hold.
            state = 1u | kLedArpOption;
            if (on) {
                state |= 16u;
                if (arp_hold_on(frame.track)) state |= 2u;
            }
            return true;
        }
        ArpControl control = kArpRateDown;
        if (hybrid_arp_control_cell(column, row_up, control)) {
            state = 1u | kLedArpOption;
            if (on) state |= 2u | 16u;
            return true;
        }
        return false;
    }
    if (page == kKeysCornerSnapshot) {
        u32 bank = 0;
        if (hybrid_snapshot_modulator_cell(column, row_up, bank)) {
            bank = snapshot_cell_bank(bank, frame.track);
            if (bank >= kSnapshotBanks || frame.track >= snapshot_tracks(bank)) {
                state = 0;
                return true;
            }
            // Always bright in the bank colour: blue-green for the filter
            // modulator, yellow for the parameter modulator. Pulse while the
            // modulator is held or a transition runs on this track.
            state = 1u | kLedSnapshotTransition;
            if (bank == kSnapshotParameterBank) state |= 8u;
            if (snapshot_level_bank_ok(bank)) state |= opxy::pattern_notes::kLedSnapshotLevel;
            if (snapshot_modulator_pad[bank] != 0xff ||
                (snapshot_transition_active[bank] &&
                 snapshot_transition_track[bank] == frame.track))
                state |= 4u;
            return true;
        }
        u32 slot = 0;
        if (!hybrid_snapshot_cell(column, row_up, bank, slot)) return false;
        bank = snapshot_cell_bank(bank, frame.track);
        return snapshot_cell_state(bank, frame.track, slot,
                                   pad_index(column, row_up), state);
    }
    return false;
}
// Tracks 9..16 custom Keys pages (see the platform Geometry helpers).
u32 custom_key_state(const KeyFrame& frame, u32 column, u32 row_up) {
    const u32 track = frame.track;
    const u32 pad = pad_index(column, row_up);
    if (track == kCustomKeysFirstTrack) {
        u32 control_state = 0;
        if (key_control_state(frame, column, row_up, control_state))
            return control_state;
        if (brain_track_cell(column, row_up)) {
            u32 state = 1u | kLedBrainTrack;
            if (brain_track_mask & (1u << column)) state |= 2u;
            return state;
        }
        u32 note = 0;
        bool black = false;
        if (!brain_keys_cell(column, row_up,
                             static_cast<i32>(key_octaves[track]), note, black))
            return 0;
        u32 state = 1u | (black ? opxy::pattern_notes::kLedBlackKey
                               : opxy::pattern_notes::kLedWhiteKey);
        if (held[pad]) state |= 4u;
        if (note_active(track, note)) state |= 256u;
        return state;
    }
    if (track == kCustomKeysFirstTrack + 1u) {
        u32 note = 0;
        if (!performance_cell(column, row_up, note)) return 0;
        bool instrument = false;
        performance_pad_group(column, row_up, instrument);
        u32 state = 1u | 16u | (instrument ? 0u : kLedPerformancePercussion);
        if (held[pad]) state |= 4u;
        if (note_active(kPunchInTrack, note)) state |= 256u;
        return state;
    }
    if (track == kCustomKeysFirstTrack + 5u) {
        if (row_up >= 6) return custom_menu_state(frame, column, row_up);
        u32 note = 0;
        if (custom_tape_key_cell(column, row_up, note)) {
            u32 state = 1u | opxy::pattern_notes::kLedPerformanceTape;
            if (held[pad]) state |= 4u;
            if (note_active(kTapeTrack, note)) state |= 256u;
            return state;
        }
        u32 step = 0;
        if (tape_mix_cell(column, row_up, step)) {
            u32 project;
            if (!loaded_project(project)) return 0;
            i32 value = track_parameter(column, kTapeMixParam);
            const u32 row = value < 0 ? 0u
                : tape_mix_fader_row(static_cast<u32>(value));
            u32 state = 1u | kLedTapeMix;
            if (row == step) state |= 4u;
            if (row == 0 && step == 0) state |= 8u;
            else if (step < row) state |= 2u;
            return state;
        }
        return 0;
    }
    if (track == kCustomKeysFirstTrack + 6u || track == kCustomKeysFirstTrack + 7u) {
        if (row_up >= 6) return custom_menu_state(frame, column, row_up);
        u32 step = 0;
        if (fx_send_cell(column, row_up, step)) {
            u32 project;
            if (!loaded_project(project)) return 0;
            const u32 source = static_cast<u32>(fx_fader_bank) * 8u + column;
            if (source >= pattern_cc::kTracks) return 0;
            i32 value = track_parameter(source, fx_send_param(track));
            const u32 row = value < 0 ? 0u
                : fx_send_fader_row(static_cast<u32>(value));
            u32 state = 1u | kLedTapeMix;
            if (row == step) state |= 4u;
            if (row == 0 && step == 0) state |= 8u;
            else if (step < row) state |= 2u;
            return state;
        }
        return 0;
    }
    return 0;
}
u32 key_state_for(const KeyFrame& frame, u32 column, u32 row_up) {
    if (column >= 8 || row_up >= 8) return 0;
    const u32 pad = pad_index(column, row_up);
    if (frame.seq_page) {
        const u32 group = (7u - row_up) / 2u;
        const u32 bar = static_cast<u32>(frame.seq_view) * 4u + group + 1u;
        const u32 step = seq_page_step(column, row_up);
        if (bar > frame.seq_bars) return 0;
        u32 state = 1u | kLedSeqStep;
        if (frame.seq_bits[group] & (1u << step)) state |= 2u;
        if (frame.seq_length_bits[group] & (1u << step))
            state |= opxy::pattern_notes::kLedSeqLength;
        if (seq_hold_pad == pad && seq_hold_live()) state |= 4u;
        if (frame.seq_playing_bar == bar && frame.seq_playing_step == step)
            state |= kLedSeqPlaying;
        return state;
    }
    if (frame.custom) return custom_key_state(frame, column, row_up);
    if (frame.drum) {
        u32 control_state = 0;
        if (key_control_state(frame, column, row_up, control_state))
            return control_state;
        u32 velocity_level = 0;
        if (drum_velocity_cell(column, row_up, velocity_level)) {
            u32 state = 1u | kLedPitchBendUp;
            if (velocity_level == drum_velocity_option) state |= 4u;
            return state;
        }
        u32 note = 0;
        if (!drum_cell(column, row_up, note) ||
            !drum_note_has_sample(frame.track, note)) return 0;
        u32 state = 1u | 8u;
        if (held[pad]) state |= 4u;
        if (frame.muted_mask & (1u << (note - kDrumFirstNote))) state |= 32u;
        if (note_active(frame.track, note)) state |= 256u;
        return state;
    }
    if (frame.hybrid) {
        u32 control_state = 0;
        if (key_control_state(frame, column, row_up, control_state))
            return control_state;
        bool bend_up = false;
        if (hybrid_bend_cell(column, row_up, bend_up)) {
            u32 state = 1u | (bend_up ? kLedPitchBendUp : kLedPitchBendDown);
            if (bend_up ? keys_bend_up : keys_bend_down) state |= 4u;
            return state;
        }
        if (!hybrid_grid_cell(column, row_up)) return 0;
    }
    const u32 note = key_note_mask(column, row_up, frame.root, frame.mask, frame.octave);
    if (note > 127u) return 0;
    u32 state = 1u;
    const bool root = note % 12u == frame.root;
    if (root) state |= 2u;
    if (held[pad]) state |= 4u;
    if (note_active(frame.track, note)) state |= 256u;
    if (frame.chromatic && !root && frame.brain_valid &&
        !pitch_in_mask(note, frame.brain_root, frame.brain_mask))
        state |= kLedOutOfScale;
    return state;
}
}

u32 performance_state(u32 column, u32 row_up) {
    const u32 pad = pad_index(column, row_up);
    u32 note = 0;
    if (performance_cell(column, row_up, note)) {
        bool instrument = false;
        performance_pad_group(column, row_up, instrument);
        u32 state = 1u | 16u | (instrument ? 0u : kLedPerformancePercussion);
        if (held[pad]) state |= 4u;
        if (note_active(kPunchInTrack, note)) state |= 256u;
        return state;
    }
    if (performance_tape_cell(column, row_up, note)) {
        u32 state = 1u | opxy::pattern_notes::kLedPerformanceTape;
        if (held[pad]) state |= 4u;
        if (note_active(kTapeTrack, note)) state |= 256u;
        return state;
    }
    i32 word = 0;
    if (performance_send_cell(column, row_up, word)) {
        return 1u | 16u | (row_up == kPerformanceSendHighRow
                               ? opxy::pattern_notes::kLedPerformanceSendHigh
                               : opxy::pattern_notes::kLedPerformanceSendLow);
    }
    return 0;
}
u32 key_state(u32 column, u32 row_up) {
    if (current_mode == kModeScenes) return scene_pad_state(column, row_up);
    if (current_mode == kModeSettings) return settings_key_state(column, row_up);
    if (current_mode == kModePerformance) return performance_state(column, row_up);
    KeyFrame frame;
    prepare_key_frame(frame);
    return key_state_for(frame, column, row_up);
}

void key_states(u32* states) {
    if (!states) return;
    if (current_mode == kModeScenes) {
        u32 project;
        if (!loaded_project(project)) {
            for (u32 i = 0; i < kPads; ++i) states[i] = 0;
            return;
        }
        const u32 order = pattern_cc::scene_order();
        const u32 current = byte(project + kSceneByte);
        for (u32 row_up = 0; row_up < 8; ++row_up)
            for (u32 column = 0; column < 8; ++column)
                states[row_up * 8u + column] =
                    scene_pad_state_for(project, order, current, column, row_up);
        return;
    }
    if (current_mode == kModeSettings) {
        for (u32 row_up = 0; row_up < 8; ++row_up)
            for (u32 column = 0; column < 8; ++column)
                states[row_up * 8u + column] = settings_key_state(column, row_up);
        return;
    }
    if (current_mode == kModePerformance) {
        for (u32 row_up = 0; row_up < 8; ++row_up)
            for (u32 column = 0; column < 8; ++column)
                states[row_up * 8u + column] = performance_state(column, row_up);
        return;
    }
    KeyFrame frame;
    prepare_key_frame(frame);
    for (u32 row_up = 0; row_up < 8; ++row_up)
        for (u32 column = 0; column < 8; ++column)
            states[row_up * 8u + column] = key_state_for(frame, column, row_up);
}

void settings_poll(u32 now_us) {
    clock_us = now_us;
    flush_pro_keys();
    if (project_blob_pending) project_blob_apply();
    // A project reload cancels any pending or armed hold started in the old
    // project so stale pulses do not survive the switch.
    u32 hold_project;
    if (clear_hold_pad != kNoPad &&
        !project_generation_matches(clear_hold_project, clear_hold_generation))
        clear_clear_hold();
    if (undo_hold_pad != kNoPad &&
        !project_generation_matches(undo_hold_project, undo_hold_generation))
        clear_undo_hold();
    if (delete_hold_pad != kNoPad &&
        !project_generation_matches(delete_hold_project, delete_hold_generation))
        clear_delete_hold();
    if ((scene_delete_press_pad != 0xff || scene_delete_pad != 0xff) &&
        !project_generation_matches(scene_delete_project, scene_delete_generation))
        clear_scene_delete();
    if (!loaded_project(hold_project)) {
        if (snapshot_project || snapshot_generation)
            clear_snapshot_memory();
        if (scene_colour_project || scene_colour_generation) {
            clear_scene_colours();
            scene_colour_project = 0;
            scene_colour_generation = 0;
        }
    } else {
        const u32 generation = word(kProjectGeneration);
        if (hold_project != snapshot_project || generation != snapshot_generation) {
            clear_snapshot_memory();
            snapshot_project = hold_project;
            snapshot_generation = generation;
        }
        if (hold_project != scene_colour_project ||
            generation != scene_colour_generation) {
            clear_scene_edit();
            cancel_scene_label();
        }
        ensure_scene_colours(hold_project);
    }
    const u32 stock_track = byte(0x840a0534);
    if (stock_track < pattern_cc::kTracks) {
        if (stock_track != stock_track_seen) {
            stock_track_seen = static_cast<u8>(stock_track);
            active_pattern_valid = 0;
        }
    } else {
        stock_track_seen = 0xff;
    }
    sync_keys_track();
    // Keep stock's sequencer edit page inside the loop after any length
    // change (including changes made from the XY itself), following the bar
    // that actually plays on a current pattern.
    if (pattern_cc::enabled()) pattern_cc::repair_edit_pages();
    // Bars page: a bar pad held for the long press time sets the active
    // track's current pattern length right away.
    if (bar_hold_pad != 0xff) {
        const u32 active = track_pattern_value(current_track);
        if (current_mode != kModeKeys || !keys_column8_active() ||
            keys_corner_page_current() != kKeysCornerBars ||
            !active || active != bar_hold_active ||
            !project_generation_matches(bar_hold_project, bar_hold_generation)) {
            clear_bar_hold();
        } else if (now_us && hold_time_passed(now_us, bar_hold_us)) {
            const u32 index = active - 1u;
            pattern_cc::queue_length(index / 16u, index % 16u, bar_hold_bar);
            clear_bar_hold();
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
        if (!seq_page_active() || !loaded_project(project) ||
            project != seq_hold_project ||
            word(kProjectGeneration) != seq_hold_generation ||
            track != seq_target_track() ||
            seq_active_pattern(track, active) > 15u ||
            active != seq_hold_active) {
            clear_seq_step_hold();
        } else if (!seq_hold_long && now_us &&
                   hold_time_passed(now_us, seq_hold_press_us)) {
            seq_hold_long = 1;
        }
        if (seq_hold_pad != 0xff && !seq_hold_length && now_us &&
            seq_hold_press_us) {
            const u32 elapsed = now_us - seq_hold_press_us;
            if (elapsed >= 2u * button_hold_us() && elapsed < 0x80000000u)
                seq_hold_length = 1;
        }
    }
    seq_poll_notes();
    // Double: a long press arms the pad (pulsing red); a release before the
    // threshold cancels it. The armed pad stays until confirmed or cancelled.
    if (double_press_pad != 0xff) {
        const u32 active = track_pattern_value(current_track);
        if (current_mode != kModeKeys || !active || active != double_press_active ||
            !project_generation_matches(double_press_project, double_press_generation)) {
            clear_double_state();
        } else if (now_us && hold_time_passed(now_us, double_press_us)) {
            double_armed_pad = double_press_pad;
            double_armed_active = double_press_active;
            double_armed_project = double_press_project;
            double_armed_generation = double_press_generation;
            clear_double_press();
        }
    }
    if (double_armed_pad != 0xff) {
        const u32 active = track_pattern_value(current_track);
        if (current_mode != kModeKeys || !active || active != double_armed_active ||
            !project_generation_matches(double_armed_project, double_armed_generation))
            clear_double_state();
    }
    refresh_fader_hold();
#if defined(__bfin__)
    probe::tick(now_us);
#endif
    apply_keys_bend(now_us);
    refresh_snapshot_hold(now_us);
    refresh_snapshot_transition(now_us);
    if (current_mode == kModeSettings) refresh_custom_slot(now_us);
    if (current_mode == kModeScenes) {
        refresh_scene_label(now_us);
        // Shift + long press on a used scene or song slot arms its delete.
        if (scene_delete_press_pad != 0xff &&
            hold_time_passed(now_us, scene_delete_press_us)) {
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
    if (current_mode == kModePatterns && delete_hold_pad != kNoPad &&
        !delete_hold_armed && hold_time_passed(now_us, delete_hold_press_us))
        delete_hold_armed = 1;
    if (clear_hold_pad != kNoPad && !clear_hold_armed &&
        hold_time_passed(now_us, clear_hold_press_us))
        clear_hold_armed = 1;
    if (undo_hold_pad != kNoPad && !undo_hold_armed &&
        hold_time_passed(now_us, undo_hold_press_us))
        undo_hold_armed = 1;
    pattern_cc::ensure_settings();
    // Subpage name reminder popup when Left/Right changes the Keys top-corner
    // page (emitted through stock's popup so the XY screen shows it; names
    // match the top-corner pages exactly).
    if (keys_corner_popup_pending) {
        const u8 page = keys_corner_popup_page;
        keys_corner_popup_pending = 0;
        if (current_mode == kModeKeys && keys_column8_active()) {
            static const char* const page_names[3] = {
                "BAR", "ARP", "SNAPSHOT"
            };
            char text[32] = {};
            if (page < 3u) copy_text(text, page_names[page], sizeof(text));
            stock<void(const char*, u32, u32, u32)>(kPopup)(
                text, kPopupLine, 0, kPopupSeconds);
        }
    }
    if (current_mode != kModeSettings) {
        clear_settings_queue();
        return;
    }
    char text[48] = {};
    bool have_popup = false;
    for (u32 count = 0; count < kSettingsQueue; ++count) {
        if (current_mode != kModeSettings) {
            clear_settings_queue();
            return;
        }
        const u8 tail = settings_tail;
        if (tail == settings_head) break;
        const u8 packed = settings_queue[tail];
        settings_tail = static_cast<u8>((tail + 1u) % kSettingsQueue);
        const u8 action = packed >> 4;
        const u8 value = packed & 0x0fu;
        switch (action) {
            case kActionRoot:
                pattern_cc::set_root_note(value);
                popup_text(text, sizeof(text), "root note: ",
                           value < 12 ? kRootLabels[value] : nullptr);
                break;
            case kActionScale:
                if (value == pattern_cc::kScaleCustom && pattern_cc::brain()) {
                    u32 brain_root = 0, brain_mask = 0, brain_scale = 0;
                    if (brain_state(brain_root, brain_mask, brain_scale))
                        pattern_cc::set_custom_key(brain_root, brain_mask);
                    else
                        pattern_cc::set_scale(value);
                } else {
                    pattern_cc::set_scale(value);
                }
                popup_text(text, sizeof(text), "scale: ",
                           value < pattern_cc::kScaleChoices ? kScaleLabels[value] : nullptr);
                break;
            case kActionToggleNote: {
                if (value != 0) {
                    const u32 mask = pattern_cc::custom_mask();
                    const u32 next = (mask ^ (1u << value)) | 1u;
                    if (next != mask) pattern_cc::set_custom_mask(next);
                }
                continue;
            }
            case kActionSaveCustomSlot:
                if (value < pattern_cc::kCustomScaleSlots) {
                    pattern_cc::save_custom_scale_slot(value, pattern_cc::custom_mask());
                    copy_text(text, "custom scale: saved", sizeof(text));
                } else {
                    continue;
                }
                break;
            case kActionRecallCustomSlot: {
                const u32 mask = value < pattern_cc::kCustomScaleSlots
                    ? pattern_cc::custom_scale_slot(value) : 0u;
                if (!mask) continue;
                pattern_cc::set_custom_scale(mask);
                copy_text(text, "scale: custom", sizeof(text));
                break;
            }
            case kActionDeleteCustomSlot:
                if (value < pattern_cc::kCustomScaleSlots &&
                    pattern_cc::delete_custom_scale_slot(value))
                    copy_text(text, "custom scale: deleted", sizeof(text));
                else
                    continue;
                break;
            case kActionBrain:
                pattern_cc::set_brain(true);
                copy_text(text, "key/scale: brain", sizeof(text));
                break;
            case kActionQuant: {
                const u32 next = (pattern_cc::quantization() + 1u) % pattern_cc::kQuantizationChoices;
                pattern_cc::set_quantization(next);
                popup_text(text, sizeof(text), "launch quantization: ",
                           next < pattern_cc::kQuantizationChoices ? kQuantLabels[next] : nullptr);
                break;
            }
            case kActionSceneQuant: {
                const u32 next = (pattern_cc::scene_quantization() + 1u) % pattern_cc::kQuantizationChoices;
                pattern_cc::set_scene_quantization(next);
                popup_text(text, sizeof(text), "scene launch quantize: ",
                           next < pattern_cc::kQuantizationChoices ? kQuantLabels[next] : nullptr);
                break;
            }
            case kActionNewPatternLength: {
                const u32 next = (pattern_cc::new_pattern_length() % pattern_cc::kPatternBars) + 1u;
                pattern_cc::set_new_pattern_length(next);
                popup_text(text, sizeof(text), "new pattern length: ",
                           next >= 1u && next <= pattern_cc::kPatternBars
                               ? kLengthLabels[next - 1u] : nullptr);
                break;
            }
            case kActionSceneOrder: {
                const u32 next = pattern_cc::scene_order() ? 0u : 1u;
                pattern_cc::set_scene_order(next);
                copy_text(text, next ? "scenes: ascending" : "scenes: descending", sizeof(text));
                break;
            }
            case kActionLongPress: {
                const u32 next = (pattern_cc::long_press() + 1u) % pattern_cc::kLongPressChoices;
                pattern_cc::set_long_press(next);
                popup_text(text, sizeof(text), "long press: ",
                           next < pattern_cc::kLongPressChoices ? kLongPressLabels[next] : nullptr);
                break;
            }
            case kActionAutoCapture: {
                const bool next = !pattern_cc::auto_capture();
                pattern_cc::set_auto_capture(next);
                copy_text(text, next ? "auto capture: on" : "auto capture: off", sizeof(text));
                break;
            }
            case kActionTrack11Mode: {
                const u32 next = (pattern_cc::track11_mode() + 1u) % pattern_cc::kTrack11ModeChoices;
                pattern_cc::set_track11_mode(next);
                popup_text(text, sizeof(text), "Track 11: ", kTrack11Labels[next]);
                break;
            }
            default:
                continue;
        }
        have_popup = true;
    }
    if (have_popup)
        stock<void(const char*, u32, u32, u32)>(kPopup)(text, kPopupLine, 0, kPopupSeconds);
}

// Stock's USB-MIDI parser stops at the first packet with a non-zero cable
// nibble. The Launchpad sends a cable 1 duplicate after each cable 0 event, so
// a 16-byte transfer with two events loses the second event. Keep only cable 0
// packets and put a cable 1 sentinel after them so stock stops after the kept
// events.
void compact_usb_midi_packets(u8* data, u32 length) {
    if (!data || length < 4u || (length & 3u) != 0u) return;
    const u32 packets = length / 4u;
    u32 kept = 0;
    for (u32 i = 0; i < packets; ++i) {
        const u8* src = data + i * 4u;
        if ((src[0] >> 4) != 0u) continue;
        if (kept != i) {
            u8* dst = data + kept * 4u;
            dst[0] = src[0];
            dst[1] = src[1];
            dst[2] = src[2];
            dst[3] = src[3];
        }
        ++kept;
    }
    if (kept < packets) {
        u8* sentinel = data + kept * 4u;
        sentinel[0] = 0x19;
        sentinel[1] = 0;
        sentinel[2] = 0;
        sentinel[3] = 0;
    }
}

void filter_usb_midi_packets(u8* request) {
#if defined(__bfin__)
    if (!request) return;
    const u32 base = reinterpret_cast<u32>(request);
    if (word(base + 0x10u) != 0u) return;
    u32 actual = word(base + 0x18u);
    const u32 buffer = word(base + 0x2cu);
    if (!buffer || actual < 4u) return;
    if (actual > 64u) actual = 64u;
    compact_usb_midi_packets(
        reinterpret_cast<u8*>(static_cast<u32>(buffer)), actual);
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

u16 blob_u16_get(u32 offset) {
    return static_cast<u16>(project_blob_buf[offset] |
                            (static_cast<u16>(project_blob_buf[offset + 1]) << 8));
}
void blob_u16_put(u32 offset, u32 value) {
    project_blob_buf[offset] = static_cast<u8>(value & 0xffu);
    project_blob_buf[offset + 1] = static_cast<u8>((value >> 8) & 0xffu);
}
u32 blob_i32_get(u32 offset) {
    return static_cast<u32>(project_blob_buf[offset]) |
           (static_cast<u32>(project_blob_buf[offset + 1]) << 8) |
           (static_cast<u32>(project_blob_buf[offset + 2]) << 16) |
           (static_cast<u32>(project_blob_buf[offset + 3]) << 24);
}
void blob_i32_put(u32 offset, i32 value) {
    const u32 bits = static_cast<u32>(value < 0 ? 0 : value);
    project_blob_buf[offset] = static_cast<u8>(bits & 0xffu);
    project_blob_buf[offset + 1] = static_cast<u8>((bits >> 8) & 0xffu);
    project_blob_buf[offset + 2] = static_cast<u8>((bits >> 16) & 0xffu);
    project_blob_buf[offset + 3] = static_cast<u8>((bits >> 24) & 0xffu);
}
u32 project_blob_size() {
    u32 settings[pattern_cc::kProjectStateWords];
    const u32 count = pattern_cc::project_state(settings);
    project_blob_buf[0] = 'L';
    project_blob_buf[1] = 'X';
    project_blob_buf[2] = 1;
    if (count < pattern_cc::kProjectStateWords) return 0;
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
    blob_u16_put(15, settings[3]);
    for (u32 i = 0; i < pattern_cc::kCustomScaleSlots; ++i)
        blob_u16_put(17 + i * 2, settings[13 + i]);
    u32 offset = 31;
    for (u32 track = 0; track < kKeysTracks; ++track) {
        blob_u16_put(offset + track * 2, synth_snapshot_valid[track]);
        for (u32 slot = 0; slot < kSnapshotSlots; ++slot)
            for (u32 i = 0; i < kSnapshotSynthParams; ++i)
                blob_i32_put(offset + 32 + ((track * kSnapshotSlots + slot) * kSnapshotSynthParams + i) * 4,
                             synth_snapshot_value[track][slot][i]);
    }
    offset += 32 + kKeysTracks * kSnapshotSlots * kSnapshotSynthParams * 4;
    for (u32 track = 0; track < kSnapshotFilterTracks; ++track)
        blob_u16_put(offset + track * 2, filter_snapshot_valid[track]);
    offset += 16;
    for (u32 track = 0; track < kSnapshotFilterTracks; ++track)
        for (u32 slot = 0; slot < kSnapshotSlots; ++slot)
            project_blob_buf[offset++] = filter_snapshot_on[track][slot];
    for (u32 track = 0; track < kSnapshotFilterTracks; ++track)
        for (u32 slot = 0; slot < kSnapshotSlots; ++slot)
            project_blob_buf[offset++] = static_cast<u8>(filter_snapshot_type[track][slot]);
    for (u32 track = 0; track < kSnapshotFilterTracks; ++track)
        for (u32 slot = 0; slot < kSnapshotSlots; ++slot)
            for (u32 i = 0; i < kFilterParamCount; ++i)
                blob_i32_put(offset + ((track * kSnapshotSlots + slot) * kFilterParamCount + i) * 4,
                             filter_snapshot_value[track][slot][i]);
    offset += kSnapshotFilterTracks * kSnapshotSlots * kFilterParamCount * 4;
    const u32 level_banks = kSnapshotBanks - kSnapshotTapeBank;
    for (u32 bank = 0; bank < level_banks; ++bank)
        project_blob_buf[offset + bank] = level_snapshot_valid[bank];
    offset += level_banks;
    for (u32 bank = 0; bank < level_banks; ++bank)
        for (u32 slot = 0; slot < kSnapshotSlots; ++slot)
            for (u32 i = 0; i < kSnapshotLevels; ++i)
                blob_i32_put(offset + ((bank * kSnapshotSlots + slot) * kSnapshotLevels + i) * 4,
                             level_snapshot_value[bank][slot][i]);
    offset += level_banks * kSnapshotSlots * kSnapshotLevels * 4;
    project_blob_length = offset;
    return offset;
}
u32 project_blob_byte(u32 index) {
    return index < project_blob_length ? project_blob_buf[index] : 0u;
}
void project_blob_begin() { project_blob_length = 0; }
void project_blob_byte_in(u32 byte) {
    if (project_blob_length < kProjectBlobBytes)
        project_blob_buf[project_blob_length++] = static_cast<u8>(byte);
    else
        project_blob_length = kProjectBlobBytes + 1u;
}
u8 project_blob_valid() { return project_blob_length == kProjectBlobBytes &&
                                 project_blob_buf[0] == 'L' &&
                                 project_blob_buf[1] == 'X' &&
                                 project_blob_buf[2] == 1 ? 1u : 0u; }
bool project_blob_decode_apply(u32 project, u32 generation) {
    if (!project_blob_valid()) return false;
    u32 settings[pattern_cc::kProjectStateWords];
    for (u32 i = 0; i < pattern_cc::kProjectStateWords; ++i) settings[i] = 0;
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
    settings[3] = blob_u16_get(15);
    for (u32 i = 0; i < pattern_cc::kCustomScaleSlots; ++i)
        settings[13 + i] = blob_u16_get(17 + i * 2);
    if (!pattern_cc::valid_root(settings[0]) || !pattern_cc::valid_scale(settings[1]) ||
        settings[2] > 1u || !pattern_cc::valid_quantization(settings[4]) ||
        !pattern_cc::valid_quantization(settings[5]) || !pattern_cc::valid_pattern_bars(settings[6]) ||
        !pattern_cc::valid_scene_order(settings[7]) || !pattern_cc::valid_long_press(settings[8]) ||
        settings[9] > 1u || !pattern_cc::valid_track11_mode(settings[10]) ||
        settings[11] > 1u || settings[12] > 0x7fu || !(settings[3] & 1u))
        return false;
    clear_snapshot_memory();
    u32 offset = 31;
    for (u32 track = 0; track < kKeysTracks; ++track) {
        synth_snapshot_valid[track] = blob_u16_get(offset + track * 2) & 0x7fu;
        for (u32 slot = 0; slot < kSnapshotSlots; ++slot)
            for (u32 i = 0; i < kSnapshotSynthParams; ++i)
                synth_snapshot_value[track][slot][i] = static_cast<i32>(
                    blob_i32_get(offset + 32 + ((track * kSnapshotSlots + slot) * kSnapshotSynthParams + i) * 4));
    }
    offset += 32 + kKeysTracks * kSnapshotSlots * kSnapshotSynthParams * 4;
    for (u32 track = 0; track < kSnapshotFilterTracks; ++track)
        filter_snapshot_valid[track] = blob_u16_get(offset + track * 2) & 0x7fu;
    offset += 16;
    for (u32 track = 0; track < kSnapshotFilterTracks; ++track)
        for (u32 slot = 0; slot < kSnapshotSlots; ++slot)
            filter_snapshot_on[track][slot] = project_blob_buf[offset++] ? 1u : 0u;
    for (u32 track = 0; track < kSnapshotFilterTracks; ++track)
        for (u32 slot = 0; slot < kSnapshotSlots; ++slot) {
            u32 type = project_blob_buf[offset++];
            filter_snapshot_type[track][slot] = type <= 18u ? type : 0u;
        }
    for (u32 track = 0; track < kSnapshotFilterTracks; ++track)
        for (u32 slot = 0; slot < kSnapshotSlots; ++slot)
            for (u32 i = 0; i < kFilterParamCount; ++i)
                filter_snapshot_value[track][slot][i] = static_cast<i32>(
                    blob_i32_get(offset + ((track * kSnapshotSlots + slot) * kFilterParamCount + i) * 4));
    offset += kSnapshotFilterTracks * kSnapshotSlots * kFilterParamCount * 4;
    const u32 level_banks = kSnapshotBanks - kSnapshotTapeBank;
    for (u32 bank = 0; bank < level_banks; ++bank)
        level_snapshot_valid[bank] = project_blob_buf[offset + bank] & 0x7fu;
    offset += level_banks;
    for (u32 bank = 0; bank < level_banks; ++bank)
        for (u32 slot = 0; slot < kSnapshotSlots; ++slot)
            for (u32 i = 0; i < kSnapshotLevels; ++i)
                level_snapshot_value[bank][slot][i] = static_cast<i32>(
                    blob_i32_get(offset + ((bank * kSnapshotSlots + slot) * kSnapshotLevels + i) * 4));
    pattern_cc::project_set_state(settings);
    snapshot_project = project;
    snapshot_generation = generation;
    return true;
}
void project_blob_apply() {
    u32 project;
    if (!loaded_project(project)) {
        project_blob_pending = 1;
        return;
    }
    project_blob_decode_apply(project, word(kProjectGeneration));
    project_blob_pending = 0;
}

}}}

// 8d58e452, stock's note release handler: our hook replaces its call to the
// channel helper and returns the track/channel after mapping the pad note back.
opxy::u32 sdk_pattern_notes_note_off(opxy::u8* record) {
    return opxy::platform::pattern_notes::note_off(record);
}

// 8d58e4b6, stock's note-on hook: returns the channel/track to use.
opxy::u32 sdk_pattern_notes_note_on(opxy::u8* record) {
    return opxy::platform::pattern_notes::note_on(record);
}

// 8d579cfe, stock's MIDI-in callback: log every message before the status
// filter, dispatcher and note handlers.
void sdk_pattern_notes_midi_in(opxy::u8* record) {
#if defined(__bfin__)
    opxy::platform::pattern_notes::probe::midi_in(record);
#else
    (void)record;
#endif
}

// 8c06a5a0, stock's USB-MIDI bulk IN completion: log raw 4-byte USB-MIDI
// packets, then drop cable 1 duplicates before stock's parser sees them.
void sdk_pattern_notes_usb_midi(opxy::u8* request) {
#if defined(__bfin__)
    opxy::platform::pattern_notes::probe::usb_midi(request);
    opxy::platform::pattern_notes::filter_usb_midi_packets(request);
#else
    (void)request;
#endif
}

// 8d58ec90, stock's dispatcher call of its control-change handler (8d58e708):
// the record pointer is in R0. Launch XY consumes the mode buttons, arrows and
// right-column CCs so they do not also reach stock's parameter path. Other CCs
// pass through unchanged, including pattern_cc's CC 108 to 123.
void sdk_pattern_notes_control_change_hook(opxy::u8* record) {
    using namespace opxy::platform::pattern_notes;
    bool consumed = false;
    if (record && record[0] == 0xb0) {
        const opxy::u32 physical = record[1], value = record[2];
        const bool pro = launchpad_pro != 0;
        opxy::u32 number = pro
            ? pro_logical_cc(physical, current_mode,
                             right_mode != kRightModePrimary)
            : physical;
        const bool enabled = opxy::platform::pattern_cc::enabled();
        if (!enabled) {
            if (number == kUser) {
                consumed = true;
                if (value && current_mode != kModeSettings) set_mode(kModeSettings);
            } else if (pro && pro_button_cc(physical)) {
                consumed = true;
            }
        } else {
            // On the Pro, consume its physical buttons (including unused ones)
            // so stock never sees them; other CCs, such as pattern_cc's CC 109
            // to 123 from another controller, still pass through.
            consumed = pro ? pro_button_cc(physical) : launchpad_cc(number);
            if (pro && physical >= kProTrackSelectFirstCc &&
                physical <= kProTrackSelectLastCc) {
                consumed = true;
                if (value) pro_track_select(physical - kProTrackSelectFirstCc);
            } else if (pro && physical == kProPlayCc) {
                consumed = true;
                if (value) {
                    queue_pro_key(kStockKeyPlay, true);
                    queue_pro_key(kStockKeyPlay, false);
                }
            } else if (pro && physical == kProRecordCc) {
                consumed = true;
                queue_pro_key(kStockKeyRecord, value != 0);
            } else if (pro && number == kProVelocityViewLogical) {
                consumed = true;
                if (value && current_mode == kModeKeys && keys_column8_active()) {
                    end_fader_modes();
                    keys_launch_latched = 0;
                    keys_launch_down = 0;
                    keys_launch_press_us = 0;
                    keys_column8_page = keys_column8_page == kKeysColumn8Velocity
                        ? static_cast<opxy::u8>(kKeysColumn8Blank)
                        : static_cast<opxy::u8>(kKeysColumn8Velocity);
                }
            }
            if (value && (snapshot_delete_armed_pad != 0xff ||
                          snapshot_delete_press_pad != 0xff))
                clear_snapshot_delete();
            // Any top-row button press cancels an armed or pending Double and
            // a bars-page long press.
            if (value) {
                if (double_press_pad != 0xff || double_armed_pad != 0xff)
                    clear_double_state();
                clear_bar_hold();
            }
            // The Shift pad works in every mode: Pattern view, Keys mode,
            // Scene mode and User settings. On the Pro, physical CC 19 is the
            // inert Print button, so only physical CC 90 toggles Shift.
            if (number == kPatternShiftPadCc && (!pro || physical == kProShiftCc))
                shift_pad_button(value);
            // Alternative right-column modes (Shift + Left opens, Right arrow
            // closes) and the 64-step page (right-column pad CC 69).
            const bool alt_pad = right_column_cc(number) &&
                                 right_mode != kRightModePrimary;
            const bool alt_arrow = right_mode != kRightModePrimary &&
                (number == kArrowUp || number == kArrowDown ||
                 number == kArrowLeft || number == kArrowRight);
            const bool seq_open = seq_page_active();
            const bool seq_pad = number == kPatternSeqCc &&
                (current_mode == kModePatterns || current_mode == kModeKeys) &&
                right_mode == kRightModePrimary;
            const bool seq_arrow = seq_open &&
                (number == kArrowUp || number == kArrowDown ||
                 number == kArrowLeft || number == kArrowRight);
            const bool open_alt = value && number == kArrowLeft && shift_pad_held &&
                right_mode == kRightModePrimary &&
                (current_mode == kModePatterns || current_mode == kModeKeys);
            // A second Shift + Left while the Keys track selector is open
            // toggles between tracks 1..8 and tracks 9..16.
            const bool alt_page_toggle = value && number == kArrowLeft &&
                shift_pad_held && right_mode == kRightModeTracks &&
                current_mode == kModeKeys;
            const bool custom_cc = alt_pad || alt_arrow || open_alt ||
                                   alt_page_toggle || seq_pad || seq_arrow;
            if (alt_pad) {
                if (value) right_column_alt_press((kTrackTopCc - number) / kTrackStep);
            } else if (alt_page_toggle) {
                right_track_page = right_track_page ? 0u : 1u;
            } else if (alt_arrow) {
                if (value) right_alt_arrow(number);
            } else if (open_alt) {
                right_mode_open();
            } else if (seq_pad) {
                seq_page_button(value);
            } else if (seq_arrow) {
                if (value) seq_page_view_switch(number);
            }
            if (custom_cc) {
                if (current_mode == kModeKeys) sync_keys_track();
            } else {
            // Scene/Song mode: the third right-column button is the held
            // Label modifier; releasing it cancels the label press.
            if (current_mode == kModeScenes && scene_modifier_bit(number)) {
                const opxy::u32 bit = scene_modifier_bit(number);
                if (value) scene_mod_held = static_cast<opxy::u8>(scene_mod_held | bit);
                else scene_mod_held = static_cast<opxy::u8>(scene_mod_held & ~bit);
                if (bit == kSceneModifierLabel && !value) cancel_scene_label();
            }
            bool scene_save_chord = false;
            if (number == kScene) {
                if (value) scene_button_press(); else scene_button_release();
            }
            if (number == kSession) {
                if (value && scene_held) {
                    opxy::u32 project;
                    if (loaded_project(project) && save_scene_lowest(project))
                        scene_saved_during_hold = 1;
                    scene_save_chord = true;
                } else if (value) {
                    session_button_press();
                } else {
                    session_button_release();
                }
            }
            if (!scene_save_chord && number != kSession && value) {
                const opxy::u32 selected = mode_after(number, value, current_mode);
                if (selected != current_mode) {
                    set_mode(selected);
                } else if (current_mode == kModeKeys) {
                    sync_keys_track();
                    if (number == kKeys) {
                        if (hybrid_keys_layout()) {
                            end_fader_modes();
                            keys_page_layout = keys_page_layout ? 0 : 1;
                            keys_column8_page = kKeysColumn8Blank;
                            keys_corner_page = kKeysCornerBars;
                            clear_bar_hold();
                            clear_double_state();
                            clear_clear_hold();
                            clear_snapshot_holds();
                            clear_morph_state();
                            clear_snapshot_transition();
                            clear_right_views();
                            clear_seq_step_hold();
                            clear_seq_page();
                            clear_right_mode();
                            keys_corner_popup_pending = 0;
                            release_held_notes();
                            keys_bend_up = 0;
                            keys_bend_down = 0;
                            drum_velocity_option = kDrumVelocityDefaultLevel;
                        }
                    } else if (number == kArrowLeft || number == kArrowRight) {
                        const opxy::i32 direction = number == kArrowRight ? 1 : -1;
                        if (shift_pad_held && number == kArrowRight &&
                            keys_column8_active() && !custom_menu_track(current_track)) {
                            keys_column8_cycle(direction);
                        } else if (custom_menu_track(current_track)) {
                            keys_corner_page = static_cast<opxy::u8>(
                                custom_corner_step(keys_corner_page, direction));
                            keys_corner_popup_page = static_cast<opxy::u8>(
                                keys_corner_page == kKeysCornerSnapshot
                                    ? kKeysCornerSnapshot : kKeysCornerBars);
                            keys_corner_popup_pending = 1;
                            clear_bar_hold();
                            clear_clear_hold();
                            clear_snapshot_holds();
                            clear_morph_state();
                            clear_snapshot_transition();
                            clear_seq_step_hold();
                        } else if (keys_column8_active() &&
                               !custom_keys_track(current_track)) {
                            keys_corner_page = static_cast<opxy::u8>(
                                keys_corner_step(keys_corner_page, direction));
                            keys_corner_popup_page = keys_corner_page;
                            keys_corner_popup_pending = 1;
                            clear_bar_hold();
                            clear_clear_hold();
                            clear_snapshot_holds();
                            clear_morph_state();
                            clear_snapshot_transition();
                            clear_seq_step_hold();
                        }
                    } else if (number == kArrowUp || number == kArrowDown) {
                        if (custom_menu_track(current_track) && current_track >= kFxSendFirstTrack)
                            fx_fader_bank = number == kArrowUp ? 0u : 1u;
                        else if (current_track < kKeysTracks)
                            key_octaves[current_track] = static_cast<opxy::i8>(
                                octave_after(number, value, key_octaves[current_track]));
                    }
                } else if (current_mode == kModeScenes) {
                    if (number == kArrowLeft || number == kArrowRight) {
                        if (shift_pad_held) {
                            current_bank = static_cast<opxy::u8>(
                                bank_after(number, value, current_bank));
                        } else {
                            const opxy::i32 direction = number == kArrowRight ? 1 : -1;
                            scene_page_index = static_cast<opxy::u8>(
                                scene_page_step(scene_page_index, direction));
                        }
                    }
                } else if (current_mode == kModePatterns) {
                    current_bank = static_cast<opxy::u8>(bank_after(number, value, current_bank));
                    set_page(page_after(number, value, current_page));
                }
            }
            if (current_mode == kModeKeys) sync_keys_track();
            if (number == kPatternPerformanceCc) {
                if (current_mode != kModeSettings) performance_pad_button(value);
            } else if (number == kPatternViewCc) {
                right_view_pad_button(value);
            } else if (number == kPatternMuteCc) {
                if (current_mode == kModeKeys) keys_mute_pad_button(value);
                else pattern_mute_pad_button(value);
            }
            if (current_mode == kModePatterns || current_mode == kModeScenes ||
                current_mode == kModeKeys) {
                if (number == kPatternMixerCc || number == kPatternSend1Cc ||
                    number == kPatternSend2Cc) {
                    if (current_mode == kModeKeys) keys_handle_fader_button(number, value);
                    else handle_fader_button(number, value);
                } else if (number == kPatternShiftPadCc) {
                    // Handled above for every mode.
                }
                // The right-column top four buttons no longer set pattern
                // length; pattern length lives on the Keys bar page.
            }
            }
        }
    }
    if (!consumed) opxy::platform::stock<void(const void*)>(0x8d58e708)(record);
}

opxy::u32 sdk_pattern_notes_page() { return opxy::platform::pattern_notes::page(); }
opxy::u32 sdk_pattern_notes_scene_page() { return opxy::platform::pattern_notes::scene_page(); }
opxy::u32 sdk_pattern_notes_scene_modifiers() {
    return opxy::platform::pattern_notes::scene_modifiers();
}
void sdk_pattern_notes_set_page(opxy::u32 value) { opxy::platform::pattern_notes::set_page(value); }
opxy::u32 sdk_pattern_notes_track_bank() { return opxy::platform::pattern_notes::track_bank(); }
void sdk_pattern_notes_set_track_bank(opxy::u32 value) { opxy::platform::pattern_notes::set_track_bank(value); }
opxy::u32 sdk_pattern_notes_mode() { return opxy::platform::pattern_notes::mode(); }
void sdk_pattern_notes_set_mode(opxy::u32 value) { opxy::platform::pattern_notes::set_mode(value); }
void sdk_pattern_notes_set_launchpad_pro(opxy::u32 enabled) {
    opxy::platform::pattern_notes::set_launchpad_pro(enabled);
}
opxy::u32 sdk_pattern_notes_keys_column8() { return opxy::platform::pattern_notes::keys_column8(); }
opxy::u32 sdk_pattern_notes_keys_corner() { return opxy::platform::pattern_notes::keys_corner(); }
opxy::u32 sdk_pattern_notes_seq_page() {
    return opxy::platform::pattern_notes::seq_page_active() ? 1u : 0u;
}
opxy::u32 sdk_pattern_notes_seq_page_view() {
    return opxy::platform::pattern_notes::seq_page_view & 1u;
}
opxy::u32 sdk_pattern_notes_right_mode() {
    return opxy::platform::pattern_notes::right_mode;
}
opxy::u32 sdk_pattern_notes_right_track_page() {
    return opxy::platform::pattern_notes::right_track_page;
}
opxy::u32 sdk_pattern_notes_keys_mute() { return opxy::platform::pattern_notes::keys_mute(); }
opxy::u32 sdk_pattern_notes_keys_mute_available() {
    return opxy::platform::pattern_notes::keys_mute_available();
}
opxy::u32 sdk_pattern_notes_pattern_bar_view() {
    return opxy::platform::pattern_notes::pattern_bar_view();
}
opxy::u32 sdk_pattern_notes_pattern_mute_view() {
    return opxy::platform::pattern_notes::pattern_mute_view();
}
opxy::u32 sdk_pattern_notes_keys_pattern_launch() {
    return opxy::platform::pattern_notes::keys_pattern_launch();
}
opxy::u32 sdk_pattern_notes_keys_pattern_launch_page() {
    return opxy::platform::pattern_notes::keys_pattern_launch_page();
}
opxy::u32 sdk_pattern_notes_pattern_remaining_ticks(opxy::u32 track) {
    return opxy::platform::pattern_notes::pattern_remaining_ticks(track);
}
opxy::u32 sdk_pattern_notes_pattern_remaining_us(opxy::u32 track) {
    return opxy::platform::pattern_notes::pattern_remaining_us(track);
}
opxy::u32 sdk_pattern_notes_pattern_create_shift() {
    return opxy::platform::pattern_notes::pattern_create_shift();
}
opxy::u32 sdk_pattern_notes_keys_column8_fader() {
    return opxy::platform::pattern_notes::keys_column8_fader();
}
opxy::u32 sdk_pattern_notes_selected_track() { return opxy::platform::pattern_notes::selected_track(); }
opxy::u32 sdk_pattern_notes_keys_track() { return opxy::platform::pattern_notes::keys_track(); }
opxy::u32 sdk_pattern_notes_keys_recording() {
    return opxy::platform::pattern_notes::keys_recording();
}
opxy::u32 sdk_pattern_notes_active_pattern() { return opxy::platform::pattern_notes::active_pattern(); }
opxy::u32 sdk_pattern_notes_held_pattern() { return opxy::platform::pattern_notes::held_pattern(); }
opxy::u32 sdk_pattern_notes_send_mode() { return opxy::platform::pattern_notes::send_mode(); }
opxy::u32 sdk_pattern_notes_send_fader(opxy::u32 track) { return opxy::platform::pattern_notes::send_fader(track); }
opxy::u32 sdk_pattern_notes_pattern_bars(opxy::u32 track, opxy::u32 pattern) {
    return opxy::platform::pattern_notes::pattern_bars(track, pattern);
}
opxy::u32 sdk_pattern_notes_pattern_playing_bar(opxy::u32 track) {
    return opxy::platform::pattern_notes::pattern_playing_bar(track);
}
opxy::u32 sdk_pattern_notes_playing() { return opxy::platform::pattern_notes::playing(); }
opxy::u32 sdk_pattern_notes_current_pattern(opxy::u32 track) {
    return opxy::platform::pattern_notes::current_pattern(track);
}
opxy::u32 sdk_pattern_notes_track_muted(opxy::u32 track) {
    return opxy::platform::pattern_notes::track_muted(track);
}
opxy::u32 sdk_pattern_notes_pattern_count(opxy::u32 track) {
    return opxy::platform::pattern_notes::pattern_count(track);
}
opxy::u32 sdk_pattern_notes_pattern_has_notes(opxy::u32 track, opxy::u32 pattern) {
    return opxy::platform::pattern_notes::pattern_has_notes(track, pattern);
}
opxy::u32 sdk_pattern_notes_pattern_queued(opxy::u32 track) {
    return opxy::platform::pattern_notes::pattern_queued(track);
}
opxy::u32 sdk_pattern_notes_key_state(opxy::u32 column, opxy::u32 row_up) {
    return opxy::platform::pattern_notes::key_state(column, row_up);
}
void sdk_pattern_notes_key_states(opxy::u32* states) { opxy::platform::pattern_notes::key_states(states); }
opxy::u32 sdk_pattern_notes_enabled() { return opxy::platform::pattern_notes::enabled() ? 1u : 0u; }
opxy::u32 sdk_pattern_notes_brain_start(opxy::u32 track, opxy::u32 note, const void* flags) {
    return opxy::platform::pattern_notes::brain_note(track, note, flags);
}
opxy::u32 sdk_pattern_notes_brain_remap(opxy::u32 track, opxy::u32 note, const void* flags) {
    return opxy::platform::pattern_notes::brain_note(track, note, flags);
}
void sdk_pattern_notes_settings_poll(opxy::u32 now_us) { opxy::platform::pattern_notes::settings_poll(now_us); }
opxy::u32 sdk_pattern_notes_project_size() { return opxy::platform::pattern_notes::project_blob_size(); }
opxy::u32 sdk_pattern_notes_project_byte(opxy::u32 index) {
    return opxy::platform::pattern_notes::project_blob_byte(index);
}
void sdk_pattern_notes_project_begin() { opxy::platform::pattern_notes::project_blob_begin(); }
void sdk_pattern_notes_project_byte_in(opxy::u32 byte) {
    opxy::platform::pattern_notes::project_blob_byte_in(byte);
}
void sdk_pattern_notes_project_apply() { opxy::platform::pattern_notes::project_blob_apply(); }
void sdk_pattern_notes_reset() { opxy::platform::pattern_notes::reset(); }
opxy::u32 sdk_pattern_notes_pattern_delete_view() {
    return opxy::platform::pattern_notes::pattern_delete_view();
}
opxy::u32 sdk_pattern_notes_pattern_delete_hold() {
    return opxy::platform::pattern_notes::pattern_delete_hold();
}
opxy::u32 sdk_pattern_notes_pattern_length_hold() {
    return opxy::platform::pattern_notes::pattern_length_hold();
}
