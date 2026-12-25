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
#include "LoadWanted.hpp"

namespace {
/// The audio role's newest answer, at the start of a GUI frame, before any page draws: a slot it
/// says is active is activated here too; one it refused gives back its blocks, and its page says
/// why. With no answer within kGuiWait every slot is refused. Then a set that changed, or has no
/// answer yet, is sent.
void followAudio()
{
    const bool heard = newest.heard != handled;
    handled = newest.heard;
    const bool silent = sent && !answered && !heard && sdk_voice_ticks() - sent_at >= kGuiWait;
    if (silent || (heard && wants.answered(newest))) {
        const bool first = !answered;
        bool activated = false;
        bool refused = false;
        answered = true;
        const u32 count = silent ? 0 : newest.total;
        if (first) {
            emit(put(put(0, "answer t=", sdk_voice_ticks()),
                     silent ? " none slots=" : " slots=", count));
        }
        for (u32 k = 0; k < slot_count; ++k) {
            Slot& s = slots[k];
            const u32 audio = k < count ? newest.rows[k] : kDisagree;
            const bool starts = !s.reason && !s.active && audio == contract::kActive;
            const bool refuses =
                !s.active && (s.reason ? first : audio && audio < contract::kResting);
            if (!starts && !refuses) {
                continue;
            }
            const char* shown = nullptr;
            if (starts) {
                shown = activateGui(k);
                activated = true;
            } else {
                descs[k] = nullptr;
                kept[k] = nullptr;
                giveBack(s); // logs each block (emit): before this slot's line
                if (!s.reason) {
                    s.reason = audio;
                }
                if (silent) {
                    wants.want(k, false);
                }
                refused = true;
            }
            u32 at = put(put(put(put(0, "gui slot ", k), " "), s.id), " audio reason=", audio);
            if (starts) {
                at = put(at, shown                ? shown
                             : displays[k].record ? " active display=part"
                                                  : " active display=generic");
                if (s.l2Entry) {
                    at = put(at, " l2-added=1"); // preloading
                }
            } else {
                at = put(put(put(put(at, " off shows="), s.id), ": "), kMessages[s.reason & 31]);
                if (s.reason == contract::kConflict) {
                    at = put(put(at, " "), s.need);
                }
            }
            emit(at);
        }
        if (activated) {
            giveSavedStates();
        }
        if (first) {
            sdk_input_monitor_startup(); // the saved choice of an extension that monitors the input
            sdk_master_loaded();         // the project's master processor
            noteExtensions();
            emit(put(0, "gui heap used=", heapUsed()));
        }
        if (first || refused) {
            writeStatus();
        }
        if (first || activated || refused) {
            save(true);
        }
    }
    sendWants();
}
} // namespace
