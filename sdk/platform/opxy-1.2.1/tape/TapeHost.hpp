/// @file
/// @brief What a tape machine gives the base, and the base's side of it (TapeHost.cpp). The tape's
/// engine, its status and its lift paste are the machine's own, in its file or beside it in the
/// base; the base holds only these calls, which do nothing until the machine brings its client.
#pragma once
#include <opxy/types.hpp>

namespace opxy {
namespace platform {
namespace telemetry {
struct Owner;
}
/// The first of the B3 global parameters a tape machine has for itself, from its GUI side to its
/// audio side.
constexpr u32 kTapeFirstMessage = 161;
/// The last of them.
constexpr u32 kTapeLastMessage = 222;
/// A tape machine's calls, which it hands over as it registers (sdkTapeAttach). Every one is set.
struct TapeClient {
    /// The machine's engine number, a link-time address.
    const char* number;
    /// Audio processor: the mix before the master processing, once a block.
    void (*source)(i32* left, i32* right);
    /// Audio processor: the master bus after it, once a block, after source.
    void (*master)(i32* left, i32* right);
    /// Audio processor: a global parameter, kTapeFirstMessage to kTapeLastMessage; nonzero when it
    /// was the tape's. Those sent before the machine was there come first, in order.
    u32 (*receive)(u32 id, i32 value);
    /// Audio processor: an instrument track's sum before its stage; the machine's number on the
    /// track it plays into, whether it rolls or not (a number that comes and goes would restart
    /// that track's stage), and 0 on any other. The machine needs a stage, or the mixer may count
    /// the track as silent.
    u32 (*stagePlay)(u32 track, i32* sum, u32 engine);
    /// Audio processor: that sum after its stage, with the caller's mixer frame.
    void (*stageTrack)(u32 track, i32* sum, const unsigned char* frame);
    /// Audio processor: where the track mix writes the dry block of the track stagePlay just
    /// played into, or null.
    void* (*dry)();
    /// Audio processor: the row its status travels by.
    const telemetry::Owner* (*owner)();
    /// GUI processor: the track it runs on, 1..8, or 12 for Aux 4 (plus 16 while that is muted); 0
    /// for none.
    void (*host)(u32 track);
    /// GUI processor: a pad or a track was copied, so the lift is no longer the newest copy.
    u32 (*liftCopied)();
    /// GUI processor: a paste on a held pad; nonzero when the lift is what pastes.
    u32 (*liftPaste)(u32 track, u32 key);
    /// GUI processor: a paste on a track; 0 when stock's paste is to run, else 1 + its answer.
    u32 (*liftTrackPaste)(u32 track);
    /// GUI processor: once a GUI tick.
    void (*liftTick)();
};
} // namespace platform
} // namespace opxy

extern "C" {
/// @brief Bring a tape machine's client, on both processors, as the machine registers; a machine in
/// a file reaches the loader's (sdk/abi/exports.json defined_by), which passes it on once the
/// machine is active. The first stays: a tape machine is unique, and its disk task runs in its code
/// until the device restarts, so its part never leaves memory (loadable/LoadLeaving.hpp).
/// @param client Its calls.
void sdkTapeAttach(const opxy::platform::TapeClient* client) __asm__("sdk_tape_attach");
/// @brief The tape machine's engine number.
/// @return The number, or 0 without one.
opxy::u32 sdkTapeNumber() __asm__("sdk_tape_number");
/// @brief The tape's filter page through stock's filter graph, from the machine's page
/// (TrackControl.cpp).
/// @param elapsed The frame's time, for stock's graph.
/// @return Whether it drew it.
bool sdkTapeGraph(opxy::i32 elapsed) __asm__("sdk_tape_graph");
/// @brief Tell the tape which track its machine runs on.
/// @param track TapeClient::host's.
void sdkTapeHost(opxy::u32 track) __asm__("sdk_tape_host");
/// @brief A GUI tick, for a lift being pasted.
void sdkTapeLiftTick() __asm__("sdk_tape_lift_tick");
/// @brief The track menu's copy (stock's call at 8c0b54de).
/// @param track The track copied.
void sdkTapeLiftTrackCopy(opxy::u32 track) __asm__("sdk_tape_lift_track_copy");
/// @brief The track menu's paste (stock's call at 8c0b54f6).
/// @param track The track to paste onto.
/// @return Stock's answer, or the lift's.
opxy::u32 sdkTapeLiftTrackPaste(opxy::u32 track) __asm__("sdk_tape_lift_track_paste");
}
