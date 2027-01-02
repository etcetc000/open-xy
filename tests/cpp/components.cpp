#include <opxy/testing/ScreenRecorder.hpp>
#include <opxy/ui/LevelMeter.hpp>
#include <opxy/ui/PageHeader.hpp>
#include <opxy/ui/NoteTracker.hpp>
#include <opxy/ui/Waveform.hpp>
#include <opxy/ui/Affine.hpp>
#include <opxy/ui/Drawing.hpp>
#include <opxy/ui/Easing.hpp>

#include "require.hpp"

namespace {
using namespace opxy;
using namespace opxy::draw;
using namespace opxy::ui::affine;

constexpr i32 kMin = -2147483647 - 1;
static_assert(row(kMin, kMin, kMin, kMin, 0) == 2147483647);
static_assert(row(-1, 1, 0, 0, 0) == -1);
static_assert(row(-1, 1, 1, 1, 0) == 0);
static_assert(ui::easing::remaining(0) == 65536);
static_assert(ui::easing::remaining(154) == 0);
static_assert(ui::easing::remaining(0xffffffffu) == 0);

using Display = AffineCountedFrame<1, 4, 1, 0, 1>;
struct State {
    SampleOverview sample;
    OutputLevels levels;
};

void render(State& state, bool reverse, Display& frame)
{
    state.sample.reverse = reverse;
    const auto meter = ui::LevelMeter::read(state.levels);
    const auto map = compose(translate(2 * unit, unit), scale(4 * unit, meter.left));
    affine(frame, 0, map);
    ui::Waveform::outline(frame.paths[0], state.sample);
}

void goldenFrames()
{
    char buffer[512];
    testing::ScreenRecorder recorder(buffer);
    State state{};
    state.sample.generation = 7;
    state.sample.assigned = state.sample.loaded = state.sample.frames = 1;
    state.sample.low[3] = -32768;
    state.sample.high[4] = 16384;
    state.sample.low[94] = -8192;
    state.sample.high[95] = 32767;
    state.levels = {1, 0x40000000, 2147483647, -1};
    const auto meter = ui::LevelMeter::read(state.levels);
    OPXY_REQUIRE(meter.left == 512 && meter.right == 1024 && meter.input == 0);
    Display frame{};
    OPXY_REQUIRE(recorder.render(render, state, false, frame));
    OPXY_REQUIRE(recorder.matches(
        R"({"nodes":[[4096,0,0,512,2048,1024,0,0]],"texts":[],"header":["","","",""],)"
        R"("paths":[[7,0,-512,1024,-1023,1024,256,0,1024]]})"));
    OPXY_REQUIRE(recorder.render(render, state, true, frame));
    OPXY_REQUIRE(recorder.matches(
        R"({"nodes":[[4096,0,0,512,2048,1024,0,0]],"texts":[],"header":["","","",""],)"
        R"("paths":[[2147483655,0,-1023,1024,-512,1024,1024,0,256]]})"));
    state.sample.loaded = 0;
    state.levels.available = 0;
    OPXY_REQUIRE(recorder.render(render, state, false, frame));
    OPXY_REQUIRE(frame.paths[0].count == 0 && frame.nodes[0].d == 0);
    OPXY_REQUIRE(!recorder.matches("") && !recorder.matches("{}"));
}
} // namespace

int main()
{
    goldenFrames();
    ui::NoteTracker tracker{};
    Input input{};
    OPXY_REQUIRE(!tracker.update(input).hold_started);
    input.held_notes = 1;
    OPXY_REQUIRE(tracker.update(input).hold_started);
    for (u32 t = 1; t <= 154; ++t) {
        OPXY_REQUIRE(draw::page_header_detail::remaining(t - 1) == ui::easing::remaining(t - 1));
        OPXY_REQUIRE(ui::easing::remaining(t) < ui::easing::remaining(t - 1));
    }
    return 0;
}
