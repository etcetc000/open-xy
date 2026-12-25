/// @file

// Stock OS 1.2.1 project companions (docs/projects.md). Stock saves every project,
// the workspace included, through one call of save(project, path) (8d599074, from
// 8d585eda). After a save that succeeds, the hook writes the .oxy beside the .xy: the
// saved file's size and CRC-32, then this firmware's machine numbers, in the canonical
// form tooling/projects.py writes. It runs where stock saves, never on the audio role.
// A failure leaves the previous companion, which no longer matches, or a partial
// one; readers ignore both. What track control machines keep (open-xy.control, which
// sorts before open-xy.machines) comes from the control service, through startup.cpp,
// which writes nothing in a build without it.
//
// Stock loads every project, the workspace included, through load_project (8d5890b0),
// which deserializes the file into the inactive project buffer with one call of
// deserialize(project, path) (8d599b10, from 8d58913e), then validates it and makes it
// pending. That call is hooked too: after a load that succeeds, the reader opens the
// .oxy beside the .xy, requires its binding to match the file's size and CRC-32, and
// maps each number its open-xy.machines section lists, by machine ID, to this
// firmware's number in every pattern of the instrument tracks and the CV track
// (engines, AuxTracks.cpp) and send tracks (effects), and a machine this firmware
// lacks to Prism (18, also what stock keeps on the CV track) or no effect. Any
// problem leaves the project as saved; the load never fails because of its companion.
// Then track control machines get back what they kept, through startup.cpp, which
// does nothing in a build without the control service.
//
// SDK step locks (LockHandles.cpp, linked with a padMix kit, a Shift-row synth or a
// drumline_page extension) keep their values in
// open-xy.locks, through startup.cpp too: a save collects their garbage and sizes the
// section first, so the control section before it leaves it room; a load decodes the
// section's pool into a staged pool, and the locks service then clears every handle the
// loaded project holds that a valid, matching section did not give values for.
#include "ProjectCompanion.hpp"
#include <opxy/extension/Extension.hpp>
#if !defined(__bfin__)
#include <cstdio>
#endif
#include "MachineRecord.hpp"
#include "Stock.hpp"
#include "MasterProcessor.hpp"
namespace master_processor = opxy::platform::master_processor;

/// @brief Read the active buffer identity after stock changes projects.
/// @return Opaque token. Compare it only for equality.
opxy::u32 opxy::extensions::activeProjectToken() {
    using namespace opxy::platform;
    return stock<opxy::u32()>(OPXY_STOCK(8d584210))();
}

/// Local name for `__UINT32_TYPE__` in project companion serialization.
using opxy::u32;
/// Local name for `__INT32_TYPE__` in project companion serialization.
using opxy::i32;
using opxy::platform::CompanionMachine;
/// @brief Resolve stock for project companion serialization.
/// @param address Profile-specific location of the target.
/// @return Pointer into the storage used for project companion serialization.
using opxy::platform::stock;

extern "C" u32 sdk_project_save(void* project, const char* path) __asm__("sdk_project_save");
extern "C" u32 sdk_project_load(void* project, const char* path) __asm__("sdk_project_load");
/// @brief The control service's sections, or nothing: generated in startup.cpp.
/// @param file Open stream owned by the caller.
/// @return Whether the project still has state to persist.
extern "C" u32 sdk_project_kept(void* file) __asm__("sdk_project_kept");
/// @brief Rebind companion data after stock has loaded the project.
/// @param path Storage path valid for this operation.
extern "C" void sdk_project_loaded(const char* path) __asm__("sdk_project_loaded");
/// @brief Query or notify extension observers through the selected startup adapter.
/// @param event Borrowed project file information, or null to count subscribers.
/// @return Number of subscribed extensions.
extern "C" u32 sdk_project_observe(const void* event) __asm__("sdk_project_observe");
/// @brief The step locks service's section (LockHandles.hpp), or nothing: generated in startup.cpp.
/// @param project Current project binding, invalidated on project change.
/// @param budget Maximum work or storage available to this pass.
/// @return Byte count for the selected storage layout.
extern "C" u32 sdk_project_locks_size(void* project, u32 budget) __asm__("sdk_project_locks_size");
/// @brief Emit the stored payload to the companion writer (step locks).
/// @param file Open stream owned by the caller.
extern "C" void sdk_project_locks_write(void* file) __asm__("sdk_project_locks_write");
/// @brief Start staging a new payload without disturbing the live state (step locks).
extern "C" void sdk_project_locks_begin() __asm__("sdk_project_locks_begin");
/// @brief Accept the next encoded byte within the declared capacity (step locks).
/// @param byte Single encoded byte.
extern "C" void sdk_project_locks_byte(u32 byte) __asm__("sdk_project_locks_byte");
/// @brief Commit the validated payload after stock finishes loading (step locks).
/// @param project Current project binding, invalidated on project change.
/// @param valid Success indicator propagated to the caller.
extern "C" void sdk_project_locks_loaded(void* project, u32 valid) __asm__("sdk_project_locks_loaded");
/// @brief Players' project state (PlayerProject.cpp, open-xy.players), or nothing: generated in
///     startup.cpp.
/// @return Byte count for the selected storage layout.
extern "C" u32 sdk_project_players_size() __asm__("sdk_project_players_size");
/// @brief The section's bytes as written, or kPlayersDropped when a kept copy no longer fit.
/// @param file Open stream owned by the caller.
/// @return Project players write for the stock caller.
extern "C" u32 sdk_project_players_write(void* file) __asm__("sdk_project_players_write");
/// Stock address for players dropped in this firmware profile.
const u32 kPlayersDropped = 0xffffffffu;
/// @brief Start staging a new payload without disturbing the live state (player state).
extern "C" void sdk_project_players_begin() __asm__("sdk_project_players_begin");
/// @brief Select the record associated with this saved identifier (player state).
/// @param track Zero-based stock track index.
extern "C" void sdk_project_players_entry(u32 track) __asm__("sdk_project_players_entry");
/// @brief Resolve the stable identifier before matching saved state (player state).
/// @param id Identifier used to resolve the registered entry.
/// @param length Extent of the current range.
extern "C" void sdk_project_players_id(const char* id, u32 length) __asm__("sdk_project_players_id");
/// @brief Borrow the retained storage for this saved instance (player state).
extern "C" void sdk_project_players_state() __asm__("sdk_project_players_state");
/// @brief Accept the next encoded byte within the declared capacity (player state).
/// @param byte Single encoded byte.
extern "C" void sdk_project_players_byte(u32 byte) __asm__("sdk_project_players_byte");
/// @brief Finish validating the staged data before publication (player state).
/// @param ok Success indicator propagated to the caller.
extern "C" void sdk_project_players_end(u32 ok) __asm__("sdk_project_players_end");
/// @brief Commit the validated payload after stock finishes loading (player state).
/// @param project Current project binding, invalidated on project change.
/// @param valid Success indicator propagated to the caller.
extern "C" void sdk_project_players_loaded(void* project, u32 valid) __asm__("sdk_project_players_loaded");
/// @brief Calculate the maximum serialized space for the registered machines (player state).
/// @param room Maximum writable extent remaining.
/// @return Byte count for the selected storage layout.
extern "C" u32 sdk_project_players_room(u32 room) __asm__("sdk_project_players_room");
/// @brief Process an externally stored portion of a large companion (player state).
/// @param part Current section of a split project file.
extern "C" void sdk_project_players_part(u32 part) __asm__("sdk_project_players_part");
/// @brief Look up retained values for an inactive pattern (player state).
/// @param track Zero-based stock track index.
/// @param id Identifier used to resolve the registered entry.
/// @param length Extent of the current range.
extern "C" void sdk_project_players_kept(u32 track, const char* id, u32 length) __asm__("sdk_project_players_kept");
/// @brief Identify the saved control words associated with the current pattern (player state).
extern "C" void sdk_project_players_words() __asm__("sdk_project_players_words");
/// What open-xy.locks takes in the companion being written (ProjectCompanion.hpp).
u32 sdk_companion_reserved;
// The GUI's frame shows what the last save left to say (Players.cpp sdk_player_substitute).
extern "C" void sdk_project_notice_frame() __asm__("sdk_project_notice_frame");

