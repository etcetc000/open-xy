#pragma once
#include <opxy/ui/Frame.hpp>

namespace opxy {
namespace draw {
// Extended drawing (docs/display.md#extended-drawing): opt-in frame
// shapes for synth, effect and drum kit screens and a note player's own
// page (kits and players from SDK 1.28). A display declaring none of the
// extended keys keeps Frame, its renderer and its generated code unchanged.
//
// An affine node carries a whole 2 x 3 matrix, Q10, as SVG matrix(a,b,c,d,x,y):
// non-uniform scale, shear and reflection. With rgba, shade is a packed colour
// (color()); with a palette, a palette entry as for Node.
#if defined(OPXY_SDK_V2)
inline namespace v2 {
#endif
struct AffineNode {
    i32 a, b, c, d, x, y;
    u32 shade;
    Paint paint;
};
struct Matrix {
    i32 a, b, c, d, x, y;
};
// A quadratic path is a command stream: a move, then lines and quadratic
// curves; the first count of its reserved commands are drawn.
#if defined(OPXY_SDK_V2)
enum class PathVerb : u32 {
#else
enum PathVerb : u32 {
#endif
    move_to = 1,
    line_to = 2,
    quadratic_to = 3,
};
struct QuadraticCommand {
    PathVerb kind;
    Point control, end;
};
template <u32 Commands> struct QuadraticPath {
    u32 key, count;
    QuadraticCommand commands[Commands];
};
// A counted path draws the first count of its reserved points.
template <u32 Points> struct CountedPath {
    u32 key, count;
    Point points[Points];
};
template <u32 Size, bool Quadratic, bool Counted> struct PathStorage {
    typedef Path<Size> type;
};
template <u32 Size> struct PathStorage<Size, true, false> {
    typedef QuadraticPath<Size> type;
};
template <u32 Size> struct PathStorage<Size, false, true> {
    typedef CountedPath<Size> type;
};
template <bool Affine> struct NodeKind {
    typedef Node type;
};
template <> struct NodeKind<true> {
    typedef AffineNode type;
};
// Extended path budgets: up to 32 paths and 256 points (coordinate pairs) in
// all; counted paths reserve at most 2816 bytes of path storage.
const u32 extended_paths = 32, extended_points = 256, counted_path_bytes = 2816;
// Affine and cubic path coordinates, and affine translations: +/- 8192 pixels.
const i32 extended_extent = 8192;
// Paths, Points (for a quadratic frame, commands per path), Nodes, Texts and
// Palette as for Frame, then the options the display declares. The layout is
// Frame's, with these path and node types.
template <u32 Paths, u32 Points, u32 Nodes, u32 Texts, u32 Palette, bool Affine, bool Cubic = false,
          u32 OpenPaths = 0, u32 SegmentPaths = 0, bool Quadratic = false, bool Counted = false>
struct ExtendedFrame {
    static const bool extended = true;
    static const bool affine = Affine, cubic = Cubic, quadratic = Quadratic, counted = Counted,
                      rgba = false;
    static const u32 open_paths = OpenPaths, segment_paths = SegmentPaths;
    static const u32 glyph_count = 0, glyph_definition_count = 0, glyph_start = 0;
    static_assert(Paths <= extended_paths && Points <= extended_points &&
                      (Counted ? Paths * (8 + 8 * Points) <= counted_path_bytes
                               : Paths * Points * (Quadratic ? 2 : 1) <= extended_points),
                  "Extended path budget");
    static_assert(!Counted || (Affine && Paths > 0 && Points >= 2 && !Cubic && !Quadratic),
                  "Counted paths are affine polylines");
    static_assert(!Quadratic ||
                      (Affine && Paths > 0 && Points >= 2 && !Cubic && !OpenPaths && !SegmentPaths),
                  "Quadratic paths are affine, without topology masks");
    static_assert(!Cubic || (Paths > 0 && Points == 4 && !OpenPaths && !SegmentPaths),
                  "A cubic path holds its start, two controls and its end");
    static_assert(Paths == 32 ||
                      ((OpenPaths >> (Paths % 32)) == 0 && (SegmentPaths >> (Paths % 32)) == 0),
                  "A topology mask names a path beyond the path count");
    static_assert(!(OpenPaths & SegmentPaths), "Path topology masks overlap");
    typedef typename NodeKind<Affine>::type node_type;
    typedef typename PathStorage<Points, Quadratic, Counted>::type path_type;
    static const u32 path_count = Paths;
    static const u32 point_count = Quadratic ? 0 : Points;
    static const u32 command_capacity = Quadratic ? Points : 0;
    static const u32 node_count = Nodes;
    static const u32 text_count = Texts;
    static const u32 palette_count = Palette;
    path_type paths[Paths > 0 ? Paths : 1];
    node_type nodes[Nodes];
    Text texts[Texts > 0 ? Texts : 1];
    char header[page_controls][header_capacity];
};
template <u32 Paths, u32 Points, u32 Nodes, u32 Texts, u32 Palette, u32 OpenPaths = 0,
          u32 SegmentPaths = 0>
using AffineFrame =
    ExtendedFrame<Paths, Points, Nodes, Texts, Palette, true, false, OpenPaths, SegmentPaths>;
template <u32 Paths, u32 Points, u32 Nodes, u32 Texts, u32 Palette>
using CubicFrame = ExtendedFrame<Paths, Points, Nodes, Texts, Palette, false, true>;
template <u32 Paths, u32 Points, u32 Nodes, u32 Texts, u32 Palette>
using AffineCubicFrame = ExtendedFrame<Paths, Points, Nodes, Texts, Palette, true, true>;
template <u32 Paths, u32 Commands, u32 Nodes, u32 Texts, u32 Palette>
using AffineQuadraticFrame =
    ExtendedFrame<Paths, Commands, Nodes, Texts, Palette, true, false, 0, 0, true>;
template <u32 Paths, u32 Points, u32 Nodes, u32 Texts, u32 Palette, u32 OpenPaths = 0,
          u32 SegmentPaths = 0>
using AffineCountedFrame = ExtendedFrame<Paths, Points, Nodes, Texts, Palette, true, false,
                                         OpenPaths, SegmentPaths, false, true>;
// Frame's nodes and closed outlines, with more than four paths or 64 points.
template <u32 Paths, u32 Points, u32 Nodes, u32 Texts, u32 Palette, u32 OpenPaths = 0,
          u32 SegmentPaths = 0>
using LargeFrame =
    ExtendedFrame<Paths, Points, Nodes, Texts, Palette, false, false, OpenPaths, SegmentPaths>;
// Direct colour: each node's shade is a color() and its paint an rgba_* paint.
// Same layout as its base, which is affine and has no palette.
template <class Base> struct RgbaFrame : Base {
    static_assert(Base::extended && Base::affine && Base::palette_count == 0,
                  "RGBA needs affine nodes and no palette");
    static const bool rgba = true;
};
// A glyph atlas: Instances glyphs, each two owned path nodes from node Start
// on, each showing one of Definitions immutable outlines from the artwork.
// The base's layout, then one definition index per instance.
template <class Base, u32 Instances, u32 Definitions, u32 Start> struct GlyphFrame {
    static const bool extended = true;
    static const bool rgba = Base::rgba, affine = Base::affine, cubic = Base::cubic,
                      quadratic = Base::quadratic, counted = Base::counted;
    static const u32 open_paths = Base::open_paths, segment_paths = Base::segment_paths;
    static const u32 path_count = Base::path_count, point_count = Base::point_count,
                     command_capacity = Base::command_capacity, node_count = Base::node_count,
                     text_count = Base::text_count, palette_count = Base::palette_count;
    static const u32 glyph_count = Instances, glyph_definition_count = Definitions,
                     glyph_start = Start;
    static_assert(Base::extended && Base::glyph_count == 0 && affine && Instances > 0 &&
                      Instances <= 64 && Definitions > 0 && Definitions <= 16 &&
                      Start >= path_count && Start <= node_count &&
                      2 * Instances <= node_count - Start,
                  "Glyph atlas exceeds the declared nodes");
    typedef typename Base::path_type path_type;
    typedef typename Base::node_type node_type;
    path_type paths[path_count > 0 ? path_count : 1];
    node_type nodes[node_count];
    Text texts[text_count > 0 ? text_count : 1];
    char header[page_controls][header_capacity];
    u32 glyphs[Instances];
};
#if defined(OPXY_SDK_V2)
} // namespace v2
#else
// Keep original linkage for frozen v1 objects, including machine-owned display helpers.
inline namespace v1 {
using opxy::draw::AffineNode;
using opxy::draw::Matrix;
using opxy::draw::PathVerb;
using opxy::draw::QuadraticCommand;
using opxy::draw::QuadraticPath;
using opxy::draw::CountedPath;
using opxy::draw::PathStorage;
using opxy::draw::NodeKind;
using opxy::draw::ExtendedFrame;
using opxy::draw::AffineFrame;
using opxy::draw::CubicFrame;
using opxy::draw::AffineCubicFrame;
using opxy::draw::AffineQuadraticFrame;
using opxy::draw::AffineCountedFrame;
using opxy::draw::LargeFrame;
using opxy::draw::RgbaFrame;
using opxy::draw::GlyphFrame;
} // namespace v1
#endif
} // namespace draw
} // namespace opxy
