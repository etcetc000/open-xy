#pragma once
#include <opxy/core/Types.hpp>

extern "C" opxy::i32 sdk_tone_voice_offset(opxy::u32 owner) __asm__("sdk_tone_voice_offset");
namespace opxy {
namespace detail {
inline i32 tone_offset(u32 owner)
{
    return sdk_tone_voice_offset(owner);
}
} // namespace detail
} // namespace opxy
