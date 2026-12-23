/// @file

#pragma once
#include "InputMonitor.hpp"
#include <opxy/live_input.hpp>

namespace opxy { namespace platform { namespace live_input_transport {

constexpr u32 track = 12, /**< Stock track index for this operation. */
    words = 58, /**< 32-bit storage in the order expected by the adapter. */
    slot = 57; /**< Zero-based position in the owning table. */
// Bits 29–31 tag the word, 24–28 carry stock's scale context, 6–23
// hold the declared choice indices, and 0–5 carry the monitor lease.
constexpr u32 tag = 0x40000000u, /**< Discriminator checked before decoding this record. */
    option_mask = 0x1fffffc0u; /**< Bits representing active option entries. */
/// @brief Resolve option bits for the external audio page.
/// @param controls Read-only controls borrowed for this call.
/// @param choices Available options in declaration order.
/// @param scale Scale of the stored value relative to unity.
/// @return Option bits in the representation used by the external audio page.
inline u32 option_bits(const live_input::Controls& controls, const u32* choices, u32 scale) {
    if (controls.message) return (controls.message(choices, scale) << 6) & option_mask;
    // Scale codes 25..28 reserve a contiguous 20-bit payload above the lease.
    if (controls.performance && choices[controls.performance->row] == controls.performance->choice)
        return (25u << 24) + ((controls.performance->encode(choices, scale) & 0xfffffu) << 6);
    u32 result = scale << 24;
    u32 shift = 6;
    for (u32 row = 0; row < live_input::row_count; ++row) {
        const auto& spec = controls.rows[row];
        result |= (choices[row] ^ spec.initial) << shift;
        shift += live_input::width(spec.count);
    }
    return result;
}
/// @brief Resolve brain for the external audio page.
/// @param value Source value in the caller's representation.
/// @return Brain with an explicit zero fallback.
inline u32 brain(u32 value) {
    const u32 scale = (value >> 24) & 31u;
    if (!scale || scale > 24) return 0;
    const u32 base = (scale - 1) % 12;
    const u32 intervals = scale > 12 ? 0xb35u : 0xab5u;
    return ((intervals << base) | (intervals >> (12 - base))) & 0xfffu;
}
/// @brief Resolve parameters for the external audio page.
/// @param controls Read-only controls borrowed for this call.
/// @param value Source value in the caller's representation.
/// @return Computed parameters for this operation.
inline live_input::Parameters parameters(const live_input::Controls& controls, u32 value) {
    live_input::Parameters result = {};
    if (controls.message) {
        result.performance = (value & option_mask) >> 6;
        return result;
    }
    const u32 scale = (value >> 24) & 31u;
    if (controls.performance && scale >= 25 && scale <= 28) {
        result.choices[controls.performance->row] = controls.performance->choice;
        result.performance = ((value & option_mask) - (25u << 24)) >> 6;
        return result;
    }
    result.brain = brain(value);
    u32 shift = 6;
    for (u32 row = 0; row < live_input::row_count; ++row) {
        const auto& spec = controls.rows[row];
        const u32 bits = live_input::width(spec.count);
        const u32 choice = ((value >> shift) & ((1u << bits) - 1u)) ^ spec.initial;
        result.choices[row] = choice < spec.count ? choice : spec.initial;
        shift += bits;
    }
    return result;
}
/// @brief Check the monitoring condition for the external audio page.
/// @param value Source value in the caller's representation.
/// @return Whether the monitoring check succeeded.
constexpr bool monitoring(u32 value) {
    return (value & input_monitor::mask) == input_monitor::mark ||
           (value & input_monitor::mask) == input_monitor::released;
}
/// @brief Check the tagged condition for the external audio page.
/// @param value Source value in the caller's representation.
/// @return True when `(value & input_monitor::mask) == tag || monitoring(value)`.
constexpr bool tagged(u32 value) {
    return (value & input_monitor::mask) == tag || monitoring(value);
}

}}}