namespace {
/// Local name for `void` in project companion serialization.
typedef void File;
/// @brief Newlib, as stock's project reader and writer call it (8d590d7c, 8d590e28, 8d591304, 8d590da2).
/// @param path Storage path valid for this operation.
/// @param mode Encoding or operating mode.
/// @return Pointer into the storage used for project companion serialization.
File* file_open(const char* path, const char* mode) {
    return stock<File*(const char*, const char*)>(OPXY_STOCK(8fed0348))(path, mode);
}
/// @brief Read a bounded range through the stock file service.
/// @param data Storage valid for the current call.
/// @param size Extent of the supplied storage.
/// @param count Number of valid elements.
/// @param file Live file used by project companion serialization.
/// @return Whole elements transferred before EOF or an error.
u32 file_read(void* data, u32 size, u32 count, File* file) {
    return stock<u32(void*, u32, u32, File*)>(OPXY_STOCK(8fed05bc))(data, size, count, file);
}
/// @brief Write a bounded range and propagate a short transfer.
/// @param data Storage valid for the current call.
/// @param size Extent of the supplied storage.
/// @param count Number of valid elements.
/// @param file Live file used by project companion serialization.
/// @return Whole elements transferred before EOF or an error.
u32 file_write(const void* data, u32 size, u32 count, File* file) {
    return stock<u32(const void*, u32, u32, File*)>(OPXY_STOCK(8fed0780))(data, size, count, file);
}
/// @brief Release the file handle after the last operation.
/// @param file Live file used by project companion serialization.
/// @return True on successful close.
bool file_close(File* file) { return stock<int(File*)>(OPXY_STOCK(8fed00ae))(file) == 0; }
/// @brief Distinguish a complete file from a short transfer caused by a card error.
/// @param file Open input stream after the final read.
/// @return True only at EOF with no read error.
bool completeRead(File* file) {
#if defined(__bfin__)
    // The 1.2.1 stream refill sets bit 8 on EOF and bit 9 on a failed read.
    const auto flags = *static_cast<const volatile opxy::u16*>(file);
    return (flags & 0x300u) == 0x100u;
#else
    auto* stream = static_cast<std::FILE*>(file);
    return std::feof(stream) && !std::ferror(stream);
#endif
}
/// @brief Save the current record for project companion serialization.
/// @param project Current project binding, invalidated on project change.
/// @param path Storage path valid for this operation.
/// @return Status returned by the stock project operation.
u32 save(void* project, const char* path) { return stock<u32(void*, const char*)>(OPXY_STOCK(8d599074))(project, path); }
/// @brief Resolve deserialize for project companion serialization.
/// @param project Current project binding, invalidated on project change.
/// @param path Storage path valid for this operation.
/// @return Status returned by the stock project operation.
u32 deserialize(void* project, const char* path) {
    return stock<u32(void*, const char*)>(OPXY_STOCK(8d599b10))(project, path);
}

/// Fixed buffer size in bytes, including termination where required.
const u32 kPathBytes = 256;
/// The writer streams through it (Writer).
const u32 kTextBytes = 1024;
/// Maximum byte transfer per streaming step.
const u32 kChunkBytes = 4096;
// The players' part (song@players.oxy), which only this firmware's readers open: what a build's players
// at their declared rooms, every kept copy and every track can take (tooling/machines.py
// check_players_part refuses a collection that could need more).
/// Largest permitted piece of a split project companion.
const u32 kPartLimit = 256 * 1024;
/// The writer's and the reader's buffers stay apart, so a save and a load never share one.
unsigned char chunk[kChunkBytes];
/// Displayed character storage.
char text[kTextBytes];
/// Fixed storage for companion in project companion serialization.
char companion[kPathBytes];
/// Fixed storage for read chunk in project companion serialization.
unsigned char read_chunk[kChunkBytes];
/// Fixed storage for read companion path in project companion serialization.
char read_companion_path[kPathBytes];
/// Fixed storage for CRC table in project companion serialization.
u32 crc_table[256];

/// @brief Word associated with the selected slot.
/// @param symbol Byte range for symbol.
/// @return Unsigned word represented by the linker symbol.
u32 value(const char* symbol) { return static_cast<u32>(reinterpret_cast<__UINTPTR_TYPE__>(symbol)); }

// zlib's CRC-32.
/// @brief Accumulate the project payload checksum over the supplied bytes.
/// @param crc Running checksum of the serialized payload.
/// @param data Storage valid for the current call.
/// @param count Number of valid elements.
/// @return 32-bit checksum of the supplied bytes.
u32 crc32(u32 crc, const unsigned char* data, u32 count) {
    if (!crc_table[1]) {
        for (u32 i = 0; i < 256; ++i) {
            u32 c = i;
            for (int bit = 0; bit < 8; ++bit) c = c & 1 ? 0xedb88320u ^ (c >> 1) : c >> 1;
            crc_table[i] = c;
        }
    }
    crc = ~crc;
    while (count--) crc = crc_table[(crc ^ *data++) & 0xff] ^ (crc >> 8);
    return ~crc;
}

/// @brief The project's bytes as saved: false when it cannot be read back.
/// @param path Storage path valid for this operation.
/// @param buffer Caller-owned buffer bounded by the supplied size.
/// @param bytes Extent in bytes.
/// @param crc Running checksum of the serialized payload.
/// @return False if `!file` or a subsequent check fails.
bool measure(const char* path, unsigned char* buffer, u32& bytes, u32& crc) {
    File* file = file_open(path, "rb");
    if (!file) return false;
    bytes = crc = 0;
    for (u32 count; (count = file_read(buffer, 1, kChunkBytes, file)) != 0;) {
        crc = crc32(crc, buffer, count);
        bytes += count;
    }
    const bool complete = completeRead(file);
    if (file_close(file) && complete) return true;
    bytes = crc = 0;
    return false;
}

// song.xy -> song.oxy; false for any other name.
/// @brief Derive the companion location from the project path.
/// @param path Storage path valid for this operation.
/// @param out Caller-owned destination.
/// @return Whether the companion path fit in the destination buffer.
bool companion_path(const char* path, char* out) {
    u32 length = 0;
    while (path[length]) ++length;
    if (length < 4 || length + 2 >= kPathBytes || path[length - 3] != '.' || path[length - 2] != 'x' ||
        path[length - 1] != 'y')
        return false;
    for (u32 i = 0; i < length - 2; ++i) out[i] = path[i];
    out[length - 2] = 'o';
    out[length - 1] = 'x';
    out[length] = 'y';
    out[length + 1] = 0;
    return true;
}

// song.xy -> song@players.oxy, the players' part of a companion whose players did not fit in it:
// an .oxy, so whatever shows or copies companions takes it too (the MTP view, in a project folder;
// its allowlist has no dot in a name, so "@"). It is the
// companion song@players.xy would have; `project`, when given, gets that name.
/// Profile constant for part name in project companion serialization.
const char kPartName[] = "@players.oxy";
/// @brief Resolve the auxiliary path for a split companion section.
/// @param path Storage path valid for this operation.
/// @param out Caller-owned destination.
/// @param project Current project binding, invalidated on project change.
/// @return False if `!companion_path(path, out) || length + more + 1 >= kPathBytes` or a subsequent check
///     fails.
bool part_path(const char* path, char* out, char* project = nullptr) {
    u32 length = 0;
    while (path[length]) ++length;
    const u32 more = sizeof kPartName - 1 - 3;
    if (!companion_path(path, out) || length + more + 1 >= kPathBytes) return false;
    for (u32 i = 0; i < sizeof kPartName; ++i) out[length - 3 + i] = kPartName[i];
    if (project) {
        for (u32 i = 0; i < length - 3 + 8; ++i) project[i] = out[i];  // song@players
        project[length - 3 + 8] = '.';
        project[length - 3 + 9] = 'x';
        project[length - 3 + 10] = 'y';
        project[length - 3 + 11] = 0;
    }
    return true;
}
/// Current section of a split project file.
char part[kPathBytes];
/// Fixed storage for part project in project companion serialization.
char part_project[kPathBytes];
// song@players.xy -> song.xy: the project whose players' part this project's companion is; false
// for any other name.
/// @brief Check the parted project condition for project companion serialization.
/// @param path Storage path valid for this operation.
/// @param out Caller-owned destination.
/// @return False if `path[length - 3 - stem + i] != kStem[i]` or a subsequent check fails.
bool parted_project(const char* path, char* out) {
    const char kStem[] = "@players";
    const u32 stem = sizeof kStem - 1;
    u32 length = 0;
    while (path[length]) ++length;
    if (length < stem + 5 || length >= kPathBytes || path[length - 3] != '.' || path[length - 2] != 'x' ||
        path[length - 1] != 'y' || path[length - 3 - stem - 1] == '/')
        return false;
    for (u32 i = 0; i < stem; ++i)
        if (path[length - 3 - stem + i] != kStem[i]) return false;
    const u32 base = length - 3 - stem;
    for (u32 i = 0; i < base; ++i) out[i] = path[i];
    out[base] = '.';
    out[base + 1] = 'x';
    out[base + 2] = 'y';
    out[base + 3] = 0;
    return true;
}
/// Fixed storage for parted by in project companion serialization.
char parted_by[kPathBytes];
/// Fixed storage for read part path in project companion serialization.
char read_part_path[kPathBytes];
/// @brief Check the exists condition for project companion serialization.
/// @param path Storage path valid for this operation.
/// @return Whether the file could be opened for reading.
bool exists(const char* path) {
    File* file = file_open(path, "rb");
    if (file) file_close(file);
    return file != nullptr;
}

// Streams the companion through `text`, a buffer at a time, so its size follows the
// machines listed, not the buffer. As with one write, a card that fills part way leaves
// a document the reader refuses whole: the project then loads as saved.
/// Open a bounded output cursor for companion encoding.
class Writer {
public:
    /// @brief Open a bounded output cursor for companion encoding.
    /// @param file Live file used by project companion serialization.
    explicit Writer(File* file) : file_(file) {}
    /// @brief Append text to the buffered output.
    /// @param s Character range supplied by the caller.
    void put(const char* s) { while (*s) byte(*s++); }
    /// @brief Append one byte and track the encoded length.
    /// @param c Character or code from the current record.
    void byte(char c) {
        if (length_ == kTextBytes) flush();
        text[length_++] = c;
        ++total_;
    }
    /// @brief Report the number of bytes processed by this stream.
    /// @return Bytes emitted so far, including buffered output.
    u32 total() const { return total_; }
    /// @brief Drain buffered bytes to storage and propagate failure.
    void flush() {
        if (length_) file_write(text, length_, 1, file_);
        length_ = 0;
    }
    /// @brief Assignment in the current firmware layout.
    /// @param v Input to the current conversion.
    void number(u32 v) {
        char digits[10];
        u32 count = 0;
        do { digits[count++] = static_cast<char>('0' + v % 10); v /= 10; } while (v);
        while (count) byte(digits[--count]);
    }
    /// @brief Write a fixed hexadecimal representation.
    /// @param v Input to the current conversion.
    void hex(u32 v) {
        for (int shift = 28; shift >= 0; shift -= 4) byte("0123456789abcdef"[(v >> shift) & 15]);
    }

private:
    /// Handle owned by this stream until close.
    File* file_;
    /// Extent of the active range.
    u32 length_ = 0;
    /// Number of elements accounted for by this operation.
    u32 total_ = 0;
};

/// @brief What the companion's sections besides open-xy.control and open-xy.locks may take: its envelope,
///     open-xy.master-filter and each machine open-xy.machines lists.
/// @return Bytes remaining for locks after reserving the other sections.
u32 locks_budget() {
    // A save may come before startup has built the machine tables; this builds them first.
    sdk_machine_tables();
    const u32 kFixedBytes = 2048, kEntryBytes = 128, kLimit = 64 * 1024;
    u32 rest = kFixedBytes;
    for (const CompanionMachine* m = sdk_companion_machines; m->id; ++m) rest += kEntryBytes;
    return rest < kLimit ? kLimit - rest : 0;
}

// The envelope's opening, through "sections": {, with the project's binding.
/// @brief Begin the companion container for the current project.
/// @param w Live writer used by project companion serialization.
/// @param bytes Extent in bytes.
/// @param crc Running checksum of the serialized payload.
void open_envelope(Writer& w, u32 bytes, u32 crc) {
    w.put("{\n  \"format\": \"open-xy-project\",\n  \"project\": {\n    \"bytes\": ");
    w.number(bytes);
    w.put(",\n    \"crc32\": \"");
    w.hex(crc);
    w.put("\"\n  },\n  \"sections\": {\n");
}
/// Profile constant for envelope close in project companion serialization.
const char kEnvelopeClose[] = "\n  },\n  \"version\": 1\n}\n";
// In a companion whose players' section is in its part: the section saying so, with the part's
// own size and CRC-32 as written with this companion, so a part from another save (one whose
// write failed after the companion's, or a copy) is never read with it. It sorts before
// open-xy.players; a reader without parts skips it, as any other owner's section.
/// Profile constant for parts open in project companion serialization.
const char kPartsOpen[] = ",\n    \"open-xy.parts\": {\n      \"players\": {\n        \"bytes\": ";
/// Profile constant for parts CRC in project companion serialization.
const char kPartsCrc[] = ",\n        \"crc32\": \"";
/// Profile constant for parts close in project companion serialization.
const char kPartsClose[] = "\"\n      },\n      \"version\": 1\n    }";
/// Byte budget for parts in project companion serialization.
const u32 kPartsBytes = (sizeof kPartsOpen - 1) + 10 + (sizeof kPartsCrc - 1) + 8 + (sizeof kPartsClose - 1);
/// A save whose part could not be written says so in its companion: its players kept there what fitted,
///     whole, and the rest start fresh (sdk.py project check reports it).
const char kPartsUnwritten[] = ",\n    \"open-xy.parts\": {\n      \"players\": \"unwritten\",\n      \"version\": 1\n    }";
/// What the companion keeps for either, with a margin: taken from the locks' budget, so open-xy.locks never
///     leaves it short (tooling/native.py COMPANION_PARTS_BYTES).
const u32 kPartsRoom = kPartsBytes + 64;
static_assert(sizeof kPartsUnwritten - 1 <= kPartsBytes, "the parts section's room");
/// The part's own first section, before its open-xy.players.
const char kPartSection[] = "    \"open-xy.part\": {\n      \"of\": \"oxy\",\n      \"version\": 1\n    }";

// The players' part: the envelope with the same binding, then open-xy.players; written before
// the companion, which then names it by its size and CRC-32. False when it could not be written
// whole (no file, a short write, a copy that no longer fit), or its name is another project's
// companion (song@players.xy beside song.xy): the companion then names none.
/// @brief Write a separately bounded section of a large companion.
/// @param bytes Extent in bytes.
/// @param crc Running checksum of the serialized payload.
/// @param part_bytes Stored size of the separately encoded section.
/// @param part_crc Checksum recorded for the separate payload.
/// @return Whether all state fit and the resulting file could be measured.
bool write_part(u32 bytes, u32 crc, u32& part_bytes, u32& part_crc) {
    if (exists(part_project)) return false;
    File* file = file_open(part, "wb");
    if (!file) return false;
    Writer w(file);
    open_envelope(w, bytes, crc);
    w.put(kPartSection);
    w.flush();
    const u32 players = sdk_project_players_write(file);
    w.put(kEnvelopeClose);
    w.flush();
    file_close(file);
    return players != kPlayersDropped && measure(part, chunk, part_bytes, part_crc) &&
           part_bytes == w.total() + players;
}

/// @brief Text (length bytes) is in the first count bytes of chunk.
/// @param count Number of valid elements.
/// @param text Character input for this operation.
/// @param length Extent of the current range.
/// @return Whether the requested bytes occur in the input chunk.
bool chunk_has(u32 count, const char* text, u32 length) {
    for (u32 i = 0; i + length <= count; ++i) {
        u32 n = 0;
        while (n < length && chunk[i + n] == static_cast<unsigned char>(text[n])) ++n;
        if (n == length) return true;
    }
    return false;
}
// A players' part of the project `bytes` and `crc` describe is there: its own section and that
// binding, as open_envelope wrote it, are in its first chunk. A part another save of the
// project left, which it no longer binds, is not: nothing it held would load.
/// @brief A players' part of the project bytes and crc describe is there: its own section and that binding,
///     as open_envelope wrote it, are in its first chunk.
/// @param path Storage path valid for this operation.
/// @param bytes Extent in bytes.
/// @param crc Running checksum of the serialized payload.
/// @return Whether the chunk carries the separate-file marker.
bool is_part(const char* path, u32 bytes, u32 crc) {
    File* file = file_open(path, "rb");
    if (!file) return false;
    const u32 count = file_read(chunk, 1, kChunkBytes, file);
    file_close(file);
    const char kMark[] = "\"open-xy.part\":";
    char binding[64];
    const char kBytes[] = "\"bytes\": ", kCrc[] = ",\n    \"crc32\": \"";
    u32 n = 0;
    for (u32 i = 0; kBytes[i]; ++i) binding[n++] = kBytes[i];
    char digits[10];
    u32 d = 0;
    do { digits[d++] = static_cast<char>('0' + bytes % 10); bytes /= 10; } while (bytes);
    while (d) binding[n++] = digits[--d];
    for (u32 i = 0; kCrc[i]; ++i) binding[n++] = kCrc[i];
    for (int shift = 28; shift >= 0; shift -= 4) binding[n++] = "0123456789abcdef"[(crc >> shift) & 15];
    binding[n++] = '"';
    return chunk_has(count, kMark, sizeof kMark - 1) && chunk_has(count, binding, n);
}

// What a save leaves for the screen: stock's popup, from the GUI's next frame
// (sdk_project_notice_frame). The players' part could not be written and some players went
// unsaved; or this project's companion replaced another project's players' part.
/// What a save leaves for the screen: stock's popup, from the GUI's next frame (sdk_project_notice_frame).
const char kPlayersNotSaved[] = "players not saved";
/// Profile constant for other players lost in project companion serialization.
const char kOtherPlayersLost[] = "players overwritten";
/// No longer than stock's longest popup text (tests/test_projects.py).
const char* volatile notice;
/// Delay before displaying the project status.
u32 notice_wait;
/// GUI frames a notice waits for stock's own popup (its save's included) to go, then shows anyway.
const u32 kNoticeWait = 300;

// How write_companion writes: its players all in the part; "unwritten" said whatever fits.
const u32 kToPart = 1, /**< Profile constant for to part in project companion serialization. */
    kSayUnwritten = 2; /**< Profile constant for say unwritten in project companion serialization. */
// Writes the companion, and its players' part when they do not fit in it (or kToPart). 0 when
// written; else how to write it again: kToPart when a kept copy a build changed since it was
// measured no longer fit in the companion (the part has room for any of them), kSayUnwritten when
// that happened with the part unwritten and the companion did not say so yet.
/// @brief Emit the machine layout and available project sections.
/// @param project Current project binding, invalidated on project change.
/// @param bytes Extent in bytes.
/// @param crc Running checksum of the serialized payload.
/// @param partable Enable the partable path for this call.
/// @param how Selected update policy.
/// @return Flags describing separate storage or an unwritten section.
u32 write_companion(void* project, u32 bytes, u32 crc, bool partable, u32 how) {
    // open-xy.locks first, all of it, after its garbage collection (a build guarantees it fits,
    // with the parts section: tooling/native.py check_companion_room). Then open-xy.players, its
    // tracks' entries at their saved bytes and every kept copy: in the companion when all of it
    // fits beside the locks, else all of it in the players' part (song@players.oxy), never a
    // part of it left out. open-xy.control, written first, leaves room for what the companion keeps.
    const u32 whole = locks_budget();
    const u32 budget = whole > kPartsRoom ? whole - kPartsRoom : 0;
    const u32 locks = sdk_project_locks_size(project, budget);
    const u32 room = budget > locks ? budget - locks : 0;
    const u32 players = sdk_project_players_size();
    const u32 kFrameBytes = 1024;  // the part's envelope and its own section, with a margin
    const u32 part_room = kPartLimit > kFrameBytes + players ? kPartLimit - kFrameBytes - players : 0;
    const u32 all_kept = players ? sdk_project_players_room(part_room) : 0;
    const bool in_part = players && ((how & kToPart) || players + all_kept > room);
    u32 part_bytes = 0, part_crc = 0;
    const bool parted = in_part && partable && write_part(bytes, crc, part_bytes, part_crc);
    // In the companion: all of it; or, the part unwritten, the tracks if they fit and the kept
    // copies that fit after them, each whole, and a word that the rest went unwritten.
    const bool inline_players = players && (!in_part || (!parted && players <= room));
    const u32 kept = inline_players ? sdk_project_players_room(in_part ? room - players : all_kept) : 0;
    const bool unwritten = in_part && !parted && ((how & kSayUnwritten) || !(inline_players && kept == all_kept));
    sdk_companion_reserved = locks + (in_part ? kPartsBytes : 0) + (inline_players ? players + kept : 0);
    File* file = file_open(companion, "wb");
    if (!file) {
        sdk_companion_reserved = 0;
        if (players) notice = kPlayersNotSaved;
        return 0;
    }
    Writer w(file);
    open_envelope(w, bytes, crc);
    // Track control's section goes here, before open-xy.machines, written to the file directly.
    w.flush();
    sdk_project_kept(file);
    if (locks) sdk_project_locks_write(file);
    sdk_companion_reserved = 0;
    w.put("    \"open-xy.machines\": {\n      \"machines\": {");
    u32 listed = 0;
    for (const CompanionMachine* m = sdk_companion_machines; m->id; ++m) {
        const u32 number = value(m->number);
        if (!number) continue;  // a kit machine this selection left out
        w.put(listed++ ? ",\n        \"" : "\n        \"");
        w.put(m->id);
        w.put(m->effect ? "\": {\n          \"effect\": " : "\": {\n          \"engine\": ");
        w.number(number);
        w.put(",\n          \"page\": ");
        w.number(value(m->page));
        w.put("\n        }");
    }
    w.put(listed ? "\n      },\n" : "},\n");
    w.put("      \"profile\": \"opxy-1.2.1\",\n      \"version\": 1\n    }");
    if(master_processor::processor_count()) {
        const auto controls=master_processor::current();
        u32 count=0;const auto* parameters=master_processor::parameters(count,controls.type ? controls.type : 1);
        w.put(",\n    \"open-xy.master-filter\": {\n      \"version\": 2,\n      \"processor\": \"");
        w.put(controls.type ? master_processor::owner(controls.type) : "eq");
        w.put("\",\n      \"parameters\": {");
        for(u32 i=0;i<count;++i) {
            w.put(i ? ", " : "");w.put("\"");w.put(parameters[i].id);w.put("\": ");
            w.number(static_cast<u32>(controls.values[i]));
        }
        w.put("}\n    }");
    }
    if (parted) {
        w.put(kPartsOpen);
        w.number(part_bytes);
        w.put(kPartsCrc);
        w.hex(part_crc);
        w.put(kPartsClose);
    } else if (unwritten) {
        w.put(kPartsUnwritten);
    }
    // open-xy.players sorts last: written to the file directly.
    w.flush();
    const u32 written = inline_players ? sdk_project_players_write(file) : 0;
    w.put(kEnvelopeClose);
    w.flush();
    file_close(file);
    // A part an earlier save left, which this companion does not name: emptied, unless the name
    // is another project's companion.
    if (!in_part && partable && !exists(part_project) && exists(part)) {
        if (File* stale = file_open(part, "wb")) file_close(stale);
    }
    // A copy that changed since measuring and no longer fit: the companion is written again, with
    // its players in the part, or, the part unwritten, saying so.
    if (written == kPlayersDropped && !in_part) return how | kToPart;
    if (written == kPlayersDropped && !unwritten) return how | kSayUnwritten;
    if (unwritten) notice = kPlayersNotSaved;
    return 0;
}

// Reading, as tooling/projects.py parse() and translation() do. The document streams
// through read_chunk, so a companion of up to 64 KiB needs no buffer of its size. A
// repeated key counts once, its last value deciding, as Python's json reads it.
/// Reading, as tooling/projects.py parse() and translation() do.
const u32 kCompanionLimit = 64 * 1024;
/// The relocated engine and effect records (docs/abi-1.2.1.md, tooling/stock_tables.py): no registered
///     engine or effect number lies outside its table.
const u32 kNumbers = 256;
/// Profile constant for effect numbers in project companion serialization.
const u32 kEffectNumbers = 63;
/// A number the companion does not list stays as saved (a stock machine).
const u32 kUnlisted = 0xfffffffeu;
// What a listed machine this firmware lacks becomes, written into every pattern itself:
// Prism on an instrument track, no effect on a send, stock's own fallbacks. No pattern
// keeps a number stock would have to correct, and none opens whatever this firmware's
// layout gave the old number. Follow-up: nothing yet tells the user which machine was
// missing (docs/projects.md).
/// What a listed machine this firmware lacks becomes, written into every pattern itself: Prism on an
///     instrument track, no effect on a send, stock's own fallbacks.
const u32 kPrism = 18;
/// Sentinel for a missing send assignment.
const u32 kNoEffect = 0;
/// Nesting a skipped value may use; deeper is refused (stack).
const u32 kDepth = 8;
/// Longer strings match nothing we read.
const u32 kKeyBytes = 64;
/// Byte budget for machine in project companion serialization.
const u32 kMachineBytes = 15;
/// Distinct machine IDs one section may list (tooling/projects.py MACHINE_LIMIT): more than one firmware can
///     number (test_stock_tables), so it reads every companion it writes.
const u32 kMachines = 256;
/// Other owners' sections invalid at once, each awaiting a repeat of its name that replaces it; more refuse
///     the companion.
const u32 kInvalidSections = 4;

/// Old number -> this firmware's number, kUnlisted, or the fallback, for engines (tracks 0-7) and effects
///     (send tracks 14 and 15), which share the pattern field.
u32 engine_map[kNumbers];
/// Lookup by effect for the current layout.
u32 effect_map[kEffectNumbers];

/// Each machine the section lists, by ID, as its last entry gives it.
struct Listed {
    /// Stable lookup key within the owning registry.
    char id[kMachineBytes];
    /// Extent of the active range.
    unsigned char length;
    /// KNumbers when the entry names no number a pattern can hold.
    unsigned short old;
    bool effect, /**< Tracks whether effect applies during project companion serialization. */
        valid; /**< The associated data passed its availability checks. */
};
/// Fixed storage for listed in project companion serialization.
Listed listed[kMachines];
/// Valid listed entries in the adjacent storage.
u32 listed_count;

/// Start streaming bytes from the selected project section.
class Source {
public:
    /// @brief Start streaming bytes from the selected project section.
    /// @param file Live file used by project companion serialization.
    /// @param limit Exclusive upper bound.
    Source(File* file, u32 limit) : file_(file), limit_(limit) {}
    // The next byte, or -1 at the end or past the 64 KiB limit.
    /// @brief Inspect the next character without consuming it.
    /// @return Next byte without advancing, negative at end of input.
    int peek() {
        if (at_ == have_) {
            if (ended_) return -1;
            at_ = 0;
            have_ = file_read(read_chunk, 1, kChunkBytes, file_);
            total_ += have_;
            if (!have_ || total_ > limit_) {
                ended_ = true;
                over_ = total_ > limit_;
                have_ = 0;
                return -1;
            }
        }
        return read_chunk[at_];
    }
    /// @brief Advance to the next input byte, refilling when necessary.
    /// @return Next byte, advancing the input cursor unless already at end.
    int next() {
        const int c = peek();
        if (c >= 0) ++at_;
        return c;
    }
    /// @brief Check for exhaustion of the input.
    /// @return True when `over_`.
    bool over() const { return over_; }

private:
    /// Handle owned by this stream until close.
    File* file_;
    /// Exclusive bound of the permitted range.
    u32 limit_;
    u32 at_ = 0, /**< Current position in the bounded input. */
        have_ = 0, /**< Retained have for project companion serialization. */
        total_ = 0; /**< Number of elements accounted for by this operation. */
    bool ended_ = false, /**< Tracks whether ended applies during project companion serialization. */
        over_ = false; /**< Tracks whether over applies during project companion serialization. */
};

/// @brief Check the digit condition for project companion serialization.
/// @param c Character or code from the current record.
/// @return True when `c >= '0' && c <= '9'`.
bool digit(int c) { return c >= '0' && c <= '9'; }

/// A string's decoded UTF-8: its length, and its first kKeyBytes bytes.
struct Text {
    /// Size of the payload in bytes.
    char bytes[kKeyBytes];
    /// Extent of the active range.
    u32 length;
    /// @brief Compare the next input character with an expected delimiter.
    /// @param s Character range supplied by the caller.
    /// @return False if `n != length` or a subsequent check fails.
    bool is(const char* s) const {
        u32 n = 0;
        while (s[n]) ++n;
        if (n != length) return false;
        for (u32 i = 0; i < n; ++i)
            if (bytes[i] != s[i]) return false;
        return true;
    }
};

/// A JSON number: integer when it has no fraction or exponent; the magnitude saturates.
struct Number {
    bool integer, /**< Tracks whether integer applies during project companion serialization. */
        negative; /**< Tracks whether negative applies during project companion serialization. */
    /// Unsigned portion of the parsed integer.
    u32 magnitude;
};

// A strict JSON (RFC 8259) reader over the stream, building no document tree.
/// Bind a bounded reader before parsing any project record.
class Parser {
public:
    /// @brief Bind a bounded reader before parsing any project record.
    /// @param file Live file used by project companion serialization.
    /// @param limit Exclusive upper bound.
    Parser(File* file, u32 limit) : source_(file, limit) {}

