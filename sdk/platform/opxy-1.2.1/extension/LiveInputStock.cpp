/// @file

#include "Stock.hpp"
#include "LiveInputTransport.hpp"
#include "../../common/extension/ExtensionRuntime.hpp"

extern "C" {
void sdk_live_input_rendered(opxy::u32) __asm__("sdk_live_input_rendered");
void sdk_live_input_finish() __asm__("sdk_live_input_finish");
}

namespace {
using namespace opxy::platform::live_input_transport;
constexpr opxy::u32 line = 2, /**< Active encoder row. */
    inactive = 5; /**< Retained inactive for the external audio page. */
/// Value observed on the last update.
opxy::u32 previous = inactive;
/// Tracks whether rendered applies during the external audio page.
bool rendered;
/// Configuration retained for the current selection.
opxy::u32 settings;
}

/// @brief Record completion of an input block for the current source.
/// @param source_word Packed input before conversion.
void sdk_live_input_rendered(opxy::u32 source_word) {
    const auto* live = opxy::platform::extensions_live_input();
    if (!live) return;
    // Match stock's five-way Aux source selection (8d50fdf4).
    const opxy::u32 source = ((source_word >> 8) * 5u) >> 23;
    // Mic, headset mic and line are the three analog sources.
    if (source > line) return;
    if (source != previous) live->reset();
    previous = source;
    rendered = true;
    const opxy::u32 token = opxy::platform::word(OPXY_STOCK(84eab39c) + (track * words + slot) * 4);
    // Stock values can match a monitor marker even when no monitor is active.
    if (tagged(token) && (!monitoring(token) || opxy::platform::extensions_monitor_available()))
        settings = token;
    if (live->controls) live->prepare(parameters(*live->controls, settings));
    live->process(opxy::platform::at<opxy::i32>(0x11903600));
}

/// @brief Complete processing of the current external audio block.
void sdk_live_input_finish() {
    if (!rendered) previous = inactive;
    rendered = false;
}
