/// @file

// Track control's data kept with each project (docs/projects.md, open-xy.control):
// what each machine keeps, and which machine holds each aux track it took over
// with the stock role's controls kept aside (AuxTracks.cpp). Part of the
// control service, so only builds with a track control machine link it.
// A save calls sdk_control_kept_write, through startup.cpp, for the members of its part.
//
// Stock loads every project through one call of read(project, path) (8d599b10, from
// 8d58913e in 8d5890b0), which ProjectLoad.cpp hooks. After a read that succeeds, it
// calls sdk_control_kept_load, through startup.cpp, and track control machines get back what
// they kept. A new project reads no file: stock clears the project (8d588114, from
// 8d572f70) or clears it at random (8d588988, from 8d572ff8). Both do nothing while a
// project is loading (the word at 840a0528). Otherwise machines then get nothing back, as
// after loading a project without their data.
//
// What a project holds for a machine that can't take it (off, refused, or not in this
// firmware) is held here, and every save of that project writes it.
#include "../project/ProjectJson.hpp"
#include "../project/ProjectMods.hpp"
#include "../project/ProjectPaths.hpp"
#include "../project/StockString.hpp"
#include "ProjectFiles.hpp"
#include "ProjectCompanion.hpp"
#include "TrackControl.hpp"
#ifdef OPXY_MULTI_LFO
#include "MultiLfo.hpp"
#endif
#include "../runtime/CodeCache.hpp"

/// @brief Write open-xy.control into the companion.
/// @param file The open companion.
/// @return How many entries it has.
extern "C" opxy::u32 sdk_control_kept_write(void* file) __asm__("sdk_control_kept_write");
/// @brief Give the machines what a loaded project holds for them.
/// @param from The document at the section (ProjectJson.hpp), or null for none.
/// @param path The project's path.
/// @return Whether all of it was taken.
extern "C" opxy::u32 sdk_control_kept_load(void* from, const char* path) __asm__("sdk_control_kept_load");
/// The path of the project being saved (ProjectCompanion.cpp).
extern "C" const char* sdk_project_saving;
/// @brief Clear retained machine assignments before initializing a new project.
/// @return Stock clear result, preserved across extension cleanup.
extern "C" opxy::u32 sdk_project_clear(opxy::u32, opxy::u32, opxy::u32) __asm__("sdk_project_clear");
/// @brief Reset per-key randomization during project initialization.
/// @return Stock clear result, preserved across extension cleanup.
extern "C" opxy::u32 sdk_project_clear_random(opxy::u32, opxy::u32, opxy::u32) __asm__("sdk_project_clear_random");

