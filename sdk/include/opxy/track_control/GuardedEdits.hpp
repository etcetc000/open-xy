/// @file
/// @brief Compare saved instrument values and restore confirmed edits on the GUI thread.
#pragma once
#include <opxy/hardware/Track.hpp>
#include <opxy/hardware/TrackParameter.hpp>
#include <opxy/track_control/InstrumentLayout.hpp>

namespace opxy {
namespace detail {
struct EditAccess;
}
inline namespace v2 {
namespace track_control {
/// One saved parameter and its opaque origin. Copy only within a running project.
/// A default instance grants no access. Never put this in project or preset data.
class StoredEdit {
public:
    /// @return Saved value in native units, or a single unpacked Shift field.
    constexpr i32 value() const
    {
        return value_;
    }

    /// @return Value before the first confirmed write in this chain.
    constexpr i32 original() const
    {
        return original_;
    }

    /// @return True for a successful write receipt. The host still checks freshness.
    constexpr bool confirmed() const
    {
        return confirmed_;
    }

    /// @param other Another read or result.
    /// @return True for the same project, controller assignment, scene and host pattern.
    constexpr bool sameContext(const StoredEdit& other) const
    {
        return assignment_ && assignment_ == other.assignment_ && scene_ == other.scene_ &&
               host_ == other.host_ && hostCount_ == other.hostCount_;
    }

    /// @param other Another read or result, possibly in a different scene.
    /// @return True for the same assignment, instrument, allocation and models.
    constexpr bool samePattern(const StoredEdit& other) const
    {
        return assignment_ && assignment_ == other.assignment_ && pattern_ == other.pattern_ &&
               track_ == other.track_ && slot_ == other.slot_;
    }

    /// @param other Another read or successful edit, possibly in a different scene.
    /// @return True for the same pattern field, value and tracked edit revision.
    /// A matching value alone cannot detect an intervening edit and undo.
    constexpr bool sameRevision(const StoredEdit& other) const
    {
        return samePattern(other) && field_ == other.field_ && revision_ == other.revision_ &&
               value_ == other.value_;
    }

private:
    friend struct opxy::detail::EditAccess;
    u32 assignment_{}; ///< Continuous controller and project lifetime.
    u32 pattern_{};    ///< Allocation and model revision.
    u32 frame_{};      ///< Borrowed read lifetime. Confirmed receipts persist across callbacks.
    u32 revision_{};   ///< Latest observed write to this field.
    i32 original_{};   ///< Starting value across successive confirmed updates.
    i32 value_{};      ///< Expected current saved value.
    u8 scene_{};       ///< Source scene.
    u8 host_{};        ///< Selected AUX pattern.
    u8 hostCount_{};   ///< Host allocation extent.
    u8 track_{};       ///< Instrument index.
    u8 slot_{};        ///< Instrument pattern index.
    u8 field_{};       ///< Ordinary word or logical Shift field.
    bool confirmed_{}; ///< Set only after a successful change.
};

/// Called once per accepted request in queue order after control returns.
/// The tag belongs to the caller. A rejected request carries an empty result.
/// A successful restore consumes its receipt. Only a successful write grants another.
using EditResult = void (*)(u32 tag, bool applied, const StoredEdit& result);

/// Borrowed GUI interface. Only the current controller callback can queue edits.
/// Reads and submissions are bounded and allocation-free.
class GuardedEdits {
public:
    /// @param track Instrument whose mapping is needed, including a background route.
    /// @return A copy without changing the visible bank. Requires instrumentMapping.
    [[nodiscard]] core::Optional<InstrumentLayout> layout(hardware::InstrumentTrack track) const
    {
        InstrumentLayout view{};
        if (layout_ && layout_(frame_, track.number() - 1, view)) {
            return core::Optional<InstrumentLayout>{view};
        }
        return {};
    }

    /// Read the selected instrument pattern's M3 switch independently of its model.
    /// No value is available outside this callback or during a pattern handoff.
    /// @param track Instrument whose active pattern supplies the switch.
    /// @return Its enabled state, or an empty result if unavailable.
    [[nodiscard]] core::Optional<bool> filterActive(hardware::InstrumentTrack track) const
    {
        return filter_ ? filter_(frame_, track.number() - 1) : core::Optional<bool>{};
    }

    /// @param track Instrument being considered for a write or restore.
    /// @return Muted state, absent outside the originating callback. A write still rechecks.
    [[nodiscard]] core::Optional<bool> isMuted(hardware::InstrumentTrack track) const
    {
        return muted_ ? muted_(frame_, track.number() - 1) : core::Optional<bool>{};
    }

    /// @param track Instrument to read.
    /// @param word Ordinary instrument word, excluding SDK-owned words.
    /// @return A coherent saved value, empty if the context or word is unavailable.
    [[nodiscard]] core::Optional<StoredEdit> read(hardware::InstrumentTrack track,
                                                  hardware::TrackWord word) const
    {
        return read_ && word.index() < kFirstShift ? read_(frame_, track.number() - 1, word.index())
                                                   : core::Optional<StoredEdit>{};
    }

    /// @param track Instrument to read.
    /// @param entry Registered Shift field, zero through seven.
    /// @return A single field or its declared default, empty for an absent control.
    [[nodiscard]] core::Optional<StoredEdit> readShift(hardware::InstrumentTrack track,
                                                       u32 entry) const
    {
        return read_ && entry < 8 ? read_(frame_, track.number() - 1, kFirstShift + entry)
                                  : core::Optional<StoredEdit>{};
    }

    /// @param source Read from this callback or the last receipt for a continuing sweep.
    /// @param value Changed nonnegative word or valid Shift value. Unchanged writes are refused.
    /// @param tag Machine-provided identifier returned unchanged.
    /// @param result Required GUI completion callback. Copy any receipt before returning.
    /// @return True when queued. False means no write and no callback.
    [[nodiscard]] bool write(const StoredEdit& source, i32 value, u32 tag, EditResult result) const
    {
        return submit_ && result && value >= 0 &&
               submit_(frame_, source, value, false, tag, result);
    }

    /// @param receipt Last confirmed write, bound to its original pattern and field.
    /// @param tag Machine-provided identifier returned unchanged.
    /// @param result Required GUI completion callback.
    /// @return True when queued. The original pattern may have left the active scene.
    [[nodiscard]] bool restore(const StoredEdit& receipt, u32 tag, EditResult result) const
    {
        return submit_ && result && receipt.confirmed() &&
               submit_(frame_, receipt, receipt.original(), true, tag, result);
    }

    /// @param receipt Last confirmed write to accept as the permanent value.
    /// @return True when the receipt was retired. No parameter is written.
    [[nodiscard]] bool keep(const StoredEdit& receipt) const
    {
        return keep_ && receipt.confirmed() && keep_(frame_, receipt);
    }

private:
    friend struct opxy::detail::EditAccess;
    friend class Overlay;
    static constexpr u32 kFirstShift = 36; ///< Logical field indices follow the ordinary words.
    /// Query the instrument mapping without changing banks.
    bool (*layout_)(u32, u32, InstrumentLayout&){};
    /// Read-only M3 switch. Excluded from edits.
    core::Optional<bool> (*filter_)(u32, u32){};
    /// Read mute state for the current callback.
    core::Optional<bool> (*muted_)(u32, u32){};
    /// Retire one outstanding restore right.
    bool (*keep_)(u32, const StoredEdit&){};
    u32 frame_{}; ///< Expires as soon as the control callback returns.
    /// Read one saved value.
    core::Optional<StoredEdit> (*read_)(u32, u32, u32){};
    /// Reserve one slot.
    bool (*submit_)(u32, const StoredEdit&, i32, bool, u32, EditResult){};
};
} // namespace track_control
} // namespace v2
} // namespace opxy
