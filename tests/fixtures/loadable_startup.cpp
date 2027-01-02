// The loader's startup markers and crash policy over files in memory (tests/test_loadable.py RuntimeStartTests): each
// role's marker from arming to the end of its start, a crash in a synth's memory or its on-chip copy, and a row of
// crashes that ends with a finished start.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include "LoadContract.hpp"
using opxy::u32;
namespace contract = opxy::platform::contract;

using Address = std::uintptr_t;

std::map<std::string, std::string> files;
std::string made;
bool disk_full;
const char kLogs[] = "logs", kStarting[] = "logs/starting.json", kStartingGui[] = "logs/starting-gui.json",
           kCrash[] = "crash.json", kState[] = "state.json", kStatePrevious[] = "state.previous.json",
           kStateDamaged[] = "state.damaged.json";
u32 readWhole(const char* path, unsigned char* to, u32 room) {
    if (!files.count(path)) return ~0u;
    const std::string& f = files[path];
    std::memcpy(to, f.data(), f.size() < room ? f.size() : room);
    return static_cast<u32>(f.size());
}
bool writeWhole(const char* path, const void* from, u32 bytes) {
    if (disk_full || (!std::strncmp(path, "logs/", 5) && made != "logs")) return false;
    files[path] = std::string(static_cast<const char*>(from), bytes);
    return true;
}
bool fileUnlink(const char* path) { return files.erase(path) == 1; }
bool fileExists(const char* path) { return files.count(path) == 1; }
bool makeFolder(const char* path) { made = path; return true; }
void* heapTake(u32 bytes) { return std::calloc(1, bytes); }
void heapGive(void* p) { std::free(p); }
void emit(u32) {}
template <class... T> u32 put(T...) { return 0; }
template <class... T> u32 hex(T...) { return 0; }

namespace opxy { namespace platform { struct ExtensionRecord {}; } }
struct Slot {
    char id[contract::kIdBytes];
    u32 reason, crc, taken, blockBytes[6], l2;
    void* blocks[6];
    const opxy::platform::ExtensionRecord* extension;
    bool active;
};
const opxy::platform::ExtensionRecord* running_extension;
const opxy::platform::ExtensionRecord* sdkExtensionsRunning() { return running_extension; }
Slot slots[3];
u32 slot_count, now;
bool audio_role = true;
u32 sdk_voice_ticks() { return now; }

struct CrashRecord { u32 magic, inverse, processor, exception, cause, pc, mods, crc; char id[contract::kIdBytes]; u32 check; };
CrashRecord crash_slot;
const u32 kCrashMagic = 0x52435850;
CrashRecord* crashSlot() { return &crash_slot; }
u32 crashAt() { return 0; }
void sdkLoaderSync(u32, u32) {}
u32 fault, copy_of;
u32 sdkLoaderSeqstat() { return 0x26; }
u32 sdkLoaderRetx() { return fault; }
const void* sdkL2Owner(u32 pc) { return pc >> 16 == 0x0801 ? reinterpret_cast<const void*>(Address(copy_of)) : nullptr; }
const u32 kStockReporter = 0;
template <class F> void (*stock(u32))(u32, u32) { return [](u32, u32) {}; }
constexpr u32 kPendingCrash = ~1u;
u32 crash_blamed_slot = ~0u, crash_blamed_crc;
char crash_blamed_id[contract::kIdBytes];
bool crash_skip_added;

bool startupPending();
#include "loadable_startup.inc"
bool startupPending() { return startup_state == StartupPending; }

