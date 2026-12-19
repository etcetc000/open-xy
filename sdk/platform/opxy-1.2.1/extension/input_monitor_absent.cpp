/// @file

// An input overlay can expose processor controls without a monitor owner.
#include "input_monitor.hpp"
#include "../../common/extension/extension_runtime.hpp"

/// @brief Report whether the input monitor owns the menu.
/// @return Always false in this implementation.
bool sdk_input_monitor_menu() { return false; }
/// @brief Check whether Shift exposes monitor controls.
/// @return Always false in this implementation.
bool sdk_input_monitor_shift_visible() { return false; }
/// @brief Read the active monitoring option.
/// @return The fixed value `0` in this implementation.
opxy::u32 sdk_input_monitor_choice() { return 0; }
/// @brief Offer a knob turn to the input overlay before the stock page.
/// @return Always false in this implementation.
bool sdk_input_monitor_turn(opxy::u32 /**< Ignored encoder. */
, const opxy::i32* /**< Unconsumed turn. */
) { return false; }

namespace opxy { namespace platform {
/// @brief Resolve extension input monitor for live input monitoring.
/// @return Computed input monitor for this operation.
extensions::InputMonitor extension_input_monitor() { return {}; }
/// @brief Check the extension monitor input condition for live input monitoring.
/// @param enabled Whether this feature participates in the update.
/// @return Always false in this implementation.
bool extension_monitor_input(bool) { return false; }
}}
