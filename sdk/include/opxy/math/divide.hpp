#pragma once
#include <opxy/core/attributes.hpp>
#include <opxy/detail/target/divide.hpp>

namespace opxy { namespace divide {
OPXY_ALWAYS_INLINE u32 quotient16(u32 n, u32 d) { return opxy::detail::divide::quotient16(n, d); }
}} // namespace opxy::divide
