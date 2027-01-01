/// @file
/// Experimental: where a pattern keeps a send's second effect (docs/projects.md).
#pragma once
#include <opxy/types.hpp>

namespace opxy {
namespace platform {
namespace send_chain {
/// First of the send track's 58 stored words that hold it: this one names the effect, the next four
/// hold its settings in pairs, and the sixth its shift row, as word 36 does the first effect's.
/// Stock gives words 42 to 47, 49 to 51 and 53 to 56 of a send track no meaning, leaves them 0, and
/// stores, copies and saves them with the pattern.
const u32 word = 42;
/// Words in use from there.
const u32 words = 6;
/// The naming word's top half; any other word there means no second effect.
const u32 mark = 0x46580000u;
/// The bits of the naming word that hold the mark.
const u32 mark_mask = 0xffff0000u;
/// Bits of the naming word that hold the effect's number in the build that saved the pattern.
const u32 effect_mask = 0x3f;
/// Set while the position is emptied but keeps its effect.
const u32 off = 0x100;
/// Set while the two effects run in parallel instead of in series. Without a second effect the word
/// names stock's empty effect, 33.
const u32 parallel = 0x200;

/// @brief Whether a naming word holds an effect.
/// @param value The pattern's word.
/// @return False for a pattern without a second effect.
inline bool used(u32 value)
{
    return (value & mark_mask) == mark;
}
} // namespace send_chain
} // namespace platform
} // namespace opxy
