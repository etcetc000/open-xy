/// @file

#pragma once
#include <opxy/types.hpp>
namespace opxy { namespace screen { namespace { namespace rgba_detail {
/// Binding between a firmware location and a runtime slot.
using Address = __UINTPTR_TYPE__;
// A record is addressed afresh for each update: no cached heap pointers.
// XY explicit paint parsing appends one fill/stroke record per authored leaf.
/// @brief A record is addressed afresh for each update: no cached heap pointers.
/// @param begin,end Boundary of the selected range.
/// @param capacity Upper bound on writable elements.
/// @param stride Distance in bytes between successive records.
/// @param id Identifier used to resolve the registered entry.
/// @return The record's color word, null when a check fails.
inline u32* record(Address begin, Address end, Address capacity, u32 stride, u32 id) {
    if ((stride != 4 && stride != 20) || !begin || (begin & 3) ||
        end < begin || capacity < end || (end - begin) % stride ||
        (capacity - begin) % stride || capacity - begin > 65535u * stride ||
        !id || id > (end - begin) / stride) return nullptr;
    return reinterpret_cast<u32*>(begin + (id - 1) * stride);
}
// Asked before unique(), which reads every bound node: a color that stays costs one compare.
/// @brief Whether a color differs from its record's.
/// @param begin,end Boundary of the selected range.
/// @param capacity Upper bound on writable elements.
/// @param stride Distance in bytes between successive records.
/// @param id Identifier used to resolve the registered entry.
/// @param color Requested color in the renderer's representation.
/// @return False for the same color or a record that fails a check.
inline bool differs(Address begin, Address end, Address capacity, u32 stride, u32 id, u32 color) {
    const u32* word = record(begin, end, capacity, stride, id);
    return word && *word != color;
}
/// @brief Store a color in its record.
/// @param begin,end Boundary of the selected range.
/// @param capacity Upper bound on writable elements.
/// @param stride Distance in bytes between successive records.
/// @param id Identifier used to resolve the registered entry.
/// @param color Requested color in the renderer's representation.
/// @return Whether the record changed.
inline bool set_color(Address begin, Address end, Address capacity,
                      u32 stride, u32 id, u32 color) {
    u32* word = record(begin, end, capacity, stride, id);
    if (!word || *word == color) return false;
    *word = color;
    return true;
}
// Refuse unexpected aliases among bound leaves. Validated explicit leaf paints
// have distinct parser-appended IDs; inheritance and palette selection are not
// permitted by the RGBA resource contract.
/// @brief Refuse unexpected aliases among bound leaves.
/// @param nodes Read-only node borrowed for this call.
/// @param count Number of valid elements.
/// @param index Zero-based position in the selected table.
/// @param fill Enable the fill path for this call.
/// @return False if `index >= count || !nodes[index]` or a subsequent check fails.
template <class Node> inline bool unique(Node* const* nodes, u32 count, u32 index, bool fill) {
    if (index >= count || !nodes[index]) return false;
    const u32 id = fill ? nodes[index]->fill : nodes[index]->stroke;
    if (!id) return false;
    for (u32 other = 0; other < count; ++other)
        if (other != index && nodes[other] &&
            (fill ? nodes[other]->fill : nodes[other]->stroke) == id) return false;
    return true;
}
}}}}
