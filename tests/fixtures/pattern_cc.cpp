// Host test of the pattern_cc capability's pure part (pattern_cc.hpp): which
// messages it takes, which track and pattern each names, and when a pattern the
// track does not hold is ignored.
#include <cstdio>
#include <cstdlib>
#include "pattern_cc.hpp"

using namespace opxy;
namespace pc = opxy::platform::pattern_cc;

namespace {
void require(bool ok, const char* message) {
    if (!ok) { std::fprintf(stderr, "%s\n", message); std::exit(1); }
}

pc::Request request(u32 number, u32 value, bool expected, const char* message) {
    pc::Request out = {0xffffffff, 0xffffffff};
    require(pc::request_for(number, value, out) == expected, message);
    return out;
}
}

int main() {
    require(pc::kFirstCc == 108 && pc::kTracks == 16 && pc::kPatterns == 16, "the range moved");
    // The ends of the range: 108 is track 1 and 123 is track 16.
    pc::Request first = request(108, 1, true, "CC 108 value 1");
    require(first.track == 0 && first.index == 0, "CC 108 value 1 is not track 1 pattern 1");
    pc::Request last = request(123, 16, true, "CC 123 value 16");
    require(last.track == 15 && last.index == 15, "CC 123 value 16 is not track 16 pattern 16");
    // A number outside the range takes nothing, and leaves the request alone.
    require(request(107, 5, false, "CC 107 was taken").index == 0xffffffff, "CC 107 wrote a request");
    require(request(124, 5, false, "CC 124 was taken").index == 0xffffffff, "CC 124 wrote a request");
    require(request(0, 5, false, "CC 0 was taken").index == 0xffffffff, "CC 0 wrote a request");
    // Value 0 does nothing, and a value above the 16 patterns takes nothing.
    request(108, 0, false, "value 0 was taken");
    request(120, 17, false, "value 17 was taken");
    request(120, 127, false, "value 127 was taken");
    // Every number of the range maps to its own track, in order.
    for (u32 track = 0; track < pc::kTracks; ++track) {
        pc::Request row = request(pc::kFirstCc + track, 1, true, "a track of the range was refused");
        require(row.track == track, "a CC number named the wrong track");
    }
    // Every value of the range maps to its own pattern, in order.
    for (u32 value = 1; value <= pc::kPatterns; ++value) {
        pc::Request row = request(112, value, true, "a value of the range was refused");
        require(row.index == value - 1, "a value named the wrong pattern");
    }
    // A pattern the track holds is pasted; one above its count is ignored.
    require(pc::holds(0, 1), "the first of one pattern was ignored");
    require(pc::holds(2, 3), "the last of three patterns was ignored");
    require(!pc::holds(3, 3), "a pattern above three was taken");
    require(!pc::holds(15, 3), "a pattern far above the count was taken");
    require(!pc::holds(0, 0), "a pattern on an empty track was taken");
    std::printf("ok\n");
    return 0;
}
