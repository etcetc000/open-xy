/// @file
/// @brief Reproducible noise with state owned by the caller.
#pragma once
#include <opxy/core/Types.hpp>

namespace opxy::dsp {
/// Interpret a word as a signed two's-complement sample.
/// @see chroma for full-width noise.
/// @param word 32-bit value in the host representation.
/// @return Signed 32-bit sample spanning the full word.
constexpr i32 raw(u32 word)
{
    constexpr u32 kSign = 1u << 31;
    return static_cast<i32>(word & 0x7fffffffu) + ((word & kSign) ? (-2147483647 - 1) : 0);
}

/// Signed upper 16 bits, from -32768 to 32767.
/// @see matrixy for high-word noise.
/// @param word 32-bit value in the host representation.
/// @return Signed sample between -32768 and 32767.
constexpr i32 signedHigh16(u32 word)
{
    return static_cast<i32>((word >> 16) ^ 32768u) - 32768;
}

/// Upper 15 bits with a DC offset removed, from -16384 to 16383.
/// @see wane for half-amplitude excitation.
/// @param word 32-bit value in the host representation.
/// @return Bipolar sample in the interval -16384 to 16383.
constexpr i32 highQ15Offset(u32 word)
{
    constexpr u32 kDiscard = 17;
    return static_cast<i32>(word >> kDiscard) - 16384;
}

/// Marsaglia's 13/17/5 recurrence. Zero is an absorbing seed. Supply
/// a nonzero seed for noise. Each call advances the state exactly once.
/// @see wane, curio and additive for independent per-voice streams.
struct XorShift32 {
    /// Current generator word, carried between audio blocks.
    u32 state;

    /// @brief Advance the deterministic noise sequence by one sample.
    /// @return Updated unsigned generator state.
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
    /// @brief Advance the generator and interpret the whole word as signed audio.
    /// @return Signed 32-bit sample spanning the full word.
    constexpr i32 nextQ31()
    {
        return raw(nextU32());
    }
    /// @brief Advance the generator and take the signed high half.
    /// @return Signed sample between -32768 and 32767.
    constexpr i32 nextQ15()
    {
        return signedHigh16(nextU32());
    }
};

/// Linear congruential recurrence modulo 2^32. Zero is a valid seed.
/// @see bend and chords for deterministic sequences.
struct Lcg32 {
    /// Current generator word, carried between audio blocks.
    u32 state;

    /// @brief Advance the deterministic noise sequence by one sample.
    /// @return Updated unsigned generator state.
    constexpr u32 nextU32()
    {
        constexpr u32 kMultiplier = 1664525;
        constexpr u32 kIncrement = 1013904223;
        state = state * kMultiplier + kIncrement;
        return state;
    }
    /// @brief Advance the generator and interpret the whole word as signed audio.
    /// @return Signed 32-bit sample spanning the full word.
    constexpr i32 nextQ31()
    {
        return raw(nextU32());
    }
    /// @brief Advance the generator and take the signed high half.
    /// @return Signed sample between -32768 and 32767.
    constexpr i32 nextQ15()
    {
        return signedHigh16(nextU32());
    }
};

/// Full-scale bipolar samples. A zero-initialized voice starts with seed one.
/// @see additive and wane for excitation noise.
struct WhiteNoise {
    /// Deterministic sequence cursor for this generator.
    XorShift32 generator;

    /// @brief Advance the generator and interpret the whole word as signed audio.
    /// @return Signed 32-bit sample spanning the full word.
    constexpr i32 nextQ31()
    {
        if (!generator.state) {
            generator.state = 1;
        }
        return generator.nextQ31();
    }
    /// @brief Advance the generator and take the signed high half.
    /// @return Signed sample between -32768 and 32767.
    constexpr i32 nextQ15()
    {
        return signedHigh16(static_cast<u32>(nextQ31()));
    }
};
} // namespace opxy::dsp
