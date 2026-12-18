#pragma once
#include <opxy/core/Types.hpp>

namespace opxy {
// Stock delay's note lengths, in sixteenths of a quarter note, by control >> 28:
// 1/32, 1/32 dotted, 1/16, 1/16 dotted, 1/8, 1/8 dotted, 1/4 and 1/2.
const u32 division_sixteenths[8] = {2, 3, 4, 6, 8, 12, 16, 32};
inline u32 division(i32 control)
{
    return control < 0 ? 0 : static_cast<u32>(control) >> 28;
}
} // namespace opxy
