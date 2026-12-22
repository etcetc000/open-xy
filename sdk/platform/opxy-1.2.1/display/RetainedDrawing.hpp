/// @file

#pragma once
#include "Screen.hpp"
namespace opxy {
namespace screen {
namespace {
/// Last applied geometry and paint, used to skip unchanged display work.
template <class Frame> struct RetainedDrawing {
    /// Select the @230242053105331021252170025220014322155024165005 policy for retained artwork rendering.
    enum {
        path_count = Frame::path_count, /**< Number of mutable outlines reserved by the definition. */
        point_count = Frame::point_count, /**< Points reserved per path. */
        node_count = Frame::node_count, /**< Number of mutable artwork elements. */
        text_count = Frame::text_count, /**< Available dynamic text leaves. */
        palette_count = Frame::palette_count ///< Available shade indices.
    };
    /// Stock object prefix used by the adapter. Field order is part of the ABI.
    struct Object {
        /// Origin for relative addressing.
        Base base;
        /// Path leaves, or 0 when missing or foreign.
        PathNode *nodes[node_count];
        /// Text leaves, or 0.
        Leaf *texts[text_count > 0 ? text_count : 1];
        /// Each slot's applied text.
        char shown[text_count > 0 ? text_count : 1][draw::text_capacity];
        /// Packed palette entry IDs, or 0.
        u32 palette[palette_count];
        /// Elapsed time of the current frame, Q10 seconds.
        i32 delta;
        /// Each path's command vector.
        u32 geometry[path_count > 0 ? path_count : 1];
                                                       // as validated at init
        /// Each path's last applied key.
        u32 keys[path_count > 0 ? path_count : 1];
    };

    /// @brief The path's command vector begin if it is exactly M, (points - 1) L, Z, or 0.
    /// @param raw Representation supplied by the stock adapter.
    /// @return Geometry with an explicit zero fallback.
    static u32 geometry(void *raw) {
        const PathNode *node = path_node(raw);
        if (!node)
            return 0;
        const Vector &v = node->commands;
        if (!v.begin || v.begin & 3 || v.end < v.begin || v.capacity < v.end)
            return 0;
        if (v.end - v.begin != 32 * (point_count + 1) || v.capacity - v.begin > 4096)
            return 0;
        const Command *command = reinterpret_cast<const Command *>(v.begin);
        for (u32 i = 0; i < point_count; ++i)
            if (command[i].type != (i ? 2 : 1))
                return 0;
        return command[point_count].type == 5 ? v.begin : 0;
    }

    /// @brief Copies a changed path's coordinates only while its topology is still the one validated at
    ///     init; types and vector metadata stay intact.
    /// @param o Live object used by retained artwork rendering.
    /// @param frame Read-only frame borrowed for this call.
    /// @param p Operand 3 in the stock calling convention.
    static void apply_path(Object *o, const Frame &frame, u32 p) {
        const typename Frame::path_type &path = frame.paths[p];
        if (path.key == o->keys[p])
            return;
        const u32 begin = geometry(o->nodes[p]);
        if (!begin || begin != o->geometry[p])
            return;
        Command *command = reinterpret_cast<Command *>(begin);
        for (u32 i = 0; i < point_count; ++i) {
            command[i].x = path.points[i].x;
            command[i].y = path.points[i].y;
        }
        invalidate(o->nodes[p]);
        o->keys[p] = path.key;
    }

    /// @brief Each node's matrix is its scale times its turn, at (x, y).
    /// @param o Live object used by retained artwork rendering.
    /// @param frame Read-only frame borrowed for this call.
    /// @param i Zero-based iteration position.
    static void apply_node(Object *o, const Frame &frame, u32 i) {
        const draw::Node &node = frame.nodes[i];
        if (node.paint != draw::Paint::keep)
            paint(o->nodes[i], o->palette[node.shade], node.paint == draw::Paint::fill_and_stroke);
        if (!o->nodes[i])
            return;
        const i32 a = draw::floor_q10(node.scale * node.cos), b = draw::floor_q10(node.scale * node.sin);
        const u32 at[6] = {0, 1, 3, 4, 6, 7};
        const i32 value[6] = {a, b, -b, a, node.x, node.y};
        set_words(&o->nodes[i]->leaf, at, value);
    }

    /// @brief Apply text during retained artwork rendering.
    /// @param o Live object used by retained artwork rendering.
    /// @param frame Read-only frame borrowed for this call.
    /// @param i Zero-based iteration position.
    static void apply_text(Object *o, const Frame &frame, u32 i) {
        const draw::Text &text = frame.texts[i];
        Leaf *leaf = o->texts[i];
        if (!leaf)
            return;
        const u32 at[6] = {0, 1, 3, 4, 6, 7};
        const i32 value[6] = {text.scale, 0, 0, text.scale, text.x, text.y};
        set_words(leaf, at, value);
        char *shown = o->shown[i];
        u32 n = 0;
        while (n < draw::text_capacity && shown[n] == text.chars[n] && text.chars[n])
            ++n;
        if (n < draw::text_capacity && shown[n] == text.chars[n])
            return;
        for (n = 0; n < draw::text_capacity; ++n)
            shown[n] = text.chars[n];
        set_text(leaf, shown);
    }

    /// @brief Bind the current record for retained artwork rendering.
    /// @param o Live object used by retained artwork rendering.
    /// @param ids Byte range for ids.
    static void bind(Object *o, const char *const *ids) {
        for (u32 i = 0; i < node_count; ++i)
            o->nodes[i] = path_node(find(&o->base, ids[i]));
        for (u32 i = 0; i < text_count; ++i) {
            o->texts[i] = text_node(find(&o->base, ids[node_count + i]));
            o->shown[i][0] = 1;
        }
        for (u32 i = 0; i < palette_count; ++i)
            o->palette[i] = palette_ids(find(&o->base, ids[node_count + text_count + i]), o->base.svg);
        for (u32 i = 0; i < path_count; ++i) {
            o->geometry[i] = geometry(o->nodes[i]);
            o->keys[i] = 0;
        }
    }
    /// @brief Advance retained artwork rendering for one service pass.
    /// @param o Live object used by retained artwork rendering.
    /// @param frame Read-only frame borrowed for this call.
    static void apply(Object *o, const Frame &frame) {
        if (!draw::valid(frame))
            return;
        for (u32 p = 0; p < path_count; ++p)
            apply_path(o, frame, p);
        for (u32 i = 0; i < node_count; ++i)
            apply_node(o, frame, i);
        for (u32 i = 0; i < text_count; ++i)
            apply_text(o, frame, i);
    }
};
} // namespace
} // namespace screen
} // namespace opxy
