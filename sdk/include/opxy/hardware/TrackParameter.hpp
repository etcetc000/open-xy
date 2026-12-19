/// @file
#pragma once
#include <opxy/core/Optional.hpp>
#include <opxy/core/Types.hpp>

namespace opxy::hardware {
/// A raw word can be inspected even if its meaning is still unknown.
class TrackWord {
public:
    /// @param parameter A confirmed instrument control.
    constexpr TrackWord(TrackParameter parameter) : index_(static_cast<u8>(parameter))
    {
    }

    /// @param index Zero-based word number.
    /// @return The word if within the live track record.
    static constexpr core::Optional<TrackWord> fromIndex(u32 index)
    {
        if (index >= kTrackWords) {
            return {};
        }
        return core::Optional<TrackWord>{TrackWord{static_cast<u8>(index)}};
    }

    /// @return Zero-based word number.
    constexpr u32 index() const
    {
        return index_;
    }

private:
    /// @brief Bind a validated track word to the current firmware layout.
    /// @param index Zero-based position within the declared capacity.
    constexpr explicit TrackWord(u8 index) : index_(index)
    {
    }
    /// Checked zero-based firmware index.
    u8 index_;
};
static_assert(sizeof(TrackWord) == 1);

/// Strength of the evidence for a word meaning.
enum class Confidence : u8 {
    Verified, ///< Confirmed against the firmware contract.
    Observed, ///< Recorded from a running device.
    Inferred, ///< Derived from code and awaiting direct measurement.
    Unknown,  ///< No reliable interpretation established.
};

/// Describes instrument words. Auxiliary tracks can interpret them differently.
struct TrackWordInfo {
    /// Reliability of the corresponding name.
    Confidence confidence;
    /// The sequencer has a lock slot for this word.
    bool hasLockSlot;
    /// The SDK owns this word. Do not overlay it.
    bool reservedBySdk;
    /// Repository path with a source anchor.
    const char* provenance;
};

/// Query metadata at compile time to avoid linking reference strings on the device.
/// @param word A checked word or confirmed parameter.
/// @return Profile facts, including a pointer to supporting evidence.
constexpr TrackWordInfo info(TrackWord word)
{
    switch (word.index()) {
#include <opxy/hardware/word_info.inc>
        default:
            return {Confidence::Unknown, false, true, ""};
    }
}
} // namespace opxy::hardware

namespace opxy {
namespace control {
/// Total number of instrument and auxiliary track slots.
const u32 all_tracks = hardware::kAllTracks;
} // namespace control
} // namespace opxy
