#pragma once
#include "types.hpp"

namespace opxy { namespace player {
// A note player transforms the notes a track receives, live or sequenced,
// before they reach its instrument:
//   struct State { ... };
//   bool press(State& state, const Controls& controls, u32 note, u32 velocity, Plan& plan);
//   bool release(State& state, u32 note);
// press either takes the key and describes what sounds (possibly nothing),
// or returns false to let the instrument play it unchanged. Every tone of a
// plan is released together when its key is. release returns true for a key
// press took without sounding (a held control), so nothing else is released.
// Calls are serialized; State starts zeroed and holds no resources.
const u32 max_tones = 8;
const unsigned state_bytes = 2048;
const unsigned state_alignment = 4;

// A player step is stock's player clock (OS 1.2.1): the sequencer calls a
// player once per 8 of its 1920 ticks per quarter note, so there are 240
// steps per quarter note (60 per sixteenth), following the project tempo.
// Read from stock's code (Maestro's step interval and Arpeggio's rate table),
// not yet timed on a device.
const u32 steps_per_quarter = 240;

// Runs a clock of `ticks_per_quarter` ticks per quarter note (e.g. 96) on
// player steps: call it once per step; it returns how many of that clock's
// ticks fall on this step (at most ceil(ticks_per_quarter / 240)). `phase`
// is the clock's own state: zero puts its first tick on the current step.
// A 96-tick clock ticks on steps 0, 2, 5, 7, 10, ...: 2 ticks per 5 steps,
// each within half a step of its exact time and without drift.
inline u32 clock_ticks(u16& phase, u32 ticks_per_quarter) {
    u32 p = phase, n = 0;
    for (; p < ticks_per_quarter; p += steps_per_quarter) ++n;
    phase = static_cast<u16>(p - ticks_per_quarter);
    return n;
}

// Delay counts player steps from the key press, 0 sounding on the next step.
struct Tone {
    u8 pitch;
    u8 velocity;
    u16 delay;
};

// SDK 1.46, tonePitch: 1 in resources (docs/api.md#a-players-tone-pitch-sdk-146): offset[i]
// moves the sound of tones[i] by that many semitones, -tone_offset_most..tone_offset_most,
// while the instrument still takes the tone's pitch to choose what plays (a drum pad and its
// sample, a kit's key) and the tone is still released by its pitch. The SDK zeroes offset
// before each press and update, and keeps each tone's offset with it until it starts (an Add
// keeps a tone already in the chord, offset too). The member exists only for a player
// declaring tonePitch: the SDK compiles that player's own units with OPXY_PLAYER_TONE_PITCH
// and links the tone_pitch service. Every other player keeps its Plan and its code.
const i32 tone_offset_most = 48;
struct Plan {
    u32 count;
    Tone tones[max_tones];
#if OPXY_PLAYER_TONE_PITCH
    i8 offset[max_tones];
#endif
};

// Optional update(State&, const Controls&, Update&) yields changes to roots
// already sounding after a press or release, and before every player step.
// At most eight updates are drained per event/step, on the sequencer role.
// Replace retriggers the chord; Add preserves existing/queued tones
// and appends pitches not already present, up to max_tones. Updates never start
// a released root. Optional reset(State&) clears held inputs on stock reset or
// all-notes-off; without it the SDK zeroes State.
//
// SDK 1.38, each 0 or 1 in resources (docs/api.md#a-players-lifecycle-sdk-138):
// - controlUpdates: update() also drains at the sequencer tick after a control
//   it reads changes (value, shift_value, shift_turns, clicks, shift_presses, turns), and once after
//   the player is built, while stock does not step it (no chord record, not
//   running): no step is added and no tone moves. A stepped player drains
//   before its steps, as without the option.
// - lifecycle: all-notes-off also clears every chord record; building the
//   player on its track again this boot (from the player menu, or for a pattern)
//   restores State (and the shift row and clicks beside it) as its reset left
//   them; and an optional
//     bool running(const State&);
//   keeps stock stepping the player (update() before every step) without a
//   chord record, except from a reset or all-notes-off until the next press.
//   A press with no record restarts stock's clock as a stock press does.
//   From SDK 1.42, an optional
//     void step(State&);
//   in the State's namespace runs once per sequencer step while stock steps the
//   player, before update() and stock's playback, and not from a reset or
//   all-notes-off until the next press; running() keeps those steps coming
//   without a chord record. Presses, releases and control updates do not call
//   it. Any function of that exact form is called: a player's own helper named
//   step(State&) runs every step once the player targets 1.42. A 1.42 player
//   names nothing else step at namespace scope (another form, or another
//   namespace, would never be called), and one without lifecycle defines no
//   step: the SDK refuses both.
// - saveShift: a one-page player's shift row is its parameter words 4..7,
//   saved with the pattern; shift_value[k] is value[4 + k].
//
// SDK 1.41, projectState: 1 in resources, with lifecycle (docs/api.md#a-players-project-state-sdk-141):
// the player on each instrument track keeps its own bytes with the project. It defines
//   u32 save(const State&, u8* out, u32 capacity);
//   bool load(State&, const u8* in, u32 size);
// save writes at most `capacity` (project_state_bytes) bytes and returns how many it
// wrote, 0 for nothing; a larger answer says the state does not fit, and the track is
// saved without it (never cut short). After the project loads, the player built on that
// track gets them through load, on a zeroed State; false leaves State zeroed. save
// runs on a copy of State that no change of it overlapped; a track whose player
// stays inside a change throughout the save keeps the bytes it last saved or loaded
// (or none), never half-changed ones. SDK 1.44: a player declaring
// resources.projectStateBytes (1 to 4096) gets that as `capacity` instead, and up to
// that many bytes back; every other player keeps 1024.
const unsigned project_state_bytes = 1024;

// SDK 1.44, patternLoop: 1 in resources, with lifecycle (docs/api.md#a-players-pattern-loop-sdk-144):
// the player defines
//   void loop(State&, bool start);   or   void loop(State&);
// which the SDK calls on the sequencer before the first sequenced note of each new pass
// through the track's pattern and of each transport start (the first sequenced note since
// the song position went back), as it calls press: a pass or start without notes on the
// track is not seen. start is true for a transport start, false for a new pass. Notes played
// by hand never call it.
//
// SDK 1.44, runAfterReset: 1 in resources, with lifecycle and running(): stock's reset and
// all-notes-off (stopping, muting, switching the player off and on) do not stop it stepping;
// running() alone decides, while the player stays on in the track's pattern. Without it a
// player is stepped again only from its next press.
//
// SDK 1.44, globalState: 1 in resources, with projectState (docs/api.md#a-players-global-state-sdk-144):
// the player keeps device-wide bytes, one set for every track and project, in user storage.
// It defines
//   u32 save_global(const State&, u8* out, u32 capacity);
//   void load_global(State&, const u8* in, u32 size);
// save_global writes the device-wide part of State, at most `capacity` (global_state_bytes)
// bytes, and returns how many (a larger answer: it does not fit, and nothing is kept).
// load_global replaces the device-wide part of State with them, leaving the rest; size 0
// means none are stored yet (a first boot, or an unreadable file): the player's own
// defaults. The SDK calls load_global on the sequencer, as it calls press, whenever the
// stored bytes changed since the player last took them (after its build, at boot, after
// another track's edit), and save_global on the GUI on a copy of State, every few frames:
// bytes that differ from the stored ones, from a player that took the latest, become the
// stored ones and are written to user storage a second after the last change.
const unsigned global_state_bytes = 2048;

// SDK 1.44, projectStateBytes above 1024 (a big room): the player's own object holds the
// project service's buffers for it, in project_room_bytes(n) bytes: eight entries, the output
// and the kept copy being read, n rounded to 4 each, and eight staged kept copies of 44 bytes
// more each (player_project.cpp). Its units compile with OPXY_PLAYER_PROJECT_ROOM (n).
constexpr unsigned project_room_bytes(unsigned n) { return (8 + 2) * ((n + 3) & ~3u) + 8 * (44 + ((n + 3) & ~3u)); }

// SDK 1.44, stateExtraBytes: n in resources, with projectState (docs/api.md#extra-state): the SDK
// keeps n more bytes for the player on each instrument track, beside State, for what State cannot
// hold. state_extra(&state) gives them for that State: the live one's, a kept copy's (the same
// track's) or, for the SDK's copy save runs on, the copy's. They are not zeroed with State: keep in
// State whether they hold anything (a zeroed State then means they do not). The player's units
// compile with OPXY_PLAYER_STATE_EXTRA (n); on the device its adapter defines the function. On a
// host (its tests, its page preview) each State address has its own bytes, zeroed at first use
// (the last 64 addresses asked), and state_extra_copy gives a copy of a State the original's.
#if OPXY_PLAYER_STATE_EXTRA
const unsigned state_extra_bytes = OPXY_PLAYER_STATE_EXTRA;
#if defined(__bfin__)
// Declared in each of the player's units; only the adapter defines it (and a player may not use
// it), so neither may warn: unused, or never defined in the other units.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
__attribute__((unused)) static u8* state_extra(const void* state);
#pragma GCC diagnostic pop
#else
inline u8* state_extra(const void* state) {
    struct Entry {
        const void* at;
        alignas(4) u8 bytes[OPXY_PLAYER_STATE_EXTRA];
    };
    static Entry table[64];
    static unsigned next;
    for (Entry& e : table)
        if (e.at == state) return e.bytes;
    Entry& e = table[next++ % 64];
    e.at = state;
    __builtin_memset(e.bytes, 0, sizeof e.bytes);
    return e.bytes;
}
inline void state_extra_copy(const void* to, const void* from) {
    u8 bytes[OPXY_PLAYER_STATE_EXTRA];  // through a copy: asking for `to` may reuse `from`'s entry
    __builtin_memcpy(bytes, state_extra(from), sizeof bytes);
    __builtin_memcpy(state_extra(to), bytes, sizeof bytes);
}
#endif
#endif
enum UpdateMode { Replace, Add };
struct Update {
    u32 root;
    UpdateMode mode;
    Plan plan;
};

// The player page's four encoders, Q31 0..1. Declared enums with 2..255 choices
// move one choice per detent. Other mappings retain stock editing: encoder 1
// in 64 steps, encoder 2 in 4, encoder 3 continuously and encoder 4 off/on.
// A player whose press switches the page has four more, value[4..7], which
// edit continuously unless they are enums. Every mapping stops at its ends:
// for relative turns that never stop, read turns (SDK 1.44, below).
// lowest_key is the note the keyboard's lowest key (F) plays at the track's
// current octave, so note - lowest_key is a key's position: 0..11 the lower
// octave, 12..23 the upper. Sequenced notes keep the pitch they were recorded
// with, so their position follows the octave at playback.
// bpm_x10 is the audio clock's tempo word, in tenths of a BPM (1200 = 120
// BPM), or 0 outside 20..300 BPM; a step then lasts
// 600000000 / (bpm_x10 * steps_per_quarter) microseconds. Not checked under
// external MIDI sync or right after a tempo edit.
//
// SDK 1.16, from the GUI, which publishes them; a callback reads the latest:
// shift is 1 while Shift is held, else 0. It is refreshed once per GUI frame
// (so it lags by up to a frame), on every page, and says nothing about where
// a note came from: a sequenced note pressed while Shift is held sees 1 too.
// shift_value holds the shift row's controls ("shift" in definition.json:
// enums, one to four, or one to eight on a player whose press switches the
// page), each its choice's centre as value[] holds an enum's; 0 beyond the
// row. As on a synth, entry i sits under page i / 4, encoder i % 4: Shift and
// encoder k turn entry row + k, one choice per detent, where row is 0 on the
// first page and 4 on the second. shift_turns[row + k] sums the signed detents
// of every such Shift + turn (wrapping), for relative uses such as a jog or an
// undo; it counts only for a player with a shift row. clicks[k] counts
// (wrapping) clicks of encoder k on the player's page: a press released
// without a turn, without Shift, which the SDK did not take: a paged player's
// press switches its page (while that page is in place), so its clicks stay 0.
// Compare with a copy kept in State to see new ones. Shift values and counters live beside
// State: they start at the row's defaults and zero when the player is built
// (selected, or a project loads) and are not saved with the project (but see
// saveShift above).
// The members after lowest_key were appended: value[] and lowest_key keep
// their offsets (0 and 32).
//
// SDK 1.25, appended after clicks: instrument is the kind of instrument the
// player's track holds, as stock classifies it: DrumInstrument for its drum
// sampler, its drum synth or an SDK drum kit; OtherInstrument for anything
// else (a synth, the keyboard sampler, a sample engine, no instrument) and on
// a track outside the eight instrument tracks. Like shift it is published by
// the GUI once per frame and a callback reads the latest, so after the
// track's instrument changes, press, update and display see the new kind
// within a frame. The member exists only for a player declaring
// resources.trackInstrument (SDK 1.31 or later), or declaring SDK 1.25 to
// 1.30 as those SDKs gave it: the SDK compiles that
// player's own units with OPXY_PLAYER_INSTRUMENT and links the track
// instrument's unit. Every other player keeps the 112-byte Controls, and its
// code, as it was, whichever players share its build.
//
// SDK 1.39, appended last (after instrument where a player has it):
// shift_presses[b] counts (wrapping) presses of button b made while Shift is
// held, which the player claims with resources.shiftButtons, a list of
// "minus" and "plus" (docs/api.md#a-players-shift-buttons-sdk-139). Such a
// press goes to the player whose page is shown, on the selected track, and
// stock never sees it (nor its release); every other press stays stock's.
// Compare with a copy kept in State, as for clicks. Counted beside State, from
// zero when the player is built, not saved. The member exists only for a
// player declaring shiftButtons: the SDK compiles that player's own units with
// OPXY_PLAYER_BUTTONS. Every other player keeps its Controls and its code.
//
// SDK 1.44, appended last (after shift_presses, or instrument, where a player
// has them): turns[row + k] sums the signed detents of every turn of encoder k
// without Shift (any turn, on a player without a shift row) on the player's page (wrapping), where row is 0 on the first
// page and 4 on the second, whatever the encoder's control does: an enum's word
// stops at its first and last choice, the count never does. turned[row + k] is
// the detents of those turns since the counts the player was last handed in a
// press or an update (update only where the player defines one, the first of a
// drain: the rest of that drain see 0; display never takes them), as the
// 16-bit difference of the counts (right up to 32767 detents either way between
// two takes; more wraps): act on it in each of them (an endless jog, a
// crank, a relative edit) and keep nothing in State. The SDK keeps that mark
// beside State, outside it: a Stop, all-notes-off, reset() (its own or the
// SDK's zeroing) and a project's saved bytes never touch it, and every build
// (a lifecycle build that restores State and a project load too) starts the
// counts and the mark from zero, so a build is never a turn. An
// optional
//   u32 turns_only(const State&, const Controls&);  // or turns_only(const State&)
// returns the encoders (bit row + k) whose turns without Shift are only
// counted now: their controls are not edited (e.g. a jog sharing a setting's
// encoder). The GUI asks it on each such turn, before the next tick, with the
// Controls that tick will read (a Shift-row turn not yet applied to State is
// in shift_value), so a mode entered from the Shift row answers at once. The members exist only for a player declaring
// resources.encoderTurns: the SDK compiles that player's own units with
// OPXY_PLAYER_TURNS. Every other player keeps its Controls and its code.
//
// SDK 1.46, appended last (after turns, shift_presses or instrument, where a player has
// them): note_source says, in press, where the note came from (docs/api.md#a-players-note-source-sdk-146):
// SequencedNote for a note the track's pattern plays; KeyboardNote for a key of the
// OP-XY's own keyboard (and for a held key stock plays again: an octave change or a
// track switch while keys are held, even of a held MIDI note); MidiNote for a note-on from
// MIDI in (USB or the MIDI port), on the selected track or another; OtherNote for anything
// else that reaches a player. update and display see OtherNote. The member exists only for
// a player declaring resources.noteSource: the SDK compiles that player's own units with
// OPXY_PLAYER_NOTE_SOURCE and links the player_source service. Every other player keeps its
// Controls and its code.
enum NoteSource : u32 { SequencedNote = 0, KeyboardNote = 1, MidiNote = 2, OtherNote = 3 };
enum Instrument : u32 { OtherInstrument = 0, DrumInstrument = 1 };
const u32 minus_button = 0, plus_button = 1;
struct Controls {
    i32 value[8];
    u32 lowest_key;
    u32 bpm_x10;
    u32 shift;
    i32 shift_value[8];
    i32 shift_turns[8];
    u8 clicks[4];
#if OPXY_PLAYER_INSTRUMENT
    u32 instrument;
#endif
#if OPXY_PLAYER_BUTTONS
    u8 shift_presses[4];
#endif
#if OPXY_PLAYER_TURNS
    i32 turns[8];
    i32 turned[8];
#endif
#if OPXY_PLAYER_NOTE_SOURCE
    u32 note_source;
#endif
};

// An enum word's choice, 0..choices-1, as the SDK steps it: e.g.
// choice(controls.shift_value[0], 5). 0 for fewer than two choices.
inline u32 choice(i32 value, u32 choices) {
    if (choices < 2) return 0;
    const u32 bucket = ((static_cast<u32>(value < 0 ? 0 : value) >> 16) * choices) >> 15;
    return bucket < choices ? bucket : choices - 1;
}

// A player with its own page draws it from State on the GUI side, once per
// frame, while the sequencer may be changing State:
//   void display(const State& state, const Controls& controls, Display& display);
// lit shows the artwork's dot k (<name>_dot_<k>, 0..23) when bit k is set;
// text replaces the artwork's <name>_text line; values are the encoder
// values under the definition's labels, of which the header shows the current
// page's four. Strings are terminated.
// A player may instead draw its own page (SDK 1.26, resources.display): in
// display.cpp, compiled after player.cpp in the player's one unit,
//   void display_reset(DisplayState& display);
//   void display(DisplayState& display, const State& state, const Controls& controls,
//                const draw::Input& input, Frame& frame);
// as a synth's display draws a draw::Frame (opxy/draw.hpp), on the GUI side
// once per frame; State is the same advisory read as above. docs/api.md.
const u32 display_dots = 24;
struct Display {
    u32 lit;
    char text[32];
    char values[8][8];
    // Filled by the SDK after display(): emitted notes across all held chords,
    // including strum timing, voicing and spread. Four words cover MIDI 0..127.
    u32 played[4];
    u32 lowest_key;
};
}}
