/// @file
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
/// Drawing scalar representing one pixel, or unity scale.
const i32 unit = q10_unit;
// Bounds in pixels. Path points are relative to their node; node and text
// positions cover the screen plus a margin, so an element can be parked out of view.
// hide() parks at the bottom-right corner, 160 pixels right of and 100 below the
// 480 x 220 screen: only an element reaching further both left and up still shows.
/// Maximum absolute local coordinate in pixels.
const i32 path_extent = 64;
const i32 node_left = -64,       ///< Pixel limit of the renderer's safe margin.
    node_right = 640,            ///< Pixel limit of the renderer's safe margin.
    node_top = -64,              ///< Pixel limit of the renderer's safe margin.
    node_bottom = 320;           ///< Pixel limit of the renderer's safe margin.
const i32 hidden_x = node_right, ///< Off-screen parking coordinate in pixels.
    hidden_y = node_bottom;      ///< Off-screen parking coordinate in pixels.
// Terminated text: a text slot holds at most 23 characters, a header value 7.
const u32 text_capacity = 24, ///< Character storage including the final zero byte.
    header_capacity = 8;      ///< Character storage including the final zero byte.
// The rgba_* paints and hidden belong to extended frames only (see "Extended
// drawing" below); a Frame refuses them.
#if defined(OPXY_SDK_V2)
inline namespace v2 {
#endif
#if defined(OPXY_SDK_V2)
/// How the renderer combines a node's outline, interior and shade.
enum class Paint : u32 {
#else
enum Paint : u32 {
#endif
    keep = 0,                 ///< Preserve the artwork's original paint.
    stroke = 1,               ///< Draw only the outline with a palette color.
    fill_and_stroke = 2,      ///< Use the palette for both outline and interior.
    rgba_stroke = 3,          ///< Use a packed color for the outline only.
    rgba_fill_and_stroke = 4, ///< Use a packed color for the whole shape.
    rgba_fill = 5,            ///< Use a packed color for the interior only.
    hidden = 6,               ///< Skip this node on the current frame.
};
/// Q10 pixel coordinates relative to the artwork origin.
struct Point {
    i32 x, ///< Horizontal offset in Q10 pixels.
        y; ///< Vertical offset in Q10 pixels.
};
// A clockwise rotation as a Q10 unit vector; {unit, 0} is no rotation.
/// Clockwise rotation represented by a Q10 unit vector.
struct Turn {
    i32 cos, ///< Horizontal component of the Q10 rotation vector.
        sin; ///< Vertical component of the Q10 rotation vector.
};
/// Mutable outline cached by the renderer until its key changes.
template <u32 Points> struct Path {
    /// Nonzero renderer cache key. Change it when geometry changes.
    u32 key;
    /// Local coordinates relative to the node origin.
    Point points[Points];
};
// Every frame sets each node's whole transform: its origin at (x, y), with a
// uniform scale, turned by {cos, sin}. An element authored at its place on
// screen, with no transform, stays there at (0, 0), unit scale and no turn.
// Paint selects palette entry `shade` for its stroke, or its fill and stroke;
// keep leaves the paint as it is.
/// Complete Q10 transform and paint applied to one artwork element.
struct Node {
    i32 x,     ///< Horizontal offset in Q10 pixels.
        y,     ///< Vertical offset in Q10 pixels.
        scale, ///< Uniform zoom in Q10, with 1024 at authored size.
        cos,   ///< Horizontal component of the Q10 rotation vector.
        sin;   ///< Vertical component of the Q10 rotation vector.
    /// Palette index, or packed color in RGBA mode.
    u32 shade;
    /// How to repaint the authored element this frame.
    Paint paint;
};
// A text slot: its characters, placed like a node without turning.
/// Upright text leaf with a bounded, terminated character buffer.
struct Text {
    i32 x,     ///< Horizontal offset in Q10 pixels.
        y,     ///< Vertical offset in Q10 pixels.
        scale; ///< Uniform zoom in Q10, with 1024 at authored size.
    /// Terminated display text, at most 23 visible characters.
    char chars[text_capacity];
};
// Paths are nodes 0..Paths-1: mutable outlines of exactly Points points.
// Without paths or text slots, their array keeps one unused element, so every
// frame is standard C++ with the layout the renderers expect.
// header replaces the stock value shown for each control position; an empty
// string keeps the stock value.
/// Retained display state. Initialize every slot on the first draw after reset.
template <u32 Paths, u32 Points, u32 Nodes, u32 Texts, u32 Palette> struct Frame {
    /// Number of mutable outlines reserved by the definition.
    static const u32 path_count = Paths;
    /// Points reserved per path.
    static const u32 point_count = Points;
    /// Number of mutable artwork elements.
    static const u32 node_count = Nodes;
    /// Available dynamic text leaves.
    static const u32 text_count = Texts;
    /// Palette entries available to a shade selector.
    static const u32 palette_count = Palette;
    /// Concrete record selected at compile time by the frame budget.
    using path_type = draw::Path<Points>;
    /// Mutable outlines in artwork order.
    path_type paths[Paths > 0 ? Paths : 1];
    /// Per-element transforms applied on this frame.
    Node nodes[Nodes];
    /// Dynamic text leaves independent of header slots.
    Text texts[Texts > 0 ? Texts : 1];
    /// Per-position value overrides. Empty text retains the host caption.
    char header[page_controls][header_capacity];
};
static_assert(sizeof(Node) == 28 && sizeof(Text) == 36, "Drawing frame layout (display.mjs)");
#if defined(OPXY_SDK_V2)
} // namespace v2
#else
// Keep original linkage for frozen v1 objects, including machine-owned display helpers.
inline namespace v1 {
using opxy::draw::Frame;
using opxy::draw::Node;
using opxy::draw::Paint;
using opxy::draw::Path;
using opxy::draw::Point;
using opxy::draw::Text;
using opxy::draw::Turn;
} // namespace v1
#endif
} // namespace draw
} // namespace opxy
