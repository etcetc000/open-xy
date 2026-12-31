/// @file

// The l2_loader capability's run-time loader (experimental; tooling/l2_loader.py, docs/cpu-capabilities.md#l2_loader):
// the state machine, free of stock addresses so a host test drives it (tests/fixtures/l2_loader.cpp).
//
// Slots: the 8 instrument tracks' engines (slots 0-7) and the 2 send effects (tracks 14 and 15: slots 8 and 9).
// The hook on stock's engine-change function records each slot's latest selection (request). A job in stock's
// background worker then brings the selected machines' blobs into the arena (step, until it returns kDone):
//
//   load:  copy the blob's DDR segments to a free place in the arena, write its patches, flush (data lines written
//          back and invalidated, then instruction lines invalidated, as tooling/benchmark.py cold_sync, then the
//          branch predictor cleared), and only
//          then store its vtable's audio words with their places in the arena.
//   evict: when a selected machine does not fit, machines no slot selects (least recently selected first) are
//          re-pointed to their DDR originals; once the audio task's block flag (it flips before every block) has
//          changed twice, no block that read an old word is still running and their space is free.
//
// Each machine is loaded once, whatever number of slots select it (its vtable is shared). A machine no slot selects
// stays loaded until its space is needed. A machine that does not fit even then runs from DDR (a miss; with enough
// free bytes in all but not in one place, a fragmentation miss) until a later selection changes the picture.
//
// Order: the selected machines are served in slot order (tracks 0-7, then the sends), each once. A selected machine
// is never evicted to make room for another selected one: when the arena is short, the later one misses.
// The audio task only ever reads the vtable words: until a load completes, and whenever anything is missing or
// does not fit, a machine runs from DDR exactly as without the capability.
//
// In use: a blob is in use while stock's own state shows a voice or an effect of its machine alive
// (L2Loader.cpp in_use: a taken voice wrapper whose engine is the machine; an effect requested or still current on
// a track). A blob in use is never chosen to make room; when nothing else can go, the newcomer stays in DDR (held:
// in use) until a later step: the tick posts a job once a blob in the way has gone idle (kick). Every blob is treated so, with copied tables or not: a voice's state may hold an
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
// started from DDR while it lingered goes on from the copy as after a fresh load (the paragraph above). Re-adoption and freeing are both
// decided inside one step, after its drain check: a copy found idle there is freed and loaded afresh like any
// newcomer; one found in use lingers and is re-adopted by the same step's load loop. Either way one of the two
// happens, never both.
//
// Reconcile: the background tick compares each slot's selection with stock's own engine words
// (reconcile); a difference seen on two ticks in a row is requested as the hook would have (a change the hook did
// not see). Its kick posts a job while no job is pending, running or draining (a draining job finishes its own
// drain) and either a blob lingers or a held machine would now fit because a blob in its way has gone idle.
#pragma once
#ifdef OPXY_L2_DATA
#ifndef OPXY_L2_WIDE
#error "l2_data needs l2_wide (tooling/native.py check_l2_services)"
#endif
#include "L2Data.hpp"
#endif

