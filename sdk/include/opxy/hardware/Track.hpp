#pragma once
#include <opxy/core/Types.hpp>

namespace opxy {
namespace control {
// Instrument tracks 0..7, which machines steer; all 16 tracks, aux tracks
// 8..15 included, which they read; and stock's live parameter words for each:
// the engine's eight controls (0..7), then stock's own track parameters in
// stock's units. Every live value is non-negative.
const u32 tracks = 8;
} // namespace control
} // namespace opxy
