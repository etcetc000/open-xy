/// @file

// Stock's mixer (mixer_hooks.s, and track_call.s with a track stage), service mixer: four sites shared by the per-key sends
// (DrumSend.cpp, service drum_sends) and Sample Studio's player (SampleStudioAudio.cpp,
// service sample_studio). A build with only one of them resolves the other's entry points to
// kit_absent, which does nothing (tooling/native.py service_fallbacks). Audio role only.
#include <opxy/types.hpp>

/// Local name for `__INT32_TYPE__` in summing rendered voices.
using opxy::i32;
/// Local name for `__UINT32_TYPE__` in summing rendered voices.
using opxy::u32;

extern "C" {
void sdk_mixer_begin() __asm__("sdk_mixer_begin");
void sdk_mixer_voice(const unsigned char* voice, u32 track) __asm__("sdk_mixer_voice");
void sdk_mixer_gain(u32 track, i32 gain, i32 step) __asm__("sdk_mixer_gain");
void sdk_mixer_own(u32 track, i32 level, const unsigned char* frame) __asm__("sdk_mixer_own");
u32 sdk_mixer_kept(u32 track, i32 level) __asm__("sdk_mixer_kept");
/// @brief Nonzero while nothing loaded mixes (runtime/MachineTables.cpp): mixer_hooks.s passes over its sites then.
/// @return The word's address.
extern u32 sdk_mixer_bypass __asm__("sdk_mixer_bypass");
/// @brief The per-key sends.
void sdk_drum_send_begin() __asm__("sdk_drum_send_begin");
void sdk_drum_send_voice(const unsigned char* voice, u32 track) __asm__("sdk_drum_send_voice");
void sdk_drum_send_gain(u32 track, i32 gain, i32 step) __asm__("sdk_drum_send_gain");
void sdk_drum_send_own_mix(u32 track, i32 level, const unsigned char* frame) __asm__("sdk_drum_send_own_mix");
u32 sdk_drum_send_kept(u32 track) __asm__("sdk_drum_send_kept");
/// @brief Sample Studio's player: silences the voices of the track the studio has open.
void sdk_studio_mixer_begin() __asm__("sdk_studio_mixer_begin");
void sdk_studio_voice(i32* out, u32 track) __asm__("sdk_studio_voice");
void sdk_studio_gain(u32 track, i32 gain) __asm__("sdk_studio_gain");
void sdk_studio_level(u32 track, i32 level) __asm__("sdk_studio_level");
}

namespace {
/// The voice just rendered, as the loop adds it into the track's sum (8d51c7b2).
i32* const kVoiceOutput = reinterpret_cast<i32*>(0x11b01548);
}

/// @brief 8d510bea: a track's voice loop is about to run.
void sdk_mixer_begin() {
    sdk_studio_mixer_begin();
    sdk_drum_send_begin();
}
/// @brief 8d51c7b2: before stock adds voice (its rendered block at 0x11b01548) into the sum of track.
/// @param voice Currently assigned voice instance.
/// @param track Zero-based stock track index.
void sdk_mixer_voice(const unsigned char* voice, u32 track) {
    sdk_studio_voice(kVoiceOutput, track);
    sdk_drum_send_voice(voice, track);
}
/// @brief 8d510ea8: stock has just scaled the sum of track by the track's gain.
/// @param track Zero-based stock track index.
/// @param gain Level multiplier in the current processing format.
/// @param step Position within the current pattern.
void sdk_mixer_gain(u32 track, i32 gain, i32 step) {
    sdk_studio_gain(track, gain);
    sdk_drum_send_gain(track, gain, step);
}
/// @brief 8d511116: stock's send loops for track are done and its dry loop is next.
/// @param track Zero-based stock track index.
/// @param level Amplitude in the current processing format.
/// @param frame Display or processing frame owned by the caller.
void sdk_mixer_own(u32 track, i32 level, const unsigned char* frame) {
    sdk_studio_level(track, level);
    sdk_drum_send_own_mix(track, level, frame);
}
/// @brief sdk_track_mix (track_hooks.s, block_trims) is about to mix track in place of stock's loops, which
///     would pass by 8d511088, 8d5110ca and 8d511116 (sdk_mixer_own).
/// @param track Zero-based stock track index.
/// @param level Amplitude in the current processing format.
/// @return Nonzero when a key of the track sends its own amount in this block: stock's send and dry loops must run,
///     and sdk_mixer_own with them. Otherwise both users have what sdk_mixer_own would have given them. Zero while
///     nothing mixes: sdk_mixer_begin doesn't run then, so the last block's sends would answer for this one.
u32 sdk_mixer_kept(u32 track, i32 level) {
    if (sdk_mixer_bypass) {
        return 0;
    }
    if (sdk_drum_send_kept(track)) {
        return 1;
    }
    sdk_studio_level(track, level);
    return 0;
}
