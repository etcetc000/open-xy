#pragma once
#include <opxy/core/Types.hpp>
#include <opxy/core/attributes.hpp>

namespace opxy { namespace control_interaction {
// A snapshot of the last physical interaction for this track. Serial zero is
// an available idle baseline. Reads do not consume events or reset serials.
struct Event {
    u32 available,serial,track,physical_knob,parameter_index;
    i32 normalized_value_at_event;
};
}}
#include <opxy/detail/abi/control_interaction.hpp>
#include <opxy/detail/target/control_interaction.hpp>
namespace opxy { namespace control_interaction {
static_assert(sizeof(Event)==24,"Control interaction event layout");
static inline Event latest(u32 track) { return detail::read_latest(track); }
}} // namespace opxy::control_interaction
