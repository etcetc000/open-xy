#pragma once
#include <opxy/types.hpp>

// The pattern_cc capability: CC 108 to 123 play pattern 1 to 16 on track 1 to 16.
// Stock's control-change handler queues one request on the MIDI task, and the
// controller update pastes it. A value above the track's pattern count is
// ignored, because stock's paste would clamp it to the last pattern instead.
namespace opxy { namespace platform { namespace pattern_cc {

// A control change arrived (MIDI task). Queues a launch and returns at once.
void control_change(u32 number, u32 value);

// One controller update (controller path). Pastes a queued launch, if any.
void controller_update(u32 controller);

}}}
