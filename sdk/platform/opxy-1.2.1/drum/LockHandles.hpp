/// @file

// SDK step locks by handle (docs/abi-1.2.1.md "Step-lock handles"). A step that holds
// SDK locks carries a 16-bit handle as an ordinary stock lock on word 37, a lockable
// word that no stock page, preset or engine is known to use; the values live in an SDK
// pool (LockPool.hpp). Stock's own operations then move, copy, clear, snapshot, save
// and load the handle with its step's row, as they do every lock: copy and paste of a
// pattern or a step, page duplication, nudge, step clear and its restore, clearing locks
// or steps, adding a pattern. The SDK hooks none of them.
//
// - Sharing: after a copy two steps hold one handle. An edit through held_set first
//   gives its step a handle of its own when any other step, a clipboard or the
//   recorder's snapshot holds the same one (copy-on-write).
// - Saving: stock saves a copy of the project, and the values of the handles it holds are
//   taken together with it. The project file's open-xy.locks keeps them (ProjectSave.cpp).
// - Room: garbage collection keeps only the handles the open project, stock's two
//   clipboards and the recorder's snapshot hold. It runs when an edit finds no room.
// - Loading: a load stages the companion's pool beside the active one. When the
//   companion matches the project and its open-xy.locks is a whole version 1 pool,
//   every handle the loaded project holds that the pool lacks is cleared, so none
//   dangles. Otherwise (no companion, one that does not match, a newer version, a
//   section cut short or missing) the handles stay: they play nothing here, no new
//   lock takes their numbers, and firmware that reads their values still finds them.
//   The staged pool becomes the active one when stock makes that project active;
//   handles in the clipboards and the snapshot are then carried over to it under new
//   numbers, and one with no values is left as it is.
// - Playback: the step hook notes, for each track, the handle of the step whose locks
//   stock just applied (gate included), for that step's note start to take.
#pragma once
#include "LockPool.hpp"

namespace opxy { namespace platform { namespace step_locks {
/// The lock word that carries the handle.
const u32 kHandleWord = 37;

// Whether `track` is a handle client, and whether a pattern's machine `engine` is one:
// the checks the backend asks, defined by the client's glue (DrumLocks.cpp: an owned
// padMix kit, a synth with a Shift row, stock Drumline with a drumline_page extension);
// the backend itself knows no machine. Only a client's patterns on instrument tracks 0..7 are
// searched, collected, swept and carried: word 37 on any other track stays stock's.
/// @brief Handle client during storage and recall of drum step locks.
/// @param track Zero-based stock track index.
/// @return Whether the handle client check succeeded.
bool handle_client(u32 track);
/// @brief Check the pattern client condition for storage and recall of drum step locks.
/// @param engine Firmware engine assigned by this layout.
/// @return Whether the pattern client check succeeded.
bool pattern_client(u32 engine);
// After stock's lock pass for a note's step on a client's track: the handle it applied
// (0 for none). A client that plays its locks from live words writes them here (a
// synth's Shift row, DrumLocks.cpp); a kit takes the handle at note start instead.
/// @brief After stock's lock pass for a note's step on a client's track: the handle it applied (0 for none).
/// @param project Current project binding, invalidated on project change.
/// @param track Zero-based stock track index.
/// @param handle Token identifying a retained record.
void step_applied(u32 project, u32 track, u32 handle);

// The handle of the step whose note is now starting on `track`, as the sequencer's
// step hook noted it, or 0: the note was played live, or its step locks nothing. A
// note start takes it once.
u32 take_step(u32 track);
// The fields a handle locks for `key` (its own entry, else the step-wide one): a
// mask, and values by field.
u32 handle_fields(u32 handle, u32 key, i32* values);

// The held step (stock's step held for locks) of `track`'s current pattern: whether
// one is held, and `field`'s value there for `key`.
bool step_held();
bool held_value(u32 track, u32 key, u32 field, i32& value);
// Locks (`present`) or unlocks `field` for `key` at the held step: copy-on-write, a
// new handle written through stock's lock writer, the handle word cleared when none is
// left. False when no step is held or the pool is full (nothing changes).
bool held_set(u32 track, u32 key, u32 field, bool present, i32 value);
}}}

extern "C" {
// 8d5939aa: the sequencer's call of its lock pass for a step's note (8d5936c0).
opxy::u32 sdk_lock_step(opxy::u32 project, opxy::u32 track, opxy::u32 position) __asm__("sdk_lock_step");
// The players' pattern loops at the same site (PlayerLoops.cpp, SDK 1.44): kit_absent in a
// build without them (tooling/native.py service_fallbacks).
void sdk_player_loop_note(opxy::u32 track, opxy::u32 position) __asm__("sdk_player_loop_note");
// A project file's open-xy.locks (ProjectSave.cpp, through startup.cpp): around stock's copy of the project to save,
// then written to a PartWriter for that copy.
opxy::u32 sdk_step_locks_copying() __asm__("sdk_step_locks_copying");
opxy::u32 sdk_step_locks_copied(void* project, opxy::u32 before) __asm__("sdk_step_locks_copied");
void sdk_step_locks_write(void* project, void* part) __asm__("sdk_step_locks_write");
// Reading: before a load, each byte of a section's pool, then whether a valid one was there for the
// loaded project. The answer says whether its pool is taken.
void sdk_step_locks_begin() __asm__("sdk_step_locks_begin");
void sdk_step_locks_byte(opxy::u32 byte) __asm__("sdk_step_locks_byte");
opxy::u32 sdk_step_locks_loaded(void* project, opxy::u32 valid) __asm__("sdk_step_locks_loaded");
// held_value and held_set for units every build links (opxy::i32* for the reference),
// and once a GUI frame (sdk_send_refresh): a step note's handle no note start took expires.
opxy::u32 sdk_step_locks_held_value(opxy::u32 track, opxy::u32 key, opxy::u32 field, opxy::i32* value)
    __asm__("sdk_step_locks_held_value");
opxy::u32 sdk_step_locks_held_set(opxy::u32 track, opxy::u32 key, opxy::u32 field, opxy::u32 present, opxy::i32 value)
    __asm__("sdk_step_locks_held_set");
void sdk_step_locks_frame() __asm__("sdk_step_locks_frame");
// The same calls as every build links them (startup.cpp): the service's in a build with
// it, otherwise 0 and nothing. Units outside the drum_locks service call these, never
// step_locks:: directly, so a build without the service links.
/// @brief The same calls as every build links them (startup.cpp): the service's in a build with it,
///     otherwise 0 and nothing.
/// @return Lock value for the held step.
opxy::u32 sdk_project_locks_held_value(opxy::u32, opxy::u32, opxy::u32, opxy::i32*) __asm__("sdk_project_locks_held_value");
/// @brief Update the lock applied to the currently held step (step locks).
/// @return Whether the held step accepted the new lock.
opxy::u32 sdk_project_locks_held_set(opxy::u32, opxy::u32, opxy::u32, opxy::u32, opxy::i32)
    __asm__("sdk_project_locks_held_set");
/// @brief Service deferred storage requests on the GUI thread (step locks).
void sdk_project_locks_frame() __asm__("sdk_project_locks_frame");
}
