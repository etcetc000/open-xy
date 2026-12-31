/// @file
/// @brief Optional editor for the shared Four LFOs page.
#pragma once
#include <opxy/core/Types.hpp>

namespace opxy::extensions {
/// Controller snapshot in logical order. Borrow only during the callback.
struct LfoBank {
    u32 selected = {}; ///< Zero-based editor slot.
    u32 assigned = {}; ///< Low four bits, including bypassed slots.
    u32 enabled = {};  ///< Low four bits, including zero-depth oscillators.
    u32 type[4] = {};  ///< Instrument types 0, 1, 2, 3, 6. Aux uses 0.
    bool aux = {};     ///< Shared Aux page.
    bool menu = {};    ///< Selector open.
    bool visible = {}; ///< Already on M4.
    bool shift = {};   ///< Current Shift state inside the selector.
    u32 track = {};    ///< Track index, 0 to 15.
    u32 pattern = {};  ///< Current pattern index on this track.
    u32 retained = {}; ///< During contention, the previous frame. Only track and visible are valid.
};

/// A single controller gesture.
struct LfoInput {
    u32 position; ///< Encoder 0 through 3, or 4 for M4.
    i32 steps;    ///< Signed detents, zero for a press.
    bool shift;   ///< Shift at the press or turn.
};

/// Each gesture can request one operation. The host retains the stock locks and storage.
enum class LfoAction : u32 {
    Stock,  ///< Leave input to stock outside the menu.
    Stay,   ///< Consume without editing.
    Menu,   ///< Open the selector, optionally preferring a slot on empty entry.
    Close,  ///< Return to the editor.
    Show,   ///< Switch to an assigned slot.
    Toggle, ///< Invert power. Outside the menu only the displayed slot is eligible.
    Choose, ///< Assign the supplied type, power and initial values.
    Clear,  ///< Remove a slot without removing its locks.
};

constexpr u32 kLfoValues = 5; ///< Maximum initial controls on a stock instrument LFO.
constexpr u32 kLfoText = 9;   ///< Caption bytes including the required terminator.

/// The host validates the request before writing the front or a background copy.
struct LfoEdit {
    LfoAction action = LfoAction::Stay; ///< Requested operation.
    u32 slot = 4;                       ///< Slot 0 to 3. For Menu, 4 keeps the current slot.
    u32 type = 0;                       ///< Stock type for Choose.
    bool enabled = true;                ///< Initial power for Choose.
    u16 values[kLfoValues] = {};        ///< Instrument defaults, 0 to 32767. Aux inherits routing.
};

/// Borrowed for one draw. Coordinates start at the upper left of the 480 by 222 display.
struct LfoCanvas {
    void* context = nullptr; ///< Opaque argument to fill. Never retain or dereference it.
    /// Draw a clipped rectangle in pixels, black to white.
    void (*fill)(void* context, u32 x, u32 y, u32 width, u32 height, u8 brightness) = nullptr;
    void (*caption)(u8 brightness) = nullptr; ///< Optional native parameter label.
};

/// One exclusive editor. All callbacks are bounded and allocation-free. The display can
/// interrupt the controller. Communicate only through the host's single-word frame.
struct LfoPage {
    /// Interpret one gesture on the controller.
    LfoEdit (*control)(const LfoBank& bank, const LfoInput& input) = nullptr;
    /// Return 28 display bits (zero hides the overlay). Input is null on ticks and exit.
    /// The controller clock wraps in microseconds. Borrow arguments only for this call.
    u32 (*frame)(const LfoBank& bank, const LfoInput* input, u32 (*micros)()) = nullptr;
    /// Display the latest frame for the matching track over the completed stock image.
    void (*draw)(u32 track, u32 frame, const LfoCanvas& canvas) = nullptr;
    u32 x = {};               ///< Optional caption left edge, 0 to 479.
    u32 baseline = {};        ///< Optional caption baseline, 10 to 217.
    char text[kLfoText] = {}; ///< One to eight lowercase ASCII letters, or empty for no caption.
};
} // namespace opxy::extensions
