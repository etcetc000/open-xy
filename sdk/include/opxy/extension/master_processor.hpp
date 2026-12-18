// One selectable stereo master processor; independent of its algorithm or UI.
#pragma once
#include <opxy/hardware/audio_format.hpp>
namespace opxy {
namespace master {
const u32 frames = block_frames, sample_rate = hardware::kSampleRate;
struct Processor {
    const char* label;
    void (*reset)(); // Audio role, bounded/no allocation: discard all retained audio.
    void (*prepare)(Parameters parameters);
    void (*process)(i32* left, i32* right);
};
} // namespace master
} // namespace opxy
