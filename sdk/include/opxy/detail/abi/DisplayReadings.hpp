/// @file
#pragma once
#include <opxy/core/Types.hpp>

// Exported C names use the opxy_ prefix recognized by the SDK boundary checker.

/// @brief Read the project's displayed tempo on the GUI processor.
/// @return Tenths of a beat per minute, or zero without a project tempo.
// NOLINTNEXTLINE(readability-identifier-naming)
extern "C" opxy::u32 opxy_display_tempo();

/// @brief Read the two meter words that stock shows on one send page.
/// @param track Firmware track index of the send.
/// @param input Destination for the send input in signed Q31.
/// @param output Destination for the return in signed Q31.
/// @return True if both words were supplied.
// NOLINTNEXTLINE(readability-identifier-naming)
extern "C" bool opxy_display_send_levels(opxy::u32 track, opxy::i32* input, opxy::i32* output);
