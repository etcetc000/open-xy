// The base's side of a tape machine (sdk/platform/opxy-1.2.1/tape/TapeHost.cpp) on this computer.
#include <cstdio>
#include <TapeHost.cpp>
#define CHECK(x) do { if (!(x)) { std::printf("line %d: %s\n", __LINE__, #x); return 1; } } while (0)

namespace {
int calls;
char block[4];
u32 lift;
u32 got[80];
i32 values[80];
u32 received;
extern const char number[1] = {0};
const TapeClient tape = {
    number, [](i32* l, i32*) { ++*l; }, [](i32*, i32* r) { ++*r; }, [](u32 id, i32 value) -> u32 { got[received] = id; values[received++] = value; return 1; },
    [](u32 track, i32*, u32) -> u32 { return track == 2 ? 9 : 0; }, [](u32, i32*, const unsigned char*) { ++calls; },
    []() -> void* { return block; }, []() -> const opxy::platform::telemetry::Owner* { return nullptr; },
    [](u32) { ++calls; }, []() -> u32 { lift = 0; return 0; }, [](u32, u32) -> u32 { return lift; },
    [](u32) -> u32 { return lift; }, []() { ++calls; }};
}

int main() {
    i32 l = 0, r = 0;
    // None: stock's behaviour everywhere.
    sdkTapeSource(&l, &r); sdkTapeMaster(&l, &r); sdkTapeHost(12); sdkTapeLiftTick();
    CHECK(l == 0 && r == 0 && sdkTapeNumber() == 0);
    // Its messages wait for it: none reaches stock's setter, which would store them over the master's state.
    CHECK(sdkTapeReceive(3, 0) == 0 && sdkTapeReceive(160, 0) == 0 && sdkTapeReceive(223, 0) == 0);
    CHECK(sdkTapeReceive(161, 7) == 1 && sdkTapeReceive(197, 4) == 1 && sdkTapeReceive(161, 7) == 1);
    CHECK(sdkTapeReceive(195, 1) == 1 && sdkTapeReceive(195, 2) == 1 && sdkTapeReceive(195, 1) == 1 && sdkTapeReceive(222, 9) == 1);
    CHECK(received == 0);
    CHECK(sdkTapeStagePlay(2, &l, 0) == 0 && tape_dry == nullptr && !sdkTapeOwner() && !sdkTapeLiftPaste(0, 0));
    sdkTapeLiftTrackCopy(1); CHECK(probe::copied == 1);
    CHECK(sdkTapeLiftTrackPaste(3) == 73 && probe::pasted == 1);
    sdkTapeAttach(nullptr); CHECK(client == nullptr);
    // A tape.
    sdkTapeAttach(&tape);
    sdkTapeSource(&l, &r); sdkTapeMaster(&l, &r);
    CHECK(l == 1 && r == 1 && sdkTapeNumber() != 0 && sdkTapeReceive(161, 8) == 1 && sdkTapeReceive(5, 0) == 0);
    {
        const u32 id[] = {161, 197, 195, 195, 195, 222, 161};   // in order, the repeat once, then the new one
        const i32 value[] = {7, 4, 1, 2, 1, 9, 8};
        CHECK(received == 7);
        for (u32 i = 0; i < 7; ++i) CHECK(got[i] == id[i] && values[i] == value[i]);
        CHECK(sdkTapeReceive(162, 0) == 1 && received == 8);   // handed over once
    }
    CHECK(sdkTapeStagePlay(2, &l, 0) == 9 && tape_dry == block);
    lift = 1;                                             // the newest copy is the lift: it pastes, 1 + its answer
    CHECK(sdkTapeLiftTrackPaste(3) == 0 && probe::pasted == 1 && sdkTapeLiftPaste(0, 0) == 1);
    sdkTapeLiftTrackCopy(1);                          // a track was copied since, so stock's paste runs again
    CHECK(probe::copied == 2 && sdkTapeLiftTrackPaste(3) == 73 && probe::pasted == 2);
    const TapeClient second = tape;                       // the first stays
    sdkTapeAttach(&second); CHECK(client == &tape);
    // More than it keeps: the first stay, the rest go, and still none is stock's.
    client = nullptr; received = 0;
    for (i32 i = 0; i < 70; ++i) CHECK(sdkTapeReceive(182, i) == 1);
    sdkTapeAttach(&tape);
    CHECK(sdkTapeReceive(161, 5) == 1 && received == 65 && values[0] == 0 && values[63] == 63 && values[64] == 5);
    std::puts("ok");
}
