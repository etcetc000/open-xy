// Host boundary double for the real project companion writer: stock's newlib file
// calls are host stdio, stock's save writes known bytes or fails, and a track
// control machine keeps a few bytes.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <ProjectCompanion.cpp>
#ifdef OPXY_MULTI_LFO
#include <MultiLfoState.cpp>
#include "multi_lfo_patterns.hpp"
void opxy::platform::multi_lfo::readAudioFront(opxy::u32, Settings& out) { out = {}; }
// The copies' B3 transport: counted, not sent.
namespace { opxy::u32 lfo_messages; }
void opxy::platform::multi_lfo::send(opxy::u32, opxy::i32) { ++lfo_messages; }
// Stock's LFO storage on track 3: a value LFO, which showing LFO 2 moves to a slot.
void opxy::platform::multi_lfo::readStock(opxy::u32, Settings& out) { out = {1, 1, {11, 12, 13, 14, 15, 16, 17, 18}}; }
void opxy::platform::multi_lfo::loadStock(opxy::u32, const Settings&) {}
#endif

#include "player_machines.hpp"
#include "project_master.hpp"
#include "host_heap.hpp"
#include <TrackControlProject.cpp>
extern "C" void sdk_control_forget() {}
void opxy::platform::control_loaded(const opxy::platform::ControlMachine&) {}

extern "C" opxy::u32 sdk_project_kept(void* file) {
#ifdef OPXY_MULTI_LFO
    if (std::getenv("LFO") && sdk_companion_reserved != 280) std::abort();
#endif
    return sdk_control_kept_write(file);
}
extern "C" void sdk_project_loaded(const char* path) { sdk_control_kept_load(path); }
// What startup.cpp gives a build without the step-lock handles.
extern "C" opxy::u32 sdk_project_locks_size(void*, opxy::u32 room) {
#ifdef OPXY_MULTI_LFO
    if (std::getenv("LFO") && room + 280 + kPartsRoom != locks_budget()) std::abort();
#else
    (void)room;
#endif
    return 0;
}
extern "C" void sdk_project_locks_write(void*) {}
extern "C" void sdk_project_locks_begin() {}
extern "C" void sdk_project_locks_byte(opxy::u32) {}
extern "C" void sdk_project_locks_loaded(void*, opxy::u32) {}
// What startup.cpp gives a build without players' project state.
extern "C" opxy::u32 sdk_project_players_size() { return 0; }
extern "C" unsigned sdk_project_players_write(void*) { return 0; }
extern "C" void sdk_project_players_begin() {}
extern "C" void sdk_project_players_entry(opxy::u32) {}
extern "C" void sdk_project_players_id(const char*, opxy::u32) {}
extern "C" void sdk_project_players_state() {}
extern "C" void sdk_project_players_byte(opxy::u32) {}
extern "C" void sdk_project_players_end(opxy::u32) {}
extern "C" void sdk_project_players_loaded(void*, opxy::u32) {}
extern "C" opxy::u32 sdk_project_players_room(opxy::u32) { return 0; }
extern "C" void sdk_project_players_part(opxy::u32) {}
extern "C" void sdk_project_players_kept(opxy::u32, const char*, opxy::u32) {}
extern "C" void sdk_project_players_words() {}

using opxy::platform::Address;

namespace {
const char* saving;
unsigned save_result;
void* open_file(const char* path, const char* mode) { return std::fopen(path, mode); }
opxy::u32 read_file(void* data, opxy::u32 size, opxy::u32 count, void* file) {
    return static_cast<opxy::u32>(std::fread(data, size, count, static_cast<std::FILE*>(file)));
}
opxy::u32 write_file(const void* data, opxy::u32 size, opxy::u32 count, void* file) {
    return static_cast<opxy::u32>(std::fwrite(data, size, count, static_cast<std::FILE*>(file)));
}
int close_file(void* file) { return std::fclose(static_cast<std::FILE*>(file)); }
opxy::u32 stock_save(void*, const char* path) {
    if (!save_result) return 0;
    std::FILE* file = std::fopen(path, "wb");
    for (unsigned i = 0; i < 5000; ++i) std::fputc(static_cast<int>(i * 7 % 256), file);
    std::fclose(file);
    return save_result;
}
const char* number(unsigned n) { return reinterpret_cast<const char*>(static_cast<Address>(n)); }
}

namespace {
// Track control: one machine keeps five bytes, one keeps nothing.
const opxy::u8 saved_bytes[5] = {'s', 't', 'a', 't', 0xff};
opxy::u32 loaded = 99;
opxy::u8 loaded_bytes[16];
int ready() { return !std::getenv("OFF"); }  // OFF: the keeping machine is off
opxy::u32 save(opxy::u8* data) {
    for (opxy::u32 i = 0; i < 5; ++i) data[i] = saved_bytes[i];
    return 5;
}
void load(const opxy::u8* data, opxy::u32 bytes) {
    loaded = bytes;
    for (opxy::u32 i = 0; i < bytes && i < 16; ++i) loaded_bytes[i] = data[i];
}
}

