#pragma once
#include <opxy/hardware/facts.hpp>

namespace opxy {
// Q10 fixed point, used by display coordinates, scales and unit vectors: 1.0 is 1024.
const __INT32_TYPE__ q10_unit = 1024;
// Controls on the stock four-knob page; display inputs carry one word for each.
const unsigned page_controls = 4;
// The stock parameter vector: a synth's four controls, then their alternates.
const unsigned parameter_slots = 8;
const unsigned effect_state_bytes = hardware::kEffectStateBytes;
const unsigned effect_buffered_state_bytes = hardware::kEffectBufferedStateBytes;
const unsigned effect_state_alignment = hardware::kEffectStateAlignment;
const unsigned effect_buffer_bytes = hardware::kEffectBufferBytes; // at most, per send slot
} // namespace opxy
