/// @file
#pragma once
#include <opxy/core/Types.hpp>

// Exported C names use the opxy_ prefix recognized by the SDK boundary checker.

/// @brief Read the project's displayed tempo on the GUI processor.
/// @return Tenths of a beat per minute, or zero without a project tempo.
// NOLINTNEXTLINE(readability-identifier-naming)
extern "C" opxy::u32 opxy_display_tempo();
