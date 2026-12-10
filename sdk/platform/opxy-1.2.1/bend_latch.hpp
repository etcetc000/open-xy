// Bend mode: a Shift double tap turns the -/+ keys from stock's octave and track
// transpose into pitch bend, and the next double tap turns them back (bend_latch.cpp).
#pragma once
#include <opxy/types.hpp>

namespace opxy { namespace platform { namespace bend {

// The two keys stock reports in a queued control for the octave buttons
// (opxy/extension.hpp keys::minus and keys::plus; player_buttons.cpp uses the same),
// and their place in this unit's per-key state.
enum Key { kMinus = 0, kPlus = 1, kKeys = 2 };

// Whether bend mode is on now.
bool latched();

// One controller update: counts Shift's double tap, then moves the bend from the
// keys held since the last update.
void tick();

// Whether this queued key event is ours. While bend mode is on, a press of - or +
// is taken, and its repeats and release follow it, even if the latch clears first.
// Every other event is stock's, unchanged.
bool take(const u32* event);

}}}
