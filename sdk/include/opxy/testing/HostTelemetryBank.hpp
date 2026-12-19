/// @file
#pragma once
#include <opxy/ui/AudioTransport.hpp>

namespace opxy {
// Serialized host/worklet bank. Native uses the qualified role-local protocol
// bank instead. A host snapshot runs between audio quanta, never during render.
/// Serialized host snapshot storage. Take snapshots between audio blocks.
template <u32 Words, u32 Mode, bool Reset, u32 Prefix = 1> struct HostTelemetryBank {
    static_assert(Words > 0 && Words <= audio_transport_capacity && Mode <= 2,
                  "Invalid telemetry contract");
    static_assert((Mode != 1 || Words == 1) &&
                      (Mode != 2 || (Prefix >= 1 && Prefix <= 24 && Words > Prefix)),
                  "Packed-only or mixed telemetry extent");
    /// Storage owned by the host and borrowed for this callback.
    volatile u32 words[8][Words];
    volatile u32 requested[8], ///< Most recent reset token submitted by the display.
        applied[8],            ///< Last reset token acknowledged by the producer.
        targets[8];            ///< Reset destinations by instrument track.
    u32 sequences[8],          ///< Delivery generations by instrument track.
        commands;              ///< Ordered geometry operations starting with a move.
    /// @brief Bind a test render to the specified track's publication bank.
    /// @param track Track receiving this operation.
    /// @param frame Host audio block shared by all active voices.
    /// @param valid True when the host supplies a block index.
    /// @return Borrowed producer view, disabled for a track outside the bank.
    AudioContext context(u32 track, u32 frame = 0, bool valid = false)
    {
        return track < 8
                   ? AudioContext(track, words[track], Words, Reset ? &requested[track] : nullptr,
                                  Reset ? &applied[track] : nullptr,
                                  Reset ? &targets[track] : nullptr, frame, valid)
                   : AudioContext(8, nullptr, 0);
    }
    /// @brief Submit a host-side reset and return zero when rejected.
    /// @param track Track receiving this operation.
    /// @param target Requested reset destination.
    /// @return Reset token, zero when unsupported or still pending.
    u32 request_reset(u32 track, u32 target = 1)
    {
        if (!Reset || track >= 8 || !target) {
            return 0;
        }
        if (requested[track] && requested[track] != applied[track]) {
            return requested[track];
        }
        if (!++commands) {
            ++commands;
        }
        targets[track] = Mode == 2 ? target : 1;
        requested[track] = commands;
        return commands;
    }
    /// @brief Copy a host snapshot between render blocks.
    /// @param track Track receiving this operation.
    /// @param output Caller-owned destination.
    /// @param capacity Storage available to the caller, including any terminator.
    /// @return Number of published words copied to the host.
    u32 take(u32 track, u32* output, u32 capacity)
    {
        for (u32 i = 0; i < capacity; ++i) {
            output[i] = 0;
        }
        if (track >= 8 || capacity < Words) {
            return 0;
        }
        for (u32 i = 0; i < Words; ++i) {
            output[i] = words[track][i];
            if ((Mode == 1 && i == 0) || (Mode == 2 && i < Prefix)) {
                words[track][i] = 0;
            }
        }
        if (!++sequences[track]) {
            ++sequences[track];
        }
        return Words;
    }
    /// @param track Track receiving this operation.
    /// @return The generation of the most recent delivery.
    u32 sequence(u32 track) const
    {
        return track < 8 ? sequences[track] : 0;
    }
    /// @param track Track receiving this operation.
    /// @return The last reset token submitted by this host.
    u32 requested_command(u32 track) const
    {
        return track < 8 ? requested[track] : 0;
    }
    /// @param track Track receiving this operation.
    /// @return The last token acknowledged by the simulated producer.
    u32 applied_command(u32 track) const
    {
        return track < 8 ? applied[track] : 0;
    }
};
} // namespace opxy
