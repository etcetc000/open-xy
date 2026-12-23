/// @file
#pragma once
#include <opxy/core/Optional.hpp>
#include <opxy/core/Types.hpp>

namespace opxy::hardware {
/// Instrument buttons are numbered 1 through 8 on the panel.
class InstrumentTrack {
public:
    /// Identifier for one of the eight instrument buttons.
    using Id = InstrumentId;

    /// @param id Instrument button.
    constexpr explicit InstrumentTrack(Id id) : id_(id)
    {
    }

    /// Convert a panel number, rejecting auxiliary tracks and zero.
    /// @param number One-based panel number.
    /// @return The instrument if the button exists.
    static constexpr core::Optional<InstrumentTrack> fromNumber(u32 number)
    {
        if (number == 0 || number > kInstrumentTracks) {
            return {};
        }
        return core::Optional<InstrumentTrack>{InstrumentTrack{static_cast<Id>(number - 1)}};
    }

    /// @return The typed track identifier.
    constexpr Id id() const
    {
        return id_;
    }

    /// @return The one-based panel number.
    constexpr u32 number() const
    {
        return static_cast<u32>(id_) + 1;
    }

private:
    /// Typed panel identifier validated on construction.
    Id id_;
};

/// An auxiliary role, such as Brain or external CV.
class AuxTrack {
public:
    /// Firmware identifier for one auxiliary role.
    using Id = AuxId;

    /// @param id Auxiliary role.
    constexpr explicit AuxTrack(Id id) : id_(id)
    {
    }

    /// @return The typed track identifier.
    constexpr Id id() const
    {
        return id_;
    }

private:
    /// Typed panel identifier validated on construction.
    Id id_;
};

/// A track of either kind, encoded in one byte as its firmware index.
class Track {
public:
    /// @param track An instrument to use in an all-track API.
    constexpr Track(InstrumentTrack track) : index_(static_cast<u8>(track.id()))
    {
    }

    /// @param track An auxiliary role to use in an all-track API.
    constexpr Track(AuxTrack track) : index_(static_cast<u8>(track.id()))
    {
    }

    /// Use at a firmware or v1 boundary. Validate before narrowing to a byte.
    /// @param index Raw zero-based index.
    /// @return A track only for indices 0 through 15.
    static constexpr core::Optional<Track> fromFirmwareIndex(u32 index)
    {
        if (index >= kAllTracks) {
            return {};
        }
        return core::Optional<Track>{Track{static_cast<u8>(index)}};
    }

    /// @return True for the eight instrument slots.
    constexpr bool isInstrument() const
    {
        return index_ < kInstrumentTracks;
    }

    /// @return True for auxiliary roles.
    constexpr bool isAux() const
    {
        return !isInstrument();
    }

    /// @return A button for an instrument, otherwise empty.
    constexpr core::Optional<InstrumentTrack> asInstrument() const
    {
        return InstrumentTrack::fromNumber(index_ + 1u);
    }

    /// @return The auxiliary role, otherwise empty.
    constexpr core::Optional<AuxTrack> asAux() const
    {
        if (!isAux()) {
            return {};
        }
        return core::Optional<AuxTrack>{AuxTrack{static_cast<AuxId>(index_)}};
    }

    /// @return Zero-based index for v1 and stock records.
    constexpr u32 firmwareIndex() const
    {
        return index_;
    }

private:
    /// @brief Construct a track after validating the firmware index.
    /// @param index Zero-based position within the declared capacity.
    constexpr explicit Track(u8 index) : index_(index)
    {
    }
    /// Checked zero-based firmware index.
    u8 index_;
};

static_assert(sizeof(Track) == 1 && sizeof(InstrumentTrack) == 1 && sizeof(AuxTrack) == 1);
} // namespace opxy::hardware

namespace opxy {
namespace control {
/// Instrument tracks 0..7, which machines steer; all 16 tracks, aux tracks 8..15 included, which
///     they read; and stock's live parameter words for each: the engine's eight controls (0..7),
///     then stock's own track parameters in stock's units. Every live value is non-negative.
const u32 tracks = hardware::kInstrumentTracks;
} // namespace control
} // namespace opxy
