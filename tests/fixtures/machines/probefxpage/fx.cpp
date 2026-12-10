#include "core.h"
#include <opxy/q31.hpp>

namespace probefxpage {
void initialize(State& state) {
    state.written = 0;
    state.seen_bpm_x10 = 0;
}

// Test fixture: the input plus a tap from the buffer once the whole buffer has been written since
// initialize (it never reads a word it has not written). It keeps the tempo it was given in State,
// and publishes the block's first left sample as its page's word 0.
void process(State& state, opxy::Buffer buffer, const opxy::Transport& transport, opxy::Channel left,
             opxy::Channel right, opxy::Parameters, const opxy::AudioContext& audio) {
    state.seen_bpm_x10 = transport.bpm_x10;
    const opxy::u32 frames = opxy::block_frames;
    for (opxy::u32 i = 0; i < frames; ++i) {
        const opxy::u32 slot = (state.written + i) % (buffer.words ? buffer.count : 1);
        const opxy::i32 tap = buffer.words && state.written >= buffer.count ? buffer.words[slot] / 4 : 0;
        const opxy::i32 dry = left[i];
        if (buffer.words) buffer.words[slot] = dry;
        const opxy::i64 sum = static_cast<opxy::i64>(dry) + tap;  // saturating
        left[i] = sum > opxy::q31::maximum ? opxy::q31::maximum : sum < -opxy::q31::maximum - 1 ? -opxy::q31::maximum - 1 : static_cast<opxy::i32>(sum);
    }
    if (buffer.words) state.written += frames;
    audio.publish_word(0, static_cast<opxy::u32>(left[0]));
}
}
