#pragma once
#include <opxy/core/Types.hpp>

namespace opxy {
namespace detail {
// On the host (tests) and in the browser preview, which have no note players: 0 for every voice,
// unless a test supplies its own source.
namespace tone_detail {
typedef i32 (*Source)(u32 owner);
inline Source& preview_source()
{
    static Source source = nullptr;
    return source;
}
} // namespace tone_detail
inline i32 tone_offset(u32 owner)
{
    return tone_detail::preview_source() ? tone_detail::preview_source()(owner) : 0;
}
} // namespace detail
} // namespace opxy
