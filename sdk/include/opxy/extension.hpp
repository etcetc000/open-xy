#pragma once
#include <opxy/types.hpp>
#include <opxy/usb_host.hpp>

namespace opxy { namespace extensions {

// Opaque project/pattern identities are only for equality, never dereferencing.
// Positions and lengths use stock pattern ticks (480 per step at scale 1).
struct RecordingContext {
    u32 project, pattern, track, length, scale, quantization;
    // The selected track's pattern can be edited: a project, an instrument
    // track, a pattern, a length and a supported scale.
    bool editable;
    // Live notes on it can be recorded: editable, and the recorder is not in a
    // step or sample workflow.
    bool recordable;
    bool operator==(const RecordingContext& other) const {
        return project == other.project && pattern == other.pattern &&
            track == other.track && length == other.length && scale == other.scale &&
            quantization == other.quantization && editable == other.editable &&
            recordable == other.recordable;
    }
};
struct Context { RecordingContext recording; bool playing; };
struct Note { i32 position; u32 length; u8 pitch, velocity; };
struct LiveNote { u32 track, pitch, velocity; i32 position; u32 collision_radius; };
struct NoteOff { u32 track, pitch; };
// A live input before stock handles it. Pitch is the integer note identifier
// passed to stock; the event does not carry pitch-wheel controller values.
// Releases carry velocity 0. This is not a sequencer or voice-start event.
struct InputActivity { u32 track, pitch, velocity; bool pressed; };
struct Tick { u32 delta_q8; bool discontinuity; };
using Time = __UINT64_TYPE__;
// Key numbers as stock reports them in queued controls.
namespace keys {
const u32 metronome = 1, record = 50, minus = 53, plus = 54;
const u32 none = 256;
}
struct Control {
    u32 key;
    bool pressed;
    // Stock took the event as input: input was enabled and, for Record, stock
    // registered the press or release.
    bool accepted;
    // No other key and no Shift held when the event arrived.
    bool unmodified;
    Time time;
    // A claimed chord bypassed stock; its modifier was deferred by the SDK.
    // Ordinary stock controls have keys::none here.
    u32 modifier;
    constexpr Control(u32 k = 0, bool p = false, bool a = false, bool u = false,
                      Time t = 0, u32 m = keys::none)
        : key(k), pressed(p), accepted(a), unmodified(u), time(t), modifier(m) {}
};

enum class CheckpointCommand { store, restore, undo };
enum class CheckpointResult { success, empty, wrong_scene, busy, changed, unavailable };

// Each action needs its permission (profiles/extensions.json) and works only in
// a queued_control callback for a key the extension claims, once stock accepted
// it. The SDK validates the context again and owns undo/publication: one stock
// undo transaction per callback. Append new actions at the end.
struct Actions {
    // Add notes to an instrument track's pattern (0-7) beside its existing
    // notes. Returns the inserted prefix length. Needs edit_notes.
    u32 (*insert_notes)(const Context&, u32 track, const Note*, u32 count);
    // Show a short popup (1-31 characters), once per callback. Needs notify.
    void (*notify)(const char* text);
    // Replace an instrument track's pattern notes with these. Refused, changing
    // nothing, while stock is still recording a held note there. Needs edit_notes.
    u32 (*replace_notes)(const Context&, u32 track, const Note*, u32 count);
    // One temporary scene checkpoint, including active and sound-linked patterns.
    // A successful restore keeps one recovery state for undo. Needs checkpoint.
    CheckpointResult (*checkpoint)(const Context&, CheckpointCommand);
    constexpr Actions(u32 (*insert)(const Context&, u32, const Note*, u32) = nullptr,
                      void (*popup)(const char*) = nullptr,
                      u32 (*replace)(const Context&, u32, const Note*, u32) = nullptr,
                      CheckpointResult (*state)(const Context&, CheckpointCommand) = nullptr)
        : insert_notes(insert), notify(popup), replace_notes(replace), checkpoint(state) {}
};

using OnContext = void (*)(const Context&);
using OnRecordableNoteOn = void (*)(const Context&, const LiveNote&);
using OnSelectedNoteOff = void (*)(const Context&, const NoteOff&);
using OnRecordingTick = void (*)(const Context&, const Tick&);
using OnInputActivity = void (*)();
using OnInputActivityDetails = void (*)(const InputActivity&);
using OnQueuedControl = void (*)(const Context&, const Control&, const Actions&);
using OnUsbHostReady = usb::OnUsbHostReady;

// A message from the computer: a te-serial frame on the OS's USB MIDI command route
// (SysEx F0 00 20 76 21 66, route 0x21) with a type reserved for extensions, which
// stock does not handle. The payload is borrowed for the callback.
const u32 host_first_type = 0xd0, host_last_type = 0xdf;
// The longest reply payload: the OS's MIDI output drops a longer frame.
const u32 host_reply_bytes = 248;
struct HostMessage { u32 type; const u8* payload; u32 bytes; };
// The display's frame: `width` columns stored right to left, each `stride` RGB565
// pixels from the top, of which the first `height` are on the screen.
struct Screen { const u16* pixels; u32 width, height, stride; };
struct HostServices {
    // Send one message back to the computer (route 0x12): a type and up to
    // host_reply_bytes of payload. Only inside the host_message callback; false when refused.
    bool (*reply)(u32 type, const void* payload, u32 bytes);
    // The last frame the OS finished drawing: the one on the screen, or about to be.
    // Read it inside the callback; the OS draws into it again two frames later.
    Screen (*screen)();
};
using OnHostMessage = void (*)(const HostMessage&, const HostServices&);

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
struct Hooks {
    // Selected-track recording context and play state; before every other event.
    OnContext context;
    // A live onset stock accepted for recording, on the selected recordable
    // instrument track, while playing. Sequenced notes and step entry excluded.
    OnRecordableNoteOn recordable_note_on;
    // A live release on the selected track, playing or not; it may have no
    // preceding recordable onset.
    OnSelectedNoteOff selected_note_off;
    // The selected track's scaled recording time, while playing and recordable.
    OnRecordingTick recording_tick;
    // Any live note input, accepted or not, on any track.
    OnInputActivity input_activity;
    // Optional detailed view of the same input_activity event. Retaining the
    // no-argument callback keeps existing extensions source-compatible.
    OnInputActivityDetails input_activity_details;
    // A queued control (Record and other queued keys; not keyboard keys
    // 26-49) after stock handled it. Actions act only for their claim owner.
    OnQueuedControl queued_control;
    // Once, while the stock USB host stack starts up, before any device is
    // enumerated: add USB host class drivers to the Registry (opxy/usb_host.hpp).
    // Unlike the others this event is not on the controller path, and its
    // drivers' probe and remove run on the host stack's task.
    OnUsbHostReady usb_host_ready;
    // A message from the computer over USB MIDI with an extension type
    // (host_first_type..host_last_type), on the GUI's main loop; services reply and
    // read the screen. Every subscriber sees every such message and filters by type.
#ifdef OPXY_HOST_MESSAGES
    OnHostMessage host_message;
#else
    // No storage for a development callback in an ordinary extension table.
    static constexpr OnHostMessage host_message = nullptr;
#endif