namespace opxy { namespace platform { namespace l2_loader {

/// Local name for `unsigned` in residency of relocated machine code in L2.
typedef unsigned u32;
/// Local name for `unsigned short` in residency of relocated machine code in L2.
typedef unsigned short u16;

#ifdef OPXY_L2_WIDE
/// @brief Select unused banks for a single startup initialization after a controller reset.
/// @return Zero for a cold boot, partial status, or inaccessible wide banks. Never includes stock banks.
inline u32 startup_banks(u32 status, u32 power, u32 access, bool upper) {
    const u32 unavailable = power | (power >> 16) | access;
    if ((status & 0xffu) || (unavailable & 0x0cu)) return 0;
    return upper && !(unavailable & 0xf0u) ? 0xfcu : 0x0cu;
}
#endif

// The generated records (tooling/l2_loader.py records_text).
// DDR code or a constant table, its length and its offset in the blob (32-bit: a blob may be larger than 64 KiB in
// l2_wide's 256 KiB range; one larger than the largest range has no record, tooling/l2_loader.py).
/// The generated records (tooling/l2_loader.py records_text).
struct Segment { u32 source, bytes, offset; };

/// @var Segment::source
/// Start of a code or table range.

/// @var Segment::bytes
/// Number of bytes to copy.

/// @var Segment::offset
/// Destination relative to the arena allocation.

/// Method word redirected only after the copied instructions are visible.
struct Entry {
    u32 word, /**< Address of the method pointer to redirect. */
        original, /**< Original function address restored on eviction. */
        offset; /**< Entry point relative to the relocated code. */
};
/// One location to rebind after copying the selected code.
struct Patch { u32 offset, value; };

/// @var Patch::offset
/// Byte offset in the relocated code.

/// @var Patch::value
/// Halfword to write after copying.

/// A table address in the copied code: the halfword at offset gets the high (high != 0) or low half of the
///     blob's arena address + target (a copied table's byte).
struct Address { u32 offset, high, target; };

/// @var Address::offset
/// Byte offset of the halfword to fix up.

/// @var Address::high
/// Nonzero selects the high half of the address.

/// @var Address::target
/// Table offset relative to the arena allocation.

/// Relocatable machine code, its segment ranges and the patches needed after copying.
struct Blob {
    u32 number, /**< Layout number of the selected engine or send. */
        cls, /**< Zero for instrument code, one for a send. */
        bytes; /**< Total arena space needed for this machine. */
    u32 segments; /**< Number of disjoint code ranges in the blob. */
    const Segment* segment; /**< Source ranges to copy into the arena. */
    u32 entries; /**< Number of method pointers to redirect. */
    const Entry* entry; /**< Method bindings to swap after cache synchronization. */
    u32 patches; /**< Number of immediate halfword replacements. */
    const Patch* patch; /**< Halfword values applied to the relocated code. */
    u32 addresses; /**< Number of halfword references to copied tables. */
    const Address* address; /**< Table address fixups applied before dispatch. */
};
#ifdef OPXY_L2_WIDE
// The arena: stock's debug-log ring's range, then (l2_wide) L2 above stock's 256 KB (tooling/l2_loader.py arena), used
// only once L2Loader.cpp has checked it on this board (State::wide).
const u32 kRanges = 2;
#else
/// Independent address ranges available for executable copies.
const u32 kRanges = 1;   // the arena: stock's debug-log ring's range (tooling/l2_loader.py ARENA)
#endif
/// Half-open interval in the current backing storage.
struct Range {
    u32 start, /**< First usable byte in the verified arena range. */
        bytes; /**< Extent in arena bytes. */
};
// blob[] holds `count` pointers. A flexible array (GNU extension): with a declared bound of 1 the compiler may assume
// every index is 0 and test only the first blob (it did: the inlined find in the benchmark status).
/// Variable-length relocation catalog supplied by the linker.
struct Table {
    u32 count; /**< Number of blob pointers following the bounds table. */
    Range range[kRanges]; /**< Arena ranges available on the current hardware. */
    const Blob* blob[]; /**< Relocation records in layout order. */
};

/// No selection or assignment.
const u32 kNone = 0xffffffffu;
/// One shared voice adapter for split synths. The step chooses it from the selected engines.
const u32 kShared = 2;
/// The shared blob's number: LoadFile.hpp sdk_loaded_engine_id.
const u32 kSharedNumber = 0xfffffffeu;
/// Bytes in one cache line used for executable synchronization.
const u32 kLine = 32;
/// Eight engine selections followed by two send selections.
const u32 kSlots = 10;
/// Fixed upper bound on distinct relocatable machines.
const u32 kMaxBlobs = 128;
/// How the caller should continue after this service step.
enum Result : u32 {
    kDone = 0, /**< No further worker step is needed. */
        kAgain = 1, /**< Advance the job again while work is available. */
        kWait = 2  /**< Yield until an outstanding operation completes. */
};

/// @brief Map tracks zero through seven and the two sends onto the ten loader slots.
/// @param track Zero-based stock track index.
/// @return Residency slot, kNone for tracks without relocatable code.
inline u32 slot_of(u32 track) { return track < 8 ? track : track == 14 ? 8 : track == 15 ? 9 : kNone; }
/// @brief Distinguish instrument slots from the two send slots.
/// @param slot Slot within the owning table.
/// @return Zero for an instrument slot, one for a send.
inline u32 class_of(u32 slot) { return slot < 8 ? 0 : 1; }

/// What the state machine does to memory, so a host test can watch every write.
struct Platform {
    /// The audio task's block flag (0 / 0x1000).
    u32 (*flag)();
    /// One aligned vtable-word store, then SSYNC.
    void (*store)(u32 word, u32 value);
    /// DDR into the arena.
    void (*copy)(u32 to, u32 from, u32 bytes);
    /// A patch.
    void (*half)(u32 at, u16 value);
    /// Synchronize data and instruction caches before publishing executable addresses.
    void (*flush)(u32 first, u32 end);              // FLUSHINV lines, SSYNC, IFLUSH lines, SSYNC, CSYNC; then the
                                                    // branch predictor cleared (L2Loader.cpp clear_predictor)
    /// Check whether active voices can still reference this copy.
    bool (*in_use)(const Blob& blob);               // stock's state shows a voice or effect of its machine alive
};

// Counters (diagnostics, the profiling build's status line). misses: a selected machine that did not fit (of them
// fragmented: enough free bytes, not in one place; too_big: larger than either range); no_blob: a selection of a
// machine without a blob (it runs from DDR); forced: drains a benchmark-time load completed without block flips
// (L2Loader.cpp); longest: the longest job or synchronous run, in cycles.
// reconciled: tick differences acted on (a change the hook did not see); held: a selected machine left in DDR
// because every blob that could make room was in use; in_use_waits: checks that found a leaving blob in use (it
// lingers); kicks: jobs the tick posted for a lingering blob or a held machine; retried: of them, those for a held
// machine whose blocker went idle; readopted: lingering copies taken back when their machine was selected again.
/// Counters (diagnostics, the profiling build's status line).
struct Counters { u32 requests, /**< Selection changes submitted by the engine hook. */
    posts, /**< Cumulative posts since the last statistics reset. */
    jobs, /**< Cumulative jobs since the last statistics reset. */
    loads, /**< Completed code copies published to the audio path. */
    evictions, /**< Resident modules redirected to their DDR originals. */
    drains, /**< Waits for previously started audio work to stop using a copy. */
    misses, /**< Selections served from DDR because no resident copy was available. */
    fragmented, /**< Requests that fit the total free space but lacked a contiguous range. */
    too_big, /**< Blobs larger than the entire executable arena. */
    timeouts, /**< Cumulative timeouts since the last statistics reset. */
    skipped, /**< Cumulative skipped since the last statistics reset. */
                  no_blob, /**< Selected machines without relocatable code. */
                      forced, /**< Cumulative forced since the last statistics reset. */
                      longest, /**< Longest observed service interval. */
                      unchanged, /**< Reject a selection superseded while the worker was preparing a copy. */
                      reconciled, /**< Missed engine changes discovered by the background tick. */
                      held, /**< Input retained until its matching release. */
                      in_use_waits, /**< Delays caused by a voice retaining a reference to copied data. */
                      kicks, /**< Cumulative kicks since the last statistics reset. */
                      retried, /**< Cumulative retried since the last statistics reset. */
                      readopted; /**< Still-live copies restored without another copy or flush. */
                  };

// The loader's state (one instance, sdk_l2_state; read by the simulator).
/// Requested machines and copy lifetimes, retained between worker steps.
struct State {
    /// Each slot's latest machine number (kNone: none yet).
    volatile u32 wanted[kSlots];
    /// Bumped by every request: a miss is retried after a change.
    volatile u32 generation;
    /// A job is posted and has not started.
    volatile u32 pending;
    volatile u32 busy, /**< An earlier operation is still in progress. */
        sync; /**< Shared sync read at the point of use by residency of relocated machine code in L2. */       // the job is running; a synchronous load is running (see L2Loader.cpp)
    /// Each blob's arena address (0: not loaded).
    u32 at[kMaxBlobs];
    /// The last step that saw a slot select it (least recently selected = lowest).
    u32 used[kMaxBlobs];
    /// The generation of its last miss + 1 (0: none).
    u32 missed[kMaxBlobs];
    /// Re-pointed to DDR, its space not yet free.
    bool leaving[kMaxBlobs];
    u32 draining, /**< A retired copy must remain intact until the audio path releases it. */
        flips, /**< Observed changes of the audio block flag since retirement. */
        last; /**< Most recent observation for change detection. */     // waiting for the block flag: changes seen, the flag last read
    /// Monotonic counter used to compare update times.
    u32 clock;
    /// Number of blob pointers following the bounds table.
    Counters count;
    /// 0, or a slot + 1: the benchmark's synchronous load (L2Loader.cpp) serves that slot.
    u32 focus;
                                   // only and may evict what the other slots select (they reload on the next job)
    /// The generation it was held in + 1 (0: never): its miss is "held: in use".
    u32 held[kMaxBlobs];
    u32 seen[kSlots], /**< The current generation has already been observed. */
        seen_ticks[kSlots]; /**< Fixed storage for seen ticks in residency of relocated machine code in L2. */   // reconcile: the differing number last seen, and on how many ticks in a row
    /// A runtime blob being removed (remove): never loaded or re-adopted again.
    bool removing[kMaxBlobs];
    /// @var lingering
    /// Summary of a completed worker pass. A settled tick need not scan the catalog.
    /// @var check_held
    /// The last pass left a machine out only because blobs in use stood in its way. The tick then
    /// looks for them to go idle.
    bool lingering, check_held;
    /// Only split synths call the shared voice adapter. Whole machines have their own.
    bool uses_pool[kMaxBlobs];
#ifdef OPXY_L2_WIDE
    u32 wide;                      // the second range: 0 not checked yet, 1 usable, 2 refused (L2Loader.cpp wide_check)
#endif
#ifdef OPXY_L2_PLACEMENT
    u32 spread;                    // cache-aware placement on (see spread_place); 0: first fit, as without it
    u32 padded, fallbacks;         // bytes left free to place blobs for the cache; spread placements that fell back
#endif
#ifdef OPXY_L2_DATA
    data::Data data;               // l2_data: the data regions (L2Data.hpp), only in the data-only pages
#endif
};

/// @brief The primary range is always usable. The optional bank must pass the board check.
/// @param r The range, from 0.
/// @return Whether blobs may be placed in it.
#ifdef OPXY_L2_WIDE
inline bool usable(const State& s, u32 r) { return r == 0 || s.wide == 1; }
#else
inline bool usable(const State&, u32 r) { return r == 0; }
#endif

/// @brief Match the machine number and slot class against the relocation table.
/// @param t Read-only table borrowed for this call.
/// @param number Assignment in the current firmware layout.
/// @param cls Class of firmware object represented by this record.
/// @return Index of the matching code blob, kNone if absent.
inline u32 find(const Table& t, u32 number, u32 cls) {
    if (number == kNone) return kNone;
    for (u32 i = 0; i < t.count && i < kMaxBlobs; ++i)
        if (t.blob[i]->number == number && t.blob[i]->cls == cls) return i;
    return kNone;
}
/// @brief The blob whose copy in the arena holds an address, one that is leaving included.
/// @param s Current loader state.
/// @param t The table it works on.
/// @param pc The address.
/// @return Its record, or null.
inline const Blob* owner(const State& s, const Table& t, u32 pc) {
    for (u32 i = 0; i < t.count && i < kMaxBlobs; ++i)
        if (s.at[i] && pc - s.at[i] < t.blob[i]->bytes) return t.blob[i];
    return nullptr;
}

// Whether a request for the machine a slot already selects would change nothing: it has no blob, its blob is in
// the arena (and not leaving), or it missed since the last change (a job would miss again). A selected blob that is
// not in the arena for any other reason (evicted by the benchmark's synchronous load, a job that timed out, never
// loaded) is a change: the job is posted and loads it.
/// @brief Reject a selection superseded while the worker was preparing a copy.
/// @param s Read-only state borrowed for this call.
/// @param t Read-only table borrowed for this call.
/// @param slot Slot within the owning table.
/// @param number Assignment in the current firmware layout.
/// @return False if `s.wanted[slot] != number` or a subsequent check fails.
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
/// @brief Record the most recent engine change without copying code on the audio path.
/// @param s Live state used by residency of relocated machine code in L2.
/// @param t Read-only table borrowed for this call.
/// @param track Zero-based stock track index.
/// @param number Assignment in the current firmware layout.
/// @return False if `slot == kNone` or a subsequent check fails.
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
/// @brief Look for one free contiguous range, retaining copies that still have readers.
/// @param s Read-only state borrowed for this call.
/// @param t Read-only table borrowed for this call.
/// @param bytes Extent in bytes.
/// @param gone Borrowed gone for this call.
/// @return Start of a free span in the arena, zero when none fits.
inline u32 place(const State& s, const Table& t, u32 bytes, const bool* gone) {
    for (u32 r = 0; r < kRanges; ++r) {
        if (!usable(s, r)) continue;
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

#ifdef OPXY_L2_PLACEMENT
// Cache-aware placement (a profiling build's mixed workload switches it; docs/profiling.md#synths-together). The L1
// instruction cache is 16 KiB, 4-way, 32-byte lines: an address's set is its bits 5..11, its place modulo 4 KiB.
// Machines that play together collide when their hot code shares sets. With n blobs selected, the k-th in slot order
// (list position) is placed so that its entry (the audio word's function, where its render starts) sits at phase
// k * 4096 / n modulo 4 KiB, rounded down to a line: the entries spread evenly over the 128 sets.
const u32 kWay = 4096;
inline u32 phase_of(u32 k, u32 n) { return n ? (k * kWay / n) & ~(kLine - 1) : 0; }
// The blob start (a line) that puts its entry's line at `phase` modulo kWay.
inline u32 residue_of(const Blob& b, u32 phase) {
    const u32 anchor = b.entries ? b.entry[0].offset & ~(kLine - 1) : 0;
    return (phase - anchor) & (kWay - 1);
}
// The first place of `bytes` whose address is `residue` modulo kWay: in each free gap, the first such line after its
// start, so a blob leaves less than kWay bytes free before it (*padding). 0: none in any range.
inline u32 place_at(const State& s, const Table& t, u32 bytes, u32 residue, u32* padding) {
    for (u32 r = 0; r < kRanges; ++r) {
        if (!usable(s, r)) continue;
        u32 gap = (t.range[r].start + kLine - 1) & ~(kLine - 1);
        for (;;) {
            const u32 at = gap + ((residue - gap) & (kWay - 1));
            if (at + bytes > t.range[r].start + t.range[r].bytes) break;
            u32 clash = 0;
            for (u32 i = 0; i < t.count && i < kMaxBlobs; ++i) {
                if (!s.at[i]) continue;
                const u32 a = s.at[i], b = a + t.blob[i]->bytes;
                if (a < at + bytes && gap < b && b > clash) clash = b;
            }
            if (!clash) { *padding = at - gap; return at; }
            gap = (clash + kLine - 1) & ~(kLine - 1);
        }
    }
    return 0;
}
// Blob i, the k-th of n selected: its cache-aware place, else (fail-soft: the padded layout does not fit) first fit,
// as without the placement, counted in fallbacks.
inline u32 spread_place(State& s, const Table& t, u32 i, u32 k, u32 n) {
    u32 padding = 0;
    if (const u32 at = place_at(s, t, t.blob[i]->bytes, residue_of(*t.blob[i], phase_of(k, n)), &padding)) {
        s.padded += padding;
        return at;
    }
    ++s.fallbacks;
    return place(s, t, t.blob[i]->bytes, 0);
}
#endif

/// @brief Copy and relocate all segments before cache synchronization and publication.
/// @param s Live state used by residency of relocated machine code in L2.
/// @param t Read-only table borrowed for this call.
/// @param p Read-only platform borrowed for this call.
/// @param i Zero-based iteration position.
/// @param at Current position within the bounded range.
inline void load(State& s, const Table& t, const Platform& p, u32 i, u32 at) {
    const Blob& b = *t.blob[i];
    for (u32 k = 0; k < b.segments; ++k) p.copy(at + b.segment[k].offset, b.segment[k].source, b.segment[k].bytes);
    for (u32 k = 0; k < b.patches; ++k) p.half(at + b.patch[k].offset, static_cast<u16>(b.patch[k].value));
    for (u32 k = 0; k < b.addresses; ++k) {
        const u32 v = at + b.address[k].target;
        p.half(at + b.address[k].offset, static_cast<u16>(b.address[k].high ? v >> 16 : v & 0xffff));
    }
    p.flush(at, at + b.bytes);
    for (u32 k = 0; k < b.entries; ++k) p.store(b.entry[k].word, at + b.entry[k].offset);
    s.at[i] = at;
    ++s.count.loads;
}

/// @brief Select the same distinct machines for placement and retries, including the shared adapter.
/// @param s Current selections. Benchmark focus limits service to one slot.
/// @param t Live relocation table.
/// @param referenced Cleared flags, set here for every selected machine and its required adapter.
/// @param list Room for kSlots + 1 indices.
/// @return Number of indices in service order.
[[gnu::noinline]] inline u32 selection(const State& s, const Table& t, bool* referenced, unsigned char* list) {
    static_assert(kMaxBlobs <= 256, "service order stores byte indices");
    const u32 only = s.focus ? s.focus - 1 : kNone;
    u32 count = 0;
    bool pool = false;
    for (u32 k = 0; k < kSlots; ++k) {
        const u32 i = find(t, s.wanted[k], class_of(k));
        if (i == kNone || s.removing[i]) continue;
        if (only == kNone ? !referenced[i] : k == only) {
            list[count++] = i;
            pool |= s.uses_pool[i];
        }
        referenced[i] = true;
    }
    if (!pool) return count;
    const u32 shared = find(t, kSharedNumber, kShared);
    if (shared == kNone) return count;
    // A single engine may fit only if the adapter stays in DDR.
    const u32 room = t.range[0].bytes;
    const u32 bytes = t.blob[list[0]]->bytes;
    if (count == 1 && !usable(s, 1) && bytes <= room && t.blob[shared]->bytes > room - bytes) return count;
    for (u32 k = count; k; --k) list[k] = list[k - 1];
    list[0] = shared;
    referenced[shared] = true;
    return count + 1;
}

// One decision for blob i: the victims to re-point (gone[]), machines no slot selects (with a focus: any but the
// focus slot's) and not `busy`, least recently selected first. Returns the place it fits after they leave (0: a miss).
/// @brief Choose the next residency change with selected machines taking precedence.
/// @param s Read-only state borrowed for this call.
/// @param t Read-only table borrowed for this call.
/// @param i Zero-based iteration position.
/// @param referenced Borrowed referenced for this call.
/// @param busy Additional non-evictable blobs, or null if referenced already covers them.
/// @param only Restrict processing to the selected entry.
/// @param gone Borrowed gone for this call.
/// @return Decide with an explicit zero fallback.
inline u32 decide(const State& s, const Table& t, u32 i, const bool* referenced, const bool* busy, u32 only, bool* gone) {
    const u32 n = t.count < kMaxBlobs ? t.count : kMaxBlobs;
    const u32 bytes = t.blob[i]->bytes;
    for (u32 j = 0; j < n; ++j) gone[j] = false;
    for (;;) {
        u32 victim = kNone;
        for (u32 j = 0; j < n; ++j)
            // The shared blob stays while a machine it serves is wanted (in focus: the focus slot's).
            if (s.at[j] && !s.leaving[j] && (!busy || !busy[j]) && !(only != kNone ? j == i : referenced[j]) && !gone[j] &&
                !(referenced[j] && t.blob[j]->cls == kShared) &&
                (victim == kNone || s.used[j] < s.used[victim])) victim = j;
        if (victim == kNone) return 0;
        gone[victim] = true;
        if (const u32 fits = place(s, t, bytes, gone)) return fits;
    }
}

// One step of the job (background worker): at most one load or one eviction. kAgain: call again now; kWait: call
// again after the block flag may have changed; kDone: nothing more to do until the next request.
/// @brief Advance the loader job without reclaiming code still visible to a voice.
/// @param s Live state used by residency of relocated machine code in L2.
/// @param t Read-only table borrowed for this call.
/// @param p Read-only platform borrowed for this call.
/// @return KDone to finish, kAgain for immediate work or kWait for a block boundary.
inline Result step(State& s, const Table& t, const Platform& p) {
    const u32 n = t.count < kMaxBlobs ? t.count : kMaxBlobs;
    if (s.draining) {
        const u32 now = p.flag();
        if (now != s.last) { ++s.flips; s.last = now; }
        if (s.flips < 2) return kWait;
    }
    // Both a fresh drain and a later retry can reclaim a copy only after its last user
    // has gone. Check each resident once, including those that stay after this pass.
    bool referenced[kMaxBlobs], busy[kMaxBlobs];
    bool freed = false, lingering = false;
    for (u32 i = 0; i < n; ++i) {
        referenced[i] = false;
        busy[i] = s.at[i] && !s.removing[i] && p.in_use(*t.blob[i]);
        if (!s.leaving[i]) continue;
        if (busy[i]) { ++s.count.in_use_waits; lingering = true; continue; }
        s.leaving[i] = false;
        s.at[i] = 0;
        freed = true;
    }
    if (s.draining) {
        s.draining = 0;
        ++s.count.drains;
    } else if (freed) {
        s.generation = s.generation + 1;
    }
    const u32 generation = s.generation;
    bool held = false;
    unsigned char list[kSlots + 1];
    const u32 m = selection(s, t, referenced, list);
    const u32 only = s.focus ? s.focus - 1 : kNone;
    ++s.clock;
    for (u32 i = 0; i < n; ++i) if (referenced[i]) s.used[i] = s.clock;
    for (u32 k = 0; k < m; ++k) {
        const u32 i = list[k];
        // A miss is not retried until a request changes the picture, except by the benchmark's synchronous load
        // (focus), which may make room by evicting what the other slots select: a case that selects the machine its
        // slot already had, after a miss, still measures it from the arena when it fits there alone.
        if (s.missed[i] == generation + 1 && only == kNone) {
            held |= s.held[i] == generation + 1 && !s.at[i];
            continue;
        }
        if (s.at[i]) {
            if (!s.leaving[i]) continue;
            // Re-adoption: a lingering copy (its drain has passed: no drain runs here) selected again. Its bytes are
            // those of its load (complete and flushed); only the words change.
            const Blob& b = *t.blob[i];
            for (u32 e = 0; e < b.entries; ++e) p.store(b.entry[e].word, s.at[i] + b.entry[e].offset);
            s.leaving[i] = false;
            ++s.count.readopted;
            return kAgain;
        }
        const u32 bytes = t.blob[i]->bytes;
#ifdef OPXY_L2_PLACEMENT
        const u32 at = s.spread ? spread_place(s, t, i, k, m) : place(s, t, bytes, 0);
#else
        const u32 at = place(s, t, bytes, 0);
#endif
        if (at) {
            load(s, t, p, i, at);
            return kAgain;
        }
        bool gone[kMaxBlobs];
        const u32 fits = decide(s, t, i, referenced, busy, only, gone);
        if (!fits) {
            // A miss: the machine runs from DDR until a request changes the picture. Held: it would have fitted had
            // no blob been in use.
            s.missed[i] = generation + 1;
            ++s.count.misses;
            if (decide(s, t, i, referenced, nullptr, only, gone)) {
                held = true;
                s.held[i] = generation + 1;
                ++s.count.held;
                continue;
            }
            u32 free = 0;
            bool big = true;
            for (u32 r = 0; r < kRanges; ++r) {
                if (!usable(s, r)) continue;
                free += t.range[r].bytes;
                if (bytes <= t.range[r].bytes) big = false;
            }
            for (u32 j = 0; j < n; ++j)
                if (s.at[j] && referenced[j]) free -= t.blob[j]->bytes;
            if (big) ++s.count.too_big;
            else if (free >= bytes) ++s.count.fragmented;
            continue;
        }
        // Re-point every victim, then wait for two flips before their space is reused (the next steps load it).
        for (u32 j = 0; j < n; ++j) {
            if (!gone[j] || !s.at[j]) continue;
            const Blob& v = *t.blob[j];
            for (u32 e = 0; e < v.entries; ++e) p.store(v.entry[e].word, v.entry[e].original);
            s.leaving[j] = true;
            ++s.count.evictions;
        }
        s.draining = 1;
        s.flips = 0;
        s.last = p.flag();
        return kWait;
    }
    s.lingering = lingering;
    s.check_held = held;
    return kDone;
}

#ifdef OPXY_L2_PLACEMENT
// Every loaded blob re-pointed to DDR and leaving (the mixed workload's fresh start for each group, so its members are
// placed together): its space is freed by the next step after two flips, as for an eviction. Returns how many.
inline u32 release_all(State& s, const Table& t, const Platform& p) {
    const u32 n = t.count < kMaxBlobs ? t.count : kMaxBlobs;
    u32 released = 0;
    for (u32 j = 0; j < n; ++j) {
        if (!s.at[j] || s.leaving[j]) continue;
        const Blob& v = *t.blob[j];
        for (u32 e = 0; e < v.entries; ++e) p.store(v.entry[e].word, v.entry[e].original);
        s.leaving[j] = true;
        ++s.count.evictions;
        ++released;
    }
    if (released || s.draining) {
        s.draining = 1;
        s.flips = 0;
        s.last = p.flag();
    }
    return released;
}
#endif

// The slot a reconcile word belongs to: tracks 0-7, then sends 14 and 15.
/// @brief Convert a loader slot back to its track or send number.
/// @param slot Slot within the owning table.
/// @return Track 0 through 7 for instruments, 14 or 15 for sends.
inline u32 track_of(u32 slot) { return slot < 8 ? slot : slot + 6; }

// One background tick's comparison: `stock[k]` is the machine stock's own words name for slot k. A slot whose
// selection differs on two ticks in a row (not one: the hook records a change just before stock stores it) is
// requested as the hook would have. True when a job should be posted.
/// @brief Recover a missed selection after consecutive observations agree.
/// @param s Live state used by residency of relocated machine code in L2.
/// @param t Read-only table borrowed for this call.
/// @param stock Borrowed stock for this call.
/// @return Whether another loader job must be posted.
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

// Whether the tick should post a job: none while one is pending, running or draining. Then for a lingering blob (in
// use at its drain; a step frees it once idle), or for a held machine (a miss only blobs in use stood in the way of)
// that would fit now that what was in its way has gone idle: the generation is bumped so the job tries the misses
// again, as after a request. A held machine still blocked posts nothing.
/// @brief Schedule another pass only when the current worker can yield ownership.
/// @param s Live state used by residency of relocated machine code in L2.
/// @param t Read-only table borrowed for this call.
/// @param p Read-only platform borrowed for this call.
/// @return False if `s.draining || s.pending || s.busy || s.sync` or a subsequent check fails.
inline bool kick(State& s, const Table& t, const Platform& p) {
    if (s.draining || s.pending || s.busy || s.sync) return false;
    bool retry = false;
    if (s.check_held) {
        const u32 n = t.count < kMaxBlobs ? t.count : kMaxBlobs;
        // No benchmark focus here. Both selected machines and live voices pin their
        // copies, so one set covers both and only unselected copies need a voice check.
        bool keep[kMaxBlobs], gone[kMaxBlobs];
        for (u32 i = 0; i < n; ++i) keep[i] = false;
        unsigned char list[kSlots + 1];
        const u32 m = selection(s, t, keep, list);
        for (u32 i = 0; i < n; ++i)
            if (!keep[i] && s.at[i] && !s.leaving[i]) keep[i] = p.in_use(*t.blob[i]);
        for (u32 k = 0; k < m && !retry; ++k) {
            const u32 i = list[k];
            retry = s.held[i] == s.generation + 1 && !s.at[i] &&
                    (place(s, t, t.blob[i]->bytes, 0) || decide(s, t, i, keep, nullptr, kNone, gone));
        }
        if (retry) { s.generation = s.generation + 1; ++s.count.retried; }
    }
    if (!s.lingering && !retry) return false;
    s.pending = 1;
    ++s.count.kicks;
    return true;
}

// ------------------------------------------------------------------------------------------------- runtime blobs
// A machine loaded from a file while the OS runs (loadable/loadable.cpp.in) registers its blob here, so built-in and loaded
// machines share one path. The generated Table stays as the build made it; the loader works on a live copy in RAM
// (Live: a Table with room for kMaxBlobs): the generated blobs first (indices below `built`), then the runtime ones.
// On the audio processor both calls run where the job runs (bg_worker), between its steps, with the request's and the
// tick's threads held off, as they are. Preloading (--loadable-preload), the GUI processor's main task adds too, for the
// benchmark's synchronous loads; it posts no job and removes nothing.
//
// add: the record is checked against fixed bounds first: at most kMaxSegments segments, kMaxEntries entries,
// kMaxPatches patches and kMaxAddresses table addresses, every offset inside the blob, the blob no larger than the
// largest range, no second blob for its number and class, and room in the list (an entry a removal emptied is
// reused). The record and everything it points to must stay valid until it is removed. When a slot selects the
// machine already, *post asks the caller for a job, as a request would.
// remove: called again until it returns kGone. The first call re-points the blob's words to their originals and
// starts a drain, as an eviction does; it is never loaded or re-adopted again. A step frees its space once two block
// flips have passed, whatever stock's words say: the caller sees to it that nothing runs the machine, and a track or a
// send may have its number again by then, with a silent object. Then its entry is emptied and
// kGone says the memory behind its originals and its record may go. A generated blob is never removed.
const u32 kMaxSegments = 64, /**< Most segments one runtime blob may hold. */
    kMaxEntries = 16, /**< Most table words one runtime blob may point at its copy. */
    kMaxPatches = 4096, /**< Most displacement patches one runtime blob may hold. */
    kMaxAddresses = 1024; /**< Most in-blob addresses one runtime blob may hold. */
/// The table the loader works on: a Table with room for kMaxBlobs, in RAM.
struct Live {
    /// How many of its blobs the build made; the runtime ones follow.
    u32 built;
    /// The table, over the room its blob list can grow into.
    union {
        Table table; /**< The table itself. */
        unsigned char room[sizeof(Table) + kMaxBlobs * sizeof(const Blob*)]; /**< Its bytes, with that room. */
    };
};
/// @brief The table a live copy holds.
/// @param live The live copy.
/// @return Its table.
inline const Table& table_of(const Live& live) { return live.table; }
/// @brief An emptied entry: no number, so find never names it.
/// @return The one record every emptied entry points to.
inline const Blob& removed_blob() {
    static const Blob none = {kNone, kNone, 0, 0, nullptr, 0, nullptr, 0, nullptr, 0, nullptr};
    return none;
}
/// @brief Copies the generated table into the live one.
/// @param live The live copy.
/// @param t The generated table.
inline void start(Live& live, const Table& t) {
    const u32 n = t.count < kMaxBlobs ? t.count : kMaxBlobs;
    for (u32 r = 0; r < kRanges; ++r) live.table.range[r] = t.range[r];
    for (u32 i = 0; i < n; ++i) live.table.blob[i] = t.blob[i];
    live.built = n;
    live.table.count = n;
}
/// What add made of a blob.
enum Added : u32 {
    kAdded = 1, /**< It is in the table. */
    kInvalid = 2, /**< Its record breaks a bound. */
    kDuplicate = 3, /**< The table holds a blob for its number and class. */
    kFull = 4, /**< The table has no room. */
    kTooBig = 5 /**< It is larger than every range. */
};
/// @brief Whether a run of bytes lies inside a limit, without overflow.
/// @param offset Where it starts.
/// @param bytes How long it is.
/// @param limit The end it may not pass.
/// @return True when it does.
inline bool inside(u32 offset, u32 bytes, u32 limit) { return offset <= limit && bytes <= limit - offset; }
/// @brief Checks a runtime blob's record against the fixed bounds. It reads the record and the ranges, which nothing
///     changes, so it needs no lock: with thousands of patches it takes tens of microseconds.
/// @param blob The record.
/// @param t The table whose ranges it must fit.
/// @return 0, or the Added that refuses it.
inline u32 check(const Blob* blob, const Table& t) {
    if (!blob) return kInvalid;
    const Blob& b = *blob;
    if (b.number == kNone || b.cls > 1 || !b.bytes || (b.bytes & 1) || b.segments > kMaxSegments || !b.entries ||
        b.entries > kMaxEntries || b.patches > kMaxPatches || b.addresses > kMaxAddresses ||
        (b.segments && !b.segment) || !b.entry || (b.patches && !b.patch) || (b.addresses && !b.address))
        return kInvalid;
    u32 largest = 0;
    for (u32 r = 0; r < kRanges; ++r) largest = t.range[r].bytes > largest ? t.range[r].bytes : largest;
    if (b.bytes > largest) return kTooBig;
    for (u32 k = 0; k < b.segments; ++k)
        if (!b.segment[k].bytes || (b.segment[k].bytes & 1) || (b.segment[k].offset & 1) || (b.segment[k].source & 1) ||
            !inside(b.segment[k].offset, b.segment[k].bytes, b.bytes)) return kInvalid;
    for (u32 k = 0; k < b.entries; ++k)
        if ((b.entry[k].word & 3) || (b.entry[k].offset & 1) || b.entry[k].offset >= b.bytes) return kInvalid;
    for (u32 k = 0; k < b.patches; ++k)
        if ((b.patch[k].offset & 1) || !inside(b.patch[k].offset, 2, b.bytes) || b.patch[k].value > 0xffff) return kInvalid;
    for (u32 k = 0; k < b.addresses; ++k)
        if ((b.address[k].offset & 1) || !inside(b.address[k].offset, 2, b.bytes) || b.address[k].high > 1 ||
            b.address[k].target > b.bytes) return kInvalid;
    return 0;
}
/// @brief Enters a checked blob in the live table: short, for the caller holds the request's and the tick's threads off.
/// @param s The loader's state.
/// @param live The live table.
/// @param b The blob's record, which check accepted.
/// @param post Set when a slot selects the machine already, so a job should run.
/// @param uses_pool Whether this render callback needs the shared synth adapter.
/// @param entry Receives a one-based table index for status calls, zero on failure.
/// @return An Added.
inline u32 enter(State& s, Live& live, const Blob* b, bool* post, bool uses_pool, u32* entry) {
    Table& t = live.table;
    if (find(t, b->number, b->cls) != kNone) return kDuplicate;
    u32 i = kNone;
    for (u32 j = live.built; j < t.count && i == kNone; ++j)
        if (t.blob[j] == &removed_blob() && !s.at[j] && !s.leaving[j]) i = j;
    if (i == kNone) {
        if (t.count >= kMaxBlobs) return kFull;
        i = t.count;
    }
    s.at[i] = 0; s.leaving[i] = false; s.used[i] = 0; s.missed[i] = 0; s.held[i] = 0; s.removing[i] = false; s.uses_pool[i] = uses_pool;
    if (entry) *entry = i + 1;
    t.blob[i] = b;
    __asm__ __volatile__("" : : : "memory");   // the record before the count that shows it
    if (i == t.count) t.count = i + 1;
    for (u32 k = 0; k < kSlots; ++k) *post = *post || (s.wanted[k] == b->number && class_of(k) == b->cls);
    return kAdded;
}
/// @brief Adds a runtime blob to the live table: check, then enter.
/// @param s The loader's state.
/// @param live The live table.
/// @param b The blob's record.
/// @param post Set when a slot selects the machine already, so a job should run.
/// @param uses_pool Whether this render callback needs the shared synth adapter.
/// @param entry Receives a one-based table index for status calls, zero on failure.
/// @return An Added.
inline u32 add(State& s, Live& live, const Blob* b, bool* post, bool uses_pool = false, u32* entry = nullptr) {
    if (entry) *entry = 0;
    *post = false;
    const u32 why = check(b, live.table);
    return why ? why : enter(s, live, b, post, uses_pool, entry);
}
/// @brief Read residency in constant time. A removed or reused entry never reports a different machine.
/// @param s Live state on this processor.
/// @param t Live relocation table.
/// @param entry One-based index from add, or zero.
/// @param blob Record belonging to the slot.
/// @return 1 absent, 2 in L2, 3 in RAM, 4 in RAM after a miss.
inline u32 where(const State& s, const Table& t, u32 entry, const Blob* blob) {
    const u32 i = entry - 1;
    if (i >= t.count || t.blob[i] != blob) return 1;
    if (s.at[i] && !s.leaving[i]) return 2;
    return s.missed[i] == s.generation + 1 ? 4 : 3;
}
/// How far a removal is.
enum Removed : u32 {
    kGone = 1, /**< Nothing refers to the blob any more. */
    kRemoving = 2, /**< Its drain is still running: ask again. */
    kBuiltIn = 3 /**< The build made it: never removed. */
};
/// @brief Removes a runtime blob; called until it returns kGone.
/// @param s The loader's state.
/// @param live The live table.
/// @param number The machine's number.
/// @param cls The machine's class.
/// @param p Memory and flag access.
/// @return A Removed.
inline u32 remove(State& s, Live& live, u32 number, u32 cls, const Platform& p) {
    const Table& t = table_of(live);
    const u32 i = find(t, number, cls);
    if (i == kNone) return kGone;
    if (i < live.built) return kBuiltIn;
    s.removing[i] = true;
    if (s.at[i] && !s.leaving[i]) {
        const Blob& b = *t.blob[i];
        for (u32 e = 0; e < b.entries; ++e) p.store(b.entry[e].word, b.entry[e].original);
        s.leaving[i] = true;
        ++s.count.evictions;
        s.draining = 1;
        s.flips = 0;
        s.last = p.flag();
        return kRemoving;
    }
    if (s.at[i]) return kRemoving;   // leaving: a step frees its space once its drain is over
    live.table.blob[i] = &removed_blob();
    s.removing[i] = false;
    return kGone;
}

#ifdef OPXY_L2_DATA
// ------------------------------------------------------------------------------------------------ l2_data (L2Data.hpp)
// The 63 KiB arena and wide page are for code. Sends use [buffer_floor, kTop) in the data pages.
// Neither planner reads the other planner's records.
//
// One send, one object: stock keeps one effect object per send and builds a newly selected effect in that slot only
// once the old one has faded out, so the new object's init (the only thing that takes the send's new region) runs after
// the old object's last process call. Traced on the 1.2.1 image: the audio mixer 8d510760 (its only caller the L1
// audio callback at 11a02b3a) first walks tracks 0-15 (8d5108f6..8d510934) and, for a send (14, 15) whose requested
// effect (84042700 + 4t) is neither none (0x13) nor current (8404cb38 + 4t), builds it only once |gain| (8404caf8 + 4t)
// <= 0x346dc (about -80 dB); the build (8d51251c) is create_send_fx 8d506f10, the effect's factory run in the track's
// one 480-byte slot (84c66b9c + 480t, over the old object, no destructor) with fx_object[t] (11b01d88 + 4t) set to it,
// then init (vtable +0x14, 8d512542), then current = requested (8d512548). create_send_fx has no other caller. Only
// after that loop does the same mixer call process the sends (8d50f594, from 8d5116a0 and 8d511908) through
// fx_object[t], so the old object's last process was in an earlier block, and it is never called again. A send's new region may therefore overlap its own leaving regions; it never
// overlaps the other send's regions, offered, taken or leaving. So switching a send from one large buffer to another
// gets L2 at once, the old region's fade notwithstanding.
//
// The highest place of `bytes` in [buffer_floor, kTop) whose address is `residue` modulo kWay (kNone: any line), clear of
// every region of another track; 0: none. Region `self` is the one being placed (its track names its send).
inline u32 data_place(const State& s, u32 bytes, u32 residue, u32 self) {
    const u32 mine = s.data.region[self].track;
#ifdef OPXY_MULTI_LFO_FAST
    const u32 floor = data::buffer_floor(s.data);
#else
    const u32 floor = data::kFloor;
#endif
    if (!bytes || bytes > data::kTop - floor) return 0;
    u32 end = data::kTop;
    for (;;) {
        if (end < floor || end - floor < bytes) return 0;
        u32 at = (end - bytes) & ~(kLine - 1);
        if (residue != kNone) at -= (at - residue) & (data::kWay - 1);
        if (at < floor || at > end) return 0;
        u32 low = kNone;                 // the lowest start of anything in the way
        for (u32 k = 0; k < data::kRegions; ++k) {
            const data::Region& r = s.data.region[k];
            if (k == self || r.state == data::kFree || r.track == mine) continue;
            if (r.base < at + bytes && at < r.base + r.bytes && r.base < low) low = r.base;
        }
        if (low == kNone) return at;
        end = low;
    }
}

// The line phase modulo kWay farthest (circularly) from the start of every placed region of another track than
// region `self`'s (its own send's do not run beside it); 0 with none. At most kRegions - 1 starts: sorted, then the
// middle of the widest gap between neighbours, so a few dozen operations (the phases a line apart are not scanned).
inline u32 data_phase(const State& s, u32 self) {
    const u32 mine = s.data.region[self].track;
    u32 phase[data::kRegions], n = 0;
    for (u32 k = 0; k < data::kRegions; ++k) {
        const data::Region& r = s.data.region[k];
        if (k == self || r.state == data::kFree || r.track == mine) continue;
        const u32 p = r.base & (data::kWay - 1) & ~(kLine - 1);
        u32 j = n++;
        while (j && phase[j - 1] > p) { phase[j] = phase[j - 1]; --j; }
        phase[j] = p;
    }
    if (!n) return 0;
    u32 best = 0, distance = 0;
    for (u32 i = 0; i < n; ++i) {
        const u32 from = phase[i], gap = i + 1 < n ? phase[i + 1] - from : data::kWay - from + phase[0];
        const u32 half = (gap / 2) & ~(kLine - 1);
        if (half > distance || !i) { distance = half; best = (from + half) & (data::kWay - 1); }
    }
    return best;
}

// Region k (its bytes set, its state free): its place, cache-aware, else the highest free line (counted); 0: none.
inline u32 data_put(State& s, u32 k) {
    const u32 bytes = s.data.region[k].bytes;
    u32 at = data_place(s, bytes, data_phase(s, k), k);
    if (!at) {
        at = data_place(s, bytes, kNone, k);
        if (at) ++s.data.count.fallbacks;
    }
    if (at && (!s.data.count.lowest || at < s.data.count.lowest)) s.data.count.lowest = at;
    return at;
}

// The split as loaded: every code range of the build's records ends at or below kFloor, where the buffers start
// (tooling/l2_loader.py check_split makes it so). If not, the board refuses data placement (L2Loader.cpp data_check):
// every buffer stays on stock's scratch and code is unaffected.
inline bool data_split_ok(const Table& t) {
    for (u32 r = 0; r < kRanges; ++r)
        if (t.range[r].bytes && t.range[r].start + t.range[r].bytes > data::kFloor) return false;
    return true;
}

// The device glue's gate (L2Loader.cpp: the hook and the tick): a send's selection not yet offered.
inline bool data_wants(const State& s, u32 track, u32 number) {
    return (track == 14 || track == 15) && s.data.asked[track - 14] != number;
}
// The tick's late offer for send `track`: the loader's own selection of it (after reconcile) when the hook did not
// offer it; kNone: nothing to offer.
inline u32 data_late(const State& s, u32 track) {
    const u32 number = s.wanted[slot_of(track)];
    return number != kNone && data_wants(s, track, number) ? number : kNone;
}

inline u32 data_bytes(const data::Effects& e, u32 number) {
    if (number == kNone || !number) return 0;
    for (u32 k = 0; k < e.count; ++k)
        if (e.effect[k].id && static_cast<u32>(reinterpret_cast<__UINTPTR_TYPE__>(e.effect[k].id)) == number) return e.effect[k].bytes;
    return 0;
}

// A send selects effect `number` (the hook, or the tick for a selection the hook did not see), interrupts masked;
// `current` is stock's current effect on the send. What was offered to the send for another effect leaves; a leaving
// region for this one is taken back; else, unless the effect is already the send's object (current: no init will come
// to take a region, so none is offered), a region is offered for its buffer. Offers no init has taken yet (the other
// send's) are placed again with it, largest first. Bounded: at most kRegions regions placed, each a fixed number of
// passes over the kRegions records (data_place: at most kRegions tries, twice; data_phase: a sort of three).
inline void data_offer(State& s, const data::Effects& e, u32 track, u32 number, u32 current) {
    data::Data& d = s.data;
    if (track != 14 && track != 15) return;
    d.asked[track - 14] = number;
    ++d.count.offers;
    for (u32 k = 0; k < data::kRegions; ++k) {
        data::Region& r = d.region[k];
        if (r.state == data::kOffered && r.track == track) {
            if (r.number == number) return;                       // unchanged
            r.state = data::kLeaving; r.seen = 0;                // its effect may still run: freed by data_release
        }
    }
    for (u32 k = 0; k < data::kRegions; ++k) {
        data::Region& r = d.region[k];
        if (r.state == data::kLeaving && r.track == track && r.number == number) {
            r.state = data::kOffered; r.seen = 0;
            ++d.count.readopted;
            return;
        }
    }
    const u32 bytes = data_bytes(e, number);
    if (!bytes) { if (number != kNone && number) ++d.count.no_buffer; return; }
    if (d.ready != 1) { ++d.count.refused; return; }
    if (current == number) { ++d.count.built; return; }
    u32 slot = kNone;
    for (u32 k = 0; k < data::kRegions && slot == kNone; ++k) if (d.region[k].state == data::kFree) slot = k;
    if (slot == kNone) { ++d.count.full; return; }
    data::Region& fresh = d.region[slot];
    fresh.track = track; fresh.number = number; fresh.bytes = bytes; fresh.base = 0;
    fresh.taken = 0; fresh.seen = 0; fresh.flag = 0; fresh.since = 0;
    // The offers to place: this one and any not taken yet, largest first (each freed while they are placed).
    u32 order[data::kRegions], m = 0;
    for (u32 k = 0; k < data::kRegions; ++k) {
        data::Region& r = d.region[k];
        if (k != slot && !(r.state == data::kOffered && !r.taken)) continue;
        r.state = data::kFree;
        u32 j = m++;
        while (j && d.region[order[j - 1]].bytes < r.bytes) { order[j] = order[j - 1]; --j; }
        order[j] = k;
    }
    // Counted once: the new offer placed or missed; an earlier offer placed again counts only if it lost its place.
    for (u32 j = 0; j < m; ++j) {
        data::Region& r = d.region[order[j]];
        const u32 at = data_put(s, order[j]);
        const bool fresh = order[j] == slot;
        if (at) { r.base = at; r.state = data::kOffered; if (fresh) ++d.count.placed; }
        else { r.base = 0; ++(fresh ? d.count.misses : d.count.displaced); }
    }
}

// The effect's init on send `track` (audio task): the region offered to it, taken (it never moves again), or 0. An init
// that finds none (stock's engine reset re-inits the object still fading out while its region leaves) moves the object
// to scratch: its leaving region is no longer its, so it is marked untaken, and if the send selects the effect again
// the region taken back is an untaken offer, freed by data_release once the effect is current (no init will take it).
inline u32 data_take(State& s, u32 track, u32 number) {
    for (u32 k = 0; k < data::kRegions; ++k) {
        data::Region& r = s.data.region[k];
        if (r.state == data::kOffered && r.track == track && r.number == number) {
            r.taken = 1;
            ++s.data.count.taken;
            return r.base;
        }
    }
    for (u32 k = 0; k < data::kRegions; ++k) {
        data::Region& r = s.data.region[k];
        if (r.state == data::kLeaving && r.track == track && r.number == number) r.taken = 0;
    }
    ++s.data.count.scratch;
    return 0;
}

/// Claim a file effect's buffer at init. The file supplies its size only here.
/// Stock has already installed the new method table but may still report the old effect number.
/// Runs on the audio task with interrupts masked. Checks only the four fixed records, without
/// moving another send, touching buffer contents or requesting memory from the heap.
/// @param s Loader state for this processor.
/// @param track Send 14 or 15.
/// @param owner Current send object's method table.
/// @param bytes Requested buffer size in whole words, expressed in bytes.
/// @return Buffer address or zero to use stock scratch.
inline u32 data_file_take(State& s, u32 track, u32 owner, u32 bytes) {
    data::Data& d = s.data;
    if (d.ready != 1 || (track != 14 && track != 15) || !owner ||
        !bytes || (bytes & 3) || bytes > data::kTop - data::kFloor) return 0;
#ifdef OPXY_MULTI_LFO_FAST
    if (bytes > data::kTop - data::buffer_floor(d)) return 0;
#endif
    u32 slot = kNone;
    for (u32 k = 0; k < data::kRegions; ++k) {
        data::Region& r = d.region[k];
        if (r.state == data::kFile && r.track == track) {
            // Re-init or replacement in the same physical send slot. Its last process call is over.
            if (r.number == owner && r.bytes == bytes) { r.seen = 0; return r.base; }
            r.state = data::kFree;
            slot = k;
            break;
        }
        if (slot == kNone && r.state == data::kFree) slot = k;
    }
    if (slot == kNone) { ++d.count.full; return 0; }
    data::Region& r = d.region[slot];
    r = data::Region{};
    r.track = track; r.number = owner; r.bytes = bytes;
    const u32 at = data_put(s, slot);
    if (!at) { ++d.count.misses; r.bytes = 0; return 0; }
    r.base = at; r.taken = 1; r.state = data::kFile;
    ++d.count.placed; ++d.count.taken;
    return at;
}

// The tick (interrupts masked): each leaving region is freed once `alive` (stock's words: the effect requested or
// current on its track) has been false on two calls with a block boundary between them (the audio task's block flag
// changed, or `settle` cycles passed: a block takes far less), so no process call that read its address still runs.
// Any sign of life starts the wait again. An offer no init took is freed the same way once `built` (stock's current
// effect on its track is its effect) has held on two calls with a block boundary between: the object was built
// without it (on scratch: an init that ran before the offer), so nothing will take it and it would only keep the
// other send out. Returns how many it freed.
inline u32 data_release(State& s, bool (*alive)(u32 track, u32 number), bool (*built)(u32 track, u32 number), u32 flag,
                        u32 now, u32 settle, bool (*owns_file)(u32, u32) = nullptr) {
    u32 freed = 0;
    for (u32 k = 0; k < data::kRegions; ++k) {
        data::Region& r = s.data.region[k];
        const bool orphan = r.state == data::kOffered && !r.taken;
        if (r.state == data::kFile) {
            if (!owns_file || owns_file(r.track, r.number)) { r.seen = 0; continue; }
        } else {
            if (r.state != data::kLeaving && !orphan) continue;
            if (orphan ? !built(r.track, r.number) : alive(r.track, r.number)) { r.seen = 0; continue; }
        }
        if (!r.seen) { r.seen = 1; r.flag = flag; r.since = now; continue; }
        if (r.flag == flag && now - r.since < settle) continue;
        r.state = data::kFree; r.base = 0; r.bytes = 0; r.taken = 0; r.seen = 0;
        ++(orphan ? s.data.count.orphaned : s.data.count.released);
        ++freed;
    }
    return freed;
}

// The benchmark's effect runs (interrupts masked; on the board that runs the diagnostic): a region placed as a send's
// would be, for the run alone, given back after it. Returns its address, 0 with *status why not (1 in L2; 3 it did
// not fit; 6 the spare L2 is refused on this board; 7 no free region record).
inline u32 data_borrow(State& s, u32 bytes, u32* status) {
    data::Data& d = s.data;
    if (d.ready != 1) { *status = 6; return 0; }
    u32 slot = kNone;
    for (u32 k = 0; k < data::kRegions && slot == kNone; ++k) if (d.region[k].state == data::kFree) slot = k;
    if (slot == kNone) { *status = 7; return 0; }
    data::Region& r = d.region[slot];
    r.track = data::kBench; r.number = 0; r.bytes = bytes; r.taken = 1; r.seen = 0;
    const u32 at = data_put(s, slot);
    if (!at) { r.bytes = 0; *status = 3; return 0; }
    r.base = at; r.state = data::kBorrowed;
    *status = 1;
    return at;
}
inline void data_give_back(State& s, u32 base) {
    for (u32 k = 0; k < data::kRegions; ++k) {
        data::Region& r = s.data.region[k];
        if (r.state == data::kBorrowed && r.base == base) { r.state = data::kFree; r.base = 0; r.bytes = 0; r.taken = 0; }
    }
}
#endif

}}}
