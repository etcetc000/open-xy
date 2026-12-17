#pragma once
#include <opxy/types.hpp>

namespace probeinline {
struct Tables {
    static constexpr opxy::i32 kGain[4] = {0x10000000, 0x20000000, 0x30000000, 0x40000000};
};
using Lookup = opxy::i32 (*)(unsigned);
inline opxy::i32 lookup(unsigned index) { return Tables::kGain[index & 3u]; }
}
