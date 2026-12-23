/// @file
#pragma once
#include <opxy/core/Types.hpp>

namespace opxy {
namespace extensions {
// Key numbers as stock reports them in queued controls.
namespace keys {
/// Stock key code for metronome in controller events.
const u32 metronome = static_cast<u32>(hardware::Key::Metronome);
/// Stock key code for m1 in controller events (m1 + 0..3: M1-M4).
const u32 m1 = static_cast<u32>(hardware::Key::M1);
/// Stock key code for record in controller events.
const u32 record = static_cast<u32>(hardware::Key::Record);
/// Stock key code for stop in controller events.
const u32 stop = static_cast<u32>(hardware::Key::Stop);
/// Stock key code for minus in controller events.
const u32 minus = static_cast<u32>(hardware::Key::Minus);
/// Stock key code for plus in controller events.
const u32 plus = static_cast<u32>(hardware::Key::Plus);
/// Stock key code for none in controller events.
const u32 none = static_cast<u32>(hardware::Key::None);
} // namespace keys
} // namespace extensions
} // namespace opxy
namespace opxy {
namespace studio {
// Library key codes (press, release).
/// Stock key code for m1 in controller events.
const u32 key_m1 = static_cast<u32>(hardware::Key::M1);
/// Stock key code for m2 in controller events.
const u32 key_m2 = static_cast<u32>(hardware::Key::M2);
/// Stock key code for m3 in controller events.
const u32 key_m3 = static_cast<u32>(hardware::Key::M3);
/// Stock key code for m4 in controller events.
const u32 key_m4 = static_cast<u32>(hardware::Key::M4);
/// Stock key code for click0 in controller events.
const u32 key_click0 = static_cast<u32>(hardware::Key::ClickDarkGray);
/// Stock key code for click3 in controller events.
const u32 key_click3 = static_cast<u32>(hardware::Key::ClickWhite);
/// Stock key code for sample in controller events.
const u32 key_sample = static_cast<u32>(hardware::Key::Sample);
} // namespace studio
} // namespace opxy
