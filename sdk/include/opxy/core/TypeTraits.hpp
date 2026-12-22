/// @file
/// @brief Freestanding type queries for SDK templates.
#pragma once

namespace opxy::core {
namespace detail {

/// Select one of two types.
template <bool Condition, class Yes, class No> struct Select {
    /// Type resulting from this specialization.
    using Type = Yes;
};

/// Select one of two types.
template <class Yes, class No> struct Select<false, Yes, No> {
    /// Type resulting from this specialization.
    using Type = No;
};

/// Control overload participation by substitution.
template <bool Condition, class T = void> struct Enable {};

/// Control overload participation by substitution.
template <class T> struct Enable<true, T> {
    /// Type resulting from this specialization.
    using Type = T;
};

/// Remove the reference if present.
template <class T> struct WithoutReference {
    /// Type resulting from this specialization.
    using Type = T;
};

/// Remove the reference if present.
template <class T> struct WithoutReference<T&> {
    /// Type resulting from this specialization.
    using Type = T;
};

/// Remove the reference if present.
template <class T> struct WithoutReference<T&&> {
    /// Type resulting from this specialization.
    using Type = T;
};

/// Remove top-level const and volatile qualifiers.
template <class T> struct WithoutCv {
    /// Type resulting from this specialization.
    using Type = T;
};

/// Remove top-level const and volatile qualifiers.
template <class T> struct WithoutCv<const T> {
    /// Type resulting from this specialization.
    using Type = T;
};

/// Remove top-level const and volatile qualifiers.
template <class T> struct WithoutCv<volatile T> {
    /// Type resulting from this specialization.
    using Type = T;
};

/// Remove top-level const and volatile qualifiers.
template <class T> struct WithoutCv<const volatile T> {
    /// Type resulting from this specialization.
    using Type = T;
};

} // namespace detail

/// Select Yes when Condition is true and No otherwise.
template <bool Condition, class Yes, class No>
using Conditional = typename detail::Select<Condition, Yes, No>::Type;

/// Remove a template overload from consideration when Condition is false.
template <bool Condition, class T = void>
using EnableIf = typename detail::Enable<Condition, T>::Type;

/// Strip references while retaining const and volatile.
template <class T> using RemoveReference = typename detail::WithoutReference<T>::Type;

/// Strip references and top-level const and volatile.
template <class T> using RemoveCvRef = typename detail::WithoutCv<RemoveReference<T>>::Type;

/// Exact type identity, including qualifiers and references.
template <class A, class B> struct IsSame {
    /// Compile-time answer to this query.
    static constexpr bool kValue = false;
};

/// Matching types.
template <class T> struct IsSame<T, T> {
    /// Compile-time answer to this query.
    static constexpr bool kValue = true;
};

/// C++17 integral types including qualified forms, excluding references and enums.
template <class T> struct IsIntegral {
private:
    /// Underlying type selected by the compile-time trait.
    using U = typename detail::WithoutCv<T>::Type;

public:
    /// Compile-time answer to this query.
    static constexpr bool kValue =
        IsSame<U, bool>::kValue || IsSame<U, char>::kValue || IsSame<U, signed char>::kValue ||
        IsSame<U, unsigned char>::kValue || IsSame<U, wchar_t>::kValue ||
        IsSame<U, char16_t>::kValue || IsSame<U, char32_t>::kValue || IsSame<U, short>::kValue ||
        IsSame<U, unsigned short>::kValue || IsSame<U, int>::kValue ||
        IsSame<U, unsigned>::kValue || IsSame<U, long>::kValue ||
        IsSame<U, unsigned long>::kValue || IsSame<U, long long>::kValue ||
        IsSame<U, unsigned long long>::kValue;
};

/// Recognize scoped and unscoped enumeration types.
template <class T> struct IsEnum {
    /// Compile-time answer to this query.
    static constexpr bool kValue = __is_enum(T);
};

/// Integer representation of an enum.
template <class T> using UnderlyingType = __underlying_type(T);

} // namespace opxy::core
