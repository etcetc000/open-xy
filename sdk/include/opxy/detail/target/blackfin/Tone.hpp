/// @file

#pragma once
#include <opxy/core/Types.hpp>

extern "C" opxy::i32 sdk_tone_voice_offset(opxy::u32 owner) __asm__("sdk_tone_voice_offset");
namespace opxy {
namespace detail {
/// @brief Read the semitone displacement attached to this voice, zero without an offset.
/// @param owner Identity used to validate continued ownership.
/// @return Tone offset in the representation used by per-tone pitch offsets.
inline i32 tone_offset(u32 owner)
{
    return sdk_tone_voice_offset(owner);
}
} // namespace detail
} // namespace opxy
