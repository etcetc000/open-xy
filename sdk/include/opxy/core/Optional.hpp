/// @file
/// @brief Represent an absent reading without reserving a sentinel.
#pragma once

#include <opxy/detail/target/Assert.hpp>

namespace opxy::core {

/// A possibly absent value. Empty storage never constructs a T.
template <class T> class Optional {
    static_assert(__is_trivially_copyable(T), "Optional requires a trivially copyable value");

public:
    /// @brief Create an empty optional.
    constexpr Optional() : emptyByte{}, present_(false)
    {
    }

    /// @brief Copy a present value.
    /// @param value The payload, including zero.
    constexpr explicit Optional(const T& value) : storedValue(value), present_(true)
    {
    }

    /// @return True when a value is present.
    constexpr bool hasValue() const
    {
        return present_;
    }

    /// @return The same presence check as hasValue().
    constexpr explicit operator bool() const
    {
        return hasValue();
    }

    /// @pre hasValue() is true.
    /// @return A copy of the stored value.
    constexpr T value() const
    {
        OPXY_ASSERT(present_);
        return storedValue;
    }

    /// @param fallback Replacement for an absent value.
    /// @return The stored value or fallback.
    constexpr T valueOr(const T& fallback) const
    {
        return present_ ? storedValue : fallback;
    }

private:
    union {
        unsigned char emptyByte;
        T storedValue;
    };
    /// Whether the stored value can be read.
    bool present_;
};

} // namespace opxy::core
