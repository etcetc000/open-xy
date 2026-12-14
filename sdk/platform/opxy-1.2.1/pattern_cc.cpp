// The pattern_cc capability (docs/extensions.md#pattern-cc): a MIDI control
// change selects a pattern on a track, so any controller that can send a CC can
// call any existing pattern.
//
// The handler runs on the MIDI task, and stock's paste is a project edit, so the
// handler only leaves one request behind and the paste runs from the controller
// update, where the checkpoint already calls the same paste.
//
// The paste is one 33-byte scene record: byte `track` is that track's pattern.
// Measured on the device, 13 Dec 2026: the record changes, stock's current
// pattern follows it, and the screen does not move.
#include "pattern_cc.hpp"
#include "stock.hpp"

// The hooks the assembly stubs call (pattern_cc_hooks.s).
extern "C" {
void sdk_pattern_cc_control_change(opxy::u32 number, opxy::u32 value)
    __asm__("sdk_pattern_cc_control_change");
void sdk_pattern_cc_controller_update(opxy::u32 controller)
    __asm__("sdk_pattern_cc_controller_update");
}

namespace opxy { namespace platform { namespace pattern_cc {
namespace {
const u32 kProject = 0x840a0524;
const u32 kPatternsOffset = 0xd7c, kTrackBytes = 0x53f44, kPatternBytes = 0x53f4;
const u32 kSceneOffset = 0x98, kSceneBytes = 33, kSceneByte = 6;
const u32 kPaste = 0x8d585b90, kRefresh = 0x8d587668, kPublish = 0x8d597730;
// CC 108 to 123, values 1 to 16. Stock's own handler dispatches 1, 7, 9, 10, 12
// to 47, 64 and 80 to 107, so it does nothing with these numbers: a track CC is
// never also a stock CC, and a launch cannot change sustain or a parameter.
const u32 kFirstCc = 108, kTracks = 16, kPatterns = 16;

// One request is enough: a controller repeats a press, and a second request
// would only paste the same pattern twice. The MIDI task writes this and the
// controller path clears it; one word, so no read is torn.
volatile bool waiting;
u32 pending_number, pending_value;

u32 block(u32 project, u32 track) { return project + kPatternsOffset + track * kTrackBytes; }
// How many patterns the track holds: the count word after its 16 records.
u32 holds(u32 project, u32 track) { return word(block(project, track) + kPatterns * kPatternBytes); }

void launch(u32 controller, u32 project, u32 track, u32 index) {
    const u32 live = project + kSceneOffset + byte(project + kSceneByte) * kSceneBytes;
    if (byte(live + track) == index) return;  // already playing: no paste, no re-trigger
    u8 record[kSceneBytes];
    for (u32 i = 0; i < kSceneBytes; ++i) record[i] = byte(live + i);
    record[track] = static_cast<u8>(index);
    stock<void(const void*)>(kPaste)(record);
    stock<void(u32)>(kRefresh)(track);
    // The same refresh stock runs after pasting a pattern: publish sound, sample
    // assignments and sequencer iterators at the current clock time.
    stock<void(u32, u32)>(kPublish)(controller, track);
}
}

void control_change(u32 number, u32 value) {
    if (number < kFirstCc || number >= kFirstCc + kTracks) return;
    if (!value || value > kPatterns) return;
    if (waiting) return;
    pending_number = number;
    pending_value = value;
    waiting = true;
}

void controller_update(u32 controller) {
    if (!waiting) return;
    waiting = false;
    const u32 project = word(kProject);
    // No project, or one still loading: the record the paste writes is not there.
    if (!project || word(kProject + 4)) return;
    const u32 track = pending_number - kFirstCc, index = pending_value - 1;
    // A pattern the track does not hold is ignored. The paste would not refuse it:
    // it clamps to the last pattern, which would play the wrong one.
    if (index >= holds(project, track)) return;
    launch(controller, project, track, index);
}

}}}

// 8d58e712, stock's control-change handler: the CC number and its value.
void sdk_pattern_cc_control_change(opxy::u32 number, opxy::u32 value) {
    opxy::platform::pattern_cc::control_change(number, value);
}

// 8d5986c0, stock's controller update: one paste a frame, if a launch waits.
void sdk_pattern_cc_controller_update(opxy::u32 controller) {
    opxy::platform::pattern_cc::controller_update(controller);
}
