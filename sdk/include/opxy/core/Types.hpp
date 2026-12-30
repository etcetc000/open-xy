/// @file
#pragma once

namespace opxy {
// Compiler-provided widths avoid depending on a target C library.
/// Signed 32-bit word with the same width on host and device.
using i32 = __INT32_TYPE__;
/// Unsigned 32-bit word with the same width on host and device.
using u32 = __UINT32_TYPE__;
/// Unsigned 16-bit word with the same width on host and device.
using u16 = __UINT16_TYPE__;
/// Signed 16-bit word with the same width on host and device.
using i16 = __INT16_TYPE__;
/// Unsigned 8-bit word with the same width on host and device.
using u8 = __UINT8_TYPE__;
/// Signed 8-bit word with the same width on host and device.
using i8 = __INT8_TYPE__;
/// Signed 64-bit word with the same width on host and device.
using i64 = __INT64_TYPE__;
static_assert(sizeof(i32) == 4 && sizeof(u32) == 4, "32-bit audio words required");
} // namespace opxy
#include <opxy/hardware/Limits.hpp>
