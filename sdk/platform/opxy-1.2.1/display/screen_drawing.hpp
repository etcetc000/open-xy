/// @file

// Retained drawing renderer: applies the machine's validated draw::Frame to its
// artwork's path outlines, node transforms and paint, text slots and header
// values. Include after the generated display_binding.hpp, which names the
// frame shape.
#pragma once
#include "retained_drawing.hpp"
#include "screen_header.hpp"
#include "../player/note_activity.hpp"
#include "../audio/amp_envelope.hpp"
#include "../drum/drum_send.hpp"

/// @brief Establish the initial display snapshot after a page change.
/// @return Activation token for distinguishing consecutive visits to a page.
extern "C" opxy::u32 sdk_screen_activation(opxy::u32, opxy::u32) __asm__("sdk_screen_activation");
/// @brief Refreshes opxy_sample_overview for a sample engine's own screen (sample_overview.cpp).
extern "C" void sdk_sample_overview_update(opxy::u32) __asm__("sdk_sample_overview_update");

namespace opxy { namespace screen { namespace {
/// One typed GUI state, input and frame; never accessed by audio callbacks.
binding::DisplayState display_state;
/// Identifies a new visit to the machine page.
u32 display_activation;
/// Values supplied to the page for this repaint.
draw::Input display_input;
/// Frame callback for the active display.
binding::Frame display_frame;

// The track's note-start counter: stock counts live and sequenced note starts
// alike. A synth's, a sample engine's and, from SDK 1.21, a drum kit's serial,
// which reads the played pad from its snapshot (sdk_drum_trigger).
/// @brief The track's note-start counter: stock counts live and sequenced note starts alike.
/// @param controls Read-only controls borrowed for this call.
/// @return The encoded result `controls.track < 8 ? note_serial(controls.track) : 0`.
u32 track_note_serial(const Controls& controls) {
    return controls.track < 8 ? note_serial(controls.track) : 0;
}
// A drum kit declaring an SDK before 1.21 keeps the serial it was written
// against: its display is struck only by its selected pad's notes. Audio and
// GUI are separate roles, so this reads only GUI state: when stock's note
// counter moves, the pitches that started since the last frame (newly held,
// or released since) are mapped to their pads. A start no pitch accounts for
// strikes as before, so the screen never misses a hit it cannot place.
/// A drum kit declaring an SDK before 1.21 keeps the serial it was written against: its display is struck
///     only by its selected pad's notes.
struct PadNotes {
    u32 track, /**< Stock track index for this operation. */
        valid, /**< The associated data passed its availability checks. */
        notes, /**< Retained notes for binding the visible machine page. */
        serial; /**< Wrapping event counter used to distinguish updates. */
    u8 held[128], /**< Input retained until its matching release. */
        released[128], /**< Fixed storage for released in binding the visible machine page. */
        now[128], /**< Fixed storage for now in binding the visible machine page. */
        now_released[128]; /**< Fixed storage for now released in binding the visible machine page. */
};
/// Note activity associated with individual pads.
PadNotes pad_notes;
/// @brief Resolve selected pad serial for binding the visible machine page.
/// @param controls Read-only controls borrowed for this call.
/// @return Selected pad serial with an explicit zero fallback.
u32 selected_pad_serial(const Controls& controls) {
    if (controls.track >= 8) return 0;
    const u32 notes = note_serial(controls.track);
    if (!controls.pad) {
        pad_notes.valid = 0;
        return notes;
    }
    PadNotes& s = pad_notes;
    sdk_note_pitches(controls.track, s.now, s.now_released);
    if (s.valid && s.track == controls.track && notes != s.notes) {
        bool placed = false, struck = false;
        for (u32 p = 0; p < 128 && !struck; ++p) {
            const bool released = s.now_released[p] != s.released[p];
            if (!(s.now[p] && !s.held[p]) && !(released && (s.now[p] || !s.held[p]))) continue;
            placed = true;
            struck = sdk_drum_pad(controls.track, p) == controls.pad;
        }
        if (struck || !placed) ++s.serial;
    }
    for (u32 p = 0; p < 128; ++p) {
        s.held[p] = s.now[p];
        s.released[p] = s.now_released[p];
    }
    s.track = controls.track;
    s.notes = notes;
    s.valid = 1;
    return s.serial;
}
}}} // namespace opxy::screen::<unnamed>
// Kept here, in this order, so a kit's screen compiles as it did before the extended renderer shared it.
#include "../drum/kit_screen.hpp"
namespace opxy { namespace screen { namespace {

/// Machine: ids[] names mutable paths, other nodes, text slots, then palette entries.
template <class Machine> struct Drawing {
    /// Local name for `binding::Frame` in binding the visible machine page.
    typedef binding::Frame Frame;
    /// Select the @307227045325342155052162132010065137141051005071 policy for binding the visible machine
    ///     page.
    enum { path_count = Frame::path_count, /**< Number of mutable outlines reserved by the definition. */
        point_count = Frame::point_count, /**< Points reserved per path. */
        node_count = Frame::node_count, /**< Number of mutable artwork elements. */
           text_count = Frame::text_count, /**< Available dynamic text leaves. */
               palette_count = Frame::palette_count /**< Palette entries available to a shade selector. */
           };
    static_assert(sizeof(Machine::ids) / sizeof(Machine::ids[0]) == node_count + text_count + palette_count,
                  "Drawing artwork IDs");
    /// Local name for `RetainedDrawing< Frame >` in binding the visible machine page.
    using Renderer = RetainedDrawing<Frame>;
    /// Stock object prefix used by the adapter. Field order is part of the ABI.
    using Object = typename Renderer::Object;
    /// @brief Establish the initial state for binding the visible machine page.
    /// @param o Live object used by binding the visible machine page.
    static void init(Object* o) {
        clear(o);
        display_activation=0;
        played.valid=0;
        binding::display_reset(&display_state,&display_frame);
        if(!o->base.svg)return;
        bind_controls(&o->base);
        Renderer::bind(o,Machine::ids);
    }

    /// @brief Handle animate during binding the visible machine page.
    /// @param o Live object used by binding the visible machine page.
    /// @param controls Read-only controls borrowed for this call.
    static void animate(Object* o, const Controls& controls) {
        if (!controls.valid) return;
        const u32 activation = sdk_screen_activation(o->base.page, controls.track);
        if (activation && activation != display_activation) {
            binding::display_reset(&display_state, &display_frame);
            // A reset may reuse earlier nonzero geometry keys with new points.
            for (u32 p = 0; p < path_count; ++p) o->keys[p] = 0;
            display_activation = activation;
            played.valid = 0;
        }
        for (u32 i = 0; i < page_controls; ++i) {
            display_input.parameters[i] = controls.values[i];
            display_input.shown[i] = controls.shown[i];
        }
        for (u32 i = 0; i < parameter_slots; ++i) display_input.slots[i] = controls.slots[i];
        display_input.model = controls.model;
        display_input.pan = static_cast<i8>(controls.pan);
        display_input.level = static_cast<i8>(controls.level);
        display_input.line = static_cast<u8>(controls.line);
        // A kit declaring SDK 1.23 or later: its selected key, 0..23 (pad 53 + n); 0 otherwise.
        display_input.selected_key = Machine::selected_key && controls.pad >= 53 && controls.pad < 77
            ? static_cast<u8>(controls.pad - 53) : 0;
        const u32 pads = sizeof(controls.pads) / sizeof(controls.pads[0]);
        for (u32 i = 0; i < 4; ++i) display_input.pad[i] = static_cast<i8>(i < pads ? controls.pads[i] : 0);
        // FX I and FX II: a send's index (drum_send.hpp) as the kit's SDK reads it.
        for (u32 i = platform::kDrumKitPadFields; i < 4 && i < pads; ++i)
            display_input.pad[i] = static_cast<i8>(platform::drum_send_shown(static_cast<u32>(controls.pads[i]), Machine::percent_sends));
        display_input.shift = controls.choosing ? 1 : controls.shift;
        for (u32 i = 0; i < 4; ++i) display_input.choices[i] = controls.choices[i];
        display_input.elapsed = o->delta;
        display_input.track = controls.track;
        // played_pad: a drum kit declaring SDK 1.21 or later, which reads the
        // track's serial and, once it has moved since activation, the played
        // pad's snapshot; selected_pad: an older kit, struck by its selected
        // pad only. Other screens never write the snapshot, which stays zero.
        if (Machine::selected_pad) {
            display_input.note_serial = selected_pad_serial(controls);
        } else {
            display_input.note_serial = track_note_serial(controls);
            if (Machine::played_pad) played_pad_snapshot(controls, display_input.note_serial, display_input);
        }
        sdk_display_note_activity(controls.track, &display_input);
        // A sample engine's own screen reads its sample (opxy_sample_overview).
        if (Machine::sample) sdk_sample_overview_update(controls.track);
        platform::amp_envelope(controls.track, display_input.amp);
        display_input.reduced_motion = 0;
        binding::display_render(&display_state, &display_input, &display_frame);
        if (!binding::display_valid(&display_frame)) return;
        Renderer::apply(o,display_frame);
        // Keep the drum Shift page blank; other screens share header overrides.
        if (!controls.choosing) apply_header(&o->base, display_frame);
    }

    /// @brief Incoming elapsed time is the dispatcher's, in Q10 seconds.
    /// @param o Live object used by binding the visible machine page.
    /// @param elapsed Time since the previous update.
    static void frame(Object* o, i32 elapsed) {
        o->delta = elapsed;
        Controls controls;
        if (!refresh_controls(&o->base, controls)) return;
        if (Machine::kit_controls) kit_cells(&o->base, controls);
        animate(o, controls);
        draw(&o->base);
        // A drum kit's held pad: Drumline's slide-up strip, over the page.
        draw_hold_strip(controls.track, elapsed);
    }
};
}}} // namespace opxy::screen::<unnamed>
