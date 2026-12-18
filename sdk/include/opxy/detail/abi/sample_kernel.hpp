#pragma once
#include <opxy/core/Types.hpp>

namespace opxy {
struct SampleTaps;
struct SampleFade;
} // namespace opxy

extern "C" void opxy_sample_interpolate(opxy::i32* output, const opxy::u32* positions,
                                        opxy::u32 count, const opxy::SampleTaps* taps);
extern "C" void opxy_sample_crossfade(opxy::i32* output, const opxy::SampleFade* fade,
                                      opxy::u32 count, const opxy::SampleTaps* taps);
