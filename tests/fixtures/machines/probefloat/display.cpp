#include "display.h"
#include <opxy/rom_float.hpp>

namespace probefloat {
inline void display_reset(DisplayState& state) { state.frames = 0; }

// A dot that swings on a sine, as far as Swing says, and one whose height follows the level
// in decibels, with the level's percentage as text: float operations and the maths functions.
inline void display(DisplayState& state, const opxy::draw::Input& input, Frame& frame) {
    using namespace opxy::draw;
    ++state.frames;
    const float level = static_cast<float>(input.parameters[0]) / 2147483648.0f;
    const float swing = static_cast<float>(input.parameters[1]) / 2147483648.0f;
    const float angle = static_cast<float>(state.frames % 126u) * 0.05f;
    const float x = 320.0f + 200.0f * swing * sinf(angle);
    const float decibels = 20.0f * log10f(level * 0.999f + 0.001f);
    const float height = 60.0f + sqrtf(-decibels) * 12.0f + logf(1.0f + level);
    place(frame, 0, static_cast<opxy::i32>(x) * unit, 120 * unit, unit, 1, fill_and_stroke);
    place(frame, 1, 560 * unit, static_cast<opxy::i32>(height) * unit, unit, 1, fill_and_stroke);
    char chars[text_capacity] = {};
    const opxy::u32 percent = static_cast<opxy::u32>(level * 100.0f + 0.5f);
    chars[0] = static_cast<char>('0' + percent / 100 % 10);
    chars[1] = static_cast<char>('0' + percent / 10 % 10);
    chars[2] = static_cast<char>('0' + percent % 10);
    text(frame, 0, 40 * unit, 70 * unit, unit, chars);
}
}
