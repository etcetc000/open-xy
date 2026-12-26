/// @file

// The track stage runtime (TrackStage.hpp), called from the shared track call
// handler (track_call.s) once per block for each instrument track, after stock's
// voice loop. Linked only in a build with a synth that declares a track stage.
#include "TrackStage.hpp"
#include "Stock.hpp"

namespace stage = opxy::platform::track_stage;
/// Local name for `__INT32_TYPE__` in post-voice track processing.
using opxy::i32;
/// Local name for `__UINT32_TYPE__` in post-voice track processing.
using opxy::u32;

extern "C" {
u32 sdk_track_stage(u32 track, i32* sum, u32 voices) __asm__("sdk_track_stage");
}

namespace {
/// Fixed storage for tracks in post-voice track processing.
stage::Track tracks[stage::kTracks];
/// The engine each instrument track holds on the audio side (LfoStock.cpp audio_engine).
const u32 kAudioEngines = 0x11b01d48;
}

/// @brief After stock's voice loop rendered voices voices of track into its sum; returns the count the
///     engine continues with.
/// @param track Zero-based stock track index.
/// @param sum Borrowed sum for this call.
/// @param voices Number of simultaneous notes contributing to the block.
/// @return Value of `voices` on completion.
u32 sdk_track_stage(u32 track, i32* sum, u32 voices) {
    if (track >= stage::kTracks) return voices;
    return stage::block(tracks[track], sdk_track_stages, sdk_track_stage_count, track,
                        opxy::platform::word(kAudioEngines + track * 4), sum, stage::words(track), voices);
}

void sdk_track_stages_changed() { stage::look_again(tracks, stage::kTracks); }
