#pragma once
#include <opxy/sampling/SampleOverview.hpp>
#include <opxy/synth/synth.hpp>
#include <opxy/testing/control_interaction.hpp>
#include <opxy/testing/device_identity.hpp>
#include <opxy/testing/tone.hpp>
#include <opxy/track_control/track_control.hpp>

// Serialized host fixtures. Values are copied so the caller can release the inputs immediately.
namespace opxy {
namespace testing {
struct DisplayState {
    draw::SampleOverview sample;
    draw::ShiftRow shifts[control::all_tracks];
    i32 words[control::display_words];
    u32 copies[control::all_tracks];
};
inline DisplayState& displayState()
{
    static DisplayState state{};
    return state;
}
inline void setSampleOverview(const draw::SampleOverview& sample)
{
    displayState().sample = sample;
}
inline void setSynthShiftRow(u32 track, const draw::ShiftRow& row)
{
    if (track < control::all_tracks) {
        displayState().shifts[track] = row;
    }
}
inline void setTrackControlDisplay(u32 index, i32 word)
{
    if (index < control::display_words) {
        displayState().words[index] = word;
    }
}
inline void setTrackCopies(u32 track, u32 copies)
{
    if (track < control::all_tracks) {
        displayState().copies[track] = copies;
    }
}
} // namespace testing
} // namespace opxy
