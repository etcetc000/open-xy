/// @file
/// @brief Floating point conversions are opt-in for host and preview tools.
#pragma once
namespace opxy::detail {
#if defined(__bfin__)
/// Whether host floating-point conversions are available.
constexpr bool kFloatParameters = false;
#else
/// Whether host floating-point conversions are available.
constexpr bool kFloatParameters = true;
#endif
} // namespace opxy::detail
