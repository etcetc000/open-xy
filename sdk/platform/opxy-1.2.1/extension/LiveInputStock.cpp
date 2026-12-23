/// @file

#include "Stock.hpp"
#include "LiveInputTransport.hpp"

extern "C" {
/// @brief Discard processing history after a change of input.
void sdk_live_input_reset() __asm__("sdk_live_input_reset");
/// @brief Resolve the registered rows for the external audio page.
/// @return Pointer into the storage used for the external audio page.
const opxy::live_input::Controls* sdk_live_input_controls() __asm__("sdk_live_input_controls");
/// @brief Initialize external processing before the first block.
void sdk_live_input_prepare(const opxy::live_input::Parameters&) __asm__("sdk_live_input_prepare");
/// @brief Process the external input through the selected extension.
void sdk_live_input_process(opxy::i32*) __asm__("sdk_live_input_process");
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
    // Match stock's five-way Aux source selection (8d50fdf4).
    const opxy::u32 source = ((source_word >> 8) * 5u) >> 23;
    // Mic, headset mic and line are the three analog sources.
    if (source > line) return;
    if (source != previous) sdk_live_input_reset();
    previous = source;
    rendered = true;
    const opxy::u32 token = opxy::platform::word(OPXY_STOCK(84eab39c) + (track * words + slot) * 4);
    if (tagged(token)) settings = token;
    const auto* controls = sdk_live_input_controls();
    if (controls) sdk_live_input_prepare(parameters(*controls, settings));
    sdk_live_input_process(opxy::platform::at<opxy::i32>(0x11903600));
}

/// @brief Complete processing of the current external audio block.
void sdk_live_input_finish() {
    if (!rendered) previous = inactive;
    rendered = false;
}
