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
/// Borrowed project and pattern identities plus the current edit bounds.
struct Context {
    /// Current recording permissions and pattern bounds.
    RecordingContext recording;
    /// Whether the sequencer is advancing.
    bool playing;
    /// The stock page selected now (pages::song is the song page).
    u32 page;
};
/// Stock pages, as Context::page reports them and a claim's "pages" names them.
namespace pages {
/// The song page (Shift + Arrange).
const u32 song = 48;
} // namespace pages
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
    /// @brief Capture one input transition and its modifier state.
    /// @param k Physical key code.
    /// @param p Down transition.
    /// @param a Whether stock accepted input.
    /// @param u Whether no modifier was held.
    /// @param t Controller time in microseconds.
    /// @param m Deferred modifier or none.
    constexpr Control(u32 k = 0, bool p = false, bool a = false, bool u = false, Time t = 0,
                      u32 m = keys::none)
        : key(k), pressed(p), accepted(a), unmodified(u), time(t), modifier(m)
    {
    }
    /// True only in the call a withholding claim's owner gets before stock sees a press (the
    /// owner may then call Actions::withhold); false in the call every extension gets afterwards,
    /// with accepted false for a press or release that was withheld.
    bool before_stock = false;
    /// @brief Capture one input transition, modifier state, and pre-stock dispatch flag.
    /// @param k Physical key code.
    /// @param p Down transition.
    /// @param a Whether stock accepted input.
    /// @param u Whether no modifier was held.
    /// @param t Controller time in microseconds.
    /// @param m Deferred modifier or none.
    /// @param b True only in the call before stock for a withholding claim.
    constexpr Control(u32 k, bool p, bool a, bool u, Time t, u32 m, bool b)
        : key(k), pressed(p), accepted(a), unmodified(u), time(t), modifier(m), before_stock(b)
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
// a queued_control callback for a claim the extension holds, once stock accepted
// the key (or, for a withholding claim, in the call before stock). The SDK
// validates the context again and owns undo/publication: one stock undo
// transaction per callback. Append new actions at the end.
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
    /// @brief Bind only the host services granted by the extension profile.
    /// @param insert Host action granted to the extension.
    /// @param popup Host action granted to the extension.
    /// @param replace Host action granted to the extension.
    /// @param state Persistent history owned by the caller.
    constexpr Actions(u32 (*insert)(const Context&, u32, const Note*, u32) = nullptr,
                      void (*popup)(const char*) = nullptr,
                      u32 (*replace)(const Context&, u32, const Note*, u32) = nullptr,
                      CheckpointResult (*state)(const Context&, CheckpointCommand) = nullptr)
        : insert_notes(insert), notify(popup), replace_notes(replace), checkpoint(state)
    {
    }
    /// Keep this press from stock: stock never sees it, nor the release that follows. Only in
    ///     the queued_control call made before stock for a press that fired a claim that
    ///     "withholds"; ignored anywhere else. A claim's own, so it needs no permission.
    void (*withhold)() = nullptr;
    /// Show a popup with the time it stays up: `milliseconds`, clamped to 250..5000 (notify
    ///     itself stays up 500). Uses the same popup, permission (notify) and one-per-callback
    ///     rule as notify.
    void (*notify_for)(const char* text, u32 milliseconds) = nullptr;
    /// @brief Bind host services including withholding and timed notifications.
    /// @param insert Host action granted to the extension.
    /// @param popup Host action granted to the extension.
    /// @param replace Host action granted to the extension.
    /// @param state Persistent history owned by the caller.
    /// @param keep Host action to withhold a press from stock.
    /// @param popup_for Host action to show a timed notification popup.
    constexpr Actions(u32 (*insert)(const Context&, u32, const Note*, u32),
                      void (*popup)(const char*),
                      u32 (*replace)(const Context&, u32, const Note*, u32),
                      CheckpointResult (*state)(const Context&, CheckpointCommand),
                      void (*keep)(), void (*popup_for)(const char*, u32) = nullptr)
        : insert_notes(insert), notify(popup), replace_notes(replace), checkpoint(state),
          withhold(keep), notify_for(popup_for)
    {
    }
};

/// Synchronous context callback. Borrow arguments only until return.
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

