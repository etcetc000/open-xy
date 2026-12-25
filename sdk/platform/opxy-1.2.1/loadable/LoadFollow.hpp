/// @file
/// @brief What the GUI processor loads: what the project, a pattern or a track names, and the audio
/// processor's answers.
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
    if (s.reason || s.active || s.pool == contract::Extensions) {
        return;
    }
    s.refused = 0;
    s.asked = !s.placed || s.leaving;
}
/// Its slots: a track's engine or effect, and an instrument track's player (abi: projects).
/// @param track The track the pattern is for.
/// @param block The pattern: word 6 is its engine or effect, word 13 its player.
/// @param each Called with each slot it names.
template <class Each> void eachNamed(u32 track, const u32* block, const Each& each)
{
    if (track >= 8 && track < 14 && track != 11) {
        return; // the other aux tracks hold no machine number
    }
    const u32 pool = track < 14 ? contract::Engines : contract::Effects;
    for (u32 k = 0; k < slot_count; ++k) {
        if ((slots[k].pool == pool && slots[k].number == block[6]) ||
            (track < 8 && slots[k].pool == contract::Players && slots[k].number == block[13])) {
            each(k);
        }
    }
}
// Once a frame: a track whose engine, effect, controller or player changed, by any hand, asks for
// it, and all of them do then, so one that was refused for want of memory is tried again.
/// Each track's engine or effect and its player, as the last frame found them.
u32 named[opxy::control::all_tracks][2];
/// Once a frame on the GUI processor: ask for what every track names, when any of them changed.
void followTracks()
{
    const u32* blocks[opxy::control::all_tracks];
    bool changed = false;
    for (u32 t = 0; t < opxy::control::all_tracks; ++t) {
        blocks[t] = stock<const u32*(u32)>(OPXY_STOCK(8d587708))(t); // its current pattern
        changed = changed || named[t][0] != blocks[t][6] || named[t][1] != blocks[t][13];
        named[t][0] = blocks[t][6];
        named[t][1] = blocks[t][13];
    }
    for (u32 t = 0; changed && t < opxy::control::all_tracks; ++t) {
        eachNamed(t, blocks[t], ask);
    }
}
// On the worker, or before it runs, so only one part is placed at a time: gives a refused slot's
// part back, and loads one that was asked for.
/// Free the part of a slot that is leaving, once it may go, and load one that was asked for. On the
/// worker only.
/// @param k The slot.
void workGui(u32 k)
{
    Slot& s = slots[k];
    if (s.leaving) {
        giveBack(s);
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
/// Whether the GUI role's write job is with the worker.
volatile bool gui_posted;
/// When its status file was last written, in voice ticks.
u32 gui_written;
/// The GUI processor's worker job: workGui for every slot, and this start's marker once it is good.
void guiJob(void*)
{
    for (u32 k = 0; k < slot_count; ++k) {
        workGui(k);
    }
    if (answered && startupSettles()) {
        settleStartup();
        status_due = true;
    }
    if (status_due && sdk_voice_ticks() - gui_written >= kSaveTicks) {
        gui_written = sdk_voice_ticks();
        writeStatus();
    }
    opxy::platform::barrier();
    gui_posted = false;
}

/// Once a frame: post one worker job when there is something to load or free, or else to write.
void postGui()
{
    bool due = answered &&
               ((status_due && sdk_voice_ticks() - gui_written >= kSaveTicks) || startupSettles());
    for (u32 k = 0; k < slot_count; ++k) {
        due = due || slots[k].asked || slots[k].leaving;
    }
    if (gui_posted || !due) {
        return;
    }
    gui_posted = true;
    stock<void(void*, u32, void (*)(void*), u32)>(OPXY_STOCK(8d4dd728))(nullptr, 0, guiJob, 0);
}
/// The audio role's newest answer, at the start of a GUI frame, before any page draws: a slot it
/// says is active is activated here too; one it refused is wanted no more, its page says why and
/// the worker gives back its blocks. One the GUI role didn't want has a reason that stays. Then a
/// set that changed, or has no answer yet, is sent.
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
            if (s.active || s.reason || s.leaving ||
                (!starts && (!audio || audio >= contract::kResting))) {
                continue;
            }
            const char* shown = nullptr;
            if (starts) {
                shown = activateGui(k);
            } else {
                (wants.sent[k] && audio != kDisagree ? s.refused : s.reason) = audio;
                hideRows(s);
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
                at = put(put(put(put(at, " off shows="), s.id), ": "), kMessages[audio & 31]);
            }
            emit(at);
        }
        if (first) { // extensions are what a start loads, so their services start now
            sdk_input_monitor_startup(); // the saved choice of an extension that monitors the input
            sdk_master_loaded();         // the project's master processor
            noteExtensions();
            emit(put(0, "gui heap used=", heapUsed()));
            writeStatus();
            save(true);
        }
    }
    sendWants();
}
} // namespace