    constexpr Hooks() : Hooks(nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr) {}
    // Every callback in order; prefer the with_ builders below.
    constexpr Hooks(OnContext a, OnRecordableNoteOn b, OnSelectedNoteOff c, OnRecordingTick d,
                    OnInputActivity e, OnQueuedControl f, OnUsbHostReady g,
                    OnInputActivityDetails h = nullptr,
#ifdef OPXY_HOST_MESSAGES
                    OnHostMessage i = nullptr)
#else
                    OnHostMessage = nullptr)
#endif
        : context(a), recordable_note_on(b), selected_note_off(c), recording_tick(d),
          input_activity(e), input_activity_details(h), queued_control(f), usb_host_ready(g)
#ifdef OPXY_HOST_MESSAGES
          , host_message(i)
#endif
    {}

    constexpr Hooks with_context(OnContext f) const {
        return Hooks(f, recordable_note_on, selected_note_off, recording_tick, input_activity, queued_control, usb_host_ready, input_activity_details, host_message);
    }
    constexpr Hooks with_recordable_note_on(OnRecordableNoteOn f) const {
        return Hooks(context, f, selected_note_off, recording_tick, input_activity, queued_control, usb_host_ready, input_activity_details, host_message);
    }
    constexpr Hooks with_selected_note_off(OnSelectedNoteOff f) const {
        return Hooks(context, recordable_note_on, f, recording_tick, input_activity, queued_control, usb_host_ready, input_activity_details, host_message);
    }
    constexpr Hooks with_recording_tick(OnRecordingTick f) const {
        return Hooks(context, recordable_note_on, selected_note_off, f, input_activity, queued_control, usb_host_ready, input_activity_details, host_message);
    }
    constexpr Hooks with_input_activity(OnInputActivity f) const {
        return Hooks(context, recordable_note_on, selected_note_off, recording_tick, f, queued_control, usb_host_ready, input_activity_details, host_message);
    }
    constexpr Hooks with_input_activity(OnInputActivityDetails f) const {
        return Hooks(context, recordable_note_on, selected_note_off, recording_tick, input_activity, queued_control, usb_host_ready, f, host_message);
    }
    // Preserve clearing this event without choosing a callback signature.
    constexpr Hooks with_input_activity(decltype(nullptr)) const {
        return Hooks(context, recordable_note_on, selected_note_off, recording_tick, nullptr, queued_control, usb_host_ready, nullptr, host_message);
    }
    constexpr Hooks with_queued_control(OnQueuedControl f) const {
        return Hooks(context, recordable_note_on, selected_note_off, recording_tick, input_activity, f, usb_host_ready, input_activity_details, host_message);
    }
    constexpr Hooks with_usb_host_ready(OnUsbHostReady f) const {
        return Hooks(context, recordable_note_on, selected_note_off, recording_tick, input_activity, queued_control, f, input_activity_details, host_message);
    }
#ifdef OPXY_HOST_MESSAGES
    constexpr Hooks with_host_message(OnHostMessage f) const {
        return Hooks(context, recordable_note_on, selected_note_off, recording_tick, input_activity, queued_control, usb_host_ready, input_activity_details, f);
    }
#endif
};

// A motion subscription is independent of the controller and USB callback table.
// Motion uses signed stock channels before LFO smoothing; units are device-specific.
struct Motion { i16 x, y, z; Time time; bool valid; };
struct InputMonitor { bool active, owned, available; };
struct MotionActions {
    bool (*monitor_input)(bool enabled);
};
using OnMotion = void (*)(const Motion&, const InputMonitor&, const MotionActions&);
struct InputMonitorText {
    const char* title;
    const char* choices[2];
    const char* idle;
    const char* active;
    const char* save_failed;
};
struct MotionHooks { OnMotion motion; const InputMonitorText* monitor_text; };

}}
