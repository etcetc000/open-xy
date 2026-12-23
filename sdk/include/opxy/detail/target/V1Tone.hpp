/// @file

#pragma once
#include <opxy/testing/Tone.hpp>

#if !defined(__bfin__)
namespace opxy {
/// @brief Handle configure preview tone offset during per-tone pitch offsets.
/// @param source Source record, valid for this operation.
static inline void configure_preview_tone_offset(i32 (*source)(u32 owner))
{
    testing::setToneOffsetSource(source);
}
} // namespace opxy
#endif
