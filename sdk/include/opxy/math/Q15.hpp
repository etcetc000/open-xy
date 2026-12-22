#pragma once
#include <opxy/core/Attributes.hpp>
#include <opxy/detail/target/Q15.hpp>

namespace opxy {
namespace q15 {
using opxy::detail::q15::add;
using opxy::detail::q15::add_pair;
using opxy::detail::q15::half;
using opxy::detail::q15::high;
using opxy::detail::q15::low;
using opxy::detail::q15::maximum;
using opxy::detail::q15::minimum;
using opxy::detail::q15::multiply;
using opxy::detail::q15::multiply_nearest;
using opxy::detail::q15::multiply_pair;
using opxy::detail::q15::normalize;
using opxy::detail::q15::pack;
using opxy::detail::q15::product;
using opxy::detail::q15::saturate;
using opxy::detail::q15::subtract;
using opxy::detail::q15::subtract_wrapped;
using opxy::detail::q15::top;
} // namespace q15
} // namespace opxy
