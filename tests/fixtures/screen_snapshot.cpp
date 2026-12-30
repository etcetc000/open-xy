#include <opxy/testing/ScreenRecorder.hpp>

#include "display.cpp"

#include <stdio.h>

int main()
{
    using namespace snapshot;
    DisplayState state{};
    display_reset(state);
    Frame frame{};
    opxy::draw::Input input{};
    input.track = 2;
    input.elapsed = 64;
    input.held_notes = 1;
    input.slots[3] = input.parameters[3] = 0x60000000;
    input.slots[4] = 0x40000000;
    for (unsigned i = 0; i < 4; ++i) {
        input.shown[i] = static_cast<opxy::u8>(i);
    }
    char output[16384];
    opxy::testing::ScreenRecorder recorder(output);
#ifdef OPXY_SDK_V2
    opxy::detail::abi::ScreenHistory history{};
    auto drawFrame = [&](DisplayState& s, const opxy::draw::Input& raw, Frame& f) {
        display(s, opxy::detail::abi::screen<opxy::SynthScreenInput, 0>(raw, history), f);
    };
#else
    auto drawFrame = display;
#endif
    if (!recorder.render(drawFrame, state, input, frame)) {
        return 1;
    }
    puts(recorder.json());
    input.reduced_motion = 1;
    input.shown[0] = 4;
    if (!recorder.render(drawFrame, state, input, frame)) {
        return 2;
    }
    puts(recorder.json());
    return 0;
}
