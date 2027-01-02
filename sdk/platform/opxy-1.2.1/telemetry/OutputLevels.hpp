/// @file

#pragma once
#include <opxy/output_levels.hpp>
#include "../runtime/Stock.hpp"
namespace opxy { namespace platform {
/// @brief Read stock's FX meter pair for the given send, GUI processor only.
/// @param track Firmware track, 14 for FX I or 15 for FX II.
/// @param input Destination for the signed Q31 input.
/// @param output Destination for the signed Q31 return.
/// @return True when the track provides both readings.
inline bool send_levels(u32 track, i32* input, i32* output) {
    if (track < 14 || track > 15 || !gui_role()) return false;
    const volatile i32* table = at<const volatile i32>(OPXY_STOCK(080376e4));
    const u32 send = track - 14;
    *input = table[26 + send];
    *output = table[28 + send];
    return true;
}

// Stock's level table on the GUI processor, which its meters read: entries 0
// and 1 are the output's left and right, entry 2 the selected input. Each entry
// is the latest word the audio processor sent, not one atomic frame. Read only.
/// @brief Stock's level table on the GUI processor, which its meters read: entries 0 and 1 are the output's
///     left and right, entry 2 the selected input.
/// @return Computed output levels for this operation.
inline draw::OutputLevels output_levels() {
    draw::OutputLevels result = {};
    if (!gui_role()) return result;
    const volatile i32* table = at<const volatile i32>(OPXY_STOCK(080376e4));
    result.available = 1;
    result.output_left = table[0];
    result.output_right = table[1];
    result.input = table[2];
    return result;
}
}}
