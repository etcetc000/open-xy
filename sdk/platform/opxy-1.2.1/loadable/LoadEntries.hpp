/// @file
/// @brief The loader's other entry points: startup's events and questions, projects and presets,
/// the frame, the board and the tick.
#pragma once

#include "../audio/AudioOwner.hpp"
#ifdef OPXY_MULTI_LFO
#include "../extension/MultiLfo.hpp"
#endif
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
bool frame_noted; // the GUI role has drawn: waitLoaded can wait
/// Stock's preset scan has asked for a name (sdkLoaderInstalled): it is logged once.
bool presets_noted;

/// The benchmark's look at a loaded machine (Benchmark.cpp sdk_benchmark_loaded; the diagnostic
/// runs on the GUI role, which places the audio parts only preloading): 0 past the last slot; 1
/// when slot k registered and loaded on this role (its ID, engine number and the slot's factory,
/// written when asked); 3 for a slot of another kind, which has no run; else 2. Never reads a
/// file.
/// @param k The slot.
/// @param id Set to its ID, or null.
/// @param engine Set to its engine number, or null.
/// @param factory Set to its factory, or null.
/// @return 0 to 3 as above.
int benchmarkSlot(u32 k, const char** id, u32* engine, void* (**factory)(u32))
{
    if (k >= slot_count) {
        return 0;
    }
    const Slot& s = slots[k];
    if (s.kind && s.kind->code != contract::kSynth && s.kind->code != contract::kWhole) {
        return 3;
    }
    const bool synth =
        (s.machine && s.placed) || (s.running && s.kind && s.kind->code == contract::kWhole);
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
            reinterpret_cast<void* (*)(u32)>(entries[k].factory.at()); // a synth's takes the index alone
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
    if (!mod_records) { // the other role may name a mod while this one still reads its files
        entriesStart(0);
        startRecords(&no_slot_record);
    }
    if (kind == EventScreens && !audio_role) {
        guiLoadAll();
        if (kPreload) {
            sdk_benchmark_loaded = benchmarkSlot;
        }
        formatEvents();
        if (!frame_noted) {
            save(); // from then on the worker writes it
        }
        return;
    }
    if (kind != EventSynthAudio || audio_inits++) {
        return;
    }
    loadAll();
    formatEvents();
    save();
}

