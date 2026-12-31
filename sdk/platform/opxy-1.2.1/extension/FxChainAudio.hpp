/// @file
/// FX chain: the sample loops and tail sum of a second effect on a send.
#pragma once
#include <opxy/effect.hpp>
#include <opxy/q31.hpp>

namespace opxy {
namespace platform {
namespace fx_chain {
/// A send's hold that never lets it idle (SendBus.hpp).
const opxy::u32 endless = 0xffffffffu;

/// @brief Saturating Q31 sum: one instruction on the Blackfin, the same result in C elsewhere.
/// @param a First term.
/// @param b Second term.
/// @return The sum, held at full scale.
inline opxy::i32 add(opxy::i32 a, opxy::i32 b)
{
#ifdef __bfin__
    return __builtin_bfin_add_fr1x32(a, b);
#else
    if (b > 0 && a > opxy::q31::maximum - b) {
        return opxy::q31::maximum;
    }
    if (b < 0 && a < -opxy::q31::maximum - 1 - b) {
        return -opxy::q31::maximum - 1;
    }
    return a + b;
#endif
}

/// @brief The quiet blocks a chained send waits before it idles: the first effect's tail, then the
/// second's.
/// @param first The first effect's hold, in blocks.
/// @param second The second effect's hold, in blocks.
/// @return Their sum, or endless.
inline opxy::u32 chainedHold(opxy::u32 first, opxy::u32 second)
{
    return first >= endless - second ? endless : first + second;
}

/// @brief Copies one block.
/// @param from One block of samples.
/// @param to Receives them.
inline void copy(const opxy::i32* __restrict__ from, opxy::i32* __restrict__ to)
{
    for (opxy::u32 i = 0; i < opxy::block_frames; ++i) {
        *to++ = *from++;
    }
}
/// @brief Adds the first effect's output back at the second one's dry level.
/// @param in The first effect's output, one block.
/// @param out The second effect's output, changed in place.
/// @param dry Dry level, Q31.
inline void mix(const opxy::i32* __restrict__ in, opxy::i32* __restrict__ out, opxy::i32 dry)
{
    if (dry == opxy::q31::maximum) {
        for (opxy::u32 i = 0; i < opxy::block_frames; ++i, ++out) {
            *out = add(*out, *in++);
        }
    } else if (dry > 0) {
        for (opxy::u32 i = 0; i < opxy::block_frames; ++i, ++out) {
            *out = add(*out, opxy::q31::multiply(*in++, dry));
        }
    }
}
/// Blocks a second effect takes to fade out or in when it is changed, or to move between series and
/// parallel: 12 ms.
const opxy::u32 fade_blocks = 8;
/// @brief Moves the output from the send without its second effect (in) to the send with it (out),
/// by a gain that goes from from to to eighths over the block.
/// @param in The send without its second effect, one block.
/// @param out The send with it, changed in place.
/// @param from Gain of out at the start, in eighths.
/// @param to Gain of out at the end, in eighths.
inline void fade(const opxy::i32* __restrict__ in, opxy::i32* __restrict__ out, opxy::u32 from,
                 opxy::u32 to)
{
    const opxy::i32 unit = opxy::q31::maximum / static_cast<opxy::i32>(fade_blocks);
    opxy::i32 gain = static_cast<opxy::i32>(from) * unit;
    const opxy::i32 step = (static_cast<opxy::i32>(to) - static_cast<opxy::i32>(from)) *
                           (unit / static_cast<opxy::i32>(opxy::block_frames));
    for (opxy::u32 i = 0; i < opxy::block_frames; ++i, ++out, gain += step) {
        *out = add(opxy::q31::multiply(*out, gain),
                   opxy::q31::multiply(*in++, opxy::q31::maximum - gain));
    }
}
/// @brief The first effect's level in a send's output: the second one's Dry in series, all of it in
/// parallel.
/// @param dry The second effect's Dry, Q31.
/// @param blend 0 in series, fade_blocks in parallel.
/// @return The level, Q31.
inline opxy::i32 firstLevel(opxy::i32 dry, opxy::u32 blend)
{
    if (blend == fade_blocks) {
        return opxy::q31::maximum;
    }
    const opxy::i32 kept = dry > 0 ? dry : 0;
    return kept + (opxy::q31::maximum - kept) / static_cast<opxy::i32>(fade_blocks) *
                      static_cast<opxy::i32>(blend);
}
/// @brief Adds the first effect's output back at a level that moves over the block.
/// @param in The first effect's output, one block.
/// @param out The second effect's output, changed in place.
/// @param from Level at the start, Q31.
/// @param to Level at the end, Q31.
inline void mixRamp(const opxy::i32* __restrict__ in, opxy::i32* __restrict__ out, opxy::i32 from,
                    opxy::i32 to)
{
    const opxy::i32 frames = static_cast<opxy::i32>(opxy::block_frames);
    const opxy::i32 step = to / frames - from / frames;
    for (opxy::u32 i = 0; i < opxy::block_frames; ++i, ++out, from += step) {
        *out = add(*out, opxy::q31::multiply(*in++, from));
    }
}
} // namespace fx_chain
} // namespace platform
} // namespace opxy
