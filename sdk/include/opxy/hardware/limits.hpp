#pragma once

namespace opxy {
// Q10 fixed point, used by display coordinates, scales and unit vectors: 1.0 is 1024.
const __INT32_TYPE__ q10_unit = 1024;
// Controls on the stock four-knob page; display inputs carry one word for each.
const unsigned page_controls = 4;
// The stock parameter vector: a synth's four controls, then their alternates.
const unsigned parameter_slots = 8;
const unsigned effect_state_bytes = 476;
const unsigned effect_buffered_state_bytes = 472;
const unsigned effect_state_alignment = 4;
const unsigned effect_buffer_bytes = 524288;  // at most, per send slot
} // namespace opxy
