/// @file

#pragma once
#include <opxy/detail/abi/device_identity.hpp>

namespace opxy {
namespace detail {
namespace device_identity_detail {
/// Mode 0: preview_device_identity; 1: bytes; 2: unknown.
struct Preview {
    /// Size of the payload in bytes.
    u8 bytes[device_identity_bytes];
    /// Active encoding or dispatch policy.
    u32 mode;
};
/// @brief Resolve preview for publication of the boot identity.
/// @return Reference into the active publication of the boot identity state.
inline Preview& preview()
{
    static Preview value = {};
    return value;
}
} // namespace device_identity_detail
/// @brief Check the device identity condition for publication of the boot identity.
/// @param output Caller-owned destination.
/// @param size Extent of the supplied storage.
/// @return False if `value.mode == 2` or a subsequent check fails.
static inline bool device_identity(u8* output, u32 size)
{
    const device_identity_detail::Preview& value = device_identity_detail::preview();
    if (value.mode == 2) {
        return false;
    }
    const u8* bytes = value.mode ? value.bytes : preview_device_identity;
    for (u32 i = 0; i < size && i < device_identity_bytes; ++i) {
        output[i] = bytes[i];
    }
    return true;
}
} // namespace detail
} // namespace opxy