    /// @brief Inspect the next character without consuming it.
    /// @return Next byte without advancing, negative at end of input.
    int peek() {
        for (int c = source_.peek(); c == ' ' || c == '\t' || c == '\n' || c == '\r'; c = source_.peek())
            source_.next();
        return source_.peek();
    }
    /// @brief Check the at number condition for project companion serialization.
    /// @return Whether the next character can begin a signed integer.
    bool at_number() {
        const int c = peek();
        return c == '-' || digit(c);
    }
    // Only whitespace remains, within the limit.
    /// @brief Check that no unparsed value remains.
    /// @return True when `peek() < 0 && !source_.over()`.
    bool end() { return peek() < 0 && !source_.over(); }

    /// @brief Decode a quoted field within the available storage.
    /// @param text Live text used by project companion serialization.
    /// @return Whether the entire quoted value could be parsed.
    bool string(Text& text) {
        text.length = 0;
        return each_code([&](u32 code) { put(text, code); });
    }
    /// @brief A string's code points, each to use in turn: false for malformed JSON.
    /// @param use Whether to apply the selected override.
    /// @return Whether all characters and escape sequences were accepted.
    template <class Use> bool each_code(Use use) {
        if (peek() != '"') return false;
        source_.next();
        for (;;) {
            const int c = source_.next();
            if (c < 0x20) return false;  // a control character, or the end
            if (c == '"') return true;
            u32 code = static_cast<u32>(c);
            if (c == '\\') {
                const int e = source_.next();
                if (e != 'u') {
                    if (!escape(e, code)) return false;
                } else {
                    if (!hex4(code)) return false;
                    // A high half pairs with a low one escaped right after it. Any other
                    // half stays alone, as Python keeps it, and what follows is read anew.
                    while (code >= 0xd800 && code < 0xdc00 && source_.peek() == '\\') {
                        source_.next();
                        const int f = source_.next();
                        if (f != 'u') {
                            use(code);
                            if (!escape(f, code)) return false;
                            break;
                        }
                        u32 low;
                        if (!hex4(low)) return false;
                        if (low >= 0xdc00 && low < 0xe000) {
                            code = 0x10000 + ((code - 0xd800) << 10) + (low - 0xdc00);
                            break;
                        }
                        use(code);
                        code = low;
                    }
                }
            } else if (c >= 0x80) {
                u32 follow, least;
                if (c >= 0xc2 && c <= 0xdf) follow = 1, least = 0x80, code = c & 0x1f;
                else if (c >= 0xe0 && c <= 0xef) follow = 2, least = 0x800, code = c & 0x0f;
                else if (c >= 0xf0 && c <= 0xf4) follow = 3, least = 0x10000, code = c & 0x07;
                else return false;
                while (follow--) {
                    const int d = source_.next();
                    if (d < 0 || (d & 0xc0) != 0x80) return false;
                    code = code << 6 | (d & 0x3f);
                }
                if (code < least || code > 0x10ffff || (code >= 0xd800 && code < 0xe000)) return false;
            }
            use(code);
        }
    }

