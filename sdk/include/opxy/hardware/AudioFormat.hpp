/// @file
#pragma once
#include <opxy/core/Attributes.hpp>
#include <opxy/core/Types.hpp>

namespace opxy {
// The audio contract supplies aligned, non-null, non-overlapping buffers.
// Keep compiler aliasing annotations here, outside instrument source.
/// Writable block of signed Q31 audio, mono or interleaved stereo.
using Output = i32* OPXY_RESTRICT;
/// Read-only normalized Q31 control words in saved order.
using Parameters = const i32* OPXY_RESTRICT;
/// Per-frame unsigned phase increments, one cycle per full 32-bit wrap.
using Pitch = const u32* OPXY_RESTRICT;
/// Samples per channel in one callback.
const unsigned block_frames = hardware::kBlockFrames;
} // namespace opxy
