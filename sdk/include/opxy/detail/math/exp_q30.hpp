#pragma once
#include <opxy/core/Types.hpp>

namespace opxy::math {
#ifdef OPXY_LINK_SDK_TABLES
extern const u32 exp_q30[257];
#else
static const u32 exp_q30[257] = {
#include <opxy/detail/math/exp_q30.inc>
};
#endif
} // namespace opxy::math
