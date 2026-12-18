#pragma once
#include <opxy/detail/target/assert.hpp>
#include <opxy/parameters/NormalizedValue.hpp>

namespace opxy::parameters {
enum class Caption : u8 {
    Stock00to99,
    Value,
    ValueWithUnit,
    EnumLabel,
    Division,
    Custom,
};
enum class Mapping : u8 {
    Linear,
    Anchors,
    Power,
    Exponential,
    Enum,
};

/// References immutable generated storage. The index in the table is the saved slot.
struct ParameterDescriptor {
    const char* label;
    const char* suffix;
    const i32* samples;
    const char* const* choices;
    i32 defaultWord;
    u32 scale;
    u16 count;
    Caption caption;
    Mapping mapping;
    u8 precision;
    u8 position;
    u8 steps;
    bool alwaysSign;
    constexpr i32 mapped(NormalizedValue value) const
    {
        return value.fromSamples(samples, count);
    }
};

template <unsigned N, unsigned Main = N> struct Table {
    static_assert(Main <= N && N <= 16);
    static constexpr u32 kMainCount = Main;
    ParameterDescriptor entries[N];
    static constexpr u32 kCount = N;
    template <class Id> constexpr const ParameterDescriptor& operator[](Id id) const
    {
        OPXY_ASSERT(static_cast<u32>(id) < N);
        return entries[static_cast<u32>(id)];
    }
};
} // namespace opxy::parameters
