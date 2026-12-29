// Players' project bytes across builds that run them or not: the real project units (project_stock.hpp), the real player_project service (PlayerProject.cpp), the real
// lifecycle (PlayerLifecycle.cpp), the real ID lookup (PlayerMachines.cpp) and, in a loader base
// (FIXTURE_LOADER), the loader's own stand-ins and rooms (LoadStandIns.hpp "waiting player", LoadRooms.hpp
// "player rooms" and "player room answers", LoadMissing.hpp "missing", cut out by tests/test_projects.py). Stock's save, deserialize,
// check, publication, removal, track update and factory are doubles that keep each pattern's player type in
// the .xy as stock does.
//
// Players: FIXTURE_PLAYERS="<id>:<type>:<room>,...", each declaring projectState with that room. A player's
// State holds its byte count and its first bytes; past what State holds its save makes byte i as
// state[4] + 7i, as the built-in fixture's (player_project.cpp).
//
// waiting_players <build> <steps...>, run in one session (one boot):
//   build: `builtin` (every player linked in), or, compiled with FIXTURE_LOADER, `loader:<reason>:<first slot>`,
//   each player a slot of a loader base from <first slot> on (the slots before it of no player), its type the slot's
//   number: absent (it has no slot: the project's loading gives it one, LoadMissing.hpp),
//   running (its file loaded and running), nomodules (25, the start loads no mods), off (22, off in settings),
//   missing (its file is not there), refused (refused after its manifest stated its room), crash (24, skipped
//   after a crash), nomemory (its file states its room and the heap gives no block that large).
//   steps: `edit` puts each player on its track 3.. with bytes of its room (seed = track) and makes track 0 keep
//   a copy of every player and track 3 one of the last player (seed 100 + i); `open <song>` loads the project
//   as stock does (deserialize, check, publication); `open-lazy <song>` the same with no player built before the
//   publication, and `update` builds each track's player then; `refuse <song>` opens one that can't be opened; `pick <track> <i>` chooses player i on the track
//   in the player menu; `menu <track> <i>` the same with the menu's defaults (1..8) for its words, then prints
//   "menu<track>:<id>:<its words>"; `knobs <track> <n>` turns all eight to n; `change <track> <seed>` edits the track's player (its bytes made anew); `save <song>` (with
//   FIXTURE_BETWEEN=update or pick:<track>:<i>, that happens once between stock's copy of the project and the write of its players); `print` prints "<track>:<id>:<count>:<sum>" for each track's player's
//   bytes and "kept<track>:<id>:<count>:<sum>" for each kept copy, as its own save would give them (a
//   stand-in's: what it holds); `edit-all` as `edit`, every track 1..7 also keeping a copy of every player not its
//   own (more than an Open-XY up to 0.9 had room for in one file); `edit-tracks` as `edit` with no copy kept;
//   `seqpick <track> <i>` (or FIXTURE_BETWEEN=seqpick:<track>:<i>) is the sequencer's pattern change to player i,
//   during which the loader's heap double ends the run (exit 3) if a block is taken or given; `heap` prints
//   "heap:<n>", the loader's blocks held; `leave <i>` (a loader base) gives player i's room back as the worker does
//   once its file has left (freeRoom), `place <i>` takes it again (placeRoom), the heap having room by now; `arm` lets FIXTURE_TAKING or
//   FIXTURE_GIVING preempt the worker from there on (during); `on-scene-1` after an edit: the tracks
//   are on their second pattern, and the first of 3.. names the next player; `scene <n>` is the sequencer's change to
//   every track's pattern n; `open` starts on 0, as a save does not keep where the tracks were.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <PlayerProject.cpp>
#define PROJECT_PLAYERS
#define PROJECT_PLAYERS_WRITE
#define PROJECT_RECORDS
#include "project_stock.hpp"
#include "project_master.hpp"
#include <PlayerMachines.cpp>
namespace { opxy::u32 host_track(const void* object); }  // for the word at +4, where a host's pointer still is
#include <PlayerLifecycle.cpp>

using opxy::platform::Address;
using opxy::platform::Player;
using opxy::platform::PlayerEntry;
using opxy::u32;
using opxy::u8;

void between();  // FIXTURE_BETWEEN: what the track update does between stock's copy and the write
extern "C" void sdkProjectPlayersWrite(void* part) {
    between();
    sdk_player_project_write(part);
}
extern "C" void sdk_project_players_publish(opxy::u32 p) { sdk_player_project_publish(p); }
extern "C" void sdk_project_players_restore(opxy::u32 t, opxy::u32 type, void* o) { sdk_player_project_restore(t, type, o); }
extern "C" void sdk_project_players_install() { sdk_player_project_install(); }
extern "C" opxy::u32 sdk_project_players_holds(opxy::u32 track, opxy::u32 type) { return sdk_player_project_holds(track, type); }
extern "C" opxy::u32 sdk_player_turn(opxy::u32, const opxy::i32*) { return 0; }

