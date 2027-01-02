/// @file
#pragma once
#include <opxy/core/Types.hpp>

/// @brief Read the project's displayed tempo on the GUI processor.
/// @return Tenths of a beat per minute, or zero without a project tempo.
extern "C" opxy::u32 opxy_display_tempo();
