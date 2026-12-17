#pragma once
#include <opxy/drum/drum.hpp>

#if !defined(__bfin__)
namespace opxy {
namespace testing {
static inline void setToneOffsetSource(i32 (*source)(u32 owner))
{
    detail::tone_detail::preview_source() = source;
}
} // namespace testing
} // namespace opxy
#endif
