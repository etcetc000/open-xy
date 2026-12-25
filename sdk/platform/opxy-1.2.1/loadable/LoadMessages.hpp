/// @file
/// @brief The messages between the two processors: the start's results, the wanted sets and their
/// answers.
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
// - kResults, once a start: each slot's reason, number, page and file CRC on the GUI role. The
//   audio role compares them with its own (compare), in a job its background tick
//   (sdkLoaderTick) posts to stock's bg_worker (8d4dd728). A slot the two prepared
//   differently is `processors disagree` (23) until the next start.
// - kWant: which slots the GUI role wants, all of them each time, with a number. The same job
//   brings each slot there (workSlot), always towards the newest set.
// - kAnswer: each slot's state on the audio role, with the number of the set it is for. At the
//   start of its next frame the GUI role activates the slots that are active, wants those refused
//   no more and gives back their blocks, and ignores an answer to an older set.
// The GUI role sends its set again each second until it has the answer, and the results with it
// until the first one, so a lost message is only a delay. An answer to the same set again changes
// nothing on either role.
// There is no timeout: until the other role is heard, a page says `loading` and the slot is silent.
// No memory is freed after a slot was active, so neither side frees a machine the other is running.
/// The board message type the loader uses; no stock handler takes it.
const u32 kBoardMessage = 0xe0;
/// Stock's link to the other processor, which its sender is given.
OPXY_STOCK_AT(kBoardLink, 841460b4);
// Each a message of rows (contract::chunk): the results, a row per slot (reason, engine, page,
// CRC (4)); a set and an answer, a byte per slot (LoadWanted.hpp).
/// @var kResults
/// The message with each slot's result on the GUI role.
/// @var kAnswer
/// The message with each slot's state on the audio role.
/// @var kWant
/// The message with the slots the GUI role wants.
/// @var kResultBytes
/// The bytes of one slot's row in the results.
const u32 kResults = 1, kAnswer = 2, kWant = 3, kResultBytes = 7;
/// The results' tail: the GUI role's crash blamed on a mod (crashPolicy): 1, its slot, its CRC (4).
const u32 kCrashBytes = 6;
static_assert(kCrashBytes <= contract::kTailBytes && kSlots <= 254, "Board message rows and tail");
/// Write this role's status file (LoadStatus.hpp).
void writeStatus();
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
// The results as they come, on the audio role, whole once results_heard; and the newest set (audio
// role) or answer (GUI role).
/// The GUI role's results, kResultBytes a slot, as their chunks come (audio role).
unsigned char received[kSlots * kResultBytes];
/// How much of them has come, and their tail.
contract::Assembly assembly;
/// Set by the board receiver once they are whole; later ones are ignored.
volatile bool results_heard;
/// The newest wanted set on the audio role, the newest answer on the GUI role. The board receiver
/// writes it.
contract::Newest<kSlots> newest;
/// The value of newest.heard whose set the audio role last worked on.
u32 handled; // of newest.heard

/// Audio role: the slot's verdict on the GUI role's results (0 the same).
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

