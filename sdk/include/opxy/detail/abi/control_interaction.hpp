/// @file

#pragma once
#include <opxy/ui/ControlEvent.hpp>

namespace opxy {
namespace control_interaction {
namespace detail {
/// Stored representation used when exchanging this data with stock.
struct Record {
    /// Firmware machine number in the current selection.
    u32 engine;
    /// Event retained until dispatch.
    Event event;
};
/// Storage shared across callbacks. Readers observe only completed publications.
struct Bank {
    u32 serial,    /**< Wrapping event counter used to distinguish updates. */
        available; /**< Whether the producer supplied current data. */
    /// Fixed storage for tracks in last-touch display feedback.
    Record tracks[8];
    /// @brief Publish the current record for last-touch display feedback.
    /// @param engine Firmware engine assigned by this layout.
    /// @param track Zero-based stock track index.
    /// @param physical Physical control position before parameter remapping.
    /// @param parameter Slot in saved parameter order.
    /// @param value Source value in the caller's representation.
    /// @return False if `!engine || track >= 8 || physical >= 4 || parameter >= 8 || value < 0` or
    /// a
    ///     subsequent check fails.
    OPXY_ALWAYS_INLINE bool publish(u32 engine, u32 track, u32 physical, u32 parameter, i32 value)
    {
        if (!engine || track >= 8 || physical >= 4 || parameter >= 8 || value < 0) {
            return false;
        }
        ++serial;
        if (!serial) {
            ++serial;
        }
        tracks[track] = Record{engine, Event{1, serial, track, physical, parameter, value}};
        return true;
    }
    /// @brief Cursor used for the next transfer.
    /// @param engine Firmware engine assigned by this layout.
    /// @param track Zero-based stock track index.
    /// @return Computed event for this operation.
    OPXY_ALWAYS_INLINE Event read(u32 engine, u32 track) const
    {
        if (!available || !engine || track >= 8) {
            return Event{};
        }
        if (tracks[track].engine != engine) {
            return Event{1, 0, track, 0, 0, 0};
        }
        return tracks[track].event;
    }
};
/// @brief Resolve native latest for last-touch display feedback.
/// @param track Zero-based stock track index.
/// @return Computed event for this operation.
Event native_latest(u32 track);
#if !defined(__bfin__)
/// @brief Resolve preview bank for last-touch display feedback.
/// @return Reference into the active last-touch display feedback state.
inline Bank& preview_bank()
{
    static Bank bank = {};
    return bank;
}
#endif
} // namespace detail
} // namespace control_interaction
} // namespace opxy
