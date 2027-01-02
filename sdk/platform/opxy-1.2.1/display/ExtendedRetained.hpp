/// @file

// Extended drawing's retained renderer (docs/display.md#extended-drawing): applies an
// extended frame (draw.hpp ExtendedFrame, RgbaFrame, GlyphFrame) to the artwork of a synth's, an
// effect's or a drum kit's screen (ExtendedDrawing.hpp) or a note player's own page
// (ScreenPlayerDrawing.hpp). It needs no display binding.
#pragma once
#include "Screen.hpp"
#include "PathGeometry.hpp"
#include "RgbaPalette.hpp"
#include "GlyphAtlas.hpp"

namespace opxy { namespace screen { namespace {
// The renderer object: the stock screen, then each node's leaf and the
// visibility byte its artwork gave it, the text leaves and their applied text,
// the palette, the frame's elapsed time, each path's validated command vector
// and last applied key (adapters.screen_bytes).
/// Storage and dispatch for optional drawing features, kept separate from ordinary frames.
template <u32 N, u32 T, u32 P, u32 Paths> struct ExtendedObject {
    /// Origin for relative addressing.
    Base base;
    /// Reference to nodes used by retained artwork rendering.
    PathNode* nodes[N];
    /// Fixed storage for authored visibility in retained artwork rendering.
    u8 authored_visibility[N];
    /// Reference to texts used by retained artwork rendering.
    Leaf* texts[T > 0 ? T : 1];
    /// Mapping between visible controls and stored positions.
    char shown[T > 0 ? T : 1][draw::text_capacity];
    /// Fixed storage for palette in retained artwork rendering.
    u32 palette[P > 0 ? P : 1];
    /// Retained delta for retained artwork rendering.
    i32 delta;
    /// Fixed storage for geometry in retained artwork rendering.
    u32 geometry[Paths > 0 ? Paths : 1];
    /// Input identifiers in dispatch order.
    u32 keys[Paths > 0 ? Paths : 1];
};
// A glyph atlas's renderer object: the same, then the atlas (standard layout, as
// OPXY_SCREEN checks). A frame without glyphs keeps ExtendedObject, its type and
// its code unchanged.
/// A glyph atlas's renderer object: the same, then the atlas (standard layout, as OPXY_SCREEN checks).
template <u32 N, u32 T, u32 P, u32 Paths, u32 Glyphs, u32 Definitions> struct ExtendedGlyphObject {
    /// Origin for relative addressing.
    Base base;
    /// Reference to nodes used by retained artwork rendering.
    PathNode* nodes[N];
    /// Fixed storage for authored visibility in retained artwork rendering.
    u8 authored_visibility[N];
    /// Reference to texts used by retained artwork rendering.
    Leaf* texts[T > 0 ? T : 1];
    /// Mapping between visible controls and stored positions.
    char shown[T > 0 ? T : 1][draw::text_capacity];
    /// Fixed storage for palette in retained artwork rendering.
    u32 palette[P > 0 ? P : 1];
    /// Retained delta for retained artwork rendering.
    i32 delta;
    /// Fixed storage for geometry in retained artwork rendering.
    u32 geometry[Paths > 0 ? Paths : 1];
    /// Input identifiers in dispatch order.
    u32 keys[Paths > 0 ? Paths : 1];
    /// Retained glyph state for retained artwork rendering.
    glyph_detail::State<Glyphs, Definitions> glyph_state;
};
/// Storage and dispatch for optional drawing features, kept separate from ordinary frames.
template <u32 N, u32 T, u32 P, u32 Paths, u32 Glyphs, u32 Definitions> struct ExtendedObjectOf {
    /// Discriminator selecting the registered implementation.
    typedef ExtendedGlyphObject<N, T, P, Paths, Glyphs, Definitions> type;
};
/// Storage and dispatch for optional drawing features, kept separate from ordinary frames.
template <u32 N, u32 T, u32 P, u32 Paths> struct ExtendedObjectOf<N, T, P, Paths, 0, 0> {
    /// Discriminator selecting the registered implementation.
    typedef ExtendedObject<N, T, P, Paths> type;
};
/// Stock path_draw reads this byte of a path leaf before it draws the path.
const u32 visibility_byte = 92;
/// Set in a node's authored_visibility (a flag, 0 or 1) while the node is hidden, so that a frame passes over the
/// hidden nodes without reading or writing their leaves.
const u8 hidden_mark = 0x80;
/// Set there once a node's stroke or its fill is found to be its own (rgba_detail::unique reads every node): the artwork's
/// loading gives the paints out, and only a palette's selection changes a node's afterwards (disown).
const u8 own_stroke_mark = 0x40;
/// The same for its fill.
const u8 own_fill_mark = 0x20;
/// The authored flag without the marks.
const u8 authored_mask = 0x1f;

/// Storage and dispatch for optional drawing features, kept separate from ordinary frames.
template <class Frame> struct ExtendedRetained {
    /// Select the @242074370113004120260127027017275227356221353053 policy for retained artwork rendering.
    enum { path_count = Frame::path_count, /**< Number of mutable outlines reserved by the definition. */
        point_count = Frame::point_count, /**< Points reserved per path. */
        node_count = Frame::node_count, /**< Number of mutable artwork elements. */
           text_count = Frame::text_count, /**< Available dynamic text leaves. */
               palette_count = Frame::palette_count /**< Palette entries available to a shade selector. */
           };
    /// Native backing record specialized for the declared frame budget.
    typedef typename ExtendedObjectOf<node_count, text_count, palette_count, path_count, Frame::glyph_count,
                                      Frame::glyph_definition_count>::type Object;

    /// @brief Resolve kind for retained artwork rendering.
    /// @param path Storage path valid for this operation.
    /// @return Computed path kind for this operation.
    static PathKind kind(u32 path) {
        return Frame::cubic ? cubic_curve : (Frame::segment_paths & (u32(1) << path)) ? separate_segments :
               (Frame::open_paths & (u32(1) << path)) ? open_polyline : closed_polyline;
    }
    /// @brief The path's command vector begin while its command types are still the ones its artwork
    ///     declared (initial: as authored, filling its reservation), or 0.
    /// @param raw Representation supplied by the stock adapter.
    /// @param path Storage path valid for this operation.
    /// @param initial Starting value before edits.
    /// @return Geometry with an explicit zero fallback.
    static u32 geometry(void* raw, u32 path, bool initial = false) {
        const PathNode* node = path_node(raw);
        if (!node) return 0;
        const Vector& v = node->commands;
        if (!v.begin || v.begin & 3 || v.end < v.begin || v.capacity < v.end) return 0;
        if (v.capacity - v.begin > 16384 || (v.end - v.begin) % 32) return 0;
        const PathCommand* command = reinterpret_cast<const PathCommand*>(v.begin);
        if (Frame::quadratic) {
            if (v.capacity - v.begin < 32 * Frame::command_capacity) return 0;
            return quadratic_types(command, (v.end - v.begin) / 32, Frame::command_capacity, initial) ? v.begin : 0;
        }
        if (Frame::counted) {
            if (v.capacity - v.begin < 32 * command_count(point_count, kind(path))) return 0;
            return counted_types(command, (v.end - v.begin) / 32, point_count, kind(path), initial) ? v.begin : 0;
        }
        if (v.end - v.begin != 32 * command_count(point_count, kind(path))) return 0;
        return command_types(command, point_count, kind(path)) ? v.begin : 0;
    }

    // Copies a changed path's coordinates while its vector is still the one
    // validated at bind. Quadratic and counted paths also set their command
    // types and active end, within the reservation; nothing is reallocated.
    /// @brief Copies a changed path's coordinates while its vector is still the one validated at bind.
    /// @param o Live object used by retained artwork rendering.
    /// @param frame Read-only frame borrowed for this call.
    /// @param p Operand 3 in the stock calling convention.
    static void apply_path(Object* o, const Frame& frame, u32 p) {
        const typename Frame::path_type& path = frame.paths[p];
        if (path.key == o->keys[p]) return;
        const u32 begin = geometry(o->nodes[p], p);
        if (!begin || begin != o->geometry[p]) return;
        PathCommand* command = reinterpret_cast<PathCommand*>(begin);
        const u32 count = path_coordinates(command, path, kind(p));
        if (Frame::quadratic || Frame::counted) o->nodes[p]->commands.end = begin + 32 * count;
        invalidate(o->nodes[p]);
        o->keys[p] = path.key;
    }

    /// @brief Whether a node's paint is its own, looked for once.
    /// @param o Live object used by retained artwork rendering.
    /// @param i Zero-based iteration position.
    /// @param fill Its fill, not its stroke.
    /// @return False if another node has the same.
    static bool own_paint(Object* o, u32 i, bool fill) {
        const u8 mark = fill ? own_fill_mark : own_stroke_mark;
        u8& marks = o->authored_visibility[i];
        if (marks & mark) return true;
        if (!rgba_detail::unique(o->nodes, node_count, i, fill)) return false;
        marks |= mark;
        return true;
    }
    /// @brief A node took another paint: any node's may be shared now, so each is looked for again.
    /// @param o Live object used by retained artwork rendering.
    static void disown(Object* o) {
        for (u32 i = 0; i < node_count; ++i)
            o->authored_visibility[i] = static_cast<u8>(o->authored_visibility[i] & ~(own_fill_mark | own_stroke_mark));
    }

    /// @brief A direct colour replaces the node's own paint record, never a shared one.
    /// @param o Live object used by retained artwork rendering.
    /// @param i Zero-based iteration position.
    /// @param color Requested color in the renderer's representation.
    /// @param mode Encoding or operating mode.
    static void apply_rgba(Object* o, u32 i, u32 color, draw::Paint mode) {
        PathNode* node = o->nodes[i];
        if (!node || !o->base.svg) return;
        bool changed = false;
        if (mode != draw::Paint::rgba_fill) {
            const Vector& v = o->base.svg->strokes;
            if (rgba_detail::differs(v.begin, v.end, v.capacity, 20, node->stroke, color) &&
                own_paint(o, i, false))
                changed = rgba_detail::set_color(v.begin, v.end, v.capacity, 20, node->stroke, color);
        }
        if (mode != draw::Paint::rgba_stroke && static_cast<__INT16_TYPE__>(node->fill) > 0) {
            const Vector& v = o->base.svg->fills;
            if (rgba_detail::differs(v.begin, v.end, v.capacity, 4, node->fill, color) &&
                own_paint(o, i, true))
                changed = rgba_detail::set_color(v.begin, v.end, v.capacity, 4, node->fill, color) || changed;
        }
        if (changed) invalidate(node);
    }

    /// @brief Apply node during retained artwork rendering.
    /// @param o Live object used by retained artwork rendering.
    /// @param frame Read-only frame borrowed for this call.
    /// @param i Zero-based iteration position.
    static void apply_node(Object* o, const Frame& frame, u32 i) {
        const typename Frame::node_type& node = frame.nodes[i];
        u8& visibility = o->authored_visibility[i];
        const bool hidden = node.paint == draw::Paint::hidden;
        if (hidden && (visibility & hidden_mark)) return;
        if (!o->nodes[i]) return;
        visibility = hidden ? visibility | hidden_mark : visibility & ~hidden_mark;
        reinterpret_cast<u8*>(o->nodes[i])[visibility_byte] = hidden ? 0 : visibility & authored_mask;
        if (hidden) return;
        if (Frame::rgba && node.paint >= draw::Paint::rgba_stroke) apply_rgba(o, i, node.shade, node.paint);
        else if (node.paint != draw::Paint::keep) {
            const auto stroke = o->nodes[i]->stroke;
            const auto fill = o->nodes[i]->fill;
            paint(o->nodes[i], o->palette[node.shade], node.paint == draw::Paint::fill_and_stroke);
            if (Frame::rgba && (o->nodes[i]->stroke != stroke || o->nodes[i]->fill != fill)) disown(o);
        }
        const draw::Matrix m = draw::matrix(node);
        const u32 at[6] = {0, 1, 3, 4, 6, 7};
        const i32 value[6] = {m.a, m.b, m.c, m.d, m.x, m.y};
        set_words(&o->nodes[i]->leaf, at, value);
    }

    /// @brief Apply text during retained artwork rendering.
    /// @param o Live object used by retained artwork rendering.
    /// @param frame Read-only frame borrowed for this call.
    /// @param i Zero-based iteration position.
    static void apply_text(Object* o, const Frame& frame, u32 i) {
        const draw::Text& text = frame.texts[i];
        Leaf* leaf = o->texts[i];
        if (!leaf) return;
        const u32 at[6] = {0, 1, 3, 4, 6, 7};
        const i32 value[6] = {text.scale, 0, 0, text.scale, text.x, text.y};
        set_words(leaf, at, value);
        char* shown = o->shown[i];
        u32 n = 0;
        while (n < draw::text_capacity && shown[n] == text.chars[n] && text.chars[n]) ++n;
        if (n < draw::text_capacity && shown[n] == text.chars[n]) return;
        for (n = 0; n < draw::text_capacity; ++n) shown[n] = text.chars[n];
        set_text(leaf, shown);
    }

    /// @brief Machine::ids names the nodes (the first are the mutable paths), then the text slots, then the
    ///     palette entries.
    /// @param o Live object used by retained artwork rendering.
    template <class Machine> static void bind(Object* o) {
        for (u32 i = 0; i < node_count; ++i) {
            o->nodes[i] = path_node(find(&o->base, Machine::ids[i]));
            o->authored_visibility[i] = o->nodes[i] ? reinterpret_cast<u8*>(o->nodes[i])[visibility_byte] & authored_mask : 0;
        }
        for (u32 i = 0; i < text_count; ++i) {
            o->texts[i] = text_node(find(&o->base, Machine::ids[node_count + i]));
            o->shown[i][0] = 1;
        }
        for (u32 i = 0; i < palette_count; ++i)
            o->palette[i] = palette_ids(find(&o->base, Machine::ids[node_count + text_count + i]), o->base.svg);
        for (u32 i = 0; i < path_count; ++i) {
            o->geometry[i] = geometry(o->nodes[i], i, true);
            o->keys[i] = 0;
        }
        glyph_detail::Binder<Frame>::template init<Machine>(o);
    }
    /// @brief The frame was validated by display_valid before this.
    /// @param o Live object used by retained artwork rendering.
    /// @param frame Read-only frame borrowed for this call.
    static void apply(Object* o, const Frame& frame) {
        if (!glyph_detail::Binder<Frame>::apply(o, frame)) return;
        for (u32 p = 0; p < path_count; ++p) apply_path(o, frame, p);
        for (u32 i = 0; i < node_count; ++i) apply_node(o, frame, i);
        for (u32 i = 0; i < text_count; ++i) apply_text(o, frame, i);
    }
};
}}} // namespace opxy::screen::<unnamed>
