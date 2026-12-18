#pragma once
#include <opxy/core/Types.hpp>

namespace opxy {
namespace draw {
// Sine of 0..90 degrees, Q10. Standalone v1 consumers still work header-only.
#ifdef OPXY_LINK_SDK_TABLES
extern const u16 sine_q10[91];
#else
static const u16 sine_q10[91] = {
#include <opxy/detail/ui/sine_q10.inc>
};
#endif
} // namespace draw
} // namespace opxy
