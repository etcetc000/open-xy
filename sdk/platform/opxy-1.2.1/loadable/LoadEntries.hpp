/// @file
/// @brief The loader's other entry points: startup's events and questions, projects and presets,
/// the frame, the board and the tick.
#pragma once

#include "../audio/AudioOwner.hpp"
#include "../benchmark/Benchmark.hpp"
#include "../project/ProjectCompanion.hpp"
#include "../runtime/Barrier.hpp"
#include "LoadActivate.hpp"
#include "LoadBytes.hpp"
#include "LoadCatalog.hpp"
#include "LoadContract.hpp"
#include "LoadFile.hpp"
#include "LoadFollow.hpp"
#include "LoadLog.hpp"
#include "LoadMessages.hpp"
#include "LoadOnChip.hpp"
#include "LoadPackage.hpp"
#include "LoadPlan.hpp"
#include "LoadRows.hpp"
#include "LoadSlots.hpp"
#include "LoadStatus.hpp"
#include "LoadStock.hpp"

namespace {
/// The GUI processor has drawn its first frame, which is logged once (noteFirstFrame).
bool frame_noted;
/// Logs once, at the first GUI frame, which slots have their record, page and artwork by then.
void noteFirstFrame()
{
    if (frame_noted || audio_role) {
        return;
    }
    frame_noted = true;
    u32 record[kMaskWords] = {};
    u32 page[kMaskWords] = {};
    u32 svg[kMaskWords] = {};
    for (u32 k = 0; k < slot_count; ++k) {
        record[k / 32] |= static_cast<u32>(recordReadyOf(k) == 1) << k % 32;
        page[k / 32] |= static_cast<u32>(readyOf(k) == 1) << k % 32;
        svg[k / 32] |= static_cast<u32>(pages[k].base.svg != nullptr) << k % 32;
    }
    const u32 at = masks(put(0, "first frame t=", sdk_voice_ticks()), " record=", record);
    emit(masks(masks(at, " page=", page), " svg=", svg));
}
/// Logs the catalog's answer for a slot when it changes.
/// @param k The slot.
/// @param id The number the catalog gives it.
/// @param admitted Whether it was admitted.
void noteCatalog(u32 k, u32 id, bool admitted)
{
    const u32 record = recordReadyOf(k) == 1;
    const u32 page = readyOf(k) == 1;
    const u32 svg = pages[k].base.svg != nullptr;
    const u32 code = 1 + admitted + 2 * record + 4 * page + 8 * svg + 16 * (id == slots[k].number);
    if (catalog_seen[k] == code) {
        return;
    }
    catalog_seen[k] = code;
    u32 at = put(put(put(put(0, "catalog t=", sdk_voice_ticks()), " slot=", k), " "), slots[k].id);
    at = put(put(put(at, " id=", id), " record=", record), " page=", page);
    emit(put(put(at, " svg=", svg), admitted ? " admitted" : " refused"));
}
/// Stock's preset scan has asked for a name (sdkLoaderInstalled): it is logged once.
bool presets_noted;

/// The benchmark's look at a loaded machine (Benchmark.cpp sdk_benchmark_loaded; the diagnostic
/// runs on the GUI role, which places the audio parts only preloading): 0 past the last slot; 1
/// when slot k registered and loaded on this role (its ID, engine number and the slot's factory,
/// written when asked); else 2. Never reads a file.
/// @param k The slot.
/// @param id Set to its ID, or null.
/// @param engine Set to its engine number, or null.
/// @param factory Set to its factory, or null.
/// @return 0, 1 or 2 as above.
int benchmarkSlot(u32 k, const char** id, u32* engine, void* (**factory)(u32))
{
    if (k >= slot_count) {
        return 0;
    }
    const Slot& s = slots[k];
    if (s.off || static_cast<int>(s.registered) < 1 || s.reason || !s.active) {
        return 2;
    }
    if (id) {
        *id = s.id;
    }
    if (engine) {
        *engine = s.number;
    }
    if (factory) {
        *factory = kFactories[k];
    }
    return 1;
}
} // namespace

/// Every role's first event fills the searched tables; the audio role's synth initializer (after
/// the built-in engines, never the audio path) prepares and registers every enabled file once and
/// writes its log; the GUI role's screen initializer does the same for its own.
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
void sdkLoaderEvent(u32 kind)
{
    if (kind == EventSynthAudio) {
        audio_role = true;
    }
    record(kind);
    if (kind == EventScreens && !audio_role) {
        guiLoadAll();
        if (kPreload) {
            sdk_benchmark_loaded = benchmarkSlot;
        }
        formatEvents();
        save(true);
        return;
    }
    if (kind != EventSynthAudio || audio_inits++) {
        return;
    }
    loadAll();
    formatEvents();
    save(true, kAudioLog);
}

