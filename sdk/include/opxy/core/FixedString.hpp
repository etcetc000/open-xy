/// @file
/// @brief Bounded, null-terminated text for machine state.
#pragma once

namespace opxy::core {

/// Holds up to Capacity bytes plus a trailing zero. Failed appends leave the string intact.
template <unsigned Capacity> class FixedString {
    static_assert(Capacity < ~0u, "Reserve a byte for the terminator");

public:
    /// @return Read-only view valid for the lifetime of this object.
    constexpr const char* cStr() const
    {
        return bytes_;
    }

    /// @return Bytes in use, excluding the terminator.
    constexpr unsigned size() const
    {
        return size_;
    }

    /// @return Maximum payload bytes.
    static constexpr unsigned capacity()
    {
        return Capacity;
    }

    /// @return True for an empty string.
    constexpr bool empty() const
    {
        return size_ == 0;
    }

    /// @brief Reset the length and terminate the empty string.
    constexpr void clear()
    {
        size_ = 0;
        bytes_[0] = '\0';
    }

    /// @brief Inspect at most the remaining capacity plus one byte.
    /// @param text Null-terminated input, which may be this string.
    /// @return False for a null pointer or insufficient space.
    [[nodiscard]] constexpr bool append(const char* text)
    {
        if (!text) {
            return false;
        }
        unsigned count = 0;
        while (text[count] != '\0') {
            if (count == Capacity - size_) {
                return false;
            }
            ++count;
        }
        for (unsigned i = 0; i < count; ++i) {
            bytes_[size_ + i] = text[i];
        }
        size_ += count;
        bytes_[size_] = '\0';
        return true;
    }

private:
    /// Inline buffer including space for the terminator.
    char bytes_[Capacity + 1] = {};
    /// Number of elements currently in use.
    unsigned size_ = 0;
};

} // namespace opxy::core
