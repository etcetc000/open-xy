/// @file
/// @brief Read-only instrument mapping for the selected M1 controller.
#pragma once

#include <opxy/hardware/Track.hpp>
#include <opxy/hardware/TrackParameter.hpp>

namespace opxy {
inline namespace v2 {
namespace track_control {
/// Destination captured with a turn. Exactly one kind applies.
struct EngineTarget {
    /// Distinguish an empty position from a gesture with no M1 metadata.
    enum class Kind : u8 {
        Unmapped, ///< Outside M1 or the adapter did not request mapping.
        Empty,    ///< Deliberate gap. No parameter may be edited.
        Word,     ///< Ordinary engine control, including a fine turn.
        Shift,    ///< Registered Shift field. Its index is separate from the engine words.
        Native,   ///< The sampler or drum page handles this Shift control.
    };

    Kind kind{};                                ///< How to interpret this event.
    core::Optional<hardware::TrackWord> word{}; ///< Present only for Word.
    u8 field{};                                 ///< Zero-based Shift entry, only for Shift.
    u8 choices{};      ///< Discrete count when available. Zero for an amount or unknown steps.
    u8 defaultValue{}; ///< Shift default as a choice index or amount from 0 to 100.
};

/// Engine words for one physical position. A missing word is a blank position.
struct EnginePosition {
    core::Optional<hardware::TrackWord> primary{}; ///< First bank.
    core::Optional<hardware::TrackWord>
        alternate{}; ///< Second bank. Shared positions repeat the primary.
    core::Optional<hardware::TrackWord>
        visible{}; ///< Actual selection, including independent cycles.
};

/// One registered Shift control. A blank entry has no value.
struct ShiftControl {
    u8 choices{};      ///< Zero for an amount, otherwise 2 to 128 choices.
    u8 defaultValue{}; ///< Default amount from 0 to 100 or zero-based choice index.
};

/// A copy of the M1 layout. Identity numbers are local to the current build.
struct InstrumentLayout {
    hardware::InstrumentTrack track{hardware::InstrumentId::Track1}; ///< Selected instrument.
    u32 engine{};                  ///< Engine identity, for comparison within the current project.
    u32 filter{};                  ///< Selected pattern's filter model.
    u32 scramble{};                ///< Wrapping per-track serial. Compare for inequality.
    EnginePosition positions[4]{}; ///< Physical order K1 through K4.
    u8 choices[8]{};               ///< Choice counts indexed by engine word, zero if unspecified.
    core::Optional<ShiftControl> shift[8]{}; ///< Both Shift banks, including gaps.
    u8 shiftCount{};      ///< Length of the declared Shift row including placeholders.
    u8 nativeShift{};     ///< Per-position mask of special sampler and drum Shift actions.
    bool registered{};    ///< True when a ready SDK control table supplies this layout.
    bool hasAlternates{}; ///< A bank change can select a different row.
    bool secondBank{};    ///< The active Shift bank, also true for mixed alternate selections.

    /// @param encoder Physical encoder, before parameter remapping.
    /// @param shifted Shift state at the time of the turn.
    /// @return One destination. A Shift gap never falls through to the underlying word.
    constexpr EngineTarget target(hardware::Encoder encoder, bool shifted) const
    {
        const auto i = static_cast<u32>(encoder);
        if (i >= 4) {
            return {};
        }
        using Kind = EngineTarget::Kind;
        if (shifted && (nativeShift & (1u << i))) {
            return {Kind::Native};
        }
        if (shifted && shiftCount) {
            const auto field = static_cast<u8>(i + (secondBank ? 4 : 0));
            if (field >= shiftCount || !shift[field]) {
                return {Kind::Empty};
            }
            const auto entry = shift[field].value();
            return {Kind::Shift, {}, field, entry.choices, entry.defaultValue};
        }
        const auto word = positions[i].visible;
        if (!word || word.value().index() >= 8) {
            return {Kind::Empty};
        }
        return {Kind::Word, word, 0, choices[word.value().index()]};
    }
};
} // namespace track_control
} // namespace v2
} // namespace opxy
