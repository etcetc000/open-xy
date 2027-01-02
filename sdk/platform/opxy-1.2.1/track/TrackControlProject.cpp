/// @file

// Track control's data kept with each project (docs/projects.md, open-xy.control):
// what each machine keeps, and which machine holds each aux track it took over
// with the stock role's controls kept aside (AuxTracks.cpp). Part of the
// control service, so only builds with a track control machine link it.
// The companion writer calls sdk_control_kept_write, through startup.cpp, with the
// companion open, at the start of its sections.
//
// Stock loads every project through one call of read(project, path) (8d599b10, from
// 8d58913e in 8d5890b0), which the project companion hooks (ProjectCompanion.cpp);
// after a read that succeeds, it calls sdk_control_kept_load, through startup.cpp, and
// track control machines get back what they kept. A new project reads no file: stock clears the project (8d588114,
// from 8d572f70) or clears it at random (8d588988, from 8d572ff8). Both do nothing
// while a project is loading (the word at 840a0528); otherwise machines then get
// nothing back, as after loading a project without their data.
//
// What a project holds for a machine that can't take it (off, refused, or not in this
// firmware) is held here as the companion has it, and every save of that project writes it.
#include "ProjectFiles.hpp"
#include "ProjectCompanion.hpp"
#include "TrackControl.hpp"
#ifdef OPXY_MULTI_LFO
#include "MultiLfo.hpp"
#endif
#include "../runtime/CodeCache.hpp"

extern "C" opxy::u32 sdk_control_kept_write(void* file) __asm__("sdk_control_kept_write");
extern "C" void sdk_control_kept_load(const char* path) __asm__("sdk_control_kept_load");
/// @brief Clear retained machine assignments before initializing a new project.
/// @return Stock clear result, preserved across extension cleanup.
extern "C" opxy::u32 sdk_project_clear(opxy::u32, opxy::u32, opxy::u32) __asm__("sdk_project_clear");
/// @brief Reset per-key randomization during project initialization.
/// @return Stock clear result, preserved across extension cleanup.
extern "C" opxy::u32 sdk_project_clear_random(opxy::u32, opxy::u32, opxy::u32) __asm__("sdk_project_clear_random");
/// The project a save is writing (ProjectCompanion.cpp).
extern "C" const char* sdk_project_saving;

#ifdef OPXY_PRESET_STORAGE
namespace opxy::detail {
extern u32 controllerDestination;
extern void (*finishProjectRead)(const platform::ControlMachine&);
extern const platform::ControlMachine* deliveredController;
extern u32 deliveredGeneration;
void requestControllerWorkspace(u32, u32);
void cancelControllerWorkspace();
}
#endif

namespace {
/// Local name for `__UINT32_TYPE__` in saved controller words in the companion.
using opxy::u32;
/// @brief Resolve stock for saved controller words in the companion.
/// @param address Profile-specific location of the target.
/// @return Pointer into the storage used for saved controller words in the companion.
using opxy::platform::stock;

/// Stock address for project loading in this firmware profile.
OPXY_STOCK_AT(kProjectLoading, 840a0528);

/// The companion, less Four LFOs' patterns (read_text), which have an allowance of their own.
const u32 kReadBytes = 64 * 1024;
/// What a save writes at most, so that this can read it back.
const u32 kWriteBytes = kReadBytes;
/// One more, to tell a longer file.
char project_text[kReadBytes + 1];
/// One machine's kept bytes, as it saved them or as read back.
unsigned char kept[opxy::control::saved_capacity];
/// Encoding alphabet for companion payloads.
const char kBase64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
/// @brief Whether two IDs are the same.
/// @param a,b Character range supplied by the caller.
/// @return Whether every character is.
bool same(const char* a, const char* b) {
    while (*a && *a == *b) ++a, ++b;
    return *a == *b;
}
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

/// A project's path, at most (ProjectCompanion.cpp).
const u32 kProjectPathBytes = 256;
/// Stock's string: its text inline below a capacity of 16, else in a heap block of its own.
struct ProjectName {
    u32 allocator; ///< Not read here.
    /// Where the text is.
    union {
        char text[16];    ///< Inline.
        char* allocated;  ///< In a block that whoever holds the string frees.
    };
    u32 length;   ///< Characters.
    u32 capacity; ///< Characters it has room for.
};
#if defined(__bfin__)
static_assert(sizeof(ProjectName) == 28, "stock's string");
#endif
/// @brief One of stock's strings about the open project.
/// @param getter The stock routine that fills a string.
/// @param out Receives the text and a zero.
/// @param capacity Bytes in out.
/// @return Characters copied.
u32 stock_text(opxy::platform::Address getter, char* out, u32 capacity) {
    ProjectName name = {};
    stock<void(ProjectName*)>(getter)(&name);
    const char* const text = name.capacity >= 16 ? name.allocated : name.text;
    u32 n = 0;
    for (; n + 1 < capacity && n < name.length && text[n]; ++n) out[n] = text[n];
    out[n] = 0;
    if (name.capacity >= 16) stock<void(void*)>(OPXY_STOCK(8d4d2910))(name.allocated);
    return n;
}

// Which project a companion belongs to: "home" is the path it was saved for, "home-stamp" a number of that file. A
// project opened under another path than its home is a copy when the home still has its file, else it was renamed.
/// Stock's working copy of the open project.
const char kWorkspace[] = "/fat32/projects/workspace.xy";
/// The open project's path, as stock's settings have it (8d4e1980).
char opened[kProjectPathBytes];
/// The path in the companion being read.
char home[kProjectPathBytes];
/// The project whose data the machines have: the one opened or saved last, or an empty text for a new one.
char current[kProjectPathBytes];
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
    static const char autosave[] = "/fat32/autosave/", backups[] = "/backups/";
    u32 i = 0;
    while (autosave[i] && path[i] == autosave[i]) ++i;
    if (!autosave[i]) return true;
    for (; *path; ++path) {
        for (i = 0; backups[i] && path[i] == backups[i];) ++i;
        if (!backups[i]) return true;
    }
    return false;
}
/// @brief Whether a project has its file.
/// @param path The project.
/// @return Whether it opens.
bool project_exists(const char* path) {
    kept_files::File* const file = kept_files::file_open(path, "rb");
    if (file) kept_files::file_close(file);
    return file != nullptr;
}

