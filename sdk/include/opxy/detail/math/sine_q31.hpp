#pragma once
#include <opxy/core/Types.hpp>

namespace opxy::math {
#ifdef OPXY_LINK_SDK_TABLES
extern const i32 sine_q31[257];
#else
static const i32 sine_q31[257] = {
#include <opxy/detail/math/sine_q31.inc>
};
#endif
} // namespace opxy::math
