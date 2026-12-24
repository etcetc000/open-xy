/// @file
#pragma once
#include <opxy/core/Attributes.hpp>
#include <opxy/core/Types.hpp>
#include <opxy/detail/target/Endian.hpp>

namespace opxy {
/// Upper bound on published 32-bit words per snapshot.
const u32 telemetry_capacity = 16;
/// @brief Interpret the low 16 bits as signed.
/// @param word 32-bit value in the host representation.
/// @return Signed low half in the range -32768 through 32767.
static inline i32 telemetry_lane(u32 word)
{
    return (word & 0xffffu) < 0x8000u ? i32(word & 0xffffu) : i32(word & 0xffffu) - 65536;
}
/// @brief Combine two packed readings without carry between lanes.
/// @param a First operand.
/// @param b Second operand.
/// @return Saturated lane sums packed into a single word.
static inline u32 telemetry_packed_add(u32 a, u32 b)
{
    i32 low = telemetry_lane(a) + telemetry_lane(b);
    i32 high = telemetry_lane(a >> 16) + telemetry_lane(b >> 16);
    low = low < -32768 ? -32768 : low > 32767 ? 32767 : low;
    high = high < -32768 ? -32768 : high > 32767 ? 32767 : high;
    return (u32(low) & 0xffffu) | (u32(high) << 16);
}
// Owned producer storage, never a stock firmware pointer. Native GUI transport
// uses the explicit audioTransport extension; host consumers run between quanta. Authors
// publish a completed contribution, never retain/read shared pending state.
/// Bind the current voice to host-owned words and optional reset mailboxes.
class AudioContext {
    /// Producer-owned storage for the current block.
    volatile u32* words_;
    /// Number of writable words.
    u32 count_;
    /// Borrowed reset mailbox for the current voice, null when disabled.
    volatile u32* requested_;
    /// Borrowed reset mailbox for the current voice, null when disabled.
    volatile u32* applied_;
    /// Borrowed reset mailbox for the current voice, null when disabled.
    volatile u32* target_;

public:
    /// Track publishing this contribution, or the unassigned sentinel.
    const u32 track;
    // One frame ID per audio quantum, shared by all voices. Zero is valid.
    /// Host generation associated with this render block.
    const u32 frame_id;
    /// True if the host supplied a block identity.
    const bool frame_valid;
    // Borrowed only during an ordinary producer callback. Includes prepared
    // envelope/LFO amplitude, before velocity/default/note/output gain shaping.
    // Null means unavailable. Never retain this pointer after render returns.
    /// Borrowed stock gain curve for 64 frames, null outside a supported voice render.
    const i32* const prepared_amplitude64;
    OPXY_ALWAYS_INLINE
    /// @brief Bind the current voice to host-owned words and optional reset mailboxes.
    /// @param id Stable saved identifier.
    /// @param words Contiguous host-owned words.
    /// @param count Number of valid elements.
    /// @param requested Reset mailbox owned by the host.
    /// @param applied Reset mailbox owned by the host.
    /// @param target Requested reset destination.
    /// @param frame Retained display frame for this GUI update.
    /// @param frame_is_valid Whether the host supplied a frame identifier.
    /// @param amplitude Oscillator scale.
    AudioContext(u32 id, volatile u32* words, u32 count, volatile u32* requested = nullptr,
                 volatile u32* applied = nullptr, volatile u32* target = nullptr, u32 frame = 0,
                 bool frame_is_valid = false, const i32* amplitude = nullptr)
        : words_(words), count_(count), requested_(requested), applied_(applied), target_(target),
          track(id), frame_id(frame), frame_valid(frame_is_valid), prepared_amplitude64(amplitude)
    {
    }
    /// @brief Check for a reset still awaiting acknowledgment.
    /// @return Unacknowledged request token, or zero when idle.
    OPXY_ALWAYS_INLINE u32 pending_command() const
    {
        if (!requested_ || !applied_) {
            return 0;
        }
        const u32 request = *requested_;
        return request != *applied_ ? request : 0;
    }
    /// @return The producer target selected by the outstanding request.
    OPXY_ALWAYS_INLINE u32 pending_target() const
    {
        return pending_command() ? (target_ ? *target_ : 1) : 0;
    }
    /// @brief Acknowledge a completed reset so another request can be accepted.
    /// @param command Token being acknowledged.
    OPXY_ALWAYS_INLINE void command_applied(u32 command) const
    {
        if (requested_ && applied_ && command && command == *requested_) {
            *applied_ = command;
        }
    }
    /// @brief Replace one telemetry word. Later voices on this track can overwrite it.
    /// @param index Zero-based position within the declared capacity.
    /// @param value Source word before conversion.
    OPXY_ALWAYS_INLINE void publish_word(u32 index, u32 value) const
    {
        if (index < count_) {
            words_[index] = value;
        }
    }
    // Publish a contiguous span of packed signed16 sample pairs. Bounds are
    // checked once; an invalid first index writes nothing and never wraps.
    // A null source publishes zeros. Otherwise the source must contain two
    // readable samples per returned word and needs only signed16 alignment.
    // Like publish_word, call only inside the owned serialized audio callback.
    /// @brief Publish pairs of signed readings starting at the supplied word.
    /// @param first First destination word.
    /// @param samples Two readable signed samples per word.
    /// @param length Number of packed words requested.
    /// @return Words published before the end of the bank.
    OPXY_ALWAYS_INLINE u32 publish_packed16(u32 first, const i16* samples, u32 length) const
    {
        if (!words_ || first >= count_) {
            return 0;
        }
        const u32 available = count_ - first;
        const u32 count = length < available ? length : available;
        volatile u32* destination = words_ + first;
        if (opxy::detail::kLittleEndian && samples &&
            !(reinterpret_cast<__UINTPTR_TYPE__>(samples) & 3u)) {
            // memcpy preserves aliasing rules for an int16 source. The tested
            // alignment permits native word loads; the fallback handles 2-byte
            // aligned buffers without widening their readable extent.
            samples = static_cast<const i16*>(__builtin_assume_aligned(samples, 4));
            for (u32 i = 0; i < count; ++i) {
                u32 packed;
                __builtin_memcpy(&packed, samples, sizeof packed);
                *destination++ = packed;
                samples += 2;
            }
        } else if (samples) {
            for (u32 i = 0; i < count; ++i) {
                const u32 packed = u32(u16(samples[0])) | (u32(u16(samples[1])) << 16);
                *destination++ = packed;
                samples += 2;
            }
        } else {
            for (u32 i = 0; i < count; ++i) {
                *destination++ = 0;
            }
        }
        return count;
    }

    /// @brief Accumulate two signed lanes with independent saturation.
    /// @param index Zero-based position within the declared capacity.
    /// @param contribution Packed readings to accumulate.
    OPXY_ALWAYS_INLINE void add_packed16(u32 index, u32 contribution) const
    {
        if (index < count_) {
            words_[index] = telemetry_packed_add(words_[index], contribution);
        }
    }
};

} // namespace opxy
