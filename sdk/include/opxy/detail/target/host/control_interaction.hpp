#pragma once
#include <opxy/detail/abi/control_interaction.hpp>

namespace opxy {
namespace control_interaction {
namespace detail {
static inline Event read_latest(u32 track)
{
    return preview_bank().read(1, track);
}
} // namespace detail
} // namespace control_interaction
} // namespace opxy