/// The catalog adapter (startup.cpp.in): 0 when the name is no slot's; else 1 to admit it (its
/// expected number, registered and its page ready; a machine that did not load is admitted too, so
/// its page can say why), -1 to refuse it.
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
int sdkLoaderCatalog(const void* name, u32 id)
{
    for (u32 k = 0; k < slot_count; ++k) {
        if (static_cast<int>(slots[k].registered) >= 1 &&
            sdk_name_matches(&slots[k].record, name)) {
            const bool admitted = id == slots[k].number && readyOf(k) == 1;
            noteCatalog(k, id, admitted);
            return admitted ? 1 : -1;
        }
    }
    return 0;
}
/// Whether a page is a loaded machine's own. A machine that isn't running shows the generic page,
/// which counts too.
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
int sdkLoaderOwned(u32 page)
{
    for (u32 k = 0; k < slot_count; ++k) {
        if (slots[k].page == page && static_cast<int>(slots[k].registered) >= 1) {
            return readyOf(k) == 1;
        }
    }
    return 0;
}
/// The preset check (startup.cpp.in sdk_engine_installed): 1 for the name of every enabled
/// mod the start plans to load, loaded or not. Stock's preset scan runs at boot before the GUI
/// role's screen initializer registers anything, so the answer comes from the plan alone (read here
/// if the scan comes first), never from registration; otherwise every loaded machine's factory
/// presets would be hidden, and with them its folder in the instrument browser.
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
int sdkLoaderInstalled(const void* name)
{
    if (!contract_read) {
        startLog();
        readContract();
    }
    if (!presets_noted) { // when the scan asks, relative to registration
        presets_noted = true;
        u32 registered = 0;
        for (u32 k = 0; k < slot_count; ++k) {
            registered += static_cast<int>(slots[k].registered) >= 1;
        }
        record(EventPresets, slot_count | registered << 16);
    }
    for (u32 k = 0; k < slot_count; ++k) {
        if (slots[k].off) {
            continue; // a machine turned off hides its presets
        }
        Record r = {};
        r.name = slots[k].id;
        if (sdk_name_matches(&r, name)) {
            return 1;
        }
        r.name = slots[k].name; // the descriptor's name, once read
        if (sdk_name_matches(&r, name)) {
            return 1;
        }
    }
    return 0;
}

/// The SVG reader's call in svg_loader (8d56d6b6): see parseSvg.
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
const void* sdkLoaderSvg(const char* path)
{
    const char* name = path;
    for (const char* c = path; *c; ++c) {
        if (*c == '/') {
            name = c + 1;
        }
    }
    if (art_slot >= slot_count && !sameText(name, kAsset)) {
        return stock<const void*(const char*)>(OPXY_STOCK(8d5f2400))(path);
    }
    const void* const document = parseSvg(art_slot);
    return document ? document : stock<const void*(const char*)>(OPXY_STOCK(8d5f2400))(path);
}
/// db2's read of content/op1_factory.json (8d4e06e4, read_json 8c042490): see catalogSplice.
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
u32 sdkLoaderFactoryJson(const char* path, void* out)
{
    char* text = nullptr;
    u32 n = 0;
    u32 listed = 0;
    if (contentSlots()) {
        for (u32 k = 0; k < slot_count; ++k) {
            contentScan(k), listed += slots[k].listed;
        }
        text = listed ? static_cast<char*>(heapTake(listed * 112)) : nullptr;
    }
    for (u32 k = 0; text && k < slot_count; ++k) {
        const Slot& s = slots[k];
        if (!s.listed) {
            continue;
        }
        for (const char* c = ",{\"type\":\""; *c;) {
            text[n++] = *c++;
        }
        for (u32 i = 0; i < 16 && s.name[i]; ++i) {
            text[n++] = s.name[i];
        }
        for (const char* c = "\",\"default_params\":["; *c;) {
            text[n++] = *c++;
        }
        for (u32 i = 0; i < 8; ++i) {
            char digits[8];
            u32 d = 0;
            u32 v = s.params[i];
            do {
                digits[d++] = static_cast<char>('0' + v % 10), v /= 10;
            } while (v);
            while (d) {
                text[n++] = digits[--d];
            }
            text[n++] = i < 7 ? ',' : ']';
        }
        text[n++] = '}';
    }
    catalog_text = text;
    catalog_bytes = n;
    catalog_file = nullptr;
    catalog_spliced = false;
    catalog_on = n != 0;
    const u32 result = stock<u32(const char*, void*)>(OPXY_STOCK(8c042490))(path, out);
    catalog_on = false;
    if (text) {
        heapGive(text);
    }
    emit(put(put(put(0, "catalog entries=", listed), " bytes=", n), catalog_spliced ? " spliced"
                                                                    : n             ? " not spliced"
                                                                                    : ""));
    return result;
}

/// A project deserialized into the inactive buffer (GUI): which slots it uses, after its
/// companion, and what the companion reader made of it (a project saved since by stock keeps
/// stock's numbers: Prism for every engine above 32).
/// No track scan here: stock's track_engine asserts while a project is being deserialized.
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
void sdkLoaderProject(void* project)
{
    u32 count = 0;
    for (u32 w = 0; w < kMaskWords; ++w) {
        project_uses[w] = 0;
    }
    for (u32 k = 0; k < slot_count; ++k) {
        if (uses(static_cast<const unsigned char*>(project), slots[k].number)) {
            project_uses[k / 32] |= 1u << k % 32, ++count;
        }
    }
    record(EventProject, count, sdk_companion_outcome);
    formatEvents();
    save(true);
}

