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
#include "ProjectFiles.hpp"
#include "ProjectCompanion.hpp"
#include "TrackControl.hpp"

extern "C" opxy::u32 sdk_control_kept_write(void* file) __asm__("sdk_control_kept_write");
extern "C" void sdk_control_kept_load(const char* path) __asm__("sdk_control_kept_load");
/// @brief Clear retained machine assignments before initializing a new project.
/// @return Stock clear result, preserved across extension cleanup.
extern "C" opxy::u32 sdk_project_clear(opxy::u32, opxy::u32, opxy::u32) __asm__("sdk_project_clear");
/// @brief Reset per-key randomization during project initialization.
/// @return Stock clear result, preserved across extension cleanup.
extern "C" opxy::u32 sdk_project_clear_random(opxy::u32, opxy::u32, opxy::u32) __asm__("sdk_project_clear_random");

namespace {
/// Local name for `__UINT32_TYPE__` in saved controller words in the companion.
using opxy::u32;
/// @brief Resolve stock for saved controller words in the companion.
/// @param address Profile-specific location of the target.
/// @return Pointer into the storage used for saved controller words in the companion.
using opxy::platform::stock;

/// Stock address for project loading in this firmware profile.
OPXY_STOCK_AT(kProjectLoading, 840a0528);

/// The whole companion, as large as the companion's own reader takes (kCompanionLimit).
const u32 kReadBytes = 64 * 1024;
/// One more, to tell a longer file.
char project_text[kReadBytes + 1];
/// One machine's kept bytes, as it saved them or as read back.
unsigned char kept[opxy::control::saved_capacity];
/// Encoding alphabet for companion payloads.
const char kBase64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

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
            const u32 n = bytes - i, v = data[i] << 16 | (n > 1 ? data[i + 1] << 8 : 0) | (n > 2 ? data[i + 2] : 0);
            byte(kBase64[v >> 18]);
            byte(kBase64[v >> 12 & 63]);
            byte(n > 1 ? kBase64[v >> 6 & 63] : '=');
            byte(n > 2 ? kBase64[v & 63] : '=');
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
// take (kReadBytes): less its envelope and this section's end (kFixedBytes) and the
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
    return rest < kReadBytes ? kReadBytes - rest : 0;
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
    /// @brief The member key of the object [object, object_end): its value's span.
    /// @param object Borrowed object supplied by the current stock callback.
    /// @param object_end First byte beyond the supplied object.
    /// @param key Key associated with the event.
    /// @param at Current position within the bounded range.
    /// @param to Target position for the transfer.
    /// @return False if `colon >= object_end || project_text[colon] != ':'` or a subsequent check fails.
    bool member(u32 object, u32 object_end, const char* key, u32& at, u32& to) const {
        if (object >= object_end || project_text[object] != '{') return false;
        for (u32 i = space(object + 1); i < object_end && project_text[i] == '"';) {
            const u32 key_end = end(i);
            const u32 colon = key_end ? space(key_end) : object_end;
            if (colon >= object_end || project_text[colon] != ':') return false;
            const u32 value = space(colon + 1), value_end = end(value);
            if (!value_end || value_end > object_end) return false;
            if (is(i, key_end, key)) {
                at = value;
                to = value_end;
                return true;
            }
            const u32 next = space(value_end);
            if (next >= object_end || project_text[next] != ',') return false;
            i = space(next + 1);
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
/// @param bytes Extent in bytes.
/// @param crc Running checksum of the serialized payload.
/// @param at Current position within the bounded range.
/// @param to Target position for the transfer.
/// @return Whether the kept section check succeeded.
bool kept_section(const Reader& r, u32 bytes, u32 crc, u32& at, u32& to) {
    const u32 root = r.space(0), root_end = r.end(root);
    u32 a, b, c, d, v;
    if (!root_end || !r.member(root, root_end, "format", a, b) || !r.is(a, b, "open-xy-project")) return false;
    if (!r.member(root, root_end, "version", a, b) || !r.number(a, b, v) || v != 1) return false;
    if (!r.member(root, root_end, "project", a, b)) return false;
    if (!r.member(a, b, "bytes", c, d) || !r.number(c, d, v) || v != bytes) return false;
    if (!r.member(a, b, "crc32", c, d) || !r.hex(c, d, v) || v != crc) return false;
    if (!r.member(root, root_end, "sections", a, b) || !r.member(a, b, "open-xy.control", c, d)) return false;
    if (!r.member(c, d, "version", a, b) || !r.number(a, b, v) || v != 1) return false;
    at = c;
    to = d;
    return true;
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

/// @brief Load kept during saved controller words in the companion.
/// @param path Storage path valid for this operation.
void load_kept(const char* path) {
    sdk_control_forget();
    bool keeping = false;
    for (u32 i = 0; i < sdk_control_machine_count; ++i)
        keeping = keeping || sdk_control_machines[i].load || sdk_control_machines[i].aux;
    if (!keeping) return;  // nothing to give back: no project I/O
    u32 bytes, crc, length = 0, at = 0, to = 0;
    bool found = false;
    if (kept_files::companion_path(path) && kept_files::measure(path, bytes, crc)) {
        if (kept_files::File* file = kept_files::file_open(kept_files::companion, "rb")) {
            length = kept_files::file_read(project_text, 1, kReadBytes + 1, file);
            kept_files::file_close(file);
        }
        const Reader r = {length <= kReadBytes ? length : 0};
        found = r.length && kept_section(r, bytes, crc, at, to);
    }
    const Reader r = {found ? length : 0};
    u32 machines_at, machines_to, aux_at, aux_to;
    const bool machines = found && r.member(at, to, "machines", machines_at, machines_to);
    for (u32 i = 0; i < sdk_control_machine_count; ++i) {
        const opxy::platform::ControlMachine& m = sdk_control_machines[i];
        if (!m.load || m.ready() != 1) continue;
        u32 a, b, count = 0;
        if (machines && r.member(machines_at, machines_to, m.name, a, b)) count = r.base64(a, b, m.saved_bytes);
        opxy::platform::control_loaded(m);
        m.load(kept, count);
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

/// @brief After a new project: every machine that keeps data gets nothing back, and every aux track has its
///     stock role.
void forget_kept() {
    sdk_control_forget();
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
// (docs/projects.md): keys sorted, two-space indentation.
/// @brief Serialize retained auxiliary controls into the project companion.
/// @param file Open stream owned by the caller.
/// @return Value of `held + listed` on completion.
extern "C" u32 sdk_control_kept_write(void* file) {
    Stream out(static_cast<kept_files::File*>(file));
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
    // Machines by ID, as the canonical form sorts keys.
    const char* last = nullptr;
    for (u32 n = 0; n < sdk_control_machine_count; ++n) {
        const opxy::platform::ControlMachine* next = nullptr;
        for (u32 i = 0; i < sdk_control_machine_count; ++i) {
            const opxy::platform::ControlMachine& c = sdk_control_machines[i];
            if (c.name && (!last || before(last, c.name)) && (!next || before(c.name, next->name))) next = &c;
        }
        if (!next) break;
        last = next->name;
        const opxy::platform::ControlMachine& m = *next;
        if (!m.save || m.ready() != 1) continue;
        const u32 count = m.save(kept);
        if (!count || count > m.saved_bytes) continue;
        // One that would take the companion past what its readers take is not kept,
        // so the rest of the companion still loads.
        if (out.written() + length_of(m.name) + 4 * ((count + 2) / 3) + 64 > section_budget()) continue;
        out.put(listed++ ? ",\n        \"" : held ? "      \"machines\": {\n        \""
                                                 : "    \"open-xy.control\": {\n      \"machines\": {\n        \"");
        out.put(m.name);
        out.put("\": \"");
        out.base64(kept, count);
        out.byte('"');
    }
    if (listed) out.put("\n      },\n");
    if (held || listed) out.put("      \"version\": 1\n    },\n");
    return held + listed;
}

/// @brief From the companion's load hook, after a read that succeeded, before stock makes the project
///     pending.
/// @param path Storage path valid for this operation.
void sdk_control_kept_load(const char* path) { load_kept(path); }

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
