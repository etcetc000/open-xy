// The base's side of a tape machine (sdk/platform/opxy-1.2.1/tape/TapeHost.cpp) on this computer.
#include <cstdio>
#include <TapeHost.cpp>
#define CHECK(x) do { if (!(x)) { std::printf("line %d: %s\n", __LINE__, #x); return 1; } } while (0)

namespace {
int calls;
char block[4];
u32 lift;
extern const char number[1] = {0};
const TapeClient tape = {
    number, [](i32* l, i32*) { ++*l; }, [](i32*, i32* r) { ++*r; }, [](u32 id, i32) -> u32 { return id == 161; },
    [](u32 track, i32*, u32) -> u32 { return track == 2 ? 9 : 0; }, [](u32, i32*, const unsigned char*) { ++calls; },
    []() -> void* { return block; }, []() -> const opxy::platform::telemetry::Owner* { return nullptr; },
    [](u32) { ++calls; }, []() -> u32 { lift = 0; return 0; }, [](u32, u32) -> u32 { return lift; },
    [](u32) -> u32 { return lift; }, []() { ++calls; }};
}

int main() {
    i32 l = 0, r = 0;
    // None: stock's behaviour everywhere.
    sdk_tape_source(&l, &r); sdk_tape_master(&l, &r); sdk_tape_host(12); sdk_tape_lift_tick();
    CHECK(l == 0 && r == 0 && sdk_tape_number() == 0 && sdk_tape_receive(161, 0) == 0);
    CHECK(sdk_tape_stage_play(2, &l, 0) == 0 && tape_dry == nullptr && !sdk_tape_owner() && !sdk_tape_lift_paste(0, 0));
    sdk_tape_lift_track_copy(1); CHECK(probe::copied == 1);
    CHECK(sdk_tape_lift_track_paste(3) == 73 && probe::pasted == 1);
    sdk_tape_attach(nullptr); CHECK(client == nullptr);
    // A tape.
    sdk_tape_attach(&tape);
    sdk_tape_source(&l, &r); sdk_tape_master(&l, &r);
    CHECK(l == 1 && r == 1 && sdk_tape_number() != 0 && sdk_tape_receive(161, 0) == 1 && sdk_tape_receive(5, 0) == 0);
    CHECK(sdk_tape_stage_play(2, &l, 0) == 9 && tape_dry == block);
    lift = 1;                                             // the newest copy is the lift: it pastes, 1 + its answer
    CHECK(sdk_tape_lift_track_paste(3) == 0 && probe::pasted == 1 && sdk_tape_lift_paste(0, 0) == 1);
    sdk_tape_lift_track_copy(1);                          // a track was copied since, so stock's paste runs again
    CHECK(probe::copied == 2 && sdk_tape_lift_track_paste(3) == 73 && probe::pasted == 2);
    const TapeClient second = tape;                       // the first stays
    sdk_tape_attach(&second); CHECK(client == &tape);
    std::puts("ok");
}
