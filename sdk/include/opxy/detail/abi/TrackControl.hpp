/// @file

#pragma once
#include <opxy/core/Types.hpp>
#include <opxy/track_control/InstrumentScreen.hpp>
#include <opxy/track_control/GuardedEdits.hpp>
#include <opxy/track_control/PerformanceSources.hpp>
#include <opxy/track_control/PresetStorage.hpp>

/// @return Preset access for the current opted-in GUI callback.
opxy::track_control::PresetStorage sdk_control_presets();

/// @return Access to the current GUI callback's AUX controls for an opted-in adapter.
opxy::track_control::PerformanceSources sdk_control_performance();

/// @return A callback-scoped editor for an opted-in SDK 2 adapter.
opxy::track_control::GuardedEdits sdk_control_edits();

/// @brief Submit the callback pair for the current GUI tick from an opted-in adapter.
/// @param screen Borrowed for this call. The adapter copies the callbacks.
extern "C" void sdk_control_offer_screen(const opxy::track_control::InstrumentScreen& screen);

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
extern "C" opxy::u32 sdk_control_project_name(char* out, opxy::u32 capacity);
/// @brief Whether control_load is being given another project's data, by a copy of it.
/// @return 0 when not, else this copy's number.
extern "C" opxy::u32 sdk_control_project_copied();
