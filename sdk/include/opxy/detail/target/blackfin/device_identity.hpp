/// @file

#pragma once
#include <opxy/core/Types.hpp>

extern "C" bool opxy_device_identity(opxy::u8* output, opxy::u32 size);
namespace opxy {
namespace detail {
/// @brief Check the device identity condition for publication of the boot identity.
/// @param output Caller-owned destination.
/// @param size Extent of the supplied storage.
/// @return True when `opxy_device_identity(output, size)`.
static inline bool device_identity(u8* output, u32 size)
{
    return opxy_device_identity(output, size);
}
} // namespace detail
} // namespace opxy
