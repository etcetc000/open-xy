/// @file
/// @brief Reproducible noise with state owned by the caller.
#pragma once
#include <opxy/core/Types.hpp>

namespace opxy::dsp {
/// Interpret a word as a signed two's-complement sample.
/// @see chroma for full-width noise.
constexpr i32 raw(u32 word)
{
    constexpr u32 kSign = 1u << 31;
    return static_cast<i32>(word & 0x7fffffffu) + ((word & kSign) ? (-2147483647 - 1) : 0);
}

/// Signed upper 16 bits, from -32768 to 32767.
/// @see matrixy for high-word noise.
constexpr i32 signedHigh16(u32 word)
{
    return static_cast<i32>((word >> 16) ^ 32768u) - 32768;
}

/// Upper 15 bits with a DC offset removed, from -16384 to 16383.
/// @see wane for half-amplitude excitation.
constexpr i32 highQ15Offset(u32 word)
{
    constexpr u32 kDiscard = 17;
    return static_cast<i32>(word >> kDiscard) - 16384;
}

/// Marsaglia's 13/17/5 recurrence. Zero is an absorbing seed. Supply
/// a nonzero seed for noise. Each call advances the state exactly once.
/// @see wane, curio and additive for independent per-voice streams.
struct XorShift32 {
    u32 state;

    constexpr u32 nextU32()
    {
        constexpr u32 kFirst = 13;
        constexpr u32 kSecond = 17;
        constexpr u32 kThird = 5;
        state ^= state << kFirst;
        state ^= state >> kSecond;
        state ^= state << kThird;
        return state;
    }
    constexpr i32 nextQ31()
    {
        return raw(nextU32());
    }
    constexpr i32 nextQ15()
    {
        return signedHigh16(nextU32());
    }
};

/// Linear congruential recurrence modulo 2^32. Zero is a valid seed.
/// @see bend and chords for deterministic sequences.
struct Lcg32 {
    u32 state;

    constexpr u32 nextU32()
    {
        constexpr u32 kMultiplier = 1664525;
        constexpr u32 kIncrement = 1013904223;
        state = state * kMultiplier + kIncrement;
        return state;
    }
    constexpr i32 nextQ31()
    {
        return raw(nextU32());
    }
    constexpr i32 nextQ15()
    {
        return signedHigh16(nextU32());
    }
};

/// Full-scale bipolar samples. A zero-initialized voice starts with seed one.
/// @see additive and wane for excitation noise.
struct WhiteNoise {
    XorShift32 generator;

    constexpr i32 nextQ31()
    {
        if (!generator.state) {
            generator.state = 1;
        }
        return generator.nextQ31();
    }
    constexpr i32 nextQ15()
    {
        return signedHigh16(static_cast<u32>(nextQ31()));
    }
};
} // namespace opxy::dsp
