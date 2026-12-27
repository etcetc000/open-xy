/// @file

// Players' pattern loops (SDK 1.44, docs/machines/player.md#a-players-pattern-loop): the
// player_loops service, linked only with a player declaring resources.patternLoop (which needs
// lifecycle). It tells such a player of each new pass through its track's pattern and of each
// transport start, through its loop(State&), before the note that begins it.
//
// The sequencer starts each step note through 8d593980, which calls the lock pass
// 8d5936c0(project, track, position) at 8d5939aa right before note start: `position` is the
// step note's place in the track's current pattern (480 a step), and the song position
// (Stock.hpp kTicks96, 96 a quarter note) only moves forward while playing. That call is a
// site the step-lock handles share (the profile's step_pass service): a build with them enters
// LockHandles.cpp sdk_lock_step, which calls sdk_player_loop_note after its pass; one without
// them enters sdk_loop_step here.
//
// A track's note begins a new pass when the track's previous sequenced note was at a later
// place in the pattern, or at the same place and another song position (the notes of one
// step, a chord, share both), and a transport start when the song position went back, or it is the
// track's first sequenced note since boot. A pass or start without notes on the track is not
// seen; nothing on the track then plays either. Played and step-entered notes do not pass here.
#include "LockHandles.hpp"
#include "Players.hpp"
#include "Stock.hpp"

extern "C" {
opxy::u32 sdk_loop_step(opxy::u32 project, opxy::u32 track, opxy::u32 position) __asm__("sdk_loop_step");
}

namespace opxy { namespace platform { namespace player_loops {
namespace {
/// (project, track, position) -> its answer.
OPXY_STOCK_AT(kLockPass, 8d5936c0);
// Each instrument track's last sequenced note: its place in the pattern and the song
// position, and whether there was one since boot.
u32 last_position[kTracks], /**< Most recent position retained between calls. */
    last_ticks[kTracks]; /**< Most recent ticks retained between calls. */
/// The current generation has already been observed.
bool seen[kTracks];
}

/// @brief What the note at position begins on track, noting it: 0 nothing, 1 a new pass, 2 a transport
///     start.
/// @param track Zero-based stock track index.
/// @param position Offset in the current sequence.
/// @param ticks Elapsed units of the service clock.
/// @return Begins in the representation used by player activation and reset.
u32 begins(u32 track, u32 position, u32 ticks) {
    const bool start = !seen[track] || ticks < last_ticks[track];
    // An earlier place in the pattern is a new pass whatever the song position says; the
    // same place is one only at another song position (else it is a chord's next note).
    const bool wrap = position < last_position[track] ||
                      (position == last_position[track] && ticks != last_ticks[track]);
    seen[track] = true;
    last_position[track] = position;
    last_ticks[track] = ticks;
    return start ? 2 : wrap ? 1 : 0;
}
}}}

/// Local name for `__UINT32_TYPE__` in player activation and reset.
using opxy::u32;
using namespace opxy::platform;

/// @brief Forward a pattern boundary to the active player.
/// @param track Zero-based stock track index.
/// @param position Offset in the current sequence.
void sdk_player_loop_note(u32 track, u32 position) {
    if (track >= kTracks) return;
    const u32 begun = player_loops::begins(track, position, word(kTicks96));
    if (!begun) return;
    for (u32 i = 0; i < sdk_player_count; ++i) {
        const Player* p = sdk_players[i].player();
        if (!p || !p->loop) continue;
        if (void* object = player_object(track, p->vtable)) {
            p->loop(object, begun == 2);
            return;
        }
    }
}

/// @brief Detect pattern wraps and transport starts for player subscribers.
/// @param project Current project binding, invalidated on project change.
/// @param track Zero-based stock track index.
/// @param position Offset in the current sequence.
/// @return Value of `result` on completion.
u32 sdk_loop_step(u32 project, u32 track, u32 position) {
    const u32 result = stock<u32(u32, u32, u32)>(player_loops::kLockPass)(project, track, position);
    sdk_player_loop_note(track, position);
    return result;
}
