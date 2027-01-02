/// @file

#pragma once
#include "../../common/extension/ExtensionRecord.hpp"
namespace opxy { namespace platform { namespace master_processor {
/// Frames used to smooth processor selection.
const u32 ramp_frames = 882, message_id = 128, commit_id = 137, max_processors = extension_rows;

/// @var message_id
/// First message carrying processor controls to audio.

/// @var commit_id
/// Message publishing the staged processor selection.

/// @var max_processors
/// The highest processor number.

/// @brief Find a processor by its number: one more than its extension's row, so it is the same on both processors
///     and numbers may have gaps. 0 is stock's EQ.
/// @param type The number.
/// @return The processor, or null for the EQ and a number with no active processor.
const Registration* registration(u32 type);
/// @brief Find the processor whose values are kept while the EQ plays.
/// @return The first active processor's number, or 0 without one.
u32 first_processor();
const Parameter* parameters(u32& count, u32 type);
const Parameter* parameters(u32& count);
/// Persistent bookkeeping for this instance.
struct State {
    i32 values[parameter_slots]; /**< Live values in declared slot order. */
    u32 type; /**< Number of the current processor. Zero selects stock EQ. */
};
State current();
State defaults(u32 type = 0);
/// A project's choice by name, as its companion has it.
struct Saved {
    /// The most characters a name has (tooling/definitions.py identifier), with its NUL.
    static const u32 name_bytes = 33;
    /// The most characters a mod's ID has (ProjectMods.hpp), with its NUL.
    static const u32 mod_bytes = 64;
    char owner[name_bytes]; /**< The processor's name, "eq", or empty for no choice. */
    u32 count; /**< Values saved. */
    /// @var values
    /// The processor's saved values, `count` of them.
    /// @var Value::id
    /// The parameter's name.
    /// @var Value::value
    /// Its value.
    /// @struct Value
    /// One parameter's value.
    struct Value { char id[name_bytes]; i32 value; } values[parameter_slots];
    char mod[mod_bytes]; /**< The ID of the extension whose values they are, or empty when the project didn't say. */
};
void loaded_state(u32 project, const Saved& saved);
State restore_state(u32 project);
bool adopt(State& state);
bool save_state(Saved& saved, bool& plays);
/// Controller bindings for the current stock chooser.
struct Menu {
    i32 values[parameter_slots], /**< Live values in declared slot order. */
        bank[max_processors + 1][parameter_slots]; /**< Values retained while previewing other registrations. */
    /// Mapping between visible controls and stored positions.
    u8 shown[page_controls];
    u32 type, /**< Number of the current processor. Zero selects stock EQ. */
        candidate; /**< Menu selection awaiting confirmation. */
    bool open, /**< The processor chooser currently owns the display. */
        initialized; /**< Control history has been populated. */
    /// @brief Reset the state before the next activation.
    void reset();
    /// Begin selecting a processor.
    void show();
    /// Apply the candidate and close the chooser.
    void confirm();
    /// Return to the previous processor without applying the candidate.
    void cancel();
    /// @param encoder Physical knob pressed while the chooser is open.
    void click(u32);
    /// @return Change key used to decide whether to repaint the menu.
    u32 signature() const;
};
extern Menu menu;
void clear_pending();
void frame(i32 elapsed); void parameter_reset(u32 slot); void reset_project();
}}}

/// @brief The startup loader made its extensions active: take the current project's choice, on the GUI.
extern "C" void sdk_master_loaded() __asm__("sdk_master_loaded");

namespace opxy { namespace platform { namespace master_filter = master_processor; }}
