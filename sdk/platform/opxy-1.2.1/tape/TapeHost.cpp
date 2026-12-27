/// @file
/// @brief The base's side of a tape machine (TapeHost.hpp): each place the tape needs in the mixer,
/// the master bus and the track menu asks the machine that is there, or does what stock does.
#include "TapeHost.hpp"

#include "../runtime/Barrier.hpp"
#include "../runtime/Stock.hpp"

using opxy::i32;
using opxy::u32;
using opxy::platform::stock;
using opxy::platform::TapeClient;

extern "C" {
/// Where the track mix copies its dry products this block (track_hooks.s), or null.
void* volatile tape_dry __asm__("sdk_tape_dry") = nullptr;
/// The tape machine that is there (track_call.s reads it too), or null.
const TapeClient* volatile client __asm__("sdk_tape_client") = nullptr;
void sdkTapeSource(i32* left, i32* right) __asm__("sdk_tape_source");
void sdkTapeMaster(i32* left, i32* right) __asm__("sdk_tape_master");
u32 sdkTapeReceive(u32 id, i32 value) __asm__("sdk_tape_receive");
u32 sdkTapeStagePlay(u32 track, i32* sum, u32 engine) __asm__("sdk_tape_stage_play");
void sdkTapeStageTrack(u32 track, i32* sum,
                       const unsigned char* frame) __asm__("sdk_tape_stage_track");
const opxy::platform::telemetry::Owner* sdkTapeOwner() __asm__("sdk_tape_owner");
u32 sdkTapeLiftCopied() __asm__("sdk_tape_lift_copied");
u32 sdkTapeLiftPaste(u32 track, u32 key) __asm__("sdk_tape_lift_paste");
}

void sdkTapeAttach(const TapeClient* c)
{
    if (client || !c) {
        return;
    }
    opxy::platform::barrier(); // the part's own bytes first: an audio block may read the client at
                               // once
    client = c;
}
u32 sdkTapeNumber()
{
    const TapeClient* const c = client;
    return c ? static_cast<u32>(reinterpret_cast<__UINTPTR_TYPE__>(c->number)) : 0;
}

void sdkTapeSource(i32* left, i32* right)
{
    if (const TapeClient* const c = client) {
        c->source(left, right);
    }
}
void sdkTapeMaster(i32* left, i32* right)
{
    if (const TapeClient* const c = client) {
        c->master(left, right);
    }
}
u32 sdkTapeReceive(u32 id, i32 value)
{
    const TapeClient* const c = client;
    return c ? c->receive(id, value) : 0;
}
u32 sdkTapeStagePlay(u32 track, i32* sum, u32 engine)
{
    const TapeClient* const c = client;
    if (!c) {
        return 0;
    }
    const u32 number = c->stagePlay(track, sum, engine);
    tape_dry = c->dry();
    return number;
}
void sdkTapeStageTrack(u32 track, i32* sum, const unsigned char* frame)
{
    if (const TapeClient* const c = client) {
        c->stageTrack(track, sum, frame);
    }
}
const opxy::platform::telemetry::Owner* sdkTapeOwner()
{
    const TapeClient* const c = client;
    return c ? c->owner() : nullptr;
}

void sdkTapeHost(u32 track)
{
    if (const TapeClient* const c = client) {
        c->host(track);
    }
}
u32 sdkTapeLiftCopied()
{
    const TapeClient* const c = client;
    return c ? c->liftCopied() : 0;
}
u32 sdkTapeLiftPaste(u32 track, u32 key)
{
    const TapeClient* const c = client;
    return c ? c->liftPaste(track, key) : 0;
}
void sdkTapeLiftTick()
{
    if (const TapeClient* const c = client) {
        c->liftTick();
    }
}
void sdkTapeLiftTrackCopy(u32 track)
{
    sdkTapeLiftCopied();
    stock<void(u32)>(OPXY_STOCK(8d581d48))(track);
}
u32 sdkTapeLiftTrackPaste(u32 track)
{
    const TapeClient* const c = client;
    const u32 pasted = c ? c->liftTrackPaste(track) : 0;
    return pasted ? pasted - 1 : stock<u32(u32)>(OPXY_STOCK(8d581da0))(track);
}
