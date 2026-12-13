#include "core.h"
#include <opxy/q31.hpp>
#include <opxy/tone.hpp>

namespace probekittone {
// Callbacks run serially per voice; owner is a stable nonzero voice ID.
inline void initialize(Voice& voice, Shared&, opxy::u32) { voice.phase = 0; }
inline void start(Voice& voice, Shared&, opxy::u32) { voice.phase = 0; }
inline void destroy(Voice&, Shared&, opxy::u32) {}

// Test fixture: a triangle/pulse blend, small enough to compile anywhere the
// tests build machines (previews, CPU estimates, generated adapters).
// Test fixture for a kit's tone offsets (resources.tonePitch): it runs at its own rate, as a kit
// that computes its rates from its key does, ignoring `pitch`, and moves that rate by the offset
// its voice's note took.
const opxy::u32 kOwnRate = 0x01000000;
inline void render(Voice& voice, Shared&, opxy::u32 owner, opxy::Output output,
                   opxy::Parameters parameters, opxy::Pitch) {
    voice.ratio = opxy::tone_ratio_q16(opxy::tone_offset(owner));
    const opxy::u32 rate = static_cast<opxy::u32>((static_cast<__UINT64_TYPE__>(kOwnRate) * voice.ratio) >> 16);
    const opxy::i32 half = 0x40000000;  // 0.5 in Q31: half-scale output
    const opxy::i32 blend = parameters[0];
    // Width 0..1 sets the pulse's duty cycle from 25% to 75% of the 32-bit phase.
    const opxy::u32 width = 0x40000000u + static_cast<opxy::u32>(parameters[1]);
    for (unsigned i = 0; i < opxy::block_frames; ++i) {
        opxy::u32 folded = voice.phase & 0x7fffffffu;
        if (voice.phase & 0x80000000u) folded = 0x7fffffffu - folded;
        const opxy::i32 triangle = static_cast<opxy::i32>(folded) - half;
        const opxy::i32 pulse = voice.phase < width ? half : -half;
        const opxy::i32 mixed = opxy::q31::multiply(triangle, 0x7fffffff - blend)
                             + opxy::q31::multiply(pulse, blend);
        output[i] = opxy::q31::multiply(mixed, parameters[2]);
        voice.phase += rate;
    }
}
}
namespace probekittone {
void drum_defaults(opxy::u32 key, opxy::u8* model, opxy::u8* controls) {
    *model = key & 1;
    for (opxy::u32 i = 0; i < 8; ++i) controls[i] = 64;
}
void drum_select(Voice&, Shared&, opxy::u32, opxy::u32) {}
const char* model_name(opxy::u32 model) { return model ? "B" : "A"; }
const char* parameter_name(opxy::u32, opxy::u32 slot) {
    static const char* const names[8] = {"Shape", "Width", "Level", "Motion", "X0", "X1", "X2", "X3"};
    return slot < 8 ? names[slot] : "";
}
opxy::u32 parameter_count(opxy::u32) { return 8; }
}
