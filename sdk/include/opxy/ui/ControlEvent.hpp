/// @file
#pragma once
#include <opxy/core/Attributes.hpp>
#include <opxy/core/Types.hpp>

namespace opxy {
namespace control_interaction {
// A snapshot of the last physical interaction for this track. Serial zero is
// an available idle baseline. Reads do not consume events or reset serials.
/// Physical gesture with a snapshot of its mapped control.
struct Event {
    u32 available,       ///< Whether a knob event has been observed.
        serial,          ///< Wrapping event counter, compared for inequality.
        track,           ///< Track identity for this callback, independent of the selected page.
        physical_knob,   ///< Physical encoder index before slot remapping.
        parameter_index; ///< Parameter selected at the time of the interaction.
    /// Stored control position at the time of the gesture.
    i32 normalized_value_at_event;
};
} // namespace control_interaction
} // namespace opxy
