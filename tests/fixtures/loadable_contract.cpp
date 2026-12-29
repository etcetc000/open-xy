// The loader's plan of a start on each processor (LoadPlan.hpp readContract) over files in memory, and what its GUI role
// then has room for: the machines a project names that aren't here (tests/test_loadable.py RuntimeStartTests).
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include "LoadManifest.hpp"
#include "LoadWanted.hpp"
#include "ModNumbers.hpp"
#include "ModPages.hpp"
#include "ProjectCompanion.hpp"
using opxy::u32;
namespace contract = opxy::platform::contract;
namespace opxy { namespace platform { inline void barrier() {} const u32 extension_rows = 4; } }

std::map<std::string, std::string> files;
const char kSettings[] = "settings.json", kNextStart[] = "next-start.json", kState[] = "state.json", kLogs[] = "logs",
           kStatePrevious[] = "state.previous.json", kStateDamaged[] = "state.damaged.json", kStarting[] = "starting.json",
           kStartingGui[] = "starting-gui.json";
struct File {
    const std::string& text;
    u32 at;
};
File* fileOpen(const char* path, const char*) { return files.count(path) ? new File{files[path], 0} : nullptr; }
void fileClose(File* file) { delete file; }
int fileSize(const char* path) { return files.count(path) ? static_cast<int>(files[path].size()) : -1; }
u32 fileRead(void* to, u32, u32 bytes, File* file) {
    const u32 n = static_cast<u32>(file->text.copy(static_cast<char*>(to), bytes, file->at));
    file->at += n;
    return n;
}
void copy(void* to, const void* from, u32 bytes) { std::memcpy(to, from, bytes); }
bool fileExists(const char* path) { return files.count(path) == 1; }
bool fileUnlink(const char*) { return true; }
bool fileRename(const char*, const char*) { return true; }
void* heapTake(u32 bytes) { return std::calloc(1, bytes); }
void heapGive(void* p) { std::free(p); }
void emit(u32) {}
template <class... T> u32 put(T...) { return 0; }
struct Timer { u32& cycles; };
u32 plan_cycles;

struct Slot {
    char id[opxy::platform::kModIdBytes + 1], name[16];
    u32 number, page, pool, off, reason, namedAt;
    const contract::Kind* kind;
    bool effect;
};
Slot storage[700];
Slot* slots = storage;
u32 slot_count, planned_count, slot_room, left_count, left_reasons[4], saved_count;
u32* left_reason = left_reasons;
char left_ids[4][contract::kIdBytes];
char (*left_out)[contract::kIdBytes] = left_ids;
contract::Held held[4];
contract::Held* saved_numbers = held;
bool audio_role, noModules, contract_read, contract_ok, crash_skip_added, status_due;
contract::How settings_how, next_start_how, state_how;
u32 crash_blamed_slot = ~0u;
char crash_blamed_id[contract::kIdBytes];
enum { StartupHeld, StartupDamaged };
u32 startup_state, startup_attempts;
const char* const kStartupStates[] = {"", ""};
const char* const kWhy[32] = {};

void recordAttempt(u32, contract::Start&, contract::Planned*, u32) {}
u32 packageCrc(const char*, void*) { return ~0u; }
const contract::Kind* packageKind(const char*, void*) { return nullptr; }
bool packageInstalled(const char*, void*) { return false; }
void logRoom(u32) {}
u32 writeSaved(const contract::Start&, const contract::Source&) { return 1; }
contract::Newest newest;
struct SlotRoom {
    u32 planned, missing, left, saved;
};
bool slotsTake(const SlotRoom& room) {
    slot_room = room.planned + room.missing;
    for (u32 k = 0; k < slot_room; ++k) slots[k].number = opxy::platform::kFirstModNumber + k;
    return true;
}
u32 slotsFit(u32 enabled) { return enabled; }
u32 sdkExtensionsBuiltIn() { return 0; }
struct Placed {};
void prepareSlot(u32, Placed&, u32&) {}
int startPage(u32) { return 1; }
void missingTake();
// No project is open and stock's clipboard is empty.
#define OPXY_STOCK_AT(name, address) const u32 name = 0x##address
const u32 kOpenProject = 0;
u32 stockWord(u32) { return 0; }
const void* atAddress(u32) { return nullptr; }
template <class Each> void eachPattern(const void*, const Each&) {}
template <class Each> void eachNamed(u32, const u32*, const Each&) {}
bool playerKept(u32) { return false; }
void addCompanion(const Slot&) {}
void addPlayer(u32) {}
struct { char name[32]; } mod_records[700];
const contract::Fixed kFixedNumbers[] = {{"oldkit", contract::Engines, 45}};
const u32 kTakenNumbers[3][8] = {};
namespace {
#include "loadable_contract.inc"  // closes it, as LoadMissing.hpp does

void missingTake() { slotsTake({0, kMissingSlots, 0, 0}); }
int main(int argc, char** argv) {
    files[kSettings] = argv[1];
    files[kState] = argv[2];
    audio_role = argc > 3;
    const bool read = readContract();
    std::printf("%d slots=%u room=%u", read, slot_count, slot_room);
    const u32 named = sdkLoaderNumber(contract::Engines, "gone", "Gone");
    const u32 old = audio_role ? 0 : sdkLoaderUnlisted(contract::Engines, 200);
    std::printf(" gone=%#x old=%#x %s\n", named, old, old ? slots[old - 0x10000].id : "");
}
