// Host test of the l2_loader capability's state machine (L2Loader.hpp) against a simulated memory: random blobs, random
// selections on the ten slots, the block flag flipped between steps. After every step: vtable words name either
// their DDR original or a loaded blob's copy; loaded blobs lie in the arena and do not overlap; their bytes are the
// segments plus the patches; nothing is written outside the arena or into a blob's space before two flips have
// passed since it was re-pointed; no vtable word names the arena while a byte written there is not yet flushed
// (every line a load wrote is flushed before its words are stored); and when the job is done every selected machine is loaded or counted as a miss.
// In use: with machines alive (a voice or an effect of theirs, as stock's state would show), no live machine's blob
// is ever chosen to make room or freed, a newcomer that only a live blob could make room for is held, and the
// background tick's reconcile requests a difference seen on two ticks in a row and only then. Re-adoption: a
// lingering copy selected again is taken back (words only, its bytes those of its load), never while it drains.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <vector>
#include "L2Loader.hpp"

namespace ll = opxy::platform::l2_loader;
using ll::u32;
using ll::u16;

namespace {
void require(bool ok, const char* message) {
    // What passed so far reaches the test before the failure (stdout flushed first, whatever the C runtime does).
    if (!ok) { std::fflush(stdout); std::fprintf(stderr, "%s\n", message); std::fflush(stderr); std::exit(1); }
}
u32 rng = 12345;
u32 next() { rng = rng * 1103515245u + 12345u; return rng >> 8; }

const u32 kA0 = 0x08025000, kA0n = 0xfc00;   // tooling/l2_loader.py ARENA: one range
// With l2_wide (compiled a second time, -DOPXY_L2_WIDE): the second range, checked usable (State::wide 1).
const u32 kA1 = 0x08040000, kA1n = 0x40000;
#ifdef OPXY_L2_WIDE
#define WIDE_ON() (s.wide = 1)
#else
#define WIDE_ON() ((void)0)
#endif
const u32 kDdr = 0x8d100000, kDdrn = 0x200000, kVt = 0x8d300000, kVtn = 0x1000;
// Halfwords by address: flat arrays for the scenario's regions (the arenas, the blobs' DDR sources, the vtable
// words), a map for anything else (a stray write lands there and is counted by check_write).
struct Memory {
    struct Region { u32 start; std::vector<u16> half; };
    std::vector<Region> regions;
    std::map<u32, u16> other;
    // The arena ranges first (Dirty uses only those).
    explicit Memory(u32 count = 4) {
        const u32 spans[][2] = {{kA0, kA0n}, {kA1, kA1n}, {kDdr, kDdrn}, {kVt, kVtn}};
        for (u32 r = 0; r < count; ++r) regions.push_back({spans[r][0], std::vector<u16>(spans[r][1] / 2, 0)});
    }
    u16& operator[](u32 a) {
        require(!(a & 1), "an odd halfword address");   // the loader moves whole halfwords: every address is even
        for (auto& r : regions)
            if (a - r.start < 2 * r.half.size()) return r.half[(a - r.start) / 2];
        return other[a];
    }
};
Memory mem;
u32 flagv = 0;
u32 since[ll::kMaxBlobs];              // flips since the blob was re-pointed (while leaving)
std::vector<ll::Blob> blobs;
std::vector<std::vector<ll::Segment>> segs;
std::vector<std::vector<ll::Entry>> ents;
std::vector<std::vector<ll::Patch>> pats;
ll::State s;
ll::Table* table;
u32 writes_outside = 0, early_writes = 0, refused_writes = 0;

// The second range is arena only while the loader has it marked usable (State::wide 1); refused (2), any write or
// blob there is outside the arena.
bool in_range(u32 a, u32 bytes) {
#ifdef OPXY_L2_WIDE
    if (s.wide == 1 && a >= kA1 && a + bytes <= kA1 + kA1n) return true;
#endif
    return a >= kA0 && a + bytes <= kA0 + kA0n;
}
bool in_arena(u32 a) { return in_range(a, 1); }
// Arena halfwords written and not yet flushed: a flag per halfword of the arena ranges, and how many are set.
struct Dirty {
    Memory flags{2};   // the two arena ranges' layout: nonzero = dirty
    u32 count = 0;
    bool empty() const { return count == 0; }
    void mark(u32 a) { u16& f = flags[a]; if (!f) { f = 1; ++count; } }
    void clear(u32 first, u32 end) {
        for (u32 r = 0; r < 2; ++r) {
            auto& g = flags.regions[r];
            const u32 lo = first > g.start ? first : g.start, top = g.start + 2 * static_cast<u32>(g.half.size());
            const u32 hi = end < top ? end : top;
            for (u32 a = lo & ~1u; a < hi; a += 2) { u16& f = g.half[(a - g.start) / 2]; if (f) { f = 0; --count; } }
        }
    }
};
Dirty dirty;
u32 unflushed_stores = 0, flush_misaligned = 0;
void check_write(u32 a) {
#ifdef OPXY_L2_WIDE
    if (s.wide != 1 && a >= kA1 && a < kA1 + kA1n) ++refused_writes;
#endif
    if (!in_arena(a)) { ++writes_outside; return; }
    dirty.mark(a);
    for (u32 i = 0; i < table->count; ++i)
        if (s.leaving[i] && a >= s.at[i] && a < s.at[i] + table->blob[i]->bytes) ++early_writes;
}
u32 f_flag() { return flagv; }
void f_store(u32 w, u32 v) {
    if (in_arena(v) && !dirty.empty()) ++unflushed_stores;   // a word names the arena before its bytes are flushed
    mem[w] = v & 0xffff; mem[w + 2] = v >> 16;
}
void f_copy(u32 to, u32 from, u32 n) { for (u32 i = 0; i < n; i += 2) { check_write(to + i); mem[to + i] = mem[from + i]; } }
void f_half(u32 at, u16 v) { check_write(at); mem[at] = v; }
void f_flush(u32 first, u32 end) {
    // The platform flushes whole 32-byte lines from first's line up to end (L2Loader.cpp flush).
    if (first % 32 || end % 32) ++flush_misaligned;
    dirty.clear(first & ~31u, end);
}
bool alive[256];                       // machine numbers with a voice or effect alive (stock's state, simulated)
bool f_in_use(const ll::Blob& b) { return alive[b.number & 255]; }
const ll::Platform plat = {f_flag, f_store, f_copy, f_half, f_flush, f_in_use};

u32 word(u32 a) { return mem[a] | static_cast<u32>(mem[a + 2]) << 16; }
u32 rr = 0;
u32 round_robin() { return rr++; }

void flip() {
    flagv ^= 0x1000;
    for (u32 i = 0; i < table->count; ++i) if (s.leaving[i]) ++since[i];
}

// Per blob and halfword of its copy: the DDR address it copies from, kPatch | value for a patched one, or kUnknown
// (gaps between segments). Built once per blob: its segments and patches never change.
const u32 kUnknown = 0xffffffffu, kPatch = 0x00010000u;   // below every address the scenario uses
std::map<const ll::Blob*, std::vector<u32>> expected;
std::vector<u32>& expected_from(const ll::Blob& b) {
    std::vector<u32>& from = expected[&b];
    if (!from.empty()) return from;
    from.assign(b.bytes / 2, kUnknown);
    for (u32 k = 0; k < b.segments; ++k)
        for (u32 h = 0; h < b.segment[k].bytes; h += 2) from[(b.segment[k].offset + h) / 2] = b.segment[k].source + h;
    for (u32 k = 0; k < b.patches; ++k) from[b.patch[k].offset / 2] = kPatch | b.patch[k].value;
    return from;
}

void invariants() {
    // By the table's index: a runtime blob (section 8) may sit at another index than its place in `blobs`.
    for (u32 i = 0; i < table->count; ++i) {
        const ll::Blob& b = *table->blob[i];
        for (u32 e = 0; e < b.entries; ++e) {
            const u32 w = word(b.entry[e].word);
            if (s.at[i] && !s.leaving[i]) require(w == s.at[i] + b.entry[e].offset, "a loaded blob's word is not its copy");
            else require(w == b.entry[e].original, "a word names an unloaded copy");
        }
        if (!s.at[i]) continue;
        const u32 a = s.at[i];
        require(a % 32 == 0 && in_range(a, b.bytes), "a blob outside the arena");
        for (u32 j = i + 1; j < table->count; ++j)
            if (s.at[j]) require(s.at[j] + table->blob[j]->bytes <= a || a + b.bytes <= s.at[j], "two blobs overlap");
        if (s.leaving[i]) continue;
        // Each known halfword: the segment's DDR source, or a patch (patches applied last, as the loader does).
        std::vector<u32>& from = expected_from(b);
        for (u32 h = 0; h < b.bytes / 2; ++h) {
            const u32 f = from[h];
            if (f == kUnknown) continue;
            const u16 want = f < 0x00020000u ? static_cast<u16>(f) : mem[f];
            require(mem[a + 2 * h] == want, "a loaded blob's bytes differ");
        }
    }
    require(refused_writes == 0, "a write into the second range while it is refused");
    require(writes_outside == 0, "a write outside the arena");
    require(early_writes == 0, "a write into a blob's space before two flips");
    require(unflushed_stores == 0, "a vtable word named the arena before every written line was flushed");
    require(flush_misaligned == 0, "a flush not on whole cache lines");
}

void build(u32 count) {
    expected.clear();   // expected_from builds each blob's table again from the new blobs
    blobs.assign(count, ll::Blob());
    segs.assign(count, {}); ents.assign(count, {}); pats.assign(count, {});
    u32 ddr = kDdr;
    for (u32 i = 0; i < count; ++i) {
        // Mostly small blobs, some large, one larger than either range.
        u32 bytes = i == count - 1 ? 0x10000 : (next() % 10 == 0 ? 0x4000 + next() % 0x6000 : 0x400 + next() % 0x2400);
        bytes = (bytes + 31) & ~31u;
        const u32 nseg = 1 + next() % 3;
        u32 off = 0;
        for (u32 k = 0; k < nseg; ++k) {
            const u32 n = (((bytes - off) / (nseg - k)) & ~31u) - 32;
            ll::Segment sg = {ddr, static_cast<u16>(n), static_cast<u16>(off)};
            for (u32 h = 0; h < n; h += 2) mem[ddr + h] = static_cast<u16>(next());
            ddr += n + 64;
            segs[i].push_back(sg);
            off += n + 32;
        }
        for (u32 k = 0; k < 4; ++k) {
            const u32 o = (next() % (bytes / 2)) * 2;
            bool dup = false;
            for (auto& p : pats[i]) dup |= p.offset == o;
            if (!dup) pats[i].push_back({static_cast<u16>(o), static_cast<u16>(next())});
        }
        const u32 original = segs[i][0].source + 4;
        ents[i].push_back({kVt + 16 * i, original, 4});
        f_store(kVt + 16 * i, original);
        blobs[i] = {i < 12 ? 40 + i : 60 + i, i < 12 ? 0u : 1u, bytes, static_cast<u32>(segs[i].size()), segs[i].data(),
                    1, ents[i].data(), static_cast<u32>(pats[i].size()), pats[i].data(), 0, nullptr};
    }
    table = static_cast<ll::Table*>(std::malloc(sizeof(ll::Table) + count * sizeof(void*)));
    table->count = count;
    table->range[0] = {kA0, kA0n};
#ifdef OPXY_L2_WIDE
    table->range[1] = {kA1, kA1n};
#endif
    for (u32 i = 0; i < count; ++i) table->blob[i] = &blobs[i];
}

// After every step: a blob that started leaving was not alive when it was chosen, and a blob whose space was freed
// was not alive then, but for one being removed, whose caller has stopped it.
u32 live_violations = 0;
ll::State before_step;
void live_check() {
    for (u32 i = 0; i < table->count; ++i) {
        const bool live = alive[table->blob[i]->number & 255];
        if (!before_step.leaving[i] && s.leaving[i] && live) ++live_violations;
        if (before_step.at[i] && !s.at[i] && live && !before_step.removing[i]) ++live_violations;
    }
    require(live_violations == 0, "a live machine's blob was chosen or freed");
}
// Fresh state: nothing loaded, every word on its DDR original, nothing alive.
void reset() {
    std::memset(&s, 0, sizeof s); WIDE_ON();
    for (u32 k = 0; k < ll::kSlots; ++k) s.wanted[k] = ll::kNone;
    for (u32 i = 0; i < blobs.size(); ++i) { f_store(ents[i][0].word, ents[i][0].original); since[i] = 0; }
    for (u32 m = 0; m < 256; ++m) alive[m] = false;
}
// Runs the job to completion as bg_worker would, flipping the flag while it waits.
void job() {
    for (u32 guard = 0; guard < 10000; ++guard) {
        before_step = s;
        const u32 r = ll::step(s, *table, plat);
        invariants();
        live_check();
        if (r == ll::kDone) {
            // Cross-check the worker summary against the full scans the tick used to make.
            bool lingering = false, held = false;
            for (u32 i = 0; i < table->count; ++i) {
                lingering |= s.leaving[i];
                held |= s.held[i] == s.generation + 1 && !s.at[i];
            }
            require(lingering == s.lingering, "lost track of a lingering copy");
            if (!s.focus) require(!held || s.check_held, "a held engine will never be retried");
            return;
        }
        if (r == ll::kWait) flip();
    }
    require(false, "the job did not finish");
}

#ifdef OPXY_L2_PLACEMENT
// Cache-aware placement (OPXY_L2_PLACEMENT, a profiling build's mixed workload): with it on, the k-th of n selected
// blobs has its entry's line at k * 4096 / n modulo 4 KiB, with less than 4 KiB left free before it; when the padded
// layout does not fit it falls back to first fit (counted); every invariant above holds under random pressure with it
// on; and release_all frees every loaded blob, so a fresh selection is placed together.
void placement(const u32* tracks) {
    // 1. The phases, for one to five small instrument blobs on slots 0.., each set alone.
    u32 checked = 0;
    for (u32 round = 0; round < 400; ++round) {
        reset();
        s.spread = 1;
        const u32 n = 1 + next() % 5;
        u32 chosen[5], m = 0;
        while (m < n) {
            const u32 i = next() % 12;
            bool dup = blobs[i].bytes > 0x2800;
            for (u32 j = 0; j < m; ++j) dup |= chosen[j] == i;
            if (!dup) chosen[m++] = i;
        }
        for (u32 k = 0; k < n; ++k) ll::request(s, *table, tracks[k], blobs[chosen[k]].number);
        s.pending = 0;
        const u32 padded = s.padded, fallbacks = s.fallbacks;
        job();
        require(s.padded - padded < 4096 * n, "a placement left 4 KiB or more free before a blob");
        if (s.fallbacks != fallbacks) continue;
        for (u32 k = 0; k < n; ++k) {
            const u32 i = chosen[k];
            require(s.at[i] != 0, "a spread blob was not loaded");
            require(((s.at[i] + (ents[i][0].offset & ~31u)) & 4095) == ll::phase_of(k, n), "an entry off its phase");
        }
        ++checked;
    }
    require(checked > 300, "the phases were seldom checked");
    // 2. Fail-soft: a range just large enough for a blob at its start, its phase elsewhere: first fit, counted.
    reset();
    const u32 i = 0, bytes = (blobs[i].bytes + 31) & ~31u;
    ll::Table* small = static_cast<ll::Table*>(std::malloc(sizeof(ll::Table) + 2 * sizeof(void*)));
    small->count = 1;
    small->range[0] = {kA0, bytes};
#ifdef OPXY_L2_WIDE
    small->range[1] = {kA1, 0};
#endif
    small->blob[0] = &blobs[i];
    s.spread = 1;
    require(ll::residue_of(blobs[i], ll::phase_of(1, 2)) != 0, "the fallback case needs a phase off the range's start");
    require(ll::spread_place(s, *small, 0, 1, 2) == kA0 && s.fallbacks == 1, "a padded layout that does not fit did not fall back");
    std::free(small);
    // 3. Random pressure with it on: every invariant after every step, every selection loaded or missed.
    reset();
    s.spread = 1;
    u32 changes = 0;
    for (u32 round = 0; round < 1500; ++round) {
        const u32 burst = 1 + next() % 6;
        for (u32 b = 0; b < burst; ++b) {
            const u32 slot = next() % ll::kSlots;
            ll::request(s, *table, tracks[slot], slot < 8 ? 40 + next() % 13 : 72 + next() % 8);
            ++changes;
        }
        s.pending = 0;
        job();
        for (u32 k = 0; k < ll::kSlots; ++k) {
            const u32 j = ll::find(*table, s.wanted[k], ll::class_of(k));
            if (j != ll::kNone) require(s.at[j] != 0 || s.missed[j] == s.generation + 1, "a spread selection neither loaded nor missed");
        }
    }
    // 4. release_all: a fresh selection after it holds only its own blobs.
    for (u32 round = 0; round < 200; ++round) {
        for (u32 k = 0; k < 8; ++k) ll::request(s, *table, tracks[k], 40 + next() % 12);
        s.pending = 0;
        job();
        const u32 a = next() % 12, b = (a + 1 + next() % 11) % 12;
        for (u32 k = 0; k < ll::kSlots; ++k) s.wanted[k] = k == 0 ? blobs[a].number : k == 1 ? blobs[b].number : ll::kNone;
        s.generation = s.generation + 1;
        ll::release_all(s, *table, plat);
        invariants();
        job();
        for (u32 j = 0; j < blobs.size(); ++j)
            require(!s.at[j] || j == a || j == b, "a blob outside the fresh selection stayed loaded");
    }
    s.spread = 0;
    std::printf("placement ok: %u phase cases, fallback, %u changes under pressure, release_all; %u bytes padded, "
                "%u fallbacks\n", checked, changes, s.padded, s.fallbacks);
}
#endif
}

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);   // unbuffered: even a crash loses no progress line
    std::memset(&s, 0, sizeof s); WIDE_ON();
    for (u32 k = 0; k < ll::kSlots; ++k) s.wanted[k] = ll::kNone;
    const u32 count = 20;
    build(count);
    // Slots and classes: instrument numbers 40..51 on tracks 0-7, effect numbers 72..79 on tracks 14 and 15.
    const u32 tracks[ll::kSlots] = {0, 1, 2, 3, 4, 5, 6, 7, 14, 15};
    u32 loads_before = 0, changes = 0;
    // A full-sized engine should not be displaced by its own adapter. Two tracks
    // using it count once. Test with a cold arena and with a resident adapter.
    auto full_engine = [&]() {
        ll::Blob engine = blobs[0], pool = blobs[1];
        engine.bytes = kA0n;
        pool.number = ll::kSharedNumber;
        pool.cls = ll::kShared;
        table->blob[0] = &engine;
        table->blob[1] = &pool;
        for (bool warm : {false, true}) {
            reset();
#ifdef OPXY_L2_WIDE
            s.wide = 2;
#endif
            s.uses_pool[0] = true;
            if (warm) ll::load(s, *table, plat, 1, kA0);
            for (u32 track : {0u, 1u}) ll::request(s, *table, track, engine.number);
            job();
            require(s.at[0] == kA0 && !s.at[1], "the adapter displaced the only selected engine");
            require(!warm || s.count.drains == 1, "the resident adapter was not drained");
        }
#ifdef OPXY_L2_WIDE
        reset();
        s.uses_pool[0] = true;
        ll::request(s, *table, 0, engine.number);
        job();
        require(s.at[0] == kA1 && s.at[1] == kA0, "an available wide bank was ignored");
#endif
        // A still-ringing engine blocks only the shared adapter. Once it goes idle,
        // the tick must retry that adapter even though no slot selects it directly.
        reset();
#ifdef OPXY_L2_WIDE
        s.wide = 2;
#endif
        engine.bytes = blobs[0].bytes;
        ll::Blob blocker = blobs[2];
        require(blocker.bytes + engine.bytes <= kA0n, "fixture engines do not fit");
        blocker.bytes = kA0n - engine.bytes;
        table->blob[2] = &blocker;
        expected.clear();
        ll::load(s, *table, plat, 2, kA0);
        ll::load(s, *table, plat, 0, kA0 + blocker.bytes);
        alive[blocker.number] = true;
        s.uses_pool[0] = true;
        ll::request(s, *table, 0, engine.number);
        s.pending = 0; job();
        require(!s.at[1] && !ll::kick(s, *table, plat), "retry before the blocking voice ended");
        alive[blocker.number] = false;
        require(ll::kick(s, *table, plat), "missed a retry for the shared adapter");
        s.pending = 0; job();
        require(s.at[0] && s.at[1] && !s.at[2], "retry did not admit the shared adapter");
        table->blob[0] = &blobs[0];
        table->blob[1] = &blobs[1];
        table->blob[2] = &blobs[2];
        expected.clear();
        reset();
    };
    // Random project loads and track changes, with jobs sometimes stopping part-way.
    auto pressure = [&](u32 rounds) {
    for (u32 round = 0; round < rounds; ++round) {
        const u32 burst = next() % 7 == 0 ? 1 + next() % 10 : 1;   // a project load changes many slots at once
        for (u32 b = 0; b < burst; ++b) {
            const u32 slot = next() % ll::kSlots;
            const u32 number = slot < 8 ? 40 + next() % 13 : (next() % 5 == 0 ? 60 + count - 1 : 72 + next() % 8);
            ll::request(s, *table, tracks[slot], number);
            ++changes;
        }
        s.pending = 0;
        // Sometimes the job stops part-way (a timeout) and a later one continues.
        if (next() % 5 == 0) {
            const u32 r = ll::step(s, *table, plat);
            invariants();
            if (r == ll::kWait && next() % 2) flip();
            continue;
        }
        job();
        for (u32 k = 0; k < ll::kSlots; ++k) {
            const u32 i = ll::find(*table, s.wanted[k], ll::class_of(k));
            if (i != ll::kNone) require(s.at[i] != 0 || s.missed[i] == s.generation + 1, "a selected machine neither loaded nor missed");
        }
        // Re-selecting what is loaded copies nothing.
        loads_before = s.count.loads;
        for (u32 k = 0; k < ll::kSlots; ++k) if (s.wanted[k] != ll::kNone) ll::request(s, *table, tracks[k], s.wanted[k]);
        s.pending = 0;
        job();
        require(s.count.loads == loads_before, "re-selecting the same machines loaded again");
    }
    };
    pressure(3000);
    std::printf("ok %u changes, %u loads, %u evictions, %u misses (%u too big, %u fragmented)\n", changes,
                s.count.loads, s.count.evictions, s.count.misses, s.count.too_big, s.count.fragmented);
