/// @file
#pragma once
#include <opxy/sampling/SampleOverview.hpp>
#include <opxy/synth/Synth.hpp>
#include <opxy/testing/ControlInteraction.hpp>
#include <opxy/testing/DeviceIdentity.hpp>
#include <opxy/testing/Tone.hpp>
#include <opxy/track_control/TrackControl.hpp>

// Serialized host fixtures. Values are copied so the caller can release the inputs immediately.
namespace opxy {
namespace testing {
/// Host-only backing storage for simulated display inputs.
struct DisplayState {
    /// Simulated GUI tempo in tenths of BPM, zero when unavailable.
    u32 bpmX10;
    /// Meter snapshots for FX I and FX II.
    draw::SendLevels sends[2];
    /// Source PCM borrowed from the current assignment.
    draw::SampleOverview sample;
    /// Simulated Shift row values for the test display.
    draw::ShiftRow shifts[control::all_tracks];
    /// Storage owned by the host and borrowed for this callback.
    i32 words[control::display_words];
    /// Number of simulated controller instances on this track.
    u32 copies[control::all_tracks];
};
/// @brief Access the current host test's backing storage.
/// @return Reference to the current host simulation state.
inline DisplayState& displayState()
{
    static DisplayState state{};
    return state;
}
/// @brief Supply sample metadata for the next host display test.
/// @param sample Borrowed PCM view.
inline void setSampleOverview(const draw::SampleOverview& sample)
{
    displayState().sample = sample;
}
/// @brief Supply Shift values for the simulated synth page.
/// @param track Track receiving this operation.
/// @param row Encoder bank to draw.
inline void setSynthShiftRow(u32 track, const draw::ShiftRow& row)
{
    if (track < control::all_tracks) {
        displayState().shifts[track] = row;
    }
}
/// @brief Publish controller words to a host display test.
/// @param index Zero-based position within the declared capacity.
/// @param word 32-bit value in the host representation.
inline void setTrackControlDisplay(u32 index, i32 word)
{
    if (index < control::display_words) {
        displayState().words[index] = word;
    }
}
/// @brief Simulate a layout with the specified number of controller copies.
/// @param track Track receiving this operation.
/// @param copies Simulated track occupancy.
inline void setTrackCopies(u32 track, u32 copies)
{
    if (track < control::all_tracks) {
        displayState().copies[track] = copies;
    }
}
} // namespace testing
} // namespace opxy
