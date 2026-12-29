// Stock's part in saving and opening a project, for fixtures of the real project units, which this includes. Stock's
// writer and reader are doubles that make the calls the firmware takes over (docs/project-file.md, "Saving"); what is in
// a project is the fixture's: `write` and `read`. Files are host_storage.hpp's.
//
// startup.cpp's calls into the services answer as in a build without them. A fixture defines PROJECT_CONTROL,
// PROJECT_LOCKS or PROJECT_PLAYERS when it has that service: the first two make the calls itself, the last includes
// PlayerProject.cpp before this (and with PROJECT_PLAYERS_WRITE makes that one call itself); and PROJECT_RECORDS when it
// has built-in machines.
#pragma once
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <ProjectJson.cpp>
#include <ProjectLoad.cpp>
#include <ProjectMods.cpp>
#include <ProjectNames.cpp>
#include <ProjectPart.cpp>
#include <ProjectPaths.cpp>
#include <ProjectSave.cpp>
#include <ProjectZip.cpp>
#include "host_heap.hpp"
#include "host_storage.hpp"

const char opxy::platform::project_file::releaseVersion[] = "0.9.9";

#ifndef PROJECT_RECORDS
const opxy::platform::NamedRecord* const sdk_machine_records[] = {nullptr};
const opxy::u32 sdk_machine_record_count = 0;
#endif

// What the loader says of a mod: 1 running, 2 stopped, 3 as the last project had it, its name and its version. A fixture may set it.
inline opxy::u32 (*project_loader_mod)(opxy::u32 number, const char* id, const char** name, const char** version);
// What the build's own extensions say of themselves. A fixture may set it.
inline const opxy::platform::ExtensionMod* project_extension_mods;
const opxy::platform::ExtensionMod* sdkExtensionsMods() { return project_extension_mods; }
extern "C" {
opxy::u32 sdkLoaderMod(opxy::u32 number, const char* id, const char** name, const char** version) {
    return project_loader_mod ? project_loader_mod(number, id, name, version) : 0;
}
void sdk_machine_tables() __asm__("sdk_machine_tables");
void sdk_machine_tables() {}
#ifndef PROJECT_CONTROL
void sdkProjectKept(void*, const char*) {}
opxy::u32 sdkProjectLoaded(void*, const char*) { return 0; }
#endif
#ifndef PROJECT_LOCKS
opxy::u32 sdkProjectLocksCopying() { return 0; }
opxy::u32 sdkProjectLocksCopied(void*, opxy::u32) { return 0; }
void sdkProjectLocksWrite(void*, void*) {}
void sdkProjectLocksBegin() {}
void sdkProjectLocksByte(opxy::u32) {}
opxy::u32 sdkProjectLocksLoaded(void*, opxy::u32) { return 0; }
#endif
#ifdef PROJECT_PLAYERS
#ifndef PROJECT_PLAYERS_WRITE
void sdkProjectPlayersWrite(void* part) { sdk_player_project_write(part); }
#endif
void sdkProjectPlayersBegin() { sdk_player_project_begin(); }
void sdkProjectPlayersEntry(opxy::u32 track) { sdk_player_project_entry(track); }
void sdkProjectPlayersId(const char* id, opxy::u32 length) { sdk_player_project_id(id, length); }
void sdkProjectPlayersState() { sdk_player_project_state(); }
void sdkProjectPlayersByte(opxy::u32 byte) { sdk_player_project_byte(byte); }
opxy::u32 sdkProjectPlayersEnd(opxy::u32 ok) { return sdk_player_project_end(ok); }
void sdkProjectPlayersLoaded(void* project, opxy::u32 valid) { sdk_player_project_loaded(project, valid); }
void sdkProjectPlayersKept(opxy::u32 track, const char* id, opxy::u32 length) { sdk_player_project_kept(track, id, length); }
void sdkProjectPlayersWords() { sdk_player_project_words(); }
#else
void sdkProjectPlayersWrite(void*) {}
void sdkProjectPlayersBegin() {}
void sdkProjectPlayersEntry(opxy::u32) {}
void sdkProjectPlayersId(const char*, opxy::u32) {}
void sdkProjectPlayersState() {}
void sdkProjectPlayersByte(opxy::u32) {}
opxy::u32 sdkProjectPlayersEnd(opxy::u32) { return 0; }
void sdkProjectPlayersLoaded(void*, opxy::u32) {}
void sdkProjectPlayersKept(opxy::u32, const char*, opxy::u32) {}
void sdkProjectPlayersWords() {}
#endif
}