    /// @brief Assignment in the current firmware layout.
    /// @param n Live number used by project companion serialization.
    /// @return False if `!digit(first)` or a subsequent check fails.
    bool number(Number& n) {
        n.integer = true;
        n.negative = false;
        n.magnitude = 0;
        if (peek() == '-') {
            source_.next();
            n.negative = true;
        }
        const int first = source_.next();
        if (!digit(first)) return false;
        n.magnitude = static_cast<u32>(first - '0');
        if (first != '0') {
            while (digit(source_.peek())) {
                const u32 d = static_cast<u32>(source_.next() - '0');
                n.magnitude = n.magnitude > (0xffffffffu - d) / 10 ? 0xffffffffu : n.magnitude * 10 + d;
            }
        }
        if (source_.peek() == '.') {
            source_.next();
            n.integer = false;
            if (!digit(source_.peek())) return false;
            while (digit(source_.peek())) source_.next();
        }
        if (source_.peek() == 'e' || source_.peek() == 'E') {
            source_.next();
            n.integer = false;
            if (source_.peek() == '+' || source_.peek() == '-') source_.next();
            if (!digit(source_.peek())) return false;
            while (digit(source_.peek())) source_.next();
        }
        return true;
    }

    // An integer member: false only for malformed JSON; `ok` says it is a non-negative
    // integer (Python's `type(n) is int`, booleans excluded; -0 is 0).
    /// @brief Read a nonnegative integer with overflow checking.
    /// @param value Source value in the caller's representation.
    /// @param ok Success indicator propagated to the caller.
    /// @return False if `!number(n)` or a subsequent check fails.
    bool natural(u32& value, bool& ok) {
        ok = false;
        if (!at_number()) return skip();
        Number n;
        if (!number(n)) return false;
        ok = n.integer && (!n.negative || !n.magnitude);
        value = n.magnitude;
        return true;
    }

