#pragma once
#include <opxy/audio.hpp>

namespace probeinline {
struct Voice { opxy::u32 phase; };
// State shared by every voice; empty when voices share nothing.
struct Shared {};
}
