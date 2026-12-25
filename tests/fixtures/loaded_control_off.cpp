// The loader's track control rows and followAudio (LoadRows.hpp, LoadFollow.hpp, extracted by
// tests/test_loadable.py) under the real project writer: the GUI role has accepted both
// slots, then the audio role's answer turns the first one off, or never comes. A project
// saved after that must not call the first slot's code, which has been given back.
#include <initializer_list>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <MachineRecord.hpp>
#include <TrackControlProject.cpp>

typedef opxy::u32 u32;
typedef opxy::u8 u8;
typedef std::uintptr_t Address;
using opxy::platform::ControlMachine;

extern "C" void sdk_control_forget() {}
void opxy::platform::control_loaded(const ControlMachine&) {}
opxy::platform::AuxService sdk_aux;
namespace opxy { namespace platform { void barrier() {} } }

namespace {
u32 write_file(const void* data, u32 size, u32 count, void* file) {
    return static_cast<u32>(std::fwrite(data, size, count, static_cast<std::FILE*>(file)));
}
}
opxy::platform::Address opxy::platform::host_stock_address(Address address) {
    if (address == 0x8fed0780) return reinterpret_cast<Address>(&write_file);
    std::abort();
}

// The loader's side, in a namespace of its own: both sides have a `kept`.
namespace loader {
namespace contract { const u32 kConflict = 29; }
const u32 kSlots = 2, kControlBytes = 52;
#define OPXY_LOAD_EACH(f) {&f<0>, &f<1>}
struct Extension { u32 sites; };
struct Slot { u32 number, page, reason, l2; const char* id; void* machine; u32 taken, l2Entry; const opxy::platform::MachineRecord* made; void* own; const Extension* extension; const char* need; bool running; u32 counted, countedGui; };
struct Gui { Address entries[8]; };
struct Placed { u32 display; Gui gui; Address controlState; u32 controlBytes; };
struct Display { const void* record; };
Slot slot_state[kSlots] = {{100, 200, 0, 0, "first", nullptr, 1}, {101, 201, 0, 0, "second", nullptr, 1}};
Slot* slots = slot_state;
namespace loaded { void* bySlot[kSlots]; }
const u32 slot_count = kSlots, runtime_rows = kSlots;
ControlMachine runtime_control[kSlots];
unsigned char records[kSlots][kControlBytes];
const unsigned char* descs[kSlots] = {records[0], records[1]};
u32 desc_bytes[kSlots] = {kControlBytes, kControlBytes};
const void* kept[kSlots];
Display displays[kSlots];
alignas(8) unsigned char states[kSlots][16];
bool given_back[kSlots];

u32 get32(const unsigned char* p) { return p[0] | p[1] << 8 | p[2] << 16 | static_cast<u32>(p[3]) << 24; }
bool powerOfTwo(u32 v, u32 low, u32 high) { return v >= low && v <= high && !(v & (v - 1)); }
unsigned char* atAddress(Address a) { return reinterpret_cast<unsigned char*>(a); }
const unsigned char* descRecord(const unsigned char* d, u32, u32, u32) { return d; }
int page_ready() { return 1; }  // the generic page stays registered
int (*const kReady[kSlots])() = {&page_ready, &page_ready};

void giveLast(Slot& s) {
    --s.taken;
    given_back[&s - slots] = true;
}
// The slots' own code: a call after it was given back is the crash.
void called(u32 k) {
    if (!given_back[k]) return;
    std::printf("slot %u called after its code was given back\n", static_cast<unsigned>(k));
    std::exit(1);
}
template <u32 K> void part_reset(void*) { called(K); }
template <u32 K> void part_control(void*, const opxy::control::Input*, opxy::control::Overlay*) { called(K); }
template <u32 K> u32 part_save(void*, unsigned char* data, u32) {
    called(K);
    data[0] = static_cast<unsigned char>('a' + K);
    return 1;
}
template <u32 K> void part_load(void*, const unsigned char*, u32) { called(K); }

// What followAudio uses besides.
const bool kPreload = false;
const u32 kDisagree = 23, kGuiWait = 20;
const char* const kMessages[32] = {};
struct { u32 got; } assembly;
unsigned char received[kSlots];
u32 heard, sent_at, now;
bool sent, answered, settled;


u32 sdk_voice_ticks() { return now; }
u32 addL2(Slot&) { return 0; }
template <class T> u32 put(u32 at, T) { return at; }
template <class T, class V> u32 put(u32 at, T, V) { return at; }
void emit(u32) {}
void showPart(u32) {}
void activateMachine(Slot&) {}  // for the other kinds
void giveSavedStates() {}      // for players
void sdkExtensionsActivate(u32) {}
bool extension_runs;
bool sdkExtensionsRelease(u32) { return !extension_runs; }
void noteExtensions() {}
void sdk_input_monitor_startup() {}
void sdk_master_loaded() {}
void heapHold(u32) {}
void switchSites() {}
bool showMachine(u32) { return true; }
u32 heapUsed() { return 0; }
void writeStatus() {}
void save(bool) {}
}
extern "C" {
const ControlMachine* sdk_control_machines = loader::runtime_control;
u32 sdk_control_machine_count = 0;
static const opxy::platform::CompanionMachine no_companions[] = {{nullptr, nullptr, nullptr, false}};
const opxy::platform::CompanionMachine* sdk_companion_machines = no_companions;
u32 sdk_companion_reserved = 0;
}
namespace loader {
static void hideRows(Slot&) {}  // no machine's rows here
#include "loaded_control.inc"

template <u32 K> void add() {
    records[K][0] = 1;    // keeps a byte with projects
    records[K][8] = 1;    // unique
    records[K][44] = 16;  // its state's bytes and alignment
    records[K][48] = 8;
    Placed o = {};
    o.gui.entries[2] = reinterpret_cast<Address>(&part_reset<K>);
    o.gui.entries[3] = reinterpret_cast<Address>(&part_control<K>);
    o.gui.entries[4] = reinterpret_cast<Address>(&part_save<K>);
    o.gui.entries[5] = reinterpret_cast<Address>(&part_load<K>);
    o.controlState = reinterpret_cast<Address>(states[K]);
    o.controlBytes = 16;
    addControl(K, o);
}
}

// loaded_control_off refused|silent: prints what the project keeps; extension: that one whose callbacks run keeps its
// memory.
int main(int argc, char** argv) {
    using namespace loader;
    if (argc != 2) return 2;
    if (!std::strcmp(argv[1], "extension")) {
        static const Extension extension = {0};
        slots[0].extension = &extension;
        for (const bool runs : {true, false}) {
            extension_runs = runs;
            giveBack(slots[0]);
            std::printf("%d%d ", given_back[0], slots[0].extension != nullptr);
        }
        return 0;
    }
    LoadedControl controls[kSlots] = {};
    loaded_controls = controls;
    add<0>();
    add<1>();
    sent = true;
    if (!std::strcmp(argv[1], "refused")) {
        received[0] = 17;
        assembly.got = kSlots;
        heard = 1;
    } else {
        now = kGuiWait;
    }
    followAudio();
    if (!answered) return 3;
    sdk_control_kept_write(stdout);
    // A new project gives each machine nothing back.
    forget_kept();
    return 0;
}
