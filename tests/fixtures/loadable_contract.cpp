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
u32 readWhole(const char* path, unsigned char* to, u32) {
    if (!files.count(path)) return ~0u;
    std::memcpy(to, files[path].data(), files[path].size());
    return static_cast<u32>(files[path].size());
}
bool writeWhole(const char*, const void*, u32) { return true; }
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
    u32 number, page, pool, off, reason;
    const contract::Kind* kind;
    bool effect;
};
const u32 kSlots = 256;
Slot storage[kSlots];
Slot* slots = storage;
u32 slot_count, slot_room, left_count, left_reasons[kSlots];
u32* left_reason = left_reasons;
char left_ids[kSlots][contract::kIdBytes];
char (*left_out)[contract::kIdBytes] = left_ids;
contract::Held held[contract::kMaxIds];
contract::Held* saved_numbers = held;
u32 saved_count;
bool audio_role, noModules, contract_read, contract_ok, crash_skip_added, status_due;
contract::Newest newest;
contract::How settings_how, next_start_how, state_how;
u32 crash_blamed_slot = ~0u;
char crash_blamed_id[contract::kIdBytes];
enum { StartupHeld, StartupDamaged };
u32 startup_state, startup_attempts;
const char* const kStartupStates[] = {"", ""};
const char* const kWhy[32] = {};
void crashPolicy(contract::Start&, unsigned char*, contract::Token*) {}
void recordAttempt(u32, contract::Start&, contract::Planned*, u32) {}
u32 packageCrc(const char*, void*) { return ~0u; }
const contract::Kind* packageKind(const char*, void*) { return nullptr; }
bool packageInstalled(const char*, void*) { return false; }
bool slotsTake(u32 count, u32, u32) {
    slot_room = count;
    for (u32 k = 0; k < count; ++k) slots[k].number = opxy::platform::kFirstModNumber + k;
    return true;
}
struct ModRecord {} no_slot_record;
void startRecords(ModRecord*) {}
u32 sdkExtensionsBuiltIn() { return 0; }
struct Placed {};
void prepareSlot(u32, Placed&, u32&) {}
void registerPage(u32) {}
void addCompanion(const Slot&) {}
void addPlayer(u32) {}
struct { char name[32]; } mod_records[kSlots];
const contract::Fixed kFixedNumbers[] = {{"oldkit", contract::Engines, 45}};
const u32 kTakenNumbers[3][8] = {};
namespace {
#include "loadable_contract.inc"  // closes it, as LoadMissing.hpp does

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
