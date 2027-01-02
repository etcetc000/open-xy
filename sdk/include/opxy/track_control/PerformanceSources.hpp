/// @file
/// @brief Callback-scoped AUX encoder, modulation and performance input.
#pragma once
#include <opxy/core/Optional.hpp>
#include <opxy/core/Types.hpp>
#include <opxy/hardware/Encoder.hpp>

namespace opxy {
namespace detail {
struct PerformanceAccess;
}
inline namespace v2 {
namespace track_control {
/// Physical AUX gestures accumulated since the last GUI callback.
struct AuxGestures {
    u32 clicks{};         ///< One bit per encoder, K1 in the low bit.
    u32 repeated{};       ///< Pressed more than once in the same interval.
    i32 turns[4]{};       ///< Signed movement at each physical position, saturated to 16 bits.
    i32 plain[4]{};       ///< Movement received without Shift.
    i32 modified[4]{};    ///< Movement received with Shift.
    u32 modifiedClicks{}; ///< Clicks made with Shift down, even if released before the callback.
};

/// Read-only state of a primary AUX control.
struct HostLane {
    i32 value{};      ///< Displayed value including modulation, in native units.
    bool hasLocks{};  ///< At least one of the pattern's steps locks this parameter.
    bool lfoTarget{}; ///< The enabled shared LFO targets this parameter.
};

/// A held contact always finishes with the receiver that took its start.
struct PitchContact {
    i32 pressure{}; ///< Signed pressure, clamped to +/-8191. Zero is neutral.
    bool owned{};   ///< Pressure is available, including neutral.
    bool waiting{}; ///< Ownership changes at the next neutral contact.
    // Preserve short taps, even if the latest pressure is already zero.
    u8 starts{};   ///< Up to eight owned contact starts since the last read.
    u8 positive{}; ///< Direction bits in arrival order, oldest at bit zero.
};

/// One unique AUX controller on the GUI thread. Borrow only during control().
/// Renew each requested input every tick. Only a physical turn can authorize edit().
class PerformanceSources {
public:
    /// @return Physical gestures once. Also request the next interval's gestures.
    [[nodiscard]] AuxGestures gestures() const
    {
        return gestures_ ? gestures_(token_) : AuxGestures{};
    }

    /// @param cc One parameter CC from 12 to 47 on the host's routed MIDI track.
    /// @return Latest matching 7-bit value once. First call selects the next interval's CC.
    [[nodiscard]] core::Optional<u32> midi(u32 cc) const
    {
        return midi_ && cc >= kFirstCc && cc <= kLastCc ? midi_(token_, cc) : core::Optional<u32>{};
    }

    /// @param request Claim the pad at neutral, or return it after the held contact.
    /// @return Pad status and the current signed pressure while owned.
    [[nodiscard]] PitchContact pad(bool request) const
    {
        return pad_ ? pad_(token_, request) : PitchContact{};
    }

    /// @param encoder Physical position of the primary AUX parameter.
    /// @return Current lock and LFO state. Empty if access has expired.
    [[nodiscard]] core::Optional<HostLane> lane(hardware::Encoder encoder) const
    {
        return lane_ ? lane_(token_, static_cast<u32>(encoder)) : core::Optional<HostLane>{};
    }

    /// @param encoder Physical M1 position returned by gestures().
    /// @param value New nonnegative parameter word after applying the machine's sensitivity.
    /// @return True when submitted once to the stock editor. Stock decides whether to record.
    [[nodiscard]] bool edit(hardware::Encoder encoder, i32 value) const
    {
        return edit_ && edit_(token_, static_cast<u32>(encoder), value);
    }

private:
    friend struct opxy::detail::PerformanceAccess;
    static constexpr u32 kFirstCc = 12; ///< First stock parameter CC.
    static constexpr u32 kLastCc = 47;  ///< Last stock parameter CC.
    u32 token_{};                       ///< Current controller invocation.
    /// Read and renew the physical control request.
    AuxGestures (*gestures_)(u32){};
    /// Consume the pending MIDI input.
    core::Optional<u32> (*midi_)(u32, u32){};
    /// Request or release pitch contact ownership.
    PitchContact (*pad_)(u32, bool){};
    /// Read one primary AUX lane.
    core::Optional<HostLane> (*lane_)(u32, u32){};
    /// Consume permission for an actual physical turn.
    bool (*edit_)(u32, u32, i32){};
};
} // namespace track_control
} // namespace v2
} // namespace opxy
