/// @file
/// GUI-only controls for built-in stock voices. The generated lookup uses
/// engine IDs, leaving the records and the loader ABI unchanged.
#pragma once
#include "SynthControls.hpp"
namespace opxy::platform {
/// Press controls and optional M2 callbacks. All fields are zero for ordinary engines.
struct SynthExtras {
    /// Bit s: slot s is a toggle: a press flips it through stock's set and the
    /// position's turns keep their own slot, its title showing while on.
    u8 toggles;
    /// A press step: pressing the encoder of position s, an enum's own position,
    /// moves that many choices on through stock's editor (locks included),
    /// wrapping from the last choices to the first; 0 for none.
    u8 pressSteps[parameter_slots];
    /// Its choice count, which a press moves through a choice per detent, though
    /// a turn moves the enum through 00 to 99; 0 without a press step.
    u8 pressCounts[parameter_slots];
    /// Its voices are stock drumline's (resources.stockVoice "drumline"), and its
    /// own M2 page (resources.envelopeDisplay), null without one
    /// (stock_drumline.cpp): the page's registration, which startup calls after
    /// every other screen's, and the page while that screen is ready, else 0.
    bool stockDrumline;
    /// Register the optional M2 screen at startup.
    int (*envelopeRegister)();
    /// Resolve the registered M2 page, or zero while unavailable.
    u32 (*envelopePage)();
};

/// @param row Active engine controls.
/// @return Static controls for this engine. Called only on the GUI core.
const SynthExtras& synthExtras(const SynthControls& row);
} // namespace opxy::platform
