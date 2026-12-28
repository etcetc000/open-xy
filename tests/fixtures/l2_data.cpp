// Host test of the l2_data capability's planner (L2Loader.hpp, L2Data.hpp; compiled with -DOPXY_L2_WIDE=1
// -DOPXY_L2_DATA=1): send effects' buffers placed in the spare L2 beside the on-chip loader's code, on a fixed split:
// code only in the loader's ranges (up to 0x08080000), data only in its range 0x08080000-0x080FFFFF (512 KiB).
// Fixed cases: a lone buffer at the top on a whole 8 KB way; a second one 4 KB of cache phase away; offers no init
// has taken placed again largest first; a taken region never moves; the split (two buffers of 256 KiB fit, 265 + 265 and
// 265 + 256 KiB miss, 265 + 345 and 265 + 396 do not; any single buffer up to the API's 512 KiB alone; a pair over 512 KiB
// leaves the smaller on scratch even with the code range
// empty; a worst-case selection and a full arena of lingering code never reach the data range, nor data the code's);
// a leaving region freed only once its effect is gone and a block boundary has passed, taken back when selected again
// first; the benchmark's borrow; a board that refused the spare L2.
// Then random selections of code and effects with inits, ticks and block flips, checking after every step: data
// regions inside the data range, line-aligned, apart from each other; code blobs inside the loader's ranges, below the
// data range; regions never moved or freed while an effect that took one may run; no code byte ever written into the
// data pages. FIXTURE_WIDE_BYTES (the code's 256 KiB of the wide page, from tooling) lets a test stretch the code's range
// to prove the checks catch code in the data range.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <utility>
#include <vector>
#include "L2Loader.hpp"

namespace ll = opxy::platform::l2_loader;
namespace dd = opxy::platform::l2_loader::data;
using ll::u32;
using ll::u16;

