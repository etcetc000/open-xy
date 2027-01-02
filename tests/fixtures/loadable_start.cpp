// What a start reads of a file and what its load does (LoadPackage.hpp "read manifest", LoadFile.hpp "read file",
// LoadActivate.hpp "place slot" and "load slot"), run by tests/test_loadable_start.py: `ID POOL AT_START AT_LOAD [REFUSED [MARKS]]` prints both, then what the
// manifest says of the content.
// `crc32 FILE` prints the loader's CRC-32 of the file's bytes at each alignment, of each short length and to its end, from two starting values.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#pragma GCC diagnostic ignored "-Wunused-function"
#include "LoadManifest.hpp"
#include "DrumMachines.hpp"
#include "MachineRecord.hpp"
#include "SampleMachines.hpp"

typedef opxy::u32 u32;
typedef __UINTPTR_TYPE__ Address;
namespace contract = opxy::platform::contract;
extern "C" {
opxy::u8 sdk_drum_possible[256] = {};
opxy::u8* sdk_mod_marks = nullptr;
opxy::u32 sdk_mod_mark_count = 0;
}
namespace opxy {
namespace platform {
struct InterruptsMasked { InterruptsMasked() {} ~InterruptsMasked() {} };
void barrier() {}
}
}
const bool kPreload = false;
const u32 kAlign = 16, kManifestLimit = 16384, kFileLimit = 4u << 20, kChanged = 31, kOverBudget = 28;
const u32 kHead = 32;
bool audio_role = false;
struct Slot {
    char id[contract::kIdBytes], name[16], version[24];
    u32 reason, pool;
    const contract::Kind* kind;
    char need[32];
    u32 crc, fileBytes, heap, off;
    u32 marks, presets, aux, listed, params[8];
    u32 playerRoom, playerExtra;
    bool playerKnown;
    char* paths;
    volatile bool headed;
    bool registered, effect;
    volatile bool placed;
    const opxy::platform::MachineRecord* made;
};
struct Placed {
    bool head;
    u32 at, end, flag, marks, parameters, fileBytes, minor;
    struct { u32 at; } audio;
    char name[16], need[32], labels[8][16];
};
Slot slots[1];
char labels[1][8][16];
u32 file_at, held, bytes_read, place_reason;
// The record in the file's part: a kit's or a sample engine's, as part_marks says.
u32 part_marks;
opxy::platform::DrumMachine drum;
opxy::platform::SampleMachine sample;
opxy::platform::MachineRecord record;
alignas(16) unsigned char controls[16];
bool full_budget = true;
bool inBudget(const Slot&) { return full_budget; }

enum Stage : u32 { StageRead, StageCheck, StagePlace };
struct Timer { u32& sum; ~Timer() {} };
u32 manifest_cycles;
void stagesStart() {}
void stageEnd(Stage) {}
u32 sdk_voice_ticks() { return 0; }
typedef FILE File;
typedef char Path[256];
const char* installed;
void modulePath(const char*, Path& path) { std::snprintf(path, sizeof path, "%s", installed); }
File* fileOpen(const char* path, const char* mode) { return std::fopen(path, mode); }
void fileClose(File* file) { std::fclose(file); }
u32 fileRead(void* to, u32 size, u32 count, File* file)
{
    const u32 n = static_cast<u32>(std::fread(to, size, count, file));
    bytes_read += n * size;
    return n;
}
bool fileReadAt(File* file, u32 at, unsigned char* to, u32 n)
{
    return !std::fseek(file, static_cast<long>(at), SEEK_SET) && fileRead(to, 1, n, file) == n;
}
u32 get16(const unsigned char* p) { return p[0] | p[1] << 8; }
u32 get32(const unsigned char* p) { return get16(p) | get16(p + 2) << 16; }
void put16(unsigned char* p, u32 v) { p[0] = static_cast<unsigned char>(v), p[1] = static_cast<unsigned char>(v >> 8); }
bool same(const unsigned char* p, const char* text) { return !std::memcmp(p, text, std::strlen(text)); }
void copy(unsigned char* to, const unsigned char* from, u32 n) { std::memcpy(to, from, n); }
u32 alignUp(u32 v, u32 to) { return (v + to - 1) / to * to; }
void* heapTake(u32 bytes) { return ++held, std::malloc(bytes); }
void* heapKeep(u32 bytes) { return std::malloc(bytes); }
void heapGive(void* p) { --held, std::free(p); }
// Every kind code a head may have, as the test names them.
const contract::Kind kinds[] = {{0, "synth", contract::Engines}, {1, "drum", contract::Engines}, {2, "sample", contract::Engines},
                                {3, "effect", contract::Effects}, {4, "player", contract::Players},
                                {5, "extension", contract::Extensions}, {16, "synth", contract::Engines}};
