// The l2_loader capability's run-time loader (experimental; tooling/l2_loader.py, docs/cpu-capabilities.md#l2_loader):
// the state machine, free of stock addresses so a host test drives it (tests/fixtures/l2_loader.cpp).
//
// Slots: the 8 instrument tracks' engines (slots 0-7) and the 2 send effects (tracks 14 and 15: slots 8 and 9).
// The hook on stock's engine-change function records each slot's latest selection (request). A job in stock's
// background worker then brings the selected machines' blobs into the arena (step, until it returns kDone):
//
//   load:  copy the blob's DDR segments to a free place in the arena, write its patches, flush (data lines written
//          back and invalidated, then instruction lines invalidated, as tooling/benchmark.py cold_sync), and only
//          then store its vtable's audio words with their places in the arena.
//   evict: when a selected machine does not fit, machines no slot selects (least recently selected first) are
//          re-pointed to their DDR originals; once the audio task's block flag (it flips before every block) has
//          changed twice, no block that read an old word is still running and their space is free.
//
// Each machine is loaded once, whatever number of slots select it (its vtable is shared). A machine no slot selects
// stays loaded until its space is needed. A machine that does not fit even then runs from DDR (a miss; with enough
// free bytes in all but not in one place, a fragmentation miss) until a later selection changes the picture.
//
// Order: the selected machines are served by rank, the cycles a machine's blob saves per block per voice (or per
// callback) for each byte of arena it takes (each record's saving and rank: 0 when nothing is declared, as in every
// build today; then the smaller blob first). When the arena is short, a selected machine that
// is in the arena may be displaced for one that ranks clearly higher (a higher priority, or a rank at least 5/4 of
// it), never while a request waits; the displaced machine runs from DDR ("left for a better-ranked machine") until a
// later request changes the picture. Each job first works out, on a copy of the state, the total saving of serving
// in rank order and in slot order (first come, which never displaces), and follows the order that saves more.
// The audio task only ever reads the vtable words: until a load completes, and whenever anything is missing or
// does not fit, a machine runs from DDR exactly as without the capability.
//
// In use: a blob is in use while stock's own state shows a voice or an effect of its machine alive
// (l2_loader.cpp in_use: a taken voice wrapper whose engine is the machine; an effect requested or still current on
// a track). A blob in use is never chosen to make room; when nothing else can go, the newcomer stays in DDR (held:
// in use) until a later step. Every blob is treated so, with copied tables or not: a voice's state may hold an
// address in the arena copy (a table pointer, a position, a function), which no tool here can rule out.
// The invariant: arena bytes are written only while (1) no vtable word names them, (2) no render that read such a
// word is still running, and (3) no voice or effect that may have run them is alive. Load: the copy, patches and
// flush complete before the vtable words are stored (each store then SSYNC), so a call reads either the DDR
// original or a complete, flushed copy; a load is placed only where no blob is resident or leaving. Evict: the words
// are re-pointed to DDR first (no new call enters the copy), then the space is freed only after two block flips (a
// render that read an old word has ended) and an in-use check made after the re-point finds the machine idle (a
// voice that started between the choice and the re-point, the only voice that can hold copy addresses without
// having been seen in use, is seen now). A leaving blob found in use lingers: it keeps its space (no load is placed
// over a leaving blob) while the job goes on with the others; any later step frees it once its machine is idle
// (conservatively: a voice started from DDR after the re-point also keeps it), and the tick posts a job for that
// while one lingers. Its freeing bumps the generation so that misses are tried again. A voice that started from DDR and continues
// from the copy keeps its DDR addresses: the copied tables are constant copies of DDR, which is never freed, so the
// copy's code and the voice's DDR addresses read the same bytes.
// Re-adoption: a machine selected again while its copy lingers takes the copy back: the job re-points its
// words to the copy (no copy, no flush: nothing writes a leaving blob's space, place and decide treat it as taken)
// and it is resident again (counted: readopted). The copy is complete and flushed since its load, and a voice that
// started from DDR while it lingered goes on from the copy as after a fresh load (the paragraph above). Not a machine
// displaced in this job's plan (it counts as missed for the generation, as before). Re-adoption and freeing are both
// decided inside one step, after its drain check: a copy found idle there is freed and loaded afresh like any
// newcomer; one found in use lingers and is re-adopted by the same step's load loop. Either way one of the two
// happens, never both.
//
// Reconcile: the background tick compares each slot's selection with stock's own engine words
// (reconcile); a difference seen on two ticks in a row is requested as the hook would have (a change the hook did
// not see), and a drain still waiting gets its job posted again.
#pragma once

