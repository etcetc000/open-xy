/// @file

// Stock OS 1.2.1 file access for track control's saved data
// (TrackControlProject.cpp), in a namespace of its own: the project companion
// (ProjectCompanion.cpp) keeps its own copy, and host tests build both in one unit.
#pragma once
#include "ProjectZip.hpp"

namespace kept_files { namespace {
/// Local name for `__UINT32_TYPE__` in project companion serialization.
using opxy::u32;
/// @brief Resolve stock for project companion serialization.
/// @param address Profile-specific location of the target.
/// @return Pointer into the storage used for project companion serialization.
using opxy::platform::stock;

/// Local name for `void` in project companion serialization.
typedef void File;
/// @brief Write a bounded range and propagate a short transfer.
/// @param data Storage valid for the current call.
/// @param size Extent of the supplied storage.
/// @param count Number of valid elements.
/// @param file Live file used by project companion serialization.
/// @return Whole elements transferred before EOF or an error.
u32 file_write(const void* data, u32 size, u32 count, File* file) {
    return stock<u32(const void*, u32, u32, File*)>(OPXY_STOCK(8fed0780))(data, size, count, file);
}
}}
