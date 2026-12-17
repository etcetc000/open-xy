#pragma once
#include <opxy/core/Types.hpp>

namespace opxy { namespace detail {
namespace device_identity_detail {
// mode 0: preview_device_identity; 1: bytes; 2: unknown.
struct Preview { u8 bytes[device_identity_bytes]; u32 mode; };
inline Preview& preview() {
    static Preview value = {};
    return value;
}
}
static inline bool device_identity(u8* output, u32 size) {
    const device_identity_detail::Preview& value = device_identity_detail::preview();
    if (value.mode == 2) return false;
    const u8* bytes = value.mode ? value.bytes : preview_device_identity;
    for (u32 i = 0; i < size && i < device_identity_bytes; ++i) output[i] = bytes[i];
    return true;
}
}} // namespace opxy::detail
