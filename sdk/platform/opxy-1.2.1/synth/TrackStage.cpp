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
u32 sdk_track_stage(u32 track, i32* sum, u32 voices, const unsigned char* frame) __asm__("sdk_track_stage");
/// @brief A tape machine's playback into a track before its stage (tape/TapeHost.cpp; kit_absent in a build without it).
/// @param track The instrument track.
/// @param sum Its sum, 64 stereo frames.
/// @param engine The engine on it.
/// @return The tape machine's number when it played, else 0.
u32 sdk_tape_stage_play(u32 track, i32* sum, u32 engine) __asm__("sdk_tape_stage_play");
/// @brief That track's sum after its stage, for a take.
/// @param track The instrument track.
/// @param sum Its sum, 64 stereo frames.
/// @param frame The caller's mixer frame.
void sdk_tape_stage_track(u32 track, i32* sum, const unsigned char* frame) __asm__("sdk_tape_stage_track");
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
/// @param frame The caller's mixer frame.
/// @return Value of `voices` on completion.
u32 sdk_track_stage(u32 track, i32* sum, u32 voices, const unsigned char* frame) {
    if (track >= stage::kTracks) return voices;
    const u32 engine = opxy::platform::word(kAudioEngines + track * 4);
    // The tape first, on its own track, so the stage's silence check (stage::block) hears it.
    // A newly selected Tape can still have the previous voice ID. Run
    // Tape's always-awake stage in that case so the mixer counts its audio.
    const u32 tape = sdk_tape_stage_play(track, sum, engine);
    const u32 count = stage::block(tracks[track], sdk_track_stages, sdk_track_stage_count, track, tape ? tape : engine, sum,
                                   stage::words(track), voices);
    sdk_tape_stage_track(track, sum, frame);
    return count;
}

void sdk_track_stages_changed() { stage::look_again(tracks, stage::kTracks); }
