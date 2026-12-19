/// @file
#pragma once
#include <opxy/ui/ScreenInput.hpp>

namespace opxy {
namespace draw {
// Store a zero-initialized NoteTracker in DisplayState. Events describe changes
// between frames, not a queue. Reset/track changes establish a baseline, even
// when notes are already held. An unavailable snapshot also clears the baseline.
/// Changes since the previous valid snapshot of this track.
struct NoteEvents {
    bool hold_started, ///< First held note after an idle interval.
        hold_ended,    ///< Last held note released since the previous snapshot.
        note_released; ///< At least one note ended since the previous snapshot.
};
/// Detect note edges across GUI frames without replaying a previous track's events.
struct NoteTracker {
    u32 initialized, ///< A previous snapshot exists for comparison.
        track,       ///< Previous track used to reject unrelated transitions.
        held_notes, ///< Number of keys currently down, with values above 128 indicating unavailable
                    ///< data.
        note_off_serial; ///< Wrapping release counter for the current track.
    /// @brief Forget the previous track and establish a fresh baseline next frame.
    void reset()
    {
        initialized = 0;
    }
#if defined(OPXY_SDK_V2)
    /// @brief Compare the latest held count and release counter with the previous frame.
    /// @param input Snapshot borrowed for this callback.
    /// @return Observed transitions, empty after a reset or track change.
    NoteEvents update(const ScreenInput& input)
    {
        return update(opxy::detail::abi::ScreenAccess::snapshot(input));
    }
#endif
    /// @brief Compare the latest held count and release counter with the previous frame.
    /// @param input Snapshot borrowed for this callback.
    /// @return Observed transitions, empty after a reset or track change.
    NoteEvents update(const Input& input)
    {
        NoteEvents events = {};
        if (input.held_notes > 128) {
            initialized = 0;
            return events;
        }
        if (initialized && track == input.track) {
            events.hold_started = !held_notes && input.held_notes;
            events.hold_ended = held_notes && !input.held_notes;
            events.note_released = note_off_serial != input.note_off_serial;
        }
        initialized = 1;
        track = input.track;
        held_notes = input.held_notes;
        note_off_serial = input.note_off_serial;
        return events;
    }
};
} // namespace draw
} // namespace opxy

namespace opxy::ui {
/// Preserve the existing display state layout and event semantics.
/// @see mmens and felt for note-driven displays.
using draw::NoteEvents;
using draw::NoteTracker;
} // namespace opxy::ui
