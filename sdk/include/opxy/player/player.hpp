#pragma once
#include <opxy/core/Types.hpp>
#include <opxy/player/choice.hpp>
#include <opxy/player/lifecycle.hpp>
#include <opxy/time/clock.hpp>

namespace opxy {
namespace player {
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
const u32 max_tones = hardware::kMaxTones;
const unsigned state_bytes = hardware::kPlayerStateBytes;
const unsigned state_alignment = 4;

// Delay counts player steps from the key press, 0 sounding on the next step.
struct Tone {
    u8 pitch;
    u8 velocity;
    u16 delay;
};

// SDK 1.46, tonePitch: 1 in resources (docs/machines/player.md#a-players-tone-pitch): offset[i]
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

#if defined(OPXY_SDK_V2)
namespace v1 {
#else
inline namespace v1 {
#endif
enum UpdateMode {
    Replace,
    Add,
};
struct Update {
    u32 root;
    UpdateMode mode;
    Plan plan;
};
} // namespace v1
#if defined(OPXY_SDK_V2)
inline namespace v2 {
/// How to change a previously accepted note.
enum class UpdateMode : u32 { Replace, Add };
struct Update {
    u32 root;
    UpdateMode mode;
    Plan plan;
};
} // namespace v2
#endif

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
// "minus" and "plus" (docs/machines/player.md#a-players-shift-buttons). Such a
// press goes to the player whose page is shown, on the selected track, and
// stock never sees it (nor its release); every other press stays stock's.
// Compare with a copy kept in State, as for clicks. Counted beside State, from
// zero when the player is built, not saved. The member exists only for a
// player declaring shiftButtons: the SDK compiles that player's own units with
// OPXY_PLAYER_BUTTONS. Every other player keeps its Controls and its code.
//
// SDK 1.44, appended last (after shift_presses, or instrument, where a player
// has them): turns[row + k] sums the signed detents of every turn of encoder k
// without Shift (any turn, on a player without a shift row) on the player's page (wrapping), where
// row is 0 on the first page and 4 on the second, whatever the encoder's control does: an enum's
// word stops at its first and last choice, the count never does. turned[row + k] is the detents of
// those turns since the counts the player was last handed in a press or an update (update only
// where the player defines one, the first of a drain: the rest of that drain see 0; display never
// takes them), as the 16-bit difference of the counts (right up to 32767 detents either way between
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
// in shift_value), so a mode entered from the Shift row answers at once. The members exist only for
// a player declaring resources.encoderTurns: the SDK compiles that player's own units with
// OPXY_PLAYER_TURNS. Every other player keeps its Controls and its code.
//
// SDK 1.46, appended last (after turns, shift_presses or instrument, where a player has
// them): note_source says, in press, where the note came from
// (docs/machines/player.md#a-players-note-source): SequencedNote for a note the track's pattern plays;
// KeyboardNote for a key of the OP-XY's own keyboard (and for a held key stock plays again: an
// octave change or a track switch while keys are held, even of a held MIDI note); MidiNote for a
// note-on from MIDI in (USB or the MIDI port), on the selected track or another; OtherNote for
// anything else that reaches a player. update and display see OtherNote. The member exists only for
// a player declaring resources.noteSource: the SDK compiles that player's own units with
// OPXY_PLAYER_NOTE_SOURCE and links the player_source service. Every other player keeps its
// Controls and its code.
#if defined(OPXY_SDK_V2)
inline namespace v2 {
enum class NoteSource : u32 { SequencedNote, KeyboardNote, MidiNote, OtherNote };
enum class InstrumentKind : u32 { OtherInstrument, DrumInstrument };
constexpr u32 minus_button = 0, plus_button = 1;
/// The wire flag is private, even though its four bytes belong to the fixed prefix.
class ShiftFlag {
    friend struct Controls;
    u32 word_;
};
/// The control snapshot always has the same size. Unrequested services leave zeros.
struct Controls {
    i32 value[8];
    u32 lowest_key, bpm_x10;
    ShiftFlag shift;
    i32 shift_value[8], shift_turns[8];
    u8 clicks[4];
    InstrumentKind instrument;
    u8 shift_presses[4];
    i32 turns[8], turned[8];
    NoteSource note_source;

    bool isShiftHeld() const { return shift.word_ != 0; }
};
static_assert(sizeof(Controls) == 188 && __builtin_offsetof(Controls, instrument) == 112 &&
                  __builtin_offsetof(Controls, note_source) == 184,
              "Fixed v2 control snapshot");
} // namespace v2

#ifndef OPXY_PLAYER_FEATURES
#define OPXY_PLAYER_FEATURES 0
#endif
// Internal linkage keeps capability answers specific to this player's translation units.
static constexpr bool hasTrackInstrument()
{
    return (OPXY_PLAYER_FEATURES & 1) != 0;
}
static constexpr bool hasShiftButtons()
{
    return (OPXY_PLAYER_FEATURES & 2) != 0;
}
static constexpr bool hasEncoderTurns()
{
    return (OPXY_PLAYER_FEATURES & 4) != 0;
}
static constexpr bool hasNoteSource()
{
    return (OPXY_PLAYER_FEATURES & 8) != 0;
}
namespace v1 {
#else
inline namespace v1 {
#endif
enum NoteSource : u32 {
    SequencedNote = 0,
    KeyboardNote = 1,
    MidiNote = 2,
    OtherNote = 3,
};
enum Instrument : u32 {
    OtherInstrument = 0,
    DrumInstrument = 1,
};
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
#if !defined(OPXY_SDK_V2)
// Only legacy controls append optional fields. The v2 adapter copies the prefix above.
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
#endif
};
} // namespace v1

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
} // namespace player
} // namespace opxy