namespace {
/// Local name for `__UINT32_TYPE__` in the control service's saved data.
using opxy::u32;
/// @brief Resolve stock for the control service's saved data.
/// @param address Profile-specific location of the target.
/// @return Pointer to it.
using opxy::platform::stock;
using opxy::platform::ControlMachine;
using opxy::platform::StockString;
using opxy::platform::project_file::Path;
using opxy::platform::project_file::same;
namespace project_file = opxy::platform::project_file;
using opxy::platform::project_json::Parser;
using opxy::platform::project_json::Text;

/// Stock address for project loading in this firmware profile.
OPXY_STOCK_AT(kProjectLoading, 840a0528);

/// One machine's bytes, as it saves them or as read, on a word as a save may write words.
alignas(4) unsigned char kept[opxy::control::saved_capacity];

// Which project a file is of: "home" is the path it was saved for, "home-stamp" a number of that save. A project opened
// under another name is a copy while the one at home still has its file, else it was renamed or moved. The ending is no
// part of the name: a song is the same one as .xy and as .openxy.
/// The project the machines have the data of: the one opened or saved last, or nothing for a new one.
Path current;
/// The home being read or written.
Path home;
/// What sdk_control_project_copied answers.
u32 given_copy;
/// The last stamp.
u32 stamp;
/// @brief A number no other file has.
/// @return Any but the last one.
u32 next_stamp() {
    stamp = (stamp ^ static_cast<u32>(stock<__UINT64_TYPE__(u32, u32)>(OPXY_STOCK(8d5be290))(0, 0))) * 2654435761u + 1;
    return stamp;
}
/// @brief One number of a path and a stamp.
/// @param path The project.
/// @param from The stamp.
/// @return Never 0.
u32 name_key(const char* path, u32 from) {
    u32 v = 2166136261u ^ from;
    while (*path) v = (v ^ static_cast<unsigned char>(*path++)) * 16777619u;
    return v | 1;
}
/// @brief Whether stock keeps a path as an older version of a project: a backup, or an autosave.
/// @param path The project.
/// @return Such a one is never a copy.
bool older_version(const char* path) {
    static const char backups[] = "/backups/";
    if (project_file::startsWith(path, "/fat32/autosave/")) return true;
    while (*path && !project_file::startsWith(path, backups)) ++path;
    return *path != 0;
}
/// @brief Whether a path is the open project's working copy.
/// @param path The path.
/// @return True for ours and for stock's.
bool is_workspace(const char* path) {
    return same(path, project_file::kWorkspace) || same(path, project_file::kStockWorkspace);
}
/// @brief The project a path stands for.
/// @param path The path. The working copy's stands for the open project.
/// @return That project's path.
Path project_at(const char* path) {
    if (!is_workspace(path)) return Path(path);
    StockString open = opxy::platform::openProject();
    const Path project(open.chars());
    open.free();
    return project;
}
/// @brief A project's path without the ending.
/// @param project The project.
/// @return It.
Path name_of(const Path& project) {
    Path name = project;
    if (!name.dropEnding(project_file::kEnding)) name.dropEnding(project_file::kStockEnding);
    return name;
}
/// @brief Whether a project is a copy of another: of another name, while that one still has its file.
/// @param project The project.
/// @param other The other, or nothing.
/// @return True when it is.
bool is_copy_of(const Path& project, const Path& other) {
    const Path name = name_of(other);
    return *name.text() && !same(name_of(project).text(), name.text()) &&
           (project_file::isThere(name, project_file::kEnding) || project_file::isThere(name, project_file::kStockEnding));
}

/// Characters of a mod's ID, at most.
const u32 kIdBytes = project_file::kModIdBytes;
/// What the project holds for one machine: a heap block of its own, its bytes after it. It stays while the machine
/// isn't running.
struct Held {
    /// The next one, or null.
    Held* next;
    /// How many bytes.
    u32 count;
    /// The copy's number the machine has yet to hear, or 0.
    u32 copy;
    /// The machine's ID.
    char id[kIdBytes + 1];
    /// @brief The bytes.
    /// @return Them.
    unsigned char* bytes() { return reinterpret_cast<unsigned char*>(this + 1); }
};
// Loads and saves run on the worker, and only they free a block or walk the list. A machine
// that stops does so on the GUI's main task, which only puts its block in front.
/// The project's held bytes. Of two for one machine, the first counts.
Held* held_values;
/// Stock's application heap: its mutex, then its pool, taken from as SampleCacheStock.cpp does, so a full heap
///     answers null instead of reaching stock's fatal error reporter.
const u32 kHeap = 0x08036aa4;
/// @brief Take a heap block for one machine's bytes, in no list yet.
/// @param id The machine's ID.
/// @param id_length Its characters, at most kIdBytes.
/// @param count Bytes to hold.
/// @return The block, or null when the heap is full.
Held* new_held(const char* id, u32 id_length, u32 count) {
    if (!opxy::platform::word(kHeap)) return nullptr;
    stock<void(u32, opxy::i32)>(OPXY_STOCK(8c03e6f4))(opxy::platform::word(kHeap), -1);
    void* const block = stock<void*(u32, u32)>(OPXY_STOCK(8c048788))(opxy::platform::word(kHeap + 4), sizeof(Held) + count);
    stock<void(u32, u32, u32, u32)>(OPXY_STOCK(8c03e9c8))(opxy::platform::word(kHeap), 0, 0, 0);
    Held* const h = static_cast<Held*>(block);
    if (!h) return nullptr;
    for (u32 i = 0; i <= kIdBytes; ++i) h->id[i] = i < id_length ? id[i] : 0;
    h->count = count;
    h->copy = 0;
    return h;
}
/// @brief Put a finished block in the list.
/// @param h The block.
void hold(Held* h) {
    const opxy::platform::InterruptsMasked masked;
    h->next = held_values;
    held_values = h;
}
/// @brief Another project follows: free what this one held.
void forget_held() {
    Held* h;
    {
        const opxy::platform::InterruptsMasked masked;
        h = held_values;
        held_values = nullptr;
    }
    while (h) {
        Held* const next = h->next;
        stock<void(void*)>(OPXY_STOCK(8d4d2910))(h);
        h = next;
    }
}

/// Track and pattern indices in decimal: the keys of the "aux" object and of each track's object in it.
const char* const kAuxKeys[opxy::control::all_tracks] = {
    "0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12", "13", "14", "15"};
const u32 kAuxControls = 8, /**< The controls of a stock role. */
    kAuxPatterns = 16; /**< Patterns of a track. */
/// Indices 0..15 as their keys sort, as strings.
const u32 kKeyOrder[] = {0, 1, 10, 11, 12, 13, 14, 15, 2, 3, 4, 5, 6, 7, 8, 9};
/// @brief The index a key names.
/// @param key The key.
/// @return It, or all_tracks for no index.
u32 index_of(const Text& key) {
    u32 i = 0;
    while (i < opxy::control::all_tracks && !key.is(kAuxKeys[i])) ++i;
    return i;
}
/// @brief Whether an ID sorts before another.
/// @param a,b The IDs.
/// @return True when a does.
bool before(const char* a, const char* b) {
    while (*a && *a == *b) ++a, ++b;
    return static_cast<unsigned char>(*a) < static_cast<unsigned char>(*b);
}
/// @brief Whether a machine is running and keeps bytes with a project.
/// @param m The machine.
/// @return True when it does.
bool keeps(const ControlMachine& m) { return m.name && m.save && m.ready() == 1; }

/// @brief A machine that is being switched off: hold what it keeps, on the GUI's main task.
/// @param m The machine, still running.
void hold_running(const ControlMachine& m) {
    if (!keeps(m)) return;
    Held* const h = new_held(m.name, project_file::lengthOf(m.name), m.saved_bytes);
    if (!h) return;
    const u32 count = m.save(h->bytes());
    h->count = count <= m.saved_bytes ? count : 0;
    hold(h);
}
/// @brief Take what the project holds for a machine out of the list.
/// @param id The machine's ID.
/// @return It, for the caller to free, or null.
Held* take_held(const char* id) {
    const opxy::platform::InterruptsMasked masked;  // the GUI's main task may put another in front
    Held** at = &held_values;
    while (*at && !same((*at)->id, id)) at = &(*at)->next;
    Held* const h = *at;
    if (h) *at = h->next;
    return h;
}
/// @brief Give a machine its bytes back, as the project has them.
/// @param m The machine.
/// @param data The bytes.
/// @param count How many.
/// @param copy The number of the copy the project is and the machine has yet to hear, or 0.
void give(const ControlMachine& m, const unsigned char* data, u32 count, u32 copy) {
    opxy::platform::control_loaded(m);
    given_copy = count ? copy : 0;
    m.load(data, count);
    given_copy = 0;
}
/// @brief A machine starts: give it what the project holds for it, or nothing.
/// @param m The machine.
void give_held(const ControlMachine& m) {
    if (!m.load) return;
    Held* const h = take_held(m.name);
    if (h) give(m, h->bytes(), h->count <= m.saved_bytes ? h->count : 0, h->copy);
    else give(m, kept, 0, 0);
    if (h) stock<void(void*)>(OPXY_STOCK(8d4d2910))(h);
}

/// @brief Read bytes into `kept`.
/// @param p The document, at them.
/// @param count Receives how many, 0 for none or more than there is room for.
/// @return False for malformed JSON.
bool read_bytes(Parser& p, u32& count) {
    u32 n = 0;
    bool ok = false;
    const bool read = p.peek() == '"' ? p.base64([&](u32 byte) {
        if (n < sizeof kept) kept[n] = static_cast<unsigned char>(byte);
        ++n;
    }, ok) : p.skip();
    count = ok && n <= sizeof kept ? n : 0;
    return read;
}
/// @brief Read and hold what each machine keeps.
/// @param p The document, at "machines".
/// @param whole Cleared when one's bytes can't be held.
/// @return False for malformed JSON.
bool read_machines(Parser& p, bool& whole) {
    return p.object([&](const Text& id) {
        u32 count = 0;
        if (!read_bytes(p, count)) return false;
        Held* const h = count && project_file::isModId(id.bytes, id.length)
                            ? new_held(id.bytes, id.length, count) : nullptr;
        if (!h) {
            whole = false;
            return true;
        }
        for (u32 i = 0; i < count; ++i) h->bytes()[i] = kept[i];
        if (Held* const told = take_held(h->id)) {
            h->copy = told->copy;
            stock<void(void*)>(OPXY_STOCK(8d4d2910))(told);
        }
        hold(h);
        return true;
    });
}
/// @brief Read a string of hexadecimal digits.
/// @param p The document, at it.
/// @param value Receives its value, 0 for anything else.
/// @return False for malformed JSON.
bool read_hex(Parser& p, u32& value) {
    Text text = {};
    value = 0;
    if (p.peek() != '"') return p.skip();
    if (!p.string(text)) return false;
    for (u32 i = 0; i < text.length; ++i) {
        const char c = i < 8 ? text.bytes[i] : 0;
        const bool digit = opxy::platform::project_json::isDigit(c);
        if (!digit && (c < 'a' || c > 'f')) {
            value = 0;
            return true;
        }
        value = value << 4 | static_cast<u32>(digit ? c - '0' : c - 'a' + 10);
    }
    return true;
}
/// @brief Read which machines have yet to hear that the project is a copy. Before "machines", each gets an empty block,
///     which its bytes then replace.
/// @param p The document, at "copies".
/// @return False for malformed JSON.
bool read_copies(Parser& p) {
    return p.object([&](const Text& id) {
        u32 copy = 0;
        if (!read_hex(p, copy)) return false;
        if (!project_file::isModId(id.bytes, id.length)) return true;
        Held* h = take_held(id.bytes);
        if (!h) h = new_held(id.bytes, id.length, 0);
        if (h) {
            h->copy = copy;
            hold(h);
        }
        return true;
    });
}
/// @brief Find out whether the project being opened is a copy, and note for whom the machines work from now on.
/// @param path Its path. Its home has been read.
/// @param saved Its home's stamp.
void find_copy(const char* path, u32 saved) {
    const Path project = project_at(path);
    const bool older = older_version(path) || older_version(project.text());
    if (!older && is_copy_of(project, home)) {
        const u32 copy = name_key(project.text(), saved);
        for (Held* h = held_values; h; h = h->next) h->copy = copy;
    }
    // An older version has the data of the project it is of: saved under another name it goes on as a copy of that one.
    current = older ? home : project;
}
/// @brief Read the controls kept aside, by aux track and by pattern. Which machine holds a pattern is in the project
///     itself.
/// @param p The document, at "aux".
/// @param whole Cleared when some aren't taken.
/// @return False for malformed JSON.
bool read_aux(Parser& p, bool& whole) {
    return p.object([&](const Text& track_key) {
        const u32 track = index_of(track_key);
        if (track == opxy::control::all_tracks || p.peek() != '{') {
            whole = false;
            return p.skip();
        }
        return p.object([&](const Text& pattern_key) {
            const u32 pattern = index_of(pattern_key);
            u32 count = 0;
            if (!read_bytes(p, count)) return false;
            if (pattern >= kAuxPatterns || count != kAuxControls * 4) {
                whole = false;
                return true;
            }
            opxy::i32 controls[kAuxControls];
            for (u32 i = 0; i < kAuxControls; ++i)
                controls[i] = static_cast<opxy::i32>(kept[4 * i] | kept[4 * i + 1] << 8 | kept[4 * i + 2] << 16 |
                                                     static_cast<u32>(kept[4 * i + 3]) << 24);
            sdk_aux.restore(track, pattern, controls);
            return true;
        });
    });
}

/// @brief Drop what the last project holds, before the next one's comes.
void forget_project() {
    sdk_control_forget();
    forget_held();
    sdk_control_stopping = hold_running;
    sdk_control_starting = give_held;
    if (sdk_aux.forget) sdk_aux.forget();
}
/// @brief Give each running machine what the project holds for it, or nothing.
/// @return Whether each could take it.
bool give_all() {
    bool whole = true;
    for (u32 i = 0; i < sdk_control_machine_count; ++i) {
        const ControlMachine& m = sdk_control_machines[i];
        if (!m.load || m.ready() != 1) continue;
        for (const Held* h = held_values; h; h = h->next)
            if (!before(h->id, m.name) && !before(m.name, h->id) && h->count > m.saved_bytes) whole = false;
        give_held(m);
    }
    return whole;
}
/// @brief A new project: nothing is kept.
void forget_kept() {
#ifdef OPXY_MULTI_LFO
    opxy::platform::multi_lfo::clear();
#endif
    forget_project();
    current = {};
    give_all();
}

/// @brief The open project is saved under a name of its own while the one it was still has its file, by whichever of
///     stock's ways: it goes on as a copy. The machines hear it now, before they say what they keep.
/// @param path The new project.
void copied_open(const char* path) {
    const u32 key = name_key(path, next_stamp());
    for (Held* h = held_values; h; h = h->next) h->copy = key;
    for (u32 i = 0; i < sdk_control_machine_count; ++i) {
        const ControlMachine& m = sdk_control_machines[i];
        if (!keeps(m) || !m.load) continue;
        const u32 count = m.save(kept);
        if (count && count <= m.saved_bytes) give(m, kept, count, key);
    }
}
/// @brief Find the home of the project being saved.
/// @param path The path it is saved to.
void find_home(const char* path) {
    // The working copy and an autosave are of the project the machines work for.
    const bool automatic = is_workspace(path) || older_version(path);
    if (automatic && *current.text()) {
        home = current;
        return;
    }
    home = project_at(automatic ? project_file::kWorkspace : path);
    if (automatic) return;
    if (is_copy_of(home, current)) copied_open(home.text());
    current = home;
}
/// @brief Whether a machine keeps anything with the project.
/// @return True when "machines" will have an entry.
bool keeps_any() {
    for (const Held* h = held_values; h; h = h->next)
        if (h->count) return true;
    for (u32 i = 0; i < sdk_control_machine_count; ++i) {
        const ControlMachine& m = sdk_control_machines[i];
        const u32 count = keeps(m) ? m.save(kept) : 0;
        if (count && count <= m.saved_bytes) return true;
    }
    return false;
}
/// @brief The next machine, by ID, that has yet to hear of a copy.
/// @param last The one before it, or null.
/// @return What the project holds for it, or null.
const Held* next_unheard(const Held* last) {
    const Held* next = nullptr;
    for (const Held* h = held_values; h; h = h->next)
        if (h->copy && h->count && (!last || before(last->id, h->id)) && (!next || before(h->id, next->id))) next = h;
    return next;
}

/// What a companion takes at most, but for the LFOs' extra pattern rows.
const u32 kWriteBytes = 64 * 1024;
/// Encoding alphabet for companion payloads.
const char kBase64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
/// @brief One to three bytes as base64.
/// @param data Storage valid for the current call.
/// @param n Bytes left, at least one.
/// @param to Its four characters; may start at data or before it.
void encode(const unsigned char* data, u32 n, char* to) {
    const u32 v = data[0] << 16 | (n > 1 ? data[1] << 8 : 0) | (n > 2 ? data[2] : 0);
    to[0] = kBase64[v >> 18];
    to[1] = kBase64[v >> 12 & 63];
    to[2] = n > 1 ? kBase64[v >> 6 & 63] : '=';
    to[3] = n > 2 ? kBase64[v & 63] : '=';
}

/// Writes through a small buffer straight to the open companion.
class Stream {
public:
    /// @brief Bounded sequential access to a serialized section.
    /// @param file Live file used by saved controller words in the companion.
    explicit Stream(kept_files::File* file) : file(file) {}
    /// @brief Release the scoped resources acquired on entry to saved controller words in the companion.
    ~Stream() { flush(); }
    /// @brief Put the current record for saved controller words in the companion.
    /// @param s Character range supplied by the caller.
    void put(const char* s) { while (*s) byte(*s++); }
    /// @brief Handle byte during saved controller words in the companion.
    /// @param c Character or code from the current record.
    void byte(char c) {
        if (count == sizeof buffer) flush();
        buffer[count++] = c;
        ++total;
    }
    /// @brief Amount emitted before the current operation.
    /// @return Written in the representation used by saved controller words in the companion.
    u32 written() const { return total; }
    /// @brief Write a number as eight hexadecimal digits.
    /// @param value The number.
    void hex(u32 value) {
        for (u32 shift = 32; shift; shift -= 4) byte("0123456789abcdef"[value >> (shift - 4) & 15]);
    }
    /// @brief Handle base64 during saved controller words in the companion.
    /// @param data Storage valid for the current call.
    /// @param bytes Extent in bytes.
    void base64(const unsigned char* data, u32 bytes) {
        for (u32 i = 0; i < bytes; i += 3) {
            char four[4];
            encode(data + i, bytes - i, four);
            for (char c : four) byte(c);
        }
    }
private:
    /// @brief Flush the current record for saved controller words in the companion.
    void flush() {
        if (count) kept_files::file_write(buffer, count, 1, file);
        count = 0;
    }
    /// Handle owned by this stream until close.
    kept_files::File* file;
    /// Borrowed storage bounded by the supplied length.
    char buffer[256];
    u32 count = 0, /**< Number of elements accounted for by this operation. */
        total = 0; /**< Number of elements accounted for by this operation. */
};

// What this section may take, so the whole companion stays within what its readers
// use (kWriteBytes): less its envelope and this section's end (kFixedBytes) and the
// open-xy.machines section after it, at most kEntryBytes for each machine listed,
// and the open-xy.locks section the companion writer has sized (sdk_companion_reserved).
/// @brief Resolve section budget for saved controller words in the companion.
/// @return Section budget in the representation used by saved controller words in the companion.
u32 section_budget() {
    const u32 kFixedBytes = 1024, kEntryBytes = 128;
    u32 machines = 0;
    for (const opxy::platform::CompanionMachine* m = sdk_companion_machines; m->id; ++m) ++machines;
    // And what open-xy.locks, written after this section, takes (ProjectCompanion.cpp).
    const u32 rest = kFixedBytes + kEntryBytes * machines + sdk_companion_reserved;
    return rest < kWriteBytes ? kWriteBytes - rest : 0;
}
/// @brief Recover the length from the supplied record.
/// @param s Character range supplied by the caller.
/// @return Extent available to the caller for saved controller words in the companion.
u32 length_of(const char* s) {
    u32 n = 0;
    while (s[n]) ++n;
    return n;
}

}

