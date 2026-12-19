/// @file

#pragma once
#include <opxy/core/Types.hpp>

namespace opxy {
namespace draw {
struct ShiftRow;
}
} // namespace opxy

/// @brief Resolve opxy synth shift for the active synth control bank.
/// @param track Zero-based stock track index.
/// @return Pointer into the storage used for the active synth control bank.
extern "C" const opxy::draw::ShiftRow* opxy_synth_shift(opxy::u32 track);
