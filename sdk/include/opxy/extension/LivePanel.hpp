/// @file
/// @brief GUI callbacks for a live input processor with an optional companion instrument.
#pragma once
#include <opxy/time/Transport.hpp>

namespace opxy::live_input {
/// Snapshot for one GUI update.
struct PanelState {
    u32 milliseconds;    ///< Wrapping GUI clock.
    u32 generation;      ///< Project generation on the GUI processor.
    Transport transport; ///< Current project tempo and sequencer position.
    u32 track;           ///< Selected track, starting at zero.
    u32 held;            ///< Encoder switches in bits zero through three on either active page.
    bool shift;          ///< Shift key state.
    bool companion;      ///< The named instrument is on its engine page without a held step.
    bool input;          ///< The live input page is active without Shift.
    void (*notify)(const char*); ///< GUI notification, null without the notify action.
};

/// Export one constant input_panel for a live input extension with panel enabled.
struct Panel {
    const char* machine;             ///< Stable machine ID, or null for no companion.
    void (*tick)(const PanelState&); ///< Called before publication on each GUI update.
    bool (*turn)(u32, u32,
                 i32); ///< Optional companion turn with track, encoder and signed detents.
};

/// @brief Read the current block clock in the audio callback only.
/// @return Snapshot on the audio processor. Tempo can be unavailable.
Transport audioTransport();
} // namespace opxy::live_input
