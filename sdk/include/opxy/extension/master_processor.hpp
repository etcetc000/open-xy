/// @file
// One selectable stereo master processor; independent of its algorithm or UI.
#pragma once
#include <opxy/hardware/audio_format.hpp>
namespace opxy {
namespace master {
const u32 frames = block_frames,         ///< Frame count, independent of channel count.
    sample_rate = hardware::kSampleRate; ///< Sampling frequency in frames per second.
/// Extension callbacks for stereo master blocks. Audio callbacks must stay bounded.
struct Processor {
    /// Name shown on the master processing page.
    const char* label;
    /// Discard processing history when the host resets.
    void (*reset)(); // Audio role, bounded/no allocation: discard all retained audio.
    /// Prepare persistent processing state before playback.
    void (*prepare)(Parameters parameters);
    /// Process one audio block in place without allocating or blocking.
    void (*process)(i32* left, i32* right);
};
} // namespace master
} // namespace opxy
