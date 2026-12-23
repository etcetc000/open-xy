/// @file
#pragma once
#include <opxy/hardware/Facts.hpp>

namespace opxy {
// Q10 fixed point, used by display coordinates, scales and unit vectors: 1.0 is 1024.
/// Fixed-point value representing unity in drawing coordinates.
const __INT32_TYPE__ q10_unit = 1024;
// Controls on the stock four-knob page; display inputs carry one word for each.
/// Physical control positions visible at one time.
const unsigned page_controls = 4;
// The stock parameter vector: a synth's four controls, then their alternates.
/// Stored parameter positions across both banks.
const unsigned parameter_slots = 8;
/// Inline send storage available without an extra buffer.
const unsigned effect_state_bytes = hardware::kEffectStateBytes;
/// Maximum inline state bytes when a separate delay buffer is reserved.
const unsigned effect_buffered_state_bytes = hardware::kEffectBufferedStateBytes;
/// Required byte alignment for send state.
const unsigned effect_state_alignment = hardware::kEffectStateAlignment;
/// At most, per send slot.
const unsigned effect_buffer_bytes = hardware::kEffectBufferBytes;
} // namespace opxy
