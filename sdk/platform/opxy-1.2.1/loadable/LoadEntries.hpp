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
#include "LoadFile.hpp"
#include "LoadFollow.hpp"
#include "LoadGui.hpp"
#include "LoadLeaving.hpp"
#include "LoadLog.hpp"
#include "LoadMessages.hpp"
#include "LoadPlan.hpp"
#include "LoadRows.hpp"
#include "LoadSlots.hpp"
#include "LoadStandIns.hpp"
#include "LoadStatus.hpp"
#include "LoadStock.hpp"
#include "LoadWanted.hpp"

namespace {
/// The GUI processor has drawn a frame (sdkLoaderFrame), so what is wanted is sent and waitLoaded
/// can wait for it.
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
    for (u32 k = 0; k < slot_count; ++k) {
        record[k / 32] |= static_cast<u32>(recordReadyOf(k) == 1) << k % 32;
        page[k / 32] |= static_cast<u32>(readyOf(k) == 1) << k % 32;
    }
    emit(masks(masks(put(0, "first frame t=", sdk_voice_ticks()), " record=", record),
               " page=", page));
}
/// Logs the catalog's answer for a slot when it changes.
/// @param k The slot.
/// @param id The number the catalog gives it.
/// @param admitted Whether it was admitted.
void noteCatalog(u32 k, u32 id, bool admitted)
{
    if (!catalog_seen || full || log_off) {
        return;
    }
    const u32 record = recordReadyOf(k) == 1;
    const u32 page = readyOf(k) == 1;
    const u32 code = 1 + admitted + 2 * record + 4 * page + 8 * (id == slots[k].number);
    if (catalog_seen[k] == code) {
        return;
    }
    catalog_seen[k] = code;
    u32 at = put(put(put(put(0, "catalog t=", sdk_voice_ticks()), " slot=", k), " "), slots[k].id);
    at = put(put(put(at, " id=", id), " record=", record), " page=", page);
    emit(put(at, admitted ? " admitted" : " refused"));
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
    const bool synth =
        loaded::bySlot[k] || (s.running && s.kind && s.kind->code == contract::kWhole);
    if (!s.registered || s.reason || !synth) {
        return 2;
    }
    if (id) {
        *id = s.id;
    }
    if (engine) {
        *engine = s.number;
    }
    if (factory) {
        *factory =
            reinterpret_cast<void* (*)(u32)>(kFactories[k]); // a synth's takes the index alone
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
        if (slots[k].pool == contract::Engines && slots[k].registered &&
            sdk_name_matches(&slots[k].record, name)) {
            const bool admitted = id == slots[k].number && readyOf(k) == 1;
            noteCatalog(k, id, admitted);
            return admitted ? 1 : -1;
        }
    }
    return 0;
}
/// Take the stock record a placed machine registers. placeMachine reads it from offered_record, and
/// registers the slot's own record instead.
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
int sdkLoaderRegisterEngine(const Record* record)
{
    offered_record = const_cast<Record*>(record);
    return 1;
}
/// The same for an effect's record.
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
int sdkLoaderRegisterEffect(const Record* record)
{
    return sdkLoaderRegisterEngine(record);
}
/// A part's own page is ready once it has its place. The compositor asks before it names the
/// frame's page, which is what loads the artwork (showPage), so a page that waited for that would
/// never show.
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
int sdkLoaderScreenReady(const Record* record, const opxy::platform::Screen* screen)
{
    return reinterpret_cast<const char*>(stock_screen_slots[value(record->page)]) == screen->state;
}
/// Whether a page is a loaded machine's own. A machine that isn't running shows the generic page,
/// which counts too.
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
int sdkLoaderOwned(u32 page)
{
    for (u32 k = 0; k < slot_count; ++k) {
        if (slots[k].page == page && slots[k].pool != contract::Players && slots[k].registered) {
            return readyOf(k) == 1 && (!slots[k].running || slots[k].made->page);
        }
    }
    return 0;
}
/// When a slot has this engine number and no machine active there: 2 for one that can be chosen, as
/// it is only not loaded, 1 for one missing, off or refused; else 0. What a project keeps for it is
/// still its machine's (startup.cpp.in sdk_engine_waiting).
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
int sdkLoaderWaiting(u32 engine)
{
    for (u32 k = 0; k < slot_count; ++k) {
        if (slots[k].pool == contract::Engines && slots[k].number == engine) {
            return slots[k].active ? 0 : slots[k].reason ? 1 : 2;
        }
    }
    return 0;
}
// The own screen page of the loaded sample engine with this number when that screen is ready, else
// 0 (startup.cpp.in sdk_sample_screen). Its slot's page is that screen's; its record's is the
// sampler's.