namespace {
// While stock's sequencer task runs (its track update on a pattern change), and the loader's heap blocks held.
bool on_sequencer;
int heap_blocks;
// Each track's 64 KiB slot, as stock's factory builds every player of the track there, and each track's object.
alignas(16) u8 track_slots[16][0x10000];
void* track_object[16];
u32 host_track(const void* object) { return static_cast<u32>(static_cast<const u8*>(object) - track_slots[0]) / 0x10000; }
// The project buffer (stock's size) and the active project's address.
u8* project = nullptr;
// What a pattern of track t holds (stock's layout): its count at +0x53f40, each pattern's type at +0x34.
u32& pattern_count(u32 t) { return *reinterpret_cast<u32*>(project + 0xd7c + t * 0x53f44 + 0x53f40); }
u32& pattern_type(u32 t, u32 k) { return *reinterpret_cast<u32*>(project + 0xd7c + t * 0x53f44 + k * 0x53f4 + 0x34); }

// Stock keeps each pattern's player type in the .xy: the instrument tracks' counts and types, then filler.
std::string project_bytes(void*) {
    std::string bytes;
    for (u32 t = 0; t < 8; ++t) {
        bytes.append(reinterpret_cast<const char*>(&pattern_count(t)), 4);
        for (u32 k = 0; k < 4; ++k) bytes.append(reinterpret_cast<const char*>(&pattern_type(t, k)), 4);
    }
    for (unsigned i = 0; i < 1000; ++i) bytes += static_cast<char>(i * 13 % 251);
    return bytes;
}
u32 read_project(void*, std::FILE* file) {
    for (u32 t = 0; t < 8; ++t) {
        u32 count;
        if (std::fread(&count, 4, 1, file) != 1 || count > 16) return 0;  // no project of stock's
        pattern_count(t) = count;
        for (u32 k = 0; k < 4; ++k)
            if (std::fread(&pattern_type(t, k), 4, 1, file) != 1) break;
    }
    return 1;
}
void nothing(void*) {}
// A method of the object's table: a stand-in's stock Maestro ones are stock addresses (StockSymbol.hpp pointer).
void call(void* object, u32 method) {
    Address f = reinterpret_cast<Address>((*static_cast<const void* const* const*>(object))[method]);
    if (f >= 0x8c000000u && f < 0x90000000u) f = opxy::platform::host_stock_address(f);
    if (f) reinterpret_cast<void (*)(void*)>(f)(object);
}
// Stock's removal of a track's player: all-notes-off and reset, then none.
void stock_remove(u32 track) {
    void* object = track_object[track];
    if (!object) return;
    call(object, 10);
    call(object, 7);
    track_object[track] = nullptr;
}
// Stock's track update: the current pattern's player built when the track has none (the factory hook enters
// PlayerLifecycle.cpp).
u32 scene;  // the pattern every track is on; a save does not keep it
void stock_update(u32 track) {
    if (track_object[track] || track >= 8 || !pattern_count(track)) return;
    const u32 type = pattern_type(track, scene);
    if (type >= 5 || type == 1) sdk_life_build(track, type, 0);
}
u32 active_project() { return static_cast<u32>(reinterpret_cast<Address>(project)); }
// Each track's parameter words.
opxy::i32 track_words[16][8];
const opxy::i32* stock_parameters(u32 track) { return track_words[track]; }
void stock_set_parameter(u32 track, u32 k, opxy::i32 value) { track_words[track][k] = value; }
void maestro_reset(void*) {}
void maestro_all_off(void*) {}
}

Address opxy::platform::host_stock_address(Address address) {
    switch (address) {
    case 0x8d57ed9a: return reinterpret_cast<Address>(&stock_remove);
    case 0x8d57f004: return reinterpret_cast<Address>(&stock_update);
    case 0x8d584210: return reinterpret_cast<Address>(&active_project);
    case 0x8d5863d8: return reinterpret_cast<Address>(&stock_parameters);
    case 0x8d586474: return reinterpret_cast<Address>(&stock_set_parameter);
    case 0x8d57d9a2: return reinterpret_cast<Address>(&maestro_reset);
    case 0x8d57d414: return reinterpret_cast<Address>(&maestro_all_off);
    }
    if (address >= 0x84efc7a8 && address < 0x84efc7a8 + 16 * 0x10000)  // each track's slot
        return reinterpret_cast<Address>(track_slots[0] + (address - 0x84efc7a8));
    if (const Address at = project_stock::at(address)) return at;
    // Stock Maestro's other methods: in a stand-in's table, never called here.
    return reinterpret_cast<Address>(&nothing);
}

