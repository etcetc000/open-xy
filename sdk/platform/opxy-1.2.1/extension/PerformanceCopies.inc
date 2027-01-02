// All changes are serialized by the GUI editor. No raw pattern pointer crosses the API.
#include "Barrier.hpp"
#ifdef OPXY_BAR_EDITING
extern "C" bool sdkBarHasParked(const void*, unsigned) __asm__("sdk_bar_has_parked");
#endif
namespace opxy::platform::performance::copies {
using U = u32;
constexpr u32 Tracks = 8, Capacity = 120;
struct Pass {
    const Lane* lanes;
    u32 length;
};
OPXY_STOCK_AT(projectPtr, 840a0524);
OPXY_STOCK_AT(loading, 840a0528);
OPXY_STOCK_AT(generation, 840a0538);
OPXY_STOCK_AT(editBusyA, 860c072c);
OPXY_STOCK_AT(editBusyB, 860c072d);
OPXY_STOCK_AT(playing, 860c9b39);
OPXY_STOCK_AT(patternAddr, 8d586014);
OPXY_STOCK_AT(currentSlot, 8d586800);
OPXY_STOCK_AT(rateIndex, 8d586b50);
OPXY_STOCK_AT(tickNumerator, 840a36e0);
OPXY_STOCK_AT(tickDenominator, 840a36e4);
OPXY_STOCK_AT(pitchKey, 8d58c418);
OPXY_STOCK_AT(beginEdit, 8d591948);
OPXY_STOCK_AT(editor, 860c6adc);
OPXY_STOCK_AT(notifyPattern, 8d585b90);
OPXY_STOCK_AT(refreshTrack, 8d587668);
OPXY_STOCK_AT(commitEdit, 8d597730);
namespace notes = opxy::platform::notes;
constexpr unsigned RecordBytes = 0x53f4, SceneBytes = 33, MaxSlots = 16, NotesOffset = 0x457c;
struct Record {
    alignas(4) unsigned char b[RecordBytes];
};
struct Scene {
    U project, generation;
    unsigned id;
    unsigned char rows[SceneBytes], links[18];
};
inline bool differs(const void* a, const void* b, unsigned bytes)
{
    auto* x = static_cast<const unsigned char*>(a);
    auto* y = static_cast<const unsigned char*>(b);
    for (unsigned i = 0; i < bytes; ++i) {
        if (x[i] != y[i]) {
            return true;
        }
    }
    return false;
}
inline bool same(const Scene& a, const Scene& b)
{
    return a.project == b.project && a.generation == b.generation && a.id == b.id &&
           !differs(a.rows, b.rows, SceneBytes) && !differs(a.links, b.links, sizeof a.links);
}
struct View {
    Record* records;
    U* count;
    U num, den;
};
inline bool scale(U tick, U num, U den, U& out)
{
    if (!num || num > 1024 || !den || den > 1024 || tick > 16 * 384) {
        return false;
    }
    U product = tick * 20 * num;
    out = product / den;
    return product % den == 0;
}
inline bool encode(const Lane& l, U span, const View& v, notes::Container& output, U& steps)
{
    U size;
    if ((!l.notes && l.count) || l.count > Capacity || !scale(span, v.num, v.den, size) || !size ||
        size % 480 || size > 128 * 480) {
        return false;
    }
    steps = size / 480;
    __builtin_memset(&output, 0, sizeof output);
    unsigned count = 0;
    for (unsigned i = 0; i < l.count; ++i) {
        const auto& n = l.notes[i];
        if (!n.length || n.key >= 128 || !n.velocity || n.velocity >= 128 ||
            (i && n.start < l.notes[i - 1].start)) {
            return false;
        }
        U start, len;
        if (n.start >= span || n.length > span || !scale(n.start, v.num, v.den, start) ||
            !scale(n.length, v.num, v.den, len) || !len) {
            return false;
        }
        output.slots[count++].note = {int(start), len, n.key, n.velocity, 0, 0};
    }
    output.count = count;
    output.head = count ? 0 : -1;
    output.tail = int(count) - 1;
    output.free = count == Capacity ? -1 : int(count);
    for (unsigned i = 0; i < Capacity; ++i) {
        output.slots[i].previous = i < count ? int(i) - 1 : -1;
        output.slots[i].next = i + 1 == count || i + 1 == Capacity ? -1 : int(i + 1);
    }
    return true;
}
// The GUI checks for edits when a take is pinned, printed and undone.
// Keep full-record BLAKE2s-256 digests, not sixteen complete pattern copies.
// RFC 7693, section 3. Fixed-size, unsalted, unkeyed input < 2^32 bytes.
struct Stamp {
    U h[8];

