/// @file
#pragma once
#include <opxy/core/Types.hpp>

namespace opxy {
// Advisory tempo and transport state, read by the SDK once per block.
// bpm_x10 == 0 means no valid tempo; ticks advance 96 per quarter note and
// only while playing.
/// Block-start estimate of session tempo and play position.
struct Transport {
    /// Tempo in tenths of BPM, zero when unavailable.
    u32 bpm_x10;
    /// Transport position in 96ths of a quarter note.
    u32 ticks96;
    /// Whether the sequencer is advancing.
    bool playing;
};
} // namespace opxy
