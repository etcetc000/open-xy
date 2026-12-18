#ifndef OPXY_LINK_SDK_TABLES
#define OPXY_LINK_SDK_TABLES
#endif
#include <opxy/detail/math/sine_q31.hpp>

namespace opxy::math {
const i32 sine_q31[257] = {
#include <opxy/detail/math/sine_q31.inc>
};
} // namespace opxy::math
