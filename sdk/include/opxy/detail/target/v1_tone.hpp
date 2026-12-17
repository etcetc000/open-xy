#pragma once
#include <opxy/testing/tone.hpp>

#if !defined(__bfin__)
namespace opxy {
static inline void configure_preview_tone_offset(i32 (*source)(u32))
{
    testing::setToneOffsetSource(source);
}
} // namespace opxy
#endif
