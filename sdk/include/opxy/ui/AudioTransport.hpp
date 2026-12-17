#pragma once
#include <opxy/ui/AudioSnapshot.hpp>
#include <opxy/ui/drawing.hpp>
namespace opxy {
const u32 audio_transport_capacity = 256;
namespace draw {
// A display declaring audioTransport with at most 16 words and no audioReset.
// A zero count means no snapshot, distinct from a valid snapshot of zero words.
struct AudioInput : Input {
    u32 audio_words[telemetry_capacity];
    u32 audio_count;
};
static_assert(sizeof(AudioInput) == sizeof(Input) + 4 * telemetry_capacity + 4,
              "Audio drawing input layout");
// A display declaring audioTransport with more than 16 words or audioReset:
// the drawing input, then the snapshot and its reset handshake.
struct TelemetryInput : Input {
    u32 audio_words[audio_transport_capacity];
    u32 audio_count, audio_sequence, audio_requested_command, audio_applied_command;
    u32 audio_reset_supported;
    mutable u32 audio_reset_request;
    OPXY_ALWAYS_INLINE bool request_audio_reset(u32 target = 1) const
    {
        if (!target || !audio_reset_supported ||
            (audio_requested_command && audio_requested_command != audio_applied_command)) {
            return false;
        }
        audio_reset_request = target;
        return true;
    }
};
static_assert(sizeof(TelemetryInput) == sizeof(Input) + 4 * audio_transport_capacity + 24,
              "Telemetry drawing input layout");
} // namespace draw
} // namespace opxy
