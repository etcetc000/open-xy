/// @file
#pragma once
#include <opxy/core/Types.hpp>
#include <opxy/extension/UsbHost.hpp>
#include <opxy/hardware/Key.hpp>
namespace opxy {
namespace extensions {

// Opaque project/pattern identities are only for equality, never dereferencing.
// Positions and lengths use stock pattern ticks (480 per step at scale 1).
/// Recording eligibility and timing for the current track.
struct RecordingContext {
    u32 project,      ///< Opaque identity. Compare for equality only.
        pattern,      ///< Opaque identity. Compare for equality only.
        track,        ///< Zero-based target of the incoming event or edit.
        length,       ///< Pattern duration in stock ticks.
        scale,        ///< Pattern step scale used by the selected track.
        quantization; ///< Recording grid of the selected pattern.
    /// The selected track's pattern can be edited: a project, an instrument track, a pattern, a
    ///     length and a supported scale.
    bool editable;
    /// Live notes on it can be recorded: editable, and the recorder is not in a step or sample
    ///     workflow.
    bool recordable;
    /// @brief Compare pattern identities, recording bounds and permissions.
    /// @param other Snapshot to compare.
    /// @return True when the pattern and its editing permissions agree.
    bool operator==(const RecordingContext& other) const
    {
        return project == other.project && pattern == other.pattern && track == other.track &&
               length == other.length && scale == other.scale &&
               quantization == other.quantization && editable == other.editable &&
               recordable == other.recordable;
    }
};
/// The sequencer's tracks as they play, read-only. Bars are 16 steps; a track's
/// last bar may be shorter. While stopped, `bar` is where the track stands.
const u32 sequencer_tracks = 16;
/// @brief Sentinel for a missing or unlooped bar.
const u8 no_bar = 0xff;
/// @brief Playback and edit positions for one track.
struct SequencerTrack {
    u8 bars;       ///< Bars in the playing pattern (1-4); 0: the track has none.
    u8 bar;        ///< The bar the playhead is in.
    u8 shown;      ///< The bar shown and edited on the bar menu.
    u8 loop;       ///< The bar loop_bars holds the track in, or no_bar.
    u32 bar_ticks; ///< One bar in scale-1 pattern ticks (7680 at scale 1): its length in song time.
    u32 offset;    ///< How far the playhead is into its bar, in the same ticks.
};
/// @brief Snapshot of the sequencer at callback entry.
struct Sequencer {
    SequencerTrack track[sequencer_tracks]; ///< Tracks in stock order.
};
/// The bar each track repeats, or no_bar to leave it to stock.
struct BarLoop {
    u8 bar[sequencer_tracks]; ///< One zero-based bar per track or no_bar to release it.
};

namespace pages {
/// Song page (Shift + Arrange).
constexpr u32 song = 48;
}
/// Borrowed project and pattern identities plus the current edit bounds.
struct Context {
    /// Current recording permissions and pattern bounds.
    RecordingContext recording;
    /// Whether the sequencer is advancing.
    bool playing;
    /// Selected stock page.
    u32 page;
    /// Track positions and active loops when bar actions are available.
    Sequencer sequencer;
};
/// Pattern edit in stock ticks, with pitch and velocity in note units.
struct Note {
    /// Stock pattern ticks relative to the pattern origin.
    i32 position;
    /// Pattern duration in stock ticks.
    u32 length;
    u8 pitch,     ///< Integer note identifier received from stock.
        velocity; ///< Note intensity, zero on release.
};
/// Note to insert with a tolerance window for existing pattern events.
struct LiveNote {
    u32 track,    ///< Zero-based target of the incoming event or edit.
        pitch,    ///< Integer note identifier received from stock.
        velocity; ///< Note intensity, zero on release.
    /// Stock pattern ticks relative to the pattern origin.
    i32 position;
    /// Tick tolerance for nearby notes.
    u32 collision_radius;
};
/// Track and pitch to stop in the selected instrument.
struct NoteOff {
    u32 track, ///< Zero-based target of the incoming event or edit.
        pitch; ///< Integer note identifier received from stock.
};
// A live input before stock handles it. Pitch is the integer note identifier
// passed to stock; the event does not carry pitch-wheel controller values.
// Releases carry velocity 0. This is not a sequencer or voice-start event.
/// Note edge before stock processing. A release carries zero velocity.
struct InputActivity {
    u32 track,    ///< Zero-based target of the incoming event or edit.
        pitch,    ///< Integer note identifier received from stock.
        velocity; ///< Note intensity, zero on release.
    /// True on a down transition, false on release.
    bool pressed;
};
/// Recording clock increment and discontinuity indicator.
struct Tick {
    /// Elapsed tick increment with eight fractional bits.
    u32 delta_q8;
    /// Clock jumped since the previous event.
    bool discontinuity;
};
/// Controller time used to compare input events.
using Time = __UINT64_TYPE__;
/// Capture one input transition and its modifier state.
struct Control {
    /// Key code reported by the queued event.
    u32 key;
    /// True on a down transition, false on release.
    bool pressed;
    /// Stock took the event as input: input was enabled and, for Record, stock registered the press
    ///     or release.
    bool accepted;
    /// No other key and no Shift held when the event arrived.
    bool unmodified;
    /// Controller event timestamp.
    Time time;
    /// A claimed chord bypassed stock; its modifier was deferred by the SDK. Ordinary stock
    /// controls
    ///     have keys::none here.
    u32 modifier;
    /// True during the owner's opportunity to withhold a press from stock.
    bool before_stock;
    /// Shift state when the key arrived.
    bool shift;
    /// @brief Capture one input transition and its modifier state.
    /// @param b True during the decision before stock dispatch.
    /// @param s Shift state when the key arrived.
    /// @param k Physical key code.
    /// @param p Down transition.
    /// @param a Whether stock accepted input.
    /// @param u Whether no modifier was held.
    /// @param t Controller time in microseconds.
    /// @param m Deferred modifier or none.
    constexpr Control(u32 k = 0, bool p = false, bool a = false, bool u = false, Time t = 0,
                      u32 m = keys::none, bool b = false, bool s = false)
        : key(k), pressed(p), accepted(a), unmodified(u), time(t), modifier(m), before_stock(b), shift(s)
    {
    }
};

/// Requested operation on the current scene snapshot.
enum class CheckpointCommand {
    store,   ///< Capture the active scene for later recall.
    restore, ///< Apply the previously captured scene.
    undo,    ///< Revert the previous checkpoint operation.
};
/// Outcome of an attempted scene snapshot operation. A mod reads a value it doesn't know as
///     `unavailable`.
enum class CheckpointResult {
    success,     ///< Requested operation completed.
    empty,       ///< No stored snapshot to recall.
    wrong_scene, ///< The saved scene does not match the active one.
    busy,        ///< Defer while the host is processing another operation.
    changed,     ///< The edit context changed before the operation completed.
    unavailable, ///< The requested service cannot run in the current context.
};

// Each action needs its permission (profiles/extensions.json) and works only in
// a queued_control callback for a key the extension claims, once stock accepted
// it. The SDK validates the context again and owns undo/publication: one stock
// undo transaction per callback. Append new actions at the end.
/// Bind only the host services granted by the extension profile.
struct Actions {
    /// Add notes to an instrument track's pattern (0-7) beside its existing notes. Returns the
    ///     inserted prefix length. Needs edit_notes.
    u32 (*insert_notes)(const Context&, u32 track, const Note*, u32 count);
    /// Show a short popup (1-31 characters), once per callback. Needs notify.
    void (*notify)(const char* text);
    /// Replace an instrument track's pattern notes with these. Refused, changing nothing, while
    ///     stock is still recording a held note there. Needs edit_notes.
    u32 (*replace_notes)(const Context&, u32 track, const Note*, u32 count);
    /// One temporary scene checkpoint, including active and sound-linked patterns. A successful
    ///     restore keeps one recovery state for undo. Needs checkpoint.
    CheckpointResult (*checkpoint)(const Context&, CheckpointCommand);
    /// Keep this press from stock: stock never sees it, nor the release that
    /// follows. Only in the queued_control call made before stock for a press
    /// that fired a claim that "withholds"; ignored anywhere else. A claim's own,
    /// so it needs no permission.
    void (*withhold)();
    /// notify with the time it stays up: `milliseconds`, clamped to 250..5000
    /// (notify itself stays up 500). The same popup, permission (notify) and
    /// one-per-callback rule as notify: whichever of the two comes first in a
    /// callback shows, the other is ignored. The time is approximate (within
    /// a few percent) and sets only how long stock's message lasts; a later
    /// stock message replaces it.
    void (*notify_for)(const char* text, u32 milliseconds);
    /// Hold tracks in one bar each: every playhead move, step-component jumps
    /// and play start included, stays in that bar, and each pass resets
    /// parameter locks as a pattern loop does. Bars must exist in the playing
    /// pattern. All no_bar ends looping, and needs no claim. Stock ends it
    /// when a looped track's pattern, the scene or the project changes.
    /// Needs loop_bars. Returns whether the loop was taken.
    bool (*loop_bars)(const Context&, const BarLoop&);
    /// Start playback from a point of the scene, in song ticks (scale 1: a bar
    /// of a track is its bar_ticks), as if it had played from the start: every
    /// track begins where stock's song clock puts it (bar N of the longest
    /// pattern lines up with bar N mod its length of the others), and its step
    /// keys show that bar. Playing, it restarts from there, as Play restarts
    /// from the top. Counts in as Play would (recording armed), then starts
    /// there; refused while playing with the count-in on. With Record held,
    /// stopped, it arms recording as Record + Play does, and the start that
    /// follows (Play with its count-in, or the first note) is from there.
    /// Loops hold as usual. Needs play_from.
    /// Returns whether playback was asked for.
    bool (*play_from)(const Context&, u32 song_tick);
    /// Playing: when the selected track's playing bar ends, play_from
    /// `song_tick` with `loop` held, as both would do then, so a loop moves at
    /// the bar line. A later loop change, start or stop drops it. Needs
    /// loop_bars and play_from; counts as this callback's loop change and start.
    /// Returns whether it was taken.
    bool (*loop_at_bar_end)(const Context&, const BarLoop&, u32 song_tick);