/// Compare the GUI role's results with this role's, turn off every slot that differs, and keep a
/// crash the GUI role blamed on a mod (audio role, on the worker). It runs once a start, before any
/// slot is active.
// Once a start, before any slot is active.
void compare()
{
    compared = true;
    const u32 count = assembly.got;
    emit(put(put(0, "compare t=", sdk_voice_ticks()), " gui slots=", count));
    for (u32 k = 0; k < slot_count; ++k) {
        Slot& s = slots[k];
        const u32 v = verdict(k, count);
        if (!v) {
            continue;
        }
        if (!s.reason) {
            giveBack(s);
            s.reason = v;
        }
        u32 line = put(put(put(put(0, "slot ", k), " "), s.id), " off reason=", v);
        if (k < count) {
            const unsigned char* g = received + static_cast<Address>(k * kResultBytes);
            line = hex(put(line, " gui reason=", g[0]), " gui crc=", get32(g + 3));
        }
        emit(line);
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

// BEGIN work slots
// A loaded slot starts to run on the audio role, and stops: from then on a new note gets the silent
// object, and an effect newly put on a send the waiting one. Its part, rows and L2 blob stay, so
// what stock still holds of it plays on, and it can start again. An extension doesn't stop.
/// Start a loaded slot on the audio role: new notes and sends get the machine from here on.
/// @param s The slot, placed.
void activate(Slot& s)
{
    const u32 k = &s - slots;
    loaded::bySlot[k] = s.machine;
    if (s.made) {
        activateMachine(s);
    }
    if (s.extension) {
        sdkExtensionsActivate(s.number);
    }
    // Its blob after its factory: the loader copies it once a track selects the machine
    // (L2Loader.cpp).
    if (s.l2 && !s.l2Entry) {
        addL2(s);
    }
    opxy::platform::barrier();
    s.active = true;
}
/// Stop a slot without giving its part back: new notes and sends get the stand-in, and what sounds
/// plays on. An extension goes on.
/// @param s The slot.
void rest(Slot& s)
{
    if (s.extension) {
        return;
    }
    s.running = s.active = false; // bySlot stays: the methods of its sounding voices go through it
}
/// One slot, wanted or not: its state then (LoadWanted.hpp work). One refused for now is tried
/// again whenever it is asked for.
/// @param k The slot.
/// @param wanted Whether the newest set has it.
/// @return kActive, kResting or kLeaving, or the reason it was refused.
u32 workSlot(u32 k, bool wanted)
{
    Slot& s = slots[k];
    if (s.reason) {
        return s.reason;
    }
    if (wanted != s.active) {
        status_due = true;
        if (wanted) {
            s.refused = s.placed ? 0 : loadSlot(k);
            if (s.refused) {
                return s.refused;
            }
            activate(s);
        } else {
            rest(s);
        }
        const u32 line =
            put(put(put(put(0, "slot ", k), " "), s.id), s.active ? " active" : " resting");
        emit(s.l2 ? put(line, " l2-added=", s.l2Entry != 0) : line);
    }
    return s.active ? contract::kActive : contract::kResting;
}

// END work slots

// A message's chunks, sent in order.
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
    if (dropped(type)) {
        return;
    }
    unsigned char m[contract::kBoardBytes];
    for (u32 index = 0;; ++index) {
        const u32 bytes = contract::chunk(m, type, rows, total, per, index, tail, tailBytes);
        if (!bytes) {
            return;
        }
        boardSend(m, bytes);
    }
}
/// Send a set or an answer: a byte a slot, then its number.
/// @param type kWant or kAnswer.
/// @param rows The slots' bytes.
/// @param number The set's number.
void sendNumbered(u32 type, const unsigned char* rows, u32 number)
{
    if (dropped(type)) {
        return;
    }
    unsigned char m[contract::kBoardBytes];
    boardSend(m, contract::numbered(m, type, rows, slot_count, number));
}
/// The rows being sent: the results on the GUI role, the slots' states on the audio role.
unsigned char outgoing[kSlots * kResultBytes];
/// bg_worker: compare once, then work towards the newest set and answer it.
void wantJob(void*)
{
    if (!compared) {
        compare();
    }
    const u32 nowHeard = newest.heard;
    const bool first = nowHeard && !handled;
    if (nowHeard) {
        const u32 number = contract::work(newest, outgoing, slot_count, workSlot);
        setMixerBypass();
        sendNumbered(kAnswer, outgoing, number);
        if (first) {
            emit(put(put(put(0, "wanted set ", number), " done t=", sdk_voice_ticks()),
                     " heap used=", heapUsed()));
        }
        handled = nowHeard;
        if (first && startup_state == StartupPending) {
            startup_agreed_at = sdk_voice_ticks();
            startup_agreed = true;
        }
    }
    if (first) {
        writeStatus();
        save(true, kAudioLog);
    }
    opxy::platform::barrier();
    job_posted = false;
}
/// What the first set's job wrote, again once it changed (sdkLoaderTick).
void writeJob(void*)
{
    if (status_due) {
        writeStatus();
    }
    formatEvents();
    save(true, kAudioLog);
    opxy::platform::barrier();
    job_posted = false;
}

// GUI role: each slot's result, at the end of its screen initializer.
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
        if (forced && !sent) {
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
    if (sent) {
        return;
    }
    sent = true;
    sent_at = sdk_voice_ticks();
    emit(put(put(0, "results sent t=", sent_at), " slots=", slot_count));
}

/// GUI role: what it wants: every mod that is loaded here.
contract::Wanted<kSlots> wants;
/// Work out which slots are wanted and send the set when it changed or has no answer yet, with the
/// results until the first answer (GUI role).
void sendWants()
{
    for (u32 k = 0; k < slot_count; ++k) {
        wants.want(k, slots[k].placed && !slots[k].leaving);
    }
    if (!sent || !wants.due(sdk_voice_ticks())) {
        return;
    }
    if (!answered) {
        sendResults();
    }
    sendNumbered(kWant, wants.sent, wants.number);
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
