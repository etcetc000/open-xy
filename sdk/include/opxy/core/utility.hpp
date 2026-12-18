/// @file
/// @brief Freestanding move, forwarding and exchange helpers.
#pragma once

#include <opxy/core/type_traits.hpp>

namespace opxy::core {

/// @param value Object whose resources may be transferred.
/// @return An rvalue reference without casting away const.
template <class T> constexpr RemoveReference<T>&& move(T&& value) noexcept
{
    return static_cast<RemoveReference<T>&&>(value);
}

/// @param value Argument passed through a forwarding reference.
/// @return A reference preserving the original value category.
template <class T> constexpr T&& forward(RemoveReference<T>& value) noexcept
{
    return static_cast<T&&>(value);
}

/// @param value Argument passed through a forwarding reference.
/// @return A reference preserving the original value category.
template <class T> constexpr T&& forward(RemoveReference<T>&& value) noexcept
{
    static_assert(!IsSame<T, RemoveReference<T>&>::kValue,
                  "Cannot forward a temporary as an lvalue");
    return static_cast<T&&>(value);
}

/// @brief Exchange values using a temporary.
/// @param left First object.
/// @param right Second object.
template <class T> constexpr void swap(T& left, T& right)
{
    T temporary = core::move(left);
    left = core::move(right);
    right = core::move(temporary);
}

} // namespace opxy::core
