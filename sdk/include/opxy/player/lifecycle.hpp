/// @file
#pragma once
#include <opxy/core/Types.hpp>

namespace opxy {
namespace player {
// Optional update(State&, const Controls&, Update&) yields changes to roots
// already sounding after a press or release, and before every player step.
// At most eight updates are drained per event/step, on the sequencer role.
// Replace retriggers the chord; Add preserves existing/queued tones
// and appends pitches not already present, up to max_tones. Updates never start
// a released root. Optional reset(State&) clears held inputs on stock reset or
// all-notes-off; without it the SDK zeroes State.
//
// each 0 or 1 in resources (docs/machines/player.md#a-players-lifecycle):
// - controlUpdates: update() also drains at the sequencer tick after a control
//   it reads changes (value, shift_value, shift_turns, clicks, shift_presses, turns), and once
//   after the player is built, while stock does not step it (no chord record, not running): no step
//   is added and no tone moves. A stepped player drains before its steps, as without the option.
// - lifecycle: all-notes-off also clears every chord record; building the
//   player on its track again this boot (from the player menu, or for a pattern)
//   restores State (and the shift row and clicks beside it) as its reset left
//   them; and an optional
//     bool running(const State&);
//   keeps stock stepping the player (update() before every step) without a
//   chord record, except from a reset or all-notes-off until the next press.
//   A press with no record restarts stock's clock as a stock press does.
//   An optional
//     void step(State&);
//   in the State's namespace runs once per sequencer step while stock steps the
//   player, before update() and stock's playback, and not from a reset or
//   all-notes-off until the next press; running() keeps those steps coming
//   without a chord record. Presses, releases and control updates do not call
//   it. Any function of that exact form is called: a player's own helper named
//   step(State&) runs every step. A lifecycle player
//   names nothing else step at namespace scope (another form, or another
//   namespace, would never be called), and one without lifecycle defines no
//   step: the SDK refuses both.
// - saveShift: a one-page player's shift row is its parameter words 4..7,
//   saved with the pattern; shift_value[k] is value[4 + k].
//
// projectState: 1 in resources, with lifecycle
// (docs/machines/player.md#a-players-project-state): the player on each instrument track keeps its
// own bytes with the project. It defines
//   u32 save(const State&, u8* out, u32 capacity);
//   bool load(State&, const u8* in, u32 size);
// save writes at most `capacity` (project_state_bytes) bytes and returns how many it
// wrote, 0 for nothing; a larger answer says the state does not fit, and the track is
// saved without it (never cut short). After the project loads, the player built on that
// track gets them through load, on a zeroed State; false leaves State zeroed. save
// runs on a copy of State that no change of it overlapped; a track whose player
// stays inside a change throughout the save keeps the bytes it last saved or loaded
// (or none), never half-changed ones. A player declaring
// resources.projectStateBytes (1 to 4096) gets that as `capacity` instead, and up to
// that many bytes back; every other player keeps 1024.
/// Serialized byte budget for the corresponding save area.
const unsigned project_state_bytes = hardware::kProjectStateBytes;

// patternLoop: 1 in resources, with lifecycle
// (docs/machines/player.md#a-players-pattern-loop): the player defines
//   void loop(State&, bool start);   or   void loop(State&);
// which the SDK calls on the sequencer before the first sequenced note of each new pass
// through the track's pattern and of each transport start (the first sequenced note since
// the song position went back), as it calls press: a pass or start without notes on the
// track is not seen. start is true for a transport start, false for a new pass. Notes played
// by hand never call it.
//
// runAfterReset: 1 in resources, with lifecycle and running(): stock's reset and
// all-notes-off (stopping, muting, switching the player off and on) do not stop it stepping;
// running() alone decides, while the player stays on in the track's pattern. Without it a
// player is stepped again only from its next press.
//
// globalState: 1 in resources, with projectState
// (docs/machines/player.md#a-players-global-state): the player keeps device-wide bytes, one set for
// every track and project, in user storage. It defines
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
/// Serialized byte budget for the corresponding save area.
const unsigned global_state_bytes = hardware::kGlobalStateBytes;

// projectStateBytes above 1024 (a big room): the player's own object holds the
// project service's buffers for it, in project_room_bytes(n) bytes: eight entries, the output
// and the kept copy being read, n rounded to 4 each, and eight staged kept copies of 44 bytes
// more each (player_project.cpp). Its units compile with OPXY_PLAYER_PROJECT_ROOM (n).
/// @param n Requested payload size in bytes.
/// @return The project storage budget available to this player.
constexpr unsigned project_room_bytes(unsigned n)
{
    return (8 + 2) * ((n + 3) & ~3u) + 8 * (44 + ((n + 3) & ~3u));
}

// stateExtraBytes: n in resources, with projectState (docs/machines/player.md#extra-state): the SDK
// keeps n more bytes for the player on each instrument track, beside State, for what State cannot
// hold. state_extra(&state) gives them for that State: the live one's, a kept copy's (the same
// track's) or, for the SDK's copy save runs on, the copy's. They are not zeroed with State: keep in
// State whether they hold anything (a zeroed State then means they do not). The player's units
// compile with OPXY_PLAYER_STATE_EXTRA (n); on the device its adapter defines the function. On a
// host (its tests, its page preview) each State address has its own bytes, zeroed at first use
// (the last 64 addresses asked), and state_extra_copy gives a copy of a State the original's.
#if OPXY_PLAYER_STATE_EXTRA
/// Bytes reserved for each player's runtime state.
const unsigned state_extra_bytes = OPXY_PLAYER_STATE_EXTRA;
#endif
} // namespace player
} // namespace opxy

#include <opxy/detail/target/player_state.hpp>
