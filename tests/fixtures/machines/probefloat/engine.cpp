#include "core.h"
#include <opxy/q31.hpp>

namespace probefloat {
inline void initialize(Voice& voice, Shared&, opxy::u32) { voice.phase = 0; }
inline void start(Voice& voice, Shared&, opxy::u32) { voice.phase = 0; }
inline void destroy(Voice&, Shared&, opxy::u32) {}

// A saw at half scale, scaled by Level. The audio stays integer: only the screen uses float.
inline void render(Voice& voice, Shared&, opxy::u32, opxy::Output output,
                   opxy::Parameters parameters, opxy::Pitch pitch) {
    for (unsigned i = 0; i < opxy::block_frames; ++i) {
        output[i] = opxy::q31::multiply(static_cast<opxy::i32>(voice.phase) >> 1, parameters[0]);
        voice.phase += pitch[i];
    }
}
}
