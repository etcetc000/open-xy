/// @file

#pragma once
#include <opxy/core/Types.hpp>

namespace opxy {
struct SampleTaps;
struct SampleFade;
} // namespace opxy

/// @brief Handle opxy sample interpolate during sample voice playback.
/// @param output Caller-owned destination.
/// @param positions Borrowed positions for this call.
/// @param count Number of valid elements.
/// @param taps Read-only sample taps borrowed for this call.
extern "C" void opxy_sample_interpolate(opxy::i32* output, const opxy::u32* positions,
                                        opxy::u32 count, const opxy::SampleTaps* taps);
/// @brief Handle opxy sample crossfade during sample voice playback.
/// @param output Caller-owned destination.
/// @param fade Read-only sample fade borrowed for this call.
/// @param count Number of valid elements.
/// @param taps Read-only sample taps borrowed for this call.
extern "C" void opxy_sample_crossfade(opxy::i32* output, const opxy::SampleFade* fade,
                                      opxy::u32 count, const opxy::SampleTaps* taps);
