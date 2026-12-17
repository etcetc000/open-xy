#pragma once
#include <opxy/core/attributes.hpp>
#include <opxy/detail/target/q15.hpp>

namespace opxy { namespace q15 {
using opxy::detail::q15::maximum;
using opxy::detail::q15::minimum;
OPXY_ALWAYS_INLINE i32 product(i32 a, i32 b) { return opxy::detail::q15::product(a, b); }
OPXY_ALWAYS_INLINE i32 top(i32 word) { return opxy::detail::q15::top(word); }
OPXY_ALWAYS_INLINE i16 saturate(i32 value) { return opxy::detail::q15::saturate(value); }
OPXY_ALWAYS_INLINE i16 add(i16 a, i16 b) { return opxy::detail::q15::add(a, b); }
OPXY_ALWAYS_INLINE i16 subtract(i16 a, i16 b) { return opxy::detail::q15::subtract(a, b); }
OPXY_ALWAYS_INLINE i16 normalize(i16 value) { return opxy::detail::q15::normalize(value); }
OPXY_ALWAYS_INLINE i16 multiply(i16 a, i16 b) { return opxy::detail::q15::multiply(a, b); }
OPXY_ALWAYS_INLINE i16 multiply_nearest(i16 a, i16 b) { return opxy::detail::q15::multiply_nearest(a, b); }
OPXY_ALWAYS_INLINE i16 half(i16 value) { return opxy::detail::q15::half(value); }
OPXY_ALWAYS_INLINE i16 subtract_wrapped(i16 a, i16 b) { return opxy::detail::q15::subtract_wrapped(a, b); }
OPXY_ALWAYS_INLINE i16 low(u32 pair) { return opxy::detail::q15::low(pair); }
OPXY_ALWAYS_INLINE i16 high(u32 pair) { return opxy::detail::q15::high(pair); }
OPXY_ALWAYS_INLINE u32 pack(i16 first, i16 second) { return opxy::detail::q15::pack(first, second); }
OPXY_ALWAYS_INLINE u32 multiply_pair(u32 pair, i16 b) { return opxy::detail::q15::multiply_pair(pair, b); }
OPXY_ALWAYS_INLINE u32 add_pair(u32 a, u32 b) { return opxy::detail::q15::add_pair(a, b); }
}} // namespace opxy::q15
