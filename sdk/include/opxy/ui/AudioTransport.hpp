/// @file
#pragma once
#include <opxy/ui/AudioSnapshot.hpp>
#include <opxy/ui/Drawing.hpp>
namespace opxy {
/// Upper bound on published 32-bit words per snapshot.
const u32 audio_transport_capacity = 256;
namespace draw {
// A display declaring audioTransport with at most 16 words and no audioReset.
// A zero count means no snapshot, distinct from a valid snapshot of zero words.
/// Short display snapshot with up to 16 published words.
struct AudioInput : Input {
    /// Audio payload borrowed for the current display call.
    u32 audio_words[telemetry_capacity];
    /// Valid words in this snapshot, zero without a delivery.
    u32 audio_count;
};
static_assert(sizeof(AudioInput) == sizeof(Input) + 4 * telemetry_capacity + 4,
              "Audio drawing input layout");
// A display declaring audioTransport with more than 16 words or audioReset:
// the drawing input, then the snapshot and its reset handshake.
/// Wide snapshot with a producer sequence and reset handshake.
struct TelemetryInput : Input {
    /// Audio payload borrowed for the current display call.
    u32 audio_words[audio_transport_capacity];
    u32 audio_count,             ///< Valid words in this snapshot, zero without a delivery.
        audio_sequence,          ///< Producer generation identifying a newly delivered snapshot.
        audio_requested_command, ///< Most recent reset token submitted by the display.
        audio_applied_command;   ///< Last reset token acknowledged by the producer.
    /// True when the machine declared a reset consumer.
    u32 audio_reset_supported;
    /// Mailbox for the next reset token.
    mutable u32 audio_reset_request;
    /// @brief Submit a reset only when supported and no request remains outstanding.
    /// @param target Requested reset destination.
    /// @return False when unsupported or another reset is pending.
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
