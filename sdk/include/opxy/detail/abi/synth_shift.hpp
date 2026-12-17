#pragma once
#include <opxy/core/Types.hpp>

namespace opxy {
namespace draw {
struct ShiftRow;
}
} // namespace opxy

extern "C" const opxy::draw::ShiftRow* opxy_synth_shift(opxy::u32 track);
