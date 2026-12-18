#pragma once
#include <opxy/core/Types.hpp>
#include <opxy/core/attributes.hpp>

namespace opxy {
// The audio contract supplies aligned, non-null, non-overlapping buffers.
// Keep compiler aliasing annotations here, outside instrument source.
using Output = i32* OPXY_RESTRICT;
using Parameters = const i32* OPXY_RESTRICT;
using Pitch = const u32* OPXY_RESTRICT;
const unsigned block_frames = hardware::kBlockFrames;
} // namespace opxy
