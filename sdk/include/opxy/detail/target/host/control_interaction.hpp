#pragma once
#include <opxy/core/Types.hpp>

namespace opxy { namespace control_interaction { namespace detail {
static inline Event read_latest(u32 track) {
    return preview_bank().read(1,track);
}
}}} // namespace opxy::control_interaction::detail
