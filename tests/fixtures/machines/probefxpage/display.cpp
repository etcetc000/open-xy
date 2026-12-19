#include "display.h"
namespace probefxpage {
inline void display_reset(DisplayState& state) { state.serial = 0; }
// A line whose height follows the send's audio word.
inline void display(DisplayState& state, const opxy::draw::AudioInput& input, Frame& frame) {
    using namespace opxy::draw;
    if (++state.serial == 0) ++state.serial;
    const opxy::i32 height = input.audio_count ? static_cast<opxy::i32>(input.audio_words[0]) >> 26 : 0;
    Frame::path_type& path = frame.paths[0];
    path.key = state.serial;
    path.points[0] = {0, 0};
    path.points[1] = {40 * unit, height * unit};
    affine(frame, 0, Matrix{1024, 0, 0, 1024, 0, 0});
    for (opxy::u32 i = 0; i < 4; ++i) header(frame, i, "");
}
}