// ---- The players ----
namespace {
struct Spec {
    char id[16];
    u32 type, room;
};
Spec specs[8];
u32 spec_count;
void read_specs() {
    const char* at = std::getenv("FIXTURE_PLAYERS");
    while (at && *at && spec_count < 8) {
        Spec& s = specs[spec_count++];
        u32 n = 0;
        while (*at && *at != ':' && n < 15) s.id[n++] = *at++;
        s.id[n] = 0;
        char* end = nullptr;
        s.type = static_cast<u32>(std::strtoul(at + 1, &end, 10));
        s.room = static_cast<u32>(std::strtoul(end + 1, &end, 10));
        at = *end == ',' ? end + 1 : end;
    }
}
const u32 kOwnHeld = opxy::player::state_bytes - 4;
// A player's own save and load (as the built-in fixture's): its State's count and bytes, the rest made.
u32 own_save(const void* state, u8* out, u32 capacity) {
    const u8* s = static_cast<const u8*>(state);
    u32 want;
    std::memcpy(&want, s, 4);
    if (want > capacity) return want;
    std::memcpy(out, s + 4, want < kOwnHeld ? want : kOwnHeld);
    for (u32 i = kOwnHeld; i < want; ++i) out[i] = static_cast<u8>(s[4] + i * 7);
    return want;
}
bool own_load(void* state, const u8* in, u32 size) {
    for (u32 i = kOwnHeld; i < size; ++i)
        if (in[i] != static_cast<u8>(in[0] + i * 7)) return false;  // not what its save makes: refused
    std::memcpy(static_cast<u8*>(state) + 4, in, size < kOwnHeld ? size : kOwnHeld);
    std::memcpy(state, &size, 4);
    return true;
}
// A State holding `count` bytes of seed `seed`.
void fill(void* state, u32 count, u8 seed) {
    u8* s = static_cast<u8*>(state);
    std::memcpy(s, &count, 4);
    for (u32 i = 0; i < kOwnHeld; ++i) s[4 + i] = static_cast<u8>(seed + i * 7);
}
// Each player's records: its methods (stock Maestro's, which nothing here runs, past its type), its calls and,
// for a big room built in, its buffers.
const void* own_tables[8][16];
Player own_players[8];
opxy::platform::PlayerSavedMore own_saved[8];
u8* own_rooms[8];
template <u32 I> u32 own_type(void*) { return specs[I].type; }
template <u32 I> const Player* own_row() { return &own_players[I]; }
const PlayerEntry kOwnRows[8] = {{own_row<0>}, {own_row<1>}, {own_row<2>}, {own_row<3>},
                                 {own_row<4>}, {own_row<5>}, {own_row<6>}, {own_row<7>}};
u32 (*const kOwnTypes[8])(void*) = {own_type<0>, own_type<1>, own_type<2>, own_type<3>,
                                     own_type<4>, own_type<5>, own_type<6>, own_type<7>};
// Its adapter's reset keeps a copy (player_object.cpp.in).
void own_reset(void* object) {
    opxy::platform::player_keep_state(object, (*static_cast<u32 (*const* const*)(void*)>(object))[2](object));
}
void make_players() {
    for (u32 i = 0; i < spec_count; ++i) {
        own_tables[i][2] = reinterpret_cast<const void*>(kOwnTypes[i]);
        own_tables[i][7] = reinterpret_cast<const void*>(&own_reset);
        own_tables[i][10] = reinterpret_cast<const void*>(&maestro_all_off);
        // A big room built in brings its buffers (player_object.cpp.in); the build lists it (OPXY_PLAYER_PROJECT_SIZES).
        own_rooms[i] = specs[i].room > opxy::player::project_state_bytes
                           ? static_cast<u8*>(std::calloc(opxy::player::project_room_bytes(specs[i].room), 1)) : nullptr;
        own_saved[i] = {{specs[i].id, own_save, own_load}, own_rooms[i], nullptr};
        own_players[i] = {};
        own_players[i].type_id = reinterpret_cast<const char*>(static_cast<Address>(specs[i].type));
        own_players[i].name = specs[i].id;
        own_players[i].vtable = own_tables[i];
        own_players[i].saved = &own_saved[i].saved;
    }
}
PlayerEntry player_rows[128];
}  // namespace
const PlayerEntry* sdk_players = player_rows;
u32 sdk_player_count = 0;
static const opxy::platform::CompanionMachine companion_rows[] = {{nullptr, nullptr, nullptr, false}};
const opxy::platform::CompanionMachine* sdk_companion_machines = companion_rows;
// Built-in players' records: kind and companion row (their ID and type), as startup's.
opxy::platform::CompanionMachine record_rows[8];
opxy::platform::NamedRecord records[8];
const opxy::platform::NamedRecord* const sdk_machine_records[8] = {&records[0], &records[1], &records[2], &records[3],
                                                                    &records[4], &records[5], &records[6], &records[7]};
