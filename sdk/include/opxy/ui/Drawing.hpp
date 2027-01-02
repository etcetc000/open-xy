/// @file
#pragma once
#include <opxy/detail/ui/Validate.hpp>
#include <opxy/math/Trig.hpp>
#include <opxy/ui/ExtendedFrame.hpp>
#include <opxy/ui/NoteTracker.hpp>

namespace opxy {
namespace draw {
// Optional shared GUI lifecycle callback; ADL finds the display owner's overload.
// Existing displays need not implement it. Never called by an audio callback.
namespace detail {
/// @brief Forward a GUI reset to a display handler when one is available.
/// @param state Persistent history owned by the caller.
/// @param slot Saved parameter position.
/// @return Whether the handler ran.
template <class S>
static inline auto parameter_reset(S& state, u32 slot, int)
    -> decltype(display_parameter_reset(state, slot), void())
{
    display_parameter_reset(state, slot);
}
/// @brief Forward a GUI reset to a display handler when one is available.
template <class S> static inline void parameter_reset(S&, u32, ...)
{
}
} // namespace detail
/// @brief Forward a GUI reset to a display handler when one is available.
/// @param state Persistent history owned by the caller.
/// @param slot Saved parameter position.
template <class S> static inline void parameter_reset(S& state, u32 slot)
{
    detail::parameter_reset(state, slot, 0);
}
// The helpers below are static: each file that uses one keeps its own copy, so two
// machines in one firmware never define the same symbol (docs/toolchain.md).
// Defined floor division by 1024 on both compilers, including negative values.
// Callers keep products inside int32. No floating point or runtime division.
/// @brief Round a Q10 coordinate down to a whole pixel.
/// @param value Source word before conversion.
/// @return Whole pixels rounded toward negative infinity.
static inline i32 floor_q10(i32 value)
{
    return value / unit - (value < 0 && value % unit != 0);
}
/// @brief Limit a coordinate or value to the supplied interval.
/// @param value Source word before conversion.
/// @param low Endpoint of the allowed interval.
/// @param high Endpoint of the allowed interval.
/// @return Nearest value in the allowed interval.
static inline i32 clamp(i32 value, i32 low, i32 high)
{
    return value < low ? low : value > high ? high : value;
}
// Places a node unturned; turn() rotates it afterwards.
/// @brief Set an upright transform and paint for a retained node.
/// @param frame Retained display frame for this GUI update.
/// @param node Artwork element to update.
/// @param x Position in Q10 pixels.
/// @param y Position in Q10 pixels.
/// @param scale Fixed-point multiplier.
/// @param shade Palette index or packed color.
/// @param paint How to apply the new color.
template <class F>
static inline void place(F& frame, u32 node, i32 x, i32 y, i32 scale, u32 shade, Paint paint)
{
    if (node >= F::node_count) {
        return;
    }
    Node& destination = frame.nodes[node];
    destination.x = x;
    destination.y = y;
    destination.scale = scale;
    destination.cos = unit;
    destination.sin = 0;
    destination.shade = shade;
    destination.paint = paint;
}
// Positive unit scale avoids singular matrices in the stock renderer.
/// @brief Remove a retained element from view without invalidating its transform.
/// @param frame Retained display frame for this GUI update.
/// @param node Artwork element to update.
template <class F> static inline void hide(F& frame, u32 node)
{
    place(frame, node, hidden_x * unit, hidden_y * unit, unit, 0, Paint::keep);
}
// Paints a node without moving it.
/// @brief Update paint without moving an existing node.
/// @param frame Retained display frame for this GUI update.
/// @param node Artwork element to update.
/// @param shade Palette index or packed color.
/// @param paint How to apply the new color.
template <class F> static inline void shade(F& frame, u32 node, u32 shade, Paint paint)
{
    if (node >= F::node_count) {
        return;
    }
    frame.nodes[node].shade = shade;
    frame.nodes[node].paint = paint;
}
/// @brief Set a rotated transform and paint for a retained node.
/// @param frame Retained display frame for this GUI update.
/// @param node Artwork element to update.
/// @param turn Signed encoder movement.
template <class F> static inline void turn(F& frame, u32 node, Turn turn)
{
    if (node >= F::node_count) {
        return;
    }
    frame.nodes[node].cos = turn.cos;
    frame.nodes[node].sin = turn.sin;
}
// Copies terminated text, truncating to the capacity and clearing the rest.
/// @brief Copy text up to the limit while leaving room for termination.
/// @param output Caller-owned destination.
/// @param capacity Storage available to the caller, including any terminator.
/// @param input Snapshot borrowed for this callback.
static inline void copy(char* output, u32 capacity, const char* input)
{
    u32 i = 0;
    for (; i + 1 < capacity && input[i]; ++i) {
        output[i] = input[i];
    }
    for (; i < capacity; ++i) {
        output[i] = 0;
    }
}
/// @brief Set the text, position and scale of a retained label.
/// @param frame Retained display frame for this GUI update.
/// @param slot Saved parameter position.
/// @param x Position in Q10 pixels.
/// @param y Position in Q10 pixels.
/// @param scale Fixed-point multiplier.
/// @param input Snapshot borrowed for this callback.
template <class F>
static inline void text(F& frame, u32 slot, i32 x, i32 y, i32 scale, const char* input)
{
    if (slot >= F::text_count) {
        return;
    }
    Text& destination = frame.texts[slot];
    destination.x = x;
    destination.y = y;
    destination.scale = scale;
    copy(destination.chars, text_capacity, input);
}
/// @brief Copy a bounded value into a visible header position.
/// @param frame Retained display frame for this GUI update.
/// @param position Positions within the selected range.
/// @param input Snapshot borrowed for this callback.
template <class F> static inline void header(F& frame, u32 position, const char* input)
{
    if (position < page_controls) {
        copy(frame.header[position], header_capacity, input);
    }
}

// The extended frames' setters live in their own namespace, which opxy::draw
// nominates below: draw::affine and calls inside opxy::draw find them, but
// argument-dependent lookup ignores the nomination, so a machine's own helper of
// the same name, called unqualified on draw types, stays unambiguous.
namespace extended_helpers {
// Hides a node until a later frame paints it again; call after its transform
// and paint setters. Extended frames only.
/// @brief Remove a retained element from view without invalidating its transform.
/// @param frame Retained display frame for this GUI update.
/// @param index Zero-based position within the declared capacity.
template <class F> static inline void conceal(F& frame, u32 index)
{
    if (index < F::node_count) {
        frame.nodes[index].paint = Paint::hidden;
        frame.nodes[index].shade = 0;
    }
}
// Shows outline `definition` at glyph instance `instance`.
/// @brief Place one instance of a shared outline.
/// @param frame Retained display frame for this GUI update.
/// @param instance Index of the retained glyph.
/// @param definition Immutable descriptor selected for the control.
template <class F> static inline void glyph(F& frame, u32 instance, u32 definition)
{
    if (instance < F::glyph_count) {
        frame.glyphs[instance] = definition;
    }
}
// A packed colour: red, green, blue and alpha bytes.
/// @brief Pack red, green, blue and alpha for direct-color drawing.
/// @param red Color channel from 0 through 255.
/// @param green Color channel from 0 through 255.
/// @param blue Color channel from 0 through 255.
/// @param alpha Opacity component.
/// @return Packed color for the node.
static inline u32 color(u8 red, u8 green, u8 blue, u8 alpha = 255)
{
    return u32(red) | u32(green) << 8 | u32(blue) << 16 | u32(alpha) << 24;
}
/// @brief Pack red, green, blue and alpha for direct-color drawing.
/// @param frame Retained display frame for this GUI update.
/// @param index Zero-based position within the declared capacity.
/// @param packed Two 16-bit lanes in one word.
/// @param paint How to apply the new color.
template <class F>
static inline void rgba(F& frame, u32 index, u32 packed, Paint paint = Paint::rgba_stroke)
{
    if (index < F::node_count) {
        frame.nodes[index].shade = packed;
        frame.nodes[index].paint = paint;
    }
}
/// @param node Artwork element to update.
/// @return An SVG-compatible transform in Q10.
static inline Matrix matrix(const Node& node)
{
    const i32 a = floor_q10(node.scale * node.cos), b = floor_q10(node.scale * node.sin);
    const Matrix m = {a, b, -b, a, node.x, node.y};
    return m;
}
/// @param node Artwork element to update.
/// @return An SVG-compatible transform in Q10.
static inline Matrix matrix(const AffineNode& node)
{
    const Matrix m = {node.a, node.b, node.c, node.d, node.x, node.y};
    return m;
}
/// @brief Place an artwork element with a complete Q10 matrix.
/// @param frame Retained display frame for this GUI update.
/// @param index Zero-based position within the declared capacity.
/// @param value Source word before conversion.
/// @param shade Palette index or packed color.
/// @param paint How to apply the new color.
template <class F>
static inline void affine(F& frame, u32 index, Matrix value, u32 shade = 0,
                          Paint paint = Paint::keep)
{
    if (index >= F::node_count) {
        return;
    }
    AffineNode& node = frame.nodes[index];
    node.a = value.a;
    node.b = value.b;
    node.c = value.c;
    node.d = value.d;
    node.x = value.x;
    node.y = value.y;
    node.shade = shade;
    node.paint = paint;
}
} // namespace extended_helpers
using namespace extended_helpers;
} // namespace draw
} // namespace opxy