    /// @brief Bind only the host services granted by the extension profile.
    /// @param keep Suppress the current press and matching release.
    /// @param popup_for Display a timed message.
    /// @param loop Apply a loop selection.
    /// @param start Start playback at a song tick.
    /// @param loop_later Change loops at a bar boundary.
    /// @param insert Host action granted to the extension.
    /// @param popup Host action granted to the extension.
    /// @param replace Host action granted to the extension.
    /// @param state Persistent history owned by the caller.
    constexpr Actions(u32 (*insert)(const Context&, u32, const Note*, u32) = nullptr,
                      void (*popup)(const char*) = nullptr,
                      u32 (*replace)(const Context&, u32, const Note*, u32) = nullptr,
                      CheckpointResult (*state)(const Context&, CheckpointCommand) = nullptr,
                      void (*keep)() = nullptr,
                      void (*popup_for)(const char*, u32) = nullptr,
                      bool (*loop)(const Context&, const BarLoop&) = nullptr,
                      bool (*start)(const Context&, u32) = nullptr,
                      bool (*loop_later)(const Context&, const BarLoop&, u32) = nullptr)
        : insert_notes(insert), notify(popup), replace_notes(replace), checkpoint(state),
          withhold(keep), notify_for(popup_for), loop_bars(loop), play_from(start), loop_at_bar_end(loop_later) {}
};

/// Called when the recording context changes.
using OnContext = void (*)(const Context&);
/// Synchronous recordable note on callback. Borrow arguments only until return.
using OnRecordableNoteOn = void (*)(const Context&, const LiveNote&);
/// Synchronous selected note off callback. Borrow arguments only until return.
using OnSelectedNoteOff = void (*)(const Context&, const NoteOff&);
/// Synchronous recording tick callback. Borrow arguments only until return.
using OnRecordingTick = void (*)(const Context&, const Tick&);
/// Synchronous input activity callback. Borrow arguments only until return.
using OnInputActivity = void (*)();
/// Synchronous input activity details callback. Borrow arguments only until return.
using OnInputActivityDetails = void (*)(const InputActivity&);
/// Synchronous queued control callback. Borrow arguments only until return.
using OnQueuedControl = void (*)(const Context&, const Control&, const Actions&);
/// Synchronous usb host ready callback. Borrow arguments only until return.
using OnUsbHostReady = usb::OnUsbHostReady;

// One callback per event, named for what it delivers. Each event lists its
// firmware sites in the profile ("events"); docs/extensions.md says how to
// widen one or propose another. An extension names the events it takes:
//
//     extern constexpr Hooks hooks = Hooks().with_context(context)
//                                           .with_queued_control(queued_control);
//
// All callbacks are synchronous on the controller path, in collection order.
// Arguments are borrowed for the callback. No allocation, blocking or I/O.
// Observers cannot transform live input or consume stock controls.
/// Start with the supplied subscriptions and no implicit observers.
struct Hooks {
    // Selected-track recording context and play state; before every other event.
    /// Notify the observer of a change of editing context.
    OnContext context;
    // A live onset stock accepted for recording, on the selected recordable
    // instrument track, while playing. Sequenced notes and step entry excluded.
    /// Observe incoming notes eligible for pattern recording.
    OnRecordableNoteOn recordable_note_on;
    // A live release on the selected track, playing or not; it may have no
    // preceding recordable onset.
    /// Receive a release on the selected track.
    OnSelectedNoteOff selected_note_off;
    // The selected track's scaled recording time, while playing and recordable.
    /// Observe progress of the recording clock.
    OnRecordingTick recording_tick;
    // Any live note input, accepted or not, on any track.
    /// Observe live input without consuming the stock event.
    OnInputActivity input_activity;
    // Optional detailed view of the same input_activity event. Retaining the
    // no-argument callback keeps existing extensions source-compatible.
    /// Observe live input without consuming the stock event.
    OnInputActivityDetails input_activity_details;
    // A queued control (Record and other queued keys; not keyboard keys
    // 26-49) after stock handled it. Actions act only for their claim owner.
    /// Observe an accepted key transition on the controller path.
    OnQueuedControl queued_control;
    // Once, while the stock USB host stack starts up, before any device is
    // enumerated: add USB host class drivers to the Registry (opxy/extension/UsbHost.hpp).
    // Unlike the others this event is not on the controller path, and its
    // drivers' probe and remove run on the host stack's task.
    /// Register class drivers before enumeration begins.
    OnUsbHostReady usb_host_ready;
    /// A looped track changed length or scale.
    void (*sequencer_change)(const Context&, const Actions&);
    /// Initial and edited COM values by zero-based row and value index.
    void (*setting)(u32, u32);

