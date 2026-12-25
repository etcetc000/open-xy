/// @file
/// @brief The status file each processor writes.
#pragma once

#include "../runtime/Barrier.hpp"
#include "../runtime/CodeCache.hpp"
#include "LoadActivate.hpp"
#include "LoadContract.hpp"
#include "LoadHeap.hpp"
#include "LoadLog.hpp"
#include "LoadMessages.hpp"
#include "LoadOnChip.hpp"
#include "LoadPages.hpp"
#include "LoadPart.hpp"
#include "LoadPlan.hpp"
#include "LoadRows.hpp"
#include "LoadSlots.hpp"
#include "LoadStock.hpp"

namespace {
/// Each role's result this start: logs/status-audio.json once the audio
/// role has decided, logs/status-gui.json once the GUI role has followed the answer. Per mod:
/// loaded or accelerated (its L2 blob added), off (not enabled, no modules this start, no
/// number), skipped (after a crash) or refused, with the reason's number and name
/// (docs/loadable.md); the audio role's also lists the installed packages.
/// @param reason Why it isn't loaded, or 0.
/// @param accelerated Whether its on-chip blob is added.
/// @return The state.
const char* stateOf(u32 reason, bool accelerated)
{
    if (!reason) {
        return accelerated ? "accelerated" : "loaded";
    }
    if (reason == 22 || reason == 25 || reason == kNoNumber) {
        return "off";
    }
    return reason == 24 ? "skipped" : "refused";
}
/// Writes the name of a reason, and what is missing after a colon for the reasons that say so.
/// @param w The output.
/// @param reason The reason, or 0 for no text.
/// @param need The missing service or import; a quote or backslash in it becomes `?`.
void putWhy(contract::Out& w, u32 reason, const char* need)
{
    contract::putText(w, reason ? kWhy[reason & 31] : "");
    if ((reason == 21 || reason == 27) && need[0]) {
        contract::putText(w, ":");
        for (u32 i = 0; i < 31 && need[i]; ++i) {
            const char c[2] = {need[i] == '"' || need[i] == '\\' ? '?' : need[i], 0};
            contract::putText(w, c);
        }
    }
}
/// Writes this processor's status file, on the worker. Without memory for it, nothing is
/// written.
void writeStatus()
{
    const u32 room = 4096 + 256 * (slot_count + left_count) + 24 * installed_count;
    char* const json = static_cast<char*>(heapTake(room));
    if (!json) {
        return;
    }
    contract::Out w{json, 0, room, true};
    contract::putText(w,
                      "{\"schema\": \"open-xy.status\", \"schema_version\": 1, \"processor\": \"");
    contract::putText(w, audio_role ? "audio" : "gui");
    contract::putText(w, "\", \"contract\": 1, \"format\": ");
    contract::putNumber(w, kStandardMax);
    contract::putText(w, ", \"imports\": {\"");
    contract::putText(w, kImport);
    contract::putText(w, "\": \"");
    contract::putNumber(w, kAbiMajor);
    contract::putText(w, ".");
    contract::putNumber(w, kAbiMinor);
    contract::putText(w, "\"}, \"os\": \"");
    contract::putText(w, kOs);
    contract::putText(w, "\",\n\"capabilities\": [");
    bool first = true;
    for (u32 i = 0; i < sdk_loader_capability_count; ++i) {
        const char* c = sdk_loader_capabilities[i];
        contract::putText(w, first ? "\"" : ", \"");
        contract::putText(w, c);
        contract::putText(w, "\"");
        first = false;
    }
    contract::putText(w, "],\n\"settings\": \"");
    contract::putText(w, contract::kHows[settings_how]);
    contract::putText(w, "\", \"next_start\": \"");
    contract::putText(w, contract::kHows[next_start_how]);
    contract::putText(w, "\", \"state\": \"");
    contract::putText(w, contract::kHows[state_how]);
    contract::putText(w, noModules ? "\", \"no_modules\": true" : "\", \"no_modules\": false");
    contract::putText(w, ", \"numbers_given\": ");
    contract::putNumber(w, numbers_given);
    contract::putText(w, ", \"numbers_moved\": ");
    contract::putNumber(w, numbers_moved);
    contract::putText(w, ", \"startup\": \"");
    contract::putText(w, kStartupStates[startup_state]);
    contract::putText(w, "\", \"startup_attempts\": ");
    contract::putNumber(w, startup_attempts);
    contract::putText(w, audio_role ? ", \"agreed\": " : ", \"answered\": ");
    contract::putText(w, (audio_role ? decided : answered) ? "true" : "false");
    contract::putText(w, ", \"heap\": ");
    contract::putNumber(w, heapUsed());
    contract::putText(w, ", \"heap_budget\": ");
    contract::putNumber(w, heapBudget());
    contract::putText(w, ", \"budget_used\": ");
    contract::putNumber(w, budget_used);
    contract::putText(w, ", \"gui_budget\": ");
    contract::putNumber(w, guiBudget());
    contract::putText(w, ", \"gui_used\": ");
    contract::putNumber(w, gui_used);
    contract::putText(w, ", \"slot_block\": ");
    contract::putNumber(w, slot_block_bytes);
    contract::putText(w, ",\n\"modules\": {\n");
    for (u32 k = 0; k < slot_count; ++k) {
        const Slot& s = slots[k];
        const bool accelerated = audio_role && (s.active || s.running) && s.l2Added == ll::kAdded;
        contract::putText(w, "  \"");
        contract::putId(w, s.id);
        contract::putText(w, "\": {\"state\": \"");
        contract::putText(w, stateOf(s.reason, accelerated));
        contract::putText(w, "\", \"reason\": ");
        contract::putNumber(w, s.reason);
        contract::putText(w, ", \"why\": \"");
        putWhy(w, s.reason, s.need);
        contract::putText(w, "\", \"");
        contract::putText(w, contract::kPoolNames[s.pool]);
        contract::putText(w, "\": ");
        contract::putNumber(w, s.number);
        contract::putText(w, ", \"page\": ");
        contract::putNumber(w, s.page);
        contract::putText(w, ", \"crc32\": \"");
        contract::putCrc(w, s.crc);
        contract::putText(w, "\", \"heap\": ");
        contract::putNumber(w, s.heap);
        contract::putText(w, ", \"counted\": ");
        contract::putNumber(w, s.counted);
        contract::putText(w, ", \"counted_gui\": ");
        contract::putNumber(w, s.countedGui);
        if (s.reason == kOverBudget) {
            contract::putText(w, ", \"over\": \"");
            contract::putText(w, kHeapNames[budget_over]);
            contract::putText(w, "\"");
        }
        if (!audio_role) {
            contract::putText(w, s.reason                             ? ", \"display\": \"none\""
                                 : s.made && !s.made->register_screen ? ", \"display\": \"stock\""
                                 : s.made || displays[k].record ? ", \"display\": \"part\""
                                                                : ", \"display\": \"generic\"");
        }
        contract::putText(w, k + 1 < slot_count || left_count ? "},\n" : "}\n");
    }
    for (u32 k = 0; k < left_count; ++k) {
        contract::putText(w, "  \"");
        contract::putId(w, left_out[k]);
        contract::putText(w, "\": {\"state\": \"");
        contract::putText(w, stateOf(left_reason[k], false));
        contract::putText(w, "\", \"reason\": ");
        contract::putNumber(w, left_reason[k]);
        contract::putText(w, ", \"why\": \"");
        putWhy(w, left_reason[k], "");
        contract::putText(w, k + 1 < left_count ? "\"},\n" : "\"}\n");
    }
    contract::putText(w, "}");
    if (audio_role) {
        contract::putText(w, ",\n\"installed\": [");
        for (u32 k = 0; k < installed_count; ++k) {
            contract::putText(w, k ? ", \"" : "\"");
            contract::putId(w, installed[k]);
            contract::putText(w, "\"");
        }
        contract::putText(w, "]");
    }
    contract::putText(w, "}\n");
    const bool written = w.ok && writeWhole(audio_role ? kStatusAudio : kStatusGui, json, w.used);
    heapGive(json);
    emit(put(put(0, "status written bytes=", w.used), written ? " ok" : " failed"));
}

// Diagnostics for the menu: which slots' records are ours, pages ready and artwork
// loaded (bit k each), once at the first frame; and each slot's catalog decision with
// those parts, whenever it changes.
} // namespace