const u32 sdk_machine_record_count = 8;  // a loader base's: none a player's (kind 0)

namespace opxy { namespace platform {
void* player_state(void* object) { return static_cast<u8*>(object) + 0x800; }
volatile PlayerInput* player_input(void* object) {
    return reinterpret_cast<volatile PlayerInput*>(static_cast<u8*>(object) + 0x800 + opxy::player::state_bytes);
}
void* player_object(u32 track, const void* const* vtable) {
    void* object = track < 16 ? track_object[track] : nullptr;
    return object && *static_cast<const void* const* const*>(object) == vtable ? object : nullptr;
}
const Player* player_owned(u32 type) {
    for (u32 i = 0; i < sdk_player_count; ++i)
        if (sdk_players[i].player() && sdk_players[i].player()->type() == type) return sdk_players[i].player();
    return nullptr;
}
const Player* player_on(u32 track, void*& object) {
    for (u32 i = 0; i < sdk_player_count; ++i)
        if ((object = player_object(track, sdk_players[i].player()->vtable))) return sdk_players[i].player();
    return nullptr;
}
}}
// Players.cpp's build of an owned type: a stock Maestro in the track's slot that takes the player's methods.
extern "C" void* sdk_player_build(u32 track, u32 type, u32) {
    const Player* p = opxy::platform::player_owned(type);
    if (!p || track >= 16) return reinterpret_cast<void*>(0xffffffffu);
    u8* object = track_slots[track];
    std::memset(object, 0, 0x480);
    std::memset(opxy::platform::player_state(object), 0, opxy::player::state_bytes);
    *reinterpret_cast<const void* const**>(object) = p->vtable;
    track_object[track] = object;
    return object;
}
void sdkPlayerBecome(void* object, const Player* player) {
    *static_cast<const void* const**>(object) = player->vtable;
}

