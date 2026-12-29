// The loader's track control rows and followAudio (LoadRows.hpp, LoadFollow.hpp, extracted by
// tests/test_loadable.py) under the real project writer: the GUI role has accepted both
// slots, then the audio role's answer refuses the first one, or hasn't come yet. A project
// saved after that has what both kept, without a call to code that has been given back. The refused one's part goes
// back on the worker, and it can be loaded again.
#include <initializer_list>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "project_stock.hpp"
#include "player_machines.hpp"
#include "project_master.hpp"
#pragma GCC diagnostic ignored "-Wunused-function"
#include <LoadWanted.hpp>
#include <TrackControlProject.cpp>

typedef opxy::u32 u32;
typedef opxy::u8 u8;
typedef std::uintptr_t Address;
using opxy::platform::ControlMachine;

extern "C" void sdk_control_forget() {}
void opxy::platform::control_loaded(const ControlMachine&) {}
opxy::platform::AuxService sdk_aux;
namespace opxy { namespace platform { void barrier() {} } }

opxy::platform::Address opxy::platform::host_stock_address(Address address) {
    if (const Address at = project_stock::at(address)) return at;
    std::abort();
}

// The loader's side, in a namespace of its own: both sides have a `kept`.
namespace loader {
namespace contract { using namespace opxy::platform::contract; }
const u32 kSlots = 2, kControlBytes = 52;
struct Extension { u32 sites; };
struct Slot { ControlMachine* control; u32 number, page, reason, l2; const char* id; void* machine; u32 taken, l2Entry; const opxy::platform::MachineRecord* made; const void* player; void* own; const void* tape; const Extension* extension; const char* need; bool active, running, placed, leaving, away, gone; u32 left, refused, counted, countedGui; };
struct Gui { Address entries[8]; };
struct Placed { u32 display; Gui gui; Address controlState; u32 controlBytes; };
struct Display { const void* record; };
Slot slotOf(u32 number, const char* id) {
    Slot s = {};
    s.number = number, s.page = number + 100, s.id = id, s.taken = 1, s.placed = true;
    return s;
}
Slot slot_state[kSlots] = {slotOf(100, "first"), slotOf(101, "second")};
Slot* slots = slot_state;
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
#include "entry_points.hpp"
struct EntryPoints {
    struct { int (*at())() { return &page_ready; } } ready;
    EntryPoint<void(u32)> controlReset;
    EntryPoint<void(u32, const opxy::control::Input*, opxy::control::Overlay*)> control;
    EntryPoint<u32(unsigned char*)> controlSave;
    EntryPoint<void(const unsigned char*, u32)> controlLoad;
};
EntryPoints entries[kSlots];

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
void (*during_save)();  // what the GUI's main task does while the worker saves
template <u32 K> u32 part_save(void*, unsigned char* data, u32) {
    called(K);
    if (reinterpret_cast<Address>(data) % 4) std::puts("a save's buffer is not on a word"), std::exit(1);
    if (during_save) during_save();
    data[0] = static_cast<unsigned char>('a' + K);
    return 1;
}
template <u32 K> void part_load(void*, const unsigned char*, u32) { called(K); }

// What followAudio uses besides.
const u32 kDisagree = 23;
bool audio_role, status_due;
void forgetPage(u32) {}
const char* const kMessages[32] = {};
contract::Newest newest;
contract::Wanted wants;
// The answer: slot 0 as `state` says, slot 1 active.
bool answer(u32 state)
{
    const unsigned char states[kSlots] = {static_cast<unsigned char>(state), contract::kActive};
    bool whole = false;
    contract::sendRows(2, states, kSlots, contract::kResting, wants.number, [](u32) { return 0u; },
                       [&](const unsigned char* m, u32 bytes) { whole = newest.take(m, bytes); });
    return whole;
}
u32 handled;
bool answered;
u32 sdk_voice_ticks() { return 0; }
template <class T> u32 put(u32 at, T) { return at; }
template <class T, class V> u32 put(u32 at, T, V) { return at; }
void emit(u32) {}
const char* activateGui(u32 k) { slot_state[k].active = true; return nullptr; }
void sendWants() {}
bool extension_runs;
bool sdkExtensionsRelease(u32) { return !extension_runs; }
void noteExtensions() {}
void sdk_input_monitor_startup() {}
void sdk_master_loaded() {}
void heapHold(u32) {}
void switchSites() {}
u32 heapUsed() { return 0; }
void writeStatus() {}
void save(bool) {}
}
extern "C" {
const ControlMachine* sdk_control_machines = loader::runtime_control;
u32 sdk_control_machine_count = 0;
void (*sdk_control_stopping)(const ControlMachine&) = nullptr;
void (*sdk_control_starting)(const ControlMachine&) = nullptr;
static const opxy::platform::CompanionMachine no_companions[] = {{nullptr, nullptr, nullptr, false}};
const opxy::platform::CompanionMachine* sdk_companion_machines = no_companions;
u32 sdk_companion_reserved = 0;
}
namespace loader {
static void stopControl(u32);
static void hideRows(Slot& s) { stopControl(static_cast<u32>(&s - slots)); }  // no other rows here
static void freeRows(u32) {}
static u32 frames;
static void stopGui(u32 k) { slots[k].active = false, hideRows(slots[k]); }
static bool held;  // by a track, as a player can be
static bool letGo(Slot& s) { if (!held) s.running = s.active = false; return !held; }
static void went(Slot& s) { s.left = frames; }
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

// A slot that rests and is loaded again, as itself or as a whole machine: one row, in its place, that others may
// keep a pointer to. While it rests it is not ready, and its callbacks reach nothing.
static int again() {
    using namespace loader;
    const ControlMachine* const row = &sdk_control_machines[0];
    static ControlMachine own = {};
    own.id = row->id;
    own.name = "part's";
    own.saved_bytes = 1;
    own.reset = [](u32) { called(0); };
    own.control = [](u32, const opxy::control::Input*, opxy::control::Overlay*) { called(0); };
    own.save = [](u8* data) -> u32 { called(0); data[0] = 'w'; return 1; };
    own.load = [](const u8*, u32) { called(0); };
    opxy::platform::MachineRecord record = {};
    record.control = &own;
    alignas(4) u8 data[4] = {};
    for (u32 turn = 0; turn < 3; ++turn) {
        hideRows(slots[0]);
        slots[0].made = nullptr;
        given_back[0] = true;
        if (row->ready() == 1 || sdk_control_machine_count != kSlots) return 5;
        row->reset(0);
        row->control(0, nullptr, nullptr);
        row->load(data, 1);
        if (row->save(data)) return 6;
        given_back[0] = false;
        if (turn == 1) slots[0].made = &record, putControl(0, own);
        else add<0>();
        if (row->ready() != 1 || sdk_control_machine_count != kSlots || std::strcmp(row->name, "first")) return 7;
        row->reset(0);
        row->control(0, nullptr, nullptr);
        row->load(data, 1);
        if (row->save(data) != 1 || data[0] != (turn == 1 ? 'w' : 'a')) return 8;
    }
    return 0;
}

// loaded_control_off refused|damaged|silent|again: prints what the project keeps; saving: one stopped during a save; extension: that one whose
// callbacks run keeps its memory.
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
    for (u32 k = 0; k < kSlots; ++k) {
        entries[k].controlReset.write(&controlResetFor, k), entries[k].control.write(&controlFor, k);
        entries[k].controlSave.write(&controlSaveFor, k), entries[k].controlLoad.write(&controlLoadFor, k);
    }
    LoadedControl controls[kSlots] = {};
    if (!std::strcmp(argv[1], "saving")) {
        loaded_controls = controls;
        add<0>();
        during_save = [] { during_save = nullptr; stopControl(0); };
        alignas(4) u8 data[4] = {};
        const u32 bytes = controlSaveFor(data, 0);  // the copy it began with is whole
        std::printf("%u%c%u", bytes, data[0], controlSaveFor(data, 0));
        return 0;
    }
    loaded_controls = controls;
    add<0>();
    add<1>();
    forget_kept();  // the project open meanwhile
    if (!std::strcmp(argv[1], "again")) return again();
    static unsigned char now[kSlots], sent[kSlots], says[kSlots], rows[kSlots * contract::kWantRowBytes];
    static u32 crcs[kSlots];
    wants.wanted = now, wants.sent = sent, wants.slots = newest.slots = kSlots;
    newest.says = says, newest.crcs = crcs, newest.coming = rows, newest.silence = contract::kResting, newest.open = true;
    for (u32 k = 0; k < kSlots; ++k) wants.want(k, true);
    wants.due(0);
    const bool damaged = !std::strcmp(argv[1], "damaged");  // which stands until the restart, where no room doesn't
    if (damaged || !std::strcmp(argv[1], "refused")) {
        const u32 state = damaged ? 4 : 17;
        if (!answer(state)) return 9;
        // A running one the audio role refuses goes on while a track has it.
        slots[0].active = slots[0].away = held = true;
        followAudio();
        if (!slots[0].active || slots[0].away || slots[0].leaving || slots[0].refused) return 11;
        slots[0].away = true, held = false;
        if (!answer(state)) return 9;
    }
    const bool silent = !newest.heard;
    followAudio();
    if (answered == silent || slots[1].active == silent || slots[0].active || !wants.wanted[0]) return 3;
    if (!silent) {
        if (slots[0].refused != (damaged ? 0 : 17) || slots[0].reason != (damaged ? 4 : 0) || !slots[0].leaving) return 10;
        giveBack(slots[0]);  // as the worker does
    }
    std::FILE* const file = std::tmpfile();
    opxy::platform::project_file::ZipWriter zip;
    zip.start(file);
    opxy::platform::project_file::PartWriter part(zip, opxy::platform::project_file::modMemory.next());
    part.begin("kept");
    sdk_control_kept_write(&part, "/fat32/projects/workspace.openxy");
    part.end();
    zip.end();
    std::fseek(file, 30 + 4, SEEK_SET);  // past the entry's header and name
    for (int c; (c = std::fgetc(file)) != EOF;) std::putchar(c);
    std::fclose(file);
    // A new project gives each machine nothing back, and holds nothing.
    forget_kept();
    return host_heap::blocks ? 4 : 0;
}
