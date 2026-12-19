/// @file

#pragma once
namespace opxy {
namespace detail {
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
constexpr bool kLittleEndian = true;
#else
/// Profile constant for little endian in endian.
constexpr bool kLittleEndian = false;
#endif
} // namespace detail
} // namespace opxy
