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
// The sequencer's tracks as they play, read-only. Bars are 16 steps; a track's
// last bar may be shorter. While stopped, `bar` is where the track stands.
const u32 sequencer_tracks = 16;
const u8 no_bar = 0xff;
struct SequencerTrack {
    u8 bars;       // Bars in the playing pattern (1-4); 0: the track has none.
    u8 bar;        // The bar the playhead is in.
    u8 shown;      // The bar shown and edited on the bar menu.
    u8 loop;       // The bar loop_bars holds the track in, or no_bar.
    u32 bar_ticks; // One bar in scale-1 pattern ticks (7680 at scale 1): its length in song time.
    u32 offset;    // How far the playhead is into its bar, in the same ticks.
};
struct Sequencer { SequencerTrack track[sequencer_tracks]; };
struct Context {
    RecordingContext recording;
    bool playing;
    // The stock page selected now (pages::song is the song page).
    u32 page;
    // The sequencer's tracks (with the bar_loop service; otherwise none).
    Sequencer sequencer;
};
// The bar each track repeats, or no_bar to leave it to stock.
struct BarLoop { u8 bar[sequencer_tracks]; };
struct Note { i32 position; u32 length; u8 pitch, velocity; };
struct LiveNote { u32 track, pitch, velocity; i32 position; u32 collision_radius; };
struct NoteOff { u32 track, pitch; };
struct Tick { u32 delta_q8; bool discontinuity; };
using Time = __UINT64_TYPE__;
// Key numbers as stock reports them in queued controls.
namespace keys {
const u32 metronome = 1, m1 = 6, record = 50, stop = 52, minus = 53, plus = 54;  // m1 + 0..3: M1-M4
const u32 bar = 25;  // Held: stock's bar menu; pressed: the next bar is shown.
const u32 play = 51;
const u32 none = 256;
}
// Stock pages, as Context::page reports them and a claim's "pages" names them.
namespace pages {
const u32 song = 48;  // the song page (Shift + Arrange)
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
    // True only in the call a withholding claim's owner gets before stock sees
    // a press (the owner may then call Actions::withhold); false in the call
    // every extension gets afterwards, with accepted false for a press or
    // release that was withheld.
    bool before_stock;
    // Shift held when the event arrived (as a claim's "shift" condition reads it).
    bool shift;
    constexpr Control(u32 k = 0, bool p = false, bool a = false, bool u = false,
                      Time t = 0, u32 m = keys::none, bool b = false, bool s = false)
        : key(k), pressed(p), accepted(a), unmodified(u), time(t), modifier(m), before_stock(b), shift(s) {}
};

enum class CheckpointCommand { store, restore, undo };
enum class CheckpointResult { success, empty, wrong_scene, busy, changed, unavailable };

// Each action needs its permission (profiles/extensions.json) and works only in
// a queued_control callback for a claim the extension holds, once stock accepted
// the key (or, for a withholding claim, in the call before stock). The SDK
// validates the context again and owns undo/publication: one stock undo
// transaction per callback. Append new actions at the end.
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
    // Keep this press from stock: stock never sees it, nor the release that
    // follows. Only in the queued_control call made before stock for a press
    // that fired a claim that "withholds"; ignored anywhere else. A claim's own,
    // so it needs no permission.
    void (*withhold)();
    // notify with the time it stays up: `milliseconds`, clamped to 250..5000
    // (notify itself stays up 500). The same popup, permission (notify) and
    // one-per-callback rule as notify: whichever of the two comes first in a
    // callback shows, the other is ignored. The time is approximate (within
    // a few percent) and sets only how long stock's message lasts; a later
    // stock message replaces it.
    void (*notify_for)(const char* text, u32 milliseconds);
    // Hold tracks in one bar each: every playhead move, step-component jumps
    // and play start included, stays in that bar, and each pass resets
    // parameter locks as a pattern loop does. Bars must exist in the playing
    // pattern. All no_bar ends looping, and needs no claim. Stock ends it
    // when a looped track's pattern, the scene or the project changes.
    // Needs loop_bars. Returns whether the loop was taken.
    bool (*loop_bars)(const Context&, const BarLoop&);
    // Start playback from a point of the scene, in song ticks (scale 1: a bar
    // of a track is its bar_ticks), as if it had played from the start: every
    // track begins where stock's song clock puts it (bar N of the longest
    // pattern lines up with bar N mod its length of the others), and its step
    // keys show that bar. Playing, it restarts from there, as Play restarts
    // from the top. Counts in as Play would (recording armed), then starts
    // there; refused while playing with the count-in on. With Record held,
    // stopped, it arms recording as Record + Play does, and the start that
    // follows (Play with its count-in, or the first note) is from there.
    // Loops hold as usual. Needs play_from.
    // Returns whether playback was asked for.
    bool (*play_from)(const Context&, u32 song_tick);
    // Playing: when the selected track's playing bar ends, play_from
    // `song_tick` with `loop` held, as both would do then, so a loop moves at
    // the bar line. A later loop change, start or stop drops it. Needs
    // loop_bars and play_from; counts as this callback's loop change and start.
    // Returns whether it was taken.
    bool (*loop_at_bar_end)(const Context&, const BarLoop&, u32 song_tick);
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

