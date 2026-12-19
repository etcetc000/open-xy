#pragma once
#include <opxy/detail/ui/validate.hpp>
#include <opxy/math/trig.hpp>
#include <opxy/ui/ExtendedFrame.hpp>
#include <opxy/ui/NoteTracker.hpp>

namespace opxy {
namespace draw {
// Optional shared GUI lifecycle callback; ADL finds the display owner's overload.
// Existing displays need not implement it. Never called by an audio callback.
namespace detail {
template <class S>
static inline auto parameter_reset(S& state, u32 slot, int)
    -> decltype(display_parameter_reset(state, slot), void())
{
    display_parameter_reset(state, slot);
}
template <class S> static inline void parameter_reset(S&, u32, ...)
{
}
} // namespace detail
template <class S> static inline void parameter_reset(S& state, u32 slot)
{
    detail::parameter_reset(state, slot, 0);
}
// The helpers below are static: each file that uses one keeps its own copy, so two
// machines in one firmware never define the same symbol (docs/toolchain.md).
// Defined floor division by 1024 on both compilers, including negative values.
// Callers keep products inside int32. No floating point or runtime division.
static inline i32 floor_q10(i32 value)
{
    return value / unit - (value < 0 && value % unit != 0);
}
static inline i32 clamp(i32 value, i32 low, i32 high)
{
    return value < low ? low : value > high ? high : value;
}
// Places a node unturned; turn() rotates it afterwards.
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
template <class F> static inline void hide(F& frame, u32 node)
{
    place(frame, node, hidden_x * unit, hidden_y * unit, unit, 0, Paint::keep);
}
// Paints a node without moving it.
template <class F> static inline void shade(F& frame, u32 node, u32 shade, Paint paint)
{
    if (node >= F::node_count) {
        return;
    }
    frame.nodes[node].shade = shade;
    frame.nodes[node].paint = paint;
}
template <class F> static inline void turn(F& frame, u32 node, Turn turn)
{
    if (node >= F::node_count) {
        return;
    }
    frame.nodes[node].cos = turn.cos;
    frame.nodes[node].sin = turn.sin;
}
// Copies terminated text, truncating to the capacity and clearing the rest.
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
template <class F> static inline void conceal(F& frame, u32 index)
{
    if (index < F::node_count) {
        frame.nodes[index].paint = Paint::hidden;
        frame.nodes[index].shade = 0;
    }
}
// Shows outline `definition` at glyph instance `instance`.
template <class F> static inline void glyph(F& frame, u32 instance, u32 definition)
{
    if (instance < F::glyph_count) {
        frame.glyphs[instance] = definition;
    }
}
// A packed colour: red, green, blue and alpha bytes.
static inline u32 color(u8 red, u8 green, u8 blue, u8 alpha = 255)
{
    return u32(red) | u32(green) << 8 | u32(blue) << 16 | u32(alpha) << 24;
}
template <class F>
static inline void rgba(F& frame, u32 index, u32 packed, Paint paint = Paint::rgba_stroke)
{
    if (index < F::node_count) {
        frame.nodes[index].shade = packed;
        frame.nodes[index].paint = paint;
    }
}
static inline Matrix matrix(const Node& node)
{
    const i32 a = floor_q10(node.scale * node.cos), b = floor_q10(node.scale * node.sin);
    const Matrix m = {a, b, -b, a, node.x, node.y};
    return m;
}
static inline Matrix matrix(const AffineNode& node)
{
    const Matrix m = {node.a, node.b, node.c, node.d, node.x, node.y};
    return m;
}
template <class F>
static inline void affine(F& frame, u32 index, Matrix value, u32 shade = 0, Paint paint = Paint::keep)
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
