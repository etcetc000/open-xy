/// @file

// A synth's track stage (resources.trackStage, SDK 1.24; docs/machines/synth.md#track-stage):
// one state per instrument track holding the synth, processed once per block in
// place on the track's stereo voice sum, after stock's voice loop has added every
// voice into it and before the track's gain, meter and buses read it.
//
// Stock's mixer (8d510760) clears each track's sum (11903600, 64 interleaved
// stereo frames) and calls the track's voice loop (8d51c708) every block, for
// silent tracks too, then decides from the voice count the loop returns (and a
// follower of the sum's first word) whether the track still sounds: a track that
// rendered no voice and whose follower has fallen for two blocks skips its gain,
// meter and bus mixes. The shared track call handler (track_call.s) runs the loop
// and hands this runtime its count; the count it returns is what stock decides on.
// A stage still sounding after its voices end returns 1, so stock keeps mixing the
// tail. On every other track the count and the sum are stock's own.
#pragma once
#include <opxy/types.hpp>
#include "../runtime/StockSymbol.hpp"

namespace opxy { namespace platform { namespace track_stage {
/// The instrument tracks stock's mixer runs.
const u32 kTracks = 8;
/// A track's sum: 64 interleaved left/right frames.
const u32 kWords = 128;
/// The idle floor, as for idle sends: silence on a bus.
const i32 kFloor = 64;
/// The hold of a stage that never sleeps.
const u32 kUnbounded = 0xffffffffu;

/// @brief A track's words on the audio side, 58 Q31 words at 84eab39c + 0xe8 track: the pointer stock's
///     renderer passes a synth voice's render as its parameters (11a09652), with parameter locks and LFO
///     modulation as stock applies them.
/// @param track Zero-based stock track index.
/// @return Pointer into the storage used for post-voice track processing.
inline const i32* words(u32 track) {
    return reinterpret_cast<const i32*>(static_cast<__UINTPTR_TYPE__>(OPXY_STOCK(84eab39c) + track * 0xe8u));
}

/// One synth's stage, as its voice adapter defines it (voice.cpp.in TRACK_STAGE) and its record holds it for
///     the stage table (MachineTables.cpp).
struct Stage {
    /// The synth's engine number, as a link-time address.
    const char* engine;
    /// 1 once the synth is registered (0: not yet, or no longer ours).
    int (*ready)();
    /// Zero the track's state, then track_reset.
    void (*reset)(u32 track);
    /// Track_process.
    void (*process)(u32 track, i32* sum, const i32* words, u32 voices);
    /// Quiet blocks before it sleeps: its tail in blocks plus 64, or kUnbounded.
    u32 hold;
                          // (tooling/track_stage.py hold)
};

/// Each instrument track's view of its stage, kept by the runtime (TrackStage.cpp).
struct Track {
    /// The stage of engine, or null.
    const Stage* stage;
    /// The engine the track held at its last block.
    u32 engine;
    /// Blocks in a row without voices and with the output below the floor.
    u32 quiet;
    /// Stage is the stage of engine.
    bool known;
};

// The stage a track holding `engine` runs, or null. `settled` is false while the
// engine's synth has not registered yet, so the track looks again next block. A
// synth this build's selection leaves out has engine number 0 and a ready check
// that answers 0: never a stage, and nothing to wait for.
/// @brief The stage a track holding engine runs, or null.
/// @param stages Read-only stage borrowed for this call.
/// @param count Number of valid elements.
/// @param engine Firmware engine assigned by this layout.
/// @param settled Borrowed settled for this call.
/// @return Borrowed pointer, null if no matching record is available.
inline const Stage* find(const Stage* stages, u32 count, u32 engine, bool& settled) {
    settled = true;
    for (u32 i = 0; i < count; ++i) {
        const u32 number = static_cast<u32>(reinterpret_cast<__UINTPTR_TYPE__>(stages[i].engine));
        if (number != engine || !number) continue;
        if (stages[i].ready() == 1) return &stages[i];
        settled = false;
    }
    return nullptr;
}

/// @brief The largest magnitude in a sum; -2^31 counts as loud.
/// @param sum Borrowed sum for this call.
/// @return Peak in the representation used by post-voice track processing.
inline i32 peak(const i32* sum) {
    i32 most = 0;
    for (u32 i = 0; i < kWords; ++i) {
        const i32 x = sum[i];
        const i32 magnitude = x < 0 ? (x == -0x7fffffff - 1 ? 0x7fffffff : -x) : x;
        if (magnitude > most) most = magnitude;
    }
    return most;
}

// One block of `track`, which holds `engine`, after stock's voice loop rendered
// `voices` voices into `sum`; `words` are the track's words (words(track) on the
// device). Returns the voice count stock's silence check gets.
// A change of engine resets the stage of the new one before it processes, and so
// does the first block after the table changed for the track's engine (look_again). With
// no voice, stock's loop added nothing, so the sum is the zeros stock cleared it
// to: a stage that has been quiet for its hold sleeps then, touching nothing,
// until a block with a voice wakes it on its state as it was.
/// @brief The table has another stage, or lost one: a track without a stage looks again at its next block, and so
///     does one whose stage's row is now empty or another's. The others keep their stage and its state. A track the
///     mixer passes over meanwhile (sdk_mixer_bypass 2) looks once it is called again.
/// @param tracks Every instrument track's view.
/// @param count Their number.
inline void look_again(Track* tracks, u32 count) {
    for (u32 i = 0; i < count; ++i)
        if (!tracks[i].stage || static_cast<u32>(reinterpret_cast<__UINTPTR_TYPE__>(tracks[i].stage->engine)) != tracks[i].engine)
            tracks[i].known = false;
}

/// @brief One block of track, which holds engine, after stock's voice loop rendered voices voices into sum;
///     words are the track's words (words(track) on the device).
/// @param t Live track used by post-voice track processing.
/// @param stages Read-only stage borrowed for this call.
/// @param count Number of valid elements.
/// @param track Zero-based stock track index.
/// @param engine Firmware engine assigned by this layout.
/// @param sum Borrowed sum for this call.
/// @param words Contiguous words in firmware order.
/// @param voices Number of simultaneous notes contributing to the block.
/// @return Block with an explicit zero fallback.
inline u32 block(Track& t, const Stage* stages, u32 count, u32 track, u32 engine, i32* sum, const i32* words,
                 u32 voices) {
    if (!t.known || engine != t.engine) {
        t.engine = engine;
        t.stage = find(stages, count, engine, t.known);
        t.quiet = 0;
        if (t.stage) t.stage->reset(track);
    }
    const Stage* stage = t.stage;
    if (!stage) return voices;
    if (!voices && stage->hold != kUnbounded && t.quiet >= stage->hold) return 0;
    stage->process(track, sum, words, voices);
    if (voices) {
        t.quiet = 0;
        return voices;
    }
    const i32 loudest = peak(sum);
    if (loudest >= kFloor) t.quiet = 0;
    else if (t.quiet < stage->hold) ++t.quiet;
    return loudest != 0;
}
}}}

extern "C" {
// The selected declaring synths' stages, built at startup from their records (MachineTables.cpp).
/// @return Linker-supplied address for post-voice track processing.
extern const opxy::platform::track_stage::Stage* sdk_track_stages __asm__("sdk_track_stages");
/// @return Linker-supplied address for post-voice track processing.
extern opxy::u32 sdk_track_stage_count __asm__("sdk_track_stage_count");
/// @brief After a change of the table, on the audio role (track_stage::look_again).
void sdk_track_stages_changed() __asm__("sdk_track_stages_changed");
}
