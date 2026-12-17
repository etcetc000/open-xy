#pragma once
#include <opxy/testing/device_identity.hpp>

namespace opxy {
static inline bool configure_preview_device_identity(const u8* bytes)
{
    return testing::setDeviceIdentity(bytes);
}
} // namespace opxy
