/// @file
/// @brief Conversions from nonnegative 31-bit control positions.
#pragma once

#include <opxy/core/type_traits.hpp>
#include <opxy/detail/target/parameters.hpp>
#include <opxy/parameters/EnumStepper.hpp>

namespace opxy::parameters {
/// A signed position word clamped at zero. The upper endpoint is 0x7fffffff.
class NormalizedValue {
public:
    /// @param word Raw parameter word.
    constexpr explicit NormalizedValue(i32 word = 0) : word_(word < 0 ? 0 : word)
    {
    }

    /// @return The original nonnegative word.
    constexpr i32 toQ31() const
    {
        return word_;
    }

    /// @return Host or preview unit interval, including both endpoints.
    template <class T = float>
    constexpr core::EnableIf<detail::kFloatParameters && (core::IsSame<T, float>::kValue ||
                                                          core::IsSame<T, double>::kValue),
                             T>
    toUnit() const
    {
        return static_cast<T>(word_) / static_cast<T>(kMax);
    }

    /// @return Rounded 0 through 100 using the SDK display's 21-bit position.
    constexpr u32 toPercent() const
    {
        constexpr u32 kBits = 21;
        const u32 position = static_cast<u32>(word_) >> (kPositionBits - kBits);
        return (position * kPercentScale + (1u << (kBits - 1))) >> kBits;
    }

    /// @return The stock two-digit caption, truncated to a bucket between 0 and 99.
    constexpr u32 to00to99() const
    {
        constexpr u32 kBits = 23;
        const u32 position = static_cast<u32>(word_) >> (kPositionBits - kBits);
        return (position * kPercentScale) >> kBits;
    }

    /// @param count Number of choices, up to 256 as allowed by the definition schema.
    /// @return The player choice index. Zero for empty, singleton or unsupported sets.
    constexpr u32 toChoice(u32 count) const
    {
        return count > 256 ? 0 : player::choice(word_, count);
    }

    /// @param low Integer unit at minimum.
    /// @param high Integer unit at maximum.
    /// @return Nearest integer, ties toward the second endpoint. Uses a wide intermediate.
    constexpr i32 toRange(i32 low, i32 high) const
    {
        return interpolate(low, high, word_);
    }

    /// @param table Equally spaced samples including the two endpoints.
    /// @return Linearly interpolated integer in the table's units.
    template <unsigned Count> constexpr i32 fromTable(const i32 (&table)[Count]) const
    {
        static_assert(Count >= 2 && Count <= 256);
        return fromSamples(table, Count);
    }

    /// Interpolate a descriptor's uniformly spaced, scaled samples.
    /// @param table Curve points spaced uniformly over the control range.
    /// @param count Number of available curve points.
    /// @return Interpolated value in scaled integer units.
    constexpr i32 fromSamples(const i32* table, u32 count) const
    {
        if (!table || count < 2 || count > 256) {
            return 0;
        }
        if (word_ == kMax) {
            return table[count - 1];
        }
        const i64 position = static_cast<i64>(word_) * (count - 1);
        const u32 index = quotient(position);
        const i32 fraction = static_cast<i32>(position - static_cast<i64>(index) * kMax);
        return interpolate(table[index], table[index + 1], fraction);
    }

private:
    /// Upper endpoint of the normalized domain.
    static constexpr i32 kMax = 0x7fffffff;
    /// Significant bits used to select a normalized position.
    static constexpr u32 kPositionBits = 31;
    /// Scale factor for percentage conversion.
    static constexpr u32 kPercentScale = 100;

    // Divide by 2^31 - 1 without a 64-bit division runtime. Each high limb contributes
    // itself to the quotient and once again to the remainder. Two folds leave < 2D.
    /// @param product Intermediate fixed-point product.
    /// @return An integer ratio without depending on host floating point.
    static constexpr u32 quotient(i64 product)
    {
        const i64 high = product >> 31;
        const i64 rest = high + (product & kMax);
        const i64 carry = rest >> 31;
        return static_cast<u32>(high + carry + ((rest & kMax) + carry >= kMax));
    }

    /// @brief Blend neighboring control samples at a fractional position.
    /// @param low Endpoint of the allowed interval.
    /// @param high Endpoint of the allowed interval.
    /// @param fraction Fractional interpolation position.
    /// @return Nearest scaled value, rounding a tie toward the second point.
    static constexpr i32 interpolate(i32 low, i32 high, i32 fraction)
    {
        const i64 span = static_cast<i64>(high) - low;
        const i64 distance = span < 0 ? -span : span;
        const i64 amount = quotient(distance * fraction + kMax / 2);
        return static_cast<i32>(low + (span < 0 ? -amount : amount));
    }

    /// Nonnegative normalized Q31 position.
    i32 word_;
};
static_assert(sizeof(NormalizedValue) == sizeof(i32));
} // namespace opxy::parameters
