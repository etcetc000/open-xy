/// @file
#pragma once
#include <opxy/ui/Frame.hpp>

namespace opxy {
namespace draw {
// Extended drawing (docs/display.md#extended-drawing): opt-in frame
// shapes for synth, effect and drum kit screens and a note player's own
// page. A display declaring none of the
// extended keys keeps Frame, its renderer and its generated code unchanged.
//
// An affine node carries a whole 2 x 3 matrix, Q10, as SVG matrix(a,b,c,d,x,y):
// non-uniform scale, shear and reflection. With rgba, shade is a packed colour
// (color()); with a palette, a palette entry as for Node.
#if defined(OPXY_SDK_V2)
inline namespace v2 {
#endif
/// SVG transform and paint for one retained artwork node.
struct AffineNode {
    i32 a, ///< Linear part of the SVG transform in column order, scaled by 1024.
        b, ///< Linear part of the SVG transform in column order, scaled by 1024.
        c, ///< Linear part of the SVG transform in column order, scaled by 1024.
        d, ///< Linear part of the SVG transform in column order, scaled by 1024.
        x, ///< Horizontal offset in Q10 pixels.
        y; ///< Vertical offset in Q10 pixels.
    /// Palette index, or packed color in RGBA mode.
    u32 shade;
    /// How to repaint the authored element this frame.
    Paint paint;
};
/// Two-row SVG transform in Q10, including translation.
struct Matrix {
    i32 a, ///< Linear part of the SVG transform in column order, scaled by 1024.
        b, ///< Linear part of the SVG transform in column order, scaled by 1024.
        c, ///< Linear part of the SVG transform in column order, scaled by 1024.
        d, ///< Linear part of the SVG transform in column order, scaled by 1024.
        x, ///< Horizontal offset in Q10 pixels.
        y; ///< Vertical offset in Q10 pixels.
};
// A quadratic path is a command stream: a move, then lines and quadratic
// curves; the first count of its reserved commands are drawn.
#if defined(OPXY_SDK_V2)
/// How to continue the current outline from the previous endpoint.
enum class PathVerb : u32 {
#else
enum PathVerb : u32 {
#endif
    move_to = 1,      ///< Start a new contour without painting.
    line_to = 2,      ///< Connect the last endpoint with a straight line.
    quadratic_to = 3, ///< Bend the segment through a single control point.
};
/// One move, line or quadratic segment in the retained outline.
struct QuadraticCommand {
    /// Operation to apply at this step.
    PathVerb kind;
    Point control, ///< Bend point for a quadratic segment.
        end;       ///< Final point of the current segment.
};
/// Bounded path starting with a move and followed by line or curve commands.
template <u32 Commands> struct QuadraticPath {
    u32 key,   ///< Nonzero renderer cache key. Change it when geometry changes.
        count; ///< Valid elements in the active prefix.
    /// Ordered geometry operations starting with a move.
    QuadraticCommand commands[Commands];
};
// A counted path draws the first count of its reserved points.
/// Variable-length polyline in fixed frame storage.
template <u32 Points> struct CountedPath {
    u32 key,   ///< Nonzero renderer cache key. Change it when geometry changes.
        count; ///< Valid elements in the active prefix.
    /// Local coordinates relative to the node origin.
    Point points[Points];
};
/// Choose fixed, counted or command-based geometry from the declared display budget.
template <u32 Size, bool Quadratic, bool Counted> struct PathStorage {
    /// Concrete record selected at compile time by the frame budget.
    typedef Path<Size> type;
};
/// Choose fixed, counted or command-based geometry from the declared display budget.
template <u32 Size> struct PathStorage<Size, true, false> {
    /// Concrete record selected at compile time by the frame budget.
    typedef QuadraticPath<Size> type;
};
/// Choose fixed, counted or command-based geometry from the declared display budget.
template <u32 Size> struct PathStorage<Size, false, true> {
    /// Concrete record selected at compile time by the frame budget.
    typedef CountedPath<Size> type;
};
/// Choose the transform record at compile time so basic frames pay no matrix cost.
template <bool Affine> struct NodeKind {
    /// Concrete record selected at compile time by the frame budget.
    typedef Node type;
};
/// Choose the transform record at compile time so basic frames pay no matrix cost.
template <> struct NodeKind<true> {
    /// Concrete record selected at compile time by the frame budget.
    typedef AffineNode type;
};
// Extended path budgets: up to 32 paths and 256 points (coordinate pairs) in
// all; counted paths reserve at most 2816 bytes of path storage.
const u32 extended_paths = 32, ///< Total geometry budget for extended frames.
    extended_points = 256,     ///< Total geometry budget for extended frames.
    counted_path_bytes = 2816; ///< Storage reserved for paths with variable active lengths.
// Affine and cubic path coordinates, and affine translations: +/- 8192 pixels.
/// Coordinate bound for extended outlines.
const i32 extended_extent = 8192;
// Paths, Points (for a quadratic frame, commands per path), Nodes, Texts and
// Palette as for Frame, then the options the display declares. The layout is
// Frame's, with these path and node types.
template <u32 Paths, u32 Points, u32 Nodes, u32 Texts, u32 Palette, bool Affine, bool Cubic = false,
          u32 OpenPaths = 0, u32 SegmentPaths = 0, bool Quadratic = false, bool Counted = false>
/// Drawing budget selected by the optional display features in the definition.
struct ExtendedFrame {
    /// Selects the extended renderer.
    static const bool extended = true;
    static const bool affine = Affine,       ///< True for a full Q10 matrix transform.
        cubic = Cubic,                       ///< Enables cubic path geometry.
        quadratic = Quadratic,               ///< Enables command streams with quadratic segments.
        counted = Counted,                   ///< Uses only the active prefix of each path.
        rgba = false;                        ///< Use packed colors in place of palette indices.
    static const u32 open_paths = OpenPaths, ///< Outlines left open by the renderer.
        segment_paths = SegmentPaths;        ///< Paths reserved for segment artwork.
    static const u32 glyph_count = 0,        ///< Glyph instances available to the frame.
        glyph_definition_count = 0,          ///< Number of reusable glyph outlines in the artwork.
        glyph_start = 0;                     ///< First slot reserved for a glyph.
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
    /// Concrete record selected at compile time by the frame budget.
    typedef typename NodeKind<Affine>::type node_type;
    /// Concrete record selected at compile time by the frame budget.
    typedef typename PathStorage<Points, Quadratic, Counted>::type path_type;
    /// Number of mutable outlines reserved by the definition.
    static const u32 path_count = Paths;
    /// Points reserved per path.
    static const u32 point_count = Quadratic ? 0 : Points;
    /// Maximum commands reserved for one path.
    static const u32 command_capacity = Quadratic ? Points : 0;
    /// Number of mutable artwork elements.
    static const u32 node_count = Nodes;
    /// Available dynamic text leaves.
    static const u32 text_count = Texts;
    /// Palette entries available to a shade selector.
    static const u32 palette_count = Palette;
    /// Mutable outlines in artwork order.
    path_type paths[Paths > 0 ? Paths : 1];
    /// Per-element transforms applied on this frame.
    node_type nodes[Nodes];
    /// Dynamic text leaves independent of header slots.
    Text texts[Texts > 0 ? Texts : 1];
    /// Per-position value overrides. Empty text retains the host caption.
    char header[page_controls][header_capacity];
};
template <u32 Paths, u32 Points, u32 Nodes, u32 Texts, u32 Palette, u32 OpenPaths = 0,
          u32 SegmentPaths = 0>
/// Specialization of the retained frame matching an extended display budget.
using AffineFrame =
    ExtendedFrame<Paths, Points, Nodes, Texts, Palette, true, false, OpenPaths, SegmentPaths>;
/// Specialization of the retained frame matching an extended display budget.
template <u32 Paths, u32 Points, u32 Nodes, u32 Texts, u32 Palette>
using CubicFrame = ExtendedFrame<Paths, Points, Nodes, Texts, Palette, false, true>;
/// Specialization of the retained frame matching an extended display budget.
template <u32 Paths, u32 Points, u32 Nodes, u32 Texts, u32 Palette>
using AffineCubicFrame = ExtendedFrame<Paths, Points, Nodes, Texts, Palette, true, true>;
/// Specialization of the retained frame matching an extended display budget.
template <u32 Paths, u32 Commands, u32 Nodes, u32 Texts, u32 Palette>
using AffineQuadraticFrame =
    ExtendedFrame<Paths, Commands, Nodes, Texts, Palette, true, false, 0, 0, true>;
template <u32 Paths, u32 Points, u32 Nodes, u32 Texts, u32 Palette, u32 OpenPaths = 0,
          u32 SegmentPaths = 0>
/// Specialization of the retained frame matching an extended display budget.
using AffineCountedFrame = ExtendedFrame<Paths, Points, Nodes, Texts, Palette, true, false,
                                         OpenPaths, SegmentPaths, false, true>;
// Frame's nodes and closed outlines, with more than four paths or 64 points.
template <u32 Paths, u32 Points, u32 Nodes, u32 Texts, u32 Palette, u32 OpenPaths = 0,
          u32 SegmentPaths = 0>
/// Specialization of the retained frame matching an extended display budget.
using LargeFrame =
    ExtendedFrame<Paths, Points, Nodes, Texts, Palette, false, false, OpenPaths, SegmentPaths>;
// Direct colour: each node's shade is a color() and its paint an rgba_* paint.
// Same layout as its base, which is affine and has no palette.
/// Drawing with direct color instead of palette indices.
template <class Base> struct RgbaFrame : Base {
    static_assert(Base::extended && Base::affine && Base::palette_count == 0,
                  "RGBA needs affine nodes and no palette");
    /// Use packed colors in place of palette indices.
    static const bool rgba = true;
};
// A glyph atlas: Instances glyphs, each two owned path nodes from node Start
// on, each showing one of Definitions immutable outlines from the artwork.
// The base's layout, then one definition index per instance.
/// Retained drawing with reusable glyph definitions.
template <class Base, u32 Instances, u32 Definitions, u32 Start> struct GlyphFrame {
    /// Selects the extended renderer.
    static const bool extended = true;
    static const bool rgba = Base::rgba, ///< Use packed colors in place of palette indices.
        affine = Base::affine,           ///< True for a full Q10 matrix transform.
        cubic = Base::cubic,             ///< Enables cubic path geometry.
        quadratic = Base::quadratic,     ///< Enables command streams with quadratic segments.
        counted = Base::counted;         ///< Uses only the active prefix of each path.
    static const u32 open_paths = Base::open_paths, ///< Outlines left open by the renderer.
        segment_paths = Base::segment_paths;        ///< Paths reserved for segment artwork.
    static const u32
        path_count = Base::path_count,   ///< Number of mutable outlines reserved by the definition.
        point_count = Base::point_count, ///< Points reserved per path.
        command_capacity = Base::command_capacity, ///< Maximum commands reserved for one path.
        node_count = Base::node_count,             ///< Number of mutable artwork elements.
        text_count = Base::text_count,             ///< Available dynamic text leaves.
        palette_count = Base::palette_count;  ///< Palette entries available to a shade selector.
    static const u32 glyph_count = Instances, ///< Glyph instances available to the frame.
        glyph_definition_count = Definitions, ///< Number of reusable glyph outlines in the artwork.
        glyph_start = Start;                  ///< First slot reserved for a glyph.
    static_assert(Base::extended && Base::glyph_count == 0 && affine && Instances > 0 &&
                      Instances <= 64 && Definitions > 0 && Definitions <= 16 &&
                      Start >= path_count && Start <= node_count &&
                      2 * Instances <= node_count - Start,
                  "Glyph atlas exceeds the declared nodes");
    /// Concrete record selected at compile time by the frame budget.
    typedef typename Base::path_type path_type;
    /// Concrete record selected at compile time by the frame budget.
    typedef typename Base::node_type node_type;
    /// Mutable outlines in artwork order.
    path_type paths[path_count > 0 ? path_count : 1];
    /// Per-element transforms applied on this frame.
    node_type nodes[node_count];
    /// Dynamic text leaves independent of header slots.
    Text texts[text_count > 0 ? text_count : 1];
    /// Per-position value overrides. Empty text retains the host caption.
    char header[page_controls][header_capacity];
    /// Glyph placements referencing shared artwork definitions.
    u32 glyphs[Instances];
};
#if defined(OPXY_SDK_V2)
} // namespace v2
#else
// Keep original linkage for frozen v1 objects, including machine-owned display helpers.
inline namespace v1 {
using opxy::draw::AffineCountedFrame;
using opxy::draw::AffineCubicFrame;
using opxy::draw::AffineFrame;
using opxy::draw::AffineNode;
using opxy::draw::AffineQuadraticFrame;
using opxy::draw::CountedPath;
using opxy::draw::CubicFrame;
using opxy::draw::ExtendedFrame;
using opxy::draw::GlyphFrame;
using opxy::draw::LargeFrame;
using opxy::draw::Matrix;
using opxy::draw::NodeKind;
using opxy::draw::PathStorage;
using opxy::draw::PathVerb;
using opxy::draw::QuadraticCommand;
using opxy::draw::QuadraticPath;
using opxy::draw::RgbaFrame;
} // namespace v1
#endif
} // namespace draw
} // namespace opxy
