/// @file
#pragma once
#include <opxy/core/Types.hpp>

namespace opxy {
// Read-only view of the sample the stock allocator assigned to a voice: 16-bit
// PCM, with left/right interleaved per frame when channels == 2. frames == 0
// means no usable sample; engines then output silence.
/// Read-only PCM storage borrowed from the host while the sample remains assigned.
struct SampleView {
    /// Interleaved read-only PCM, valid for the assignment.
    const i16* data;
    /// Frame count, independent of channel count.
    u32 frames;
    /// Sampling frequency in frames per second.
    u32 rate;
    /// Number of interleaved channels, one or two.
    u32 channels;
};

/// @param view Borrowed view of the current snapshot.
/// @param frame Retained display frame for this GUI update.
/// @param channel Audio-board destination from 0 through 14.
/// @return One channel from an interleaved source frame.
inline i16 sample_at(const SampleView& view, u32 frame, u32 channel = 0)
{
    if (frame >= view.frames) {
        return 0;
    }
    return view.data[frame * view.channels + (channel < view.channels ? channel : 0)];
}
} // namespace opxy