/// One start of a role: its marker read, mods planned, and what runs: whether it is in use for 3 s, and then for 30.
/// @return Whether mods load.
bool start(bool audio, bool modules, bool finishes, bool stays = true) {
    static contract::Start o;
    static unsigned char text[contract::kJsonBytes + 4];
    static contract::Token tokens[contract::kTokens];
    std::memset(&o, 0, sizeof o);
    audio_role = audio;
    startup_state = StartupIdle;
    startup_attempts = 0;
    startup_agreed = crash_row_open = false;
    o.noModules = !modules;
    crashPolicy(o, text, tokens);
    const char* const marker = audio ? kStarting : kStartingGui;
    const u32 prior = contract::priorStartupAttempts(text, readWhole(marker, text, contract::kJsonBytes), tokens);
    if (contract::startupFallback(prior)) {
        o.noModules = true;
        startup_state = prior == contract::kInvalidStartup ? StartupDamaged : StartupHeld;
    }
    contract::Planned planned[1] = {};
    planned[0].outcome = o.noModules ? 25 : 0;
    recordAttempt(prior, o, planned, 1);
    slot_count = 1;
    slots[0].reason = planned[0].outcome;
    slots[0].active = !planned[0].outcome;
    if (finishes) {
        startup_agreed = true;
        startup_agreed_at = now;
        now += contract::kStartupTicks - 1;
        if (startupSettles()) std::printf("settled early\n");
        ++now;
        if (startupSettles()) settleStartup();
        if (startupSettles()) std::printf("settled twice\n");
        if (!stays) return !planned[0].outcome;
        now += contract::kCrashRowTicks - contract::kStartupTicks - 1;
        if (startupSettles()) std::printf("row ended early\n");
        ++now;
        if (startupSettles()) settleStartup();
        if (startupSettles()) std::printf("never settled\n");
    }
    return !planned[0].outcome;
}
void crash(u32 pc) {
    fault = pc;
    crashHandler(0x130003, 0);
}
int row() {
    const std::string& f = files[kCrash];
    return std::atoi(f.c_str() + f.find("unattributed_in_a_row\":") + 23);
}

