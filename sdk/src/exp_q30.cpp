#ifndef OPXY_LINK_SDK_TABLES
#define OPXY_LINK_SDK_TABLES
#endif
#include <opxy/detail/math/exp_q30.hpp>

namespace opxy::math {
const u32 exp_q30[257] = {
#include <opxy/detail/math/exp_q30.inc>
};
} // namespace opxy::math
