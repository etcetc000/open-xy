#pragma once
#include <opxy/core/Types.hpp>

namespace opxy {
namespace extensions {
// Key numbers as stock reports them in queued controls.
namespace keys {
const u32 metronome = 1, record = 50, minus = 53, plus = 54;
const u32 none = 256;
} // namespace keys
} // namespace extensions
} // namespace opxy
namespace opxy {
namespace studio {
// Library key codes (press, release).
const u32 key_m1 = 6, key_m2 = 7, key_m3 = 8, key_m4 = 9, key_click0 = 10, key_click3 = 13,
          key_sample = 23;
} // namespace studio
} // namespace opxy
