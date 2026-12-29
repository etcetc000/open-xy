// What a save writes and a track control machine gets back: the real units, stock's project known bytes, and a
// machine that keeps a few bytes.
#define PROJECT_CONTROL
#include <cstdio>
#include <cstdlib>
#include <string>
#include "project_stock.hpp"
#ifdef OPXY_MULTI_LFO
#ifndef LFO_FROM_FILE  // off: no file has turned them on
#define OPXY_MULTI_LFO_ROOM
#endif
#include <MultiLfoState.cpp>
#include "multi_lfo_patterns.hpp"
#ifdef LFO_FROM_FILE
void* opxy::platform::multi_lfo::keepBlock(opxy::u32 bytes) { return std::malloc(bytes); }
void opxy::platform::multi_lfo::giveBlock(void* block) { std::free(block); }
#endif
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
#include <TrackControlProject.cpp>
extern "C" void sdk_control_forget() {}
void opxy::platform::control_loaded(const opxy::platform::ControlMachine&) {}

extern "C" void sdkProjectKept(void* part, const char* path) { sdk_control_kept_write(part, path); }
extern "C" opxy::u32 sdkProjectLoaded(void* section, const char* path) { return sdk_control_kept_load(section, path); }

using opxy::platform::Address;

namespace {
std::string project_bytes(void*) {
    std::string bytes;
    for (unsigned i = 0; i < 5000; ++i) bytes += static_cast<char>(i * 7 % 256);
    return bytes;
}
bool opens;
opxy::u32 read_project(void*, std::FILE*) { return opens; }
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
opxy::u32 copied;  // what the machine heard with its data (project_copied)
void load(const opxy::u8* data, opxy::u32 bytes) {
    loaded = bytes;
    copied = sdk_control_project_copied();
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
// Stock's copy, which says that it went well when the card was full.
opxy::u32 stock_copy(const char* from, const char* to, opxy::u32) {
    void* const in = host_storage::open(from, "rb");
    void* const out = in ? host_storage::open(to, "wb") : nullptr;
    char bytes[64];
    while (const opxy::u32 n = out ? host_storage::read(bytes, 1, sizeof bytes, in) : 0) host_storage::write(bytes, 1, n, out);
    if (out) host_storage::close(out);
    if (in) host_storage::close(in);
    return out != nullptr;
}
// Stock's part in "rename", which saves the open project first: that save, its result, and what was typed.
unsigned char saved_well;
opxy::platform::StockString typed;
opxy::u32* used();
void save_open_project(void*) { saved_well = project_stock::save_open(used(), project_stock::open_path.c_str()) != 0; }
void refresh_list() {}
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
    case 0x8c040a6c: return reinterpret_cast<Address>(&stock_copy);
    case 0x8d574804: return reinterpret_cast<Address>(&save_open_project);
    case 0x8d56e2a0: return reinterpret_cast<Address>(&refresh_list);
    case 0x8406f47c: return reinterpret_cast<Address>(&saved_well);
    case 0x84ebaae4: return reinterpret_cast<Address>(&typed);
    case 0x8d588114: return reinterpret_cast<Address>(&stock_clear);
    case 0x8d588988: return reinterpret_cast<Address>(&stock_clear);
    case 0x8d4e19d8: return reinterpret_cast<Address>(&stock_name);
    case 0x86c05ca4: return reinterpret_cast<Address>(&gui_board);
    case 0x840a0528: return reinterpret_cast<Address>(&loading);
    }
    if (const Address at = project_stock::at(address)) return at;
    std::abort();
}

namespace {
// Stock's project, with a pattern for each machine and player there is.
opxy::u32* used() {
    static opxy::u32 project[0x54076c / 4];
    static const opxy::u32 kTrack = 0x53f44, kPattern = 0x53f4;
    opxy::u32 engines = 0, effects = 0, players = 0, type = 0;
    const auto word = [](opxy::u32 track, opxy::u32 pattern, opxy::u32 at) -> opxy::u32& {
        return project[(0xd7c + track * kTrack + pattern * kPattern + at) / 4];
    };
    for (opxy::u32 track = 0; track < 16; ++track) word(track, 0, 0x53f40) = 16;
    for (const auto* m = sdk_companion_machines; m->id; ++m) {
        opxy::u32& n = m->effect ? effects : engines;
        const opxy::u32 track = m->effect ? 14 : n < 128 ? n / 16 : 11;
        word(track, n++ % 16, 0x18) = static_cast<opxy::u32>(reinterpret_cast<Address>(m->number));
    }
    for (opxy::u32 at = 0; sdkPlayerMachine(&at, &type); ++players) word(players / 16, players % 16, 0x34) = type;
    return project;
}
}

