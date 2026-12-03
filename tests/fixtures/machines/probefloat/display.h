#pragma once
#include <opxy/draw.hpp>

namespace probefloat {
// Matches resources.display in definition.json: no paths, two nodes, one text slot.
using Frame = opxy::draw::Frame<0, 0, 2, 1, 2>;
struct DisplayState { opxy::u32 frames; };
}
