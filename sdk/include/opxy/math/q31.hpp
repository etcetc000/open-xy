#pragma once
#include <opxy/core/attributes.hpp>
#include <opxy/detail/target/q31.hpp>

namespace opxy { namespace q31 {
using opxy::detail::q31::maximum;
using opxy::detail::q31::minimum;
OPXY_ALWAYS_INLINE i64 wide(i32 a, i32 b) { return opxy::detail::q31::wide(a, b); }
OPXY_ALWAYS_INLINE i32 multiply(i32 a, i32 b) { return opxy::detail::q31::multiply(a, b); }
OPXY_ALWAYS_INLINE i32 add(i32 a, i32 b) { return opxy::detail::q31::add(a, b); }
OPXY_ALWAYS_INLINE i32 shift_left(i32 value, u32 count) { return opxy::detail::q31::shift_left(value, count); }
OPXY_ALWAYS_INLINE i32 half(i32 value) { return opxy::detail::q31::half(value); }
OPXY_ALWAYS_INLINE i32 saturate(i64 value) { return opxy::detail::q31::saturate(value); }
OPXY_ALWAYS_INLINE i32 subtract(i32 a, i32 b) { return opxy::detail::q31::subtract(a, b); }
OPXY_ALWAYS_INLINE i32 shift_right(i32 value, u32 count) { return opxy::detail::q31::shift_right(value, count); }
OPXY_ALWAYS_INLINE i32 shift(i32 value, i32 count) { return opxy::detail::q31::shift(value, count); }
}} // namespace opxy::q31
