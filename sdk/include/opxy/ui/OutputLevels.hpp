/// @file
#pragma once
#include <opxy/ui/EncoderActivity.hpp>
namespace opxy {
namespace draw {
// Stock's own level meters as a screen with outputLevels reads them each frame
// (docs/display.md#output-levels): the device's output, left and right, and the
// selected input, each the raw signed Q31 word stock's meters move by. Any curve
// that turns them into a meter's position belongs to the machine. available is 1
// when the host reports levels; every level reads 0 otherwise.
/// Latest independent Q31 meter readings captured by the host.
struct OutputLevels {
    /// True when the host supplied this snapshot.
    u32 available;
    i32 output_left,  ///< Latest signed Q31 meter word, without perceptual scaling.
        output_right, ///< Latest signed Q31 meter word, without perceptual scaling.
        input;        ///< Latest signed Q31 meter word, without perceptual scaling.
};
// The input the display would take otherwise, then the levels.
/// Frame input extended with the latest stock meter words.
template <class Base> struct WithOutputLevels : Base {
    /// Latest Q31 meter sample, valid when available is set.
    OutputLevels levels;
};
/// Basic display record extended with meter readings.
typedef WithOutputLevels<Input> LevelsInput;
static_assert(sizeof(LevelsInput) == sizeof(Input) + 16 &&
                  sizeof(WithOutputLevels<EncoderTelemetryInput>) ==
                      sizeof(EncoderTelemetryInput) + 16,
              "Output level drawing input layout");
} // namespace draw
} // namespace opxy
