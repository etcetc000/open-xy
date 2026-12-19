/// @file

#pragma once
#include <opxy/detail/abi/control_interaction.hpp>

namespace opxy {
namespace control_interaction {
namespace detail {
/// @brief Read the most recent published interaction for this track.
/// @param track Zero-based stock track index.
/// @return Computed event for this operation.
static inline Event readLatest(u32 track)
{
    return preview_bank().read(1, track);
}
} // namespace detail
} // namespace control_interaction
} // namespace opxy
