#ifndef OPXY_LINK_SDK_TABLES
#define OPXY_LINK_SDK_TABLES
#endif
#include <opxy/detail/music/octave_q16.hpp>

namespace opxy::music {
const u32 octave_q16[12] = {
#include <opxy/detail/music/octave_q16.inc>
};
} // namespace opxy::music
