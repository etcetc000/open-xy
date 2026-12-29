// The folders of aux presets that packages have, listed after the real ones (LoadOverlay.hpp), run by
// tests/test_loadable_folders.py. The real folders are "cv" and "mod.0500.presetpack", which a package has too.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>
#pragma GCC diagnostic ignored "-Wunused-function"
#include "LoadContract.hpp"

typedef opxy::u32 u32;
namespace contract = opxy::platform::contract;
#define CHECK(x) ((x) ? void() : (std::printf("line %d: %s\n", __LINE__, #x), std::exit(1)))
#define OPXY_STOCK(hex) 0x##hex##u
struct Slot {
    char id[contract::kIdBytes];
    u32 presets, aux;
    bool realPresets;
    const char* paths;
};
const u32 slot_count = 3000;
Slot slots[slot_count];
char paths[slot_count][160];
u32 folder_cycles, held;
struct Timer { u32& sum; ~Timer() {} };
void readManifest(u32) {}
bool contentSlots() { return true; }
u32 slotOf(const char*, u32) { return slot_count; }
void* heapTake(u32 bytes) { ++held; return std::calloc(1, bytes); }
void heapGive(void* block) { --held; std::free(block); }

unsigned char real_entry[0xb + 48];
const char* const real_folders[] = {"cv", "mod.0500.presetpack"};
u32 real_at;
void* folderOpen(const char* path) { real_at = 0; return std::strcmp(path, "content/aux_presets") ? nullptr : &real_at; }
int folderClose(void*) { return 0; }
const unsigned char* realNext(void*)
{
    if (real_at == 2) return nullptr;
    std::strcpy(reinterpret_cast<char*>(real_entry + 0xb), real_folders[real_at++]);
    return real_entry;
}
template <class F> F* stock(u32 address) { CHECK(address == 0x8c0be6a4); return reinterpret_cast<F*>(&realNext); }
const char* after(const char* name, const char* prefix)
{
    const auto n = std::strlen(prefix);
    return std::strncmp(name, prefix, n) ? nullptr : name + n;
}
bool sameText(const char* a, const char* b) { return !std::strcmp(a, b); }
#include "folders.inc"

const char* next(void* dir)
{
    const unsigned char* const e = sdkLoaderDirNext(dir);
    return e ? reinterpret_cast<const char*>(e + 0xb) : nullptr;
}

int main()
{
    for (u32 k = 0; k < slot_count; ++k) {
        std::snprintf(slots[k].id, sizeof slots[k].id, "mod.%04u.presetpack", k);
        const std::string folder = std::string("aux_presets/") + slots[k].id;
        std::snprintf(paths[k], sizeof paths[k], "aux_presets/cv/init.json%c%s/a.json%c%s/b.json", 0, folder.c_str(), 0, folder.c_str());
        slots[k].paths = paths[k];
    }
    // Twice, as the browser opens again.
    for (int time = 0; time < 2; ++time) {
        std::set<std::string> listed;
        void* const root = sdkLoaderDirOpen("content/aux_presets");
        while (const char* const name = next(root)) CHECK(listed.insert(name).second);  // each once
        CHECK(listed.size() == slot_count + 1 && listed.count("cv"));
        // A package's folder has its files, also once the listing is closed; the real one stays stock's.
        for (const char* name : {"mod.0000.presetpack", "mod.1499.presetpack", "mod.2999.presetpack"}) {
            void* const folder = sdkLoaderDirOpen((std::string("content/aux_presets/") + name).c_str());
            CHECK(folder && !std::strcmp(next(folder), "a.json") && !std::strcmp(next(folder), "b.json") && !next(folder));
            sdkLoaderDirClose(folder);
        }
        for (const char* name : {"content/aux_presets/mod.0500.presetpack", "content/aux_presets/cv", "content/aux_presets/mod.3000.presetpack"})
            CHECK(!sdkLoaderDirOpen(name));
        sdkLoaderDirClose(root);
        CHECK(held == 1);
    }
    std::puts("ok");
}