    /// @brief Start with the supplied subscriptions and no implicit observers.
    constexpr Hooks() : Hooks(nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr)
    {
    }
    // Every callback in order; prefer the with_ builders below.
    /// @brief Start with the supplied subscriptions and no implicit observers.
    /// @param edited Observer for restored and edited settings.
    /// @param changed Observer for track length or scale changes.
    /// @param a Observer to bind for context.
    /// @param b Observer to bind for recordable note on.
    /// @param c Observer to bind for selected note off.
    /// @param d Observer to bind for recording tick.
    /// @param e Observer to bind for input activity.
    /// @param f Observer to bind for queued control.
    /// @param g Observer to bind for usb host ready.
    /// @param h Observer to bind for input activity details.
    constexpr Hooks(OnContext a, OnRecordableNoteOn b, OnSelectedNoteOff c, OnRecordingTick d,
                    OnInputActivity e, OnQueuedControl f, OnUsbHostReady g,
                    OnInputActivityDetails h = nullptr, void (*changed)(const Context&, const Actions&) = nullptr,
                    void (*edited)(u32, u32) = nullptr)
        : context(a), recordable_note_on(b), selected_note_off(c), recording_tick(d),
          input_activity(e), input_activity_details(h), queued_control(f), usb_host_ready(g), sequencer_change(changed), setting(edited)
    {
    }