#ifdef FIXTURE_LOADER
// ---- The loader's slots, cut from its files ----
#pragma GCC diagnostic ignored "-Wunused-function"
#include "LoadManifest.hpp"
namespace contract = opxy::platform::contract;
namespace {
using opxy::platform::MachineRecord;
const u32 kSlots = 512;
struct Slot {
    const opxy::platform::ControlMachine* control;
    char id[opxy::platform::kModIdBytes + 1], name[16];
    u32 number, page, pool, off, reason, playerRoom, playerExtra, namedAt;
    bool running, placed, playerKnown, effect;
    const MachineRecord* made;
    const opxy::platform::Player* player;  // the placed file's own
};
Slot slots[kSlots];
u32 slot_count, planned_count, slot_room = kSlots;
u32 alignUp(u32 n, u32 a) { return (n + a - 1) & ~(a - 1); }
u32 heap_most = 0xffffffffu;  // nomemory: no block above a spilled entry's
u32 player_rooms_apart;
// The GUI budget: each placed slot's room and the blocks apart; FIXTURE_TIGHT leaves no room past what a start counts.
u32 roomCounted(const Slot& s);
u32 budget = 1u << 24;
u32 countedNow(bool) {
    u32 total = player_rooms_apart;
    for (u32 k = 0; k < slot_count; ++k) total += slots[k].placed ? roomCounted(slots[k]) : 0;
    return total;
}
u32 guiBudget() { return budget; }
void during(const char* name);  // FIXTURE_TAKING, FIXTURE_GIVING: the sequencer runs while the worker is in the heap
bool armed;                     // from the `arm` step on
std::set<void*> held;
// The loader's heap: its blocks counted; the sequencer's task takes and gives none (Players.hpp), so either there
// ends the run.
void* heapKeep(u32 bytes) {
    if (on_sequencer) {
        std::printf("heap taken on the sequencer\n");
        std::exit(3);
    }
    void* block = bytes > heap_most ? nullptr : std::malloc(bytes);
    heap_blocks += block != nullptr;
    if (block) held.insert(block);
    during("FIXTURE_TAKING");
    return block;
}
void heapGiveKept(void* block) {
    if (on_sequencer) {
        std::printf("heap given on the sequencer\n");
        std::exit(3);
    }
    if (block && !held.erase(block)) {
        std::printf("block given back twice\n");
        std::exit(3);
    }
    heap_blocks -= block != nullptr;
    during("FIXTURE_GIVING");
    std::free(block);
}
}
template <class F> F function(const void* p) { return reinterpret_cast<F>(const_cast<void*>(p)); }
#include "entry_points.hpp"
namespace {
struct EntryPoints {
    EntryPoint<const opxy::platform::Player*()> player;
    EntryPoint<u32(const void*, u8*, u32)> waitingSave;
    EntryPoint<bool(void*, const u8*, u32)> waitingLoad;
};
EntryPoints entries[kSlots];
#include "loader_players.inc"
}
#include "loader_answers.inc"
namespace {
WaitingPlayer waiting_rows[kSlots];
MachineRecord made[8];
int ready() { return 1; }
void addPlayer(u32 k) {
    waitForPlayer(k, &ready);
    player_rows[sdk_player_count++] = {entries[k].player.at()};
}
// What a slot added while a project loads takes from the loader's other files.
struct Placed {};
void prepareSlot(u32 k, Placed&, u32&) { slots[k].page = 200 + k; }
int startPage(u32) { return 1; }
void missingTake() {}
void addCompanion(const Slot&) {}
struct { char name[32]; } mod_records[kSlots];
bool packageInstalled(const char*, const void*) { return false; }
const char* const kWhy[32] = {};
u32 put(u32, const char*) { return 0; }
u32 put(u32, u32) { return 0; }
void emit(u32) {}
const bool audio_role = false;
bool status_due;
u32 left_count, left_reason[1];
char left_out[1][contract::kIdBytes];
const u32 saved_count = 0;
const contract::Held saved_numbers[1] = {};
const contract::Fixed kFixedNumbers[1] = {{"", 9, 0}};
const u32 kTakenNumbers[3][8] = {};
// The open project's players: the next one is read into a buffer of its own, here into the same.
u32 open_types[8 * 4];
const u32 kOpenProject = 0;
u32 stockWord(u32 at) { return at == kOpenProject; }
const void* atAddress(u32) { return open_types; }
bool playerKept(u32 type) {
    const void* state;
    const opxy::i32* words;
    for (u32 track = 0; track < 8; ++track)
        if (opxy::platform::player_kept(track, type, &state, &words)) return true;
    return false;
}
template <class Each> void eachPattern(const void*, const Each& each) { for (const u32& type : open_types) each(0, &type); }
template <class Each> void eachNamed(u32, const u32* type, const Each& each) {
    if (const u32 k = slotNumbered(contract::Players, *type); k < slot_count) each(k);
}
#include "loader_missing.inc"
namespace {
Slot& slotOf(u32 i) { return slots[specs[i].type - opxy::platform::kFirstModNumber]; }
// The slots of a loader base: <first> of no player, then one per player, off for `reason`.
void start_loader(const char* reason, u32 first) {
    const bool runs = !std::strcmp(reason, "running");
    const bool known = runs || !std::strcmp(reason, "refused") || !std::strcmp(reason, "nomemory");
    if (!std::strcmp(reason, "nomemory")) heap_most = 8192;
    for (u32 k = 0; k < first; ++k) {
        std::snprintf(slots[k].id, sizeof slots[k].id, "held%04u", k);
    }
    for (u32 k = 0; k < kSlots; ++k) {
        slots[k].number = opxy::platform::kFirstModNumber + k;
        if (k < first || k >= first + 100) continue;  // no player's, and the fixture has few functions
        entries[k].player.write(&playerAt, k);
        entries[k].waitingSave.write(&waitingSave, k), entries[k].waitingLoad.write(&waitingLoad, k);
    }
    waiting_players = waiting_rows;
    slot_count = planned_count = first;
    if (!std::strcmp(reason, "absent")) return;
    for (u32 i = 0; i < spec_count; ++i) {
        Slot& s = slotOf(i);
        std::strcpy(s.id, specs[i].id);
        std::strcpy(s.name, specs[i].id);
        s.number = specs[i].type;
        s.pool = contract::Players;
        s.page = 200 + i;
        s.playerKnown = known;
        s.playerRoom = specs[i].room;
        made[i] = {};
        made[i].kind = opxy::platform::machine_kind::kPlayer;
        made[i].player = &kOwnRows[i];
    }
    slot_count = planned_count = first + spec_count;
    for (u32 i = 0; i < spec_count; ++i) addPlayer(first + i);
    for (u32 i = 0; runs && i < spec_count; ++i) {  // placed and running: its room's buffers, as placeSlot takes them
        Slot& s = slotOf(i);
        s.placed = true;
        s.made = &made[i];
        s.player = kOwnRows[i].player();
        placeRoom(specs[i].type - opxy::platform::kFirstModNumber);
        s.running = true;
    }
    if (std::getenv("FIXTURE_TIGHT")) budget = countedNow(true);
}
}
#else
// A build without the loader (startup's fallbacks, kit_absent).
const opxy::platform::PlayerRoom* sdk_loader_player_room(const char*, u32, u32) { return nullptr; }
u32 sdk_loader_player_extra(const Player*, u32, const u8**, u8**) { return 0; }
u8* sdk_loader_player_spill(const char*, u32, u8*, u32) { return nullptr; }
const char* sdk_loader_player_id(u32) { return nullptr; }
u32 sdkLoaderNumber(u32, const char*, const char*) { return 0; }
u32 sdkLoaderUnlisted(u32, u32) { return 0; }
#endif

namespace {
void start_builtin() {
    for (u32 i = 0; i < spec_count; ++i) {
        player_rows[sdk_player_count++] = kOwnRows[i];
        record_rows[i] = {specs[i].id, reinterpret_cast<const char*>(static_cast<Address>(specs[i].type)), nullptr, false};
        records[i] = {};
        records[i].kind = opxy::platform::machine_kind::kPlayer;
        records[i].companion = &record_rows[i];
        records[i].player = &kOwnRows[i];
    }
}

// Stock opens a project: deserialize (with the companion), its check (a type no row has becomes Arpeggio),
// then publication.
// With `lazy`, stock builds no player before publishing (so the publication rebuilds none): each track's player is
// built only at its next update (`update`), as when a save comes first.
bool open(const char* path, bool lazy) {
    if (!sdkProjectLoad(project, path)) return false;
#ifdef FIXTURE_LOADER
    missing_loaded = missing_asks;  // LoadEntries.hpp sdkLoaderProject
#endif
    scene = 0;
    for (u32 t = 0; t < 8; ++t)
        for (u32 k = 0; k < pattern_count(t) && k < 4; ++k)
            if ((pattern_type(t, k) >= 5 || pattern_type(t, k) == 1) && !opxy::platform::player_owned(pattern_type(t, k)))
                pattern_type(t, k) = 2;
    for (u32 t = 0; t < 8; ++t) {
        if (lazy) stock_remove(t);  // the old project's players go; the new ones are not built yet
        else stock_update(t);       // stock's own update, before it publishes
    }
#ifdef FIXTURE_LOADER
    for (u32 t = 0; t < 8; ++t)
        for (u32 k = 0; k < 4; ++k) open_types[t * 4 + k] = k < pattern_count(t) ? pattern_type(t, k) : 0;
#endif
    sdk_life_project();
    return true;
}

// The player menu: player `i` chosen on `track` (stock removes the track's player, builds the new one).
void pick(u32 track, u32 i) {
    if (i >= spec_count) return;
    pattern_type(track, 0) = specs[i].type;
    stock_remove(track);
    sdk_life_build(track, specs[i].type, 1);
}
// And the menu's defaults for its words, which follow the build.
void menu(u32 track, u32 i) {
    pick(track, i);
    for (u32 k = 0; k < 8; ++k) sdk_life_menu_parameter(track, k, static_cast<opxy::i32>(k + 1));
    std::printf("menu%u:%s", track, specs[i].id);
    for (const opxy::i32 word : track_words[track]) std::printf(":%d", static_cast<int>(word));
    std::printf("\n");
}
// The sequencer's pattern change to player `i` on `track`: stock's track update there removes the track's player
// and builds the pattern's (no menu flag).
void sequencer_pick(u32 track, u32 i) {
    if (i >= spec_count) return;
    on_sequencer = true;
    pattern_type(track, 0) = specs[i].type;
    stock_remove(track);
    stock_update(track);
    on_sequencer = false;
}
// Scene `to`, one pattern of every track: the sequencer's change of each track's player.
void change_scene(u32 to) {
    on_sequencer = true;
    scene = to;
    for (u32 track = 0; track < 8; ++track) {
        stock_remove(track);
        stock_update(track);
    }
    on_sequencer = false;
}
// A player's edit: its State made anew, with bytes of its room and `seed`.
void change(u32 track, u8 seed) {
    for (u32 i = 0; i < spec_count; ++i)
        if (void* object = opxy::platform::player_object(track, sdk_players[i].player()->vtable))
            fill(opxy::platform::player_state(object), specs[i].room, seed);
}

// Each track's player and kept copies, as its own save gives them.
u32 sum(const u8* bytes, u32 count) {
    u32 total = 0;
    for (u32 i = 0; i < count; ++i) total = total * 31 + bytes[i];
    return total;
}
void print_one(const char* label, u32 track, const Player* p, const void* state) {
    static u8 out[4096];
    const u32 count = p->saved->save(state, out, sizeof out);
    std::printf("%s%u:%s:%u:%u\n", label, track, p->saved->id, count, count <= sizeof out ? sum(out, count) : 0);
}
void print() {
    for (u32 track = 0; track < 8; ++track) {
        for (u32 i = 0; i < sdk_player_count; ++i) {
            const Player* p = sdk_players[i].player();
            if (void* object = opxy::platform::player_object(track, p->vtable)) print_one("", track, p, opxy::platform::player_state(object));
        }
        for (u32 i = 0; i < sdk_player_count; ++i) {
            const Player* p = sdk_players[i].player();
            const void* state;
            const opxy::i32* words;
            if (opxy::platform::player_object(track, p->vtable) || !opxy::platform::player_kept(track, p->type(), &state, &words)) continue;
            if (state) print_one("kept", track, p, state);
            if (words) std::printf("kept%u:%s:words:%d\n", track, p->saved->id, static_cast<int>(words[7]));
        }
    }
}

// The edits: each player on its own track from 3 on, track 0 keeping a copy of each and track 3 one of the last.
void edit() {
    for (u32 i = 0; i < spec_count; ++i) {
        const u32 track = 3 + i;
        pattern_count(track) = 2;
        pattern_type(track, 0) = specs[i].type;
        pattern_type(track, 1) = specs[i].type;
        stock_remove(track);
        void* object = sdk_life_build(track, specs[i].type, 1);
        fill(opxy::platform::player_state(object), specs[i].room, static_cast<u8>(track));
    }
    for (u32 i = 0; i < spec_count; ++i) {
        void* state = opxy::platform::player_kept_install(0, specs[i].type);
        if (state) fill(state, specs[i].room, static_cast<u8>(100 + i));
        opxy::i32 words[8] = {1, 2, 3, 4, 5, 6, 7, static_cast<opxy::i32>(40 + i)};
        opxy::platform::player_kept_install_words(0, specs[i].type, words);
    }
    if (spec_count > 1) {
        void* state = opxy::platform::player_kept_install(3, specs[spec_count - 1].type);
        if (state) fill(state, specs[spec_count - 1].room, 77);
    }
}
// Only the players on their tracks: no copy kept anywhere.
void edit_tracks() {
    for (u32 i = 0; i < spec_count; ++i) {
        const u32 track = 3 + i;
        pattern_count(track) = 2;
        pattern_type(track, 0) = specs[i].type;
        pattern_type(track, 1) = specs[i].type;
        stock_remove(track);
        void* object = sdk_life_build(track, specs[i].type, 1);
        fill(opxy::platform::player_state(object), specs[i].room, static_cast<u8>(track));
    }
}
// And every track keeping a copy of every other player: more than the companion holds, so the players' part.
void edit_all() {
    edit();
    for (u32 track = 1; track < 8; ++track)
        for (u32 i = 0; i < spec_count; ++i) {
            if (track == 3 + i) continue;
            if (void* state = opxy::platform::player_kept_install(track, specs[i].type))
                fill(state, specs[i].room, static_cast<u8>(track * 16 + i));
        }
}
}  // namespace

// FIXTURE_BETWEEN=update (each track's player built) or pick:<track>:<i>, once.
void between() {
    static bool done;
    const char* what = std::getenv("FIXTURE_BETWEEN");
    if (done || !what) return;
    done = true;
    u32 track, i;
    if (!std::strcmp(what, "update")) {
        for (u32 t = 0; t < 8; ++t) stock_update(t);
    } else if (std::sscanf(what, "pick:%u:%u", &track, &i) == 2) {
        pick(track, i);
    } else if (std::sscanf(what, "seqpick:%u:%u", &track, &i) == 2) {
        sequencer_pick(track, i);
    }
}

#ifdef FIXTURE_LOADER
namespace {
// FIXTURE_TAKING or FIXTURE_GIVING=<track>:<i>, or update: the sequencer's task preempts the worker once, inside the
// loader's first heap call of that kind after the `arm` step, and changes the track's player, or builds each track's.
void during(const char* name) {
    static bool done;
    const char* what = std::getenv(name);
    if (done || !what || !armed) return;
    done = true;
    u32 track, i;
    if (std::sscanf(what, "%u:%u", &track, &i) == 2) {
        sequencer_pick(track, i);
        return;
    }
    on_sequencer = true;
    for (u32 t = 0; t < 8; ++t) stock_update(t);
    on_sequencer = false;
}
}
#endif

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    project_stock::write = project_bytes;
    project_stock::read = read_project;
    project = static_cast<u8*>(std::calloc(0x54076c, 1));
    read_specs();
    if (!std::strcmp(argv[1], "builtin")) {
        make_players();
        start_builtin();
    } else {
#ifdef FIXTURE_LOADER
        char reason[16] = {};
        u32 first = 0;
        if (std::sscanf(argv[1], "loader:%15[a-z]:%u", reason, &first) != 2) return 2;
        for (u32 i = 0; i < spec_count; ++i) {  // the plan is in the order of the IDs
            specs[i].type = opxy::platform::kFirstModNumber + first;
            for (u32 k = 0; k < spec_count; ++k) specs[i].type += std::strcmp(specs[k].id, specs[i].id) < 0;
        }
        make_players();
        start_loader(reason, first);
#else
        return 2;
#endif
    }
    for (int i = 2; i < argc; ++i) {
        if (!std::strcmp(argv[i], "edit")) edit();
        else if (!std::strcmp(argv[i], "edit-all")) edit_all();
        else if (!std::strcmp(argv[i], "edit-tracks")) edit_tracks();
        else if (!std::strcmp(argv[i], "heap")) std::printf("heap:%d\n", heap_blocks);
#ifdef FIXTURE_LOADER
        else if (!std::strcmp(argv[i], "leave") && i + 1 < argc)
            freeRoom(specs[std::strtoul(argv[++i], nullptr, 10)].type - opxy::platform::kFirstModNumber);
        else if (!std::strcmp(argv[i], "arm")) armed = true;
        else if (!std::strcmp(argv[i], "place") && i + 1 < argc)
            heap_most = 0xffffffffu, placeRoom(specs[std::strtoul(argv[++i], nullptr, 10)].type - opxy::platform::kFirstModNumber);
#endif
        else if (!std::strcmp(argv[i], "print")) print();
        else if (!std::strcmp(argv[i], "scene") && i + 1 < argc)
            change_scene(static_cast<u32>(std::strtoul(argv[++i], nullptr, 10)));
        else if (!std::strcmp(argv[i], "on-scene-1")) {
            scene = 1;
            for (u32 n = 0; n < spec_count; ++n) pattern_type(3 + n, 0) = specs[(n + 1) % spec_count].type;
        }
        else if ((!std::strcmp(argv[i], "open") || !std::strcmp(argv[i], "open-lazy")) && i + 1 < argc) {
            const bool lazy = !std::strcmp(argv[i], "open-lazy");
            if (!open(argv[++i], lazy)) return 1;
        } else if (!std::strcmp(argv[i], "refuse") && i + 1 < argc) {
            if (open(argv[++i], false)) return 1;
        } else if (!std::strcmp(argv[i], "update")) {
            for (u32 t = 0; t < 8; ++t) stock_update(t);
        } else if ((!std::strcmp(argv[i], "pick") || !std::strcmp(argv[i], "menu") || !std::strcmp(argv[i], "knobs") ||
                    !std::strcmp(argv[i], "seqpick") || !std::strcmp(argv[i], "change")) &&
                   i + 2 < argc) {
            const u32 track = static_cast<u32>(std::strtoul(argv[i + 1], nullptr, 10));
            const u32 n = static_cast<u32>(std::strtoul(argv[i + 2], nullptr, 10));
            if (!std::strcmp(argv[i], "pick")) pick(track, n);
            else if (!std::strcmp(argv[i], "menu")) menu(track, n);
            else if (!std::strcmp(argv[i], "knobs")) std::fill_n(track_words[track], 8, static_cast<opxy::i32>(n));
            else if (!std::strcmp(argv[i], "seqpick")) sequencer_pick(track, n);
            else change(track, static_cast<u8>(n));
            i += 2;
        } else if (!std::strcmp(argv[i], "save") && i + 1 < argc) {
            if (!project_stock::save_open(project, argv[++i])) return 1;
        } else {
            return 2;
        }
    }
    sdkProjectNoticeFrame();
#ifdef FIXTURE_LOADER
    noteRoomsLost();
#endif
    return 0;
}
