#pragma once
#include <opxy/track_control.hpp>

namespace opxy { namespace platform {
struct InstrumentScreenOffer {
    u32 track, page;
    void (*selected)(u32, bool);
};
}}

// The compositor owns this slot. Track control installs the service only
// while a controller has registered callbacks.
extern "C" void (*sdk_instrument_screen)(opxy::u32, opxy::platform::InstrumentScreenOffer&)
    __asm__("sdk_instrument_screen");