extern "C" {
static const opxy::platform::ControlMachine sdk_control_machines_rows[] = {
    {nullptr, ready, nullptr, nullptr, "morph", 16, save, load, true, 1u << 11, nullptr, {}, false, false},
    {nullptr, ready, nullptr, nullptr, "plain", 0, nullptr, nullptr, false, 0, nullptr, {}, false, false},
    {nullptr, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, false, 0, nullptr, {}, false, false}};
const opxy::platform::ControlMachine* sdk_control_machines = sdk_control_machines_rows;
opxy::u32 sdk_control_machine_count = 2;
void (*sdk_control_stopping)(const opxy::platform::ControlMachine&) = nullptr;
void (*sdk_control_starting)(const opxy::platform::ControlMachine&) = nullptr;
}

// Aux tracks (AuxTracks.cpp): a machine may hold patterns of track 11, with
// the stock role's eight controls kept aside for each; when HOLD is set, the
// fixture holds patterns 0 and 10, whose keys sort apart ("0", "10").
namespace {
bool holding;
opxy::i32 held_controls[2][8] = {{1, 2, 3, -4, 0x7fffffff, 6, 7, 8}, {9, 0, 0, 0, 0, 0, 0, -1}};
opxy::u32 restored_count;
opxy::u32 restored[4][2];
opxy::i32 restored_controls[4][8];
}
opxy::platform::AuxService sdk_aux;
namespace {
const opxy::i32* aux_kept(opxy::u32 track, opxy::u32 pattern) {
    if (!holding || track != 11) return nullptr;
    return pattern == 0 ? held_controls[0] : pattern == 10 ? held_controls[1] : nullptr;
}
void aux_restore(opxy::u32 track, opxy::u32 pattern, const opxy::i32* controls) {
    if (restored_count == 4) return;
    restored[restored_count][0] = track;
    restored[restored_count][1] = pattern;
    for (opxy::u32 i = 0; i < 8; ++i) restored_controls[restored_count][i] = controls[i];
    ++restored_count;
}
void aux_forget() { restored_count = 0; }
}

namespace {
opxy::u32 stock_read(void*, const char*) { return save_result; }
// Stock's two project clears, and its loading flag, which makes them do nothing.
opxy::u32 loading, clears;
// Stock's project name: a 28-byte string on the device, its text inline up to 15 characters.
struct HostString {
    opxy::u32 allocator;
    union { char text[16]; char* allocated; };
    opxy::u32 length, capacity;
};
const char* project_name = "";
unsigned char gui_board = 1;
void stock_name(HostString* to) {
    to->length = static_cast<opxy::u32>(std::string(project_name).size());
    to->capacity = to->length < 16 ? 15 : to->length;
    char* const text = to->length < 16 ? to->text : (to->allocated = static_cast<char*>(host_heap::take(0, to->length + 1)));
    for (opxy::u32 i = 0; i <= to->length; ++i) text[i] = project_name[i];
}
opxy::u32 stock_clear(opxy::u32, opxy::u32, opxy::u32) { if (!loading) ++clears; return 0; }
}

static const opxy::platform::CompanionMachine sdk_companion_machines_rows[] = {
    {"karplus", number(36), number(84), false},
    {"pingpong", number(40), number(21), true},
    {"skipped", number(0), number(0), false},  // a kit machine left out of the selection
    {"timestretch", number(35), number(7), false},
    {nullptr, nullptr, nullptr, false}
};
const opxy::platform::CompanionMachine* sdk_companion_machines = sdk_companion_machines_rows;

Address opxy::platform::host_stock_address(Address address) {
    switch (address) {
    case 0x8fed0348: return reinterpret_cast<Address>(&open_file);
    case 0x8fed05bc: return reinterpret_cast<Address>(&read_file);
    case 0x8fed0780: return reinterpret_cast<Address>(&write_file);
    case 0x8fed00ae: return reinterpret_cast<Address>(&close_file);
    case 0x8d599074: return reinterpret_cast<Address>(&stock_save);
    case 0x8d599b10: return reinterpret_cast<Address>(&stock_read);
    case 0x8d588114: return reinterpret_cast<Address>(&stock_clear);
    case 0x8d588988: return reinterpret_cast<Address>(&stock_clear);
    case 0x8d4e19d8: return reinterpret_cast<Address>(&stock_name);
    case 0x86c05ca4: return reinterpret_cast<Address>(&gui_board);
    case 0x840a0528: return reinterpret_cast<Address>(&loading);
    }
    if (const Address at = host_heap::at(address)) return at;
    std::abort();
}

