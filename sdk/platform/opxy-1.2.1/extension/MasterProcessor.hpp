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
/// The committed parameter words, including all four optional Shift slots.
const u32 master_slots = master::prepared_slots;
/// Bits reserved for the sequence in a Shift commit. The index takes the remaining 21 bits.
const u32 sequence_bits = 10;
/// Low bits checked against the transaction header when the row is present.
const u32 sequence_mask = (1u << sequence_bits) - 1;
/// @param count Receives the number of controls.
/// @param type Processor number or zero for stock.
/// @return The type's optional row and its length in count.
const Shift* shifts(u32& count, u32 type);
/// @param count Receives the number of controls.
/// @return The row of the visible processor.
const Shift* shifts(u32& count);
// A shift-row choice as the word an effect's DSP sees for it: the middle of its
// bucket (shift_row.hpp midpoint), and back. A word outside 0..0x7fffffff reads 0.
/// @param choice Zero-based index below count.
/// @param count Number of choices, 2 to 256.
/// @return The Q31 midpoint of a valid choice.
inline i32 shift_word(u32 choice, u32 count) {
    const u32 bucket = 0x7fffffffu / (count ? count : 1);
    return static_cast<i32>(choice * bucket + bucket / 2);
}
/// @param word Saved value, clamped to the first or last choice if necessary.
/// @param count Number of choices, 2 to 256.
/// @return A bounded choice from a saved Q31 word.
inline u32 shift_choice(i32 word, u32 count) {
    if (count < 2 || word <= 0) return 0;
    const u32 choice = static_cast<u32>(word) / (0x7fffffffu / count);
    return choice < count ? choice : count - 1;
}
/// Persistent bookkeeping for this instance.
struct State {
    i32 values[master_slots]; /**< Live values in declared slot order. */
    u32 type; /**< Number of the current processor. Zero selects stock EQ. */
};
State current();
State defaults(u32 type = 0);
/// A project's choice by name, as its companion has it.
struct Saved {
    /// The most characters a name has (tooling/definitions.py identifier), with its NUL.
    static const u32 name_bytes = 33;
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
    struct Value { char id[name_bytes]; i32 value; } values[master_slots];
};
void loaded_state(u32 project, const Saved& saved);
State restore_state(u32 project);
bool adopt(State& state);
bool save_state(Saved& saved);
/// Controller bindings for the current stock chooser.
struct Menu {
    i32 values[master_slots], /**< Live values in declared slot order. */
        bank[max_processors + 1][master_slots]; /**< Values retained while previewing other registrations. */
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
    /// @param control Zero-based Shift position.
    /// @return The current Shift choice, or zero outside the row.
    u32 choice(u32 control) const;
};
extern Menu menu;
Menu& visible_menu();
#ifdef OPXY_M3_ALT_OWNER
extern Menu insert_menu;
extern bool insert_page;
extern State pending_insert;
u32 insert_index();
void restore_insert(const State&);
#endif
void clear_pending();
void frame(i32 elapsed); void parameter_reset(u32 slot); void reset_project();
}}}

/// @brief The startup loader made its extensions active: take the current project's choice, on the GUI.
extern "C" void sdk_master_loaded() __asm__("sdk_master_loaded");

namespace opxy { namespace platform { namespace master_filter = master_processor; }}
