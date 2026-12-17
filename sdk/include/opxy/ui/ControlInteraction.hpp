#pragma once
#include <opxy/detail/abi/control_interaction.hpp>
#include <opxy/detail/target/control_interaction.hpp>
#include <opxy/ui/ControlEvent.hpp>
namespace opxy {
namespace control_interaction {
static_assert(sizeof(Event) == 24, "Control interaction event layout");
static inline Event latest(u32 track)
{
    return detail::read_latest(track);
}
} // namespace control_interaction
} // namespace opxy
