/// @file

#pragma once
#include <opxy/ui/ControlInteraction.hpp>

namespace opxy {
namespace testing {
/// @brief Bind a simulated last-touch provider for host tests.
/// @param available Whether the producer supplied current data.
/// @return Whether the set control interaction source check succeeded.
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
/// @brief Supply a physical knob event to a host display test.
/// @param track Zero-based stock track index.
/// @param physical Physical control position before parameter remapping.
/// @param parameter Slot in saved parameter order.
/// @param value Source value in the caller's representation.
/// @return Whether the submit control interaction check succeeded.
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