using OnContext = void (*)(const Context&);
using OnRecordableNoteOn = void (*)(const Context&, const LiveNote&);
using OnSelectedNoteOff = void (*)(const Context&, const NoteOff&);
using OnRecordingTick = void (*)(const Context&, const Tick&);
using OnInputActivity = void (*)();
using OnQueuedControl = void (*)(const Context&, const Control&, const Actions&);
using OnUsbHostReady = usb::OnUsbHostReady;
using OnSequencerChange = void (*)(const Context&, const Actions&);

// One callback per event, named for what it delivers. Each event lists its
// firmware sites in the profile ("events"); docs/extensions.md says how to
// widen one or propose another. An extension names the events it takes:
//
//     extern constexpr Hooks hooks = Hooks().with_context(context)
//                                           .with_queued_control(queued_control);
//
// All callbacks are synchronous on the controller path, in collection order.
// Arguments are borrowed for the callback. No allocation, blocking or I/O.
// Observers cannot transform live input or consume stock controls; only a
// withholding claim's owner keeps a press from stock (Actions::withhold).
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
    // A queued control (Record and other queued keys; not keyboard keys
    // 26-49) after stock handled it. Actions act only for their claim owner.
    // A withholding claim's owner also gets its press before stock
    // (Control::before_stock).
    OnQueuedControl queued_control;
    // Once, while the stock USB host stack starts up, before any device is
    // enumerated: add USB host class drivers to the Registry (opxy/usb_host.hpp).
    // Unlike the others this event is not on the controller path, and its
    // drivers' probe and remove run on the host stack's task.
    OnUsbHostReady usb_host_ready;
    // A track's bar count or step scale changed while bars loop (or are
    // armed), after the context callback. loop_bars may move those loops
    // here, as for a claimed key, but not start one.
    OnSequencerChange sequencer_change;

    constexpr Hooks() : Hooks(nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr) {}
    // Every callback in order; prefer the with_ builders below.
    constexpr Hooks(OnContext a, OnRecordableNoteOn b, OnSelectedNoteOff c, OnRecordingTick d,
                    OnInputActivity e, OnQueuedControl f, OnUsbHostReady g, OnSequencerChange h = nullptr)
        : context(a), recordable_note_on(b), selected_note_off(c), recording_tick(d),
          input_activity(e), queued_control(f), usb_host_ready(g), sequencer_change(h) {}

    constexpr Hooks with_context(OnContext f) const {
        return Hooks(f, recordable_note_on, selected_note_off, recording_tick, input_activity, queued_control,
                     usb_host_ready, sequencer_change);
    }
    constexpr Hooks with_recordable_note_on(OnRecordableNoteOn f) const {
        return Hooks(context, f, selected_note_off, recording_tick, input_activity, queued_control,
                     usb_host_ready, sequencer_change);
    }
    constexpr Hooks with_selected_note_off(OnSelectedNoteOff f) const {
        return Hooks(context, recordable_note_on, f, recording_tick, input_activity, queued_control,
                     usb_host_ready, sequencer_change);
    }
    constexpr Hooks with_recording_tick(OnRecordingTick f) const {
        return Hooks(context, recordable_note_on, selected_note_off, f, input_activity, queued_control,
                     usb_host_ready, sequencer_change);
    }
    constexpr Hooks with_input_activity(OnInputActivity f) const {
        return Hooks(context, recordable_note_on, selected_note_off, recording_tick, f, queued_control,
                     usb_host_ready, sequencer_change);
    }
    constexpr Hooks with_queued_control(OnQueuedControl f) const {
        return Hooks(context, recordable_note_on, selected_note_off, recording_tick, input_activity, f,
                     usb_host_ready, sequencer_change);
    }
    constexpr Hooks with_usb_host_ready(OnUsbHostReady f) const {
        return Hooks(context, recordable_note_on, selected_note_off, recording_tick, input_activity, queued_control,
                     f, sequencer_change);
    }
    constexpr Hooks with_sequencer_change(OnSequencerChange f) const {
        return Hooks(context, recordable_note_on, selected_note_off, recording_tick, input_activity, queued_control,
                     usb_host_ready, f);
    }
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
