#pragma once
#include <opxy/testing/control_interaction.hpp>

namespace opxy {
namespace control_interaction {
static inline bool configure_preview_source(bool available)
{
    return testing::setControlInteractionSource(available);
}
static inline bool submit_preview(u32 track, u32 physical, u32 parameter, i32 value)
{
    return testing::submitControlInteraction(track, physical, parameter, value);
}
} // namespace control_interaction
} // namespace opxy
