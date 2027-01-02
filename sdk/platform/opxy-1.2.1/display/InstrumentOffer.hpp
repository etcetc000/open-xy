/// @file
/// @brief GUI-only handoff between track control and the screen compositor.
#pragma once

#include <opxy/track_control/InstrumentScreen.hpp>

namespace opxy::platform {
/// Frame-local proposal. Only the platform resolves a destination page.
struct InstrumentOffer {
    core::Optional<hardware::InstrumentTrack> track; ///< Empty outside an instrument.
    u32 page{}; ///< Registered controller page, or zero to decline.
    track_control::InstrumentScreen::Selected selected{}; ///< Called before drawing.
};
} // namespace opxy::platform

/// Installed only while a unique Aux controller renews its display request.
extern "C" void (*sdk_instrument_screen)(opxy::u32, opxy::platform::InstrumentOffer&) __asm__(
    "sdk_instrument_screen");

/// @return True only while drawing the selected controller at the instrument layer.
extern "C" bool sdk_drawing_instrument __asm__("sdk_drawing_instrument");
