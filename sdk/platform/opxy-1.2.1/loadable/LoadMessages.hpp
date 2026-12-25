/// @file
/// @brief The messages between the two processors: the start's results, compared before a machine
/// runs.
#pragma once

#include "../runtime/Barrier.hpp"
#include "../runtime/Stock.hpp"
#include "LoadActivate.hpp"
#include "LoadBytes.hpp"
#include "LoadCrash.hpp"
#include "LoadHeap.hpp"
#include "LoadLog.hpp"
#include "LoadPlan.hpp"
#include "LoadSlots.hpp"
#include "LoadStock.hpp"

namespace {
// ---- Both roles agree before a machine is activated ----
// Each role prepares every enabled machine on its own: read, checked, placed in its heap
// blocks and registered, its factory still the silent one (audio) and its page the generic
// one (GUI). Then:
// 1. The GUI role, at the end of its screen initializer, sends the audio role one board
//    message (stock's sender 11a00ec0 on the board link 841460b4, type kBoardMessage, which
//    no stock handler takes) with each slot's result: its reason, engine, page and file CRC.
// 2. The audio role takes it in stock's board receiver, at the default case (8d5b18c4,
//    sdkLoaderBoard), and its background tick (sdkLoaderTick) posts a job to stock's
//    bg_worker (8d4dd728), where it decides: a slot both roles prepared with the same numbers
//    and CRC is activated (its factory becomes the part's); every other slot it prepared
//    gives back its heap blocks and is `processors disagree` (23). It answers with each slot's
//    final reason, and again for any later results message.
// 3. The GUI role, at the start of its next frame, activates the slots the answer says are
//    active (their part page, if they have one) and gives back the blocks of every other.
// Timeouts: with no results kAudioWait after its own preparation, the audio role decides
// all its slots disagree; with no answer kGuiWait after its results (longer, so the audio
// role has always decided first), the GUI role does the same. Nothing is freed after
// activation, so neither side frees a machine the other is running.
/// The board message type the loader uses; no stock handler takes it.
const u32 kBoardMessage = 0xe0;
/// Stock's link to the other processor, which its sender is given.
OPXY_STOCK_AT(kBoardLink, 841460b4);
// Each a message of rows in chunks (contract::chunk): the GUI role's results, a row per slot
// (reason, engine, page, CRC (4)), and the audio role's answer, a row per slot (its reason).
/// @var kResults
/// The message with each slot's result on the GUI role.
/// @var kAnswer
/// The message with each slot's state on the audio role.
/// @var kResultBytes
/// The bytes of one slot's row in the results.
const u32 kResults = 1, kAnswer = 2, kResultBytes = 7;
/// The results' tail: the GUI role's crash blamed on a mod (crashPolicy): 1, its slot, its CRC (4).
const u32 kCrashBytes = 6;
static_assert(kCrashBytes <= contract::kTailBytes && kSlots <= 254, "Board message rows and tail");
/// Write this role's status file (LoadStatus.hpp).
void writeStatus();
/// The reason for a slot the two processors prepared differently.
const u32 kDisagree = 23;
/// @var kAudioWait
/// How long the audio role waits for the GUI role's results after its own preparation: 15
/// seconds.
/// @var kGuiWait
/// How long the GUI role waits for the audio role's answer after its results: 20 seconds.
const u32 kAudioWait = 15 * 3049, kGuiWait = 20 * 3049; // voice ticks (about 3049 a second)
/// Development (--loadable-disagree): the GUI role reports this machine's CRC wrong.
const char kForceDisagree[] = OPXY_LOAD_DISAGREE;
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
// What the other role sent: the receiver takes the first message's chunks, then counts each
// whole message (heard).
/// The GUI role's results, kResultBytes a slot, as their chunks come (audio role).
unsigned char received[kSlots * kResultBytes];
/// How much of them has come, and their tail.
contract::Assembly assembly;
/// How many whole messages came from the other role: results on the audio role, answers on
/// the GUI role.
volatile u32 heard;
/// The value of `heard` the audio role last answered.
u32 handled;

/// Audio role: the slot's verdict on the GUI role's results (0 agreed).
/// @param k The slot.
/// @param count How many slots the results have.
/// @return 0, or the reason the slot can't run on both processors.
u32 verdict(u32 k, u32 count)
{
    const Slot& s = slots[k];
    if (s.reason) {
        return s.reason;
    }
    if (k >= count) {
        return kDisagree;
    }
    const unsigned char* g = received + static_cast<Address>(k * kResultBytes);
    const bool same =
        !g[0] && g[1] == (s.number & 255) && g[2] == (s.page & 255) && get32(g + 3) == s.crc;
    if (g[0] == 24 || g[0] == 25) {
        return g[0]; // the GUI role skipped it, or has no modules (its crash)
    }
    return same ? 0 : kDisagree;
}

/// Compares the GUI role's results with this role's: activates every slot both prepared
/// alike, and turns off the others (audio role, on the worker).
/// @param timedOut Whether the GUI role's results never came, so that every slot differs.
void decide(bool timedOut)
{
    decided = true;
    const u32 count = timedOut ? 0 : assembly.got;
    const u32 at =
        put(put(0, "agree t=", sdk_voice_ticks()), timedOut ? " no gui results" : " gui slots=");
    emit(timedOut ? at : put(at, count));
    for (u32 k = 0; k < slot_count; ++k) {
        Slot& s = slots[k];
        const u32 v = verdict(k, count);
        u32 added = 0;
        if (!v) {
            loaded::bySlot[k] = s.machine;
            if (s.made) {
                activateMachine(s);
            }
            if (s.extension) {
                sdkExtensionsActivate(s.number);
            }
            // Its blob after its factory: the loader copies it once a track selects the machine
            // (L2Loader.cpp).
            if (s.l2) {
                added = addL2(s);
            }
        } else if (!s.reason) {
            giveBack(s); // logs each block (emit): before this slot's line
            s.reason = v;
        }
        u32 line = put(put(put(0, "slot ", k), " "), s.id);
        line = v ? put(line, " off reason=", v) : put(line, " active");
        if (s.l2 && !v) {
            line = put(line, " l2-added=", added);
        }
        if (k < count && !timedOut) {
            const unsigned char* g = received + static_cast<Address>(k * kResultBytes);
            line = hex(put(line, " gui reason=", g[0]), " gui crc=", get32(g + 3));
        }
        emit(line);
    }
    // Rows are final for this start. Drumline and Sample Studio also use the mixer without a kit.
    opxy::platform::barrier();
    if (!sdk_drum_send_kit_count && !hasService("service.drumline") &&
        !hasService("service.sample_studio")) {
        sdk_mixer_bypass = sdk_track_stage_count ? 1 : 2;
    }
    settled = true;
    // Without results too: this processor's start goes on, with every mod off.
    startup_agreed_at = sdk_voice_ticks();
    startup_agreed = true;
    emit(put(0, "heap used=", heapUsed()));
    if (timedOut) {
        return;
    }
    const unsigned char* c = assembly.tail;
    if (assembly.tailBytes == kCrashBytes && c[0] == 1 && c[1] < slot_count) {
        persistSkip(slots[c[1]].id, get32(c + 2));
    }
    // The GUI role read the files before it sent its results: a one-shot request is consumed.
    if (next_start_how == contract::Ok || next_start_how == contract::Invalid) {
        emit(put(0, fileUnlink(kNextStart) ? "next-start.json consumed"
                                           : "next-start.json not deleted"));
    }
}

// A message's chunks, sent in order.
/// Send a message in as many chunks as it needs, in order.
/// @param type The message's type.
/// @param rows The rows.
/// @param total How many rows there are.
/// @param per A row's bytes.
/// @param tail What follows the last row.
/// @param tailBytes The tail's bytes, at most contract::kTailBytes.
void sendChunks(u32 type, const unsigned char* rows, u32 total, u32 per, const unsigned char* tail,
                u32 tailBytes)
{
    unsigned char m[contract::kBoardBytes];
    for (u32 index = 0;; ++index) {
        const u32 bytes = contract::chunk(m, type, rows, total, per, index, tail, tailBytes);
        if (!bytes) {
            return;
        }
        boardSend(m, bytes);
    }
}
/// The rows being sent: the results on the GUI role, the slots' states on the audio role.
unsigned char outgoing[kSlots * kResultBytes];
/// Sends each slot's reason, 0 for an active one, to the GUI role (kAnswer).
void answer()
{
    for (u32 k = 0; k < slot_count; ++k) {
        outgoing[k] = static_cast<unsigned char>(slots[k].reason);
    }
    sendChunks(kAnswer, outgoing, slot_count, 1, nullptr, 0);
}
/// bg_worker: decide once, then answer every results message heard so far.
/// Then writes the log, and after the decision the status file.
void agreeJob(void*)
{
    const u32 nowHeard = heard;
    const bool first = !decided;
    if (!decided) {
        decide(!nowHeard);
    }
    answer();
    handled = nowHeard;
    if (first) {
        writeStatus();
    }
    formatEvents();
    save(true, kAudioLog);
    opxy::platform::barrier();
    job_posted = false;
}

// GUI role: send each slot's result once, at the end of its screen initializer.
/// When the GUI role first sent its results, in sdk_voice_ticks.
u32 sent_at;
/// @var sent
/// Whether the GUI role has sent its results.
/// @var answered
/// Whether it has had an answer, after which the results aren't sent again.
bool sent, answered;
/// Send each slot's result, and the crash blamed on a mod if there was one, to the audio role (GUI
/// role).
void sendResults()
{
    for (u32 k = 0; k < slot_count; ++k) {
        const Slot& s = slots[k];
        unsigned char* g = outgoing + static_cast<Address>(k * kResultBytes);
        bool forced = kForceDisagree[0] != 0;
        for (u32 i = 0; forced && i < contract::kIdBytes; ++i) {
            forced = s.id[i] == kForceDisagree[i];
            if (!s.id[i]) {
                break;
            }
        }
        const u32 crc = s.crc ^ (forced ? 1 : 0);
        g[0] = static_cast<unsigned char>(s.reason);
        g[1] = static_cast<unsigned char>(s.number);
        g[2] = static_cast<unsigned char>(s.page);
        for (u32 i = 0; i < 4; ++i) {
            g[3 + i] = static_cast<unsigned char>(crc >> (8 * i));
        }
        if (forced) {
            emit(put(put(put(put(0, "slot ", k), " "), s.id), " results forced to disagree"));
        }
    }
    unsigned char c[kCrashBytes];
    const u32 blamed = crash_blamed_slot < slot_count ? crash_blamed_slot : 255;
    c[0] = blamed != 255;
    c[1] = static_cast<unsigned char>(blamed);
    for (u32 i = 0; i < 4; ++i) {
        c[2 + i] = static_cast<unsigned char>(crash_blamed_crc >> (8 * i));
    }
    sendChunks(kResults, outgoing, slot_count, kResultBytes, c, kCrashBytes);
    sent = true;
    sent_at = sdk_voice_ticks();
    emit(put(put(0, "results sent t=", sent_at), " slots=", slot_count));
}

// Every few seconds on the GUI, a line for each slot whose tracks changed.
/// Per slot, the tracks it was last logged with, a bit each.
u32* shown_tracks;
/// Logs each slot whose tracks changed since the last look, with its reason; it looks every
/// kStatusTicks (GUI role).
void status()
{
    const u32 t = sdk_voice_ticks();
    if (t - last_status < kStatusTicks) {
        return;
    }
    last_status = t;
    for (u32 k = 0; k < slot_count; ++k) {
        if (slots[k].pool != contract::Engines) {
            continue;
        }
        u32 tracks = 0;
        for (u32 track = 0; track < 8; ++track) {
            if (opxy::platform::track_engine(track) == slots[k].number) {
                tracks |= 1u << track;
            }
        }
        if (tracks == shown_tracks[k]) {
            continue;
        }
        shown_tracks[k] = tracks;
        u32 at = put(put(put(put(put(0, "s t=", t), " slot=", k), " "), slots[k].id),
                     " tracks=", tracks);
        emit(put(at, " reason=", slots[k].reason));
    }
}
} // namespace
