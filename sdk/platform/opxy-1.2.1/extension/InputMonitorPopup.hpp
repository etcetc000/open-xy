/// @file

#pragma once
#include "../runtime/Stock.hpp"
namespace opxy { namespace platform { namespace input_monitor_popup {
// Private instance of stock's fx_send.svg presenter (page 22). The base is
// 24 bytes; four value leaves, row groups, palette IDs, icons and float motion
// states follow it. Stock owns its document and bindings, never project data.
/// Private instance of stock's fx_send.svg presenter (page 22).
struct Node {
    /// Profile method slots in firmware order.
    u32 vtable;
    /// Fixed storage for matrix in live input monitoring.
    i32 matrix[9];
    /// Uninterpreted bytes preserving the stock field offsets.
    u8 stock40[52];
    u8 visible, /**< Whether this artwork element currently participates in drawing. */
        stock93[3]; /**< Uninterpreted bytes preserving the stock field offsets. */ // zero skips drawing in the stock node renderer
};
/// Short-lived GUI notification owned by the controller.
struct Popup {
    /// Profile method slots in firmware order.
    const void* vtable;
    /// Reference to asset used by live input monitoring.
    const char* asset;
    /// Reference to SVG used by live input monitoring.
    const void* svg;
    /// Page number assigned by the active layout.
    u32 page;
    /// Reference to loader used by live input monitoring.
    const void* loader;
    /// Bit mask controlling the optional paths in this record.
    u32 flags;
    /// Live values in declared slot order.
    Node* values[4];
    /// Reference to rows used by live input monitoring.
    Node* rows[4];
    /// Fixed storage for palette in live input monitoring.
    u16 palette[4];
    /// Reference to icons used by live input monitoring.
    Node* icons[4];
    /// Fixed storage for motion in live input monitoring.
    u32 motion[4];
};
static_assert(__builtin_offsetof(Node, visible) == 92 && sizeof(Node) == 96, "Stock SVG node visibility");
static_assert(sizeof(void*) != 4 || (sizeof(Popup) == 96 &&
              __builtin_offsetof(Popup, values) == 24 && __builtin_offsetof(Popup, rows) == 40 &&
              __builtin_offsetof(Popup, palette) == 56 && __builtin_offsetof(Popup, icons) == 64 &&
              __builtin_offsetof(Popup, motion) == 80), "Stock send popup layout");
// Stock's bounded +/-24 px binary32 slide, converted to Q10 toward zero.
// The stock frame advances the actual animation; this only recenters its row.
/// @brief Stock's bounded +/-24 px binary32 slide, converted to Q10 toward zero.
/// @param bits Packed representation of the selected fields.
/// @return Motion Q10 with an explicit zero fallback.
inline i32 motion_q10(u32 bits) {
    const u32 exponent = (bits >> 23) & 255u;
    if (exponent < 117 || exponent > 132) return 0;
    const i32 amount = static_cast<i32>(((bits & 0x7fffffu) | 0x800000u) >> (140 - exponent));
    return bits & 0x80000000u ? -amount : amount;
}
}}}