    static U ror(U x, unsigned n)
    {
        return (x >> n) | (x << (32 - n));
    }
    static void mix(U& a, U& b, U& c, U& d, U x, U y)
    {
        a += b + x;
        d = ror(d ^ a, 16);
        c += d;
        b = ror(b ^ c, 12);
        a += b + y;
        d = ror(d ^ a, 8);
        c += d;
        b = ror(b ^ c, 7);
    }
    void capture(const Record& input)
    {
        static const U iv[8] = {0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
                                0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u};
        static const unsigned char order[10][16] = {
            {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15},
            {14, 10, 4, 8, 9, 15, 13, 6, 1, 12, 0, 2, 11, 7, 5, 3},
            {11, 8, 12, 0, 5, 2, 15, 13, 10, 14, 3, 6, 7, 1, 9, 4},
            {7, 9, 3, 1, 13, 12, 11, 14, 2, 6, 5, 10, 4, 0, 15, 8},
            {9, 0, 5, 7, 2, 4, 10, 15, 14, 1, 11, 12, 6, 8, 3, 13},
            {2, 12, 6, 10, 0, 11, 8, 3, 4, 13, 7, 5, 15, 14, 1, 9},
            {12, 5, 1, 15, 14, 13, 4, 10, 0, 7, 6, 3, 9, 2, 8, 11},
            {13, 11, 7, 14, 12, 1, 3, 9, 5, 0, 15, 4, 8, 6, 2, 10},
            {6, 15, 14, 9, 11, 3, 0, 8, 12, 2, 13, 7, 1, 4, 10, 5},
            {10, 2, 8, 4, 7, 6, 1, 5, 15, 11, 9, 14, 3, 12, 13, 0}};
        for (unsigned j = 0; j < 8; ++j) {
            h[j] = iv[j];
        }
        h[0] ^= 0x01010020u;
        for (unsigned offset = 0; offset < RecordBytes; offset += 64) {
            const unsigned n = RecordBytes - offset < 64 ? RecordBytes - offset : 64;
            U v[16], m[16] = {};
            for (unsigned j = 0; j < n; ++j) {
                m[j / 4] |= U(input.b[offset + j]) << (8 * (j % 4));
            }
            for (unsigned j = 0; j < 8; ++j) {
                v[j] = h[j];
                v[j + 8] = iv[j];
            }
            v[12] ^= offset + n;
            if (offset + n == RecordBytes) {
                v[14] = ~v[14];
            }
            for (unsigned r = 0; r < 10; ++r) {
                const unsigned char* s = order[r];
                for (unsigned j = 0; j < 4; ++j) {
                    mix(v[j], v[j + 4], v[j + 8], v[j + 12], m[s[2 * j]], m[s[2 * j + 1]]);
                }
                for (unsigned j = 0; j < 4; ++j) {
                    mix(v[j], v[4 + (j + 1) % 4], v[8 + (j + 2) % 4], v[12 + (j + 3) % 4],
                        m[s[8 + 2 * j]], m[s[9 + 2 * j]]);
                }
            }
            for (unsigned j = 0; j < 8; ++j) {
                h[j] ^= v[j] ^ v[j + 8];
            }
        }
    }
    bool matches(const Record& input) const
    {
        Stamp current;
        current.capture(input);
        return !differs(h, current.h, sizeof h);
    }
};
static_assert(sizeof(Stamp) == 32, "Unexpected record digest width");

template <class Editor> struct Writer {
    Stamp sources[Tracks], copies[Tracks];
    notes::Container staged[Tracks];
    Scene before, after, undo_before;
    U counts[Tracks], steps[Tracks], pinned, undo_mask;
    static bool valid(const View& v, unsigned slot)
    {
        return v.records && v.count && *v.count <= MaxSlots && slot < *v.count;
    }
    void pin(Editor& e)
    {
        pinned = 0;
        if (!e.scene(before)) {
            return;
        }
        for (unsigned t = 0; t < Tracks; ++t) {
            View v{};
            const unsigned slot = before.rows[t];
            if (!e.track(t, before, v) || !valid(v, slot) || *v.count >= MaxSlots) {
                continue;
            }
            const auto& src = v.records[slot];
            notes::Container check;
            __builtin_memcpy(&check, src.b + NotesOffset, sizeof check);
            if (!notes::clearable(check)) {
                continue;
            }
            counts[t] = *v.count;
            sources[t].capture(src);
            pinned |= 1u << t;
        }
    }
    const char* write(Editor& e, const Pass* pass, unsigned mask)
    {
        if (!pass) {
            return "First pass incomplete";
        }
        if (!mask || mask > 255) {
            return "Select tracks";
        }
        Scene now{};
        if (!e.scene(now) || !same(before, now)) {
            return "Scene changed";
        }
        if ((mask & pinned) != mask) {
            return "No free or eligible slot";
        }
        View views[Tracks]{};
        bool any_notes = false;
        for (unsigned t = 0; t < Tracks; ++t) {
            if (mask & (1u << t)) {
                auto& v = views[t];
                const unsigned slot = now.rows[t];
                if (!e.track(t, now, v) || !valid(v, slot) || *v.count != counts[t] ||
                    !sources[t].matches(v.records[slot])) {
                    return "Pattern changed";
                }
                if ((!pass->lanes[t].notes && pass->lanes[t].count) ||
                    pass->lanes[t].count > Capacity) {
                    return "Invalid lane";
                }
                if (e.other_ref(now, t, counts[t])) {
                    return "Target is shared";
                }
                for (unsigned i = 0; i < pass->lanes[t].count; ++i) {
                    unsigned k = pass->lanes[t].notes[i].key;
                    if (k >= 128 || !e.pitch_identity(t, k)) {
                        return "Track transpose active";
                    }
                }
                if (!encode(pass->lanes[t], pass->length, v, staged[t], steps[t])) {
                    return "Pass exceeds pattern format";
                }
                if (staged[t].count) {
                    any_notes = true;
                }
            }
        }
        if (!any_notes) {
            return "Selected pass is empty";
        }
        // All error exits precede the first mutation. Targets remain hidden
        // until all copies are present and their track counts are published.
        undo_before = now;
        for (unsigned t = 0; t < Tracks; ++t) {
            if (mask & (1u << t)) {
                auto& record = views[t].records[counts[t]];
                record = views[t].records[before.rows[t]];
                // Recheck the hidden copy before editing it. No count or scene
                // has been published if a source changed during this transaction.
                if (!sources[t].matches(record)) {
                    return "Pattern changed";
                }
                record.b[0] = steps[t];
                record.b[0x14] &= ~8u;
                // Stock stores player enable at +0x30 and the editor's player type
                // at +0x34. Bypass the generator while keeping its page and settings.
                record.b[0x30] = 0;
                __builtin_memcpy(record.b + NotesOffset, &staged[t], sizeof staged[t]);
                now.rows[t] = counts[t];
            }
        }
        e.sync_writes();
        for (unsigned t = 0; t < Tracks; ++t) {
            if (mask & (1u << t)) {
                ++*views[t].count;
            }
        }
        e.sync_writes();
        e.publish(now.rows, mask);
        for (unsigned t = 0; t < Tracks; ++t) {
            if (mask & (1u << t)) {
                copies[t].capture(views[t].records[counts[t]]);
            }
        }
        undo_mask = e.scene(after) ? mask : 0;
        pinned = 0;
        return nullptr;
    }
    bool undo(Editor& e)
    {
        Scene now{};
        View views[Tracks]{};
        if (!undo_mask || !e.scene(now) || !same(now, after)) {
            return false;
        }
        for (unsigned t = 0; t < Tracks; ++t) {
            if (undo_mask & (1u << t)) {
                auto& v = views[t];
                const unsigned slot = now.rows[t];
                if (!e.track(t, now, v) || !valid(v, slot) || *v.count != slot + 1 ||
                    e.other_ref(now, t, slot) || !copies[t].matches(v.records[slot])) {
                    return false;
                }
            }
        }
        e.publish(undo_before.rows, undo_mask);
        e.sync_writes();
        for (unsigned t = 0; t < Tracks; ++t) {
            if (undo_mask & (1u << t)) {
                --*views[t].count;
            }
        }
        pinned = undo_mask = 0;
        return true;
    }
};
void copy(void* d, const void* s, U n)
{
    __builtin_memcpy(d, s, n);
}
struct PatternHost {
    void sync_writes() const
    {
        barrier();
    }
    bool scene(Scene& s) const
    {
        U p = word(projectPtr);
        if (!p || word(loading) || byte(editBusyA) || byte(editBusyB) || byte(playing + 2) ||
            byte(playing + 3)) {
            return false;
        }
        U id = byte(p + 6);
        if (id >= 100) {
            return false;
        }
        s.project = p;
        s.generation = word(generation);
        s.id = id;
        copy(s.rows, at<const void>(p + 0x98 + 33 * id), 33);
        copy(s.links, at<const void>(p + 12), 18);
        return true;
    }
    bool track(unsigned t, const Scene& s, View& v) const
    {
        if (t >= 8) {
            return false;
        }
#ifdef OPXY_BAR_EDITING
        if (sdkBarHasParked(at<const void>(s.project), t)) {
            return false;
        }
#endif
        U base = s.project + 0xd7c + t * 0x53f44, slot = s.rows[t], count = word(base + 0x53f40);
        if (t >= 8 || !count || count > 16 || slot >= count || (s.links[0] & (1u << t))) {
            return false;
        }
        U addr = base + slot * RecordBytes;
        if (stock<U(U)>(patternAddr)(t) != addr || stock<U(U)>(currentSlot)(t) != byte(addr)) {
            return false;
        }
        U rate = stock<U(U)>(rateIndex)(t);
        if (rate >= 16 || rate != byte(addr + 8)) {
            return false;
        }
        v = {at<Record>(base), at<U>(base + 0x53f40), word(tickNumerator + 8 * rate),
             word(tickDenominator + 8 * rate)};
        return true;
    }
    bool pitch_identity(unsigned t, unsigned key) const
    {
        return stock<U(U, U)>(pitchKey)(t, key) == key;
    }
    bool other_ref(const Scene& s, unsigned t, unsigned slot) const
    {
        for (unsigned i = 0; i < 100; ++i) {
            if (i != s.id && byte(s.project + 0x98 + 33 * i + t) == slot) {
                return true;
            }
        }
        return s.links[0] & (1u << t);
    }
    void publish(const unsigned char* rows, unsigned mask) const
    {
        stock<void(U)>(beginEdit)(editor);
        stock<void(const void*)>(notifyPattern)(rows);
        for (unsigned t = 0; t < 8; ++t) {
            if (mask & (1u << t)) {
                stock<void(U)>(refreshTrack)(t);
                stock<void(U, U)>(commitEdit)(editor, t);
            }
        }
    }
};

PatternHost host;
Writer<PatternHost> writer;
bool editing;
u32 appendedMask;
u32 appended(u32 t)
{
    return editing && t < Tracks && (appendedMask & (1u << t)) ? writer.counts[t] : MaxSlots;
}
u32 pin()
{
    if (!editing) {
        return 0;
    }
    writer.pin(host);
    return writer.pinned;
}
const char* commit(const Lane (&lanes)[8], u32 span, u32 mask)
{
    if (!editing) {
        return "Outside editor";
    }
    Pass pass{lanes, span};
    const auto error = writer.write(host, &pass, mask);
    appendedMask = error ? 0 : mask;
    return error;
}
bool undo()
{
    if (!editing || !writer.undo(host)) {
        return false;
    }
    appendedMask = 0;
    return true;
}
void reset()
{
    appendedMask = 0;
    writer.pinned = writer.undo_mask = 0;
}
} // namespace opxy::platform::performance::copies
