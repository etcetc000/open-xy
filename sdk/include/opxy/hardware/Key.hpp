#pragma once
#include <opxy/core/Types.hpp>

namespace opxy {
namespace extensions {
// Key numbers as stock reports them in queued controls.
namespace keys {
const u32 metronome = static_cast<u32>(hardware::Key::Metronome);
const u32 record = static_cast<u32>(hardware::Key::Record);
const u32 minus = static_cast<u32>(hardware::Key::Minus);
const u32 plus = static_cast<u32>(hardware::Key::Plus);
const u32 none = static_cast<u32>(hardware::Key::None);
} // namespace keys
} // namespace extensions
} // namespace opxy
namespace opxy {
namespace studio {
// Library key codes (press, release).
const u32 key_m1 = static_cast<u32>(hardware::Key::M1);
const u32 key_m2 = static_cast<u32>(hardware::Key::M2);
const u32 key_m3 = static_cast<u32>(hardware::Key::M3);
const u32 key_m4 = static_cast<u32>(hardware::Key::M4);
const u32 key_click0 = static_cast<u32>(hardware::Key::ClickDarkGray);
const u32 key_click3 = static_cast<u32>(hardware::Key::ClickWhite);
const u32 key_sample = static_cast<u32>(hardware::Key::Sample);
} // namespace studio
} // namespace opxy
