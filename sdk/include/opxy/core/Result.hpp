/// @file
/// @brief Return typed failures without allocation or exceptions.
#pragma once

#include <opxy/core/Optional.hpp>
#include <opxy/core/type_traits.hpp>

namespace opxy::core {

namespace detail {
// Unscoped enums convert to int. Scoped enums only match the fallback.
/// @brief An unscoped enum promotes to an integer.
/// @return False for an implicit conversion.
constexpr bool scoped(int)
{
    return false;
}

/// @brief A scoped enum has no implicit integral conversion.
/// @return True for the fallback.
constexpr bool scoped(...)
{
    return true;
}
} // namespace detail

/// A successful value or a scoped error code. Only the active alternative is stored.
template <class T, class E> class [[nodiscard]] Result {
    static_assert(IsEnum<E>::kValue && detail::scoped(E{}), "Use an enum class for errors");
    static_assert(__is_trivially_copyable(T), "Result requires a trivially copyable value");

public:
    /// @param value The successful payload.
    /// @return A result containing a copy.
    static constexpr Result success(const T& value)
    {
        return Result(value, Success{});
    }

    /// @param error Reason for failure.
    /// @return A failed result.
    static constexpr Result failure(E error)
    {
        return Result(error);
    }

    /// @return True for success, including a successful void operation.
    constexpr bool hasValue() const
    {
        return success_;
    }

    /// @return True for success.
    constexpr explicit operator bool() const
    {
        return hasValue();
    }

    /// @brief Copy the successful payload. Only available for non-void results.
    /// @pre The operation succeeded.
    /// @return A copy of the stored value.
    constexpr auto value() const -> T
    {
        OPXY_ASSERT(success_);
        return storedValue;
    }

    /// @pre The operation failed.
    /// @return Its error code.
    constexpr E error() const
    {
        OPXY_ASSERT(!success_);
        return storedError;
    }

private:
    /// Tag distinguishing a successful value from an error of the same type.
    struct Success {};
    /// @brief Construct the selected alternative through the checked factory.
    /// @param value Source word before conversion.
    constexpr Result(const T& value, Success) : storedValue(value), success_(true)
    {
    }

    /// @brief Construct the selected alternative through the checked factory.
    /// @param error Reason the operation could not be completed.
    constexpr explicit Result(E error) : storedError(error), success_(false)
    {
    }

    union {
        T storedValue;
        E storedError;
    };
    /// Discriminator selecting the active result member.
    bool success_;
};

/// Operations without a return value can still report a typed error.
template <class E> class [[nodiscard]] Result<void, E> {
    static_assert(IsEnum<E>::kValue && detail::scoped(E{}), "Use an enum class for errors");

public:
    /// @return A successful operation without a payload.
    static constexpr Result success()
    {
        return Result(Optional<E>{});
    }

    /// @param error Reason for failure.
    /// @return A failed result.
    static constexpr Result failure(E error)
    {
        return Result(Optional<E>{error});
    }

    /// @return True for success, including a successful void operation.
    constexpr bool hasValue() const
    {
        return !error_;
    }

    /// @return True for success.
    constexpr explicit operator bool() const
    {
        return hasValue();
    }

    /// @pre The operation failed.
    /// @return Its error code.
    constexpr E error() const
    {
        return error_.value();
    }

private:
    /// @brief Construct the selected alternative through the checked factory.
    /// @param error Reason the operation could not be completed.
    constexpr explicit Result(Optional<E> error) : error_(error)
    {
    }

    /// Failure code, valid only when no value is available.
    Optional<E> error_;
};

} // namespace opxy::core
