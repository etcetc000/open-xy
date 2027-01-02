/// @file
/// @brief Stable local variation for a machine with the deviceSeed resource.
#pragma once
#include <opxy/core/Types.hpp>
#if defined(OPXY_DEVICE_SEED)
#include <opxy/detail/abi/DeviceIdentity.hpp>
#include <opxy/detail/target/DeviceIdentity.hpp>

namespace opxy {
/// @brief Read the same local variation seed on each boot.
/// @param seed Receives a 32-bit value, including zero, on success.
/// @return False before the device identifier is available. Leaves seed unchanged.
/// @note Safe in any callback. Cache a successful result. Never save or transmit it.
static inline bool deviceSeed(u32& seed)
{
    u8 bytes[device_identity_bytes];
    if (!detail::device_identity(bytes, device_identity_bytes)) {
        return false;
    }
    constexpr u32 kOffsetBasis = 2166136261u;
    constexpr u32 kPrime = 16777619u;
    u32 hash = kOffsetBasis;
    for (const u8 byte : bytes) {
        hash = (hash ^ byte) * kPrime;
    }
    seed = hash;
    return true;
}
} // namespace opxy
#endif
