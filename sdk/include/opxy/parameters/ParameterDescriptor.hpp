/// @file
#pragma once
#include <opxy/detail/target/Assert.hpp>
#include <opxy/parameters/NormalizedValue.hpp>

namespace opxy::parameters {
/// Select how a stored control word is presented to the musician.
enum class Caption : u8 {
    Stock00to99,   ///< Two decimal digits in 100 equal buckets.
    Value,         ///< Mapped number without its unit.
    ValueWithUnit, ///< Mapped number followed by the declared suffix.
    EnumLabel,     ///< Label of the selected discrete choice.
    Division,      ///< Musical time label selected by the control.
    Custom,        ///< Defer formatting to the machine display.
};
/// Conversion from normalized position to the declared physical domain.
enum class Mapping : u8 {
    Linear,      ///< Constant slope between the endpoints.
    Anchors,     ///< Interpolate between declared breakpoints.
    Power,       ///< Apply the specified power to normalized travel.
    Exponential, ///< Equal ratios over equal distances.
    Enum,        ///< Select one of the saved choices.
};

/// References immutable generated storage. The index in the table is the saved slot.
struct ParameterDescriptor {
    /// Short name shown above the control.
    const char* label;
    /// Unit text appended to the mapped value.
    const char* suffix;
    /// Scaled integer lookup table for the control curve.
    const i32* samples;
    /// Choice labels or indices in the order declared by the machine.
    const char* const* choices;
    /// Initial normalized word before preset or project overrides.
    i32 defaultWord;
    /// Integer multiplier used to preserve fractional display units.
    u32 scale;
    /// Length of the generated mapping table.
    u16 count;
    /// Formatting policy for the visible control value.
    Caption caption;
    /// How normalized travel selects a physical value.
    Mapping mapping;
    /// Fractional digits requested for the numeric caption.
    u8 precision;
    /// Physical control column, or 255 for an unassigned slot.
    u8 position;
    /// Discrete editing resolution declared for this control.
    u8 steps;
    /// Show an explicit plus for nonnegative results.
    bool alwaysSign;
    /// @brief Sample the generated mapping at a normalized position.
    /// @param value Source word before conversion.
    /// @return Physical value multiplied by the descriptor scale.
    constexpr i32 mapped(NormalizedValue value) const
    {
        return value.fromSamples(samples, count);
    }
};

/// Immutable descriptors in saved slot order, including Shift entries.
template <unsigned N, unsigned Main = N> struct Table {
    static_assert(Main <= N && N <= 16);
    /// Number of slots before the Shift row.
    static constexpr u32 kMainCount = Main;
    /// Descriptors indexed by stable parameter ID.
    ParameterDescriptor entries[N];
    /// Number of slots including any Shift row.
    static constexpr u32 kCount = N;
    /// @brief Look up a stable saved slot. The ID must be in range.
    /// @param id Stable saved identifier.
    /// @return Borrowed descriptor for this saved slot.
    template <class Id> constexpr const ParameterDescriptor& operator[](Id id) const
    {
        OPXY_ASSERT(static_cast<u32>(id) < N);
        return entries[static_cast<u32>(id)];
    }
};
} // namespace opxy::parameters
