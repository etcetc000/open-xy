/// @file
/// @brief What the GUI processor does with the audio processor's answers.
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

namespace {
/// The audio role's answer, or none within kGuiWait, at the start of a GUI frame, before any page
/// draws: a slot it says is active shows its part's page; every other one gives back its blocks,
/// and its page says why.
void followAudio()
{
    if (answered || !sent) {
        return;
    }
    const bool answerHeard = heard != 0;
    if (!answerHeard && sdk_voice_ticks() - sent_at < kGuiWait) {
        return;
    }
    answered = true;
    const u32 count = answerHeard ? assembly.got : 0;
    emit(put(put(0, "answer t=", sdk_voice_ticks()),
             answerHeard ? " slots=" : " none slots=", count));
    for (u32 k = 0; k < slot_count; ++k) {
        Slot& s = slots[k];
        const u32 audio = k < count ? received[k] : kDisagree;
        const bool active = !s.reason && !audio;
        u32 added = 0;
        const char* shown = nullptr;
        if (active) {
            if (kPreload) {
                loaded::bySlot[k] = s.machine;
            }
            // Preloading, the benchmark's loads take its blob into L2 on this role too
            // (L2Loader.cpp sdkL2Add).
            if (kPreload && s.l2) {
                added = addL2(s);
            }
            if (kept[k]) {
                showPart(k);
            }
            if (s.made) {
                activateMachine(s);
                shown = !s.made->register_screen ? " active display=stock"
                        : showMachine(k)         ? " active display=part"
                                                 : " active display=failed";
            }
            if (s.extension) {
                sdkExtensionsActivate(s.number);
                s.running = true;
                heapHold(s.countedGui - s.counted); // its artwork's
                if (s.extension->sites) {
                    switchSites();
                }
                shown = " active";
            }
        } else {
            stopControl(k);
            descs[k] = nullptr;
            kept[k] = nullptr;
            giveBack(s); // logs each block (emit): before this slot's line
            if (!s.reason) {
                s.reason = audio;
            }
        }
        u32 at = put(put(put(put(0, "gui slot ", k), " "), s.id), " audio reason=", audio);
        if (active) {
            at = put(at, shown                ? shown
                         : displays[k].record ? " active display=part"
                                              : " active display=generic");
            if (kPreload && s.l2) {
                at = put(at, " l2-added=", added);
            }
        } else {
            at = put(put(put(put(at, " off shows="), s.id), ": "), kMessages[s.reason & 31]);
            if (s.reason == contract::kConflict) {
                at = put(put(at, " "), s.need);
            }
        }
        emit(at);
    }
    settled = true;
    giveSavedStates();
    sdk_input_monitor_startup(); // the saved choice of an extension that monitors the input
    sdk_master_loaded();         // the project's master processor
    noteExtensions();
    emit(put(0, "gui heap used=", heapUsed()));
    writeStatus();
    save(true);
}
} // namespace
