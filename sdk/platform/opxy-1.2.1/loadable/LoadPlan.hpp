/// @file
/// @brief A start's plan: the installed packages, settings.json, state.json and next-start.json to
/// a slot for each enabled mod.
#pragma once

#include "LoadBytes.hpp"
#include "LoadCrash.hpp"
#include "LoadHeap.hpp"
#include "LoadLog.hpp"
#include "LoadSlots.hpp"
#include "LoadStock.hpp"

namespace {
// ---- The start's plan from the contract's files: both roles read them the same way ----
// Each role makes the same plan from the same files (contract::assign is deterministic); the
// comparison (compare) settles any difference, so a file the audio role rewrites meanwhile
// (state.json) costs at most that start's mods, never a wrong number. Only the audio role
// writes state.json and consumes next-start.json.
/// A package's path: the modules folder, a slash, the ID, .xymod and a NUL.
using Path = char[sizeof kModules + 1 + contract::kIdBytes + 8];
/// Build an installed package's path.
/// @param id The mod's ID, NUL-padded.
/// @param path Receives the path.
void modulePath(const char* id, Path& path)
{
    u32 n = 0;
    for (const char* c = kModules; *c;) {
        path[n++] = *c++;
    }
    path[n++] = '/';
    for (u32 i = 0; id[i] && i < contract::kIdBytes; ++i) {
        path[n++] = id[i];
    }
    for (const char* c = ".xymod"; *c;) {
        path[n++] = *c++;
    }
    path[n] = 0;
}
/// The kinds of mod this runtime loads.
// The kinds of mod this runtime loads, and the one a package's head names, or null.
const contract::Kind kModKinds[] = {OPXY_LOAD_KINDS};
/// Bytes of a package's head.
const u32 kHead = 32;
/// The kind a package's head names.
/// @param head The package's first kHead bytes.
/// @return The kind, or null when this runtime doesn't load it.
const contract::Kind* kindOf(const unsigned char* head)
{
    for (const contract::Kind& kind : kModKinds) {
        if (kind.code == get32(head + 28)) {
            return &kind;
        }
    }
    return nullptr;
}
/// An installed package's head, read alone; false when there is none.
/// @param id The mod's ID.
/// @param head Receives kHead bytes.
/// @return True for a package that could be read and starts with XYMD.
bool packageHead(const char* id, unsigned char* head)
{
    Path path;
    modulePath(id, path);
    File* file = fileOpen(path, "rb");
    if (!file) {
        return false;
    }
    const bool read = fileRead(head, 1, kHead, file) == kHead;
    fileClose(file);
    return read && same(head, "XYMD");
}
/// Its CRC-32, ~0u when none (contract::plan's skip check).
/// @param id The mod's ID.
/// @return The CRC-32 its head gives, or ~0u.
u32 packageCrc(const char* id, void*)
{
    unsigned char head[kHead];
    return packageHead(id, head) ? get32(head + 12) : ~0u;
}
/// Its kind, null when there is none or this runtime does not load it.
/// @param id The mod's ID.
/// @return The kind, or null.
const contract::Kind* packageKind(const char* id, void*)
{
    unsigned char head[kHead];
    return packageHead(id, head) ? kindOf(head) : nullptr;
}
/// Whether it has a file, also one that can't be read as a package.
/// @param id The mod's ID.
/// @return True when there is one.
bool packageInstalled(const char* id, void*)
{
    Path path;
    modulePath(id, path);
    File* const file = fileOpen(path, "rb");
    if (file) {
        fileClose(file);
    }
    return file != nullptr;
}
// Pools (tooling/loadable/loader_source.py base_numbers); each one's occupied numbers come from
// sdk/loadable_records.o.
/// The engine numbers a base may give a mod.
const u32 kEnginePool[] = {OPXY_LOAD_ENGINE_POOL};
/// The effect numbers a base may give a mod.
const u32 kEffectPool[] = {OPXY_LOAD_EFFECT_POOL};
/// The player numbers a base may give a mod.
const u32 kPlayerPool[] = {OPXY_LOAD_PLAYER_POOL};
/// The page numbers a base may give a mod.
const u32 kPagePool[] = {OPXY_LOAD_PAGE_POOL};
/// Each pool with the numbers this base's own machines hold, by contract::Pools.
const contract::Pool kNumberPools[contract::Pools] = {
    {kEnginePool, sizeof kEnginePool / 4, kTakenNumbers[contract::Engines],
     kReservedNumbers[contract::Engines]},
    {kEffectPool, sizeof kEffectPool / 4, kTakenNumbers[contract::Effects],
     kReservedNumbers[contract::Effects]},
    {kPlayerPool, sizeof kPlayerPool / 4, kTakenNumbers[contract::Players],
     kReservedNumbers[contract::Players]},
    {kPagePool, sizeof kPagePool / 4, kTakenNumbers[contract::Pages],
     kReservedNumbers[contract::Pages]}};
/// The machines with the same numbers in every firmware.
const contract::Fixed kFixedNumbers[] = {OPXY_LOAD_FIXED_NUMBERS};
// What the start read, for the status files; enabled mods left out (no number, or past the
// last slot: `left_reason`).
/// @var settings_how
/// How settings.json read at this start, for the status file.
/// @var next_start_how
/// How next-start.json read. The audio role deletes it afterwards, unless its version is too new
/// (compare).
/// @var state_how
/// How state.json read at this start, for the status file.
contract::How settings_how = contract::Missing, next_start_how = contract::Missing,
              state_how = contract::Missing;
/// Whether this start loads no mods: asked for, after a crash, or after two unfinished starts.
bool noModules;
/// @var numbers_given
/// How many mods got a new number at this start.
/// @var numbers_moved
/// How many of them held another before: projects that name it no longer find the mod.
u32 numbers_given, numbers_moved;
/// The IDs of the enabled mods left out, in the slot block, which has room for every enabled mod.
char (*left_out)[contract::kIdBytes]; // in the slot block, room for every enabled mod
/// For each of them, why: kNoNumber, kNoSlot or 17 (no memory for the slots).
u32* left_reason;
/// How many were left out.
u32 left_count;
/// @var kNoNumber
/// The reason for a mod left out as no number was free.
/// @var kNoSlot
/// The reason for a mod left out as it came after the last slot.
const u32 kNoNumber = 26, kNoSlot = 19;
/// @var contract_read
/// Whether readContract has run.
/// @var contract_ok
/// Whether it made a plan.
bool contract_read, contract_ok;
/// This role's startup marker (logs/starting.json, logs/starting-gui.json) at this start. Each role
/// writes its own before it reads a package, and clears it once the start has run for a while, so
/// starts that never finish are counted whichever processor stops. A start its marker holds without
/// mods that finishes gives the next one another try.
enum StartupState {
    /// No marker is needed: no mod loads.
    StartupIdle,
    /// The marker is written and this start is not known good yet.
    StartupPending,
    /// Mods are off, as the last starts didn't finish.
    StartupHeld,
    /// Mods are off, as the marker could not be read.
    StartupDamaged,
    /// Mods are off, as the marker could not be written.
    StartupWriteFailed,
    /// The start is good and the marker is gone.
    StartupReady,
    /// The start is good but the marker could not be deleted or written.
    StartupClearFailed,
    /// Mods were off, that start finished, and the next one tries them again.
    StartupRetry,
};
/// The states' names in the status file, by StartupState.
const char* const kStartupStates[] = {"idle",
                                      "pending",
                                      "two-unfinished-starts",
                                      "invalid-marker",
                                      "marker-write-failed",
                                      "complete",
                                      "marker-clear-failed",
                                      "retry-next-start"};
/// This start's state.
StartupState startup_state;
/// @var startup_attempts
/// The unfinished starts the marker counts, this one included.
/// @var startup_agreed_at
/// When the audio role first worked through a wanted set, or the GUI role had drawn and had its
/// answer, in sdk_voice_ticks.
u32 startup_attempts, startup_agreed_at;
/// This start's marker is gone, but it hasn't run for long enough to end a row of crashes (the
/// audio role).
bool crash_row_open;
/// Whether it has, from when the time counts after which the marker is cleared.
bool startup_agreed;

/// Write this role's startup marker.
/// @param attempts The unfinished starts it counts.
/// @return False when it isn't written; the one before, if any, stays.
bool writeAttempts(u32 attempts)
{
    char json[96];
    contract::Out out{json, 0, sizeof json, true};
    out << "{\"schema\":\"open-xy.starting\",\"schema_version\":1,\"attempts\":" << attempts
        << "}\n";
    return out.ok && writeWhole(audio_role ? kStarting : kStartingGui, json, out.used);
}
/// The start has run for a while (startupComplete): clear its marker, or, held without mods, let
/// the next start try them again. One that ran mods for longer (kCrashRowTicks) also ends a row of
/// crashes no mod is blamed for (the audio role), in a second call.
void settleStartup()
{
    if (crash_row_open) {
        crash_row_open = false;
        bool active = false;
        for (u32 k = 0; k < slot_count; ++k) {
            active |= !slots[k].reason && slots[k].taken;
        }
        if (active) {
            endCrashRow();
        }
        return;
    }
    const bool ran = startup_state == StartupPending;
    if (ran) {
        const bool cleared = fileUnlink(audio_role ? kStarting : kStartingGui);
        startup_state = cleared ? StartupReady : StartupClearFailed;
        startup_attempts = cleared ? 0 : startup_attempts;
    } else {
        const bool written = writeAttempts(contract::kMaxStartupAttempts - 1);
        startup_state = written ? StartupRetry : StartupClearFailed;
        startup_attempts = written ? contract::kMaxStartupAttempts - 1 : startup_attempts;
    }
    emit(put(put(0, "startup marker: "), kStartupStates[startup_state]));
    crash_row_open = ran && audio_role;
}
/// Whether this start has a marker that a finished start will clear.
/// @return True until then.
bool startupPending()
{
    return startup_state == StartupPending;
}
/// Whether settleStartup is due.
/// @return True once this start, which has a marker or a row of crashes to settle, has run long
/// enough.
bool startupSettles()
{
    const bool marked = startup_state == StartupPending || startup_state == StartupHeld ||
                        startup_state == StartupDamaged;
    return (marked || crash_row_open) &&
           contract::startupComplete(startup_agreed, startup_agreed_at, sdk_voice_ticks(),
                                     marked ? contract::kStartupTicks : contract::kCrashRowTicks);
}
/// Write the startup marker when this start loads a mod. If it can't be written, no mod loads.
/// @param prior The unfinished starts the marker had counted.
/// @param start The start; its noModules is set when the write fails.
/// @param planned The planned slots, whose outcomes then become 25.
/// @param count How many there are.
void recordAttempt(u32 prior, contract::Start& start, contract::Planned* planned, u32 count)
{
    if (startup_state != StartupIdle) {
        return;
    }
    bool loads = false;
    for (u32 k = 0; k < count; ++k) {
        loads |= planned[k].outcome == 0;
    }
    const u32 attempt = contract::armStartupAttempt(prior, loads);
    if (!attempt) {
        return;
    }
    makeFolder(kLogs); // the GUI role's plan can come before its first log
    if (writeAttempts(attempt)) {
        startup_attempts = attempt;
        startup_state = StartupPending;
        emit(put(0, "startup marker armed attempt=", attempt));
        return;
    }
    startup_state = StartupWriteFailed;
    start.noModules = true;
    for (u32 k = 0; k < count; ++k) {
        if (!planned[k].outcome) {
            planned[k].outcome = 25;
        }
    }
    emit(put(0, "startup marker write failed: modules off"));
}

/// Take the slot block (LoadPages.hpp).
/// @param count The slots.
/// @param left Room for the enabled mods left out.
/// @param machines The slots that aren't plain synths.
/// @param players The slots with a player's number.
/// @return False when the heap refuses it.
bool slotsTake(u32 count, u32 left, u32 machines, u32 players);
/// Give each player's slot its row in the player table (LoadRows.hpp).
void addPlayers();
/// Read the contract's files once, plan the start and fill in the slots. The audio role also writes
/// state.json and the startup marker.
/// @return False when there was no memory to read them.
bool readContract()
{
    if (contract_read) {
        return contract_ok;
    }
    contract_read = true;
    const Timer timer{plan_cycles};
    const u32 room = contract::kJsonBytes + 4;
    unsigned char* const scratch = static_cast<unsigned char*>(
        heapTake(sizeof(contract::Start) + room + room +
                 contract::kTokens * sizeof(contract::Token) + kSlots * sizeof(contract::Planned)));
    if (!scratch) {
        emit(put(0, "contract no-room"));
        return false;
    }
    contract::Start& o = *reinterpret_cast<contract::Start*>(scratch);
    unsigned char* const text = scratch + sizeof(contract::Start);
    unsigned char* const saved = text + room; // state.json, until it is written
    contract::Token* const tokens = reinterpret_cast<contract::Token*>(saved + room);
    contract::Planned* const planned =
        reinterpret_cast<contract::Planned*>(tokens + contract::kTokens);
    contract::readSettings(o, text, readWhole(kSettings, text, contract::kJsonBytes), tokens);
    contract::readNextStart(o, text, readWhole(kNextStart, text, contract::kJsonBytes), tokens);
    const bool restored = readSaved(o, saved, tokens);
    const bool damagedWaiting = o.state == contract::Missing && fileExists(kStateDamaged);
    if (damagedWaiting) {
        contract::salvageState(o, text, readWhole(kStateDamaged, text, contract::kJsonBytes),
                               tokens);
    }
    crashPolicy(o, text,
                tokens); // a crash recorded at the last start: a mod skipped, or no modules
    const char* const marker = audio_role ? kStarting : kStartingGui;
    const u32 prior =
        contract::priorStartupAttempts(text, readWhole(marker, text, contract::kJsonBytes), tokens);
    if (contract::startupFallback(prior)) {
        o.noModules = true;
        startup_state = prior == contract::kInvalidStartup ? StartupDamaged : StartupHeld;
        startup_attempts = prior == contract::kInvalidStartup ? 0 : prior;
        emit(put(put(0, "startup marker: "), kStartupStates[startup_state]));
    }
    contract::assign(o, {kNumberPools, kFixedNumbers, sizeof kFixedNumbers / sizeof *kFixedNumbers},
                     &packageKind, nullptr);
    if (o.salvaged) {
        emit(put(0, "state.json damaged: no new numbers, its mods silent held=", o.heldCount));
    }
    for (u32 k = 0; k < o.heldCount; ++k) {
        if (const contract::Held& h = o.held[k]; h.moved) {
            const u32 at = put(put(0, "number moved: "), h.id);
            emit(put(put(put(put(at, " "), contract::kPoolNames[h.pool]), "=", h.number),
                     " page=", h.page));
        }
    }
    numbers_moved = o.moved;
    settings_how = o.settings;
    next_start_how = o.nextStart;
    state_how = o.state;
    numbers_given = o.given;
    bool skipsChanged = crash_skip_added;
    if (audio_role) { // a skipped package that changed loads again: its skip goes
        u32 kept = 0;
        for (u32 k = 0; k < o.skippedCount; ++k) {
            const u32 crc = packageCrc(o.skipped[k].id, nullptr);
            if (crc == ~0u || crc == o.skipped[k].crc) {
                o.skipped[kept++] = o.skipped[k];
            }
        }
        skipsChanged |= kept != o.skippedCount;
        o.skippedCount = kept;
    }
    const u32 count =
        contract::plan(o, planned, kSlots, &packageCrc, &packageKind, &packageInstalled, nullptr);
    recordAttempt(prior, o, planned, count);
    noModules = o.noModules;
    // Every planned slot and every enabled mod left out, else none: each left out with why.
    u32 machines = 0;
    u32 players = 0;
    for (u32 k = 0; k < count; ++k) {
        const bool player = planned[k].pool == contract::Players;
        players += player;
        machines += player || (planned[k].kind && planned[k].kind->code != contract::kSynth);
    }
    const bool taken = slotsTake(count, o.enabledCount, machines, players);
    if (!taken && !slotsTake(0, o.enabledCount, 0, 0)) {
        emit(put(0, "slots no-room"));
    }
    slot_count = taken ? count : 0;
    u32 row = sdkExtensionsBuiltIn();
    for (u32 k = 0; k < slot_count; ++k) {
        Slot& s = slots[k];
        contract::copyId(s.id, planned[k].id);
        for (u32 i = 0; i < 15; ++i) {
            s.name[i] = s.id[i];
        }
        s.number = planned[k].number;
        s.pool = planned[k].pool;
        s.effect = s.pool == contract::Effects;
        s.kind = planned[k].kind;
        s.page = s.pool == contract::Extensions ? 0 : opxy::platform::kFirstModPage + k;
        s.off = planned[k].outcome;
        if (s.pool == contract::Extensions) {
            s.number = row++;
            if (!s.off && s.number >= opxy::platform::extension_rows) {
                s.off = kNoSlot;
            }
        }
        if (crash_blamed_slot == 254 && !contract::compare(s.id, crash_blamed_id)) {
            crash_blamed_slot = k;
        }
    }
    addPlayers();
    left_count = 0;
    for (u32 e = 0; left_out && e < o.enabledCount; ++e) {
        u32 k = 0;
        while (k < slot_count && contract::compare(slots[k].id, o.enabled[e])) {
            ++k;
        }
        if (k < slot_count) {
            continue;
        }
        u32 why = kNoNumber;
        if (contract::heldOf(o, o.enabled[e])) {
            why = taken ? kNoSlot : 17; // past kSlots, or no heap for the slots
        }
        contract::copyId(left_out[left_count], o.enabled[e]);
        left_reason[left_count++] = why;
    }
    u32 at =
        put(put(put(put(put(0, "contract settings="), contract::kHows[o.settings]), " next-start="),
                contract::kHows[o.nextStart]),
            " state=");
    at = put(put(put(put(put(at, contract::kHows[o.state]), " enabled=", o.enabledCount),
                     " held=", o.heldCount),
                 " given=", o.given),
             " skipped=", o.skippedCount);
    emit(put(put(put(at, noModules ? " no-modules" : ""), " slots=", slot_count),
             " left-out=", left_count));
    if (audio_role &&
        (o.state == contract::Ok || (o.state == contract::Missing && !damagedWaiting)) &&
        (o.given || skipsChanged || restored)) {
        const u32 bytes =
            contract::writeState(o, reinterpret_cast<char*>(text), room, saved, tokens);
        emit(put(put(0, "state.json written bytes=", bytes),
                 bytes && writeWhole(kState, text, bytes) ? " ok" : " failed"));
    } else if (audio_role &&
               o.state == contract::Invalid) { // kept for a manager to repair; no new numbers
        fileUnlink(kStateDamaged);
        emit(put(0, fileRename(kState, kStateDamaged)
                        ? "state.json damaged: kept as state.damaged.json"
                        : "state.json damaged: not renamed"));
    }
    heapGive(scratch);
    contract_ok = true;
    return true;
}

// The audio role at start: every leftover <name>.part (an interrupted write) in the folder and
// modules/ deleted, and the installed packages listed for its status.
/// The most installed packages listed in the status file.
const u32 kListed = contract::kMaxIds;
/// The installed packages' IDs, NUL-padded, as tidy found them (audio role).
char installed[kListed][contract::kIdBytes];
/// How many there are.
u32 installed_count;
/// Whether a name ends in some text.
/// @param name The name.
/// @param n The name's characters.
/// @param end The text.
/// @param e The text's characters.
/// @return True when it does.
bool endsWith(const char* name, u32 n, const char* end, u32 e)
{
    if (n < e) {
        return false;
    }
    for (u32 i = 0; i < e; ++i) {
        if (name[n - e + i] != end[i]) {
            return false;
        }
    }
    return true;
}
/// Delete the leftover .part files of interrupted writes in a folder and, in the modules folder,
/// list the packages.
/// @param folder The folder's path.
/// @param modules Whether to add its packages to `installed`.
void tidy(const char* folder, bool modules)
{
    void* const listing = folderOpen(folder);
    if (!listing) {
        return;
    }
    u32 parts = 0;
    u32 entries = 0;
    for (const char* name; entries < 1024 && (name = folderNext(listing)); ++entries) {
        u32 n = 0;
        while (n < 128 && name[n]) {
            ++n;
        }
        char path[sizeof kModules + 130];
        u32 at = 0;
        for (const char* c = folder; *c;) {
            path[at++] = *c++;
        }
        path[at++] = '/';
        for (u32 i = 0; i < n && n < 128; ++i) {
            path[at++] = name[i];
        }
        path[at] = 0;
        if (n < 128 && endsWith(name, n, ".part", 5)) {
            parts += fileUnlink(path);
        } else if (modules && n > 6 && n < 6 + contract::kIdBytes &&
                   endsWith(name, n, ".xymod", 6) && installed_count < kListed) {
            char* id = installed[installed_count++];
            for (u32 i = 0; i < contract::kIdBytes; ++i) {
                id[i] = i < n - 6 ? name[i] : 0;
            }
        }
    }
    folderClose(listing);
    emit(put(put(put(put(0, "listed "), folder), " entries=", entries),
             " leftover-parts-deleted=", parts));
}
} // namespace