    // A base64 string, its bytes each to `use` in turn: false only for malformed JSON;
    // `ok` says it is base64 (RFC 4648, padded, no line breaks).
    /// @brief Stream a binary payload without allocating a complete decoded document.
    /// @param use Whether to apply the selected override.
    /// @param ok Success indicator propagated to the caller.
    /// @return Whether the base64 check succeeded.
    template <class Use> bool base64(Use use, bool& ok) {
        u32 bits = 0, count = 0, pad = 0;
        bool good = true, ended = false;
        const bool read = each_code([&](u32 code) {
            if (!good) return;
            u32 digit = 64;
            if (code >= 'A' && code <= 'Z') digit = code - 'A';
            else if (code >= 'a' && code <= 'z') digit = code - 'a' + 26;
            else if (code >= '0' && code <= '9') digit = code - '0' + 52;
            else if (code == '+') digit = 62;
            else if (code == '/') digit = 63;
            else if (code == '=' && count >= 2) digit = 0, ++pad;
            if (digit > 63 || ended || (pad && code != '=')) {
                good = false;
                return;
            }
            bits = bits << 6 | digit;
            if (++count < 4) return;
            for (u32 i = 0; i < 3 - pad; ++i) use(bits >> (16 - 8 * i) & 0xff);
            ended = pad != 0;
            bits = count = 0;
        });
        ok = read && good && !count;
        return read;
    }

    // Any value, checked and discarded.
    /// @brief Consume an unknown JSON value within the nesting limit.
    /// @param depth Current nesting or traversal level.
    /// @return False if `!depth` or a subsequent check fails.
    bool skip(u32 depth = kDepth) {
        const int c = peek();
        if (c == '"') {
            Text text;
            return string(text);
        }
        if (c == '-' || digit(c)) {
            Number n;
            return number(n);
        }
        if (c == 't') return word("true");
        if (c == 'f') return word("false");
        if (c == 'n') return word("null");
        if (!depth) return false;
        if (c == '{') return object([&](const Text&) { return skip(depth - 1); });
        if (c != '[') return false;
        source_.next();
        if (peek() == ']') {
            source_.next();
            return true;
        }
        for (;;) {
            if (!skip(depth - 1)) return false;
            const int s = peek();
            source_.next();
            if (s == ']') return true;
            if (s != ',') return false;
        }
    }

    // An object, calling member(key) with the reader at each member's value, which it
    // must read. A repeated key is read again: each member keeps its last value's state.
    /// @brief An object, calling member(key) with the reader at each member's value, which it must read.
    /// @param member Field being parsed in the current object.
    /// @return False if `!string(key) || peek() != ':'` or a subsequent check fails.
    template <class Member> bool object(Member member) {
        if (peek() != '{') return false;
        source_.next();
        if (peek() == '}') {
            source_.next();
            return true;
        }
        for (;;) {
            Text key;
            if (!string(key) || peek() != ':') return false;
            source_.next();
            if (!member(key)) return false;
            const int s = peek();
            source_.next();
            if (s == '}') return true;
            if (s != ',') return false;
        }
    }

private:
    /// Read-only input to the current transfer.
    Source source_;

