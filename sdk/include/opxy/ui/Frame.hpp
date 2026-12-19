#pragma once
#include <opxy/core/Types.hpp>

namespace opxy {
namespace draw {
// Retained drawing: the one display contract. The machine declares its frame's
// budget in definition.json (resources.display) and names the same shape here:
//   using Frame = opxy::draw::Frame<2, 64, 28, 1, 16>;  // paths, points, nodes, texts, palette
// The SDK renderers bind each slot to the artwork element of the same index
// (<prefix>_node_<i>, <prefix>_text_<i>, <prefix>_palette_<i>) and apply the
// frame to it. Coordinates, scales and unit vectors are Q10; palette selectors
// index the artwork's palette entries. Characters, dials, keyboards and other
// patterns are the machine's own code filling nodes, not separate contracts.
const i32 unit = q10_unit;
// Bounds in pixels. Path points are relative to their node; node and text
// positions cover the screen plus a margin, so an element can be parked out of view.
// hide() parks at the bottom-right corner, 160 pixels right of and 100 below the
// 480 x 220 screen: only an element reaching further both left and up still shows.
const i32 path_extent = 64;
const i32 node_left = -64, node_right = 640, node_top = -64, node_bottom = 320;
const i32 hidden_x = node_right, hidden_y = node_bottom;
// Terminated text: a text slot holds at most 23 characters, a header value 7.
const u32 text_capacity = 24, header_capacity = 8;
// The rgba_* paints and hidden belong to extended frames only (see "Extended
// drawing" below); a Frame refuses them.
#if defined(OPXY_SDK_V2)
inline namespace v2 {
#endif
#if defined(OPXY_SDK_V2)
enum class Paint : u32 {
#else
enum Paint : u32 {
#endif
    keep = 0,
    stroke = 1,
    fill_and_stroke = 2,
    rgba_stroke = 3,
    rgba_fill_and_stroke = 4,
    rgba_fill = 5,
    hidden = 6,
};
struct Point {
    i32 x, y;
};
// A clockwise rotation as a Q10 unit vector; {unit, 0} is no rotation.
struct Turn {
    i32 cos, sin;
};
template <u32 Points> struct Path {
    u32 key;
    Point points[Points];
};
// Every frame sets each node's whole transform: its origin at (x, y), with a
// uniform scale, turned by {cos, sin}. An element authored at its place on
// screen, with no transform, stays there at (0, 0), unit scale and no turn.
// Paint selects palette entry `shade` for its stroke, or its fill and stroke;
// keep leaves the paint as it is.
struct Node {
    i32 x, y, scale, cos, sin;
    u32 shade;
    Paint paint;
};
// A text slot: its characters, placed like a node without turning.
struct Text {
    i32 x, y, scale;
    char chars[text_capacity];
};
// Paths are nodes 0..Paths-1: mutable outlines of exactly Points points.
// Without paths or text slots, their array keeps one unused element, so every
// frame is standard C++ with the layout the renderers expect.
// header replaces the stock value shown for each control position; an empty
// string keeps the stock value.
template <u32 Paths, u32 Points, u32 Nodes, u32 Texts, u32 Palette> struct Frame {
    static const u32 path_count = Paths;
    static const u32 point_count = Points;
    static const u32 node_count = Nodes;
    static const u32 text_count = Texts;
    static const u32 palette_count = Palette;
    using path_type = draw::Path<Points>;
    path_type paths[Paths > 0 ? Paths : 1];
    Node nodes[Nodes];
    Text texts[Texts > 0 ? Texts : 1];
    char header[page_controls][header_capacity];
};
static_assert(sizeof(Node) == 28 && sizeof(Text) == 36, "Drawing frame layout (display.mjs)");
#if defined(OPXY_SDK_V2)
} // namespace v2
#else
// Keep original linkage for frozen v1 objects, including machine-owned display helpers.
inline namespace v1 {
using opxy::draw::Paint;
using opxy::draw::Point;
using opxy::draw::Turn;
using opxy::draw::Path;
using opxy::draw::Node;
using opxy::draw::Text;
using opxy::draw::Frame;
} // namespace v1
#endif
} // namespace draw
} // namespace opxy
