/// @file

#pragma once
#include <opxy/core/Types.hpp>

namespace opxy {
/// Extent of device identity in bytes.
const u32 device_identity_bytes = 18;
/// The identity the browser preview and host builds give: 0xa0, 0xa1, ... 0xb1.
const u8 preview_device_identity[device_identity_bytes] = {0xa0, 0xa1, 0xa2, 0xa3, 0xa4, 0xa5,
                                                           0xa6, 0xa7, 0xa8, 0xa9, 0xaa, 0xab,
                                                           0xac, 0xad, 0xae, 0xaf, 0xb0, 0xb1};
} // namespace opxy
