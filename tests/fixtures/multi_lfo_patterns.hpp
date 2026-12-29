#include <MultiLfoFrame.cpp>
#include <MultiLfoRecall.cpp>
// Stock GUI double. Most fixtures use one pattern per track.
namespace opxy { namespace platform { namespace multi_lfo {
PatternView testView = {nullptr, {}, {}, {1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1}};
bool testLoading, testLinked;
bool testGate = true, testPlaying = true;
bool playing() { return testPlaying; }
/// Another task sleeping until the state is free. A test may give it back here.
void (*testSleep)();
u32 testSleeps;
void sleepTick() { ++testSleeps; if (testSleep) testSleep(); }
u32 testMillis;
u32 displayMillis() { return testMillis; }
bool stepAllowed(u32, u32) { return testGate; }
u32 frameCount;
void sendFrame(const unsigned char* data, u32 bytes) {
    ++frameCount;
    receiveFrame(data, bytes);
}
unsigned char testPattern[tracks][0x53f4];
unsigned char testSecondPattern[tracks][0x53f4];
unsigned char* patternData(u32 t, u32 p) { return p == 1 ? testSecondPattern[t] : testPattern[t]; }
bool patternView(PatternView& out)
{
    out = testView;
    if (!testLinked) {
        for (u32 t = 0; t < tracks; ++t) out.selected[t] = out.current[t];
    }
    return !testLoading;
}
} } }
