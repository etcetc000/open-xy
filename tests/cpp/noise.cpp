#include <opxy/dsp/Noise.hpp>
#include <opxy/math/Exp.hpp>
#include <opxy/math/Oscillator.hpp>

#include "require.hpp"

using namespace opxy;
using namespace opxy::dsp;

static_assert(__is_trivially_copyable(XorShift32) && __is_trivially_copyable(Lcg32));
static_assert(sizeof(WhiteNoise) == sizeof(u32));
static_assert(raw(0xffffffffu) == -1 && raw(0x80000000u) == -2147483647 - 1);
static_assert(signedHigh16(0x80000000u) == -32768 && signedHigh16(0x7fffffffu) == 32767);
static_assert(highQ15Offset(0) == -16384 && highQ15Offset(0xffffffffu) == 16383);

int main()
{
    XorShift32 x{1};
    const u32 expected[] = {270369, 67634689, 2647435461u, 307599695, 2398689233u};
    WhiteNoise white{};
    for (u32 word : expected) {
        OPXY_REQUIRE(x.nextU32() == word && white.nextQ31() == raw(word));
    }
    XorShift32 zero{};
    OPXY_REQUIRE(zero.nextQ31() == 0 && zero.nextQ15() == 0);
    Lcg32 lcg{};
    OPXY_REQUIRE(lcg.nextU32() == 1013904223 && lcg.nextU32() == 1196435762);
    OPXY_REQUIRE(lcg.nextU32() == 3519870697u);
    OPXY_REQUIRE(math::exp2Q16(-2147483647 - 1) == 1 && math::exp2Q16(2147483647) == 0xffffffffu);
    OPXY_REQUIRE(math::exp2Q16(0) == 65536 && math::exp2Q16(-65536) == 32768);
    OPXY_REQUIRE(!math::sinQ31(0) && !math::sinQ31(0x80000000u));
    OPXY_REQUIRE(math::sinQ31(0x40000000u) == 2147483647);
    OPXY_REQUIRE(math::sinQ15(0xc0000000u) == -32767);
    OPXY_REQUIRE(math::sinParabolicQ15(0x40000000u) == 32767);
    OPXY_REQUIRE(!math::sinParabolicQ31(0) && !math::sinParabolicQ31(0x80000000u));
    return 0;
}
