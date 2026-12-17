#pragma once
#include <opxy/ui/ControlInteraction.hpp>

namespace opxy {
namespace testing {
static inline bool setControlInteractionSource(bool available)
{
#if defined(__bfin__)
    (void)available;
    return false;
#else
    auto& bank = control_interaction::detail::preview_bank();
    if (!available) {
        bank = control_interaction::detail::Bank{};
    }
    bank.available = available ? 1 : 0;
    return true;
#endif
}
static inline bool submitControlInteraction(u32 track, u32 physical, u32 parameter, i32 value)
{
#if defined(__bfin__)
    (void)track;
    (void)physical;
    (void)parameter;
    (void)value;
    return false;
#else
    auto& bank = control_interaction::detail::preview_bank();
    return bank.available && bank.publish(1, track, physical, parameter, value);
#endif
}
} // namespace testing
} // namespace opxy