/// The catalog adapter (startup.cpp.in): 0 when the name is no slot's; else 1 to admit it (its
/// expected number, registered and its page ready; a machine that did not load is admitted too, so
/// its page can say why), -1 to refuse it.
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
int sdkLoaderCatalog(const void* name, u32 id)
{
    const u32 k = slotNumbered(contract::Engines, id);
    if (k < slot_count && slots[k].registered && sdk_name_matches(&slots[k].record, name)) {
        return readyOf(k) == 1 ? 1 : -1;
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
/// The same for a tape machine's calls: activateMachine passes them on.
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
void sdkLoaderTapeAttach(const opxy::platform::TapeClient* client)
{
    offered_tape = client;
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
    const u32 k = value(record->page) - opxy::platform::kFirstModPage;
    return k < slot_count && page_objects[k] == screen->state;
}
/// Whether a machine's own screen has its place, asked where there are pages.
/// @param record The machine's record.
/// @param screen Its screen, or null.
/// @return True when it has, or needs none.
bool ownPageReady(const Record* record, const opxy::platform::Screen* screen)
{
    return !screen || audio_role || sdkLoaderScreenReady(record, screen) == 1;
}
/// A part's machine is ready with its record and its page in place. Stock's check wants the page's
/// artwork too, so a machine whose page is hidden would be none of the SDK's to the shared tables.
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
int sdkLoaderEngineReady(const Record* record, const opxy::platform::Screen* screen)
{
    return sdk_engine_ready(record, nullptr) == 1 && ownPageReady(record, screen);
}
/// The same for an effect's record.
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
int sdkLoaderEffectReady(const Record* record, const opxy::platform::Screen* screen)
{
    return sdk_effect_ready(record, nullptr) == 1 && ownPageReady(record, screen);
}
// BEGIN page owner
/// Whether a page is a slot's own, which is painted under stock's popups. A machine that isn't running
/// or isn't here shows the generic page, which counts too.
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
int sdkLoaderOwned(u32 page)
{
    const u32 k = page - opxy::platform::kFirstModPage;
    return k < slot_count && slots[k].pool != contract::Players && pageObject(k) &&
           (!slots[k].running || slots[k].made->page);
}
// END page owner
/// When a slot has this engine number and no machine active there: 2 for one that can be chosen, as
/// it is only not loaded, 1 for one missing, off or refused; else 0. What a project keeps for it is
/// still its machine's (startup.cpp.in sdk_engine_waiting).
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
int sdkLoaderWaiting(u32 engine)
{
    if (engine < opxy::platform::kFirstModNumber) {
        return 0;
    }
    const u32 k = slotNumbered(contract::Engines, engine);
    return k == slot_count || slots[k].reason ? 1 : slots[k].active ? 0 : 2;
}
// The own screen page of the loaded sample engine with this number when that screen is ready, else
// 0 (startup.cpp.in sdk_sample_screen). Its slot's page is that screen's; its record's is the
// sampler's.

// BEGIN sample screen
/// The page of a running sample engine's own screen, once that screen is ready.
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
u32 sdkLoaderSampleScreen(u32 engine)
{
    const u32 k = slotNumbered(contract::Engines, engine);
    if (k == slot_count || !slots[k].running) {
        return 0;
    }
    const opxy::platform::MachineRecord& m = *slots[k].made;
    return m.screen_ready && m.ready() == 1 && m.screen_ready() == 1 ? value(m.screen_page) : 0;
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
    static u32 found; // the scan goes by folder, and most follow the slots' order: look on from the last one
    for (u32 i = 0; i < slot_count; ++i, found = found + 1 < slot_count ? found + 1 : 0) {
        const u32 k = found;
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
/// Asked for, and still on its way to one of the roles. One that was just leaving here is loaded
/// once it has gone.
/// @param k The slot.
/// @return False once both processors have it, or it was refused.
static bool loading(u32 k)
{
    if (slots[k].asked) {
        workGui(k);
    }
    return (!slots[k].active || slots[k].away) && !why(slots[k]);
}

// END load wait

namespace {
/// Add the slots a project names to a line of the log.
/// @param at The line's length so far.
/// @return Its new length.
u32 namedSlots(u32 at)
{
    at = put(at, " uses=");
    const char* gap = "";
    for (u32 k = 0; k < slot_count; ++k) {
        if (slots[k].named) {
            at = put(put(at, gap), k);
            gap = ",";
        }
    }
    return at;
}
} // namespace

/// A project deserialized into the inactive buffer (GUI), on the worker, after its companion gave
/// it this firmware's numbers (a project saved since by stock keeps stock's: Prism for every engine
/// above 32): each mod a pattern names is loaded here, the first patterns' first. Stock goes on
/// with the project, and stops the old one, once this returns, so it waits until the audio role has
/// them too.
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
void sdkLoaderProject(void* project)
{
    u32 count = 0;
    missing_loaded = missing_asks;
    for (u32 k = 0; k < slot_count; ++k) {
        slots[k].named = slots[k].ran = false;
    }
    eachPattern(project, [&](u32 track, const u32* block) {
        eachNamed(track, block, [&](u32 k) {
            if (slots[k].named) {
                return;
            }
            slots[k].named = true;
            ++count;
            ask(k);
            workGui(k);
        });
    });
    record(EventProject, count, sdk_companion_outcome);
    waitLoaded([&] {
        bool waits = false;
        eachPattern(project, [&](u32 track, const u32* block) {
            eachNamed(track, block, [&](u32 k) { waits = waits || loading(k); });
        });
        return waits;
    });
}

// BEGIN mod name
// An ID comes without the padding of a slot's.
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
u32 sdkLoaderMod(u32 number, const char* id, const char** name, const char** version)
{
    const auto say = [&](const Slot& s) -> u32 {
        const bool runs = s.active && !s.away;
        if (orderOf(s.id, id, ~0u)) { // its NUL ends it
            return 0;
        }
        if (runs || s.ran) {
            *name = s.name;
            *version = s.version[0] ? s.version : nullptr;
            return runs ? 1 : 2;
        }
        return 0;
    };
    if (number) {
        const u32 k = number - opxy::platform::kFirstModNumber;
        return k < slot_count ? say(slots[k]) : 0;
    }
    const u32 planned = slotPlanned(id, ~0u);
    u32 said = planned < planned_count ? say(slots[planned]) : 0;
    for (u32 k = planned_count; !said && k < slot_count; ++k) {
        said = say(slots[k]);
    }
    return said;
}
// END mod name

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
/// The type of the job for a preset in a USB MIDI message.
OPXY_STOCK_AT(kMessageJob, 84039c68); // the type (vtable) for a preset in a USB MIDI message
/// Stock's worker queue, at the same address on both processors: 128 job addresses, then two
/// indices.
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
    const u32 k = slotNumbered(contract::Engines, preset[74]);
    if (read && k < slot_count && !chosenAgain(job)) {
        ask(k); // one that is here stays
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

// BEGIN menu lists
/// Build the next of the engine, effect and player lists stock keeps for its menus, once the
/// project's machines are in use. Stock would build each when it is first opened, and with
/// a thousand rows that holds the screen up for a moment. One a frame, as all three take longer.
static void buildNextList()
{
    static const u32 lists[] = {OPXY_STOCK(8d4e7f78), OPXY_STOCK(8d4e0f80), OPXY_STOCK(8d4e1054)};
    static u32 built;
    if (startup_agreed && built < sizeof lists / sizeof *lists) {
        stock<const void*()>(lists[built++])();
    }
}

/// Once a GUI frame.
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
void sdkLoaderFrame()
{
    formatEvents();
    frame_noted = true;
    followTracks();
    followUse();
    startPlaced();
    followAudio();
    // From the second frame, as the first has been drawn, artwork and all, and from the audio
    // role's first answer: the project's machines are in use on both.
    if (!startup_agreed && answered && frames >= 2) {
        startup_agreed_at = sdk_voice_ticks();
        startup_agreed = true;
    }
    buildNextList();
    noteRoomsLost();
    postGui();
}

// END menu lists

/// Stock's board receiver, default case (8d5b18c4): the loader's message (kBoardMessage); every
/// other type goes to stock's handler (8d5aeb58) unchanged. The audio role takes the GUI role's
/// sets; the GUI role, the audio role's answers.
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
u32 sdkLoaderBoard(void* board, const unsigned char* message)
{
#ifdef OPXY_MULTI_LFO
    if (message && message[2] == opxy::platform::multi_lfo::frame_type &&
        opxy::platform::multi_lfo::enabled()) {
        opxy::platform::multi_lfo::receiveFrame(message + 4, message[3]);
        return 0;
    }
#endif
    if (!message || message[2] != kBoardMessage) {
        return stock<u32(void*, const unsigned char*)>(OPXY_STOCK(8d5aeb58))(board, message);
    }
    const u32 size = message[3];
    const unsigned char* m = message + 4;
    if (size && m[0] == (audio_role ? kWant : kAnswer)) {
        newest.take(m, size);
    }
    return 0;
}

namespace {
/// Whether a job waits for the worker, or something to load does: a write stops for it.
/// @return True when one does.
bool loadWaits()
{
    const volatile u32* const queue =
        reinterpret_cast<const volatile u32*>(atAddress(kWorkerQueue));
    if (queue[128] != queue[129]) {
        return true;
    }
    if (audio_role) {
        return newest.heard != handled;
    }
    for (u32 i = 0; i < live_count; ++i) {
        if (slots[live[i]].asked) {
            return true;
        }
    }
    return false;
}
} // namespace

/// A worker job on the audio processor, once the start has run for a while (settleStartup).
static void startupCompleteJob(void*)
{
    settleStartup();
    status_due = true;
    opxy::platform::barrier();
    job_posted = false;
}

/// The audio role's background tick (sdk_loader_tick_hook): once its machines are prepared, a
/// job (wantJob) for every set. Between those, the startup marker can be
/// cleared, and the log and status that changed are written (Writes). Disk I/O stays in worker
/// jobs.
// NOLINTNEXTLINE(misc-definitions-in-headers) The loader is the one unit that includes this.
void sdkLoaderTick()
{
    // Only a registered owner can accept a snapshot request. Rows appear at activation; a tape
    // machine has none here, but answers for its own key (TelemetryRegistry.cpp).
    if (sdk_audio_owner_count || sdkTapeNumber()) {
        sdkTelemetryAudioService();
    }
    if (l2Enabled()) {
        sdkL2Tick();
    }
    const u32 now = sdk_voice_ticks();
    if (prepared) {
        look(now);
    }
    if (!prepared || job_posted) {
        return;
    }
    void (*job)(void*) = nullptr;
    if (newest.heard && (newest.heard != handled || leave_due)) {
        job = &wantJob;
    } else if (startupSettles()) {
        job = &startupCompleteJob;
    } else if (writesDue(now)) {
        job = &writeJob;
    }
    if (!job) {
        return;
    }
    if (job == &wantJob) {
        leave_due = false;
    }
    job_posted = true;
    stock<void(void*, u32, void (*)(void*), u32)>(OPXY_STOCK(8d4dd728))(nullptr, 0, job, 0);
}
