/// @file

#pragma once
#include <opxy/core/Types.hpp>

/// @brief Count tracks currently hosting this control machine.
/// @param track Zero-based stock track index.
/// @return Number of tracks holding this controller.
extern "C" opxy::u32 sdk_control_copies(opxy::u32 track);
/// @brief Read a controller word published for the current display tick.
/// @param index Zero-based position in the selected table.
/// @return Published display word for the selected controller.
extern "C" opxy::i32 sdk_control_display(opxy::u32 index);
/// @brief Copy the open project's name. GUI side.
/// @param out Receives the name and a zero.
/// @param capacity Bytes in out.
/// @return Characters copied, 0 while a project loads.
extern "C" opxy::u32 sdk_control_project_name(char* out, opxy::u32 capacity)
    __asm__("sdk_control_project_name");