/// @brief Says which project the machines have the data of.
/// @param path The project, or null for a new one.
void now_current(const char* path) {
    u32 n = 0;
    if (path && !older_version(path))
        for (; path[n] && n + 1 < kProjectPathBytes; ++n) current[n] = path[n];
    current[n] = 0;
}

/// Characters of a machine ID, at most (docs/projects.md).
const u32 kIdBytes = 15;
/// What the project holds for one machine that isn't running: a heap block of its own, its text after it.
struct Held {
    /// The next one, or null.
    Held* next;
    /// The machine's ID.
    char id[kIdBytes + 1];
    /// Not 0: the machine hasn't heard yet that the project is a copy (sdk_control_project_copied).
    u32 copy;
    /// Characters of its value in the companion, quotes included. They need not decode.
    u32 length;
    /// @brief The value.
    /// @return Its first character.
    char* text() { return reinterpret_cast<char*>(this + 1); }
};
// Loads and saves run on the worker, and only they free a block or walk the list. A machine
// that stops does so on the GUI's main task, which only puts its block in front.
/// The project's held values. Of two for one machine, the first counts.
Held* held_values;
/// Stock's application heap: its mutex, then its pool, taken from as SampleCacheStock.cpp does, so a full heap
///     answers null instead of reaching stock's fatal error reporter.
const u32 kHeap = 0x08036aa4;
/// @brief A block for one machine's value, not in the list yet.
/// @param id The machine's ID, at most kIdBytes characters.
/// @param id_length Its length.
/// @param length The value's characters.
/// @return The block, or null when the heap has no room.
Held* new_held(const char* id, u32 id_length, u32 length) {
    if (!opxy::platform::word(kHeap)) return nullptr;
    stock<void(u32, opxy::i32)>(OPXY_STOCK(8c03e6f4))(opxy::platform::word(kHeap), -1);
    void* const block = stock<void*(u32, u32)>(OPXY_STOCK(8c048788))(opxy::platform::word(kHeap + 4), sizeof(Held) + length);
    stock<void(u32, u32, u32, u32)>(OPXY_STOCK(8c03e9c8))(opxy::platform::word(kHeap), 0, 0, 0);
    Held* const h = static_cast<Held*>(block);
    if (!h) return nullptr;
    for (u32 i = 0; i <= kIdBytes; ++i) h->id[i] = i < id_length ? id[i] : 0;
    h->copy = 0;
    h->length = length;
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
    /// @brief Eight lowercase digits.
    /// @param v The number.
    void hex(u32 v) {
        for (u32 i = 8; i--;) byte("0123456789abcdef"[v >> (4 * i) & 15]);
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

/// A small reader for companions any writer made: the span [at, to) of a value.
struct Reader {
    /// Extent of the active range.
    u32 length;
    /// @brief Resolve space for saved controller words in the companion.
    /// @param i Zero-based iteration position.
    /// @return Space in the representation used by saved controller words in the companion.
    u32 space(u32 i) const {
        while (i < length && (project_text[i] == ' ' || project_text[i] == '\n' || project_text[i] == '\r' || project_text[i] == '\t')) ++i;
        return i;
    }
    /// @brief The end of the value at i, or 0 when it is malformed.
    /// @param i Zero-based iteration position.
    /// @return End with an explicit zero fallback.
    u32 end(u32 i) const {
        if (i >= length) return 0;
        if (project_text[i] == '"') {
            for (++i; i < length; ++i) {
                if (project_text[i] == '\\') ++i;
                else if (project_text[i] == '"') return i + 1;
            }
            return 0;
        }
        if (project_text[i] == '{' || project_text[i] == '[') {
            u32 depth = 0;
            for (; i < length; ++i) {
                if (project_text[i] == '"') {
                    const u32 after = end(i);
                    if (!after) return 0;
                    i = after - 1;
                } else if (project_text[i] == '{' || project_text[i] == '[') {
                    ++depth;
                } else if (project_text[i] == '}' || project_text[i] == ']') {
                    if (!--depth) return i + 1;
                }
            }
            return 0;
        }
        while (i < length && project_text[i] != ',' && project_text[i] != '}' && project_text[i] != ']' && project_text[i] != ' ' &&
               project_text[i] != '\n' && project_text[i] != '\r' && project_text[i] != '\t')
            ++i;
        return i;
    }
    /// @brief Check the is condition for saved controller words in the companion.
    /// @param at Current position within the bounded range.
    /// @param to Target position for the transfer.
    /// @param key Key associated with the event.
    /// @return Whether the is check succeeded.
    bool is(u32 at, u32 to, const char* key) const {
        if (to - at < 2 || project_text[at] != '"') return false;
        u32 i = at + 1;
        for (; *key && i < to - 1; ++i, ++key)
            if (project_text[i] != *key) return false;
        return !*key && i == to - 1;
    }
    /// One member of an object: the spans of its key, quotes included, and of its value.
    struct Member {
        /// @var key
        /// Where the key's opening quote is.
        /// @var key_end
        /// The position after its closing quote.
        /// @var at
        /// Where the value starts.
        u32 key, key_end, at, to; /**< Positions in the text. */
    };
    /// @brief The member at i, which moves to the next one, or to object_end after the last.
    /// @param i Position of a key.
    /// @param object_end First byte beyond the object.
    /// @param m The member's spans.
    /// @return False when there is none, or it is malformed.
    bool next(u32& i, u32 object_end, Member& m) const {
        if (i >= object_end || project_text[i] != '"') return false;
        m.key = i;
        m.key_end = end(i);
        const u32 colon = m.key_end ? space(m.key_end) : object_end;
        if (colon >= object_end || project_text[colon] != ':') return false;
        m.at = space(colon + 1);
        m.to = end(m.at);
        if (!m.to || m.to > object_end) return false;
        const u32 comma = space(m.to);
        i = comma < object_end && project_text[comma] == ',' ? space(comma + 1) : object_end;
        return true;
    }
    /// @brief The member key of the object [object, object_end): its value's span.
    /// @param object Borrowed object supplied by the current stock callback.
    /// @param object_end First byte beyond the supplied object.
    /// @param key Key associated with the event.
    /// @param at Current position within the bounded range.
    /// @param to Target position for the transfer.
    /// @return False when the object has no such member before a malformed one.
    bool member(u32 object, u32 object_end, const char* key, u32& at, u32& to) const {
        if (object >= object_end || project_text[object] != '{') return false;
        Member m;
        for (u32 i = space(object + 1); next(i, object_end, m);)
            if (is(m.key, m.key_end, key)) {
                at = m.at;
                to = m.to;
                return true;
            }
        return false;
    }
    /// @brief Assignment in the current firmware layout.
    /// @param at Current position within the bounded range.
    /// @param to Target position for the transfer.
    /// @param v Working value updated in place.
    /// @return False if `at >= to` or a subsequent check fails.
    bool number(u32 at, u32 to, u32& v) const {
        v = 0;
        if (at >= to) return false;
        for (u32 i = at; i < to; ++i) {
            if (project_text[i] < '0' || project_text[i] > '9' || v > 400000000) return false;
            v = v * 10 + static_cast<u32>(project_text[i] - '0');
        }
        return true;
    }
    /// @brief Check the hex condition for saved controller words in the companion.
    /// @param at Current position within the bounded range.
    /// @param to Target position for the transfer.
    /// @param v Working value updated in place.
    /// @return Whether the hex check succeeded.
    bool hex(u32 at, u32 to, u32& v) const {
        v = 0;
        if (to - at != 10 || project_text[at] != '"') return false;
        for (u32 i = at + 1; i < to - 1; ++i) {
            const char c = project_text[i];
            const u32 d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : 16;
            if (d > 15) return false;
            v = v << 4 | d;
        }
        return true;
    }
    /// @brief A base64 string into kept: its byte count, or 0.
    /// @param at Current position within the bounded range.
    /// @param to Target position for the transfer.
    /// @param capacity Upper bound on writable elements.
    /// @return Base64 with an explicit zero fallback.
    u32 base64(u32 at, u32 to, u32 capacity) const {
        if (to - at < 2 || project_text[at] != '"' || (to - at - 2) % 4) return 0;
        u32 count = 0;
        for (u32 i = at + 1; i + 4 <= to - 1; i += 4) {
            u32 v = 0, pad = 0;
            for (u32 j = 0; j < 4; ++j) {
                const char c = project_text[i + j];
                u32 d = 64;
                for (u32 k = 0; k < 64; ++k)
                    if (kBase64[k] == c) d = k;
                if (c == '=' && i + 4 == to - 1 && j >= 2) d = 0, ++pad;
                if (d > 63 || (pad && c != '=')) return 0;
                v = v << 6 | d;
            }
            for (u32 j = 0; j < 3 - pad; ++j) {
                if (count >= capacity) return 0;
                kept[count++] = static_cast<unsigned char>(v >> (16 - 8 * j));
            }
        }
        return count;
    }
};

/// @brief The companion's "open-xy.control" object, when the companion matches the project's bytes.
/// @param r Read-only reader borrowed for this call.
/// @param path The project, read only when its companion has the object.
/// @param at Current position within the bounded range.
/// @param to Target position for the transfer.
/// @return Whether the kept section check succeeded.
bool kept_section(const Reader& r, const char* path, u32& at, u32& to) {
    const u32 root = r.space(0), root_end = r.end(root);
    u32 a, b, c, d, v, bytes, crc, found_bytes, found_crc;
    if (!root_end || !r.member(root, root_end, "format", a, b) || !r.is(a, b, "open-xy-project")) return false;
    if (!r.member(root, root_end, "version", a, b) || !r.number(a, b, v) || v != 1) return false;
    if (!r.member(root, root_end, "project", a, b)) return false;
    if (!r.member(a, b, "bytes", c, d) || !r.number(c, d, bytes)) return false;
    if (!r.member(a, b, "crc32", c, d) || !r.hex(c, d, crc)) return false;
    if (!r.member(root, root_end, "sections", a, b) || !r.member(a, b, "open-xy.control", c, d)) return false;
    if (!r.member(c, d, "version", a, b) || !r.number(a, b, v) || v != 1) return false;
    at = c;
    to = d;
    return kept_files::measure(path, found_bytes, found_crc) && found_bytes == bytes && found_crc == crc;
}

/// Track and pattern indices in decimal: the keys of the "aux" object and of each track's object in it.
const char* const kAuxKeys[opxy::control::all_tracks] = {
    "0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12", "13", "14", "15"};
const u32 kAuxControls = 8, /**< Profile constant for aux controls in saved controller words in the companion. */
    kAuxPatterns = 16; /**< Profile constant for aux patterns in saved controller words in the companion. */
/// @brief Whether machine ID a sorts before b, byte by byte.
/// @param a,b Character range supplied by the caller.
/// @return Whether the before check succeeded.
bool before(const char* a, const char* b) {
    while (*a && *a == *b) ++a, ++b;
    return static_cast<unsigned char>(*a) < static_cast<unsigned char>(*b);
}
/// Indices 0..15 as their keys sort, as strings.
const u32 kKeyOrder[] = {0, 1, 10, 11, 12, 13, 14, 15, 2, 3, 4, 5, 6, 7, 8, 9};

#ifdef OPXY_PRESET_STORAGE
// A loadable machine can start at any time and reuse project_text and kept.
// Decode resident records on the worker, then hand the GUI an owned copy.
// Match engine and exact ID, never a table index that the loader could reuse.
struct DeferredRead {
    const char* name; // Stable resident ID, independent of the loader's row order.
    u32 engine, generation, length, copy;
    alignas(4) unsigned char data[opxy::control::saved_capacity];
};
#define OPXY_COUNT_OWNER(id, length) + 1
#ifdef OPXY_RESIDENT_PRESETS
constexpr u32 kResidentCount = 0 OPXY_RESIDENT_PRESETS(OPXY_COUNT_OWNER);
#else
constexpr u32 kResidentCount = 1;
#endif
#undef OPXY_COUNT_OWNER
DeferredRead pendingRead[kResidentCount];
u32 pendingCount;

/// A ready row can still be waiting for its first GUI callback.
/// @param m Resident machine, even if its AUX track is not selected.
/// @return Retained data for this exact registration until load() returns.
DeferredRead* waitingFor(const opxy::platform::ControlMachine& m) {
    if (!pendingCount || !m.engine() || !m.name || !opxy::platform::residentPrefix(m)) return nullptr;
    for (auto& pending : pendingRead)
        if (pending.engine == m.engine() && same(pending.name, m.name)) return &pending;
    return nullptr;
}
#endif

/// @brief Whether a machine keeps its own data now, so a save asks it.
/// @param m Its row.
/// @return False while it is off or refused, and for one that keeps nothing.
bool keeps(const opxy::platform::ControlMachine& m) { return m.name && m.save && m.ready() == 1; }
/// @brief Whether the machine with an ID keeps its own data now.
/// @param id The ID's characters.
/// @param length How many.
/// @return False as well for one this firmware lacks.
bool running(const char* id, u32 length) {
    for (u32 i = 0; i < sdk_control_machine_count; ++i) {
        const opxy::platform::ControlMachine& m = sdk_control_machines[i];
        u32 n = 0;
        while (m.name && n < length && m.name[n] == id[n]) ++n;
        if (n != length || !m.name || m.name[n]) continue;
#ifdef OPXY_PRESET_STORAGE
        // A decoded record already has its own buffer. Leave damaged data
        // on the ordinary held path, with no second copy for valid data.
        if (const auto* pending = waitingFor(m)) return pending->length != 0;
#endif
        return keeps(m);
    }
    return false;
}
/// @brief Hold one of the companion's values as it is. Damaged base64 is held too, but nothing that could spoil the
///     next companion: another ID, another type, or a string with an escape or a control character.
/// @param m The value's member.
/// @param copy What the machine is to hear.
void hold_value(const Reader::Member& m, u32 copy) {
    const u32 id_length = m.key_end - m.key - 2, length = m.to - m.at;
    if (!id_length || id_length > kIdBytes || project_text[m.at] != '"') return;
    for (u32 i = m.key + 1; i < m.key_end - 1; ++i) {
        const char c = project_text[i];
        if (!((c >= 'a' && c <= 'z') || (i > m.key + 1 && ((c >= '0' && c <= '9') || c == '_')))) return;
    }
    for (u32 i = m.at; i < m.to; ++i)
        if (project_text[i] < ' ' || project_text[i] > '~' || project_text[i] == '\\') return;
    Held* const h = new_held(project_text + m.key + 1, id_length, length);
    if (!h) return;
    h->copy = copy;
    for (u32 i = 0; i < length; ++i) h->text()[i] = project_text[m.at + i];
    hold(h);
}
/// @brief A running machine is about to stop: hold what it keeps now.
/// @param m Its row, whose save still works.
void hold_running(const opxy::platform::ControlMachine& m) {
    if (!keeps(m)) return;
    const u32 room = 4 * ((m.saved_bytes + 2) / 3) + 2 + 3;
    Held* const h = new_held(m.name, length_of(m.name), room);
    if (!h) return;
    // Saved at the end of its text's room, on a word as a save may write words, then encoded from the front: the text
    // never catches up with the bytes.
    char* const text = h->text();
    unsigned char* data = reinterpret_cast<unsigned char*>(text) + room - m.saved_bytes;
    data -= reinterpret_cast<opxy::platform::Address>(data) & 3;
    const u32 count = m.save(data);
    text[0] = '"';
    for (u32 i = 0; i < count && count <= m.saved_bytes; i += 3) encode(data + i, count - i, text + 1 + i / 3 * 4);
    h->length = count <= m.saved_bytes ? 4 * ((count + 2) / 3) + 2 : 2;
    text[h->length - 1] = '"';
    hold(h);
}

/// @brief A machine is there again: it gets what the project held for it, or nothing. On the worker, as loads and saves.
/// @param m Its row, not ready yet, whose reset and load work.
void give_held(const opxy::platform::ControlMachine& m) {
    if (!m.load) return;
    Held* h;
    {
        const opxy::platform::InterruptsMasked masked;  // the GUI's main task may put another in front
        Held** at = &held_values;
        while (*at && !same((*at)->id, m.name)) at = &(*at)->next;
        h = *at;
        if (h) *at = h->next;
    }
    u32 count = 0, copy = 0;
    if (h) {
        copy = h->copy;
        for (u32 i = 0; i < h->length && i < kReadBytes; ++i) project_text[i] = h->text()[i];
        count = Reader{h->length < kReadBytes ? h->length : 0}.base64(0, h->length, m.saved_bytes);
        stock<void(void*)>(OPXY_STOCK(8d4d2910))(h);
    }
    opxy::platform::control_loaded(m);
    given_copy = copy;
    m.load(kept, count);
    given_copy = 0;
}

/// @brief Whether the project being opened is a copy: its companion belongs to another that still has its file.
/// @param r The companion.
/// @param at Where its open-xy.control object starts.
/// @param to The position after it.
/// @param path The project being opened.
/// @return 0, or this copy's number: the same each time the file is opened until it is saved.
u32 copy_of(const Reader& r, u32 at, u32 to, const char* path) {
    u32 a, b, from = 0;
    const u32 n = r.member(at, to, "home", a, b) ? r.base64(a, b, kProjectPathBytes - 1) : 0;
    if (!n) return 0;
    for (u32 i = 0; i < n; ++i) home[i] = static_cast<char>(kept[i]);
    home[n] = 0;
    if (same(path, kWorkspace)) {
        if (!stock_text(OPXY_STOCK(8d4e1980), opened, kProjectPathBytes)) return 0;
        path = opened;
    }
    if (same(path, home) || older_version(path) || !project_exists(home)) return 0;
    if (r.member(at, to, "home-stamp", a, b)) r.hex(a, b, from);
    return name_key(path, from);
}

/// @brief Read the companion without the long text of its open-xy.lfo-copies section, which this
///     reader has no use for and may be larger than all the rest: a string there keeps its first
///     characters.
/// @param file The open companion.
/// @return Characters read into project_text, or kReadBytes + 1 for a companion too long.
u32 read_text(kept_files::File* file) {
    static const char name[] = "\"open-xy.lfo-copies\"";
    const u32 name_length = sizeof name - 1, kept_length = 16;
    char chunk[512];
    u32 length = 0, matched = 0, string = 0;  // string: 1 + characters since its opening quote
    bool inside = false;                      // the section, from its name to the end of its object
    for (u32 count; (count = kept_files::file_read(chunk, 1, sizeof chunk, file)) != 0;)
        for (u32 i = 0; i < count; ++i) {
            const char c = chunk[i];
            if (!inside) {
                matched = c == name[matched] ? matched + 1 : c == name[0] ? 1 : 0;
                inside = matched == name_length;
                if (inside) matched = string = 0;
            } else if (c == '"') {
                string = string ? 0 : 1;
            } else if (string) {
                if (string++ > kept_length) continue;
            } else if (c == '}') {
                inside = false;
            }
            if (length > kReadBytes) return length;
            project_text[length++] = c;
        }
    return length;
}

#ifdef OPXY_PRESET_STORAGE
// Compare only the actual resident payloads written by the ordinary writer.
// Paths, stamps, copy IDs and non-controller sections vary independently.
// The existing save routine serializes file operations on this processor.
struct ControllerDigest {
    u32 count, bytes, hash;
    void append(const char* name, const unsigned char* data, u32 n) {
        if (!count) hash = 2166136261u;
        ++count;
        bytes += n;
        while (*name) hash = (hash ^ static_cast<unsigned char>(*name++)) * 16777619u;
        hash = (hash ^ n) * 16777619u;
        for (u32 i = 0; i < n; ++i) hash = (hash ^ data[i]) * 16777619u;
    }
    bool equals(const ControllerDigest& other) const {
        return count == other.count && bytes == other.bytes && hash == other.hash;
    }
};
ControllerDigest writingController, workspaceController;
u32 saveBufferId, saveGeneration, workspaceBuffer, workspaceGeneration;
bool saveForOpenProject;
void resetControllerWrites() {
    writingController = workspaceController = {};
    saveBufferId = workspaceBuffer = 0;
    saveForOpenProject = false;
    opxy::detail::cancelControllerWorkspace();
}
void startControllerWrite(const char* path) {
    writingController = {};
    saveBufferId = opxy::platform::word(OPXY_STOCK(840a0524));
    saveGeneration = opxy::platform::word(OPXY_STOCK(840a0538));
    if (opxy::platform::word(kProjectLoading)) saveBufferId = 0;
    saveForOpenProject = path && *path && !older_version(path) &&
                         (!*current || same(path, current)) && !same(path, kWorkspace);
}
void cancelRead() {
    resetControllerWrites();
    for (auto& pending : pendingRead) pending.engine = 0;
    pendingCount = 0;
    opxy::detail::finishProjectRead = nullptr;
}

void finishRead(const opxy::platform::ControlMachine& m) {
    if (!opxy::platform::residentPrefix(m) || !m.load || !m.unique || !m.aux) return;
    auto* entry = waitingFor(m);
    if (!entry) return;
    auto& saved = *entry;
    const u32 advances = opxy::platform::word(OPXY_STOCK(840a0538)) - saved.generation;
    const u32 target = opxy::detail::controllerDestination;
    const bool current = !advances || (advances == 1 && target && target == opxy::platform::word(OPXY_STOCK(840a0524)));
    const u32 count = current && saved.length <= m.saved_bytes ? saved.length : 0;
    if (count) {
        opxy::detail::deliveredController = &m;
        opxy::detail::deliveredGeneration = saved.generation;
    }
    opxy::platform::control_loaded(m);
    given_copy = count ? saved.copy : 0;
    m.load(saved.data, count);
    given_copy = 0;
    saved.engine = 0;
    if (!--pendingCount) opxy::detail::finishProjectRead = nullptr;
}
#endif
/// @brief Load kept during saved controller words in the companion.
/// @param path Storage path valid for this operation.
void load_kept(const char* path) {
    sdk_control_forget();
    forget_held();
    sdk_control_stopping = hold_running;
    sdk_control_starting = give_held;
    now_current(!same(path, kWorkspace) ? path : stock_text(OPXY_STOCK(8d4e1980), opened, kProjectPathBytes) ? opened : nullptr);
    home[0] = 0;
    u32 length = 0, at = 0, to = 0;
    bool found = false;
    if (kept_files::companion_path(path)) {
        if (kept_files::File* file = kept_files::file_open(kept_files::companion, "rb")) {
            length = read_text(file);
            kept_files::file_close(file);
        }
        const Reader r = {length <= kReadBytes ? length : 0};
        found = r.length && kept_section(r, path, at, to);
    }
    const Reader r = {found ? length : 0};
    u32 machines_at, machines_to, aux_at, aux_to;
    const bool machines = found && r.member(at, to, "machines", machines_at, machines_to);
    const u32 copy = machines ? copy_of(r, at, to, path) : 0;
    // An older version has the data of the project it is of: saved under another name it goes on as a copy of that one.
    if (older_version(path)) now_current(home);
    // The machines that had not heard when the project was saved.
    u32 unheard_at = 0, unheard_to = 0;
    const bool unheard = machines && !copy && r.member(at, to, "copies", unheard_at, unheard_to);
    const auto copy_for = [&](const char* id) {
        u32 a, b, key = copy;
        if (unheard && r.member(unheard_at, unheard_to, id, a, b) && !r.hex(a, b, key)) key = 0;
        return key;
    };
#ifdef OPXY_PRESET_STORAGE
    cancelRead();
#endif
    for (u32 i = 0; i < sdk_control_machine_count; ++i) {
        const opxy::platform::ControlMachine& m = sdk_control_machines[i];
        if (!m.load) continue;
        if (m.ready() != 1) {
#ifdef OPXY_PRESET_STORAGE
            if (opxy::platform::residentPrefix(m) && m.unique && m.aux && m.engine() &&
                m.saved_bytes <= sizeof(kept) && pendingCount < kResidentCount) {
                auto& saved = pendingRead[pendingCount++];
                saved.name = m.name;
                saved.engine = m.engine();
                saved.generation = opxy::platform::word(OPXY_STOCK(840a0538));
                u32 a, b;
                saved.length = machines && r.member(machines_at, machines_to, m.name, a, b)
                    ? r.base64(a, b, m.saved_bytes) : 0;
                saved.copy = saved.length ? copy_for(m.name) : 0;
                for (u32 j = 0; j < saved.length; ++j) saved.data[j] = kept[j];
                opxy::detail::finishProjectRead = finishRead;
            }
#endif
            continue;
        }
        u32 a, b, count = 0;
        if (machines && r.member(machines_at, machines_to, m.name, a, b)) {
            count = r.base64(a, b, m.saved_bytes);
#ifdef OPXY_PRESET_STORAGE
            if (count && opxy::platform::residentPrefix(m) && m.unique && m.aux) {
                opxy::detail::deliveredController = &m;
                opxy::detail::deliveredGeneration = opxy::platform::word(OPXY_STOCK(840a0538));
            }
#endif
        }
        opxy::platform::control_loaded(m);
        given_copy = count ? copy_for(m.name) : 0;
        m.load(kept, count);
        given_copy = 0;
    }
    Reader::Member m;
    if (machines && project_text[machines_at] == '{')
        for (u32 i = r.space(machines_at + 1); r.next(i, machines_to, m);)
            if (!running(project_text + m.key + 1, m.key_end - m.key - 2)) {
                char id[kIdBytes + 1] = {};
                for (u32 k = 0; k < kIdBytes && m.key + 1 + k < m.key_end - 1; ++k) id[k] = project_text[m.key + 1 + k];
                hold_value(m, copy_for(id));
            }
    // By aux track, each pattern a machine held: base64 of the role's eight
    // controls. Which machine holds a pattern is in the project itself.
    if (sdk_aux.forget) sdk_aux.forget();
    if (!found || !sdk_aux.restore || !r.member(at, to, "aux", aux_at, aux_to)) return;
    for (u32 t = 0; t < opxy::control::all_tracks; ++t) {
        u32 a, b;
        if (!r.member(aux_at, aux_to, kAuxKeys[t], a, b)) continue;
        for (u32 p = 0; p < kAuxPatterns; ++p) {
            u32 e, f;
            if (!r.member(a, b, kAuxKeys[p], e, f) || r.base64(e, f, kAuxControls * 4) != kAuxControls * 4) continue;
            opxy::i32 controls[kAuxControls];
            for (u32 i = 0; i < kAuxControls; ++i)
                controls[i] = static_cast<opxy::i32>(kept[4 * i] | kept[4 * i + 1] << 8 | kept[4 * i + 2] << 16 |
                                                     static_cast<u32>(kept[4 * i + 3]) << 24);
            sdk_aux.restore(t, p, controls);
        }
    }
}

/// @brief The open project is saved under a name of its own while the one it was still has its file, by whichever of
///     stock's ways: it goes on as a copy. The machines hear it now, before they say what they keep.
/// @param path The new project.
void copied_open(const char* path) {
    const u32 key = name_key(path, next_stamp());
    for (Held* h = held_values; h; h = h->next) h->copy = key;
    for (u32 i = 0; i < sdk_control_machine_count; ++i) {
        const opxy::platform::ControlMachine& m = sdk_control_machines[i];
#ifdef OPXY_PRESET_STORAGE
        if (auto* saved = waitingFor(m)) {
            saved->copy = key;
            continue;
        }
#endif
        if (!keeps(m) || !m.load) continue;
        const u32 count = m.save(kept);
        if (!count || count > m.saved_bytes) continue;
        opxy::platform::control_loaded(m);
        given_copy = key;
        m.load(kept, count);
        given_copy = 0;
    }
}

/// @brief After a new project: every machine that keeps data gets nothing back, and every aux track has its
///     stock role.
void forget_kept() {
#ifdef OPXY_MULTI_LFO
    opxy::platform::multi_lfo::clear();
#endif
#ifdef OPXY_PRESET_STORAGE
    cancelRead();
#endif
    sdk_control_forget();
    forget_held();
    now_current(nullptr);
    sdk_control_stopping = hold_running;
    sdk_control_starting = give_held;
    for (u32 i = 0; i < sdk_control_machine_count; ++i) {
        const opxy::platform::ControlMachine& m = sdk_control_machines[i];
        if (!m.load || m.ready() != 1) continue;
        opxy::platform::control_loaded(m);
        m.load(kept, 0);
    }
    if (sdk_aux.forget) sdk_aux.forget();
}
}

// "open-xy.control": by aux track index, the stock role's controls kept aside
// for each pattern a machine holds, by pattern index, and what each track
// control machine keeps, by machine ID, in the canonical form
// (docs/projects.md): keys sorted, two-space indentation. With machines, which
// project this is, and those that have yet to hear it is a copy.
/// @brief What stands before the first machine's entry.
/// @param out The companion.
/// @param held Whether the section has begun.
/// @param path The project this is, or an empty text: then nothing says it.
static void begin_machines(Stream& out, bool held, const char* path) {
    if (!held) out.put("    \"open-xy.control\": {\n");
    u32 listed = 0;
    for (const char* last = nullptr;;) {
        const char* id = nullptr;
        u32 copy = 0;
        for (Held* c = held_values; c; c = c->next)
            if (c->copy && (!last || before(last, c->id)) && (!id || before(c->id, id)))
                id = c->id, copy = c->copy;
#ifdef OPXY_PRESET_STORAGE
        for (const auto& c : pendingRead)
            if (c.engine && c.length && c.copy && (!last || before(last, c.name)) && (!id || before(c.name, id)))
                id = c.name, copy = c.copy;
#endif
        if (!id) break;
        last = id;
        out.put(listed++ ? ",\n        \"" : "      \"copies\": {\n        \"");
        out.put(id);
        out.put("\": \"");
        out.hex(copy);
        out.byte('"');
    }
    if (listed) out.put("\n      },\n");
    if (*path) {
        out.put("      \"home\": \"");
        out.base64(reinterpret_cast<const unsigned char*>(path), length_of(path));
        out.put("\",\n      \"home-stamp\": \"");
        out.hex(next_stamp());
        out.put("\",\n");
    }
    out.put("      \"machines\": {\n        \"");
}
/// @brief Serialize retained auxiliary controls into the project companion.
/// @param file Open stream owned by the caller.
/// @return Value of `held + listed` on completion.
extern "C" u32 sdk_control_kept_write(void* file) {
#ifdef OPXY_PRESET_STORAGE
    startControllerWrite(sdk_project_saving);
#endif
    Stream out(static_cast<kept_files::File*>(file));
    // The working copy, a backup and an autosave are of the project stock's settings name.
    const char* path = sdk_project_saving;
    if (!path || same(path, kWorkspace) || older_version(path)) {
        stock_text(OPXY_STOCK(8d4e1980), opened, kProjectPathBytes);
        path = opened;
    } else {
        if (*current && !same(path, current) && project_exists(current)) copied_open(path);
        now_current(path);
    }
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
    // begin_machines' text: 40 and the ID for a machine that has yet to hear, 10 to close them, and the path.
    u32 first = *path ? 4 * ((length_of(path) + 2) / 3) + 60 : 0;
    for (Held* c = held_values; c; c = c->next) first += c->copy ? 50 + kIdBytes : 0;
#ifdef OPXY_PRESET_STORAGE
    for (const auto& c : pendingRead)
        if (c.engine && c.length && c.copy) first += 50 + kIdBytes;
#endif
    // Machines by ID, as the canonical form sorts keys: what each running one keeps, and what
    // the project holds for the others.
    for (const char* last = nullptr;;) {
        const char* id = nullptr;
        const opxy::platform::ControlMachine* m = nullptr;
        for (u32 i = 0; i < sdk_control_machine_count; ++i) {
            const opxy::platform::ControlMachine& c = sdk_control_machines[i];
            bool active = keeps(c);
#ifdef OPXY_PRESET_STORAGE
            if (const auto* saved = waitingFor(c)) active = saved->length != 0;
#endif
            if (active && (!last || before(last, c.name)) && (!id || before(c.name, id))) m = &c, id = c.name;
        }
        Held* h = nullptr;
        for (Held* c = held_values; c; c = c->next)
            if ((!last || before(last, c->id)) && (!id || before(c->id, id))) h = c, id = c->id;
        if (!id) break;
        last = id;
        // Preserve the incoming payload through saves before first dispatch.
        const unsigned char* data = kept;
#ifdef OPXY_PRESET_STORAGE
        const auto* pending = m ? waitingFor(*m) : nullptr;
        if (pending) data = pending->data;
        const u32 count = h ? 0 : pending ? pending->length : m->save(kept);
#else
        const u32 count = h ? 0 : m->save(kept);
#endif
        if (!h && (!count || count > m->saved_bytes)) continue;
        const u32 length = h ? h->length : 4 * ((count + 2) / 3) + 2;
        // One that would take the companion past what its readers take is not kept,
        // so the rest of the companion still loads.
        if (out.written() + (listed ? 0 : first) + length_of(id) + length + 62 > section_budget()) continue;
#ifdef OPXY_PRESET_STORAGE
        if (!h && m && opxy::platform::residentPrefix(*m))
            writingController.append(id, data, count);
#endif
        if (listed++) out.put(",\n        \"");
        else begin_machines(out, held, path);
        out.put(id);
        out.put("\": ");
        if (h) {
            for (u32 i = 0; i < length; ++i) out.byte(h->text()[i]);
        } else {
            out.byte('"');
            out.base64(data, count);
            out.byte('"');
        }
    }
    if (listed) out.put("\n      },\n");
    if (held || listed) out.put("      \"version\": 1\n    },\n");
    return held + listed;
}

/// @brief From the companion's load hook, after a read that succeeded, before stock makes the project
///     pending.
/// @param path Storage path valid for this operation.
void sdk_control_kept_load(const char* path) { load_kept(path); }

#ifdef OPXY_PRESET_STORAGE
// The writer may retry a companion. Only its final complete attempt counts.
namespace opxy::detail {
void finishControllerSave(const char* path, bool complete) {
    const u32 buffer = saveBufferId;
    saveBufferId = 0;
    if (!complete || !path || !buffer || !writingController.count ||
        platform::word(kProjectLoading) || buffer != platform::word(OPXY_STOCK(840a0524)) ||
        saveGeneration != platform::word(OPXY_STOCK(840a0538))) return;
    if (same(path, kWorkspace)) {
        workspaceController = writingController;
        workspaceBuffer = buffer;
        workspaceGeneration = saveGeneration;
        cancelControllerWorkspace();
    } else if (saveForOpenProject && same(path, current) &&
               (workspaceBuffer != buffer || workspaceGeneration != saveGeneration ||
                !writingController.equals(workspaceController))) {
        requestControllerWorkspace(buffer, saveGeneration);
    }
}
}
#endif

/// @brief The open project's name, from stock's own routine for the project screen (8d4e19d8).
/// @param out Receives the name and a zero.
/// @param capacity Bytes in out.
/// @return Characters copied, 0 while a project loads.
u32 sdk_control_project_name(char* out, u32 capacity) {
    if (!out || !capacity) return 0;
    out[0] = 0;
    if (!opxy::platform::gui_role() || opxy::platform::word(kProjectLoading)) return 0;
    return stock_text(OPXY_STOCK(8d4e19d8), out, capacity);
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