namespace opxy { namespace platform { namespace l2_loader {

typedef unsigned u32;
typedef unsigned short u16;

// The generated records (tooling/l2_loader.py records_text).
// DDR code or a constant table, its length and its offset in the blob (both below 64 KB: a blob larger than the
// arena has no record, tooling/l2_loader.py).
struct Segment { u32 source; u16 bytes, offset; };
struct Entry { u32 word, original, offset; };      // a vtable audio word, the DDR function it names, that one's offset
struct Patch { u16 offset, value; };               // a halfword written after the copy
// A table address in the copied code: the halfword at `offset` gets the high (high != 0) or low half of the blob's
// arena address + `target` (a copied table's byte).
struct Address { u16 offset, high; u32 target; };
struct Blob {
    u32 number, cls, bytes;                        // machine number, slot class (0 engine, 1 send effect), arena bytes
    u32 segments; const Segment* segment;
    u32 entries; const Entry* entry;
    u32 patches; const Patch* patch;
    u32 addresses; const Address* address;
    // What the blob is worth (tooling/l2_loader.py plan): saving = cycles saved per block per voice (per callback for an
    // effect), at most 65,535; rank = saving * 65,536 / bytes; info = source (0 none, 1 estimated, 2 cold benchmark
    // gap, 3 measured) | the collection's priority << 8.
    u32 saving, rank, info;
};
#ifdef OPXY_L2_WIDE
// The arena: stock's debug-log ring's range, then (l2_wide) L2 above stock's 256 KB (tooling/l2_loader.py arena), used
// only once l2_loader.cpp has checked it on this board (State::wide).
const u32 kRanges = 2;
#else
const u32 kRanges = 1;   // the arena: stock's debug-log ring's range (tooling/l2_loader.py ARENA)
#endif
struct Range { u32 start, bytes; };
// blob[] holds `count` pointers. A flexible array (GNU extension): with a declared bound of 1 the compiler may assume
// every index is 0 and test only the first blob (it did: the inlined find in the benchmark status).
struct Table { u32 count; Range range[kRanges]; const Blob* blob[]; };

const u32 kNone = 0xffffffffu;
const u32 kLine = 32;
const u32 kSlots = 10;
const u32 kMaxBlobs = 128;
enum Result : u32 { kDone = 0, kAgain = 1, kWait = 2 };

inline u32 slot_of(u32 track) { return track < 8 ? track : track == 14 ? 8 : track == 15 ? 9 : kNone; }
inline u32 class_of(u32 slot) { return slot < 8 ? 0 : 1; }

// What the state machine does to memory, so a host test can watch every write.
struct Platform {
    u32 (*flag)();                                  // the audio task's block flag (0 / 0x1000)
    void (*store)(u32 word, u32 value);             // one aligned vtable-word store, then SSYNC
    void (*copy)(u32 to, u32 from, u32 bytes);      // DDR into the arena
    void (*half)(u32 at, u16 value);                // a patch
    void (*flush)(u32 first, u32 end);              // FLUSHINV lines, SSYNC, IFLUSH lines, SSYNC, CSYNC
    bool (*in_use)(const Blob& blob);               // stock's state shows a voice or effect of its machine alive
};

// Counters (diagnostics, the profiling build's status line). misses: a selected machine that did not fit (of them
// fragmented: enough free bytes, not in one place; too_big: larger than either range); no_blob: a selection of a
// machine without a blob (it runs from DDR); forced: drains a benchmark-time load completed without block flips
// (l2_loader.cpp); longest: the longest job or synchronous run, in cycles.
// reconciled: tick differences acted on (a change the hook did not see); held: a selected machine left in DDR
// because every blob that could make room was in use; in_use_waits: checks that found a leaving blob in use (it
// lingers); kicks: jobs the tick posted while a blob lingered; readopted: lingering copies taken back when their
// machine was selected again.
struct Counters { u32 requests, posts, jobs, loads, evictions, drains, misses, fragmented, too_big, timeouts, skipped,
                  no_blob, forced, longest, unchanged, displaced, rank_order, slot_order, reconciled, held,
                  in_use_waits, kicks, readopted; };

// The loader's state (one instance, sdk_l2_state; read by the simulator).
struct State {
    volatile u32 wanted[kSlots];   // each slot's latest machine number (kNone: none yet)
    volatile u32 generation;       // bumped by every request: a miss is retried after a change
    volatile u32 pending;          // a job is posted and has not started
    volatile u32 busy, sync;       // the job is running; a synchronous load is running (see l2_loader.cpp)
    u32 at[kMaxBlobs];             // each blob's arena address (0: not loaded)
    u32 used[kMaxBlobs];           // the last step that saw a slot select it (least recently selected = lowest)
    u32 missed[kMaxBlobs];         // the generation of its last miss + 1 (0: none)
    u32 leaving[kMaxBlobs];        // re-pointed to DDR, its space not yet free
    u32 displaced[kMaxBlobs];      // the generation it was displaced in + 1 (0: never): its miss is "left for better"
    u32 plan_generation, plan_rank;   // the order chosen for a generation (+ 1): kept through that job's steps
    u32 draining, flips, last;     // waiting for the block flag: changes seen, the flag last read
    u32 clock;
    Counters count;
    u32 focus;                     // 0, or a slot + 1: the benchmark's synchronous load (l2_loader.cpp) serves that slot
                                   // only and may evict what the other slots select (they reload on the next job)
    u32 held[kMaxBlobs];           // the generation it was held in + 1 (0: never): its miss is "held: in use"
    u32 seen[kSlots], seen_ticks[kSlots];   // reconcile: the differing number last seen, and on how many ticks in a row
#ifdef OPXY_L2_WIDE
    u32 wide;                      // the second range: 0 not checked yet, 1 usable, 2 refused (l2_loader.cpp wide_check)
#endif
};

#ifdef OPXY_L2_WIDE
// Whether range r may hold blobs: the first always, the second once checked usable on this board.
inline bool usable(const State& s, u32 r) { return r == 0 || s.wide == 1; }
#endif

inline u32 find(const Table& t, u32 number, u32 cls) {
    if (number == kNone) return kNone;
    for (u32 i = 0; i < t.count && i < kMaxBlobs; ++i)
        if (t.blob[i]->number == number && t.blob[i]->cls == cls) return i;
    return kNone;
}

// Whether a request for the machine a slot already selects would change nothing: it has no blob, its blob is in
// the arena (and not leaving), or it missed since the last change (a job would miss again). A selected blob that is
// not in the arena for any other reason (evicted by the benchmark's synchronous load, a job that timed out, never
// loaded) is a change: the job is posted and loads it.
inline bool unchanged(const State& s, const Table& t, u32 slot, u32 number) {
    if (s.wanted[slot] != number) return false;
    const u32 i = find(t, number, class_of(slot));
    if (i == kNone) return true;
    if (s.at[i] && !s.leaving[i]) return true;
    return s.missed[i] == s.generation + 1;
}

// The hook (message thread): true when a job should be posted. Stock re-applies every slot's engine continually
// during playback (the same number again; stock's own change function then only stores it): such a request changes
// nothing, bumps no generation and posts no job (counted as unchanged).
inline bool request(State& s, const Table& t, u32 track, u32 number) {
    const u32 slot = slot_of(track);
    if (slot == kNone) return false;
    ++s.count.requests;
    if (unchanged(s, t, slot, number)) { ++s.count.unchanged; return false; }
    s.wanted[slot] = number;
    s.generation = s.generation + 1;
    if (s.pending) return false;
    s.pending = 1;
    ++s.count.posts;
    return true;
}

// The first free place of `bytes` in the arena (32-byte aligned), blobs marked in `gone` treated as absent; 0: none.
inline u32 place(const State& s, const Table& t, u32 bytes, const bool* gone) {
    for (u32 r = 0; r < kRanges; ++r) {
#ifdef OPXY_L2_WIDE
        if (!usable(s, r)) continue;
#endif
        u32 at = (t.range[r].start + kLine - 1) & ~(kLine - 1);
        for (;;) {
            if (at + bytes > t.range[r].start + t.range[r].bytes) break;
            u32 clash = 0;
            for (u32 i = 0; i < t.count && i < kMaxBlobs; ++i) {
                if (!s.at[i] || (gone && gone[i])) continue;
                const u32 a = s.at[i], b = a + t.blob[i]->bytes;
                if (a < at + bytes && at < b && b > clash) clash = b;
            }
            if (!clash) return at;
            at = (clash + kLine - 1) & ~(kLine - 1);
        }
    }
    return 0;
}

inline void load(State& s, const Table& t, const Platform& p, u32 i, u32 at) {
    const Blob& b = *t.blob[i];
    for (u32 k = 0; k < b.segments; ++k) p.copy(at + b.segment[k].offset, b.segment[k].source, b.segment[k].bytes);
    for (u32 k = 0; k < b.patches; ++k) p.half(at + b.patch[k].offset, b.patch[k].value);
    for (u32 k = 0; k < b.addresses; ++k) {
        const u32 v = at + b.address[k].target;
        p.half(at + b.address[k].offset, static_cast<u16>(b.address[k].high ? v >> 16 : v & 0xffff));
    }
    p.flush(at, at + b.bytes);
    for (u32 k = 0; k < b.entries; ++k) p.store(b.entry[k].word, at + b.entry[k].offset);
    s.at[i] = at;
    ++s.count.loads;
}

inline u32 priority_of(const Blob& b) { return (b.info >> 8) & 0xff; }

// Whether blob i is served before blob j (rank order): higher priority, higher rank, smaller, lower index.
inline bool before(const Table& t, u32 i, u32 j) {
    const Blob& a = *t.blob[i];
    const Blob& b = *t.blob[j];
    if (priority_of(a) != priority_of(b)) return priority_of(a) > priority_of(b);
    if (a.rank != b.rank) return a.rank > b.rank;
    if (a.bytes != b.bytes) return a.bytes < b.bytes;
    return i < j;
}

// Whether blob i ranks clearly above a selected blob j in the arena (displacement, with hysteresis).
inline bool clearly_above(const Table& t, u32 i, u32 j) {
    const Blob& a = *t.blob[i];
    const Blob& b = *t.blob[j];
    if (priority_of(a) != priority_of(b)) return priority_of(a) > priority_of(b);
    return a.rank > b.rank + b.rank / 4 && a.rank > b.rank;
}

// The selected blobs (each once) in the order a job serves them: rank order or slot order (first come).
inline u32 order_of(const State& s, const Table& t, const u32* want, bool by_rank, u32* out) {
    u32 n = 0;
    for (u32 k = 0; k < kSlots; ++k) {
        const u32 i = want[k];
        if (i == kNone) continue;
        bool dup = false;
        for (u32 m = 0; m < n; ++m) dup |= out[m] == i;
        if (!dup) out[n++] = i;
    }
    if (by_rank)
        for (u32 a = 1; a < n; ++a)
            for (u32 m = a; m > 0 && before(t, out[m], out[m - 1]); --m) { const u32 x = out[m]; out[m] = out[m - 1]; out[m - 1] = x; }
    (void)s;
    return n;
}

// One decision for blob i: kNone (it loads where it is or has nothing to do), or the victims to re-point (gone[])
// and whether any was a selected machine displaced. Returns the place it fits after the victims leave (0: a miss).
inline u32 decide(const State& s, const Table& t, u32 i, const bool* referenced, const bool* busy, u32 only,
                  bool may_displace, bool* gone, bool* displacing) {
    const u32 n = t.count < kMaxBlobs ? t.count : kMaxBlobs;
    const u32 bytes = t.blob[i]->bytes;
    for (u32 j = 0; j < n; ++j) { gone[j] = false; displacing[j] = false; }
    u32 fits = 0;
    // Machines no slot selects (with a focus: any but the focus slot's), least recently selected first.
    for (;;) {
        u32 victim = kNone;
        for (u32 j = 0; j < n; ++j)
            if (s.at[j] && !s.leaving[j] && !busy[j] && !(only != kNone ? j == i : referenced[j]) && !gone[j] &&
                (victim == kNone || s.used[j] < s.used[victim])) victim = j;
        if (victim == kNone) break;
        gone[victim] = true;
        if ((fits = place(s, t, bytes, gone)) != 0) return fits;
    }
    if (!may_displace) return 0;
    // Selected machines that rank clearly lower, the lowest first.
    for (;;) {
        u32 victim = kNone;
        for (u32 j = 0; j < n; ++j)
            if (s.at[j] && !s.leaving[j] && !busy[j] && referenced[j] && j != i && !gone[j] && clearly_above(t, i, j) &&
                (victim == kNone || before(t, victim, j))) victim = j;
        if (victim == kNone) return 0;
        gone[victim] = true;
        displacing[victim] = true;
        if ((fits = place(s, t, bytes, gone)) != 0) return fits;
    }
}

// The total saving of the selected machines in the arena after serving them in one order, worked out on a copy of
// the state (victims leave at once; nothing is written). The job follows the order that saves more.
inline u32 dry_saving(const State& s0, const Table& t, const u32* want, const bool* referenced, const bool* busy,
                      bool by_rank) {
    static State s;   // one job at a time (l2_loader.cpp: busy / sync)
    s = s0;
    const u32 n = t.count < kMaxBlobs ? t.count : kMaxBlobs;
    // Leaving blobs: freed, except a selected one the job would re-adopt (it keeps its place).
    for (u32 j = 0; j < n; ++j)
        if (s.leaving[j]) { s.leaving[j] = 0; if (!referenced[j] || s.missed[j] == s.generation + 1) s.at[j] = 0; }
    u32 list[kSlots];
    const u32 m = order_of(s, t, want, by_rank, list);
    bool gone[kMaxBlobs], displacing[kMaxBlobs];
    for (u32 k = 0; k < m; ++k) {
        const u32 i = list[k];
        if (s.at[i] || s.missed[i] == s.generation + 1) continue;
        u32 at = place(s, t, t.blob[i]->bytes, 0);
        if (!at) {
            at = decide(s, t, i, referenced, busy, kNone, by_rank && !s0.pending, gone, displacing);
            if (at) for (u32 j = 0; j < n; ++j) if (gone[j]) { s.at[j] = 0; if (displacing[j]) s.missed[j] = s.generation + 1; }
        }
        if (at) s.at[i] = at;
        else s.missed[i] = s.generation + 1;
    }
    u32 total = 0;
    for (u32 j = 0; j < n; ++j) if (s.at[j] && referenced[j]) total += t.blob[j]->saving;
    return total;
}

// One step of the job (background worker): at most one load or one eviction. kAgain: call again now; kWait: call
// again after the block flag may have changed; kDone: nothing more to do until the next request.
inline Result step(State& s, const Table& t, const Platform& p) {
    const u32 n = t.count < kMaxBlobs ? t.count : kMaxBlobs;
    if (s.draining) {
        const u32 now = p.flag();
        if (now != s.last) { ++s.flips; s.last = now; }
        if (s.flips < 2) return kWait;
        // The in-use check after the re-point (the invariant above): a leaving machine still alive keeps its space.
        for (u32 i = 0; i < n; ++i) {
            if (!s.leaving[i]) continue;
            if (p.in_use(*t.blob[i])) { ++s.count.in_use_waits; continue; }
            s.leaving[i] = 0; s.at[i] = 0;
        }
        s.draining = 0;
        ++s.count.drains;
    } else {
        // Lingering blobs (in use at their drain; two flips have passed): freed once idle.
        bool freed = false;
        for (u32 i = 0; i < n; ++i) {
            if (!s.leaving[i]) continue;
            if (p.in_use(*t.blob[i])) { ++s.count.in_use_waits; continue; }
            s.leaving[i] = 0; s.at[i] = 0; freed = true;
        }
        if (freed) s.generation = s.generation + 1;
    }
    const u32 generation = s.generation;
    bool referenced[kMaxBlobs], busy[kMaxBlobs], idle[kMaxBlobs];
    for (u32 i = 0; i < n; ++i) { referenced[i] = false; idle[i] = false; busy[i] = s.at[i] && p.in_use(*t.blob[i]); }
    u32 want[kSlots];
    ++s.clock;
    for (u32 k = 0; k < kSlots; ++k) {
        want[k] = find(t, s.wanted[k], class_of(k));
        if (want[k] != kNone) { referenced[want[k]] = true; s.used[want[k]] = s.clock; }
    }
    const u32 only = s.focus ? s.focus - 1 : kNone;
    u32 list[kSlots];
    u32 m;
    bool by_rank = false;
    if (only != kNone) {
        m = 0;
        if (want[only] != kNone) list[m++] = want[only];
    } else {
        // The order is chosen once per generation (the first step after a request) and kept through the job's
        // evictions and drains: switching orders part-way could end below both plans.
        if (s.plan_generation != generation + 1) {
            s.plan_rank = dry_saving(s, t, want, referenced, busy, true) >= dry_saving(s, t, want, referenced, busy, false);
            s.plan_generation = generation + 1;
        }
        by_rank = s.plan_rank != 0;
        m = order_of(s, t, want, by_rank, list);
    }
    for (u32 k = 0; k < m; ++k) {
        const u32 i = list[k];
        // A miss is not retried until a request changes the picture, except by the benchmark's synchronous load
        // (focus), which may make room by evicting what the other slots select: a case that selects the machine its
        // slot already had, after a miss, still measures it from the arena when it fits there alone.
        if (s.missed[i] == generation + 1 && only == kNone) continue;
        if (s.at[i]) {
            if (!s.leaving[i]) continue;
            // Re-adoption: a lingering copy (its drain has passed: no drain runs here) selected again. Its bytes are
            // those of its load (complete and flushed); only the words change.
            const Blob& b = *t.blob[i];
            for (u32 e = 0; e < b.entries; ++e) p.store(b.entry[e].word, s.at[i] + b.entry[e].offset);
            s.leaving[i] = 0;
            ++s.count.readopted;
            return kAgain;
        }
        const u32 bytes = t.blob[i]->bytes;
        const u32 at = place(s, t, bytes, 0);
        if (at) {
            load(s, t, p, i, at);
            if (only == kNone) ++(by_rank ? s.count.rank_order : s.count.slot_order);
            return kAgain;
        }
        bool gone[kMaxBlobs], displacing[kMaxBlobs];
        const u32 fits = decide(s, t, i, referenced, busy, only, by_rank && !s.pending, gone, displacing);
        if (!fits) {
            // A miss: the machine runs from DDR until a request changes the picture. Held: it would have fitted had
            // no blob been in use.
            s.missed[i] = generation + 1;
            ++s.count.misses;
            if (decide(s, t, i, referenced, idle, only, by_rank && !s.pending, gone, displacing)) {
                s.held[i] = generation + 1;
                ++s.count.held;
                continue;
            }
            u32 free = 0;
#ifdef OPXY_L2_WIDE
            for (u32 r = 0; r < kRanges; ++r) if (usable(s, r)) free += t.range[r].bytes;
#else
            for (u32 r = 0; r < kRanges; ++r) free += t.range[r].bytes;
#endif
            for (u32 j = 0; j < n; ++j)
                if (s.at[j] && referenced[j]) free -= t.blob[j]->bytes;
            bool big = true;
#ifdef OPXY_L2_WIDE
            for (u32 r = 0; r < kRanges; ++r) big = big && (!usable(s, r) || bytes > t.range[r].bytes);
#else
            for (u32 r = 0; r < kRanges; ++r) big = big && bytes > t.range[r].bytes;
#endif
            if (big) ++s.count.too_big;
            else if (free >= bytes) ++s.count.fragmented;
            continue;
        }
        // Re-point every victim, then wait for two flips before their space is reused (the next steps load it). A
        // displaced selected machine counts as missed for this generation: it is not tried again until a request.
        for (u32 j = 0; j < n; ++j) {
            if (!gone[j] || !s.at[j]) continue;
            const Blob& v = *t.blob[j];
            for (u32 e = 0; e < v.entries; ++e) p.store(v.entry[e].word, v.entry[e].original);
            s.leaving[j] = 1;
            ++s.count.evictions;
            if (displacing[j]) { s.missed[j] = generation + 1; s.displaced[j] = generation + 1; ++s.count.displaced; }
        }
        s.draining = 1;
        s.flips = 0;
        s.last = p.flag();
        return kWait;
    }
    return kDone;
}

// The slot a reconcile word belongs to: tracks 0-7, then sends 14 and 15.
inline u32 track_of(u32 slot) { return slot < 8 ? slot : slot + 6; }

// One background tick's comparison: `stock[k]` is the machine stock's own words name for slot k. A slot whose
// selection differs on two ticks in a row (not one: the hook records a change just before stock stores it) is
// requested as the hook would have. True when a job should be posted.
inline bool reconcile(State& s, const Table& t, const u32* stock) {
    bool post = false;
    for (u32 k = 0; k < kSlots; ++k) {
        const u32 v = stock[k];
        if (v == s.wanted[k]) { s.seen_ticks[k] = 0; continue; }
        if (s.seen_ticks[k] && s.seen[k] == v) ++s.seen_ticks[k];
        else { s.seen[k] = v; s.seen_ticks[k] = 1; }
        if (s.seen_ticks[k] < 2) continue;
        s.seen_ticks[k] = 0;
        ++s.count.reconciled;
        post |= request(s, t, track_of(k), v);
    }
    return post;
}

// Whether the tick should post a job for a lingering blob (in use at its drain; a later step frees it once idle).
inline bool kick(State& s) {
    bool lingering = false;
    for (u32 i = 0; i < kMaxBlobs; ++i) lingering |= s.leaving[i] != 0;
    if (!lingering || s.draining || s.pending || s.busy || s.sync) return false;
    s.pending = 1;
    ++s.count.kicks;
    return true;
}

}}}
