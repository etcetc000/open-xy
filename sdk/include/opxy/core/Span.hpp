/// @file
/// @brief View a sequence of samples or other contiguous values without copying.
#pragma once

#include <opxy/detail/target/Assert.hpp>

namespace opxy::core {

/// A borrowed, contiguous range. The caller keeps the underlying storage alive.
template <class T> class Span {
public:
    /// @brief Element count wide enough for this target.
    using Size = __SIZE_TYPE__;

    /// @brief Construct an empty range.
    constexpr Span() = default;

    /// @param data First element, or null for an empty span.
    /// @param count Number of contiguous live elements.
    constexpr Span(T* data, Size count) : data_(data), size_(count)
    {
        OPXY_ASSERT(data != nullptr || count == 0);
    }

    /// @param items Borrow the entire array.
    template <Size Count> constexpr Span(T (&items)[Count]) : Span(items, Count)
    {
    }

    /// @return The borrowed pointer, possibly null when empty.
    constexpr T* data() const
    {
        return data_;
    }

    /// @return Number of elements.
    constexpr Size size() const
    {
        return size_;
    }

    /// @return True if there are no elements.
    constexpr bool empty() const
    {
        return size_ == 0;
    }

    /// @param index Zero-based element offset.
    /// @pre index is less than size().
    /// @return A reference into the original range.
    constexpr T& operator[](Size index) const
    {
        OPXY_ASSERT(index < size_);
        return data_[index];
    }

    /// @return The start of the range.
    constexpr T* begin() const
    {
        return data_;
    }

    /// @return One past the last element, or begin() for an empty range.
    constexpr T* end() const
    {
        return empty() ? data_ : data_ + size_;
    }

private:
    /// Caller-owned contiguous storage.
    T* data_ = nullptr;
    /// Number of elements currently in use.
    Size size_ = 0;
};

} // namespace opxy::core
