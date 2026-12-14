#pragma once
#include <opxy/types.hpp>

// The pattern_cc capability: CC 108 to 123 play pattern 1 to 16 on track 1 to 16.
// Stock's control-change handler queues one request on the MIDI task, and the
// controller update pastes it. A value above the track's pattern count is
// ignored, because stock's paste would clamp it to the last pattern instead.
namespace opxy { namespace platform { namespace pattern_cc {

// CC 108 is track 1 and CC 123 is track 16; value 1 is pattern 1 and 16 is
// pattern 16. Stock's own handler covers 1 to 107, so it leaves these alone.
const u32 kFirstCc = 108, kTracks = 16, kPatterns = 16;

// What a message asks for: a track from 0 to 15 and a pattern from 0 to 15.
struct Request {
    u32 track, index;
};

// The request a message makes, or false for one this capability does not take:
// a number outside 108 to 123, value 0, or a value above the 16 patterns.
inline bool request_for(u32 number, u32 value, Request& out) {
    if (number < kFirstCc || number >= kFirstCc + kTracks) return false;
    if (!value || value > kPatterns) return false;
    out.track = number - kFirstCc;
    out.index = value - 1;
    return true;
}

// Whether the track holds the pattern. A value above its count is ignored: the
// paste would not refuse it, it would clamp to the last pattern.
inline bool holds(u32 index, u32 count) { return index < count; }

// A control change arrived (MIDI task). Queues a launch and returns at once.
void control_change(u32 number, u32 value);

// One controller update (controller path). Pastes a queued launch, if any.
void controller_update(u32 controller);

}}}
