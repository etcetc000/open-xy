#pragma once
#include <opxy/core/Types.hpp>

// The device identity (SDK 1.30): eighteen bytes that the OP-XY's boot
// information holds for this unit. A machine that includes this header must
// declare "deviceIdentity": 1 in definition.json's resources; only a firmware
// with such a machine links the SDK service that reads them. The bytes identify
// the unit, like a serial number: see docs/api.md#device-identity before
// using them, and never publish or transmit them.
//
// On the device the identity is unknown for a moment after boot: the GUI
// processor reads it, then sends it to the audio processor. Until then
// device_identity returns false. Once it returns true it returns the same bytes
// until the device restarts. It is safe to call from any callback, display code
// included. On the host (tests) and in the browser preview the identity is
// preview_device_identity below, from the first call.
namespace opxy {
const u32 device_identity_bytes = 18;
// The identity the browser preview and host builds give: 0xa0, 0xa1, ... 0xb1.
const u8 preview_device_identity[device_identity_bytes] = {
    0xa0, 0xa1, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7, 0xa8,
    0xa9, 0xaa, 0xab, 0xac, 0xad, 0xae, 0xaf, 0xb0, 0xb1};
}

#include <opxy/detail/target/device_identity.hpp>
namespace opxy {
// Copies the identity's first `size` bytes (all 18 for size 18 or more) to
// output and returns true; returns false, writing nothing, while it is unknown.
static inline bool device_identity(u8* output, u32 size) {
    return detail::device_identity(output, size);
}
} // namespace opxy
