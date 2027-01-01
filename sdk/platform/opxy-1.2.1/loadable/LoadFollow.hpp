/// @file
/// @brief What the GUI processor loads and lets go: what the project, a pattern or a track names,
/// and the audio processor's answers.
#pragma once

#include "../extension/InputMonitor.hpp"
#include "../extension/MasterProcessor.hpp"
#include "../runtime/Barrier.hpp"
#include "../runtime/CodeCache.hpp"
#include "../track/TrackControl.hpp"
#include "LoadActivate.hpp"
#include "LoadBytes.hpp"
#include "LoadGui.hpp"
#include "LoadHeap.hpp"
#include "LoadLeaving.hpp"
#include "LoadLog.hpp"
#include "LoadMessages.hpp"
#include "LoadPages.hpp"
#include "LoadRows.hpp"
#include "LoadSlots.hpp"
#include "LoadStatus.hpp"
#include "LoadStock.hpp"
#include "LoadWanted.hpp"

namespace {
// ---- What the GUI role loads: what a project or a track names ----
/// A slot something names now. One refused before is tried again. Called on the GUI's main task,
/// and on its worker.
/// @param k The slot.
void ask(u32 k)
{
    const opxy::platform::InterruptsMasked masked;
    Slot& s = slots[k];
    if (s.reason || s.pool == contract::Extensions) {
        return;
    }
    s.coming = true;
    if (s.active) {
        return;
    }
    s.refused = 0;
    s.asked = !s.placed || s.leaving;
}
/// Whether a track's patterns hold a machine number: the aux tracks but 11 and the sends hold
/// other things there.
/// @param track A track, 0-15.
/// @return True for one that holds an engine's or effect's.
bool holdsNumber(u32 track)
{
    return track < 8 || track == 11 || track >= 14;
}
/// The pool a track's machine number is from.
/// @param track A track, 0-15. The last two are the sends.
/// @return contract::Engines or contract::Effects.
u32 poolOf(u32 track)
{
    return track < 14 ? contract::Engines : contract::Effects;
}
// BEGIN second effect
/// A number no slot has.
const u32 kNoNumber = 0xffffffffu;
/// The effect of a send pattern's second position (FX chain), emptied ones too: a click brings them
/// back.
/// @param track The track the pattern is for.
/// @param block The pattern.
/// @return An effect number, or kNoNumber.
u32 secondOf([[maybe_unused]] u32 track, [[maybe_unused]] const u32* block)
{
#ifdef OPXY_FX_CHAIN
    namespace send_chain = opxy::platform::send_chain;
    const u32 kPatternWords = 0x3864; // of a pattern: the track's 58 stored words (abi: projects)
    if (track >= 14) {
        const u32 name = block[kPatternWords / 4 + send_chain::word];
        if (send_chain::used(name)) {
            return name & send_chain::effect_mask;
        }
    }
#endif
    return kNoNumber;
}
// END second effect
/// Its slots: a track's engine or effect, and an instrument track's player (abi: projects).
/// @param track The track the pattern is for.
/// @param block The pattern: word 6 is its engine or effect, word 13 its player. A send's can name
/// a second effect.
/// @param each Called with each slot it names.
template <class Each> void eachNamed(u32 track, const u32* block, const Each& each)
{
    if (!holdsNumber(track)) {
        return;
    }
    const u32 pool = poolOf(track);
    const u32 second = secondOf(track, block);
    for (u32 k = 0; k < slot_count; ++k) {
        if ((slots[k].pool == pool &&
             (slots[k].number == block[6] || (second != kNoNumber && slots[k].number == second))) ||
            (track < 8 && slots[k].pool == contract::Players && slots[k].number == block[13])) {
            each(k);
        }
    }
}
// Once a frame: a track whose engine, effect, controller or player changed, by any hand, asks for
// it, and all of them do then, so one that was refused for want of memory is tried again.
/// Each track's engine or effect and its player, or a send's second effect, as the last frame found
/// them.
u32 named[opxy::control::all_tracks][2];
/// Once a frame on the GUI processor: ask for what every track names, when any of them changed.
void followTracks()
{
    const u32* blocks[opxy::control::all_tracks];
    bool changed = false;
    for (u32 t = 0; t < opxy::control::all_tracks; ++t) {
        blocks[t] = stock<const u32*(u32)>(OPXY_STOCK(8d587708))(t); // its current pattern
        const u32 second = secondOf(t, blocks[t]);
        const u32 other = second == kNoNumber ? blocks[t][13] : second;
        changed = changed || named[t][0] != blocks[t][6] || named[t][1] != other;
        named[t][0] = blocks[t][6];
        named[t][1] = other;
    }
    for (u32 t = 0; changed && t < opxy::control::all_tracks; ++t) {
        eachNamed(t, blocks[t], ask);
    }
}

// BEGIN follow use
// Once a frame: what is unused leaves. Every kScan all patterns of the open project are read: what
// one names is in use, and is asked for when it isn't here. What was asked for counts as used until
// stock's worker rests, so for kRest after the project or preset that brought it was applied. A use
// can end anywhere between two scans, so the first scan without it counts as its last moment: the
// audio role may let a silent machine go as soon as it isn't wanted.
/// Stock's worker: the job that runs, or 0.
OPXY_STOCK_AT(kWorkerJob, 8403984c); // the job that runs, or 0
/// Stock's pointer to the open project, 0 without one.
OPXY_STOCK_AT(kOpenProject, 840a0524);
/// Stock's word that is nonzero while a project is on its way.
OPXY_STOCK_AT(kLoadingProject, 840a0528);
/// @var kScan
/// kScan: voice ticks between two scans of the project, about a third of a second, or less with a
/// short kRest. kLeaveFrames: GUI frames a slot's part stays after the slot went off.
const u32 kScan = kRest < 4096 ? kRest / 4 : 1024, kLeaveFrames = 16; // a third of a second
/// The reason for a part the heap has no room for (tooling/loadable/xymod.py REASONS).
const u32 kNoRoom = 17;
/// Stock's count of the sequencer's passes on the GUI processor.
const u32 kSequencerPasses =
    0x080352d4; // counted by stock at the end of each, also while the transport is stopped
/// @var frames
/// GUI frames so far.
/// @var scanned_at
/// The voice tick of the last scan.
u32 frames, scanned_at;
/// Memory was freed since the last scan, so what was refused for want of it is tried again.
volatile bool room_again; // a part went since the last scan
/// Read a word stock may change at any time.
/// @param at Its address.
/// @return The word.
u32 stockWord(opxy::platform::StockAddress at)
{
    return *reinterpret_cast<const volatile u32*>(
        atAddress(static_cast<u32>(static_cast<Address>(at))));
}
/// Visit every pattern of a project, all tracks' first ones first.
/// @param project Stock's project buffer.
/// @param each Called with the track and the pattern's words.
template <class Each> void eachPattern(const void* project, const Each& each)
{
    for (u32 at = 0; at < 16 * opxy::control::all_tracks; ++at) {
        const u32 pattern = at / opxy::control::all_tracks;
        const u32 track = at % opxy::control::all_tracks;
        const unsigned char* const base = static_cast<const unsigned char*>(project) + 0xd7c +
                                          static_cast<Address>(track * 0x53f44);
        if (pattern < *reinterpret_cast<const u32*>(base + 0x53f40)) {
            each(track,
                 reinterpret_cast<const u32*>(base + static_cast<Address>(pattern * 0x53f4)));
        }
    }
}
/// Turns a player off, unless a track took it up again: stock's sequencer builds players at any
/// time. Others can always go.
/// @param s The slot.
/// @return False when a track has the player again.
bool letGo(Slot& s)
{
    if (s.pool != contract::Players || !s.active) {
        return true;
    }
    const opxy::platform::InterruptsMasked masked;
    if (playerHeld(s)) {
        return false;
    }
    s.running = s.active = false;
    return true;
}
/// Note the frame and the sequencer's pass in which a slot went off, for mayGo.
/// @param s The slot.
void went(Slot& s)
{
    s.left = frames;
    s.leftPass = wordAt(kSequencerPasses);
}
/// Whether the audio role doesn't have slot k and won't load it: so it answered the newest set,
/// which doesn't want it.
/// @param k The slot.
/// @return True when its part here may go too.
bool gone(u32 k)
{
    if (newest.number != wants.number || k >= newest.total || wants.sent[k]) {
        return false;
    }
    const u32 audio = newest.rows[k];
    return audio && audio != contract::kActive && audio != contract::kLeaving;
}
/// Once a frame: scan the project when it is due, and turn off each slot that is unused here and
/// gone on the audio processor.
void followUse()
{
    const u32 now = sdk_voice_ticks();
    const u32 project = stockWord(kOpenProject);
    const bool rests = !stockWord(kWorkerJob) && !stockWord(kLoadingProject);
    ++frames;
    if (project && now - scanned_at >= kScan) {
        scanned_at = now;
        const bool room = room_again;
        room_again = false;
        u32 numbers[contract::Players + 1][8] =
            {}; // by pool, of any track: a stock one's number is no slot's
        const auto note = [&](u32 pool, u32 number) {
            if (number < 256) {
                numbers[pool][number / 32] |= 1u << number % 32;
            }
        };
        eachPattern(atAddress(project), [&](u32 track, const u32* block) {
            if (holdsNumber(track)) {
                note(poolOf(track), block[6]);
#ifdef OPXY_FX_CHAIN
                note(poolOf(track), secondOf(track, block));
#endif
            }
            if (track < 8) {
                note(contract::Players, block[13]);
            }
        });
        for (u32 k = 0; k < slot_count; ++k) {
            Slot& s = slots[k];
            if (s.pool == contract::Extensions) {
                continue;
            }
            if (!(numbers[s.pool][s.number / 32] >> s.number % 32 & 1)) {
                const bool held =
                    s.tape || (s.pool == contract::Players && s.active && playerHeld(s));
                if (held || s.used) {
                    s.usedAt = now;
                }
                s.used = held;
                continue;
            }
            s.used = true;
            s.usedAt = now;
            const u32 refused = why(s);
            if ((!s.placed || s.leaving) &&
                (!refused || (room && (refused == kNoRoom || refused == kOverBudget)))) {
                ask(k);
            }
        }
    }
    for (u32 k = 0; k < slot_count; ++k) {
        Slot& s = slots[k];
        if (s.coming) {
            s.used = true, s.usedAt = now;
        }
        if (rests) {
            s.coming = false;
        }
        if (!s.placed || s.leaving || !rests || !unused(s, now) || !gone(k)) {
            continue;
        }
        const bool stops =
            s.active; // not one whose wish went before the audio role had begun to load it
        if (!letGo(s)) {
            continue;
        }
        if (stops) {
            stopGui(k);
        } else {
            hideRows(s);
        }
        went(s);
        s.leaving = true;
        status_due = true;
        emit(put(put(put(put(put(0, "gui t=", now), " slot ", k), " "), s.id), " unused"));
    }
}

// END follow use
// On the worker, or before it runs, so only one part is placed at a time: gives a refused slot's
// part back, and loads one that was asked for. No page or menu is still at what it had found, and
// the sequencer's pass that may have been inside a player has ended.
/// Whether no page or menu is still at what it had found in a slot's part, and the sequencer's pass
/// that may have been inside a player has ended.
/// @param s The slot, which is off.
/// @return Whether its part can be freed.
bool mayGo(const Slot& s)
{
    return frames - s.left >= kLeaveFrames &&
           (s.pool != contract::Players || wordAt(kSequencerPasses) - s.leftPass >= 2);
}
/// Free the part of a slot that is leaving, once it may go, and load one that was asked for. On the
/// worker only.
/// @param k The slot.
void workGui(u32 k)
{
    Slot& s = slots[k];
    if (s.leaving) {
        if (!mayGo(s)) {
            return;
        }
        if (s.pool == contract::Players) {
            freeRoom(k);
        }
        giveBack(s);
        if (!why(s)) {
            room_again = true;
        }
        status_due = true;
        opxy::platform::barrier();
        s.leaving = false;
    }
    if (!s.asked) {
        return;
    }
    s.asked = false;
    if (!s.placed) {
        s.refused = loadSlot(k);
    }
    status_due = true;
}
/// The GUI processor's worker job: workGui for every slot, and this start's marker once it is good.
void guiJob(void*)
{
    for (u32 k = 0; k < slot_count; ++k) {
        workGui(k);
    }
    if (startupSettles()) {
        settleStartup();
        status_due = true;
    }
    opxy::platform::barrier();
    job_posted = false;
}

/// Once a frame: post one worker job when there is something to load or free, or else to write.
void postGui()
{
    if (job_posted) {
        return;
    }
    bool work = startupSettles();
    for (u32 k = 0; k < slot_count; ++k) {
        work = work || (slots[k].leaving ? mayGo(slots[k]) : slots[k].asked);
    }
    if (!work && !writesDue(sdk_voice_ticks())) {
        return;
    }
    job_posted = true;
    stock<void(void*, u32, void (*)(void*), u32)>(OPXY_STOCK(8d4dd728))(
        nullptr, 0, work ? guiJob : writeJob, 0);
}
// BEGIN start placed
/// Once a frame, before any page draws: a machine whose part is here starts on this role without
/// waiting for the audio role, so its own page is the first the user sees. Nothing on a page needs
/// the other role: its values are the project's, and its meters and notes are still until it plays.
/// It counts as away until the audio role answers that it has it too; one refused there stops here
/// again (followAudio). Two kinds wait for the answer: an extension, which changes stock's code on
/// both roles, and a player, as a track that has begun to use one keeps it, refused or not.
void startPlaced()
{
    for (u32 k = 0; k < slot_count; ++k) {
        Slot& s = slots[k];
        if (!s.placed || s.active || s.leaving || why(s) || s.pool == contract::Extensions ||
            s.pool == contract::Players) {
            continue;
        }
        s.away = true; // before it is active: a project or preset on its way waits for both roles
        opxy::platform::barrier();
        const char* const shown = activateGui(k);
        status_due = true;
        u32 at = put(put(put(put(0, "gui t=", sdk_voice_ticks()), " slot ", k), " "), s.id);
        at = put(at, shown                ? shown
                     : displays[k].record ? " active display=part"
                                          : " active display=generic");
        emit(s.l2Entry ? put(at, " l2-added=1") : at); // preloading
    }
}

// END start placed
/// The audio role's newest answer, at the start of a GUI frame, before any page draws: a slot it
/// says is active runs on both from here on; one it refused is wanted no more, its page says why
/// and the worker gives back its blocks. One the GUI role didn't want has a reason that stays. A
/// machine it wanted no more has left there. Then a set that changed, or has no answer yet, is
/// sent.
void followAudio()
{
    const bool heard = newest.heard != handled;
    handled = newest.heard;
    if (heard && wants.answered(newest)) {
        const bool first = !answered;
        answered = true;
        if (first) {
            emit(put(put(0, "answer t=", sdk_voice_ticks()), " slots=", newest.total));
        }
        for (u32 k = 0; k < slot_count; ++k) {
            Slot& s = slots[k];
            const u32 audio = k < newest.total ? newest.rows[k] : kDisagree;
            const bool starts = audio == contract::kActive && s.placed;
            if ((s.active && !s.away) || s.reason || s.leaving ||
                (!starts && (!audio || audio >= contract::kResting))) {
                continue;
            }
            if (starts) {
                s.away = false;
            }
            if (starts && s.active) { // both have it now
                emit(put(put(put(put(put(0, "gui t=", sdk_voice_ticks()), " slot ", k), " "), s.id),
                         " audio reason=0"));
                continue;
            }
            const bool stops = !starts && s.active;
            if (stops &&
                !letGo(
                    s)) { // a track has this player again, and only this role runs it: it goes on
                s.away = false;
                continue;
            }
            const char* shown = nullptr;
            if (starts) {
                shown = activateGui(k);
            } else {
                (wants.sent[k] && forNow(audio) ? s.refused : s.reason) = audio;
                if (stops) {
                    stopGui(k);
                } else {
                    hideRows(s);
                }
                went(s);
                s.leaving = s.placed;
            }
            status_due = true;
            u32 at = put(put(put(put(put(0, "gui t=", sdk_voice_ticks()), " slot ", k), " "), s.id),
                         " audio reason=", audio);
            if (starts) {
                at = put(at, shown                ? shown
                             : displays[k].record ? " active display=part"
                                                  : " active display=generic");
                if (s.l2Entry) {
                    at = put(at, " l2-added=1"); // preloading
                }
            } else {
                at = put(put(put(put(at, " off shows="), s.id), ": "), kMessages[audio & 63]);
            }
            emit(at);
        }
        if (first) { // extensions are what a start loads, so their services start now
            sdk_input_monitor_startup(); // the saved choice of an extension that monitors the input
            sdk_master_loaded();         // the project's master processor
            noteExtensions();
            emit(put(0, "gui heap used=", heapUsed()));
            status_due = true;
        }
    }
    sendWants();
}
} // namespace
