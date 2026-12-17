#pragma once
#include <opxy/core/Types.hpp>

extern "C" bool opxy_device_identity(opxy::u8* output, opxy::u32 size);
namespace opxy {
namespace detail {
static inline bool device_identity(u8* output, u32 size)
{
    return opxy_device_identity(output, size);
}
} // namespace detail
} // namespace opxy