namespace project_stock {
using opxy::u32;
using opxy::platform::Address;
using opxy::platform::StockString;

// The project's bytes for a buffer, and the other way round (0: it can't be read). The reader takes what it needs of
// the file, from where it is.
inline std::string (*write)(void* project);
inline u32 (*read)(void* project, std::FILE* file);
// Whether stock can write a project at all.
inline bool writes = true;

inline u32 save(void* project, const char* path) {
    if (!writes) return 0;
    const std::string partial = std::string(path) + ".tmp";
    void* const file = sdkProjectCreate(partial.c_str(), "wb");
    const std::string bytes = write(project);
    // Stock halts the device when a write says that it failed.
    const u32 half = static_cast<u32>(bytes.size() / 2);
    if (sdkProjectWrite(bytes.data(), 1, half, file) != half ||
        sdkProjectWrite(bytes.data() + half, static_cast<u32>(bytes.size()) - half, 1, file) != 1 ||
        sdkProjectClose(file) || sdkProjectRename(partial.c_str(), path)) std::abort();
    return 1;
}
// The copy it saves from. `copying` runs when half of it is made.
inline void (*copying)();
inline void* copy(void* to, const void* from, u32 bytes) {
    const u32 half = bytes / 2;
    std::memmove(to, from, half);
    if (copying) copying();
    std::memmove(static_cast<char*>(to) + half, static_cast<const char*>(from) + half, bytes - half);
    return to;
}
// Stock's save of the open project (8d585e98): from a copy, when a fixture gives room for one.
inline u32 save_open(void* project, const char* path, void* room = nullptr, u32 bytes = 0) {
    void* const to = room ? room : project;
    sdkProjectCopy(to, project, bytes);
    return sdkProjectSave(to, path);
}
inline u32 load(void* project, const char* path) {
    void* const file = sdkProjectOpen(path, "rb");
    if (!file) return 0;
    const u32 result = read(project, static_cast<std::FILE*>(file));
    host_storage::close(file);
    return result;
}

// Stock's popup, busy for `busy` frames: "popup:<text>:<frame>", the frame counted by whoever runs them.
inline u32 busy, frame;
inline int popup_active() { return busy ? (--busy, 1) : 0; }
inline void popup(const char* text, u32 kind, u32, u32 seconds) {
    if (kind != 1 || seconds != 0x40000000) std::abort();
    std::printf("popup:%s:%u\n", text, frame);
}

// Which project is open: our entry in op1.json, and stock's.
inline std::string open_path, stock_path;
inline void* set_string(StockString* to, const char* text) {
    const std::size_t length = std::strlen(text);
    *to = {};
    to->length = static_cast<u32>(length);
    to->capacity = length < 16 ? 15 : to->length;
    char* const at = length < 16 ? to->text : (to->allocated = static_cast<char*>(host_heap::take(0, to->length + 1)));
    std::memcpy(at, text, length + 1);
    return to;
}
inline void open_project(StockString* to) { set_string(to, open_path.c_str()); }
inline void set_open_project(const StockString* path) { open_path = path->chars(); }
// The time since the start, which numbers a save and a duplicate, from TIME on.
inline __UINT64_TYPE__ now(u32, u32) {
    static u32 calls = std::getenv("TIME") ? static_cast<u32>(std::atoi(std::getenv("TIME"))) : 0;
    return ++calls;
}
inline void json_make(void*, u32) {}
inline void json_drop(void*) {}
inline void setting(u32, const char* group, const char* name, void*) {
    if (std::strcmp(group, "global") || std::strcmp(name, "active_project_path")) std::abort();
}
inline void json_string(StockString* to, void*) { set_string(to, stock_path.c_str()); }

// The double at a stock address, or 0 for another's.
inline Address at(Address address) {
    switch (address) {
    case 0x8fed0348: return reinterpret_cast<Address>(&host_storage::open);
    case 0x8fed05bc: return reinterpret_cast<Address>(&host_storage::read);
    case 0x8fed0780: return reinterpret_cast<Address>(&host_storage::write);
    case 0x8fed00ae: return reinterpret_cast<Address>(&host_storage::close);
    case 0x8fed06cc: return reinterpret_cast<Address>(&host_storage::seek);
    case 0x040201c4: return reinterpret_cast<Address>(&copy);
    case 0x8d599074: return reinterpret_cast<Address>(&save);
    case 0x8d599b10: return reinterpret_cast<Address>(&load);
    case 0x8d5492b0: return reinterpret_cast<Address>(&popup_active);
    case 0x8d549168: return reinterpret_cast<Address>(&popup);
    case 0x8c041788: return reinterpret_cast<Address>(&set_string);
    case 0x8d4e1980: return reinterpret_cast<Address>(&open_project);
    case 0x8d4e1a24: return reinterpret_cast<Address>(&set_open_project);
    case 0x8d5be290: return reinterpret_cast<Address>(&now);
    case 0x8c0555c0: return reinterpret_cast<Address>(&json_make);
    case 0x8c053fc0: return reinterpret_cast<Address>(&json_drop);
    case 0x8d4e11a8: return reinterpret_cast<Address>(&setting);
    case 0x8c054252: return reinterpret_cast<Address>(&json_string);
    }
    if (const Address found = host_storage::at(address)) return found;
    return host_heap::at(address);
}
}