/// Once a GUI frame: events, status lines, and the log written every few seconds.
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
void sdkLoaderFrame()
{
    formatEvents();
    noteFirstFrame();
    status();
    followAudio();
    save(false);
}

/// Stock's board receiver, default case (8d5b18c4): the loader's message (kBoardMessage),
/// its chunks taken the first time (contract::take) and each whole message counted; every
/// other type goes to stock's handler (8d5aeb58) unchanged. The audio role takes the GUI
/// role's results; the GUI role, the audio role's answer.
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
u32 sdkLoaderBoard(void* board, const unsigned char* message)
{
    if (!message || message[2] != kBoardMessage) {
        return stock<u32(void*, const unsigned char*)>(OPXY_STOCK(8d5aeb58))(board, message);
    }
    const u32 size = message[3];
    const unsigned char* m = message + 4;
    if (size && (m[0] == kResults || m[0] == kAnswer)) {
        const u32 per = m[0] == kResults ? kResultBytes : 1;
        if (contract::take(assembly, m, size, received, per, kSlots, !heard)) {
            opxy::platform::barrier();
            heard = heard + 1;
        }
    }
    return 0;
}

// Where each active slot's code runs (sdkL2Where: kWhere), checked every kWatchTicks (about
// 170 ms) once agreed; a value seen twice in a row that differs from the last logged one is
// logged by a job (l2Job: "l2 t=<ticks> slot <k> <id> runs=<where>"), so the audio log says
// when a loaded synth runs from L2 and when from RAM, and why.
/// Names in the status file for where a machine's code runs, by sdkL2Where's result.
const char* const kWhere[] = {"ram-no-l2-loader", "ram-no-blob", "l2", "ram", "ram-l2-full"};
/// Voice ticks between two looks at where the blobs are (l2Watch), about a sixth of a second.
const u32 kWatchTicks = 512;
/// When l2Watch last looked, in voice ticks.
static u32 l2Checked;
/// Logs each slot whose code has moved to or from on-chip memory, and saves the log (audio
/// role, on the worker).
static void l2Job(void*)
{
    for (u32 k = 0; k < slot_count; ++k) {
        if (l2_seen[k] == l2_logged[k]) {
            continue;
        }
        l2_logged[k] = l2_seen[k];
        emit(put(
            put(put(put(put(put(0, "l2 t=", sdk_voice_ticks()), " slot ", k), " "), slots[k].id),
                " runs="),
            kWhere[(l2_seen[k] - 1) % 5]));
    }
    save(true, kAudioLog);
    opxy::platform::barrier();
    job_posted = false;
}
/// Notes where each active slot's code runs, for the log.
/// @return Whether one moved and stayed there for two looks, so that l2Job has something to
/// log.
static bool l2Watch()
{
    const u32 now = sdk_voice_ticks();
    if (now - l2Checked < kWatchTicks) {
        return false;
    }
    l2Checked = now;
    bool changed = false;
    for (u32 k = 0; k < slot_count; ++k) {
        const Slot& s = slots[k];
        if (!s.active || s.l2Added != ll::kAdded) {
            continue;
        }
        const u32 where = sdkL2Where(s.number, 0) + 1; // 0: not checked yet
        changed = changed || (where == l2_seen[k] && where != l2_logged[k]);
        l2_seen[k] = where;
    }
    return changed;
}

/// A worker job on the audio processor, once the start has proved good: deletes the startup marker,
/// so the next start counts no failed attempt.
static void startupCompleteJob(void*)
{
    const bool cleared = fileUnlink(kStarting);
    startup_state = cleared ? StartupReady : StartupClearFailed;
    if (cleared) {
        startup_attempts = 0;
    }
    emit(put(0, cleared ? "startup marker cleared" : "startup marker could not be cleared"));
    writeStatus();
    save(true, kAudioLog);
    opxy::platform::barrier();
    job_posted = false;
}

/// The audio role's background tick (sdk_loader_tick_hook): once its machines are prepared,
/// a job to decide (agreeJob) when the GUI role's results came or kAudioWait passed without
/// them, and again to answer any results message after that. Once answered, the startup
/// marker can be cleared and the L2 watch delivers changes. Disk I/O stays in worker jobs.
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
void sdkLoaderTick()
{
    if (!prepared || job_posted) {
        return;
    }
    void (*job)(void*) = &agreeJob;
    if (decided && heard == handled) {
        if (startup_state == StartupPending &&
            contract::startupComplete(startup_agreed, startup_agreed_at, sdk_voice_ticks())) {
            job = &startupCompleteJob;
        } else {
            if (!l2Enabled() || !l2Watch()) {
                return;
            }
            job = &l2Job;
        }
    } else if (!decided && !heard && sdk_voice_ticks() - prepared_at < kAudioWait) {
        return;
    }
    job_posted = true;
    stock<void(void*, u32, void (*)(void*), u32)>(OPXY_STOCK(8d4dd728))(nullptr, 0, job, 0);
}
