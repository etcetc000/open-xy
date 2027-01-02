/// @file
#pragma once
#include <opxy/core/Types.hpp>
#include <opxy/player/Choice.hpp>
#include <opxy/player/Lifecycle.hpp>
#include <opxy/time/Clock.hpp>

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
/// Maximum simultaneous outputs for a single root press.
const u32 max_tones = hardware::kMaxTones;
/// Bytes reserved for each player's runtime state.
const unsigned state_bytes = hardware::kPlayerStateBytes;
/// Byte boundary required for the callback state.
const unsigned state_alignment = 4;

// Delay counts player steps from the key press, 0 sounding on the next step.
/// One emitted note with a delay measured in player steps.
struct Tone {
    /// Output note used for scheduling and release.
    u8 pitch;
    /// Note intensity, zero on release.
    u8 velocity;
    /// Player steps from the root press until this tone begins.
    u16 delay;
};

// With tonePitch: 1 in resources (docs/machines/player.md#a-players-tone-pitch): offset[i]
// moves the sound of tones[i] by that many semitones, -tone_offset_most..tone_offset_most,
// while the instrument still takes the tone's pitch to choose what plays (a drum pad and its
// sample, a kit's key) and the tone is still released by its pitch. The SDK zeroes offset
// before each press and update, and keeps each tone's offset with it until it starts (an Add
// keeps a tone already in the chord, offset too). The member exists only for a player
// declaring tonePitch: the SDK compiles that player's own units with OPXY_PLAYER_TONE_PITCH
// and links the tone_pitch service. Every other player keeps its Plan and its code.
/// Largest allowed absolute pitch displacement in semitones.
const i32 tone_offset_most = 48;
/// Bounded list of tones scheduled relative to a pressed root.
struct Plan {
    /// Valid elements in the active prefix.
    u32 count;
    /// Scheduled notes, active up to count.
    Tone tones[max_tones];
#if OPXY_PLAYER_TONE_PITCH
    /// Signed semitone displacement per scheduled tone, preserving pad selection.
    i8 offset[max_tones];
#endif
};

