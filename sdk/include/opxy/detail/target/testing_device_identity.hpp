#pragma once
#include <opxy/system/device_identity.hpp>

namespace opxy {
namespace testing {
static inline bool setDeviceIdentity(const u8* bytes)
{
#if defined(__bfin__)
    (void)bytes;
    return false;
#else
    detail::device_identity_detail::Preview& value = detail::device_identity_detail::preview();
    value.mode = bytes ? 1 : 2;
    for (u32 i = 0; i < device_identity_bytes; ++i) {
        value.bytes[i] = bytes ? bytes[i] : 0;
    }
    return true;
#endif
}
} // namespace testing
} // namespace opxy
