/// @file

// Extended drawing renderer (docs/display.md#extended-drawing): applies
// an extended frame (draw.hpp ExtendedFrame, RgbaFrame, GlyphFrame) to a synth's,
// an effect's or a drum kit's artwork. Only an extended display's generated
// screen.cpp includes this, after its display_binding.hpp; plain displays keep
// ScreenDrawing.hpp.
#pragma once
#include "Screen.hpp"
#include "ScreenHeader.hpp"
#include "../player/NoteActivity.hpp"
#include "../audio/AmpEnvelope.hpp"
#include "../drum/DrumSend.hpp"
#include "ExtendedRetained.hpp"
#include "../drum/KitScreen.hpp"

/// @brief Establish the initial display snapshot after a page change.
/// @return Activation token for distinguishing consecutive visits to a page.
extern "C" opxy::u32 sdk_screen_activation(opxy::u32, opxy::u32) __asm__("sdk_screen_activation");

namespace opxy { namespace screen { namespace {
/// One typed GUI state, input and frame; never accessed by audio callbacks.
binding::DisplayState extended_state;
/// Identifies a new visit to the machine page.
u32 extended_activation;
/// Values supplied to the page for this repaint.
binding::DisplayInput extended_input;
/// Frame callback for the active display.
binding::Frame extended_frame;

/// @brief A whole-screen canvas has no stock title or value leaves: the page's controls as refresh_controls
///     reads them for a synth or an effect, without writing any stock text.
/// @param o Live base used by retained artwork rendering.
/// @param controls Live controls used by retained artwork rendering.
/// @return False if `!o->svg` or a subsequent check fails.
inline bool canvas_controls(Base* o, Controls& controls) {
    if (!o->svg) return false;
    controls.track = selected_track();
    controls.shift = 0;
    controls.choosing = false;
    controls.model = controls.pad = 0;
    controls.pan = controls.level = 0;
    controls.line = 0;
    for (u32 i = 0; i < platform::kDrumPadFields; ++i) controls.pads[i] = 0;
    for (u32 i = 0; i < 4; ++i) controls.choices[i] = 0;
    platform::SendView view;
    if (sdk_send_view(controls.track, &view)) {
        for (u32 i = 0; i < parameter_slots; ++i) controls.slots[i] = view.slots[i];
        for (u32 i = 0; i < page_controls; ++i) {
            controls.shown[i] = view.shown[i];
            controls.values[i] = view.values[i];
        }
        controls.shift = view.shift;
        for (u32 i = 0; i < 4; ++i) controls.choices[i] = view.choices[i];
        controls.valid = true;
        return true;
    }
    sdk_synth_shown(controls.track, controls.shown);
    controls.line = controls.shown[0] >= page_controls ? 1 : 0;
    for (u32 i = 0; i < page_controls; ++i) controls.values[i] = 0;
    for (u32 i = 0; i < parameter_slots; ++i) controls.slots[i] = 0;
    u32 words[parameter_slots];
    controls.valid = read_shown(parameters(controls.track), controls, words);
    return true;
}

// A whole-screen drum kit's header (fullCanvas on a kit): the SDK header's bar,
// values and titles, composed over the kit's drawing (tooling/screen.py kit_header)
// and shown only while Shift is held, where the kit's Shift page names what Shift
// chooses. Otherwise the bar is hidden and the eight texts are blank, written
// after refresh_controls each frame. Other screens compile none of this.
/// Kit controls overlaid on a full-canvas drum screen while editing.
template <bool Kit> struct CanvasKitHeader {
    /// @brief Establish the initial state for retained artwork rendering.
    static void clear() {}
    /// @brief Establish the initial state for retained artwork rendering.
    static void init(Base*) {}
    /// @brief Show the current record for retained artwork rendering.
    static void show(Base*, bool) {}
};
/// Kit controls overlaid on a full-canvas drum screen while editing.
struct CanvasKitBar {
    PathNode* nodes[8]; /**< Reference to nodes used by retained artwork rendering. */
    u8 visibility[8]; /**< Fixed storage for visibility in retained artwork rendering. */
};
/// Retained canvas kit bar for retained artwork rendering.
CanvasKitBar canvas_kit_bar;
/// Kit controls overlaid on a full-canvas drum screen while editing.
template <> struct CanvasKitHeader<true> {
    /// @brief No bar until the artwork has loaded: nothing kept from an earlier one.
    static void clear() { for (u32 i = 0; i < 8; ++i) canvas_kit_bar.nodes[i] = 0; }
    /// @brief After bind_controls: the bar's eight blocks, hidden until Shift is held.
    /// @param o Live base used by retained artwork rendering.
    static void init(Base* o) {
        static const char* const ids[8] = {"bar_0", "bar_1", "bar_2", "bar_3", "bar_4", "bar_5", "bar_6", "bar_7"};
        CanvasKitBar& bar = canvas_kit_bar;
        for (u32 i = 0; i < 8; ++i) {
            bar.nodes[i] = path_node(find(o, ids[i]));
            bar.visibility[i] = bar.nodes[i] ? reinterpret_cast<u8*>(bar.nodes[i])[visibility_byte] : 0;
        }
        show(o, false);
    }
    /// @brief Show the current record for retained artwork rendering.
    /// @param o Live base used by retained artwork rendering.
    /// @param shifted Enable the shifted path for this call.
    static void show(Base* o, bool shifted) {
        CanvasKitBar& bar = canvas_kit_bar;
        for (u32 i = 0; i < 8; ++i)
            if (bar.nodes[i]) reinterpret_cast<u8*>(bar.nodes[i])[visibility_byte] = shifted ? bar.visibility[i] : 0;
        if (shifted) return;
        for (u32 i = 0; i < page_controls; ++i) {
            if (Leaf* title = text_node(o->titles[i])) set_text(title, "");
            if (Leaf* value = text_node(o->values[i])) set_text(value, "");
        }
    }
};

// Machine: ids[] names the artwork's nodes (the first are the mutable paths),
// then its text slots, then its palette entries; glyph_ids[] each glyph
// definition's two outlines; kit whether it is a drum kit's screen, with
// played_pad, selected_key and kit_controls as ScreenDrawing.hpp's.
/// Storage and dispatch for optional drawing features, kept separate from ordinary frames.
template <class Machine> struct ExtendedDrawing {
    /// Local name for `binding::Frame` in retained artwork rendering.
    typedef binding::Frame Frame;
    /// Local name for `ExtendedRetained< Frame >` in retained artwork rendering.
    typedef ExtendedRetained<Frame> Renderer;
    /// Stock object prefix used by the adapter. Field order is part of the ABI.
    typedef typename Renderer::Object Object;
    static_assert(sizeof(Machine::ids) / sizeof(Machine::ids[0]) ==
                  Frame::node_count + Frame::text_count + Frame::palette_count, "Drawing artwork IDs");
    /// A synth's or an effect's whole-screen canvas has no stock header; a kit's has the one it shows while
    ///     Shift is held.
    static const bool canvas = binding::full_canvas && !Machine::kit;
    /// Local name for `CanvasKitHeader< binding::full_canvas &&Machine::kit >` in retained artwork
    ///     rendering.
    typedef CanvasKitHeader<binding::full_canvas && Machine::kit> KitHeader;

    /// @brief Establish the initial state for retained artwork rendering.
    /// @param o Live object used by retained artwork rendering.
    static void init(Object* o) {
        clear(o);
        extended_activation = 0;
        if (Machine::played_pad) played.valid = 0;
        KitHeader::clear();
        binding::audio_screen_reset();
        binding::display_reset(&extended_state, &extended_frame);
        if (!o->base.svg) return;
        if (!canvas) bind_controls(&o->base);
        Renderer::template bind<Machine>(o);
        KitHeader::init(&o->base);
    }

    /// @brief Handle animate during retained artwork rendering.
    /// @param o Live object used by retained artwork rendering.
    /// @param controls Read-only controls borrowed for this call.
    static void animate(Object* o, const Controls& controls) {
        if (!controls.valid) return;
        const u32 activation = sdk_screen_activation(o->base.page, controls.track);
        if (activation && activation != extended_activation) {
            binding::audio_screen_reset();
            binding::display_reset(&extended_state, &extended_frame);
            // A reset may reuse earlier nonzero geometry keys with new points.
            for (u32 p = 0; p < Frame::path_count; ++p) o->keys[p] = 0;
            extended_activation = activation;
            if (Machine::played_pad) played.valid = 0;
        }
        draw::Input& input = extended_input;
#if defined(OPXY_SDK_V2)
        if (!Machine::kit) {
            input.trigger_controls[draw::detail::kHeldPitchWords] =
                controls.track < 8 ? draw::detail::kRequestHeldPitches : 0;
        }
#endif
        for (u32 i = 0; i < page_controls; ++i) {
            input.parameters[i] = controls.values[i];
            input.shown[i] = controls.shown[i];
        }
        for (u32 i = 0; i < parameter_slots; ++i) input.slots[i] = controls.slots[i];
        input.model = controls.model;
        input.pan = static_cast<i8>(controls.pan);
        input.level = static_cast<i8>(controls.level);
        input.line = static_cast<u8>(controls.line);
        // A kit's selected key, 0..23 (pad 53 + n); 0 on other screens.
        input.selected_key = Machine::selected_key && controls.pad >= 53 && controls.pad < 77
            ? static_cast<u8>(controls.pad - 53) : 0;
        const u32 pads = sizeof(controls.pads) / sizeof(controls.pads[0]);
        for (u32 i = 0; i < 4; ++i) input.pad[i] = static_cast<i8>(i < pads ? controls.pads[i] : 0);
        for (u32 i = platform::kDrumKitPadFields; i < 4 && i < pads; ++i)
            input.pad[i] = static_cast<i8>(platform::drum_send_shown(static_cast<u32>(controls.pads[i]), Machine::percent_sends));
        input.shift = controls.choosing ? 1 : controls.shift;
        for (u32 i = 0; i < 4; ++i) input.choices[i] = controls.choices[i];
        input.elapsed = o->delta;
        input.track = controls.track;
        input.note_serial = controls.track < 8 ? note_serial(controls.track) : 0;
        // Only a kit supplies a played pad (KitScreen.hpp).
        if (Machine::played_pad) played_pad_snapshot(controls, input.note_serial, input);
        sdk_display_note_activity(controls.track, &input);
        platform::amp_envelope(controls.track, input.amp);
        input.reduced_motion = 0;
        binding::snapshot_audio(extended_input);
        binding::snapshot_encoders(extended_input);
        binding::snapshot_levels(extended_input);
        binding::display_render(&extended_state, &extended_input, &extended_frame);
        binding::finish_audio(extended_input);
        if (!binding::display_valid(&extended_frame)) return;
        Renderer::apply(o, extended_frame);
        if (!binding::full_canvas && !controls.choosing) apply_header(&o->base, extended_frame);
    }

    /// @brief Incoming elapsed time is the dispatcher's, in Q10 seconds.
    /// @param o Live object used by retained artwork rendering.
    /// @param elapsed Time since the previous update.
    static void frame(Object* o, i32 elapsed) {
        o->delta = elapsed;
        Controls controls;
        if (!(canvas ? canvas_controls(&o->base, controls) : refresh_controls(&o->base, controls))) return;
        if (Machine::kit_controls) kit_cells(&o->base, controls);
        // Guarded so a synth's or an effect's frame compiles exactly as before.
        if (Machine::kit) KitHeader::show(&o->base, controls.choosing);
        animate(o, controls);
        draw(&o->base);
        // A drum kit's held pad: Drumline's slide-up strip, over the page.
        if (Machine::kit) draw_hold_strip(controls.track, elapsed);
    }
};
}}} // namespace opxy::screen::<unnamed>
