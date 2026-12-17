#pragma once
#include <opxy/types.hpp>

namespace opxy { namespace platform { namespace registry {
// A stock string: inline characters while capacity < 16, else a heap pointer.
struct StockString {
    u32 zero;
    char text[16];  // or, from the first byte, the heap pointer
    u32 length;
    u32 capacity;
};
static_assert(sizeof(StockString) == 28, "Stock string layout");
}}}