namespace {
void require(bool ok, const char* message) {
    if (!ok) { std::fflush(stdout); std::fprintf(stderr, "%s\n", message); std::fflush(stderr); std::exit(1); }
}
u32 rng = 4242;
u32 next() { rng = rng * 1103515245u + 12345u; return rng >> 8; }

#ifndef FIXTURE_WIDE_BYTES
#error "FIXTURE_WIDE_BYTES: the code's part of the wide page (tests/test_l2_data.py passes tooling's blob_limit(DATA))"
#endif
const u32 kA0 = 0x08025000, kA0n = 0xfc00, kA1 = 0x08040000, kA1n = FIXTURE_WIDE_BYTES;
// Effect numbers, named by buffer size (kNone: an effect without a buffer).
const u32 kLarge = 0x8d100010, kPing = 0x8d100020, kHuge = 0x8d100030, kSquare = 0x8d100040, kMid = 0x8d100050,
          kSmall = 0x8d100060, kTiny = 0x8d100070, kPlain = 0x8d100080, kMax = 0x8d100090,
          kLarge2 = 0x8d1000a0, k265 = 0x8d1000b0, k345 = 0x8d1000c0, k396 = 0x8d1000d0;
const dd::Effect kEffectList[] = {
    {reinterpret_cast<const void*>(static_cast<__UINTPTR_TYPE__>(kLarge)), 270000},
    {reinterpret_cast<const void*>(static_cast<__UINTPTR_TYPE__>(kPing)), 352800},
    {reinterpret_cast<const void*>(static_cast<__UINTPTR_TYPE__>(kHuge)), 400000},
    {reinterpret_cast<const void*>(static_cast<__UINTPTR_TYPE__>(kSquare)), 262144},
    {reinterpret_cast<const void*>(static_cast<__UINTPTR_TYPE__>(kMid)), 176000},
    {reinterpret_cast<const void*>(static_cast<__UINTPTR_TYPE__>(kSmall)), 80000},
    {reinterpret_cast<const void*>(static_cast<__UINTPTR_TYPE__>(kTiny)), 60000},
    {reinterpret_cast<const void*>(static_cast<__UINTPTR_TYPE__>(kMax)), 524288},   // the API's largest buffer
    {reinterpret_cast<const void*>(static_cast<__UINTPTR_TYPE__>(kLarge2)), 270000}, // another effect as large as kLarge
    {reinterpret_cast<const void*>(static_cast<__UINTPTR_TYPE__>(k265)), 265 * 1024},
    {reinterpret_cast<const void*>(static_cast<__UINTPTR_TYPE__>(k345)), 345 * 1024},
    {reinterpret_cast<const void*>(static_cast<__UINTPTR_TYPE__>(k396)), 396 * 1024},
    {nullptr, 4096},                                                    // an effect a link left out: never matched
};
const dd::Effects kEffects = {13, kEffectList};
u32 data_bytes_of(u32 number) {
    for (const dd::Effect& e : kEffectList)
        if (e.id && static_cast<u32>(reinterpret_cast<__UINTPTR_TYPE__>(e.id)) == number) return e.bytes;
    return 0;
}
const u32 kAll[] = {kLarge, kPing, kHuge, kSquare, kMid, kSmall, kTiny, kPlain, kMax, kLarge2};

// Code blobs: machine numbers 1..n, class 0 (engines) and a few send effects (class 1, numbers of the effects above).
std::vector<ll::Blob> blobs;
std::vector<ll::Segment> segs;
std::vector<ll::Entry> ents;
ll::State s;
ll::Table* table;
u32 flagv = 0, code_into_data = 0, code_writes = 0;

bool in_data(u32 a) { return a >= dd::kFloor && a < dd::kTop; }   // the data range, whether a region holds it or not
u32 f_flag() { return flagv; }
void f_store(u32, u32) {}
void f_copy(u32 to, u32, u32 n) { for (u32 i = 0; i < n; i += 32) { ++code_writes; if (in_data(to + i)) ++code_into_data; } }
void f_half(u32 at, u16) { ++code_writes; if (in_data(at)) ++code_into_data; }
void f_flush(u32, u32) {}
bool f_in_use(const ll::Blob&) { return false; }
const ll::Platform plat = {f_flag, f_store, f_copy, f_half, f_flush, f_in_use};

void make_table(u32 engines, u32 engine_bytes_max) {
    blobs.clear(); segs.clear(); ents.clear();
    const u32 n = engines + 3;
    segs.resize(n); ents.resize(n);
    for (u32 i = 0; i < n; ++i) {
        ll::Blob b{};
        b.number = i < engines ? i + 1 : (i == engines ? kLarge : i == engines + 1 ? kPing : kPlain);
        b.cls = i < engines ? 0 : 1;
        b.bytes = (2048 + next() % engine_bytes_max) & ~31u;
        segs[i] = ll::Segment{0x8d200000u + i * 0x20000u, b.bytes, 0};
        ents[i] = ll::Entry{0x8d300000u + i * 4u, 0x8d200000u + i * 0x20000u, 0};
        b.segments = 1; b.segment = &segs[i];
        b.entries = 1; b.entry = &ents[i];
        blobs.push_back(b);
    }
    static std::vector<unsigned char> storage;
    storage.assign(sizeof(ll::Table) + sizeof(const ll::Blob*) * n, 0);
    table = reinterpret_cast<ll::Table*>(storage.data());
    table->count = n;
    table->range[0] = ll::Range{kA0, kA0n};
    table->range[1] = ll::Range{kA1, kA1n};
    for (u32 i = 0; i < n; ++i) table->blob[i] = &blobs[i];
}
// Stock's words, simulated: each send's requested and current (the object in its slot, fading while not requested).
u32 requested[16], current[16];
bool alive(u32 track, u32 number) { return requested[track] == number || current[track] == number; }
bool built(u32 track, u32 number) { return current[track] == number; }

void reset_state(u32 ready) {
    for (u32 t = 0; t < 16; ++t) requested[t] = current[t] = 0;
    s = ll::State();
    for (u32 k = 0; k < ll::kSlots; ++k) s.wanted[k] = ll::kNone;
    s.wide = 1;
    s.data.ready = ready;
}
void run_job() {
    for (u32 guard = 0; guard < 10000; ++guard) {
        const ll::Result r = ll::step(s, *table, plat);
        if (r == ll::kDone) return;
        if (r == ll::kWait) flagv ^= 0x1000;
    }
    require(false, "the job never finished");
}
void select_code(u32 slot, u32 number) {
    ll::request(s, *table, slot < 8 ? slot : slot + 6, number);
    s.pending = 0;
    run_job();
}

// The worst case: the 8 largest engines on the tracks and the 2 largest effects on the sends, largest first. Every one
// loads whatever data holds (the case's machines fit the code's ranges together).
void select_worst() {
    std::vector<std::pair<u32, u32>> order;
    for (u32 i = 0; i < blobs.size(); ++i) order.push_back({blobs[i].bytes, i});
    std::sort(order.rbegin(), order.rend());
    u32 slot = 0, send = 8;
    for (const auto& o : order) {
        const ll::Blob& b = blobs[o.second];
        if (!b.cls && slot < 8) select_code(slot++, b.number);
        else if (b.cls && send < 10) select_code(send++, b.number);
    }
    require(slot == 8 && send == 10, "the case did not select a full worst case");
    for (const auto& o : order) {
        bool wanted = false;
        for (u32 k = 0; k < ll::kSlots; ++k)
            wanted |= s.wanted[k] == blobs[o.second].number && ll::class_of(k) == blobs[o.second].cls;
        if (wanted) require(s.at[o.second] != 0, "data kept a selected machine's code out of L2");
    }
    require(s.count.misses == 0, "a selected machine missed while data held buffers");
}

// The invariants every step keeps.
void check_layout() {
    const u32 n = table->count;
    for (u32 k = 0; k < dd::kRegions; ++k) {
        const dd::Region& r = s.data.region[k];
        if (r.state == dd::kFree) continue;
        require(r.base >= dd::kFloor && r.base + r.bytes <= dd::kTop, "a data region outside the data range");
#ifdef OPXY_MULTI_LFO_FAST
        if (s.data.lfo_reserved) require(r.base >= dd::kFloor + 24 * 1024, "effect overlaps LFO state");
#endif
        require(r.base % 32 == 0, "a data region not on a cache line");
        for (u32 j = k + 1; j < dd::kRegions; ++j) {
            const dd::Region& o = s.data.region[j];
            // A send's regions may overlap each other (one object per send); never the other send's.
            if (o.state != dd::kFree && o.track != r.track)
                require(r.base + r.bytes <= o.base || o.base + o.bytes <= r.base, "two sends' data regions overlap");
        }
        for (u32 i = 0; i < n; ++i)
            if (s.at[i])
                require(r.base + r.bytes <= s.at[i] || s.at[i] + blobs[i].bytes <= r.base, "a data region overlaps code");
    }
    for (u32 i = 0; i < n; ++i) {
        if (!s.at[i]) continue;
        const u32 a = s.at[i], b = a + blobs[i].bytes;
        require(b <= dd::kFloor, "code in the data range");
        require((a >= kA0 && b <= kA0 + kA0n) || (a >= kA1 && b <= kA1 + kA1n), "code outside the loader's ranges");
    }
    require(code_into_data == 0, "code was written into the data range");
}
dd::Region& region_of(u32 track, u32 number) {
    for (u32 k = 0; k < dd::kRegions; ++k) {
        dd::Region& r = s.data.region[k];
        if (r.state != dd::kFree && r.track == track && r.number == number) return r;
    }
    require(false, "no region for the effect");
    return s.data.region[0];
}


void fixed_cases() {
    make_table(8, 6000);
    // A lone buffer: at the top, on a whole way (phase 0).
    reset_state(1);
    ll::data_offer(s, kEffects, 14, kLarge, current[14]);
    dd::Region& m = region_of(14, kLarge);
    require(m.state == dd::kOffered && m.base % dd::kWay == 0 && m.base + m.bytes <= dd::kTop &&
            m.base + m.bytes + dd::kWay > dd::kTop, "a lone buffer is not at the top on phase 0");
    // The other send's (the first one's init has taken it): below it, 4 KB of cache phase away.
    require(ll::data_take(s, 14, kLarge) == m.base, "init did not take the offered region");
    ll::data_offer(s, kEffects, 15, kMid, current[15]);
    dd::Region& p = region_of(15, kMid);
    require(p.state == dd::kOffered && p.base % dd::kWay == dd::kWay / 2 && p.base + p.bytes <= m.base,
            "a second buffer is not below the first, half a way apart");
    require(s.data.count.fallbacks == 0, "a cache-phase placement fell back");
    check_layout();
    std::printf("spread ok: %#x %#x\n", m.base, p.base);

    // Offers no init has taken: placed again largest first (the larger above whichever came first).
    reset_state(1);
    ll::data_offer(s, kEffects, 14, kMid, current[14]);
    ll::data_offer(s, kEffects, 15, kLarge, current[15]);
    require(region_of(15, kLarge).base > region_of(14, kMid).base, "not largest first");
    // A taken region never moves.
    reset_state(1);
    ll::data_offer(s, kEffects, 14, kMid, current[14]);
    const u32 taken = ll::data_take(s, 14, kMid);
    require(taken && taken == region_of(14, kMid).base && region_of(14, kMid).taken, "init did not take its region");
    ll::data_offer(s, kEffects, 15, kLarge, current[15]);              // larger, so it would go above the smaller if that could move
    require(region_of(14, kMid).base == taken, "a taken region moved");
    require(ll::data_take(s, 15, kMid) == 0 && ll::data_take(s, 14, kLarge) == 0, "init took another send's region");
    check_layout();
    std::printf("largest first ok\n");

    // The split: data only in the data pages, whatever code holds; code only in its ranges, whatever data holds.
    // Two 256 KiB buffers fill the data pages together (the second off the cache phase, counted).
    reset_state(1);
    ll::data_offer(s, kEffects, 14, kSquare, current[14]);
    require(ll::data_take(s, 14, kSquare) == dd::kTop - 262144, "a 256 KiB buffer is not at the top");
    ll::data_offer(s, kEffects, 15, kSquare, current[15]);
    require(ll::data_take(s, 15, kSquare) == dd::kFloor && s.data.count.misses == 0 && s.data.count.fallbacks == 1,
            "two 256 KiB buffers do not fit after falling back to line alignment");
    // Fill both code ranges while both sends own their buffers. A record one line too
    // long must cause a visible overlap even when random selections leave slack.
    blobs[0].bytes = segs[0].bytes = kA0n;
    blobs[1].bytes = segs[1].bytes = kA1n;
    select_code(0, 1);
    select_code(1, 2);
    require(s.at[0] == kA0 && s.at[1] == kA1, "buffers reduced code capacity");
    check_layout();
    // None of these pairs fit, even if the code range is empty.
    const u32 pair[4][2] = {{k265, k265}, {k265, kSquare}, {k265, k345}, {k265, k396}};
    for (u32 c = 0; c < 4; ++c) {
        reset_state(1);
        ll::data_offer(s, kEffects, 14, pair[c][0], current[14]);
        require(ll::data_take(s, 14, pair[c][0]) != 0, "the first of a pair is not in L2");
        ll::data_offer(s, kEffects, 15, pair[c][1], current[15]);
        require(s.data.count.misses == 1 && !ll::data_take(s, 15, pair[c][1]), "a pair over 512 KiB fit");
        check_layout();
    }
    check_layout();
    // Any single buffer up to the API's 512 KiB fits alone, on the cache phase.
    for (u32 bytes = 32; bytes <= 524288; bytes += 4064 + next() % 64) {
        reset_state(1);
        u32 status = 0;
        const u32 at = ll::data_borrow(s, bytes, &status);
        require(at >= dd::kFloor && at + bytes <= dd::kTop && status == 1 && at % dd::kWay == 0, "a lone buffer did not fit");
    }
    reset_state(1);
    ll::data_offer(s, kEffects, 14, kMax, current[14]);
    require(ll::data_take(s, 14, kMax) == dd::kTop - 524288 && s.data.count.fallbacks == 0, "the largest buffer did not fit alone");
    // A pair over 512 KiB: the second (the smaller: placed again largest first) stays on scratch, with the code range
    // empty: the boundary does not move.
    make_table(8, 4000);
    for (ll::Blob& b : blobs) if (b.number <= 8) b.bytes = 20000; else if (b.cls && b.number != kPlain) b.bytes = 12000;
    reset_state(1);
    ll::data_offer(s, kEffects, 14, kHuge, current[14]);
    ll::data_offer(s, kEffects, 15, kLarge, current[15]);
    require(s.data.count.misses == 1 && region_of(14, kHuge).base >= dd::kFloor && ll::data_take(s, 15, kLarge) == 0,
            "a pair over 512 KiB did not leave the smaller on scratch");
    // The worst-case selection after the buffers: every machine loads into its ranges.
    select_worst();
    check_layout();
    // Machines selected one after another until the arena is full (the earlier ones linger until evicted): code
    // misses rather than enter the data pages, and the data pages stay data's.
    make_table(24, 4000);
    for (ll::Blob& b : blobs) b.bytes = b.cls ? 4000 : 40000;
    reset_state(1);
    ll::data_offer(s, kEffects, 14, kSquare, current[14]);
    for (u32 round = 0; round < 3; ++round)
        for (u32 k = 0; k < 8; ++k) { select_code(k, 1 + k + 8 * round); check_layout(); }
    ll::data_offer(s, kEffects, 15, kSquare, current[15]);
    require(region_of(15, kSquare).state == dd::kOffered && s.data.count.misses == 0, "code kept data out of its pages");
    check_layout();
    std::printf("split ok\n");

    // Release: the send changes; the old region waits for stock's words and a block boundary; taken back first.
    make_table(4, 4000);
    reset_state(1);
    ll::data_offer(s, kEffects, 14, kLarge, current[14]);
    const u32 large = ll::data_take(s, 14, kLarge);
    requested[14] = kLarge; current[14] = kLarge;
    ll::data_offer(s, kEffects, 14, kMid, current[14]);       // the hook: before stock stores the number
    require(region_of(14, kLarge).state == dd::kLeaving, "the old region is not leaving");
    ll::data_release(s, alive, built, flagv, 0, 1000);
    ll::data_release(s, alive, built, flagv ^ 0x1000, 10, 1000);
    require(region_of(14, kLarge).state == dd::kLeaving, "freed while its effect was requested");
    requested[14] = kMid;                                // stock stored it; the old one fades out (current)
    ll::data_release(s, alive, built, flagv, 20, 1000);
    ll::data_release(s, alive, built, flagv ^ 0x1000, 30, 1000);
    require(region_of(14, kLarge).state == dd::kLeaving, "freed while its effect was current");
    // Selected again before it is freed: taken back where it was.
    ll::data_offer(s, kEffects, 14, kLarge, current[14]);
    require(region_of(14, kLarge).state == dd::kOffered && region_of(14, kLarge).base == large &&
            s.data.count.readopted == 1, "not taken back");
    ll::data_offer(s, kEffects, 14, kMid, current[14]);
    ll::data_take(s, 14, kMid);                          // the fade is over: kMid built in the slot
    current[14] = kMid;
    ll::data_release(s, alive, built, flagv, 40, 1000);           // first sight: not yet
    require(region_of(14, kLarge).state == dd::kLeaving, "freed at first sight");
    ll::data_release(s, alive, built, flagv, 50, 1000);           // no block boundary yet
    require(region_of(14, kLarge).state == dd::kLeaving, "freed before a block boundary");
    require(ll::data_release(s, alive, built, flagv ^ 0x1000, 60, 1000) == 1, "not freed after a block boundary");
    // Or after `settle` cycles with the flag seen the same (two flips between ticks).
    ll::data_offer(s, kEffects, 15, kSquare, current[15]);
    ll::data_take(s, 15, kSquare);
    requested[15] = kSquare; current[15] = kSquare;
    ll::data_offer(s, kEffects, 15, kSmall, current[15]);
    ll::data_take(s, 15, kSmall);
    requested[15] = kSmall; current[15] = kSmall;
    ll::data_release(s, alive, built, flagv, 100, 1000);
    ll::data_release(s, alive, built, flagv, 600, 1000);
    require(region_of(15, kSquare).state == dd::kLeaving, "freed before settling");
    require(ll::data_release(s, alive, built, flagv, 1200, 1000) == 1, "not freed after settling");
    check_layout();
    std::printf("release ok\n");

    // A selection without a declared buffer; a refused board; the benchmark's borrow.
    reset_state(1);
    ll::data_offer(s, kEffects, 14, kPlain, current[14]);
    require(s.data.count.no_buffer == 1 && ll::data_take(s, 14, kPlain) == 0, "an effect without a buffer got one");
    reset_state(2);
    ll::data_offer(s, kEffects, 14, kLarge, current[14]);
    require(s.data.count.refused == 1 && ll::data_take(s, 14, kLarge) == 0, "a refused board placed data");
    u32 status = 0;
    require(ll::data_borrow(s, 270000, &status) == 0 && status == 6, "a refused board lent a region");
    reset_state(1);
    const u32 lent = ll::data_borrow(s, 270000, &status);
    require(lent && status == 1 && lent % dd::kWay == 0 && lent + 270000 <= dd::kTop, "the borrow is not a send's place");
    ll::data_offer(s, kEffects, 14, kMid, current[14]);
    require(region_of(14, kMid).base + 176000 <= lent, "borrow overlapped");
    ll::data_give_back(s, lent);
    require(ll::data_borrow(s, 900000, &status) == 0 && status == 3, "a borrow larger than the spare L2");
    // A refused board: code loads as without the capability.
    reset_state(2);
    ll::data_offer(s, kEffects, 14, kLarge, current[14]);
    for (u32 k = 0; k < 4; ++k) select_code(k, 1 + k);
    require(s.count.misses == 0 && s.count.loads >= 4, "a refused board changed code placement");
    check_layout();
    std::printf("status ok\n");
    // Switching one send between large buffers, the other send empty: the hook runs before stock stores the number, so
    // the old region still leaves (its effect fades) when the new one is placed. The new one may overlap it (stock
    // builds the new effect in the send's one slot after the old one's fade), so it is offered at once and its init
    // takes L2. 271 KB -> 271 KB (another effect), and -> 353 KB.
    const u32 to[2] = {kLarge2, kPing};
    for (u32 c = 0; c < 2; ++c) {
        make_table(4, 4000);
        reset_state(1);
        ll::data_offer(s, kEffects, 14, kLarge, current[14]);
        require(ll::data_take(s, 14, kLarge) != 0, "the first buffer is not in L2");
        requested[14] = current[14] = kLarge;
        ll::data_offer(s, kEffects, 14, to[c], current[14]);          // the hook, old effect still current
        require(s.data.count.misses == 0, "a switch between large buffers missed while the old one faded");
        require(region_of(14, kLarge).state == dd::kLeaving && region_of(14, to[c]).state == dd::kOffered,
                "a switch did not leave the old region and offer the new");
        requested[14] = to[c];
        ll::data_release(s, alive, built, flagv, 0, 1000);              // fading: nothing freed
        ll::data_release(s, alive, built, flagv ^ 0x1000, 10, 1000);
        require(region_of(14, kLarge).state == dd::kLeaving, "the old region freed while its effect faded");
        require(ll::data_take(s, 14, to[c]) == region_of(14, to[c]).base, "the new init did not take L2");
        current[14] = to[c];                                           // built in the slot: the old object is gone
        // The other send cannot use the old region until it is freed (the old object may still run until then).
        ll::data_offer(s, kEffects, 15, kTiny, current[15]);
        check_layout();
        ll::data_release(s, alive, built, flagv, 20, 1000);
        ll::data_release(s, alive, built, flagv ^ 0x1000, 30, 1000);
        require(s.data.count.released == 1, "the old region was not freed after its fade");
        check_layout();
    }
    std::printf("switch ok\n");

    // The tick's late offer (a selection the hook did not see, e.g. a project load). Not yet built: offered, and the init
    // takes it. Already built (stock's current word is the effect): no offer. Built on scratch between the offer and the
    // init's lookup: the untaken offer is freed after a block boundary, and the other send can then use the room.
    make_table(4, 4000);
    reset_state(1);
    requested[14] = kHuge;                                             // stored without the hook
    ll::data_offer(s, kEffects, 14, kHuge, current[14]);
    require(ll::data_take(s, 14, kHuge) == region_of(14, kHuge).base, "a late offer before the init was not taken");
    current[14] = kHuge;
    reset_state(1);
    requested[14] = current[14] = kHuge;                               // built before the tick saw it
    ll::data_offer(s, kEffects, 14, kHuge, current[14]);
    require(s.data.count.built == 1 && s.data.count.placed == 0, "an offer for an effect already built");
    reset_state(1);
    requested[14] = kHuge;
    ll::data_offer(s, kEffects, 14, kHuge, current[14]);               // the tick's offer...
    current[14] = kHuge;                                               // ...but the init had already found none
    ll::data_offer(s, kEffects, 15, kLarge, current[15]);
    require(s.data.count.misses == 1, "the case did not starve the other send");
    ll::data_release(s, alive, built, flagv, 0, 1000);
    require(region_of(14, kHuge).state == dd::kOffered, "an untaken offer freed at first sight");
    require(ll::data_release(s, alive, built, flagv ^ 0x1000, 10, 1000) == 1 && s.data.count.orphaned == 1,
            "an offer its effect's init never took was kept");
    requested[15] = kLarge;
    ll::data_offer(s, kEffects, 15, kMid, current[15]);
    ll::data_offer(s, kEffects, 15, kLarge, current[15]);              // selected again: now it fits
    require(region_of(15, kLarge).state == dd::kOffered, "the other send did not get the freed room");
    check_layout();
    // A region an init took is never an orphan.
    reset_state(1);
    ll::data_offer(s, kEffects, 14, kMid, current[14]);
    ll::data_take(s, 14, kMid);
    requested[14] = current[14] = kMid;
    ll::data_release(s, alive, built, flagv, 0, 1000);
    ll::data_release(s, alive, built, flagv ^ 0x1000, 10, 1000);
    require(region_of(14, kMid).state == dd::kOffered, "a taken region freed as an orphan");
    std::printf("late offer ok\n");

    // All four region records in use: both sends switch twice while their old effects fade. A fifth request is counted
    // (full) and keeps stock's scratch; once the fades end the records come back.
    reset_state(1);
    ll::data_offer(s, kEffects, 14, kTiny, current[14]);
    ll::data_take(s, 14, kTiny);
    requested[14] = current[14] = kTiny;
    ll::data_offer(s, kEffects, 15, kSmall, current[15]);
    ll::data_take(s, 15, kSmall);
    requested[15] = current[15] = kSmall;
    ll::data_offer(s, kEffects, 14, kMid, current[14]);
    requested[14] = kMid;
    ll::data_offer(s, kEffects, 15, kTiny, current[15]);
    requested[15] = kTiny;
    u32 used = 0;
    for (u32 k = 0; k < dd::kRegions; ++k) used += s.data.region[k].state != dd::kFree;
    require(used == dd::kRegions, "the case did not fill the records");
    ll::data_offer(s, kEffects, 14, kLarge, current[14]);              // kMid (untaken) leaves; no record for kLarge
    requested[14] = kLarge;
    require(s.data.count.full == 1 && ll::data_take(s, 14, kLarge) == 0, "a fifth region without a record");
    check_layout();
    current[14] = kLarge; current[15] = kTiny;                         // built (kLarge on scratch, kTiny in L2)
    ll::data_take(s, 15, kTiny);
    ll::data_release(s, alive, built, flagv, 0, 1000);
    ll::data_release(s, alive, built, flagv ^ 0x1000, 10, 1000);
    used = 0;
    for (u32 k = 0; k < dd::kRegions; ++k) used += s.data.region[k].state != dd::kFree;
    require(used == 1 && region_of(15, kTiny).state == dd::kOffered, "the records did not come back");
    std::printf("records ok\n");

    // The device glue's pure parts (L2Loader.cpp): the hook's gate and the tick's late offer from the loader's own
    // selection. Not here: stock's words themselves (effect_alive, effect_built, the current word data_select passes).
    make_table(4, 4000);
    reset_state(1);
    require(!ll::data_wants(s, 3, kLarge) && ll::data_wants(s, 14, kLarge) && ll::data_wants(s, 15, kLarge),
            "the gate is not the sends'");
    ll::data_offer(s, kEffects, 14, kLarge, current[14]);
    require(!ll::data_wants(s, 14, kLarge) && ll::data_wants(s, 14, kMid), "the gate offers a selection twice");
    require(ll::data_late(s, 14) == ll::kNone && ll::data_late(s, 15) == ll::kNone, "a late offer with nothing selected");
    ll::request(s, *table, 15, kMid);                                   // stock stored it; the hook did not run
    s.pending = 0;
    require(ll::data_late(s, 15) == kMid, "the tick does not offer the loader's own selection");
    ll::data_offer(s, kEffects, 15, kMid, current[15]);
    require(ll::data_late(s, 15) == ll::kNone, "the tick offers it again");
    // Counted once: re-placing the other send's untaken offer is not a miss; losing its place is (displaced).
    reset_state(1);
    ll::data_offer(s, kEffects, 14, kSmall, current[14]);
    ll::data_offer(s, kEffects, 15, kMid, current[15]);
    require(s.data.count.placed == 2 && s.data.count.misses == 0 && s.data.count.displaced == 0, "re-placing counted");
    ll::data_offer(s, kEffects, 15, kMax, current[15]);                  // kMid leaves; kMax takes all, kSmall loses
    require(s.data.count.displaced == 1 && s.data.count.placed == 3, "a displaced offer not counted as such");
    // The split as loaded: this table's code ranges end at or below kFloor, so the board may place data; a table whose
    // wide range runs past it (records built without the split) is refused.
    require(ll::data_split_ok(*table) == (kA1 + kA1n <= dd::kFloor), "the loaded split is not checked");
    {
        ll::Table wider = *table;
        wider.range[1].bytes = dd::kFloor - kA1 + 32;
        require(!ll::data_split_ok(wider), "a code range past kFloor was accepted");
        wider.range[1].bytes = dd::kFloor - kA1;
        require(ll::data_split_ok(wider), "a code range ending at kFloor was refused");
    }
    std::printf("glue ok\n");

    // An engine reset re-inits the object still fading out while its region leaves: it moves to scratch, so taking
    // the region back when the effect is selected again leaves an offer nothing takes, freed after a block boundary.
    reset_state(1);
    ll::data_offer(s, kEffects, 14, kLarge, current[14]);
    require(ll::data_take(s, 14, kLarge) != 0, "the case did not start in L2");
    requested[14] = current[14] = kLarge;
    ll::data_offer(s, kEffects, 14, kMid, current[14]);
    requested[14] = kMid;
    require(ll::data_take(s, 14, kLarge) == 0, "a reset re-init took a leaving region");   // the reset: scratch
    ll::data_offer(s, kEffects, 14, kLarge, current[14]);               // selected again before its fade ended
    requested[14] = kLarge;
    require(region_of(14, kLarge).state == dd::kOffered && !region_of(14, kLarge).taken, "not taken back untaken");
    ll::data_release(s, alive, built, flagv, 0, 1000);
    ll::data_release(s, alive, built, flagv ^ 0x1000, 10, 1000);
    bool held = false;
    for (u32 k = 0; k < dd::kRegions; ++k)
        held |= s.data.region[k].state == dd::kOffered && s.data.region[k].track == 14 && s.data.region[k].number == kLarge;
    require(!held && s.data.count.orphaned >= 1, "a region its reset object left kept until the send changes");
    std::printf("reset ok\n");
}

// Random selections, fades, builds, engine resets, ticks with late offers, and flips. Stock as the planner sees it: each
// send has one object, the effect in its slot (current). Selecting an effect stores it as requested (through the hook,
// or now and then without it, as a project load does); the object fades for a few steps while requested is another
// effect, then the requested effect is built in its slot (its init takes its region or scratch) and becomes current. A
// reset re-inits the object in the slot. After every step: the layout invariants, every live object's buffer still its
// region's (never freed or moved, whether the object is requested or fading out), and no other send's region over it.
struct Object { u32 number, buffer, fade; };
void random_cases() {
    u32 placed = 0, misses = 0, released = 0, orphaned = 0, takes = 0, l2_takes = 0, fading = 0, full = 0, late = 0;
    for (u32 round = 0; round < 40; ++round) {
        make_table(10, round % 2 ? 40000 : 12000);
        reset_state(1);
#ifdef OPXY_MULTI_LFO_FAST
        require(dd::reserve_lfo(s.data), "no room at startup");
#endif
        Object object[16] = {};
        u32 now = 0;
        for (u32 n = 0; n < 4000; ++n) {
            now += 100 + next() % 3000;
            const u32 what = next() % 12;
            const u32 track = 14 + next() % 2;
            if (what < 2) {
                select_code(next() % 8, 1 + next() % 10);
            } else if (what < 4) {
                // The user selects an effect on a send: the hook (before stock stores it), then stock stores it.
                const u32 number = kAll[next() % 10];
                ll::request(s, *table, track, number);
                s.pending = 0;
                if (next() % 4 && ll::data_wants(s, track, number))   // as L2Loader.cpp's hook
                    ll::data_offer(s, kEffects, track, number, current[track]);
                requested[track] = number;
                run_job();
            } else if (what < 7) {
                // The audio task's step on the send: the old object fades; once faded, the requested one is built.
                if (!requested[track] || requested[track] == current[track]) continue;
                if (object[track].fade < 2 + object[track].number % 3) { ++object[track].fade; ++fading; continue; }
                const u32 got = ll::data_take(s, track, requested[track]);
                ++takes;
                if (got) ++l2_takes;
                object[track] = Object{requested[track], got, 0};
                current[track] = requested[track];
            } else if (what < 8) {
                // Stock's engine reset: the object in the slot inits again.
                if (!current[track]) continue;
                object[track].buffer = ll::data_take(s, track, current[track]);
            } else {
                // The tick: a selection the hook did not see, then the leaving regions and untaken offers.
                for (u32 t = 14; t < 16; ++t) {
                    const u32 number = ll::data_late(s, t);     // as L2Loader.cpp's tick
                    if (number != ll::kNone) {
                        ll::data_offer(s, kEffects, t, number, current[t]);
                        ++late;
                    }
                }
                if (next() % 2) flagv ^= 0x1000;
                released += ll::data_release(s, alive, built, flagv, now, 20000);
            }
            check_layout();
            for (u32 t = 14; t < 16; ++t) {
                const Object& o = object[t];
                if (!o.number || !o.buffer) continue;
                bool kept = false;
                for (u32 k = 0; k < dd::kRegions; ++k) {
                    const dd::Region& r = s.data.region[k];
                    if (r.state == dd::kFree) continue;
                    if (r.track == t && r.number == o.number && r.base == o.buffer) kept = true;
                    else if (r.track != t)
                        require(o.buffer + data_bytes_of(o.number) <= r.base || r.base + r.bytes <= o.buffer,
                                "another send's region over a live buffer");
                }
                require(kept, "a region freed or moved while its effect may run");
            }
            const Object& a = object[14];
            const Object& b = object[15];
            if (a.buffer && b.buffer)
                require(a.buffer + data_bytes_of(a.number) <= b.buffer || b.buffer + data_bytes_of(b.number) <= a.buffer,
                        "the two sends' live buffers overlap");
        }
        placed += s.data.count.placed;
        misses += s.data.count.misses;
        orphaned += s.data.count.orphaned;
        full += s.data.count.full;
    }
    require(l2_takes > 0 && released > 0 && placed > 0 && fading > 0 && late > 0 && orphaned > 0,
            "the random cases never exercised placement, fades, late offers and release");
    std::printf("random ok: placed %u, misses %u, full %u, released %u, orphaned %u, late offers %u, inits %u (%u in L2), "
                "fade steps %u, code writes %u\n", placed, misses, full, released, orphaned, late, takes, l2_takes, fading,
                code_writes);
}
}