// project_companion <path> <stock result> [read | clear | random | busy | again | next | name]: saves, or
// loads the project, starts a new one (clear or random), or tries to while a project
// is loading (busy), and prints what the keeping machine got back as hex, or "none".
// name prints the open project's name (<path>) three times, with less room each.
// again loads the project and saves it; next loads it, starts a new one and saves that there. FULL: no room to hold.
int main(int argc, char** argv) {
    if (argc != 3 && argc != 4 && argc != 5) return 2;
    char* packet_end=nullptr;
    const unsigned packet=argc>=4 ? static_cast<unsigned>(std::strtoul(argv[3],&packet_end,10)) : 0;
    const bool master=argc>=4 && argv[3][0] && packet_end && !*packet_end;
    if(master)opxy::platform::master_filter::test_enable(packet);
    if(argc==5){
        if(!master)return 2;
        opxy::platform::master_filter::test_parameter_count=5;
        for(unsigned i=1;i<5;++i)opxy::platform::master_filter::menu.values[i]=static_cast<int>(i*1234567);
    }
    saving = argv[1];
    save_result = static_cast<unsigned>(std::atoi(argv[2]));
    holding = std::getenv("HOLD") != nullptr;
    // The aux service, as its startup fills it in (unless NOAUX: a build without it).
    if (!std::getenv("NOAUX")) sdk_aux = opxy::platform::AuxService{nullptr, nullptr, aux_kept, aux_restore, aux_forget};
#ifdef OPXY_MULTI_LFO
    if (std::getenv("LFO")) {
        opxy::platform::multi_lfo::Settings copy = {1, 6, {100, -200, 300, 0, 5, 6, 7, -8}};
        if (!opxy::platform::multi_lfo::set(2, 1, copy) || !opxy::platform::multi_lfo::show(2, 1)) return 3;
    }
#endif
    if (const char* chain = std::getenv("CHAIN")) {  // send,position,effect number; ...
        sdk_send_chain_live = 1;
        for (unsigned s, at, effect; std::sscanf(chain, "%u,%u,%u", &s, &at, &effect) == 3;) {
            auto& slot = sdk_send_chain.slots[s][at];
            slot = {1, effect, {0, 1, 2, 3, 4, 5, -6, 0x7fffffff}};
            chain = std::strchr(chain, ';');
            if (!chain++) break;
        }
    }
    if (argc == 3 || master) return sdk_project_save(nullptr, saving) == save_result ? 0 : 1;
    const std::string mode = argv[3];
    loading = mode == "busy";
    if (mode == "name") {
        // The open project's name: inline, in a block of its own (given back), cut to the room, none while loading.
        project_name = saving;
        for (const unsigned room : {32u, 13u, 1u}) {
            char name[33];
            for (char& c : name) c = '#';
            const unsigned n = sdk_control_project_name(name, room);
            if (n != std::string(name).size() || n >= room || name[room] != '#') return 1;
            std::printf("%s|", name);
        }
        gui_board = 0;
        char wrong[4];
        if (sdk_control_project_name(wrong, 4)) return 1;   // the audio role: stock's string is the GUI's
        gui_board = 1;
        loading = 1;
        char none[4] = "old";
        if (sdk_control_project_name(none, 4) || none[0] || sdk_control_project_name(nullptr, 4) ||
            sdk_control_project_name(none, 0)) return 1;
        std::printf("%d\n", host_heap::blocks);
        return 0;
    }
    host_heap::full = std::getenv("FULL") != nullptr;
    if (mode == "again" || mode == "next") {
        sdk_control_kept_load(saving);
        std::printf("held %d\n", host_heap::blocks);
        if (mode == "next") sdk_project_clear(0, 0, 0);
        const bool saved = sdk_project_save(nullptr, saving) == save_result;
        forget_kept();
        return saved && !host_heap::blocks ? 0 : 1;
    }
    if (mode == "read") {
        // The companion's load hook (project_load.cpp tests it) gives track control
        // the path after a load that succeeds, and nothing after one that fails.
        if (save_result) sdk_control_kept_load(saving);
    } else if (mode == "clear" || mode == "busy") {
        sdk_project_clear(0, 0, 0);
        if (clears != (loading ? 0u : 1u)) return 1;
    } else if (mode == "random") {
        sdk_project_clear_random(0, 0, 0);
        if (clears != 1) return 1;
    } else {
        return 2;
    }
#ifdef OPXY_MULTI_LFO
    if (std::getenv("LFO") && opxy::platform::multi_lfo::any() != (mode == "busy")) return 4;
#endif
    for (opxy::u32 r = 0; r < restored_count; ++r) {
        std::printf("aux %u %u", restored[r][0], restored[r][1]);
        for (opxy::u32 i = 0; i < 8; ++i) std::printf(" %d", restored_controls[r][i]);
        std::printf("\n");
    }
    if (loaded == 99) std::printf("none\n");
    else {
        for (opxy::u32 i = 0; i < loaded; ++i) std::printf("%02x", loaded_bytes[i]);
        std::printf("/%u\n", loaded);
    }
    return 0;
}

// The machine tables are this fixture's own (above); startup would build them on the device.
extern "C" void sdk_machine_tables() __asm__("sdk_machine_tables");
void sdk_machine_tables() {}