    // A backslash escape other than \u.
    /// @brief Decode the character following a JSON escape.
    /// @param e Operand 1 in the stock calling convention.
    /// @param code Firmware event or status code.
    /// @return Whether the escape sequence was complete and valid.
    static bool escape(int e, u32& code) {
        switch (e) {
        case '"': code = '"'; return true;
        case '\\': code = '\\'; return true;
        case '/': code = '/'; return true;
        case 'b': code = 8; return true;
        case 'f': code = 12; return true;
        case 'n': code = 10; return true;
        case 'r': code = 13; return true;
        case 't': code = 9; return true;
        }
        return false;
    }
    /// @brief Check the word condition for project companion serialization.
    /// @param s Character range supplied by the caller.
    /// @return False if `source_.next() != *s++` or a subsequent check fails.
    bool word(const char* s) {
        while (*s)
            if (source_.next() != *s++) return false;
        return true;
    }
    /// @brief Decode a four-digit Unicode escape.
    /// @param code Firmware event or status code.
    /// @return False if `v < 0` or a subsequent check fails.
    bool hex4(u32& code) {
        code = 0;
        for (int i = 0; i < 4; ++i) {
            const int c = source_.next();
            const int v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 :
                          c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
            if (v < 0) return false;
            code = code << 4 | static_cast<u32>(v);
        }
        return true;
    }
    /// @brief Append text to the buffered output.
    /// @param text Live text used by project companion serialization.
    /// @param code Firmware event or status code.
    static void put(Text& text, u32 code) {
        unsigned char utf8[4];
        u32 n = 0;
        if (code < 0x80) {
            utf8[n++] = static_cast<unsigned char>(code);
        } else {
            const u32 follow = code < 0x800 ? 1 : code < 0x10000 ? 2 : 3;
            utf8[n++] = static_cast<unsigned char>((0xff00u >> (follow + 1)) | code >> (6 * follow));
            for (u32 i = follow; i--;) utf8[n++] = static_cast<unsigned char>(0x80 | (code >> (6 * i) & 0x3f));
        }
        for (u32 i = 0; i < n; ++i, ++text.length)
            if (text.length < kKeyBytes) text.bytes[text.length] = static_cast<char>(utf8[i]);
    }
};

/// @brief Check the lower or digit condition for project companion serialization.
/// @param c Character or code from the current record.
/// @return True when `(c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')`.
bool lower_or_digit(char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'); }

/// @brief Compare the fields required for reuse under this profile.
/// @param a,b Character range supplied by the caller.
/// @param count Number of valid elements.
/// @return False if `a[i] != b[i]` or a subsequent check fails.
bool equal(const char* a, const char* b, u32 count) {
    for (u32 i = 0; i < count; ++i)
        if (a[i] != b[i]) return false;
    return true;
}

/// @brief Owner.name (tooling/projects.py SECTION_NAME); bounded: longer names are refused.
/// @param name Read-only text borrowed for this call.
/// @return True for a valid section name with at least two components.
bool section_name(const Text& name) {
    if (name.length > kKeyBytes) return false;
    u32 parts = 0;
    for (u32 i = 0; i < name.length;) {
        if (!lower_or_digit(name.bytes[i])) return false;
        while (i < name.length && (lower_or_digit(name.bytes[i]) || name.bytes[i] == '-')) ++i;
        ++parts;
        if (i < name.length && (name.bytes[i++] != '.' || i == name.length)) return false;
    }
    return parts >= 2;
}

/// @brief A machine ID (tooling/projects.py MACHINE_ID): a lowercase letter, then lowercase letters, digits
///     or _, at most 15 characters.
/// @param name Read-only text borrowed for this call.
/// @return False if `!lower_or_digit(name.bytes[i]) && name.bytes[i] != '_'` or a subsequent check fails.
bool machine_name(const Text& name) {
    if (name.length < 1 || name.length > kMachineBytes || name.bytes[0] < 'a' || name.bytes[0] > 'z') return false;
    for (u32 i = 1; i < name.length; ++i)
        if (!lower_or_digit(name.bytes[i]) && name.bytes[i] != '_') return false;
    return true;
}

/// @brief This firmware's number for the machine, or the fallback when it lacks it (a kit machine left out
///     has number 0) or holds it as the other kind.
/// @param entry Read-only listed borrowed for this call.
/// @return Local machine number or the fallback for a missing machine.
u32 number_here(const Listed& entry) {
    for (const CompanionMachine* m = sdk_companion_machines; m->id; ++m)
        if (equal(entry.id, m->id, entry.length) && !m->id[entry.length] && m->effect == entry.effect &&
            value(m->number))
            return value(m->number);
    return entry.effect ? kNoEffect : kPrism;
}

/// @brief Forget all mappings from the preceding project.
void clear_maps() {
    for (u32 i = 0; i < kNumbers; ++i) engine_map[i] = kUnlisted;
    for (u32 i = 0; i < kEffectNumbers; ++i) effect_map[i] = kUnlisted;
}

// The maps from the listed machines, as tooling/projects.py translation() gives them.
// A number two listed machines claim is trusted for neither: it falls back.
/// @brief Build the translation tables for the selected project.
void fill_maps() {
    // A project may load before startup has built the machine tables: build them first, so
    // this selection's machines keep their numbers.
    sdk_machine_tables();
    clear_maps();
    for (u32 i = 0; i < listed_count; ++i) {
        const Listed& entry = listed[i];
        if (entry.old >= (entry.effect ? kEffectNumbers : kNumbers)) continue;  // no pattern holds such a number registered
        u32& slot = (entry.effect ? effect_map : engine_map)[entry.old];
        slot = slot == kUnlisted ? number_here(entry) : entry.effect ? kNoEffect : kPrism;
    }
}

// The entry for a valid ID, replacing its earlier one: false when the section lists
// more distinct machines than it may.
/// @brief Resolve a recorded identity against installed machine bindings.
/// @param id Read-only text borrowed for this call.
/// @param valid Success indicator propagated to the caller.
/// @param effect Effect assignment in the selected send.
/// @param old Value captured before applying the change.
/// @return False if `listed_count == kMachines` or a subsequent check fails.
bool record(const Text& id, bool valid, bool effect, u32 old) {
    u32 i = 0;
    while (i < listed_count && !(listed[i].length == id.length && equal(listed[i].id, id.bytes, id.length))) ++i;
    if (i == listed_count) {
        if (listed_count == kMachines) return false;
        ++listed_count;
        for (u32 k = 0; k < id.length; ++k) listed[i].id[k] = id.bytes[k];
        listed[i].length = static_cast<unsigned char>(id.length);
    }
    listed[i].valid = valid;
    listed[i].effect = effect;
    listed[i].old = static_cast<unsigned short>(old < kNumbers ? old : kNumbers);
    return true;
}

// One machine of open-xy.machines: false only for malformed JSON. `valid` is cleared
// when the ID is invalid or one too many; the entry records whether it is an engine and
// page, or an effect and page, each an integer.
/// @brief One machine of open-xy.machines: false only for malformed JSON.
/// @param p Live parser used by project companion serialization.
/// @param id Read-only text borrowed for this call.
/// @param valid Success indicator propagated to the caller.
/// @return False if `!p.number(n)` or a subsequent check fails.
bool machine_entry(Parser& p, const Text& id, bool& valid) {
    if (!machine_name(id)) {
        valid = false;
        return p.skip();
    }
    bool engine = false, effect = false, page = false, other = false;
    bool engine_ok = false, effect_ok = false, page_ok = false;
    u32 engine_number = 0, effect_number = 0;
    const bool read = p.peek() != '{' ? p.skip() : p.object([&](const Text& field) {
        const bool is_page = field.is("page"), is_engine = field.is("engine");
        if (!is_page && !is_engine && !field.is("effect")) {
            other = true;
            return p.skip();
        }
        bool& present = is_page ? page : is_engine ? engine : effect;
        bool& ok = is_page ? page_ok : is_engine ? engine_ok : effect_ok;
        present = true;
        ok = false;
        if (!p.at_number()) return p.skip();
        Number n;
        if (!p.number(n)) return false;
        ok = n.integer;
        // A negative number is never a registered one (-0 is 0).
        if (!is_page) (is_engine ? engine_number : effect_number) = n.negative && n.magnitude ? kNumbers : n.magnitude;
        return true;
    });
    if (!read) return false;
    const bool entry = !other && page && page_ok && engine != effect && (engine ? engine_ok : effect_ok);
    if (!record(id, entry, effect, effect ? effect_number : engine_number)) valid = false;
    return true;
}

// open-xy.machines: false only for malformed JSON. `ok` says it is valid, else the
// whole companion is ignored; `applies` that it is version 1 for this firmware's
// profile, the maps then holding its numbers. A newer version is ignored and leaves
// them empty.
/// @brief Open-xy.machines: false only for malformed JSON.
/// @param p Live parser used by project companion serialization.
/// @param applies Borrowed applies for this call.
/// @param ok Success indicator propagated to the caller.
/// @return False if `!p.natural(version, have_version)` or a subsequent check fails.
bool machines_section(Parser& p, bool& applies, bool& ok) {
    bool have_version = false, have_profile = false, same_profile = false, have_machines = false, valid = true;
    u32 version = 0;
    applies = ok = false;
    clear_maps();
    listed_count = 0;
    if (p.peek() != '{') return p.skip();
    const bool read = p.object([&](const Text& key) {
        if (key.is("version")) {
            if (!p.natural(version, have_version)) return false;
            have_version = have_version && version >= 1;
            return true;
        }
        if (key.is("profile")) {
            have_profile = p.peek() == '"';
            if (!have_profile) return p.skip();
            Text profile;
            if (!p.string(profile)) return false;
            same_profile = profile.is("opxy-1.2.1");
            return true;
        }
        if (!key.is("machines")) return p.skip();
        listed_count = 0;
        valid = true;
        have_machines = p.peek() == '{';
        if (!have_machines) return p.skip();
        return p.object([&](const Text& id) { return machine_entry(p, id, valid); });
    });
    if (!read) return false;
    if (!have_version) return true;
    if (version > 1) {  // a newer section: ignored, the rest of the companion used
        ok = true;
        return true;
    }
    for (u32 i = 0; valid && i < listed_count; ++i) valid = listed[i].valid;
    if (!valid || !have_profile || !have_machines) return true;
    ok = true;
    applies = same_profile;
    if (applies) fill_maps();
    return true;
}

// The project binding: false only for malformed JSON.
/// @brief Parse the length and checksum binding for a sidecar section.
/// @param p Live parser used by project companion serialization.
/// @param bytes Extent in bytes.
/// @param crc Running checksum of the serialized payload.
/// @param valid Success indicator propagated to the caller.
/// @return False if `!p.string(text)` or a subsequent check fails.
bool binding_member(Parser& p, u32& bytes, u32& crc, bool& valid) {
    bool have_bytes = false, have_crc = false;
    valid = false;
    if (p.peek() != '{') return p.skip();
    const bool read = p.object([&](const Text& field) {
        if (field.is("bytes")) return p.natural(bytes, have_bytes);
        if (!field.is("crc32")) return p.skip();
        have_crc = p.peek() == '"';
        if (!have_crc) return p.skip();
        Text text;
        if (!p.string(text)) return false;
        have_crc = text.length == 8;
        crc = 0;
        for (u32 i = 0; have_crc && i < 8; ++i) {
            const char c = text.bytes[i];
            have_crc = digit(c) || (c >= 'a' && c <= 'f');
            crc = crc << 4 | static_cast<u32>(digit(c) ? c - '0' : c - 'a' + 10);
        }
        return true;
    });
    valid = have_bytes && have_crc;
    return read;
}

/// @brief Any other owner's section: false only for malformed JSON; ok says it is an object with a positive
///     integer version.
/// @param p Live parser used by project companion serialization.
/// @param ok Success indicator propagated to the caller.
/// @return Whether the section was parsed or safely skipped.
bool other_section(Parser& p, bool& ok) {
    ok = false;
    if (p.peek() != '{') return p.skip();
    bool positive = false;
    u32 version = 0;
    const bool read = p.object([&](const Text& field) {
        if (!field.is("version")) return p.skip();
        return p.natural(version, positive);
    });
    ok = positive && version >= 1;
    return read;
}

/// @brief Open-xy.parts: its players' part's size and CRC-32 (named), and whether it is valid as any other
///     section (a positive version), which is all a reader without parts asks of it.
/// @param p Live parser used by project companion serialization.
/// @param ok Success indicator propagated to the caller.
/// @param bytes Extent in bytes.
/// @param crc Running checksum of the serialized payload.
/// @param named Borrowed named for this call.
/// @return Whether the section was parsed or safely skipped.
bool parts_section(Parser& p, bool& ok, u32& bytes, u32& crc, bool& named) {
    ok = named = false;
    if (p.peek() != '{') return p.skip();
    bool positive = false;
    u32 version = 0;
    const bool read = p.object([&](const Text& field) {
        if (field.is("players")) return binding_member(p, bytes, crc, named);
        if (!field.is("version")) return p.skip();
        return p.natural(version, positive);
    });
    ok = positive && version >= 1;
    named = named && ok && version == 1;
    return read;
}

/// Master settings carried by the companion file.
master_processor::State master_state;
/// Tracks whether master applies applies during project companion serialization.
bool master_applies;
/// Fixed storage for parsed master in project companion serialization.
master_processor::State parsed_master[master_processor::max_processors+1];
/// Tracks whether master values ok applies during project companion serialization.
bool master_values_ok[master_processor::max_processors+1];
/// @brief Handle master defaults during project companion serialization.
void master_defaults() {
    for(u32 i=0;i<=master_processor::max_processors;++i){parsed_master[i]=master_processor::defaults(i);master_values_ok[i]=true;}
    master_state=master_processor::defaults();
}
/// @brief Process the master section within the current companion bounds.
/// @param p Live parser used by project companion serialization.
/// @param valid Success indicator propagated to the caller.
/// @return Whether the section was parsed or safely skipped.
bool master_section(Parser& p,bool& valid) {
    master_applies=false;master_defaults();valid=false;
    if(p.peek()!='{')return p.skip();
    bool version_ok=false,sweep_ok=false,processor_ok=false,available=false,known_eq=false;
    u32 version=0,sweep=512,type=0;
    const bool read=p.object([&](const Text& key){
        if(key.is("version"))return p.natural(version,version_ok);
        if(key.is("sweep"))return p.natural(sweep,sweep_ok);
        if(key.is("parameters")) {
            master_defaults();
            if(p.peek()!='{'){for(u32 i=0;i<=master_processor::max_processors;++i)master_values_ok[i]=false;return p.skip();}
            return p.object([&](const Text& id){
                // Keep bounded candidate values until processor identity is known;
                // JSON field order must not select another processor's parameter map.
                bool matched=false,ok=false;u32 value=0;
                for(u32 t=0;t<=master_processor::processor_count();++t) {
                    u32 count=0;const auto* params=master_processor::parameters(count,t ? t : 1);
                    for(u32 i=0;i<count;++i)if(id.is(params[i].id)) {
                        if(!matched){matched=true;if(!p.natural(value,ok))return false;}
                        if(!ok || value>0x7fffffffu)master_values_ok[t]=false;
                        else parsed_master[t].values[i]=static_cast<i32>(value);
                    }
                }
                return matched ? true : p.skip();
            });
        }
        if(!key.is("processor"))return p.skip();
        processor_ok=false;available=false;known_eq=false;type=0;
        if(p.peek()!='"')return p.skip();
        Text id;if(!p.string(id))return false;
        for(u32 i=1;i<=master_processor::processor_count();++i)if(id.is(master_processor::owner(i))){type=i;available=true;break;}
        known_eq=id.is("eq");processor_ok=true;return true;
    });
    valid=version_ok && version>=1;
    master_applies=valid && processor_ok && ((version==1 && sweep_ok && sweep<=1023) || (version==2 && (!available || master_values_ok[type])));
    if(master_applies) {
        master_state=parsed_master[type];master_state.type=type;
        if(!available && !known_eq)master_state=master_processor::defaults();
        if(version==1 && (available || known_eq))master_state.values[0]=static_cast<i32>(sweep<<21);
    }
    return read;
}

// open-xy.locks (docs/projects.md): false only for malformed JSON; `ok` says it is an
// object with a positive integer version, as any section. Version 1's pool goes byte by
// byte to the step locks service's staged pool; locks_ok says it was read whole. A newer
// version is ignored.
/// Open-xy.locks (docs/projects.md): false only for malformed JSON; ok says it is an object with a positive
///     integer version, as any section.
bool locks_ok;
/// @brief Process the locks section within the current companion bounds.
/// @param p Live parser used by project companion serialization.
/// @param ok Success indicator propagated to the caller.
/// @return Whether the section was parsed or safely skipped.
bool locks_section(Parser& p, bool& ok) {
    ok = locks_ok = false;
    sdk_project_locks_begin();
    if (p.peek() != '{') return p.skip();
    bool version_ok = false, pool_ok = false;
    u32 version = 0;
    const bool read = p.object([&](const Text& key) {
        if (key.is("version")) return p.natural(version, version_ok);
        if (!key.is("pool")) return p.skip();
        sdk_project_locks_begin();
        pool_ok = false;
        if (p.peek() != '"') return p.skip();
        return p.base64([](u32 byte) { sdk_project_locks_byte(byte); }, pool_ok);
    });
    ok = version_ok && version >= 1;
    locks_ok = ok && version == 1 && pool_ok;
    return read;
}

// open-xy.players (docs/projects.md): false only for malformed JSON; `ok` says it is an
// object with a positive integer version, as any section. Version 1's tracks go entry by
// entry to the player_project service's staging (PlayerProject.cpp), which keeps an entry
// whole or not at all; players_ok says the section was read whole. Anything else (a newer
// version, no tracks object) stages nothing.
/// Open-xy.players (docs/projects.md): false only for malformed JSON; ok says it is an object with a
///     positive integer version, as any section.
bool players_ok;
// Its kept object: by track key, by machine ID, each copy's state and words, each
// staged whole or not at all. Absent state or words are none; an entry with neither, invalid.
/// @brief Its kept object: by track key, by machine ID, each copy's state and words, each staged whole or
///     not at all.
/// @param p Live parser used by project companion serialization.
/// @return Whether the section was parsed or safely skipped.
bool kept_object(Parser& p) {
    sdk_project_players_part(1);
    if (p.peek() != '{') return p.skip();
    return p.object([&](const Text& track) {
        const bool known = track.length == 1 && track.bytes[0] >= '0' && track.bytes[0] <= '7';
        if (!known || p.peek() != '{') return p.skip();
        const u32 index = static_cast<u32>(track.bytes[0] - '0');
        return p.object([&](const Text& id) {
            if (p.peek() != '{') return p.skip();
            sdk_project_players_kept(index, id.bytes, machine_name(id) ? id.length : 0);
            bool state_ok = true, words_ok = true;
            const bool entry = p.object([&](const Text& member) {
                const bool state = member.is("state");
                if (!state && !member.is("words")) return p.skip();
                if (state) sdk_project_players_state();
                else sdk_project_players_words();
                bool& member_ok = state ? state_ok : words_ok;
                member_ok = false;
                if (p.peek() != '"') return p.skip();
                return p.base64([](u32 byte) { sdk_project_players_byte(byte); }, member_ok);
            });
            sdk_project_players_end(entry && state_ok && words_ok);
            return entry;
        });
    });
}
/// @brief Process the players section within the current companion bounds.
/// @param p Live parser used by project companion serialization.
/// @param ok Success indicator propagated to the caller.
/// @return Whether the section was parsed or safely skipped.
bool players_section(Parser& p, bool& ok) {
    ok = players_ok = false;
    sdk_project_players_begin();
    if (p.peek() != '{') return p.skip();
    bool version_ok = false, tracks_ok = false;
    u32 version = 0;
    const bool read = p.object([&](const Text& key) {
        if (key.is("version")) return p.natural(version, version_ok);
        if (key.is("kept")) return kept_object(p);
        if (!key.is("tracks")) return p.skip();
        sdk_project_players_part(0);
        tracks_ok = p.peek() == '{';
        if (!tracks_ok) return p.skip();
        return p.object([&](const Text& track) {
            // "0".."7": an instrument track.
            const bool known = track.length == 1 && track.bytes[0] >= '0' && track.bytes[0] <= '7';
            if (!known || p.peek() != '{') return p.skip();
            sdk_project_players_entry(static_cast<u32>(track.bytes[0] - '0'));
            bool state_ok = false;
            const bool entry = p.object([&](const Text& field) {
                if (field.is("player")) {
                    if (p.peek() != '"') {
                        sdk_project_players_id("", 0);
                        return p.skip();
                    }
                    Text id;
                    if (!p.string(id)) return false;
                    sdk_project_players_id(id.bytes, machine_name(id) ? id.length : 0);
                    return true;
                }
                if (!field.is("state")) return p.skip();
                sdk_project_players_state();
                state_ok = false;
                if (p.peek() != '"') return p.skip();
                return p.base64([](u32 byte) { sdk_project_players_byte(byte); }, state_ok);
            });
            sdk_project_players_end(entry && state_ok);
            return entry;
        });
    });
    ok = version_ok && version >= 1;
    players_ok = ok && version == 1 && tracks_ok;
    if (!players_ok) sdk_project_players_begin();
    return read;
}

/// Other owners' sections whose last value so far is invalid, by name (at most kKeyBytes, so held whole).
Text invalid_sections[kInvalidSections];
/// Valid invalid entries in the adjacent storage.
u32 invalid_count;

/// @brief Notes a section's validity under its name: false when too many are invalid at once.
/// @param name Read-only text borrowed for this call.
/// @param ok Success indicator propagated to the caller.
/// @return False if `invalid_count == kInvalidSections` or a subsequent check fails.
bool note_section(const Text& name, bool ok) {
    u32 i = 0;
    while (i < invalid_count && !(invalid_sections[i].length == name.length &&
                                  equal(invalid_sections[i].bytes, name.bytes, name.length)))
        ++i;
    if (ok) {
        if (i < invalid_count) invalid_sections[i] = invalid_sections[--invalid_count];
        return true;
    }
    if (i < invalid_count) return true;
    if (invalid_count == kInvalidSections) return false;
    invalid_sections[invalid_count++] = name;
    return true;
}

// Reads the companion: true when it is valid and its machines section applies to this
// firmware, the maps then filled, with the binding it gives.
// Whether the last sections object holds open-xy.players, and open-xy.parts naming its players'
// part (song@players.oxy) by the part's size and CRC-32.
bool players_listed, /**< Tracks whether players listed applies during project companion serialization. */
    players_parted; /**< Tracks whether players parted applies during project companion serialization. */
u32 part_bytes, /**< Stored size of the separately encoded section. */
    part_crc; /**< Checksum recorded for the separate payload. */
/// @brief Validate the companion document before publishing any project changes.
/// @param file Live file used by project companion serialization.
/// @param bytes Extent in bytes.
/// @param crc Running checksum of the serialized payload.
/// @param applies Borrowed applies for this call.
/// @return False if `!p.string(text)` or a subsequent check fails.
bool read_document(File* file, u32& bytes, u32& crc, bool& applies) {
    Parser p(file, kCompanionLimit);
    bool format = false, version = false, binding = false, sections = false, valid = false;
    applies=false;master_applies=false;master_defaults();
    locks_ok = false;
    players_ok = false;
    clear_maps();
    const bool read = p.object([&](const Text& key) {
        if (key.is("format")) {
            format = p.peek() == '"';
            if (!format) return p.skip();
            Text text;
            if (!p.string(text)) return false;
            format = text.is("open-xy-project");
            return true;
        }
        if (key.is("version")) {
            u32 number = 0;
            if (!p.natural(number, version)) return false;
            version = version && number == 1;  // 0 is invalid; a newer envelope is ignored
            return true;
        }
        if (key.is("project")) return binding_member(p, bytes, crc, binding);
        if (!key.is("sections")) return p.skip();
        // Only the last sections object counts.
        applies = false;
        master_applies=false;master_defaults();
        locks_ok = false;
        players_ok = false;
        players_listed = players_parted = false;
        sdk_project_players_begin();
        valid = true;
        invalid_count = 0;
        clear_maps();
        sections = p.peek() == '{';
        if (!sections) return p.skip();
        bool machines_ok = true;
        const bool members = p.object([&](const Text& name) {
            if (!section_name(name)) {
                valid = false;
                return p.skip();
            }
            if (name.is("open-xy.machines")) return machines_section(p, applies, machines_ok);
            bool ok;
            if (name.is("open-xy.players")) {
                players_listed = true;
                if (!players_section(p, ok)) return false;
                if (!note_section(name, ok)) valid = false;
                return true;
            }
            if (name.is("open-xy.parts")) {
                if (!parts_section(p, ok, part_bytes, part_crc, players_parted)) return false;
                if (!note_section(name, ok)) valid = false;
                return true;
            }
            if (name.is("open-xy.locks")) {
                if (!locks_section(p, ok)) return false;
                if (!note_section(name, ok)) valid = false;
                return true;
            }
            if(name.is("open-xy.master-filter") && master_processor::processor_count()) {
                if(!master_section(p,ok))return false;
                if(!note_section(name,ok))valid=false;
                return true;
            }
            if (!other_section(p, ok)) return false;
            if (!note_section(name, ok)) valid = false;
            return true;
        });
        valid = valid && machines_ok && !invalid_count;
        return members;
    });
    return read && p.end() && format && version && binding && sections && valid && (applies || master_applies);
}

// Reads the players' part (song@players.oxy): true when it is valid, binds the same project and its
// open-xy.players was read whole, which then stages its entries as the companion's would.
/// @brief Read a separately stored section under its recorded length and checksum.
/// @param file Live file used by project companion serialization.
/// @param bytes Extent in bytes.
/// @param crc Running checksum of the serialized payload.
/// @return False if `!p.string(text)` or a subsequent check fails.
bool read_part(File* file, u32 bytes, u32 crc) {
    Parser p(file, kPartLimit);
    bool format = false, version = false, binding = false, sections = false, valid = false;
    u32 part_bytes = 0, part_crc = 0;
    players_ok = false;
    const bool read = p.object([&](const Text& key) {
        if (key.is("format")) {
            format = p.peek() == '"';
            if (!format) return p.skip();
            Text text;
            if (!p.string(text)) return false;
            format = text.is("open-xy-project");
            return true;
        }
        if (key.is("version")) {
            u32 number = 0;
            if (!p.natural(number, version)) return false;
            version = version && number == 1;
            return true;
        }
        if (key.is("project")) return binding_member(p, part_bytes, part_crc, binding);
        if (!key.is("sections")) return p.skip();
        players_ok = false;
        sdk_project_players_begin();
        valid = true;
        sections = p.peek() == '{';
        if (!sections) return p.skip();
        return p.object([&](const Text& name) {
            if (!section_name(name)) {
                valid = false;
                return p.skip();
            }
            bool ok;
            if (name.is("open-xy.players")) return players_section(p, ok);
            if (!other_section(p, ok)) return false;
            valid = valid && ok;
            return true;
        });
    });
    return read && p.end() && format && version && binding && sections && valid && players_ok &&
           part_bytes == bytes && part_crc == crc;
}

// Rewrites every pattern's machine number on the instrument, CV and send tracks
// (docs/abi-1.2.1.md, project companions).
/// @brief Translate saved machine assignments to the current layout.
/// @param project Current project binding, invalidated on project change.
void remap(unsigned char* project) {
    for (u32 track = 0; track < 16; ++track) {
        if (track >= 8 && track < 14 && track != 11) continue;  // the other aux tracks hold no machine number
        const u32* map = track < 14 ? engine_map : effect_map;
        const u32 limit = track < 14 ? kNumbers : kEffectNumbers;
        unsigned char* base = project + 0xd7c + track * 0x53f44;
        u32 patterns = *reinterpret_cast<u32*>(base + 0x53f40);
        if (patterns > 16) patterns = 16;
        for (u32 k = 0; k < patterns; ++k) {
            u32& number = *reinterpret_cast<u32*>(base + k * 0x53f4 + 0x18);
            if (number < limit && map[number] != kUnlisted) number = map[number];
        }
    }
}

// Applies the companion; true when its open-xy.locks section is valid and it matches.
/// @brief Apply validated mappings and saved sections to the active project.
/// @param project Current project binding, invalidated on project change.
/// @param path Storage path valid for this operation.
/// @param event Reuse the project fingerprint for file observers.
/// @return Whether project validation and lock restoration succeeded.
bool apply_companion(void* project, const char* path, opxy::extensions::ProjectFile& event) {
    if (!companion_path(path, read_companion_path)) return false;
    File* file = file_open(read_companion_path, "rb");
    if (!file) return false;  // no companion: the numbers are read as saved
    u32 bytes = 0, crc = 0;
    bool machines_apply=false;
    const bool applies = read_document(file, bytes, crc, machines_apply);
    file_close(file);
    // Saved since by stock or another tool, for other firmware, or invalid: as saved.
    if (!applies) return false;
    event.measured = measure(path, read_chunk, event.bytes, event.crc);
    if (!event.measured || event.bytes != bytes || event.crc != crc)
        return false;
    if(machines_apply)remap(static_cast<unsigned char*>(project));
    if(master_applies)master_processor::loaded_state(static_cast<u32>(reinterpret_cast<opxy::platform::Address>(project)),master_state);
    // Its players in its part: they load only from the part this companion names (its size and
    // CRC-32, as written with it), binding the same project, read whole. Missing, another save's
    // or invalid: the players start fresh, as without a companion.
    if (players_parted && !players_listed) {
        u32 found_bytes = 0, found_crc = 0;
        const bool named = part_path(path, read_part_path) &&
                           measure(read_part_path, read_chunk, found_bytes, found_crc) &&
                           found_bytes == part_bytes && found_crc == part_crc;
        File* part_file = named ? file_open(read_part_path, "rb") : nullptr;
        players_ok = part_file && read_part(part_file, bytes, crc);
        if (part_file) file_close(part_file);
        if (!players_ok) sdk_project_players_begin();
    }
    sdk_project_players_loaded(project, players_ok);
    return locks_ok;
}
}

/// @brief Write the companion for the current stock project.
/// @param project Current project binding, invalidated on project change.
/// @param path Storage path valid for this operation.
/// @return Value of `saved` on completion.
u32 sdk_project_save(void* project, const char* path) {
    notice = nullptr;  // a notice an earlier save left, not shown yet, is that save's
    const u32 saved = save(project, path);
    u32 bytes = 0, crc = 0;
    const bool measured = saved && path && companion_path(path, companion) && measure(path, chunk, bytes, crc);
    if (measured) {
        const bool partable = part_path(path, part, part_project);
        // song@players.xy beside song.xy: its companion's name is song's players' part. When song's
        // part is there (binding song.xy as it is), this project's companion still replaces it, and,
        // in a build with players, the screen says so (song's saves never write over this
        // project's companion: write_part).
        u32 other_bytes = 0, other_crc = 0;
        const bool takes_part = sdk_project_players_size() && parted_project(path, parted_by) &&
                                measure(parted_by, chunk, other_bytes, other_crc) &&
                                is_part(companion, other_bytes, other_crc);
        // At most three writes: kToPart, then kSayUnwritten, each set once.
        for (u32 how = 0, writes = 0; writes < 3; ++writes)
            if (!(how = write_companion(project, bytes, crc, partable, how))) break;
        if (takes_part) notice = kOtherPlayersLost;
    }
    if (saved && path) {
        const opxy::extensions::ProjectFile event{path, true, measured, bytes, crc,
            static_cast<u32>(reinterpret_cast<opxy::platform::Address>(project))};
        sdk_project_observe(&event);
    }
    return saved;
}

/// @brief Present pending companion warnings on the GUI thread.
void sdk_project_notice_frame() {
    const char* text = notice;
    if (!text) return;
    // Stock's popup is showing (its save's "saved", say): this one waits, so neither hides the other.
    if (stock<int()>(OPXY_STOCK(8d5492b0))() && ++notice_wait < kNoticeWait) return;
    notice = nullptr;
    notice_wait = 0;
    // As ExtensionStock.cpp extension_notify; the fourth argument is the seconds as binary32, 2.0.
    stock<void(const char*, u32, u32, u32)>(OPXY_STOCK(8d549168))(text, 1, 0, 0x40000000u);
}

// Stock's deserialize, then the companion's numbers and step locks. The project is the inactive buffer,
// which nothing reads until stock validates it and makes it pending.
/// @brief Stock's deserialize, then the companion's numbers and step locks.
/// @param project Current project binding, invalidated on project change.
/// @param path Storage path valid for this operation.
/// @return Value of `loaded` on completion.
u32 sdk_project_load(void* project, const char* path) {
    // A project may load before startup has built the machine tables; stock's deserialize
    // already asks for this selection's players, so they are built first.
    sdk_machine_tables();
    master_processor::clear_pending();
    sdk_project_locks_begin();
    sdk_project_players_begin();
    const u32 loaded = deserialize(project, path);
    if (loaded && project && path) {
        opxy::extensions::ProjectFile event{path, false, false, 0, 0,
            static_cast<u32>(reinterpret_cast<opxy::platform::Address>(project))};
        sdk_project_locks_loaded(project, apply_companion(project, path, event));
        sdk_project_loaded(path);
        if (sdk_project_observe(nullptr)) {
            if (!event.measured) event.measured = measure(path, read_chunk, event.bytes, event.crc);
            sdk_project_observe(&event);
        }
    }
    return loaded;
}