static void file_cases() {
    make_table(8, 4000);
    reset_state(1);
    require(!ll::data_file_take(s, 13, kPing, 4) && !ll::data_file_take(s, 14, 0, 4) &&
            !ll::data_file_take(s, 14, kPing, 3) && !ll::data_file_take(s, 14, kPing, 524292), "invalid file");
    const u32 a = ll::data_file_take(s, 14, kPing, 352800);
    require(a && ll::data_file_take(s, 14, kPing, 352800) == a, "file reset moved its buffer");
    require(!ll::data_file_take(s, 15, kPing, 352800), "second file overfilled pool");
    current[14] = kPing;
    ll::data_offer(s, kEffects, 14, kPlain, current[14]);
    for (u32 n = 0; n < 3; ++n)
        require(!ll::data_release(s, alive, built, n & 1, n, 1000, built), "file freed during fade");
    current[14] = kPlain;
    require(!ll::data_release(s, alive, built, 1, 5, 1000, built), "file freed before boundary");
    require(ll::data_release(s, alive, built, 0, 6, 1000, built) == 1, "file buffer leaked");
    require(ll::data_file_take(s, 15, kMax, 524288) == dd::kFloor, "file missed whole pool");
    require(ll::data_file_take(s, 15, kSquare, 262144) == dd::kTop - 262144, "file replacement");
    ll::data_offer(s, kEffects, 14, kSquare, current[14]);
    require(ll::data_take(s, 14, kSquare) == dd::kFloor, "mixed built-in and file buffers");
    check_layout();
    reset_state(2);
    require(!ll::data_file_take(s, 15, kSquare, 262144), "file ignored bank refusal");
    std::printf("file buffers ok\n");
}

