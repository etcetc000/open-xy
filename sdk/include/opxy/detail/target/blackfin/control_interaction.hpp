#pragma once
#include <opxy/core/Types.hpp>

namespace opxy { namespace control_interaction { namespace detail {
static inline Event read_latest(u32 track) {
    return native_latest(track);
}
}}} // namespace opxy::control_interaction::detail
