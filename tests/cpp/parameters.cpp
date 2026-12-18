#include <opxy/parameters/NormalizedValue.hpp>

#include "../../sdk/platform/opxy-1.2.1/player/player_controls.hpp"
#include "require.hpp"

using namespace opxy;
using namespace opxy::parameters;
constexpr i32 kHigh = 0x7fffffff;
constexpr i32 kLow = -kHigh - 1;
static_assert(NormalizedValue{kLow}.toQ31() == 0 && NormalizedValue{kHigh}.toQ31() == kHigh);
static_assert(NormalizedValue{kHigh}.to00to99() == 99 && NormalizedValue{kHigh}.toPercent() == 100);
static_assert(NormalizedValue{0x40000000}.toPercent() == 50);
static_assert(NormalizedValue{0}.toChoice(0) == 0 && NormalizedValue{kHigh}.toChoice(1) == 0);
static_assert(NormalizedValue{kHigh}.toChoice(256) == 255);
static_assert(NormalizedValue{kHigh}.toChoice(257) == 0);
static_assert(NormalizedValue{0}.toRange(kLow, kHigh) == kLow);
static_assert(NormalizedValue{kHigh}.toRange(kLow, kHigh) == kHigh);
static_assert(NormalizedValue{0x40000000}.toRange(0, 1) == 1);
static_assert(NormalizedValue{0x3fffffff}.toRange(0, 1) == 0);
static_assert(NormalizedValue{0x40000000}.toRange(1, 0) == 0);

int main()
{
    const i32 detents[] = {kLow, -2, -1, 0, 1, 2, kHigh};
    for (u32 count = 0; count <= 256; ++count) {
        for (u32 i = 0; i <= count; ++i) {
            const i64 edge = count ? ((32768 * i + count - 1) / count) * 65536LL : 0;
            for (i64 word = edge - 1; word <= edge + 1 && word <= kHigh; ++word) {
                const auto value = static_cast<i32>(word);
                const auto expected =
                    count < 2 ? 0u : (value < 0 ? 0u : (value >> 16) * count / 32768);
                OPXY_REQUIRE(NormalizedValue{value}.toChoice(count) == expected);
                for (i32 turn : detents) {
                    OPXY_REQUIRE(EnumStepper::turn(value, count, turn) ==
                                 platform::player_enum_turn(value, count, turn));
                }
            }
        }
    }
    for (i64 word = 0; word <= kHigh; word += 65537) {
        const NormalizedValue value{static_cast<i32>(word)};
        OPXY_REQUIRE(value.toRange(kLow, kHigh) ==
                     kLow + (word * 4294967295LL + kHigh / 2) / kHigh);
        OPXY_REQUIRE(value.toPercent() == (((word >> 10) * 100 + (1 << 20)) >> 21));
        OPXY_REQUIRE(value.to00to99() == ((word >> 8) * 100 >> 23));
    }
    return 0;
}