int main() {
    for (const bool audio : {true, false}) {
        files.clear();
        made.clear();
        const int first = start(audio, true, false), second = start(audio, true, false), held = start(audio, true, false);
        const int still = start(audio, true, true), again = start(audio, true, false), back = start(audio, true, true);
        const int other = files.count(audio ? kStartingGui : kStarting) != 0;
        std::printf("%s: %d%d held=%d%d retry=%d after=%d", audio ? "audio" : "gui", first, second, held, still, again, back);
        const int next = start(audio, true, true);
        std::printf(" next=%d marker=%d other=%d", next, static_cast<int>(files.count(audio ? kStarting : kStartingGui)), other);
        std::printf(" quick=");
        for (u32 k = 0; k < 6; ++k) std::printf("%d", start(audio, true, true, false));
        std::printf("\n");
    }
    audio_role = true;
    files.clear();
    files[kStarting] = "torn";
    std::printf("damaged marker: %d", start(true, true, true));
    std::printf(" then %d\n", start(true, true, true));
    disk_full = true;
    std::printf("marker not written: %d\n", start(true, true, true));
    disk_full = false;

    // A crash in a synth's block, in its copy in on-chip memory, and in a built-in synth's copy there.
    files.clear();
    slot_count = 2;
    for (u32 k = 0; k < 2; ++k) {
        slots[k] = Slot{{}, 0, 0x100 + k, 1, {0x1000}, 0x8d300000 + k * 0x100, {reinterpret_cast<void*>(Address(0x8d200000 + k * 0x1000))}, nullptr, true};
        slots[k].id[0] = static_cast<char>('a' + k);
    }
    const u32 at[][2] = {{0x8d201004, 0}, {0x08012340, 0x8d300100}, {0x08012340, 0x8d400000}, {0x8c000000, 0}};
    for (const auto& c : at) {
        copy_of = c[1];
        crash(c[0]);
        std::printf("crash mod=%s crc=%x mods=%u\n", crash_slot.id, crash_slot.crc, crash_slot.mods);
    }
    // In what the second's callback called; and in the first's own block while it runs.
    const opxy::platform::ExtensionRecord extension;
    slots[1].extension = running_extension = &extension;
    copy_of = 0;
    for (const u32 pc : {0x8c000000u, 0x8d200004u}) {
        crash(pc);
        std::printf("extension running: mod=%s\n", crash_slot.id);
    }
    running_extension = nullptr;
    slots[0].reason = 22;
    crash(0x8c000000);
    std::printf("one off: mods=%u\n", crash_slot.mods);
    slots[1].active = false;
    startup_state = StartupPending;
    crash(0x8c000000);
    std::printf("none active: mods=%u\n", crash_slot.mods);
    startup_state = StartupReady;
    crash(0x8c000000);
    std::printf("none active, start over: mods=%u\n", crash_slot.mods);

    // The saved numbers: the file, else the copy an interrupted replacement left, unless a damaged file is set aside.
    const std::string saved = "{\"schema\":\"open-xy.state\",\"schema_version\":1,\"numbers\":{\"mine\":{\"engine\":40,\"page\":72}}}";
    for (const int c : {0, 1, 2, 3, 4, 5, 6, 7}) {
        files.clear();
        if (c == 0) files[kState] = "{\"schema\":\"open-xy.state\",\"schema_version\":1,\"numbers\":{}}";
        if (c == 2) files[kStateDamaged] = "torn";
        if (c == 5 || c == 6) files[kState] = saved.substr(0, 70);
        if (c != 4 && c != 6) files[kStatePrevious] = c == 3 ? saved.substr(0, 60) : saved;
        if (c == 7) files[kStatePrevious].replace(files[kStatePrevious].find("version\":1") + 9, 1, "2");
        static contract::Start o;
        static unsigned char text[contract::kJsonBytes + 4];
        static contract::Token tokens[contract::kTokens];
        std::memset(&o, 0, sizeof o);
        const bool restored = readSaved(o, text, tokens);
        std::printf("saved %d: restored=%d held=%u missing=%d invalid=%d\n", c, restored, o.heldCount,
                    o.state == contract::Missing, o.state == contract::Invalid);
    }

    // A crash adds its skip to an entry of a form this version doesn't know, and the file keeps the rest.
    {
        files.clear();
        files[kState] = "{\"schema\":\"open-xy.state\",\"schema_version\":1,\"later\":[1],\"skipped\":"
                        "{\"b\":{\"sha256\":\"77\"},\"a\":{\"sha256\":\"78\"}},\"numbers\":{\"b\":{\"kit\":9}}}";
        static contract::Start o;
        static unsigned char saved[contract::kJsonBytes + 4];
        static char text[contract::kJsonBytes];
        static contract::Token tokens[contract::kTokens];
        readSaved(o, saved, tokens);
        addSkip(o, "b\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 0x101);
        const u32 bytes = contract::writeState(o, text, sizeof text, saved, tokens);
        for (u32 i = 0; i < bytes; ++i) {
            text[i] = text[i] == '\n' ? ' ' : text[i];
        }
        std::printf("kept: %.*s\n", static_cast<int>(bytes), text);
        std::printf("no room: %u\n", contract::writeState(o, text, bytes - 1, saved, tokens));
    }

    // Two crashes no mod is blamed for, with a start of 30 s between them, one of 3 s, and one that isn't finished.
    for (const u32 between : {2u, 1u, 0u}) {
        files.clear();
        crash_slot = {};
        std::printf("row:");
        start(true, true, false);
        crash(0x8c000000);
        std::printf(" %d", start(true, true, true));   // off after it: that start doesn't end the row
        std::printf(" row=%d", row());
        std::printf(" %d", start(true, true, between > 0, between > 1));
        std::printf(" row=%d", row());
        crash(0x8c000000);
        std::printf(" %d", start(true, true, true));
        std::printf(" row=%d", row());
        std::printf(" %d", start(true, true, true));
        std::printf("%d\n", start(true, true, true));
    }
}
