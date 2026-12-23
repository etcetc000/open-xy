/// @file

#pragma once
#include <opxy/drum/Drum.hpp>

#if !defined(__bfin__)
namespace opxy {
namespace testing {
/// @brief Inject the host source of per-voice pitch displacements.
/// @param source Source record, valid for this operation.
static inline void setToneOffsetSource(i32 (*source)(u32 owner))
{
    detail::tone_detail::preview_source() = source;
}
} // namespace testing
} // namespace opxy
#endif