// BEGIN sample screen
/// The page of a running sample engine's own screen, once that screen is ready.
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
u32 sdkLoaderSampleScreen(u32 engine)
{
    for (u32 k = 0; k < slot_count; ++k) {
        const Slot& s = slots[k];
        if (!s.running || s.pool != contract::Engines || s.number != engine) {
            continue;
        }
        const opxy::platform::MachineRecord& m = *s.made;
        return m.screen_ready && m.ready() == 1 && m.screen_ready() == 1 ? value(m.screen_page) : 0;
    }
    return 0;
}

// END sample screen
/// The preset check (startup.cpp.in sdk_engine_installed): 1 for the name of every enabled mod the
/// start plans to load, loaded or not. Stock's preset scan runs at boot before the GUI role's
/// screen initializer registers anything, so the answer comes from the plan alone (read here if the
/// scan comes first), never from registration; otherwise every loaded machine's factory presets
/// would be hidden, and with them its folder in the instrument browser.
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
            registered += slots[k].registered;
        }
        record(EventPresets, slot_count | registered << 16);
    }
    for (u32 k = 0; k < slot_count; ++k) {
        if (slots[k].off || slots[k].pool != contract::Engines) {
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

// BEGIN load wait
/// On the worker: waits while `waits` says so, for a machine that both roles are to have before
/// stock goes on. The one limit for all of them. Before the first frame, which sends what is
/// wanted, there is nothing to wait for yet.
/// In voice ticks: 5 seconds.
const u32 kLoadWait = 5 * kTicksPerSecond;
/// Sleep for one tick of the OS.
static void oneTick()
{
    stock<void(u32)>(OPXY_STOCK(8c040188))(1);
} // vTaskDelay
/// Sleep on the worker until `waits` is false, for kLoadWait at most. Returns at once before the
/// first frame.
/// @param waits Called before each tick: whether something is still to load.
template <class Waits> void waitLoaded(const Waits& waits)
{
    for (const u32 started = sdk_voice_ticks();
         frame_noted && sdk_voice_ticks() - started < kLoadWait && waits();) {
        oneTick();
    }
}
/// Asked for, and still on its way to one of the roles.
/// @param k The slot.
/// @return False once both processors have it, or it was refused.
static bool loading(u32 k)
{
    return !slots[k].active && !why(slots[k]);
}

// END load wait

/// A project deserialized into the inactive buffer (GUI), on the worker, after its companion gave
/// it this firmware's numbers (a project saved since by stock keeps stock's: Prism for every engine
/// above 32): each mod a pattern names is loaded here, the first patterns' first. Stock goes on
/// with the project, and stops the old one, once this returns, so it waits until the audio role has
/// them too.
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
void sdkLoaderProject(void* project)
{
    u32 count = 0;
    for (u32& w : project_uses) {
        w = 0;
    }
    for (u32 at = 0; at < 16 * opxy::control::all_tracks; ++at) {
        const u32 pattern = at / opxy::control::all_tracks;
        const u32 track = at % opxy::control::all_tracks;
        const unsigned char* const base = static_cast<const unsigned char*>(project) + 0xd7c +
                                          static_cast<Address>(track * 0x53f44);
        if (pattern >= *reinterpret_cast<const u32*>(base + 0x53f40)) {
            continue;
        }
        eachNamed(track,
                  reinterpret_cast<const u32*>(base + static_cast<Address>(pattern * 0x53f4)),
                  [&](u32 k) {
                      if (project_uses[k / 32] >> k % 32 & 1) {
                          return;
                      }
                      project_uses[k / 32] |= 1u << k % 32;
                      ++count;
                      ask(k);
                      workGui(k);
                  });
    }
    record(EventProject, count, sdk_companion_outcome);
    waitLoaded([] {
        for (u32 k = 0; k < slot_count; ++k) {
            if ((project_uses[k / 32] >> k % 32 & 1) && loading(k)) {
                return true;
            }
        }
        return false;
    });
}

// A chosen or auditioned preset, which stock's worker parses in a job of one of three types and
// applies on another task once the job has run: until then the track plays its old sound (abi:
// preset jobs).

// BEGIN preset hold
/// The first words of a job that reads a preset, in stock's worker queue.
struct PresetJob {
    /// @var type
    /// Its vtable's address, which tells the three types apart.
    /// @var key
    /// Its second word, which nothing here reads.
    /// @var track
    /// The track the preset is for.
    u32 type, key, track;
};
/// Stock's worker: the job that runs, or 0.
OPXY_STOCK_AT(kWorkerJob, 8403984c); // the job that runs
/// The type of the job for a preset in a USB MIDI message.
OPXY_STOCK_AT(kMessageJob, 84039c68); // the type (vtable) for a preset in a USB MIDI message
/// Stock's worker queue on the GUI processor: 128 job addresses, then two indices.
const u32 kWorkerQueue =
    0x08037d78; // 128 jobs, then the index of the next one and that of the first free place
/// A byte in the job for an engine and its default preset: while it is set, the job's completion
/// applies the preset.
const u32 kEngineJobRead =
    0xdcc; // in the job for an engine and its default preset, a byte: its completion applies it
/// The job stock's worker is running.
/// @return Its address, null between jobs.
static unsigned char* runningJob()
{
    return atAddress(
        *reinterpret_cast<const volatile u32*>(atAddress(static_cast<Address>(kWorkerJob))));
}
/// A newer choice of the same kind for its track waits, and this one won't be applied. Stock always
/// applies a message's.
/// @param job The job that runs.
/// @return Whether the queue holds a newer one of its type for its track.
static bool chosenAgain(const PresetJob& job)
{
    const volatile u32* const queue =
        reinterpret_cast<const volatile u32*>(atAddress(kWorkerQueue));
    if (job.type == static_cast<u32>(static_cast<Address>(kMessageJob))) {
        return false;
    }
    for (u32 i = queue[128]; i != queue[129]; i = (i + 1) % 128) {
        const PresetJob& other = *reinterpret_cast<const PresetJob*>(atAddress(queue[i]));
        if (other.type == job.type && other.track == job.track) {
            return true;
        }
    }
    return false;
}
/// 8d4e56e4, where stock has read any preset's engine (+0x128): a machine that isn't loaded is,
/// before the job ends.
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
u32 sdkLoaderPreset(u32* preset, u32 track, const void* json)
{
    const u32 read = stock<u32(u32*, u32, const void*)>(OPXY_STOCK(8d4e4074))(preset, track, json);
    const PresetJob& job = *reinterpret_cast<const PresetJob*>(runningJob());
    for (u32 k = 0; read && k < slot_count; ++k) {
        if (slots[k].pool != contract::Engines || slots[k].number != preset[74] ||
            slots[k].active || chosenAgain(job)) {
            continue;
        }
        ask(k);
        workGui(k);
        waitLoaded([&] {
            return loading(k) && !chosenAgain(job);
        });
    }
    return read;
}
/// 8d4df15c, the last call of an engine's job: one chosen again meanwhile is dropped. Stock drops a
/// preset file's itself.
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
void sdkLoaderPresetEnd(void* json)
{
    stock<void(void*)>(OPXY_STOCK(8c053fc0))(json);
    unsigned char* const job = runningJob();
    if (chosenAgain(*reinterpret_cast<const PresetJob*>(job))) {
        job[kEngineJobRead] = 0;
    }
}

// END preset hold

/// Once a GUI frame: events, status lines, and the log written every few seconds.
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
void sdkLoaderFrame()
{
    formatEvents();
    noteFirstFrame();
    status();
    followTracks();
    followAudio();
    postGui();
    save(false);
}

/// Stock's board receiver, default case (8d5b18c4): the loader's message (kBoardMessage); every
/// other type goes to stock's handler (8d5aeb58) unchanged. The audio role takes the GUI role's
/// results, the first whole ones, and its sets; the GUI role, the audio role's answers.
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
u32 sdkLoaderBoard(void* board, const unsigned char* message)
{
    if (!message || message[2] != kBoardMessage) {
        return stock<u32(void*, const unsigned char*)>(OPXY_STOCK(8d5aeb58))(board, message);
    }
    const u32 size = message[3];
    const unsigned char* m = message + 4;
    if (size && m[0] == kResults) {
        if (!results_heard && contract::take(assembly, m, size, received, kResultBytes, kSlots)) {
            opxy::platform::barrier();
            results_heard = true;
        }
    } else if (size && m[0] == (audio_role ? kWant : kAnswer)) {
        newest.take(m, size);
    }
    return 0;
}

// Where each active slot's code runs (sdkL2Where: kWhere), checked every kWatchTicks (about
// 170 ms) once it has worked on a set; a value seen twice in a row that differs from the last
// logged one is logged by a job (l2Job: "l2 t=<ticks> slot <k> <id> runs=<where>"), so the audio
// log says when a loaded synth runs from L2 and when from RAM, and why.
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
    opxy::platform::barrier();
    job_posted = false;
}
/// Notes where each active slot's code runs, for the log.
/// @param now The time, in voice ticks.
/// @return Whether one moved and stayed there for two looks, so that l2Job has something to
/// log.
static bool l2Watch(u32 now)
{
    if (full || log_off) {
        return false; // no more residency changes can be written
    }
    l2Checked = now;
    bool changed = false;
    for (u32 k = 0; k < slot_count; ++k) {
        const Slot& s = slots[k];
        if (!s.l2Entry) {
            continue;
        }
        const u32 where = sdkL2Where(s.l2Entry, blobOf(s)) + 1; // 0: not checked yet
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

/// The audio role's background tick (sdk_loader_tick_hook): once its machines are prepared and the
/// GUI role's results came, a job (wantJob) for every set. Between those, the startup marker can be
/// cleared, the L2 watch delivers changes, and the log and status that changed are written every
/// few seconds. Disk I/O stays in worker jobs.
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
void sdkLoaderTick()
{
    // Only a registered owner can accept a snapshot request. Rows appear at activation.
    if (sdk_audio_owner_count) {
        sdkTelemetryAudioService();
    }
    if (l2Enabled()) {
        sdkL2Tick();
    }
    if (!prepared || job_posted) {
        return;
    }
    void (*job)(void*) = nullptr;
    const u32 now = sdk_voice_ticks();
    if (results_heard && (!compared || newest.heard != handled)) {
        job = &wantJob;
    } else if (startup_state == StartupPending &&
               contract::startupComplete(startup_agreed, startup_agreed_at, now)) {
        job = &startupCompleteJob;
    } else if (l2Enabled() && now - l2Checked >= kWatchTicks && l2Watch(now)) {
        job = &l2Job;
    } else if ((status_due || (saved != used && !log_off)) && now - last_save >= kSaveTicks) {
        job = &writeJob;
    }
    if (!job) {
        return;
    }
    job_posted = true;
    stock<void(void*, u32, void (*)(void*), u32)>(OPXY_STOCK(8d4dd728))(nullptr, 0, job, 0);
}
