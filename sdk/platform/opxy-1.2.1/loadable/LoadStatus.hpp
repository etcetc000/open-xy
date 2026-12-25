/// @file
/// @brief The status file each processor writes.
#pragma once

#include "../runtime/Barrier.hpp"
#include "../runtime/CodeCache.hpp"
#include "LoadActivate.hpp"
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
#include "LoadWanted.hpp"

namespace {
// Each role's result this start: logs/status-audio.json once the audio role has done the first
// wanted set, logs/status-gui.json once the GUI role has followed the answer. Per mod: loaded or
// accelerated (its L2 blob added), resting (not wanted, or not started), off (not enabled, no
// modules this start, no number), skipped (after a crash) or refused, with the reason's number
// and name (docs/loadable.md); the audio role's also lists the installed packages.
/// A mod's state as the status file names it.
/// @param reason Why it isn't here, or 0.
/// @param active Whether it is in use on this processor.
/// @param accelerated Whether its on-chip blob is added.
/// @return The name.
const char* stateOf(u32 reason, bool active, bool accelerated)
{
    if (!reason && !active) {
        return "resting";
    }
    if (!reason) {
        return accelerated ? "accelerated" : "loaded";
    }
    if (reason == 22 || reason == 25 || reason == kNoNumber) {
        return "off";
    }
    return reason == 24 ? "skipped" : "refused";
}
/// Write a mod's entry up to its "why", leaving the object open.
/// @param w The output.
/// @param id The mod's ID.
/// @param reason Why it isn't here, or 0.
/// @param active Whether it is in use on this processor.
/// @param accelerated Whether its on-chip blob is added.
/// @param need The missing service or the conflicting mod, for the reasons that name one.
void statusRow(contract::Out& w, const char* id, u32 reason, bool active, bool accelerated,
               const char* need)
{
    w << "  \"" << id << "\": {\"state\": \"" << stateOf(reason, active, accelerated)
      << "\", \"reason\": " << reason << ", \"why\": \"" << (reason ? kWhy[reason & 31] : "");
    if ((reason == 21 || reason == 27 || reason == contract::kConflict) && need[0]) {
        w << ":";
        for (u32 i = 0; i < 31 && need[i]; ++i) {
            const char c[2] = {need[i] == '"' || need[i] == '\\' ? '?' : need[i], 0};
            w << c;
        }
    }
    w << "\"";
}
/// Writes this processor's status file, on the worker. Without memory for it, nothing is
/// written.
void writeStatus()
{
    const u32 room = 4096 + 256 * (slot_count + left_count) + 28 * installed_count;
    char* const json = static_cast<char*>(heapTake(room));
    if (!json) {
        return;
    }
    contract::Out w{json, 0, room, true};
    w << "{\"schema\": \"open-xy.status\", \"schema_version\": 1, \"processor\": \""
      << (audio_role ? "audio" : "gui") << "\", \"contract\": 1, \"format\": " << kStandardMax
      << ", \"imports\": {\"" << kImport << "\": \"" << kAbiMajor << "." << kAbiMinor
      << "\"}, \"os\": \"" << kOs << "\",\n\"capabilities\": [";
    for (u32 i = 0; i < sdk_loader_capability_count; ++i) {
        w << (i ? ", \"" : "\"") << sdk_loader_capabilities[i] << "\"";
    }
    w << "],\n\"settings\": \"" << contract::kHows[settings_how] << "\", \"next_start\": \""
      << contract::kHows[next_start_how] << "\", \"state\": \"" << contract::kHows[state_how]
      << "\", \"no_modules\": " << (noModules ? "true" : "false")
      << ", \"numbers_given\": " << numbers_given;
    if (audio_role) {
        w << ", \"startup\": \"" << kStartupStates[startup_state]
          << "\", \"startup_attempts\": " << startup_attempts;
    }
    w << (audio_role ? ", \"agreed\": " : ", \"answered\": ")
      << ((audio_role ? compared : answered) ? "true" : "false") << ", \"heap\": " << heapUsed()
      << ", \"heap_budget\": " << heapBudget() << ", \"budget_used\": " << budget_used
      << ", \"gui_budget\": " << guiBudget() << ", \"gui_used\": " << gui_used
      << ", \"slot_block\": " << slot_block_bytes << ",\n\"modules\": {\n";
    for (u32 k = 0; k < slot_count; ++k) {
        const Slot& s = slots[k];
        statusRow(w, s.id, s.reason, s.active, audio_role && s.l2Entry, s.need);
        w << ", \"" << contract::kPoolNames[s.pool] << "\": " << s.number
          << ", \"page\": " << s.page << ", \"crc32\": \"";
        w.hex(s.crc) << "\", \"heap\": " << s.heap << ", \"counted\": " << s.counted
                     << ", \"counted_gui\": " << s.countedGui;
        if (s.reason == kOverBudget) {
            w << ", \"over\": \"" << kHeapNames[budget_over] << "\"";
        }
        if (!audio_role) {
            const char* display = s.reason || s.extension              ? "none"
                                  : s.made && !s.made->register_screen ? "stock"
                                  : s.made || displays[k].record       ? "part"
                                                                       : "generic";
            w << ", \"display\": \"" << display << "\"";
        }
        w << (k + 1 < slot_count || left_count ? "},\n" : "}\n");
    }
    for (u32 k = 0; k < left_count; ++k) {
        statusRow(w, left_out[k], left_reason[k], false, false, "");
        w << (k + 1 < left_count ? "},\n" : "}\n");
    }
    w << "}";
    if (audio_role) {
        w << ",\n\"installed\": [";
        for (u32 k = 0; k < installed_count; ++k) {
            w << (k ? ", \"" : "\"") << installed[k] << "\"";
        }
        w << "]";
    }
    w << "}\n";
    const bool written = w.ok && writeWhole(audio_role ? kStatusAudio : kStatusGui, json, w.used);
    heapGive(json);
    emit(put(put(0, "status written bytes=", w.used), written ? " ok" : " failed"));
}

// Diagnostics for the menu: which slots' records are ours, pages ready and artwork
// loaded (bit k each), once at the first frame; and each slot's catalog decision with
// those parts, whenever it changes.
} // namespace