int main() {
    require(ll::startup_banks(0, 0, 0, true) == 0xfc, "warm start did not request the six spare banks");
    require(ll::startup_banks(0, 0, 0, false) == 0x0c, "wide-only start requested data banks");
    for (u32 status = 1; status < 256; ++status)
        require(!ll::startup_banks(status, 0, 0, true), "initialized or partial banks were reset");
    for (u32 bit = 4; bit < 256; bit <<= 1) {
        const u32 allowed = bit < 16 ? 0 : 0x0c;
        require(ll::startup_banks(0, bit, 0, true) == allowed &&
                ll::startup_banks(0, bit << 16, 0, true) == allowed &&
                ll::startup_banks(0, 0, bit, true) == allowed, "inaccessible bank selected");
    }
    fixed_cases();
#ifdef OPXY_MULTI_LFO_FAST
    reset_state(2);
    require(!dd::reserve_lfo(s.data), "refused board reserved L2");
    reset_state(0);
    require(!dd::reserve_lfo(s.data), "pending board reserved L2");
    reset_state(1);
    require(dd::reserve_lfo(s.data) && !dd::reserve_lfo(s.data), "reservation must occur once");
    const u32 floor = dd::kFloor + 24 * 1024, available = 488 * 1024;
    require(dd::buffer_floor(s.data) == floor && floor + available == dd::kTop, "reservation size");
    u32 status = 0;
    require(!ll::data_borrow(s, available + 4, &status) && status == 3, "oversize benchmark buffer");
    require(ll::data_borrow(s, available, &status) == floor && status == 1, "exact benchmark buffer");
    ll::data_give_back(s, floor);
    require(!ll::data_file_take(s, 14, kMax, 524288), "oversize file buffer");
    require(ll::data_file_take(s, 14, kSquare, 262144) == dd::kTop - 262144, "file placement");
    ll::data_offer(s, kEffects, 15, kSquare, 0);
    require(!ll::data_take(s, 15, kSquare), "too-large pair did not fall back");
    ll::data_offer(s, kEffects, 15, kSmall, 0);
    require(ll::data_take(s, 15, kSmall) >= floor, "small pair did not fit");
    check_layout();
    reset_state(1);
    ll::data_offer(s, kEffects, 14, kMax, 0);
    require(!dd::reserve_lfo(s.data) && ll::data_take(s, 14, kMax) == dd::kFloor, "late reservation moved FX");
    reset_state(1);
    require(dd::reserve_lfo(s.data), "audio startup");
    ll::data_offer(s, kEffects, 14, kPing, 0);
    ll::data_offer(s, kEffects, 15, kSmall, 0);
    require(ll::data_take(s, 14, kPing) >= floor && ll::data_take(s, 15, kSmall) >= floor, "Ping Pong pair");
    check_layout();
    std::printf("LFO reservation ok\n");
#endif
    random_cases();
    file_cases();
    std::printf("ok\n");
    return 0;
}
