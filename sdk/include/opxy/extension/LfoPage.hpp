/// @file
/// @brief Optional controller and display callbacks for the shared four-slot LFO editor.
#pragma once
#include <opxy/core/Types.hpp>

namespace opxy {
namespace extensions {
/// One immutable snapshot in logical slot order. Borrow only during the callback.
struct LfoBank {
    u32 selected = {}; ///< Zero-based editor slot.
    u32 assigned = {}; ///< Low four bits, including bypassed slots.
    u32 enabled = {};  ///< Low four bits, including zero-depth oscillators.
    u32 type[4] = {};  ///< Instrument type IDs 0, 1, 2, 3, 6. Aux uses 0.
    bool aux = {};     ///< True for a shared Aux LFO page.
    bool menu = {};    ///< The extension's menu is open.
    bool visible = {}; ///< Already on M4 when the event arrived.
    bool shift = {};   ///< Shift is held in the selector, including frames without encoder events.
    u32 feedback = 0;  ///< Draw only. Low four bits mark gestures. See lfoFeedbackLevel.
};

/// @param bank Current display snapshot.
/// @param slot Logical slot from 0 to 3.
/// @return Strength of temporary feedback, 0 to 100 percent. Empty-slot warnings stay at full
/// strength. A bypassed turn tapers to zero as the ordinary power indicator returns.
constexpr u32 lfoFeedbackLevel(const LfoBank& bank, u32 slot)
{
    if (slot >= 4 || !(bank.feedback & (1u << slot))) {
        return 0;
    }
    const u32 step = (bank.feedback >> (4 + 3 * slot)) & 7u;
    constexpr u32 kFadeSteps = 6;
    constexpr u32 kFullPercent = 100;
    return step < kFadeSteps ? kFullPercent - (kFullPercent * step + kFadeSteps / 2) / kFadeSteps
                             : 0;
}

/// One controller event. The M4 editor also offers Shift-click and Shift-turn on encoder 1.
struct LfoInput {
    u32 position; ///< Encoder 0 through 3, or 4 for M4.
    i32 steps;    ///< Signed detents, zero for a press.
    bool shift;   ///< Shift at the press or turn.
};

/// A request to the controller. All slot changes use the existing pattern and lock services.
enum class LfoAction : u32 {
    Stock,  ///< Pass M4 to stock.
    Stay,   ///< Consume without changing anything.
    Menu,   ///< Enter the menu on the shared M4 page.
    Close,  ///< Return to the current editor.
    Show,   ///< Select a populated slot and close the menu.
    Toggle, ///< Bypass or resume an assignment. Outside the menu, only the displayed slot.
    Choose, ///< Initialize a type. Keep an assigned slot's power state, enable a new slot.
    Clear,  ///< Remove a slot while retaining its sequencer locks.
};

/// One requested operation. Unused fields are ignored.
struct LfoEdit {
    LfoAction action = LfoAction::Stay; ///< Operation requested by the page owner.
    u32 slot = 0;                       ///< Logical index 0 through 3.
    u32 type = 0;                       ///< Stock type for Choose.
};

/// Borrowed for one frame. Coordinates start at the upper left of the 480 by 222 display.
struct LfoCanvas {
    void* context; ///< Opaque argument to fill. Never retain or dereference it.
    /// Draw a clipped rectangle at (x, y) in pixels. Brightness runs from black to white.
    void (*fill)(void* context, u32 x, u32 y, u32 width, u32 height, u8 brightness);
};

/// Editor-only extension of the original canvas. Older hosts leave the tag clear.
/// The first request fixes one short stock parameter caption for this editor.
struct LfoEditorCanvas : LfoCanvas {
    void (*caption)(u32 x, u32 baseline, const char* text); ///< Up to eight lowercase letters.
};

/// The display callback received an LfoEditorCanvas. The low feedback bits remain independent.
constexpr u32 kLfoEditorCaption = 1u << 31;

/// Draw the same static caption on each editor frame where it should be visible.
/// @param bank Display snapshot supplied with this canvas.
/// @param canvas Original canvas supplied to the callback.
/// @param x Left edge in pixels.
/// @param baseline Text baseline in pixels from the top.
/// @param text One through eight lowercase ASCII letters. The host copies them on first use.
inline void lfoParameterCaption(const LfoBank& bank, const LfoCanvas& canvas, u32 x, u32 baseline,
                                const char* text)
{
    if (!bank.menu && (bank.feedback & kLfoEditorCaption)) {
        static_cast<const LfoEditorCanvas&>(canvas).caption(x, baseline, text);
    }
}

/// Exclusive M4 page owner. Callbacks must be bounded, allocation-free and independent.
/// The display task can interrupt the controller. Do not share mutable state between them.
struct LfoPage {
    /// Interpret one input on the controller task. Only the requested edit can change a slot.
    LfoEdit (*control)(const LfoBank& bank, const LfoInput& input);
    /// Overlay the completed stock image on the display task, in place of the original dots.
    void (*draw)(const LfoBank& bank, const LfoCanvas& canvas);
};
} // namespace extensions
} // namespace opxy