    /// @brief Return a copy subscribed to the context event.
    /// @param f Observer to bind for context.
    /// @return Updated subscription table.
    constexpr Hooks with_context(OnContext f) const
    {
        return Hooks(f, recordable_note_on, selected_note_off, recording_tick, input_activity,
                     queued_control, usb_host_ready, input_activity_details, sequencer_change, setting);
    }
    /// @brief Return a copy subscribed to the recordable note on event.
    /// @param f Observer to bind for recordable note on.
    /// @return Updated subscription table.
    constexpr Hooks with_recordable_note_on(OnRecordableNoteOn f) const
    {
        return Hooks(context, f, selected_note_off, recording_tick, input_activity, queued_control,
                     usb_host_ready, input_activity_details, sequencer_change, setting);
    }
    /// @brief Return a copy subscribed to the selected note off event.
    /// @param f Observer to bind for selected note off.
    /// @return Updated subscription table.
    constexpr Hooks with_selected_note_off(OnSelectedNoteOff f) const
    {
        return Hooks(context, recordable_note_on, f, recording_tick, input_activity, queued_control,
                     usb_host_ready, input_activity_details, sequencer_change, setting);
    }
    /// @brief Return a copy subscribed to the recording tick event.
    /// @param f Observer to bind for recording tick.
    /// @return Updated subscription table.
    constexpr Hooks with_recording_tick(OnRecordingTick f) const
    {
        return Hooks(context, recordable_note_on, selected_note_off, f, input_activity,
                     queued_control, usb_host_ready, input_activity_details, sequencer_change, setting);
    }
    /// @brief Return a copy subscribed to the input activity event.
    /// @param f Observer to bind for input activity.
    /// @return Updated subscription table.
    constexpr Hooks with_input_activity(OnInputActivity f) const
    {
        return Hooks(context, recordable_note_on, selected_note_off, recording_tick, f,
                     queued_control, usb_host_ready, input_activity_details, sequencer_change, setting);
    }
    /// @brief Return a copy subscribed to the input activity event.
    /// @param f Observer to bind for input activity details.
    /// @return Updated subscription table.
    constexpr Hooks with_input_activity(OnInputActivityDetails f) const
    {
        return Hooks(context, recordable_note_on, selected_note_off, recording_tick, input_activity,
                     queued_control, usb_host_ready, f, sequencer_change, setting);
    }
    // Preserve clearing this event without choosing a callback signature.
    /// @brief Return a copy subscribed to the input activity event.
    /// @return Updated subscription table.
    constexpr Hooks with_input_activity(decltype(nullptr)) const
    {
        return Hooks(context, recordable_note_on, selected_note_off, recording_tick, nullptr,
                     queued_control, usb_host_ready, nullptr, sequencer_change, setting);
    }
    /// @brief Return a copy subscribed to the queued control event.
    /// @param f Observer to bind for queued control.
    /// @return Updated subscription table.
    constexpr Hooks with_queued_control(OnQueuedControl f) const
    {
        return Hooks(context, recordable_note_on, selected_note_off, recording_tick, input_activity,
                     f, usb_host_ready, input_activity_details, sequencer_change, setting);
    }
    /// @brief Return a copy subscribed to the usb host ready event.
    /// @param f Observer to bind for usb host ready.
    /// @return Updated subscription table.
    constexpr Hooks with_usb_host_ready(OnUsbHostReady f) const
    {
        return Hooks(context, recordable_note_on, selected_note_off, recording_tick, input_activity,
                     queued_control, f, input_activity_details, sequencer_change, setting);
    }
    /// @brief Subscribe to a built-in settings page.
    /// @param f Receives the row and selected value before the next context update.
    /// @return Copy with this subscription.
    constexpr Hooks with_setting(void (*f)(u32, u32)) const
    {
        Hooks result = *this;
        result.setting = f;
        return result;
    }
    /// @param f Callback that can realign the active loops.
    /// @return A copy with the new observer.
    /// Run f when the tracks of an active loop need realignment.
    constexpr Hooks with_sequencer_change(void (*f)(const Context&, const Actions&)) const
    {
        Hooks result = *this;
        result.sequencer_change = f;
        return result;
    }
};

// A motion subscription is independent of the controller and USB callback table.
// Motion uses signed stock channels before LFO smoothing; units are device-specific.
/// Raw device motion channels in stock units.
struct Motion {
    i16 x, ///< Raw device motion channel before LFO smoothing.
        y, ///< Raw device motion channel before LFO smoothing.
        z; ///< Raw device motion channel before LFO smoothing.
    /// Controller event timestamp.
    Time time;
    /// Whether this reading can be used.
    bool valid;
};
/// Settings for displaying incoming controller activity.
struct InputMonitor {
    bool active,   ///< Whether the host is currently capturing input.
        owned,     ///< The current handler claimed this input.
        available; ///< True when the host supplied this snapshot.
};
/// Actions permitted during motion delivery.
struct MotionActions {
    /// Request monitoring of controller activity.
    bool (*monitor_input)(bool enabled);
};
/// Synchronous motion callback. Borrow arguments only until return.
using OnMotion = void (*)(const Motion&, const InputMonitor&, const MotionActions&);
/// Bounded text for the extension activity overlay.
struct InputMonitorText {
    /// Short overlay heading.
    const char* title;
    /// Available options in display order.
    const char* choices[2];
    /// No incoming activity is being reported.
    const char* idle;
    /// Whether the host is currently capturing input.
    const char* active;
    /// Notify the extension of a failed save.
    const char* save_failed;
};
/// Motion subscription independent of the controller callbacks.
struct MotionHooks {
    /// Receive raw motion samples before stock smoothing.
    OnMotion motion;
    /// Caption shown by the input monitor.
    const InputMonitorText* monitor_text;
};

} // namespace extensions
} // namespace opxy