/// A mod reads a value it doesn't know as an unsupported target and returns an empty draft.
enum class NameTarget {
    project, ///< Project Rename or Save As.
    sample ///< Rename a user sample.
};
/// A mod reads a value it doesn't know as an unsupported command and returns an empty draft.
enum class NameCommand {
    suggest, ///< Request another draft.
    toggle_date ///< Toggle the date suffix.
};
/// Local calendar date, with a zero year when unavailable.
struct NameDate {
    u32 year; ///< Four-digit year.
    u32 month; ///< Month from 1 to 12.
    u32 day; ///< Day of month.
};
/// A request from a stock editor on the controller task.
struct NameRequest {
    NameTarget target; ///< Kind of name being edited.
    NameCommand command; ///< Requested operation.
    const char* draft; ///< NUL-terminated text borrowed for this call.
    NameDate date; ///< Device date.
    u32 entropy; ///< Clock value for varying suggestions.
};
/// Maximum proposed length excluding the terminator.
constexpr u32 name_capacity = 15;
/// Optional feedback for a date toggle.
enum class NameFeedback {
    none, ///< No popup.
    date_on, ///< Dates enabled.
    date_off, ///< Dates disabled.
    date_unavailable ///< No usable device date.
};
/// A bounded replacement for the editor's working text.
struct NameDraft {
    char text[name_capacity + 1]; ///< NUL-terminated ASCII draft.
    u32 length; ///< Byte count, zero to keep the current text.
    NameFeedback feedback; ///< Status to show in a stock popup.
};
/// Return a draft synchronously without storage access.
using OnNameEditorCommand = NameDraft (*)(const NameRequest&);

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

    /// @brief Start with the supplied subscriptions and no implicit observers.
    constexpr Hooks() : Hooks(nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr)
    {
    }
    // Every callback in order; prefer the with_ builders below.
    /// @brief Start with the supplied subscriptions and no implicit observers.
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
                    OnInputActivityDetails h = nullptr)
        : context(a), recordable_note_on(b), selected_note_off(c), recording_tick(d),
          input_activity(e), input_activity_details(h), queued_control(f), usb_host_ready(g)
    {
    }

    /// @brief Return a copy subscribed to the context event.
    /// @param f Observer to bind for context.
    /// @return Updated subscription table.
    constexpr Hooks with_context(OnContext f) const
    {
        return Hooks(f, recordable_note_on, selected_note_off, recording_tick, input_activity,
                     queued_control, usb_host_ready, input_activity_details);
    }
    /// @brief Return a copy subscribed to the recordable note on event.
    /// @param f Observer to bind for recordable note on.
    /// @return Updated subscription table.
    constexpr Hooks with_recordable_note_on(OnRecordableNoteOn f) const
    {
        return Hooks(context, f, selected_note_off, recording_tick, input_activity, queued_control,
                     usb_host_ready, input_activity_details);
    }
    /// @brief Return a copy subscribed to the selected note off event.
    /// @param f Observer to bind for selected note off.
    /// @return Updated subscription table.
    constexpr Hooks with_selected_note_off(OnSelectedNoteOff f) const
    {
        return Hooks(context, recordable_note_on, f, recording_tick, input_activity, queued_control,
                     usb_host_ready, input_activity_details);
    }
    /// @brief Return a copy subscribed to the recording tick event.
    /// @param f Observer to bind for recording tick.
    /// @return Updated subscription table.
    constexpr Hooks with_recording_tick(OnRecordingTick f) const
    {
        return Hooks(context, recordable_note_on, selected_note_off, f, input_activity,
                     queued_control, usb_host_ready, input_activity_details);
    }
    /// @brief Return a copy subscribed to the input activity event.
    /// @param f Observer to bind for input activity.
    /// @return Updated subscription table.
    constexpr Hooks with_input_activity(OnInputActivity f) const
    {
        return Hooks(context, recordable_note_on, selected_note_off, recording_tick, f,
                     queued_control, usb_host_ready, input_activity_details);
    }
    /// @brief Return a copy subscribed to the input activity event.
    /// @param f Observer to bind for input activity details.
    /// @return Updated subscription table.
    constexpr Hooks with_input_activity(OnInputActivityDetails f) const
    {
        return Hooks(context, recordable_note_on, selected_note_off, recording_tick, input_activity,
                     queued_control, usb_host_ready, f);
    }
    // Preserve clearing this event without choosing a callback signature.
    /// @brief Return a copy subscribed to the input activity event.
    /// @return Updated subscription table.
    constexpr Hooks with_input_activity(decltype(nullptr)) const
    {
        return Hooks(context, recordable_note_on, selected_note_off, recording_tick, nullptr,
                     queued_control, usb_host_ready, nullptr);
    }
    /// @brief Return a copy subscribed to the queued control event.
    /// @param f Observer to bind for queued control.
    /// @return Updated subscription table.
    constexpr Hooks with_queued_control(OnQueuedControl f) const
    {
        return Hooks(context, recordable_note_on, selected_note_off, recording_tick, input_activity,
                     f, usb_host_ready, input_activity_details);
    }
    /// @brief Return a copy subscribed to the usb host ready event.
    /// @param f Observer to bind for usb host ready.
    /// @return Updated subscription table.
    constexpr Hooks with_usb_host_ready(OnUsbHostReady f) const
    {
        return Hooks(context, recordable_note_on, selected_note_off, recording_tick, input_activity,
                     queued_control, f, input_activity_details);
    }
    /// @brief Subscribe after all other callbacks. Earlier builders reset this field.
    /// @param f Draft provider, or null to leave stock editing unchanged.
    /// @return Updated subscription table.
    constexpr Hooks with_name_editor_command(OnNameEditorCommand f) const
    {
        Hooks next = *this;
        next.name_editor_command = f;
        return next;
    }
    /// Optional draft provider. Extensions built before interface 1.12 have no such field.
    OnNameEditorCommand name_editor_command = nullptr;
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
