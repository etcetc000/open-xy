/// @file

#pragma once
#include <opxy/encoder_activity.hpp>
#include "../runtime/Stock.hpp"
namespace opxy { namespace platform {
// Pinned XY1.2.1 stock getter. Press/turn dispatch writes the flags before
// controls, and the GUI loop clears them after screen frame callbacks.
// Read only: every active screen receives the same physical frame snapshot.
/// @brief Pinned XY1.2.1 stock getter.
/// @return Computed encoder activity for this operation.
inline draw::EncoderActivity encoder_activity() {
    const auto getter = stock<u32(u32, u32)>(OPXY_STOCK(8d51f1be));
    draw::EncoderActivity result = {1, 0};
    for (u32 i = 0; i < 4; ++i) if (getter(i, 0)) result.mask |= 1u << i;
    return result;
}
}}