// project_companion <path> <whether stock can save and load> [read | clear | random | busy | again | next | name]:
// saves, or loads the project, starts a new one (clear or random), or tries to while a project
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
    const char* const song = argv[1];
    opens = project_stock::writes = std::atoi(argv[2]) != 0;
    project_stock::write = project_bytes;
    project_stock::read = read_project;
    holding = std::getenv("HOLD") != nullptr;
    // The aux service, as its startup fills it in (unless NOAUX: a build without it).
    if (!std::getenv("NOAUX")) sdk_aux = opxy::platform::AuxService{nullptr, nullptr, aux_kept, aux_restore, aux_forget};
#ifdef OPXY_MULTI_LFO
    if (std::getenv("LFO")) {
        opxy::platform::multi_lfo::Settings copy = {1, 6, {100, -200, 300, 0, 5, 6, 7, -8}};
        if (!opxy::platform::multi_lfo::set(2, 1, copy) || !opxy::platform::multi_lfo::show(2, 1)) return 3;
    }
#endif
    if (argc == 3 || master) return project_stock::save_open(used(), song) == opens ? 0 : 1;
    const std::string mode = argv[3];
    loading = mode == "busy";
    if (mode == "name") {
        // The open project's name: inline, in a block of its own (given back), cut to the room, none while loading.
        project_name = song;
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
        sdkProjectLoad(used(), song);
        std::printf("held %d%s\n", host_heap::blocks,
                    opxy::platform::project_file::sections.leftOut ? " left-out" : "");
        if (mode == "next") sdk_project_clear(0, 0, 0);
        const bool saved = project_stock::save_open(used(), song) == opens;
        forget_kept();
        return saved && !host_heap::blocks ? 0 : 1;
    }
    if (mode == "copy") {  // the song isn't open. FAIL: the card's call that fails
        const char* const fail = std::getenv("FAIL");
        host_storage::fail_at = fail ? std::atoi(fail) : 0;
        std::printf("%u\n", sdkProjectDuplicate(song, std::getenv("TO"), 0));
        return host_storage::left_open;
    }
    if (mode == "rename") {
        project_stock::open_path = song;
        project_stock::set_string(&typed, std::getenv("TO"));
        sdkProjectLoad(used(), song);
        sdkProjectRenameOpen(nullptr);
        std::printf("%08x\n", copied);
        forget_kept();
        return saved_well ? 0 : 1;
    }
    if (mode == "as" || mode == "heard") {
        // What the machine hears when the song is opened (heard) or when it is saved to TO then (as), and how many bytes
        // it has. OPEN: the open project, as op1.json names it, the song without it. CLEAR: a new project is made in
        // between. LATE: the machine is turned on after the load. SAVE: the song is saved again afterwards.
        const char* const open = std::getenv("OPEN");
        project_stock::open_path = open ? open : song;
        sdkProjectLoad(used(), song);
        if (std::getenv("CLEAR")) sdk_project_clear(0, 0, 0);
        if (std::getenv("LATE")) give_held(sdk_control_machines[0]);
        if (mode == "as") {
            loaded = 99, copied = 0;
            if (!project_stock::save_open(used(), std::getenv("TO"))) return 1;
        }
        std::printf("%08x/%u\n", copied, loaded == 99 ? 0 : loaded);
        const bool saved = !std::getenv("SAVE") || project_stock::save_open(used(), song);
        forget_kept();
        return saved && !host_heap::blocks && !sdk_control_project_copied() ? 0 : 1;
    }
    if (mode == "read") {
        sdkProjectLoad(used(), song);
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
