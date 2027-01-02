// Defaults for machine tests. A test may still supply any of the legacy C hooks itself.
#include <opxy/testing/Doubles.hpp>
using namespace opxy;
extern "C" {
#ifndef OPXY_PROVIDES_opxy_display_send_levels
bool opxy_display_send_levels(u32 track, i32* input, i32* output)
{
    if (track < 14 || track > 15) return false;
    const auto& levels = testing::displayState().sends[track - 14];
    if (!levels.available) return false;
    *input = levels.input;
    *output = levels.output;
    return true;
}
#endif
#ifndef OPXY_PROVIDES_opxy_display_tempo
u32 opxy_display_tempo()
{
    return testing::displayState().bpmX10;
}
#endif
#ifndef OPXY_PROVIDES_opxy_sample_overview
const draw::SampleOverview* opxy_sample_overview()
{
    return &testing::displayState().sample;
}
#endif
#ifndef OPXY_PROVIDES_opxy_synth_shift
const draw::ShiftRow* opxy_synth_shift(u32 track)
{
    static const draw::ShiftRow empty{};
    return track < control::all_tracks ? &testing::displayState().shifts[track] : &empty;
}
#endif
#ifndef OPXY_PROVIDES_sdk_control_copies
u32 sdk_control_copies(u32 track)
{
    return track < control::all_tracks ? testing::displayState().copies[track] : 0;
}
#endif
#ifndef OPXY_PROVIDES_sdk_control_display
i32 sdk_control_display(u32 index)
{
    return index < control::display_words ? testing::displayState().words[index] : 0;
}
#endif
#ifndef OPXY_PROVIDES_sdk_control_project_name
u32 sdk_control_project_name(char* out, u32 capacity)
{
    if (out && capacity) {
        out[0] = 0;   // as while a project loads; a test that needs a name supplies this
    }
    return 0;
}
#endif
#ifndef OPXY_PROVIDES_sdk_control_project_copied
u32 sdk_control_project_copied()
{
    return 0;
}
#endif
}
