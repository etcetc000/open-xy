/// @file
/// @brief The messages between the two processors: the wanted sets and their answers.
#pragma once

#include "../runtime/Barrier.hpp"
#include "../runtime/Stock.hpp"
#include "LoadActivate.hpp"
#include "LoadBytes.hpp"
#include "LoadCrash.hpp"
#include "LoadHeap.hpp"
#include "LoadLeaving.hpp"
#include "LoadLog.hpp"
#include "LoadPlan.hpp"
#include "LoadSlots.hpp"
#include "LoadStock.hpp"
#include "LoadWanted.hpp"

namespace {
// ---- What runs: the GUI role wants, the audio role works towards it ----
// At the start each role reads, checks, places and registers every enabled mod on its own, a
// machine's factory still the silent one (audio) and its page the generic one (GUI), and gives each
// machine's part back; extensions stay. Later the GUI role loads what a project or a track names
// (ask), wants it, and the audio role loads it too (loadSlot). They exchange board messages
// (stock's sender 11a00ec0 on the board link 841460b4, type kBoardMessage, which no stock handler
// takes; received in stock's board receiver, at the default case, 8d5b18c4, sdkLoaderBoard):
// - kWant: the slots the GUI role wants, all of them each time, with a number, and the CRC of each
//   one's file there. A job the audio role's background tick (sdkLoaderTick) posts to stock's
//   bg_worker (8d4dd728) brings each slot there (workSlot), always towards the newest set. One whose
//   file isn't the same here is `processors disagree` (23) until the next start.
// - kAnswer: each slot's state on the audio role, with the number of the set it is for. At the
//   start of its next frame the GUI role activates the slots that are active, wants those refused
//   no more and gives back their blocks, and ignores an answer to an older set.
// The GUI role sends its set again each second until it has the answer, so a lost message is only a
// delay. An answer to the same set again changes nothing on either role.
// There is no timeout: until the other role is heard, a page says `loading` and the slot is silent.
// A machine nothing uses leaves the audio role first, and the GUI role once the answer says so
// (LoadLeaving.hpp).
/// The board message type the loader uses; no stock handler takes it.
const u32 kBoardMessage = 0xe0;
/// Stock's link to the other processor, which its sender is given.
OPXY_STOCK_AT(kBoardLink, 841460b4);
/// @var kAnswer
/// The message with the slots' states on the audio role (LoadWanted.hpp).
/// @var kWant
/// The message with the slots the GUI role wants.
const u32 kAnswer = 2, kWant = 3;
/// Write this role's status file (LoadStatus.hpp).
/// @param stop Asked before each piece of the write; true gives it up. Null never does.
void writeStatus(bool (*stop)() = nullptr);
/// The reason for a slot the two processors prepared differently.
const u32 kDisagree = 23;
/// How many sdk_voice_ticks there are in a second.
const u32 kTicksPerSecond = 3049; // of sdk_voice_ticks
/// Development (--loadable-disagree): the GUI role reports this machine's CRC wrong.
const char kForceDisagree[] = OPXY_LOAD_DISAGREE;
/// Development (--loadable-drop): the first message of this type is not sent (0: none).
const u32 kDrop = OPXY_LOAD_DROP;
/// The type of stock's board sender: the link, the type, the data, its bytes and four more
/// arguments.
using Send = u32(u32, u32, const void*, u32, u32, u32, u32);
/// Send one message to the other processor.
/// @param payload The message, the loader's type first.
/// @param bytes The message's bytes, at most contract::kBoardBytes.
void boardSend(const unsigned char* payload, u32 bytes)
{
    opxy::platform::stock_whole<Send, 0x11a00ec0>()(kBoardLink, kBoardMessage, payload, bytes, 0,
                                                    255, 255);
}
/// The newest wanted set on the audio role, the newest answer on the GUI role. The board receiver
/// writes it.
contract::Newest newest;
/// The value of newest.heard whose set the audio role last worked on.
u32 handled; // of newest.heard

/// Give back a file the GUI role doesn't have as it is here.
/// @param k The slot.
void disagree(u32 k)
{
    Slot& s = slots[k];
    giveBack(s);
    s.reason = kDisagree;
    status_due = true;
    emit(hex(hex(put(put(put(put(0, "slot ", k), " "), s.id), " processors disagree"), " crc=",
                 s.crc),
             " gui crc=", newest.crcs[k]));
}
/// The audio role's part of what the first set brings: the GUI role read the files before it sent
/// it, so a one-shot request is consumed, and a crash it blamed on a mod is kept.
void firstSet()
{
    agreed = true;
    for (u32 k = 0; k < slot_count; ++k) {
        if (newest.says[k] & contract::kBlamed) {
            persistSkip(slots[k].id, newest.crcs[k]);
        }
    }
#ifdef OPXY_MULTI_LFO
    // Four LFOs' fast memory can only be set aside while no effect has any, so whether both roles
    // have its file is settled before the set is worked on.
    for (u32 k = 0; k < slot_count; ++k) {
        const Slot& s = slots[k];
        if (!s.reason && s.extension && s.extension->lfos &&
            !((newest.says[k] & contract::kWanted) && newest.crcs[k] == s.crc)) {
            disagree(k);
        }
    }
    opxy::platform::multi_lfo::filesReady();
#endif
    if (next_start_how == contract::Ok || next_start_how == contract::Invalid) {
        emit(put(0, fileUnlink(kNextStart) ? "next-start.json consumed"
                                           : "next-start.json not deleted"));
    }
}
/// One slot of the newest set, as workSlot, once its file is known to be the GUI role's.
/// @param k The slot.
/// @param wanted Whether the set has it.
/// @return As workSlot.
u32 workWanted(u32 k, bool wanted)
{
    if (wanted && !slots[k].reason && newest.crcs[k] != slots[k].crc) {
        disagree(k);
    }
    return workSlot(k, wanted);
}

/// Whether to lose this message, for a test (kDrop).
/// @param type The message's type.
/// @return True once, for the first message of that type.
bool dropped(u32 type)
{
    static bool done;
    if (type != kDrop || done) {
        return false;
    }
    emit(put(put(0, "message dropped type=", type), " t=", sdk_voice_ticks()));
    return done = true;
}
/// Send a set or an answer.
/// @param type kWant or kAnswer.
/// @param says What it says of each slot.
/// @param silence What a slot is left out for.
/// @param number The set's number.
void sendSet(u32 type, const unsigned char* says, u32 silence, u32 number)
{
    if (dropped(type)) {
        return;
    }
    const auto crcOf = [type, says](u32 k) {
        const Slot& s = slots[k];
        if (type == kWant && says[k] == contract::kBlamed) {
            return crash_blamed_crc;
        }
        return s.crc ^ (kForceDisagree[0] && !contract::compare(s.id, kForceDisagree) ? 1 : 0);
    };
    contract::sendRows(type, says, slot_count, silence, number, crcOf, boardSend);
}
/// Each slot's state on the audio role, for the answer.
unsigned char* states;
/// bg_worker: work towards the newest set and answer it.
void wantJob(void*)
{
    const u32 nowHeard = newest.heard;
    const bool first = nowHeard && !handled;
    if (first) {
        firstSet();
    }
    if (nowHeard) {
        const u32 number = contract::work(newest, states, workWanted);
        setMixerBypass();
        unlist(nullptr);
        sendSet(kAnswer, states, contract::kResting, number);
        if (first) {
            emit(put(put(put(0, "wanted set ", number), " done t=", sdk_voice_ticks()),
                     " heap used=", heapUsed()));
        }
        handled = nowHeard;
        if (first) {
            startup_agreed_at = sdk_voice_ticks();
            startup_agreed = true;
        }
    }
    if (first) {
        writeStatus();
        save();
    }
    opxy::platform::barrier();
    job_posted = false;
}

/// @var gui_ready
/// Whether the GUI role has made its slots, so its sets can go.
/// @var answered
/// Whether it has had an answer.
bool gui_ready, answered;

/// GUI role: what it wants: every mod that is loaded here, but a machine nothing used for kRest.
contract::Wanted wants;

// BEGIN unused
/// Whether a machine may leave: nothing has used it for kRest (GUI role).
/// @param s The slot.
/// @param now The time, in sdk_voice_ticks.
/// @return True when it may.
bool unused(const Slot& s, u32 now)
{
    return leaves(s) && static_cast<opxy::i32>(now - s.usedAt) >= static_cast<opxy::i32>(kRest);
}
/// Work out which slots are wanted and send the set when it changed or has no answer yet
/// (GUI role).
void sendWants()
{
    const u32 now = sdk_voice_ticks();
    for (u32 i = 0; i < live_count; ++i) {
        const u32 k = live[i];
        Slot& s = slots[k];
        const bool on = s.placed && !s.leaving && !unused(s, now);
        if (!on) {
            s.away = true;
        }
        wants.want(k, on);
    }
    // END unused
    if (!gui_ready || !wants.due(sdk_voice_ticks())) {
        return;
    }
    // Until the first answer it also names the mod the last crash is blamed on.
    if (!answered && crash_blamed_slot < slot_count && !wants.sent[crash_blamed_slot]) {
        wants.sent[crash_blamed_slot] = contract::kBlamed;
    }
    sendSet(kWant, wants.sent, 0, wants.number);
}
} // namespace