#if defined(OPXY_SDK_V2)
namespace v1 {
#else
inline namespace v1 {
#endif
/// Whether newly scheduled tones replace or join the existing chord.
enum UpdateMode {
    Replace, ///< Release the old tones before scheduling this plan.
    Add,     ///< Keep the old tones and schedule additional ones.
};
/// Compatibility update for a root that is still held.
struct Update {
    u32 root;        ///< Original note identifying the held chord.
    UpdateMode mode; ///< Release or keep existing tones.
    Plan plan;       ///< Additional tones to schedule.
};
} // namespace v1
#if defined(OPXY_SDK_V2)
inline namespace v2 {
/// How to change a previously accepted note.
enum class UpdateMode : u32 {
    Replace, ///< Release the old tones before scheduling this plan.
    Add,     ///< Keep the old tones and schedule additional ones.
#if OPXY_PLAYER_HELD_ROOTS
    EndRoot, ///< An empty plan ends a latched root and revokes further updates.
#endif
};
/// Change to the tones already associated with one held root.
struct Update {
    /// Original note whose current plan is being changed.
    u32 root;
    /// Whether to add to or replace the held chord.
    UpdateMode mode;
    /// Tones to schedule for this root.
    Plan plan;
};
} // namespace v2
#endif

// The player page's four encoders, Q31 0..1. Declared enums with 2..255 choices
// move one choice per detent. Other mappings retain stock editing: encoder 1
// in 64 steps, encoder 2 in 4, encoder 3 continuously and encoder 4 off/on.
// A player whose press switches the page has four more, value[4..7], which
// edit continuously unless they are enums. Every mapping stops at its ends:
// for relative turns that never stop, read turns below.
// lowest_key is the note the keyboard's lowest key (F) plays at the track's
// current octave, so note - lowest_key is a key's position: 0..11 the lower
// octave, 12..23 the upper. Sequenced notes keep the pitch they were recorded
// with, so their position follows the octave at playback.
// bpm_x10 is the audio clock's tempo word, in tenths of a BPM (1200 = 120
// BPM), or 0 outside 20..300 BPM; a step then lasts
// 600000000 / (bpm_x10 * steps_per_quarter) microseconds. Not checked under
// external MIDI sync or right after a tempo edit.
//
// The GUI publishes the following values once per frame.
// isShiftHeld() reads the published modifier. It is refreshed once per GUI frame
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
// The adapter supplies zero for undeclared optional services.
//
// With trackInstrument, instrument is the kind of instrument the
// player's track holds, as stock classifies it: DrumInstrument for its drum
// sampler, its drum synth or an SDK drum kit; OtherInstrument for anything
// else (a synth, the keyboard sampler, a sample engine, no instrument) and on
// a track outside the eight instrument tracks. Like shift it is published by
// the GUI once per frame and a callback reads the latest, so after the
// track's instrument changes, press, update and display see the new kind
// within a frame. Check hasTrackInstrument() before using the value.
//
// shift_presses[b] counts (wrapping) presses of button b made while Shift is
// held, which the player claims with resources.shiftButtons, a list of
// "minus" and "plus" (docs/machines/player.md#a-players-shift-buttons). Such a
// press goes to the player whose page is shown, on the selected track, and
// stock never sees it (nor its release); every other press stays stock's.
// Compare with a copy kept in State, as for clicks. Counted beside State, from
// zero when the player is built, not saved. Check hasShiftButtons().
//
// turns[row + k] sums the signed detents of every turn of encoder k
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
// in shift_value), so a mode entered from the Shift row answers at once. Check hasEncoderTurns()
// before using those counters.
//
// note_source says, in press, where the note came from
// (docs/machines/player.md#a-players-note-source): SequencedNote for a note the track's pattern
// plays; KeyboardNote for a key of the OP-XY's own keyboard (and for a held key stock plays again:
// an octave change or a track switch while keys are held, even of a held MIDI note); MidiNote for a
// note-on from MIDI in (USB or the MIDI port), on the selected track or another; OtherNote for
// anything else that reaches a player. update and display see OtherNote. Check hasNoteSource().
#if defined(OPXY_SDK_V2)
inline namespace v2 {
/// Origin of the current press when note source tracking is declared. A mod reads a value it doesn't know as
///     `OtherNote`.
enum class NoteSource : u32 {
    SequencedNote, ///< Note played back by the stock pattern.
    KeyboardNote,  ///< Physical key or replay of a held key.
    MidiNote,      ///< Note-on received from a MIDI input.
    OtherNote,     ///< Unavailable origin or a callback outside press.
};
/// Stock classification used to choose drum or melodic note behavior. A mod reads a value it doesn't know as
///     `OtherInstrument`.
enum class InstrumentKind : u32 {
    OtherInstrument, ///< Melodic, empty or unclassified track.
    DrumInstrument,  ///< Drum synth, drum sampler or SDK drum kit.
};
constexpr u32 minus_button = 0, ///< Slot in the Shift button counter array.
    plus_button = 1;            ///< Slot in the Shift button counter array.
/// The wire flag is private, even though its four bytes belong to the fixed prefix.
class ShiftFlag {
    friend struct Controls;
    /// Private modifier word. Use the checked Shift accessor.
    u32 word_;
};
/// The control snapshot always has the same size. Unrequested services leave zeros.
struct Controls {
    /// Eight normalized words in project order.
    i32 value[8];
    u32 lowest_key, ///< Lowest key currently mapped to the physical keyboard.
        bpm_x10;    ///< Tempo in tenths of BPM, zero when unavailable.
    /// Modifier storage read through isShiftHeld().
    ShiftFlag shift;
    i32 shift_value[8], ///< Normalized controls on the Shift row.
        shift_turns[8]; ///< Wrapping detent counters for turns made with Shift.
    /// Wrapping encoder click counters. Compare against the previous snapshot.
    u8 clicks[4];
    /// Drum or other classification when trackInstrument is requested.
    InstrumentKind instrument;
    /// Button press counters for claimed Shift chords.
    u8 shift_presses[4];
    i32 turns[8],  ///< Wrapping detent totals by slot for encoderTurns.
        turned[8]; ///< Signed detent changes since the last delivered update.
    /// Origin of the current press when noteSource is requested.
    NoteSource note_source;

    /// @brief Read the Shift modifier captured with the controls.
    /// @return True when the Shift modifier was held.
    bool isShiftHeld() const
    {
        return shift.word_ != 0;
    }
};
static_assert(sizeof(Controls) == 188 && __builtin_offsetof(Controls, instrument) == 112 &&
                  __builtin_offsetof(Controls, note_source) == 184,
              "Fixed v2 control snapshot");
/// The opt-in snapshot for playerUiClock. A callback accepting Controls still reads the same prefix.
struct UiControls : Controls {
    u32 ui_frame;       ///< Wrapping GUI frame count. Compare unsigned differences, not wall time.
    u32 ui_focus_epoch; ///< Changes when the visible player instance changes.
    u32 ui_focused;     ///< One while this track and player own the visible page, zero otherwise.
};
} // namespace v2

#ifndef OPXY_PLAYER_FEATURES
/// Adapter flags for optional services requested by this player.
#define OPXY_PLAYER_FEATURES 0
#endif
// Internal linkage keeps capability answers specific to this player's translation units.
/// @brief Test whether the GUI publishes the host instrument class.
/// @return True when enabled by the current player's manifest.
static constexpr bool hasTrackInstrument()
{
    return (OPXY_PLAYER_FEATURES & 1) != 0;
}
/// @brief Test whether the player claims any Shift chords.
/// @return True when enabled by the current player's manifest.
static constexpr bool hasShiftButtons()
{
    return (OPXY_PLAYER_FEATURES & 2) != 0;
}
/// @brief Test whether this player requested wrapping detent counters.
/// @return True when enabled by the current player's manifest.
static constexpr bool hasEncoderTurns()
{
    return (OPXY_PLAYER_FEATURES & 4) != 0;
}
/// @brief Test whether press receives note-origin information.
/// @return True when enabled by the current player's manifest.
static constexpr bool hasNoteSource()
{
    return (OPXY_PLAYER_FEATURES & 8) != 0;
}
namespace v1 {
#else
inline namespace v1 {
#endif
/// Origin of the current press when note source tracking is declared. A mod reads a value it doesn't know as
///     `OtherNote`.
enum NoteSource : u32 {
    SequencedNote = 0, ///< Note played back by the stock pattern.
    KeyboardNote = 1,  ///< Physical key or replay of a held key.
    MidiNote = 2,      ///< Note-on received from a MIDI input.
    OtherNote = 3,     ///< Unavailable origin or a callback outside press.
};
/// Stock classification used to choose drum or melodic note behavior.
enum Instrument : u32 {
    OtherInstrument = 0, ///< Melodic, empty or unclassified track.
    DrumInstrument = 1,  ///< Drum synth, drum sampler or SDK drum kit.
};
const u32 minus_button = 0, ///< Slot in the Shift button counter array.
    plus_button = 1;        ///< Slot in the Shift button counter array.
/// Legacy prefix followed by the services requested by this player.
struct Controls {
    i32 value[8];       ///< Normalized words in project order.
    u32 lowest_key;     ///< Lowest keyboard note at the selected octave.
    u32 bpm_x10;        ///< Tempo in tenths of a BPM, zero if unknown.
    u32 shift;          ///< Published modifier, zero when released.
    i32 shift_value[8]; ///< Values of the second bank.
    i32 shift_turns[8]; ///< Relative movement of the secondary controls.
    u8 clicks[4];       ///< Wrapping press counts for the four knobs.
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
// A player may instead draw its own page (resources.display): in
// display.cpp, compiled after player.cpp in the player's one unit,
//   void display_reset(DisplayState& display);
//   void display(DisplayState& display, const State& state, const Controls& controls,
//                const draw::Input& input, Frame& frame);
// as a synth's display draws a draw::Frame (opxy/ui/Drawing.hpp), on the GUI side
// once per frame; State is the same advisory read as above. docs/api.md.
/// Number of simultaneous note indicators on the page.
const u32 display_dots = 24;
/// Dots and caption overrides for the player display.
struct Display {
    /// Whether to illuminate this display dot.
    u32 lit;
    /// Player caption overrides in saved order.
    char text[32];
    /// Current values in declaration order.
    char values[8][8];
    // Filled by the SDK after display(): emitted notes across all held chords,
    // including strum timing, voicing and spread. Four words cover MIDI 0..127.
    /// Notes emitted across held chords, filled by the host.
    u32 played[4];
    /// Lowest key currently mapped to the physical keyboard.
    u32 lowest_key;
};
} // namespace player
} // namespace opxy