const contract::Kind* kindOf(const unsigned char* head)
{
    for (const contract::Kind& kind : kinds)
        if (kind.code == get32(head + 28)) return &kind;
    return nullptr;
}
const char* const offered[] = {"content.presets"};
u32 checkManifest(const Slot& s, const contract::Kind* kind, const unsigned char* text, u32 bytes, contract::Token* tokens,
                   char* name, u32& minor, char (&need)[32])
{
    return contract::checkManifest(text, bytes, tokens, s.id, kind, "1.2.1", "open-xy", ABI_MAJOR, ABI_MINOR, offered, 1, name, minor, need, sizeof need);
}
void giveBack(Slot& s) { s.placed = false, s.made = nullptr; }
void keepPage(u32, const Placed&) {}
void showSlot(u32 k, const Placed&) { slots[k].placed = true; }
u32 put(u32, const char*, u32 = 0) { return 0; }
u32 hex(u32, const char*, u32) { return 0; }
u32 putStages(u32, u32) { return 0; }
void emit(u32) {}
u32 checkWhole(Slot& s, unsigned char* f, u32 size);
u32 placeFile(Slot& s, unsigned char* f, u32 size, Placed& o)
{
    if (const u32 reason = checkWhole(s, f, size)) return reason;
    if (get16(f + 4) != 4) return 5;
    s.kind = kindOf(f);
    if (const u32 reason = checkManifest(s, s.kind, f + get32(f + 20), get32(f + 24), reinterpret_cast<contract::Token*>(f + size), o.name, o.minor, o.need)) return reason;
    std::strcpy(o.labels[0], "label");
    namespace marks = opxy::platform;
    drum.pad_mix = part_marks & marks::kDrumPadMix;
    sample.page = part_marks == marks::kSamplePads ? 7 : 2;
    record.drum = part_marks & marks::kDrumKnown ? &drum : nullptr;
    record.sample = part_marks & (marks::kSampleKeys | marks::kSampleOwn | marks::kSamplePads) ? &sample : nullptr;
    record.controls = part_marks == marks::kSampleOwn ? reinterpret_cast<const marks::SynthControls*>(controls) : nullptr;
    s.made = &record;
    return place_reason;
}
const u32 kStandardMin = 4, kStandardMax = 4;
#include "loader_start.inc"

int crcs(const char* path)
{
    alignas(16) static unsigned char data[1 << 16];
    FILE* const file = std::fopen(path, "rb");
    const u32 size = file ? static_cast<u32>(std::fread(data, 1, sizeof data, file)) : 0;
    for (u32 at = 0; at < 8; ++at)
        for (u32 n = 0; n < 72; ++n)
            for (u32 from = 0; from < 2; ++from) std::printf("%u\n", crc32(from * 0x89abcdefu, data + at, n < 71 ? n : size - at));
    return size ? 0 : 1;
}

int main(int argc, char** argv)
{
    if (argc == 3) return crcs(argv[2]);
    if (argc < 5) return 2;
    Slot& s = slots[0];
    std::strncpy(s.id, argv[1], sizeof s.id - 1);
    s.pool = static_cast<u32>(std::atoi(argv[2]));
    installed = argv[3];
    Placed o = {};
    u32 ticks;
    readManifest(0);
    s.reason = placeSlot(s, o, ticks);
    std::printf("%s %u crc=%08x kind=%u flag=%u marks=%u name=%s label=%s need=%s", o.head ? "head" : "whole", s.reason, s.crc,
                s.kind ? s.kind->code : 99, o.head ? o.flag : 0, o.marks, o.name, labels[0][0], s.need);
    std::printf(" read=%u held=%u\n", bytes_read, held);
    std::printf("%s presets=%u aux=%u listed=%u params=", s.name, s.presets, s.aux, s.listed);
    for (u32 v : s.params) std::printf("%u,", v);
    for (const char* at = s.paths; at && *at; at += std::strlen(at) + 1) std::printf(" %s", at);
    std::printf("\n");
    if (s.reason) return 0;
    char version[sizeof s.version];  // as the start found it
    std::memcpy(version, s.version, sizeof version);
    s.registered = true;
    installed = argv[4];
    part_marks = argc > 6 ? static_cast<u32>(std::atoi(argv[6])) : o.marks;
    if (argc > 5 && std::atoi(argv[5])) {  // refused for now, then asked for again
        place_reason = static_cast<u32>(std::atoi(argv[5]));
        const u32 first = loadSlot(0);
        std::printf("%u stays=%u ", first, s.reason);
        place_reason = 0;
        if (s.reason) return std::printf("\n"), 0;
    }
    const u32 reason = loadSlot(0);
    std::printf("%u stays=%u placed=%d label=%s held=%u\n", reason, s.reason, s.placed, labels[0][0], held);
    std::printf("version %s\n", version);
}