#ifdef OPXY_L2_WIDE
    // With the second range every machine of the scenario fits at once: each is loaded once, none is evicted or
    // missed, whatever the projects select (the rest of this test needs a full arena: it runs without l2_wide).
    require(s.count.evictions == 0 && s.count.misses == 0 && s.count.loads == count, "a wide arena evicted or missed");
    std::printf("wide ok: %u machines loaded once, nothing evicted\n", count);
    full_engine();
    // Refused (State::wide 2, as wide_check leaves it on a part without banks 2 and 3): the same pressure works in the
    // first range alone, so machines are evicted and missed, and nothing is ever placed or written in the second
    // range (in_range and check_write treat it as outside the arena then; invariants after every step).
    reset();
    s.wide = 2;
    pressure(3000);
    require(s.count.evictions > 0 && s.count.misses > 0, "the refused case did not fill the first range");
    for (u32 i = 0; i < blobs.size(); ++i) require(!s.at[i] || s.at[i] < kA1, "a blob in the refused second range");
    std::printf("wide refused ok: %u loads, %u evictions, %u misses, none in the second range\n", s.count.loads,
                s.count.evictions, s.count.misses);
#ifdef OPXY_L2_PLACEMENT
    reset();
    placement(tracks);
#endif
    return 0;
#endif
    require(s.count.evictions > 0 && s.count.misses > 0 && s.count.too_big > 0, "the scenario did not overflow");
    full_engine();
    // Ignored tracks and the request coalescing.
    std::memset(&s.count, 0, sizeof s.count);
    s.pending = 0;
    require(!ll::request(s, *table, 9, 40) && !ll::request(s, *table, 13, 40), "a track the loader does not serve");
    require(ll::request(s, *table, 0, 40) && !ll::request(s, *table, 1, 41) && s.count.posts == 1, "requests not coalesced");
    // The benchmark's synchronous load (focus = slot + 1): it serves that slot only and loads its machine even when
    // the other slots' selections fill the arena, evicting them; the next job without focus reloads what fits.
    u32 focused_evictions = 0, would_miss = 0;
    for (u32 round = 0; round < 500; ++round) {
        for (u32 k = 1; k < ll::kSlots; ++k)
            ll::request(s, *table, tracks[k], k < 8 ? 40 + next() % 12 : 72 + next() % 8);
        s.pending = 0;
        job();
        const u32 number = 40 + next() % 12;
        const u32 i = ll::find(*table, number, 0);
        require(i != ll::kNone, "a test machine without a blob");
        ll::request(s, *table, 0, number);
        s.pending = 0;
        u32 free = 0;
        for (u32 r = 0; r < ll::kRanges; ++r) free += table->range[r].bytes;
        for (u32 j = 0; j < count; ++j) if (s.at[j] && j != i) free -= blobs[j].bytes;
        if (!s.at[i] && free < blobs[i].bytes) ++would_miss;
        const u32 before = s.count.evictions;
        s.focus = 1;
        job();
        s.focus = 0;
        focused_evictions += s.count.evictions - before;
        require(s.at[i] != 0 && !s.leaving[i], "the focused slot's machine was not loaded");
        for (u32 k = 1; k < ll::kSlots; ++k) {   // the others: untouched by the focused run's loads
            const u32 j = ll::find(*table, s.wanted[k], ll::class_of(k));
            require(j == ll::kNone || j == i || s.at[j] || s.missed[j] || s.count.evictions > before, "a slot lost its load");
        }
        job();
        // The next job keeps it: a selected machine is never evicted for another selected one.
        require(s.at[i] != 0, "the next job evicted the selected machine");
    }
    require(would_miss > 0 && focused_evictions > 0, "the focus scenario never filled the arena");
    std::printf("focus ok: %u full-arena rounds, %u evictions\n", would_miss, focused_evictions);
    // Stock re-applies every slot's engine during playback. A request for the machine a slot already has posts
    // nothing when it is in the arena, has no blob, or missed since the last change; it posts (and the job loads) when
    // the slot's blob is out of the arena for another reason; a changed number always posts. No load is lost.
    u32 quiet = 0, reloads = 0;
    for (u32 round = 0; round < 500; ++round) {
        for (u32 k = 0; k < ll::kSlots; ++k)
            ll::request(s, *table, tracks[k], k < 8 ? 40 + next() % 13 : (next() % 5 == 0 ? 60 + count - 1 : 72 + next() % 8));
        s.pending = 0;
        job();
        const u32 posts = s.count.posts, gen = s.generation;
        for (u32 k = 0; k < ll::kSlots; ++k) {
            const u32 i = ll::find(*table, s.wanted[k], ll::class_of(k));
            const bool settled = i == ll::kNone || (s.at[i] && !s.leaving[i]) || s.missed[i] == s.generation + 1;
            require(settled, "a selected machine neither loaded nor missed");
            require(!ll::request(s, *table, tracks[k], s.wanted[k]), "an unchanged request posted");
            ++quiet;
        }
        require(s.count.posts == posts && s.generation == gen, "an unchanged request changed the state");
        // The benchmark's synchronous load for slot 0 may evict the other slots' machines; their unchanged re-apply
        // must reload them.
        ll::request(s, *table, 0, 40 + next() % 12);
        s.pending = 0;
        s.focus = 1;
        job();
        s.focus = 0;
        for (u32 k = 1; k < ll::kSlots; ++k) {
            const u32 i = ll::find(*table, s.wanted[k], ll::class_of(k));
            if (i == ll::kNone || (s.at[i] && !s.leaving[i]) || s.missed[i] == s.generation + 1) {
                require(!ll::request(s, *table, tracks[k], s.wanted[k]), "an unchanged request posted");
                continue;
            }
            require(ll::request(s, *table, tracks[k], s.wanted[k]), "an evicted selection was not re-posted");
            s.pending = 0;
            job();
            ++reloads;
        }
        for (u32 k = 0; k < ll::kSlots; ++k) {
            const u32 i = ll::find(*table, s.wanted[k], ll::class_of(k));
            require(i == ll::kNone || (s.at[i] && !s.leaving[i]) || s.missed[i] == s.generation + 1, "a load was lost");
        }
        // A changed number on a slot still posts.
        const u32 before = s.wanted[3];
        const u32 other = before == 40 ? 41 : 40;
        require(ll::request(s, *table, 3, other), "a changed selection did not post");
        s.pending = 0;
        job();
    }
    require(quiet > 0 && reloads > 0 && s.count.unchanged > 0, "the re-apply scenario did not exercise both paths");
    // Slot order: over random selections from a settled arena, a machine that stays selected and was in the arena
    // stays there (no selected machine is evicted for another), every selected machine ends loaded or missed, and a
    // settled arena with nothing changed does nothing more (no thrash), however often a job runs; every blob lies in
    // one range (invariants).
    u32 kept_rounds = 0;
    for (u32 round = 0; round < 2000; ++round) {
        const u32 changes = 1 + next() % 4;
        for (u32 c = 0; c < changes; ++c) {
            const u32 k = next() % ll::kSlots;
            ll::request(s, *table, tracks[k], k < 8 ? 40 + next() % 13 : (next() % 5 == 0 ? 60 + count - 1 : 72 + next() % 8));
        }
        s.pending = 0;
        bool resident[ll::kMaxBlobs] = {}, referenced[ll::kMaxBlobs] = {};
        for (u32 k = 0; k < ll::kSlots; ++k) {
            const u32 i = ll::find(*table, s.wanted[k], ll::class_of(k));
            if (i != ll::kNone) referenced[i] = true;
        }
        for (u32 j = 0; j < count; ++j) resident[j] = s.at[j] && !s.leaving[j] && referenced[j];
        job();
        for (u32 j = 0; j < count; ++j) {
            if (resident[j]) { require(s.at[j] && !s.leaving[j], "a selected machine was evicted for another"); ++kept_rounds; }
            if (referenced[j]) require((s.at[j] && !s.leaving[j]) || s.missed[j] == s.generation + 1,
                                       "a selected machine neither loaded nor missed");
        }
        // Nothing changed: jobs run again (a request elsewhere bumps the generation) do nothing more.
        for (u32 again = 0; again < 3; ++again) { s.generation = s.generation + 1; job(); }
        const u32 l1 = s.count.loads, e1 = s.count.evictions;
        for (u32 again = 0; again < 3; ++again) { s.generation = s.generation + 1; job(); }
        require(s.count.loads == l1 && s.count.evictions == e1, "the arena changed with nothing selected differently (thrash)");
    }
    require(kept_rounds > 0, "the slot-order scenario never kept a selected machine");
    std::printf("slot order ok: 2000 rounds, %u selected machines kept in place\n", kept_rounds);
    std::printf("re-apply ok: %u unchanged requests, %u reloads after eviction\n", quiet, reloads);

    // In use. Random selections with random machines alive (voices held across changes, effects on sends);
    // a drain that finds a leaving machine alive lets it linger (its space kept) and goes on; a later step frees it
    // once idle; no live machine's blob is chosen or freed (live_check), and the bytes invariants hold throughout.
    u32 held_rounds = 0, waits = 0;
    for (u32 round = 0; round < 600; ++round) {
        for (u32 m = 0; m < 256; ++m) if (next() % 4 == 0) alive[m] = !alive[m];
        const u32 changes = 1 + next() % 4;
        for (u32 c = 0; c < changes; ++c) {
            const u32 k = next() % ll::kSlots;
            ll::request(s, *table, tracks[k], k < 8 ? 40 + next() % 13 : 72 + next() % 8);
        }
        s.pending = 0;
        const u32 h0 = s.count.held, w0 = s.count.in_use_waits;
        for (u32 guard = 0; guard < 50; ++guard) {
            before_step = s;
            const u32 r = ll::step(s, *table, plat);
            invariants();
            live_check();
            if (r == ll::kDone) break;
            if (r == ll::kWait) flip();
            // A voice that started on a machine just before its words were re-pointed: alive while it leaves.
            if (s.draining && guard % 7 == 1)
                for (u32 i = 0; i < blobs.size(); ++i) if (s.leaving[i] && next() % 2) alive[blobs[i].number & 255] = true;
            if (s.draining && guard % 7 == 6)
                for (u32 m = 0; m < 256; ++m) if (next() % 3 == 0) alive[m] = false;   // voices end while it waits
        }
        if (s.count.held > h0) ++held_rounds;
        waits += s.count.in_use_waits - w0;
    }
    std::printf("in use: %u rounds held, %u drain waits\n", held_rounds, waits);
    require(held_rounds > 0 && waits > 0, "the in-use scenario never held a newcomer or waited on a drain");
    // Everything in use: nothing is evicted; a newcomer that does not fit is held, not a plain miss.
    for (u32 m = 0; m < 256; ++m) alive[m] = false;
    for (u32 guard = 0; guard < 200 && s.draining; ++guard) { s.pending = 0; job(); }
    for (u32 m = 0; m < 256; ++m) alive[m] = true;
    {
        const u32 e0 = s.count.evictions, h0 = s.count.held;
        for (u32 k = 0; k < 8; ++k) ll::request(s, *table, tracks[k], 40 + (k + round_robin()) % 12);
        s.pending = 0;
        job();
        require(s.count.evictions == e0, "a blob was evicted while every machine was alive");
        // A selected machine left out that would fit were the machines no slot selects idle was held (the selected
        // ones never make room for it).
        bool referenced[ll::kMaxBlobs] = {}, none[ll::kMaxBlobs] = {}, gone[ll::kMaxBlobs];
        for (u32 k = 0; k < ll::kSlots; ++k) {
            const u32 i = ll::find(*table, s.wanted[k], ll::class_of(k));
            if (i != ll::kNone) referenced[i] = true;
        }
        bool any_blocked = false;
        for (u32 k = 0; k < 8; ++k) {
            const u32 i = ll::find(*table, s.wanted[k], 0);
            if (i != ll::kNone && !s.at[i] && ll::decide(s, *table, i, referenced, none, ll::kNone, gone)) any_blocked = true;
        }
        require(!any_blocked || s.count.held > h0, "a newcomer blocked by live blobs was not counted held");
    }
    for (u32 m = 0; m < 256; ++m) alive[m] = false;
    // A machine on two tracks is loaded once; while a voice of it is alive, a newcomer cannot take its place even
    // after both tracks change away. An effect on a send likewise.
    {
        std::memset(&s, 0, sizeof s); WIDE_ON();
        for (u32 k = 0; k < ll::kSlots; ++k) s.wanted[k] = ll::kNone;
        for (u32 i = 0; i < blobs.size(); ++i) { f_store(ents[i][0].word, ents[i][0].original); since[i] = 0; }
        ll::request(s, *table, 0, 41); ll::request(s, *table, 1, 41); ll::request(s, *table, 14, 72);
        s.pending = 0; job();
        const u32 a = ll::find(*table, 41, 0), e = ll::find(*table, 72, 1);
        require(s.at[a] && s.at[e] && s.count.loads == 2, "a machine on two tracks was not loaded once");
        alive[41] = true; alive[72] = true;
        // Fill the arena from the other tracks until something has to make room.
        for (u32 n = 42; n < 52; ++n) { ll::request(s, *table, 0, n); ll::request(s, *table, 1, n + 1 > 51 ? 42 : n + 1);
                                        ll::request(s, *table, 14, 73 + n % 7); s.pending = 0; job(); }
        require(s.at[a] && !s.leaving[a] && s.at[e] && !s.leaving[e], "a live machine or effect lost its place");
        alive[41] = false; alive[72] = false;
        for (u32 n = 42; n < 52; ++n) { ll::request(s, *table, 2, n); s.pending = 0; job(); }
    }
    std::printf("in use ok: %u rounds held a newcomer, %u drain steps waited\n", held_rounds, waits);

    // Reconcile: stock's words differ from the selections. One tick sees a difference and does nothing (the
    // hook has recorded a change stock has not stored yet); a difference seen on two ticks in a row is requested, once.
    {
        std::memset(&s, 0, sizeof s); WIDE_ON();
        for (u32 k = 0; k < ll::kSlots; ++k) s.wanted[k] = ll::kNone;
        for (u32 i = 0; i < blobs.size(); ++i) { f_store(ents[i][0].word, ents[i][0].original); since[i] = 0; }
        u32 stock[ll::kSlots];
        for (u32 k = 0; k < ll::kSlots; ++k) stock[k] = ll::kNone;
        require(!ll::reconcile(s, *table, stock) && s.count.reconciled == 0, "an agreeing tick acted");
        // The hook saw track 3 change to 44; stock stores it a moment later: no tick acts in between or after.
        ll::request(s, *table, 3, 44); s.pending = 0;
        require(!ll::reconcile(s, *table, stock), "the gap between the hook and stock's store was acted on");
        stock[3] = 44;
        require(!ll::reconcile(s, *table, stock) && s.count.reconciled == 0, "a settled change was reconciled");
        // A change the hook missed: track 5 to 47 and send 15 to 75.
        stock[5] = 47; stock[9] = 75;
        require(!ll::reconcile(s, *table, stock), "one tick acted");
        require(ll::reconcile(s, *table, stock) && s.count.reconciled == 2, "two ticks did not request");
        require(s.wanted[5] == 47 && s.wanted[9] == 75, "the reconcile requested the wrong machines");
        s.pending = 0; job();
        require(s.at[ll::find(*table, 47, 0)] && s.at[ll::find(*table, 75, 1)], "the reconciled machines were not loaded");
        require(!ll::reconcile(s, *table, stock) && !ll::reconcile(s, *table, stock) && s.count.reconciled == 2,
                "a reconciled slot was requested again");
        // A flicker (one tick a value, the next another) is not acted on until one value holds for two ticks.
        stock[6] = 48; require(!ll::reconcile(s, *table, stock), "a flicker acted");
        stock[6] = 49; require(!ll::reconcile(s, *table, stock), "a flicker acted");
        require(ll::reconcile(s, *table, stock) && s.wanted[6] == 49, "a held value was not requested");
        // The kick: a lingering blob gets a job; none while one is pending, a drain runs, or nothing lingers.
        s.pending = 0; s.lingering = s.leaving[3] = true;
        require(ll::kick(s, *table, plat) && s.pending == 1 && !ll::kick(s, *table, plat), "the kick posted wrongly");
        s.pending = 0; s.draining = 1;
        require(!ll::kick(s, *table, plat), "a kick during a drain");
        s.draining = 0; s.lingering = s.leaving[3] = false;
        require(!ll::kick(s, *table, plat), "a kick with nothing lingering");
    }
    // A held newcomer is retried once what was in its way goes idle: a track switches from A to B while A's voices
    // ring and the arena is full, so B is held; while A lives the tick posts nothing; once A is idle the tick's kick
    // posts a job (bumping the generation, so the miss is tried again) and the job loads B.
    {
        reset();
        for (u32 m = 0; m < 256; ++m) alive[m] = true;   // every voice rings: nothing is ever evicted
        u32 b = ll::kNone;
        for (u32 round = 0; round < 400 && b == ll::kNone; ++round) {
            const u32 k = next() % ll::kSlots;
            ll::request(s, *table, tracks[k], k < 8 ? 40 + next() % 12 : 72 + next() % 8);
            s.pending = 0;
            job();
            for (u32 i = 0; i < blobs.size(); ++i)
                if (s.held[i] == s.generation + 1 && !s.at[i]) b = i;
        }
        require(b != ll::kNone, "the held scenario never held a newcomer");
        require(!s.leaving[b], "a held machine is leaving");
        const u32 k0 = s.count.kicks, g0 = s.generation;
        for (u32 tick = 0; tick < 4; ++tick) require(!ll::kick(s, *table, plat), "a kick while every blocker lives");
        require(s.count.kicks == k0 && s.generation == g0 && !s.pending, "a blocked kick changed the state");
        for (u32 m = 0; m < 256; ++m) alive[m] = false;
        require(ll::kick(s, *table, plat) && s.pending == 1 && s.count.retried == 1 && s.generation == g0 + 1,
                "no kick once the held machine's blocker went idle");
        require(!ll::kick(s, *table, plat), "a second kick while one is pending");
        s.pending = 0;
        job();
        require(s.at[b] && !s.leaving[b], "the kicked job did not load the held machine");
        require(!ll::kick(s, *table, plat), "a kick with nothing held or lingering");
    }
    std::printf("held retry ok\n");
    std::printf("reconcile ok\n");

    // Re-adoption. make_lingering: random changes until a blob not in `keep` is left lingering (a voice of its
    // machine started between the choice and the re-point: alive at its drain), its machine selected nowhere. Kept
    // blobs' machines are never requested (that would re-adopt them).
    bool keep[ll::kMaxBlobs] = {};
    auto selected = [&](u32 i) {
        for (u32 k = 0; k < ll::kSlots; ++k) if (ll::find(*table, s.wanted[k], ll::class_of(k)) == i) return true;
        return false;
    };
    auto pick = [&](u32 k) -> u32 {
        for (;;) {
            const u32 n = k < 8 ? 40 + next() % 12 : 72 + next() % 8;
            const u32 i = ll::find(*table, n, ll::class_of(k));
            if (i == ll::kNone || !keep[i]) return n;
        }
    };
    auto make_lingering = [&]() -> u32 {
        for (u32 round = 0; round < 5000; ++round) {
            const u32 k = next() % ll::kSlots;
            ll::request(s, *table, tracks[k], pick(k));
            s.pending = 0;
            for (u32 guard = 0; guard < 200; ++guard) {
                before_step = s;
                const u32 r = ll::step(s, *table, plat);
                invariants();
                live_check();
                if (s.draining)
                    for (u32 i = 0; i < blobs.size(); ++i) if (s.leaving[i] && !keep[i]) alive[blobs[i].number & 255] = true;
                if (r == ll::kDone) break;
                if (r == ll::kWait) flip();
            }
            for (u32 i = 0; i < blobs.size(); ++i)
                if (s.leaving[i] && !s.draining && !keep[i] && !selected(i)) return i;
            // Voices end on the others (not on what is being kept lingering).
            for (u32 i = 0; i < blobs.size(); ++i) if (!keep[i]) alive[blobs[i].number & 255] = false;
        }
        require(false, "no blob was left lingering");
        return 0;
    };
    // A track of the blob's class other than track 0 / send 14 (any track selecting it re-adopts it).
    auto track_for = [&](u32 i, u32 which) -> u32 { return blobs[i].cls == 0 ? which : 14u + which % 2; };
    {
        // 1. In use forever: kicks and jobs go on, the copy is never freed, never written, no word names it.
        reset();
        const u32 i = make_lingering(); keep[i] = true;
        const u32 at = s.at[i];
        for (u32 n = 0; n < 200; ++n) {
            if (ll::kick(s, *table, plat)) job();
            s.pending = 0;
            if (n % 3 == 0) { const u32 k = 1 + next() % 7; ll::request(s, *table, k, pick(k)); s.pending = 0; job(); }
            require(s.at[i] == at && s.leaving[i], "a copy in use forever was freed or moved");
            require(word(ents[i][0].word) == ents[i][0].original, "a word names a lingering copy");
        }
        // 2. Selected again while it lingers: re-adopted in place, nothing copied, its bytes those of its load
        // (invariants check them), its word on the copy; the voice that kept it alive goes on.
        const u32 loads0 = s.count.loads, re0 = s.count.readopted;
        require(ll::request(s, *table, track_for(i, 2), blobs[i].number), "selecting a lingering machine posted nothing");
        s.pending = 0; job();
        // (Another selected machine may load in the same job: with one range more of them miss earlier.)
        (void)loads0;
        require(s.at[i] == at && !s.leaving[i] && s.count.readopted == re0 + 1,
                "a lingering copy selected again was not re-adopted in place");
        require(word(ents[i][0].word) == at + ents[i][0].offset, "a re-adopted copy's word does not name it");
        require(!ll::request(s, *table, track_for(i, 2), blobs[i].number), "a re-adopted selection posted again");
        keep[i] = false;
        // 3. Selected again after it was freed: loaded afresh (a copy, not a re-adoption).
        reset();
        const u32 j = make_lingering();
        alive[blobs[j].number & 255] = false;
        require(ll::kick(s, *table, plat), "no kick for a lingering blob");
        job();
        require(!s.at[j] && !s.leaving[j], "an idle lingering copy was not freed by the kicked job");
        const u32 loads1 = s.count.loads, re1 = s.count.readopted;
        ll::request(s, *table, track_for(j, 3), blobs[j].number); s.pending = 0; job();
        require(s.count.readopted == re1 && (s.count.loads > loads1 || s.missed[j] == s.generation + 1),
                "a freed copy selected again was not loaded afresh or missed");
        // 4. Two lingering copies: selecting one re-adopts that one only; the other is freed once idle.
        reset();
        const u32 a = make_lingering(); keep[a] = true;
        const u32 b = make_lingering(); keep[b] = true;
        require(s.leaving[a] && s.leaving[b] && a != b, "two copies did not linger");
        const u32 at_a = s.at[a], at_b = s.at[b], re2 = s.count.readopted;
        ll::request(s, *table, track_for(b, 4), blobs[b].number); s.pending = 0; job();
        require(!s.leaving[b] && s.at[b] == at_b && s.leaving[a] && s.at[a] == at_a && s.count.readopted == re2 + 1,
                "with two lingering copies the wrong one was re-adopted");
        keep[a] = false; keep[b] = false; alive[blobs[a].number & 255] = false;
        require(ll::kick(s, *table, plat), "no kick for the other lingering blob");
        job();
        require(!s.at[a] && !s.leaving[a], "the other lingering copy was not freed once idle");
        // 5. Lingering and reconcile in the same tick: stock's own word names the machine (a change the hook did not
        // see); the second tick requests it (the kick may have posted first); the job re-adopts.
        reset();
        const u32 c = make_lingering(); keep[c] = true;
        const u32 at_c = s.at[c], re3 = s.count.readopted;
        u32 stock[ll::kSlots];
        for (u32 k = 0; k < ll::kSlots; ++k) stock[k] = s.wanted[k];
        stock[blobs[c].cls == 0 ? 7 : 9] = blobs[c].number;   // track 7 / send 15
        const bool kicked = ll::kick(s, *table, plat);
        require(!ll::reconcile(s, *table, stock), "one tick reconciled");
        ll::reconcile(s, *table, stock);
        require(kicked && s.pending && s.wanted[blobs[c].cls == 0 ? 7 : 9] == blobs[c].number,
                "the tick's kick and reconcile did not leave one job for the machine");
        // Exactly the lingering copies selected now and not missed in this generation are re-adopted in the job: c and
        // the copies make_lingering left selected (counted here, at least c; the count must be exact: "at least
        // one" would hide a double re-adoption or one of a blob that should be skipped).
        u32 expect5 = 0;
        for (u32 i = 0; i < blobs.size(); ++i)
            if (s.leaving[i] && selected(i) && s.missed[i] != s.generation + 1) ++expect5;
        require(expect5 >= 1, "scenario 5's setup changed: it should leave c selected and lingering");
        s.pending = 0; job();
        require(s.at[c] == at_c && !s.leaving[c] && s.count.readopted == re3 + expect5,
                "a reconciled lingering copy was not re-adopted, or the re-adoption count is not exact");
        keep[c] = false;
        // 6. Re-adoption racing the drain: a victim selected again while its drain still waits. Nothing is taken
        // back during the drain (the step goes on waiting); after the flips the in-use check decides: in use, it
        // lingers and the same step re-adopts it; idle, it is freed and loaded afresh (or missed) like a newcomer.
        u32 race_live = 0, race_idle = 0;
        for (u32 round = 0; round < 400 && (race_live < 5 || race_idle < 5); ++round) {
            reset();
            for (u32 g = 0; g < 200; ++g) {
                const u32 k = next() % ll::kSlots;
                ll::request(s, *table, tracks[k], pick(k));
                s.pending = 0;
                before_step = s;
                const u32 r = ll::step(s, *table, plat);
                invariants(); live_check();
                if (r == ll::kWait && s.draining) break;
            }
            if (!s.draining) continue;
            u32 v = ll::kNone;
            for (u32 i2 = 0; i2 < blobs.size(); ++i2) if (s.leaving[i2]) { v = i2; break; }
            if (v == ll::kNone) continue;
            const bool live = next() % 2;
            alive[blobs[v].number & 255] = live;
            const u32 at_v = s.at[v], re = s.count.readopted, loads = s.count.loads;
            ll::request(s, *table, track_for(v, 6), blobs[v].number);
            s.pending = 0;
            before_step = s;
            require(ll::step(s, *table, plat) == ll::kWait && s.leaving[v] && s.count.readopted == re,
                    "a draining copy was taken back before its flips");
            invariants();
            job();
            if (live) {
                // Re-adopted in place, and selected, so it is not chosen to leave again.
                require(s.count.readopted >= re + 1 && s.at[v] == at_v && !s.leaving[v],
                        "a live drained copy was not re-adopted");
                ++race_live;
            } else {
                require(s.count.readopted == re, "an idle drained copy was re-adopted");
                require(s.at[v] || s.missed[v] == s.generation + 1, "an idle drained copy was neither loaded nor missed"); (void)loads;
                ++race_idle;
            }
            alive[blobs[v].number & 255] = false;
        }
        require(race_live > 0 && race_idle > 0, "the drain race was not exercised both ways");
        // 7. A machine missed in this generation is not re-adopted in it (a request changes the picture first).
        reset();
        const u32 d = make_lingering(); keep[d] = true;
        s.wanted[blobs[d].cls == 0 ? 5 : 8] = blobs[d].number;
        s.missed[d] = s.generation + 1;
        const u32 re4 = s.count.readopted;
        s.pending = 0; job();
        require(s.leaving[d] && s.count.readopted == re4, "a machine missed in this generation was re-adopted");
        keep[d] = false;
        std::printf("re-adoption ok: in use forever, selected again while lingering and after freeing, two copies, "
                    "reconcile; drain race %u in use (re-adopted), %u idle (freed)\n", race_live, race_idle);
    }
    {
        // 8. Runtime blobs (a machine loaded from a file): the generated table holds blobs 0-15; 16-18 are added at
        // run time, at the same indices (so every check above reads them), and 19 (larger than the arena) is refused.
        reset();
        ll::Table* generated = table;
        ll::Table* first = static_cast<ll::Table*>(std::malloc(sizeof(ll::Table) + 16 * sizeof(void*)));
        first->count = 16;
        first->range[0] = generated->range[0];
        for (u32 i = 0; i < 16; ++i) first->blob[i] = generated->blob[i];
        static ll::Live live;
        ll::start(live, *first);
        table = &live.table;
        require(live.built == 16 && table->count == 16, "the live table is not the generated one");
        bool post = true;
        // Refused records: each bound, and the whole record refused (nothing added).
        auto refused = [&](ll::Blob b, u32 why, const char* message) {
            const u32 before = table->count;
            require(ll::add(s, live, &b, &post) == why && !post && table->count == before, message);
        };
        require(ll::add(s, live, nullptr, &post) == ll::kInvalid, "a missing record was added");
        ll::Blob b = blobs[16];
        b.bytes = blobs[16].bytes + 1; refused(b, ll::kInvalid, "an odd size was added");
        b = blobs[16]; b.cls = 2; refused(b, ll::kInvalid, "a third class was added");
        b = blobs[16]; b.entries = 0; refused(b, ll::kInvalid, "a record without an entry was added");
        b = blobs[16]; b.segments = ll::kMaxSegments + 1; refused(b, ll::kInvalid, "too many segments were added");
        std::vector<ll::Segment> wide_segment(segs[16]);
        wide_segment.back().bytes = blobs[16].bytes - wide_segment.back().offset + 2;
        b = blobs[16]; b.segment = wide_segment.data(); refused(b, ll::kInvalid, "a segment past the blob was added");
        std::vector<ll::Patch> far_patch(pats[16]);
        far_patch[0].offset = blobs[16].bytes;
        b = blobs[16]; b.patch = far_patch.data(); refused(b, ll::kInvalid, "a patch past the blob was added");
        std::vector<ll::Entry> far_entry(ents[16]);
        far_entry[0].offset = blobs[16].bytes;
        b = blobs[16]; b.entry = far_entry.data(); refused(b, ll::kInvalid, "an entry past the blob was added");
        const ll::Address far_address = {0, 0, blobs[16].bytes + 2};
        b = blobs[16]; b.addresses = 1; b.address = &far_address; refused(b, ll::kInvalid, "a table past the blob was added");
        refused(blobs[19], ll::kTooBig, "a blob larger than the arena was added");
        b = blobs[16]; b.number = blobs[12].number; refused(b, ll::kDuplicate, "a second blob for a machine was added");
        // A machine selected before its blob arrives runs from DDR, then loads once its blob is added.
        ll::request(s, *table, 14, blobs[16].number);
        s.pending = 0; job();
        require(!s.at[16] && word(ents[16][0].word) == ents[16][0].original, "a machine without a blob was loaded");
        require(ll::add(s, live, &blobs[16], &post) == ll::kAdded && post && table->count == 17, "a selected blob was not added");
        job();
        require(s.at[16] && !s.leaving[16], "an added blob its slot selects was not loaded");
        require(ll::add(s, live, &blobs[17], &post) == ll::kAdded && !post, "an unselected blob asked for a job");
        require(ll::add(s, live, &blobs[18], &post) == ll::kAdded && table->count == 19, "a third blob was not added");
        require(ll::add(s, live, &blobs[16], &post) == ll::kDuplicate, "a blob was added twice");
        // Removal of a generated blob is refused; of an unknown machine, done.
        require(ll::remove(s, live, blobs[3].number, 0, plat) == ll::kBuiltIn, "a generated blob was removed");
        require(ll::remove(s, live, 999, 0, plat) == ll::kGone, "an unknown machine is not gone");
        // Removing a loaded blob whose machine plays: re-pointed at once, never re-adopted while still selected, its
        // space free once its drain is over, though stock's words name the machine (its caller stopped it: a send may have
        // the number again, with a silent object); then gone, and its index reused by the next blob added.
        alive[blobs[16].number & 255] = true;
        require(ll::remove(s, live, blobs[16].number, 1, plat) == ll::kRemoving, "a loaded blob was gone at once");
        require(word(ents[16][0].word) == ents[16][0].original && s.leaving[16], "a removed blob's word still names its copy");
        require(ll::remove(s, live, blobs[16].number, 1, plat) == ll::kRemoving, "a removed blob was gone before its drain");
        job();
        require(!s.at[16] && s.count.readopted == 0, "a removed blob kept its space or was re-adopted");
        require(ll::remove(s, live, blobs[16].number, 1, plat) == ll::kGone, "a drained removed blob was not gone");
        require(ll::find(*table, blobs[16].number, 1) == ll::kNone && table->count == 19, "a gone blob is still found");
        job();
        require(!s.at[16] && word(ents[16][0].word) == ents[16][0].original, "a gone blob was loaded again");
        require(ll::add(s, live, &blobs[16], &post) == ll::kAdded && post && table->count == 19, "a gone blob's index was not reused");
        job();
        require(s.at[16] && !s.leaving[16], "a blob added again was not loaded");
        // A blob never loaded is gone at once.
        require(ll::remove(s, live, blobs[18].number, 1, plat) == ll::kGone, "an unloaded blob was not gone at once");
        // Random pressure with blobs added and removed between jobs, machines starting and stopping.
        u32 adds = 0, gones = 0;
        bool present[3] = {true, true, false};
        for (u32 round = 0; round < 3000; ++round) {
            const u32 slot = next() % ll::kSlots;
            ll::request(s, *table, tracks[slot], slot < 8 ? 40 + next() % 13 : 72 + next() % 8);
            const u32 r = next() % 3, i = 16 + r;
            if (next() % 4 == 0) {
                if (present[r]) {
                    alive[blobs[i].number & 255] = next() % 3 == 0;
                    const u32 result = ll::remove(s, live, blobs[i].number, 1, plat);
                    if (result == ll::kGone) { present[r] = false; ++gones; }
                    else require(result == ll::kRemoving, "a removal answered neither gone nor removing");
                } else {
                    require(ll::add(s, live, &blobs[i], &post) == ll::kAdded, "a gone blob could not be added again");
                    present[r] = true;
                    ++adds;
                }
            }
            if (next() % 5 == 0) alive[blobs[16 + next() % 3].number & 255] = false;
            s.pending = 0;
            job();
            for (u32 k = 0; k < 3; ++k) {
                const u32 at = ll::find(*table, blobs[16 + k].number, 1);
                require(present[k] == (at != ll::kNone), "a removed blob is listed, or an added one is not");
                if (!present[k]) require(word(ents[16 + k][0].word) == ents[16 + k][0].original, "a gone blob's word names a copy");
            }
        }
        require(table->count <= 19 && adds > 100 && gones > 100, "the pressure did not add and remove");
        for (u32 m = 0; m < 256; ++m) alive[m] = false;
        // A full list is refused.
        std::vector<ll::Blob> many(ll::kMaxBlobs, blobs[17]);
        u32 added = 0, last = 0;
        for (u32 k = 0; k < ll::kMaxBlobs; ++k) {
            many[k].number = 1000 + k;
            last = ll::add(s, live, &many[k], &post);
            if (last == ll::kAdded) ++added;
        }
        require(last == ll::kFull && table->count == ll::kMaxBlobs, "a full list took another blob");
        std::printf("runtime blobs ok: refused records, load on add, removal waits for its drain, %u adds and %u removals "
                    "under pressure, %u more until full\n", adds, gones, added);
        table = generated;
        std::free(first);
    }
    {
        // 9. The loaded synths' shared pool (kShared): a generated blob no slot selects, loaded first while a slot
        // selects a split synth, and only then; kept while one does, in focus too; evicted like any other after.
        reset();
        ll::Table* generated = table;
        ll::Table* first = static_cast<ll::Table*>(std::malloc(sizeof(ll::Table) + 16 * sizeof(void*)));
        first->count = 16;
        first->range[0] = generated->range[0];
        for (u32 i = 0; i < 15; ++i) first->blob[i] = generated->blob[i];
        ll::Blob pool = blobs[15];
        pool.number = ll::kSharedNumber; pool.cls = ll::kShared;
        first->blob[15] = &pool;
        static ll::Live live;
        ll::start(live, *first);
        table = &live.table;
        bool post;
        require(ll::add(s, live, &blobs[16], &post) == ll::kAdded, "a runtime blob was not added");
        // Only generated machines selected: the pool stays out.
        ll::request(s, *table, 0, blobs[0].number);
        s.pending = 0; job();
        require(s.at[0] && !s.at[15], "the pool was loaded with no loaded machine selected");
        // A whole machine, even though added at runtime, uses no shared voice code.
        ll::request(s, *table, 14, blobs[16].number);
        s.pending = 0; job();
        require(s.at[16] && !s.at[15], "a loaded effect pulled the synth adapter into L2");
        require(ll::where(s, *table, 17, &blobs[16]) == 2 && ll::where(s, *table, 0, &blobs[16]) == 1,
                "incorrect residency for live or missing entry");
        // Reuse its entry for a synth. The previous owner's lookup must now miss.
        ll::request(s, *table, 14, blobs[12].number);
        require(ll::remove(s, live, blobs[16].number, 1, plat) == ll::kRemoving, "effect did not drain");
        s.pending = 0; job();
        require(ll::remove(s, live, blobs[16].number, 1, plat) == ll::kGone, "effect stayed resident");
        ll::Blob synth = blobs[16];
        synth.cls = 0;
        synth.number = 242;
        u32 entry = 0;
        require(ll::add(s, live, &synth, &post, true, &entry) == ll::kAdded && entry == 17,
                "split synth did not reuse the effect entry");
        require(ll::where(s, *table, entry, &blobs[16]) == 1, "stale entry reported the new owner");
        ll::request(s, *table, 7, synth.number);
        s.pending = 0; job();
        require(s.at[15] && !s.leaving[15] && s.at[16], "the pool or the loaded machine was not loaded");
        require(word(ents[15][0].word) == s.at[15] + ents[15][0].offset, "the pool's word does not name its copy");
        // Whose copy an address is in (the crash handler's question).
        for (u32 i = 15; i < 17; ++i) {
            const ll::Blob* const b = table->blob[i];
            require(ll::owner(s, *table, s.at[i]) == b && ll::owner(s, *table, s.at[i] + b->bytes - 2) == b &&
                    ll::owner(s, *table, s.at[i] + b->bytes) != b && ll::owner(s, *table, s.at[i] - 2) != b,
                    "an address in a copy is not its blob's");
        }
        require(!ll::owner(s, *table, 0) && !ll::owner(s, *table, 0x8d200000), "an address in no copy has a blob");
        // Pressure from the other slots: the pool stays while the loaded machine is selected.
        for (u32 k = 1; k < 60; ++k) {
            ll::request(s, *table, k % 7, blobs[k % 12].number);
            s.pending = 0; job();
            require(s.at[15] && !s.leaving[15], "the pool was evicted while a loaded machine is selected");
        }
        // Focus on the loaded machine (the benchmark's load): the pool stays beside it, whatever else goes.
        require(ll::slot_of(14) == 8, "track 14 is not slot 8");
        s.focus = 8; s.pending = 0; job(); s.focus = 0;
        require(s.at[15] && !s.leaving[15] && s.at[16] && !s.leaving[16], "focus on a loaded machine lost the pool");
        // The loaded machine deselected: the pool is an ordinary blob, evicted when its space is needed.
        ll::request(s, *table, 7, blobs[0].number);
        bool evicted = false;
        for (u32 round = 0; round < 200 && !evicted; ++round) {
            ll::request(s, *table, round % 8, blobs[round % 12].number);
            s.focus = round % 8 + 1; s.pending = 0; job(); s.focus = 0;
            evicted = !s.at[15];
        }
        require(evicted && word(ents[15][0].word) == ents[15][0].original, "the unused pool was never evicted");
        std::printf("shared pool ok: loaded only with a loaded machine, kept while one is selected, evicted after\n");
        table = generated;
        std::free(first);
    }
#ifdef OPXY_L2_PLACEMENT
    reset();
    placement(tracks);
#endif
    return 0;
}
