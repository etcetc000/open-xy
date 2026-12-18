#pragma once
#include <opxy/core/Types.hpp>

namespace opxy::music {
#ifdef OPXY_LINK_SDK_TABLES
extern const u32 octave_q16[12];
#else
static const u32 octave_q16[12] = {
#include <opxy/detail/music/octave_q16.inc>
};
#endif
} // namespace opxy::music
