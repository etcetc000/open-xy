/// @file
// Bend mode: a Shift double tap turns the -/+ keys from stock's octave and track
// transpose into pitch bend, and the next double tap turns them back (BendLatch.cpp).
#pragma once
#include <opxy/core/Types.hpp>

namespace opxy {
namespace platform {
namespace bend {

/// @brief The two keys stock reports in a queued control for the octave buttons, and their
/// place in this unit's per-key state.
/// These are opxy/extension/Extension.hpp keys::minus and keys::plus; PlayerButtons.cpp uses
/// the same codes.
enum Key : u8 {
    /// The - key.
    Minus = 0,
    /// The + key.
    Plus = 1,
    /// Number of keys in this unit's per-key state.
    Keys = 2,
};

/// @brief Whether bend mode is on now.
/// @return True while the Shift double tap has latched bend mode.
bool latched();

/// @brief One controller update: counts Shift's double tap, then moves the bend from the keys
///     held since the last update.
void tick();

/// @brief Whether this queued key event is ours.
/// @param event Queued key event: code, pressed, and the stock payload words.
/// @return True when bend mode takes a press, repeat or release of - or +; false when stock
///     keeps the event unchanged. A taken press keeps its repeats and release even if the
///     latch clears first.
bool take(const u32* event);

} // namespace bend
} // namespace platform
} // namespace opxy
