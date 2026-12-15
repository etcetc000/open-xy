#include "stock.hpp"
#include "live_input_transport.hpp"

extern "C" {
void sdk_live_input_reset() __asm__("sdk_live_input_reset");
const opxy::live_input::Controls* sdk_live_input_controls() __asm__("sdk_live_input_controls");
void sdk_live_input_prepare(const opxy::live_input::Parameters&) __asm__("sdk_live_input_prepare");
void sdk_live_input_process(opxy::i32*) __asm__("sdk_live_input_process");
void sdk_live_input_rendered(opxy::u32) __asm__("sdk_live_input_rendered");
void sdk_live_input_finish() __asm__("sdk_live_input_finish");
}

namespace {
using namespace opxy::platform::live_input_transport;
constexpr opxy::u32 line = 2, inactive = 5;
opxy::u32 previous = inactive;
bool rendered;
opxy::u32 settings;
}

void sdk_live_input_rendered(opxy::u32 source_word) {
    // Match stock's five-way Aux source selection (8d50fdf4).
    const opxy::u32 source = ((source_word >> 8) * 5u) >> 23;
    // Mic, headset mic and line are the three analog sources.
    if (source > line) return;
    if (source != previous) sdk_live_input_reset();
    previous = source;
    rendered = true;
    const opxy::u32 token = opxy::platform::word(0x84eab39c + (track * words + slot) * 4);
    // Stock also writes its own values to this word, and one seen on the device (0x3ff…) has the monitor mark's top
    // bits: without an input monitor only the tag form is ours. Any other value keeps the last settings.
    if ((token & opxy::platform::input_monitor::mask) == tag || (sdk_input_monitor_present() && monitoring(token)))
        settings = token;
    const auto* controls = sdk_live_input_controls();
    if (controls) sdk_live_input_prepare(parameters(*controls, settings));
    sdk_live_input_process(opxy::platform::at<opxy::i32>(0x11903600));
}

void sdk_live_input_finish() {
    if (!rendered) previous = inactive;
    rendered = false;
}
