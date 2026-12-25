// When the loader writes its log and status (LoadStatus.hpp "writes"), run by tests/test_loadable_writes.py.
#include <cstdio>
#include <opxy/types.hpp>

typedef opxy::u32 u32;
const u32 kTicksPerSecond = 3049;
#include "writes.inc"

#define CHECK(x) do { if (!(x)) { std::printf("line %d: %s\n", __LINE__, #x); return 1; } } while (0)

int main()
{
    // From a time shortly before the ticks wrap.
    const u32 start = 0u - 5 * kTicksPerSecond;
    u32 now = start, lines = 7;
    Writes w = {};
    CHECK(!w.due(now, false, lines));

    // A change every half second for 20 s: nothing between, one write 2 s after the last.
    for (u32 i = 0; i < 40; ++i) {
        ++lines;
        for (u32 end = now + kTicksPerSecond / 2; now != end; ++now) CHECK(!w.due(now, true, lines));
    }
    const u32 last = now - kTicksPerSecond / 2;
    while (!w.due(now, true, lines)) ++now;
    CHECK(now - last == kQuiet && !w.late(now));
    CHECK(w.due(now + 1, true, lines));  // given up for a load that changed nothing: due again at once
    CHECK(!w.due(++now, false, lines));  // written

    // Changes that never stop: written kLongest after the first, and the next as long after that.
    for (u32 round = 0; round < 2; ++round) {
        const u32 first = now;
        while (!w.due(now, true, ++lines)) ++now;
        CHECK(now - first == kLongest && w.late(now));
        CHECK(!w.due(++now, false, lines));
    }

    // Long idle, then one change: it waits kQuiet, not since the last one.
    now += 10 * kLongest;
    CHECK(!w.due(now, false, lines) && !w.due(now, true, lines));
    CHECK(!w.due(now + kQuiet - 1, true, lines) && w.due(now + kQuiet, true, lines));
    std::puts("ok");
}
