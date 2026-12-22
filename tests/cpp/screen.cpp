#include <opxy/testing/ScreenRecorder.hpp>

#include "require.hpp"

using namespace opxy;
using namespace opxy::draw;

int main()
{
    char bytes[1024];
    char small[16];
    testing::ScreenRecorder recording(bytes);
    testing::ScreenRecorder tiny(small);
    static_assert(sizeof(Path<0>) == sizeof(u32));
    OPXY_REQUIRE(recording.capture(Frame<0, 0, 1, 0, 1>{}));
    Frame<0, 1, 1, 1, 1> basic{};
    basic.nodes[0].x = -2147483647 - 1;
    basic.texts[0].chars[0] = '"';
    basic.texts[0].chars[1] = '\\';
    basic.texts[0].chars[2] = '\n';
    OPXY_REQUIRE(!tiny.capture(basic) && tiny.json()[0] == 0);
    OPXY_REQUIRE(recording.capture(basic));
    const char expected[] =
        "{\"nodes\":[[-2147483648,0,0,0,0,0,0]],\"texts\":[[0,0,0,\"\\\"\\\\\\u000a\"]],"
        "\"header\":[\"\",\"\",\"\",\"\"],\"paths\":[]}";
    for (unsigned i = 0; i < sizeof expected; ++i) {
        OPXY_REQUIRE(bytes[i] == expected[i]);
    }
    for (char& c : basic.header[0]) {
        c = 'x';
    }
    OPXY_REQUIRE(!recording.capture(basic) && !bytes[0]);
    AffineCountedFrame<1, 4, 1, 0, 1> counted{};
    counted.paths[0].count = 5;
    OPXY_REQUIRE(!recording.capture(counted));
    counted.paths[0].count = 1;
    OPXY_REQUIRE(recording.capture(counted));
    AffineQuadraticFrame<1, 4, 1, 0, 1> quadratic{};
    quadratic.paths[0].count = 1;
    quadratic.paths[0].commands[0].kind = move_to;
    OPXY_REQUIRE(recording.capture(quadratic));
    GlyphFrame<AffineFrame<0, 1, 2, 0, 1>, 1, 1, 0> glyph{};
    OPXY_REQUIRE(recording.capture(glyph));
    return 0;
}