/// @brief Write which project this is, and the machines that have yet to hear that it is a copy.
/// @param out The companion.
static void write_home(Stream& out) {
    u32 listed = 0;
    for (const Held* h = nullptr; (h = next_unheard(h)) != nullptr;) {
        out.put(listed++ ? ",\n        \"" : "      \"copies\": {\n        \"");
        out.put(h->id);
        out.put("\": \"");
        out.hex(h->copy);
        out.byte('"');
    }
    if (listed) out.put("\n      },\n");
    if (!*home.text()) return;
    out.put("      \"home\": \"");
    out.base64(reinterpret_cast<const unsigned char*>(home.text()), length_of(home.text()));
    out.put("\",\n      \"home-stamp\": \"");
    out.hex(next_stamp());
    out.put("\",\n");
}
u32 sdk_control_kept_write(void* file) {
    Stream out(static_cast<kept_files::File*>(file));
    find_home(sdk_project_saving);
    u32 held = 0, listed = 0;
    for (u32 t : kKeyOrder) {
        u32 patterns = 0;
        for (u32 p : kKeyOrder) {
            const opxy::i32* controls = sdk_aux.kept ? sdk_aux.kept(t, p) : nullptr;
            if (!controls) continue;
            if (!patterns++) {
                out.put(held++ ? "\n        },\n        \"" : "    \"open-xy.control\": {\n      \"aux\": {\n        \"");
                out.put(kAuxKeys[t]);
                out.put("\": {\n          \"");
            } else {
                out.put(",\n          \"");
            }
            out.put(kAuxKeys[p]);
            out.put("\": \"");
            for (u32 i = 0; i < kAuxControls; ++i)
                for (u32 b = 0; b < 4; ++b)
                    kept[4 * i + b] = static_cast<unsigned char>(static_cast<u32>(controls[i]) >> (8 * b));
            out.base64(kept, kAuxControls * 4);
            out.byte('"');
        }
    }
    if (held) out.put("\n        }\n      },\n");
    if (keeps_any()) {
        if (!held) out.put("    \"open-xy.control\": {\n");
        ++held;
        write_home(out);
    }
    // Machines by ID, as the canonical form sorts keys: what each running one keeps, and what
    // the project holds for the others.
    for (const char* last = nullptr;;) {
        const char* id = nullptr;
        const opxy::platform::ControlMachine* m = nullptr;
        for (u32 i = 0; i < sdk_control_machine_count; ++i) {
            const opxy::platform::ControlMachine& c = sdk_control_machines[i];
            if (keeps(c) && (!last || before(last, c.name)) && (!id || before(c.name, id))) m = &c, id = c.name;
        }
        Held* h = nullptr;
        for (Held* c = held_values; c; c = c->next)
            if ((!last || before(last, c->id)) && (!id || before(c->id, id))) h = c, id = c->id;
        if (!id) break;
        last = id;
        const u32 count = h ? h->count : m->save(kept);
        if (!count || (!h && count > m->saved_bytes)) continue;
        const u32 length = 4 * ((count + 2) / 3) + 2;
        // One that would take the companion past what its readers take is not kept,
        // so the rest of the companion still loads.
        if (out.written() + length_of(id) + length + 62 > section_budget()) continue;
        out.put(listed++ ? ",\n        \"" : "      \"machines\": {\n        \"");
        out.put(id);
        out.put("\": ");
        out.byte('"');
        out.base64(h ? h->bytes() : kept, count);
        out.byte('"');
    }
    if (listed) out.put("\n      },\n");
    if (held || listed) out.put("      \"version\": 1\n    },\n");
    return held + listed;
}

