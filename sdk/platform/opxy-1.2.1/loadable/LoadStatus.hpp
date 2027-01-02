/// @file
/// @brief When a processor writes its log and status, and the status file.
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

// BEGIN writes
// When a role writes its status file and log, on the worker that also loads: once nothing has
// changed for kQuiet, and kLongest after the first change at the latest. Whatever changes writes a
// line.
/// @var kQuiet
/// 2 seconds, in voice ticks.
/// @var kLongest
/// 30 seconds, in voice ticks.
const u32 kQuiet = 2 * kTicksPerSecond, kLongest = 30 * kTicksPerSecond;
/// Decides when a processor's changed log and status are due to be written.
struct Writes {
    /// @var seen
    /// The count of log lines at the last look, which shows that something changed.
    /// @var changedAt
    /// The voice tick of the newest change.
    /// @var since
    /// The voice tick of the first change not yet written.
    u32 seen, changedAt, since;
    /// Something is waiting to be written.
    bool waiting;
    /// Look again, on every tick or frame.
    /// @param now The voice tick.
    /// @param changed Whether anything is unwritten.
    /// @param count The log's line count.
    /// @return Whether to write now.
    bool due(u32 now, bool changed, u32 count)
    {
        if (!changed) {
            return waiting = false;
        }
        if (!waiting) {
            since = now;
        }
        if (!waiting || seen != count) {
            changedAt = now;
        }
        waiting = true;
        seen = count;
        return now - changedAt >= kQuiet || late(now);
    }
    /// Whether the first change has waited for kLongest.
    /// @param now The voice tick.
    /// @return True when the write must not give way any more.
    bool late(u32 now) const
    {
        return now - since >= kLongest;
    }
};

// END writes
/// This processor's.
Writes writes;
/// Whether the status file has a change to write. The GUI processor's waits for the first answer.
/// @return True when it has.
bool statusWaits()
{
    return status_due && (audio_role || answered);
}
/// Whether to post writeJob now.
/// @param now The voice tick.
/// @return True when the log or status is due.
bool writesDue(u32 now)
{
    return writes.due(now, statusWaits() || (saved != used && !log_off), lines);
}
/// Whether a load is waiting for the worker (LoadEntries.hpp).
/// @return True when one is.
bool loadWaits();
/// bg_worker: gives way to a load, unless it is late already.
void writeJob(void*)
{
    const bool late = writes.late(sdk_voice_ticks());
    if (late || (writes.seen == lines && !loadWaits())) {
        bool (*const stop)() = late ? nullptr : loadWaits;
        if (statusWaits()) {
            writeStatus(stop);
        }
        if (audio_role) {
            formatEvents();
        }
        if (!stop || !stop()) {
            save(stop);
        }
    }
    opxy::platform::barrier();
    job_posted = false;
}

// Each role's state: logs/status-audio.json once the audio role has done the first
// wanted set, logs/status-gui.json once the GUI role has followed the answer, and again after a
// change (Writes). Per mod: loaded or accelerated (its L2 blob added), resting (not loaded now),
// off (not enabled, no modules this start, no number), skipped (after a crash) or refused, with the
// reason's number and name (docs/loadable.md); the audio role's also lists the installed packages,
// and where each active machine's code runs as this is written (sdkL2Where: kWhere).
/// Names in the status file for where a machine's code runs, by sdkL2Where's result.
const char* const kWhere[] = {"ram-no-l2-loader", "ram-no-blob", "l2", "ram", "ram-l2-full"};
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
    if (reason == 22 || reason == 25 || reason == contract::kNoNumber) {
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
      << "\", \"reason\": " << reason << ", \"why\": \"" << (reason ? kWhy[reason & 63] : "");
    if ((reason == 21 || reason == 27 || reason == kMissingExport || reason == contract::kConflict) &&
        need[0]) {
        w << ":";
        for (u32 i = 0; i < 31 && need[i]; ++i) {
            const char c[2] = {need[i] == '"' || need[i] == '\\' ? '?' : need[i], 0};
            w << c;
        }
    }
    w << "\"";
}
/// Write this processor's status file, on the worker. One given up stays due.
/// @param stop Asked before every piece whether to give up, or null.
void writeStatus(bool (*stop)())
{
    status_due = false;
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
      << ", \"numbers_given\": " << numbers_given << ", \"numbers_moved\": " << numbers_moved
      << ", \"startup\": \"" << kStartupStates[startup_state]
      << "\", \"startup_attempts\": " << startup_attempts
      << (audio_role ? ", \"agreed\": " : ", \"answered\": ")
      << ((audio_role ? compared : answered) ? "true" : "false") << ", \"heap\": " << heapUsed()
      << ", \"heap_budget\": " << heapBudget() << ", \"budget_used\": " << countedNow(false)
      << ", \"gui_budget\": " << guiBudget() << ", \"gui_used\": " << countedNow(true)
      << ", \"slot_block\": " << slot_block_bytes << ",\n\"modules\": {\n";
    for (u32 k = 0; k < slot_count; ++k) {
        const Slot& s = slots[k];
        // One that isn't on says so here, installed or not: managers tell by 22 what was on.
        statusRow(w, s.id, s.off == 1 ? 22 : why(s), s.active, audio_role && s.l2Entry, s.need);
        w << ", \"" << contract::kPoolNames[s.pool] << "\": " << s.number
          << ", \"page\": " << s.page << ", \"crc32\": \"";
        w.hex(s.crc) << "\", \"heap\": " << s.heap << ", \"counted\": " << s.counted
                     << ", \"counted_gui\": " << s.countedGui;
        if (audio_role && s.active &&
            (s.pool == contract::Engines || s.pool == contract::Effects)) {
            w << ", \"runs\": \""
              << (s.l2Entry ? kWhere[sdkL2Where(s.l2Entry, blobOf(s)) % 5] : "ram") << "\"";
        }
        if (!audio_role) {
            const char* display = why(s) || s.extension                ? "none"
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
    const bool written =
        w.ok && writeWhole(audio_role ? kStatusAudio : kStatusGui, json, w.used, stop);
    heapGive(json);
    if (w.ok && gave_way) {
        status_due = true;
        return;
    }
    const opxy::platform::InterruptsMasked masked;
    emit(put(put(put(0, "status written t=", sdk_voice_ticks()), " bytes=", w.used),
             written ? " ok" : " failed"));
}
} // namespace
