/// @file

#pragma once
#include <opxy/master_processor.hpp>
namespace opxy { namespace platform { namespace master_processor {
/// Frames used to smooth processor selection.
const u32 ramp_frames = 882, message_id = 128, commit_id = 137, max_processors = 16;

/// @var message_id
/// First message carrying processor controls to audio.

/// @var commit_id
/// Message publishing the staged processor selection.

/// @var max_processors
/// Maximum number of additional registered master processors.

/// Binding between a saved word and the encoder that edits it.
struct Parameter {
    const char* id; /**< Stable identifier used to match saved settings. */
    const char* label; /**< Text shown on the active page. */
    i32 initial; /**< Normalized value loaded before editing. */
    u32 position, /**< Physical encoder position assigned to the parameter. */
        steps; /**< Number of selectable positions of this parameter. */
};
/// GUI state retained between repaints.
struct Display {
    void (*frame)(i32); ///< Paint one frame using the elapsed time.
    void (*reset)(); ///< Clear animation history on activation.
    void (*parameter_reset)(u32); ///< Indicate the slot returned to its default.
};
/// Bindings installed before the host dispatches machine callbacks.
struct Registration {
    /// Stable identifier used to match saved settings.
    const char* id;
    /// Registered implementation selected for the audio block.
    const master::Processor* processor;
    /// Parameter descriptors in declaration order.
    const Parameter* parameters;
    /// Number of declared control slots.
    u32 parameter_count;
    /// GUI-only state retained across frames.
    const Display* display;
};
// Immutable, compact registry of included extensions. Index zero is always EQ.
/// @brief Count selectable processors including the stock EQ.
/// @return Extent available to the caller for master-bus processing.
u32 processor_count();
/// @brief Resolve an index in the immutable processor registry.
/// @param type Firmware type discriminator.
/// @return Computed registration for this operation.
Registration registration(u32 type);
const Parameter* parameters(u32& count, u32 type);
const Parameter* parameters(u32& count);
const char* owner(u32 type);
const char* owner();
/// Persistent bookkeeping for this instance.
struct State {
    i32 values[parameter_slots]; /**< Live values in declared slot order. */
    u32 type; /**< Registry index of the current processor. Zero selects stock EQ. */
};
State current();
State defaults(u32 type = 0);
void loaded_state(u32 project, const State& state);
State restore_state(u32 project);
/// Controller bindings for the current stock chooser.
struct Menu {
    i32 values[parameter_slots], /**< Live values in declared slot order. */
        bank[max_processors + 1][parameter_slots]; /**< Values retained while previewing other registrations. */
    /// Mapping between visible controls and stored positions.
    u8 shown[page_controls];
    u32 type, /**< Registry index of the current processor. Zero selects stock EQ. */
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

namespace opxy { namespace platform { namespace master_filter = master_processor; }}
