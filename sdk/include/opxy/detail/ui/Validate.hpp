/// @file

#pragma once
#include <opxy/ui/ExtendedFrame.hpp>

namespace opxy {
namespace draw {
/// @brief Check the terminated condition for validate.
/// @param text Character input for this operation.
/// @param capacity Upper bound on writable elements.
/// @return Whether the terminated check succeeded.
static inline bool terminated(const char* text, u32 capacity)
{
    for (u32 i = 0; i < capacity; ++i) {
        if (!text[i]) {
            return true;
        }
    }
    return false;
}
/// @brief Check the placement condition for validate.
/// @param x,y Coordinate in the current transform.
/// @param scale Scale of the stored value relative to unity.
/// @return Whether the placement check succeeded.
static inline bool placement(i32 x, i32 y, i32 scale)
{
    return x >= node_left * unit && x <= node_right * unit && y >= node_top * unit &&
           y <= node_bottom * unit && scale > 0 && scale <= 2 * unit;
}
/// @brief A rotation, never a scale or skew: a unit vector within Q10 rounding.
/// @param cos,sin Component of the rotation vector.
/// @return Whether the rotation valid check succeeded.
static inline bool rotation_valid(i32 cos, i32 sin)
{
    if (cos < -unit || cos > unit || sin < -unit || sin > unit) {
        return false;
    }
    const i32 length = cos * cos + sin * sin;
    return length >= unit * unit / 16 * 15 && length <= unit * unit / 16 * 17;
}
/// @brief Both backends check the complete frame before applying it.
/// @param frame Read-only f borrowed for this call.
/// @return False if `!frame.paths[p].key` or a subsequent check fails.
template <class F> static inline bool valid(const F& frame)
{
    for (u32 p = 0; p < F::path_count; ++p) {
        if (!frame.paths[p].key) {
            return false;
        }
        for (u32 i = 0; i < F::point_count; ++i) {
            const Point& point = frame.paths[p].points[i];
            if (point.x < -path_extent * unit || point.x > path_extent * unit ||
                point.y < -path_extent * unit || point.y > path_extent * unit) {
                return false;
            }
        }
    }
    for (u32 i = 0; i < F::node_count; ++i) {
        const Node& node = frame.nodes[i];
        if (!placement(node.x, node.y, node.scale) || !rotation_valid(node.cos, node.sin) ||
            node.shade >= F::palette_count || node.paint > Paint::fill_and_stroke) {
            return false;
        }
    }
    for (u32 i = 0; i < F::text_count; ++i) {
        const Text& text = frame.texts[i];
        if (!placement(text.x, text.y, text.scale) || !terminated(text.chars, text_capacity)) {
            return false;
        }
    }
    for (u32 i = 0; i < page_controls; ++i) {
        if (!terminated(frame.header[i], header_capacity)) {
            return false;
        }
    }
    return true;
}
namespace detail {
/// @brief Check the node valid condition for validate.
/// @param node Read-only node borrowed for this call.
/// @return True when `placement(node.x, node.y, node.scale) && rotation_valid(node.cos, node.sin)`.
static inline bool node_valid(const Node& node)
{
    return placement(node.x, node.y, node.scale) && rotation_valid(node.cos, node.sin);
}
/// @brief Matrix words within +/- 16, translation within the extended extent.
/// @param node Read-only affine node borrowed for this call.
/// @return Whether the node valid check succeeded.
static inline bool node_valid(const AffineNode& node)
{
    const i32 limit = 16 * unit, translation = extended_extent * unit;
    return node.a >= -limit && node.a <= limit && node.b >= -limit && node.b <= limit &&
           node.c >= -limit && node.c <= limit && node.d >= -limit && node.d <= limit &&
           node.x >= -translation && node.x <= translation && node.y >= -translation &&
           node.y <= translation;
}
/// @brief Check the point valid condition for validate.
/// @param point Coordinates in the current path.
/// @param extent Maximum range available for this operation.
/// @return Whether the point valid check succeeded.
static inline bool point_valid(Point point, i32 extent)
{
    return point.x >= -extent * unit && point.x <= extent * unit && point.y >= -extent * unit &&
           point.y <= extent * unit;
}
/// @brief Plain paths keep Frame's extent unless the frame is affine or cubic.
/// @param path Read-only path< points > borrowed for this call.
/// @param wide Enable the wide path for this call.
/// @return False if `!path.key` or a subsequent check fails.
template <u32 Points> static inline bool path_valid(const Path<Points>& path, bool wide)
{
    if (!path.key) {
        return false;
    }
    for (u32 i = 0; i < Points; ++i) {
        if (!point_valid(path.points[i], wide ? extended_extent : path_extent)) {
            return false;
        }
    }
    return true;
}
/// @brief Check the path valid condition for validate.
/// @param path Read-only quadratic path< commands > borrowed for this call.
/// @return False if `!path.key || path.count < 2 || path.count > Commands` or a subsequent check
/// fails.
template <u32 Commands> static inline bool path_valid(const QuadraticPath<Commands>& path, bool)
{
    if (!path.key || path.count < 2 || path.count > Commands) {
        return false;
    }
    for (u32 i = 0; i < path.count; ++i) {
        const QuadraticCommand& command = path.commands[i];
        if ((i == 0
                 ? command.kind != PathVerb::move_to
                 : command.kind != PathVerb::line_to && command.kind != PathVerb::quadratic_to) ||
            !point_valid(command.end, extended_extent)) {
            return false;
        }
        if (command.kind == PathVerb::quadratic_to &&
            !point_valid(command.control, extended_extent)) {
            return false;
        }
    }
    return true;
}
/// @brief Check the path valid condition for validate.
/// @param path Read-only counted path< points > borrowed for this call.
/// @return False if `!path.key || path.count < 2 || path.count > Points` or a subsequent check
/// fails.
template <u32 Points> static inline bool path_valid(const CountedPath<Points>& path, bool)
{
    if (!path.key || path.count < 2 || path.count > Points) {
        return false;
    }
    for (u32 i = 0; i < path.count; ++i) {
        if (!point_valid(path.points[i], extended_extent)) {
            return false;
        }
    }
    return true;
}
/// @brief Resolve active points for validate.
/// @param path Read-only counted path< points > borrowed for this call.
/// @return Current value of `path.count`.
template <u32 Points> static inline u32 active_points(const CountedPath<Points>& path)
{
    return path.count;
}
/// @brief Resolve active points for validate.
/// @return The fixed value `0` in this implementation.
template <class P> static inline u32 active_points(const P&)
{
    return 0;
}
/// @brief Check the extended valid condition for validate.
/// @param frame Read-only f borrowed for this call.
/// @return False if `!path_valid(frame.paths[p], F::affine || F::cubic)` or a subsequent check
/// fails.
template <class F> static inline bool extended_valid(const F& frame)
{
    u32 active = 0;
    for (u32 p = 0; p < F::path_count; ++p) {
        if (!path_valid(frame.paths[p], F::affine || F::cubic)) {
            return false;
        }
        if (F::counted && (active += active_points(frame.paths[p])) > extended_points) {
            return false;
        }
    }
    for (u32 i = 0; i < F::node_count; ++i) {
        const typename F::node_type& node = frame.nodes[i];
        // Hidden, its place is never read: most nodes of a large frame, every frame.
        if (node.paint == Paint::hidden) {
            if (node.shade != 0) {
                return false;
            }
            continue;
        }
        if (!node_valid(node)) {
            return false;
        }
        if (F::rgba) {
            if (node.paint == Paint::keep
                    ? node.shade != 0
                    : node.paint < Paint::rgba_stroke || node.paint > Paint::rgba_fill) {
                return false;
            }
        } else if (node.paint > Paint::fill_and_stroke ||
                   (F::palette_count ? node.shade >= F::palette_count
                                     : node.paint != Paint::keep || node.shade != 0)) {
            return false;
        }
    }
    for (u32 i = 0; i < F::text_count; ++i) {
        const Text& text = frame.texts[i];
        if (!placement(text.x, text.y, text.scale) || !terminated(text.chars, text_capacity)) {
            return false;
        }
    }
    for (u32 i = 0; i < page_controls; ++i) {
        if (!terminated(frame.header[i], header_capacity)) {
            return false;
        }
    }
    return true;
}
} // namespace detail
// The extended frames' checks, chosen over valid(const F&) as more specialized.
/// @brief The associated data passed its availability checks.
/// @param frame Display or processing frame owned by the caller.
/// @return True when `detail::extended_valid(frame)`.
template <u32 P, u32 Q, u32 N, u32 T, u32 C, bool A, bool Cu, u32 O, u32 S, bool Qu, bool Co>
static inline bool valid(const ExtendedFrame<P, Q, N, T, C, A, Cu, O, S, Qu, Co>& frame)
{
    return detail::extended_valid(frame);
}
/// @brief The associated data passed its availability checks.
/// @param frame Read-only rgba frame< b > borrowed for this call.
/// @return True when `detail::extended_valid(frame)`.
template <class B> static inline bool valid(const RgbaFrame<B>& frame)
{
    return detail::extended_valid(frame);
}
/// @brief The associated data passed its availability checks.
/// @param frame Read-only glyph frame< b, n, d, s > borrowed for this call.
/// @return Whether the valid check succeeded.
template <class B, u32 N, u32 D, u32 S>
static inline bool valid(const GlyphFrame<B, N, D, S>& frame)
{
    for (u32 i = 0; i < N; ++i) {
        if (frame.glyphs[i] >= D) {
            return false;
        }
    }
    return detail::extended_valid(frame);
}
} // namespace draw
} // namespace opxy
