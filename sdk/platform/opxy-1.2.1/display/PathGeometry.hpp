/// @file

// OS 1.2.1 retained path command records (stock cubic insert 8d5f9970), for extended drawing.
// No allocation, parser call or firmware address in these helpers.
#pragma once
#include <opxy/draw.hpp>
namespace opxy { namespace screen { namespace {
/// One retained outline operation and its control coordinates.
struct PathCommand {
    i32 x, /**< Position of the retained drawing element. */
        y, /**< Position of the retained drawing element. */
        control_x, /**< Quadratic path control coordinates. */
        control_y, /**< Quadratic path control coordinates. */
        end_x, /**< Segment endpoint in drawing coordinates. */
        end_y; /**< Segment endpoint in drawing coordinates. */
    unsigned char type, /**< Discriminator selecting the registered implementation. */
        stock25[7]; /**< Uninterpreted bytes preserving the stock field offsets. */
};
/// Geometry accepted by the bound artwork.
enum PathKind {
    closed_polyline, /**< Close the final edge of the outline. */
        open_polyline, /**< Leave the last vertex disconnected from the start. */
        cubic_curve, /**< Use cubic control points between endpoints. */
        separate_segments /**< Draw each pair as an independent line. */
};
/// @brief Resolve command count for retained artwork rendering.
/// @param points Coordinates in the current path.
/// @param kind Record discriminator used for dispatch.
/// @return Extent available to the caller for retained artwork rendering.
inline u32 command_count(u32 points, PathKind kind) {
    return kind == cubic_curve ? 2 : kind == separate_segments ? 2 * (points - 1) :
           points + (kind == closed_polyline ? 1 : 0);
}
/// @brief Check the command types condition for retained artwork rendering.
/// @param commands Read-only path command borrowed for this call.
/// @param points Coordinates in the current path.
/// @param kind Record discriminator used for dispatch.
/// @return False if `commands[i].type != expected` or a subsequent check fails.
inline bool command_types(const PathCommand* commands, u32 points, PathKind kind) {
    if (!commands || points < 2 || points > 256 || (kind == cubic_curve && points != 4)) return false;
    const u32 count = command_count(points, kind);
    for (u32 i = 0; i < count; ++i) {
        const unsigned expected = kind == cubic_curve ? (i ? 4 : 1) :
            kind == separate_segments ? (i % 2 ? 2 : 1) : i == points ? 5 : i ? 2 : 1;
        if (commands[i].type != expected) return false;
    }
    return true;
}
/// @brief Handle command coordinates during retained artwork rendering.
/// @param commands Live path command used by retained artwork rendering.
/// @param points Read-only point borrowed for this call.
/// @param count Number of valid elements.
/// @param kind Record discriminator used for dispatch.
inline void command_coordinates(PathCommand* commands, const draw::Point* points, u32 count, PathKind kind) {
    if (kind == cubic_curve) {
        commands[0].x = points[0].x; commands[0].y = points[0].y;
        commands[1].x = points[1].x; commands[1].y = points[1].y;
        commands[1].control_x = points[2].x; commands[1].control_y = points[2].y;
        commands[1].end_x = points[3].x; commands[1].end_y = points[3].y;
    } else if (kind == separate_segments) {
        for (u32 i = 0; i + 1 < count; ++i) {
            commands[2*i].x = points[i].x; commands[2*i].y = points[i].y;
            commands[2*i+1].x = points[i+1].x; commands[2*i+1].y = points[i+1].y;
        }
    } else {
        for (u32 i = 0; i < count; ++i) {
            commands[i].x = points[i].x; commands[i].y = points[i].y;
        }
    }
}
// XY quadratic insertion 8d5f97d0 stores control at0/4 and endpoint at8/12,
// type3 at24. The preallocated vector can also hold move and line records.
/// @brief XY quadratic insertion 8d5f97d0 stores control at0/4 and endpoint at8/12, type3 at24.
/// @param commands Read-only path command borrowed for this call.
/// @param count Number of valid elements.
/// @param capacity Upper bound on writable elements.
/// @param initial Starting value before edits.
/// @return Whether the quadratic types check succeeded.
inline bool quadratic_types(const PathCommand* commands, u32 count, u32 capacity, bool initial) {
    if (!commands || count < 2 || count > capacity || capacity > 128 || (initial && count != capacity)) return false;
    for (u32 i = 0; i < count; ++i)
        if (i ? (initial ? commands[i].type != 3 : commands[i].type != 2 && commands[i].type != 3) : commands[i].type != 1)
            return false;
    return true;
}
/// @brief Check the counted types condition for retained artwork rendering.
/// @param commands Read-only path command borrowed for this call.
/// @param records Contiguous registered entries.
/// @param capacity Upper bound on writable elements.
/// @param kind Record discriminator used for dispatch.
/// @param initial Starting value before edits.
/// @return Whether the counted types check succeeded.
inline bool counted_types(const PathCommand* commands, u32 records, u32 capacity, PathKind kind, bool initial) {
    if (kind == cubic_curve || records < command_count(2, kind)) return false;
    const u32 count = kind == separate_segments ? records / 2 + 1 : records - (kind == closed_polyline ? 1 : 0);
    return count <= capacity && (!initial || count == capacity) && command_count(count, kind) == records &&
           command_types(commands, count, kind);
}
/// @brief The commands of a path given as its points.
/// @param commands Receives the path's commands.
/// @param points The path's points.
/// @param count How many points it has.
/// @param kind Record discriminator used for dispatch.
/// @return How many commands it takes.
inline u32 counted_coordinates(PathCommand* commands, const draw::Point* points, u32 count, PathKind kind) {
    const u32 records = command_count(count, kind);
    for (u32 i = 0; i < records; ++i) {
        commands[i].type = static_cast<unsigned char>(kind == separate_segments ? (i % 2 ? 2 : 1) :
                              i == count ? 5 : i ? 2 : 1);
        commands[i].control_x = commands[i].control_y = commands[i].end_x = commands[i].end_y = 0;
    }
    command_coordinates(commands, points, count, kind);
    return records;
}
/// @brief Resolve path coordinates for retained artwork rendering.
/// @param commands Live path command used by retained artwork rendering.
/// @param path Read-only path< points > borrowed for this call.
/// @param kind Record discriminator used for dispatch.
/// @return Path coordinates in the representation used by retained artwork rendering.
template <u32 Points>
inline u32 path_coordinates(PathCommand* commands, const draw::CountedPath<Points>& path, PathKind kind) {
    return counted_coordinates(commands, path.points, path.count, kind);
}
/// @brief Resolve path coordinates for retained artwork rendering.
/// @param commands Live path command used by retained artwork rendering.
/// @param path Read-only path< points > borrowed for this call.
/// @param kind Record discriminator used for dispatch.
/// @return Path coordinates in the representation used by retained artwork rendering.
template <u32 Points>
inline u32 path_coordinates(PathCommand* commands, const draw::Path<Points>& path, PathKind kind) {
    command_coordinates(commands, path.points, Points, kind);
    return command_count(Points, kind);
}
/// @brief The commands of a path given as lines and quadratic curves.
/// @param commands Receives the path's commands.
/// @param source_commands The path as drawn.
/// @param count How many commands it has.
/// @return How many commands it takes.
inline u32 quadratic_coordinates(PathCommand* commands, const draw::QuadraticCommand* source_commands, u32 count) {
    for (u32 i = 0; i < count; ++i) {
        const draw::QuadraticCommand& source = source_commands[i];
        PathCommand& destination = commands[i];
        const bool quadratic = source.kind == draw::PathVerb::quadratic_to;
        destination.x = quadratic ? source.control.x : source.end.x;
        destination.y = quadratic ? source.control.y : source.end.y;
        destination.control_x = quadratic ? source.end.x : 0;
        destination.control_y = quadratic ? source.end.y : 0;
        destination.end_x = destination.end_y = 0;
        destination.type = static_cast<unsigned char>(source.kind);
    }
    return count;
}
/// @brief Resolve path coordinates for retained artwork rendering.
/// @param commands Live path command used by retained artwork rendering.
/// @param path Read-only quadratic path< commands > borrowed for this call.
/// @return Path coordinates in the representation used by retained artwork rendering.
template <u32 Commands>
inline u32 path_coordinates(PathCommand* commands, const draw::QuadraticPath<Commands>& path, PathKind) {
    return quadratic_coordinates(commands, path.commands, path.count);
}
}}} // namespace opxy::screen::<unnamed>
