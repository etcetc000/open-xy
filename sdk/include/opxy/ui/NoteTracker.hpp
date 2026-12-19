#pragma once
#include <opxy/ui/ScreenInput.hpp>

namespace opxy {
namespace draw {
// Store a zero-initialized NoteTracker in DisplayState. Events describe changes
// between frames, not a queue. Reset/track changes establish a baseline, even
// when notes are already held. An unavailable snapshot also clears the baseline.
struct NoteEvents {
    bool hold_started, hold_ended, note_released;
};
struct NoteTracker {
    u32 initialized, track, held_notes, note_off_serial;
    void reset()
    {
        initialized = 0;
    }
#if defined(OPXY_SDK_V2)
    NoteEvents update(const ScreenInput& input)
    {
        return update(opxy::detail::abi::ScreenAccess::snapshot(input));
    }
#endif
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
