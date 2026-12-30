/// @file
/// @brief Experimental Player key actions for a single built-in extension.
#pragma once

#include <opxy/core/Types.hpp>

namespace opxy::extensions::player_editor {
/// Operations on the selected instrument or auxiliary pattern. Each runs at most once per press.
enum class Operation : u8 {
    None,   ///< Reserve this slot without changing the pattern.
    Copy,   ///< Snapshot the player in a separate volatile clipboard.
    Paste,  ///< Apply the saved player without replacing any notes.
    Render, ///< Replace the sequence with one dry player pass and disable the player.
    Undo,   ///< Restore this gesture's last successful render if it still matches.
};

/// Controller-visible outcome of an operation. No callbacks are made for pending work.
enum Result : u8 {
    Pending,        ///< No outcome yet. Never delivered to the client.
    Complete,       ///< The operation committed.
    Unchanged,      ///< Empty clipboard, identical settings, no input or a cancelled gesture.
    Recording,      ///< Ending recording and releasing Record is required.
    KeysHeld,       ///< Live input owns the target.
    InstrumentOnly, ///< This player requires a per-instrument state bank.
    Unsupported,    ///< Missing or incompatible player.
    Capacity,       ///< The result exceeds the pattern's note capacity.
    Unreadable,     ///< Invalid pattern bounds, timing or note list.
    Interrupted,    ///< The source changed or a pending operation expired.
    InvalidPlayer,  ///< The player returned invalid notes or controls.
    CopyFailed,     ///< Missing or invalid clipboard data.
    PasteFailed,    ///< Player settings could not be published.
    RenderFailed,   ///< The replacement could not be assembled.
};

/// Immutable binding for one physical M key. The compositor reads the same binding as the
/// controller.
struct Slot {
    const char* label; ///< Static, null-terminated caption. Null or empty hides this slot.
    Operation action;  ///< Operation to request on the first press, before repeats.
    bool enabled;      ///< False dims the caption and consumes presses without editing.
};

/// Four bindings, left to right. All captions and layouts must live for the entire image lifetime.
struct Strip {
    Slot slots[4]; ///< Physical M1 through M4.
};

/// Export one constant named playerEditor in the extension namespace. Only the controller calls
/// these functions. They must be bounded, allocation-free and must not retain borrowed arguments.
struct Controls {
    /// Microseconds from the initial press to the visible hold. Must be 1 through 1,000,000.
    u32 holdUs;
    /// @brief Choose a static layout for the active switch and the current gesture's undo window.
    /// @param enabled True when the selected player is on.
    /// @param undo True while the previous render can be reversed in this gesture.
    /// @return Immutable bindings used by input and drawing, or null for no actions.
    const Strip* (*layout)(bool enabled, bool undo);
    /// @brief Select optional feedback after a command. Null callback suppresses all feedback.
    /// @param result Final outcome on the controller.
    /// @return Static text of 1–31 bytes for a stock notification, or null for silence.
    const char* (*message)(Result result);
};
} // namespace opxy::extensions::player_editor
