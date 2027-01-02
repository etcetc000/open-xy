#pragma once
#include <opxy/effect.hpp>
#include <opxy/telemetry.hpp>

namespace probefxpage {
// At most opxy::effect_buffered_state_bytes; storage starts zeroed and is never destroyed.
struct State { opxy::u32 written; opxy::u32 seen_bpm_x10; };
void initialize(State& state);
void process(State& state, opxy::Buffer buffer, const opxy::Transport& transport, opxy::Channel left,
             opxy::Channel right, opxy::Parameters parameters, const opxy::AudioContext& audio);
}