u32 sdk_control_kept_load(void* from, const char* path) {
    forget_project();
    home = {};
    u32 saved = 0;
    bool whole = true;
    if (from) {
        Parser& p = *static_cast<Parser*>(from);
        const bool read = p.object([&](const Text& key) {
            const bool object = p.peek() == '{';
            if (key.is("machines") && object) return read_machines(p, whole);
            if (key.is("aux") && object && sdk_aux.restore) return read_aux(p, whole);
            if (key.is("copies") && object) return read_copies(p);
            if (key.is("home-stamp")) return read_hex(p, saved);
            if (key.is("home")) {
                u32 count = 0;
                if (!read_bytes(p, count)) return false;
                kept[count < Path::kRoom ? count : 0] = 0;
                home = Path(reinterpret_cast<const char*>(kept));
                return true;
            }
            // A newer version's, or aux tracks in a build without them.
            if (!key.is("version")) whole = false;
            return p.skip();
        });
        whole = whole && read;
    }
    find_copy(path, saved);
    const bool given = give_all();
    return whole && given;
}

/// @brief The open project's name, from stock's own routine for the project screen (8d4e19d8).
/// @param out Receives the name and a zero.
/// @param capacity Bytes in out.
/// @return Characters copied, 0 while a project loads.
u32 sdk_control_project_name(char* out, u32 capacity) {
    if (!out || !capacity) return 0;
    out[0] = 0;
    if (!opxy::platform::gui_role() || opxy::platform::word(kProjectLoading)) return 0;
    StockString name = {};
    stock<void(StockString*)>(OPXY_STOCK(8d4e19d8))(&name);
    const char* const text = name.chars();
    u32 n = 0;
    for (; n + 1 < capacity && n < name.length && text[n]; ++n) out[n] = text[n];
    out[n] = 0;
    name.free();
    return n;
}

/// @brief Whether the project a machine is being given its data for is a copy of another one.
/// @return 0 outside a machine's load and for a project that is no copy, else a number that is this copy's.
u32 sdk_control_project_copied() { return given_copy; }

/// @brief Clear retained machine assignments before initializing a new project.
/// @param a Left operand.
/// @param b Right operand.
/// @param c Character or code from the current record.
/// @return Stock clear result, preserved across extension cleanup.
u32 sdk_project_clear(u32 a, u32 b, u32 c) {
    const bool cleared = !opxy::platform::word(kProjectLoading);
    const u32 result = stock<u32(u32, u32, u32)>(OPXY_STOCK(8d588114))(a, b, c);
    if (cleared) forget_kept();
    return result;
}

/// @brief Reset per-key randomization during project initialization.
/// @param a Left operand.
/// @param b Right operand.
/// @param c Character or code from the current record.
/// @return Stock clear result, preserved across extension cleanup.
u32 sdk_project_clear_random(u32 a, u32 b, u32 c) {
    const bool cleared = !opxy::platform::word(kProjectLoading);
    const u32 result = stock<u32(u32, u32, u32)>(OPXY_STOCK(8d588988))(a, b, c);
    if (cleared) forget_kept();
    return result;
}
