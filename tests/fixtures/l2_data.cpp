// Host test of the l2_data capability's planner (l2_loader.hpp, l2_data.hpp; compiled with -DOPXY_L2_WIDE=1
// -DOPXY_L2_DATA=1): send effects' buffers placed in the spare L2 beside the on-chip loader's code.
// Fixed cases: a lone buffer at the top on a whole 8 KB way; a second one 4 KB of cache phase away; offers no init
// has taken placed again largest first; a taken region never moves; code keeps its claim (data never below the
// floor, the most code any selection can need, so a worst-case selection made after the buffers still loads whole;
// code placement steps over data); a leaving region freed only once its effect is gone and a block boundary
// has passed, taken back when selected again first; the benchmark's borrow; a board that refused the spare L2.
// Then random selections of code and effects with inits, ticks and block flips, checking after every step: data
// regions inside the spare L2, line-aligned, apart from each other and from every code blob in the arena, never below
// the floor they were placed against, never moved or freed while an effect that took one may run, and no code byte
// ever written into a data region.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <utility>
#include <vector>
#include "l2_loader.hpp"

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

const u32 kA0 = 0x08025000, kA0n = 0xfc00, kA1 = 0x08040000, kA1n = 0x40000;
// Effect numbers, named by buffer size (kNone: an effect without a buffer).
const u32 kLarge = 0x8d100010, kPing = 0x8d100020, kHuge = 0x8d100030, kSquare = 0x8d100040, kMid = 0x8d100050,
          kSmall = 0x8d100060, kTiny = 0x8d100070, kPlain = 0x8d100080;
const dd::Effect kEffectList[] = {
    {reinterpret_cast<const void*>(static_cast<__UINTPTR_TYPE__>(kLarge)), 270000},
    {reinterpret_cast<const void*>(static_cast<__UINTPTR_TYPE__>(kPing)), 352800},
    {reinterpret_cast<const void*>(static_cast<__UINTPTR_TYPE__>(kHuge)), 400000},
    {reinterpret_cast<const void*>(static_cast<__UINTPTR_TYPE__>(kSquare)), 262144},
    {reinterpret_cast<const void*>(static_cast<__UINTPTR_TYPE__>(kMid)), 176000},
    {reinterpret_cast<const void*>(static_cast<__UINTPTR_TYPE__>(kSmall)), 80000},
    {reinterpret_cast<const void*>(static_cast<__UINTPTR_TYPE__>(kTiny)), 60000},
    {nullptr, 4096},                                                    // an effect a link left out: never matched
};
const dd::Effects kEffects = {8, kEffectList};
const u32 kAll[] = {kLarge, kPing, kHuge, kSquare, kMid, kSmall, kTiny, kPlain};

// Code blobs: machine numbers 1..n, class 0 (engines) and a few send effects (class 1, numbers of the effects above).
std::vector<ll::Blob> blobs;
std::vector<ll::Segment> segs;
std::vector<ll::Entry> ents;
ll::State s;
ll::Table* table;
u32 flagv = 0, code_into_data = 0, code_writes = 0;

bool in_data(u32 a) {
    for (u32 k = 0; k < dd::kRegions; ++k) {
        const dd::Region& r = s.data.region[k];
        if (r.state != dd::kFree && a >= r.base && a < r.base + r.bytes) return true;
    }
    return false;
}
u32 f_flag() { return flagv; }
void f_store(u32, u32) {}
void f_copy(u32 to, u32, u32 n) { for (u32 i = 0; i < n; i += 32) { ++code_writes; if (in_data(to + i)) ++code_into_data; } }
void f_half(u32 at, u16) { ++code_writes; if (in_data(at)) ++code_into_data; }
void f_flush(u32, u32) {}
bool f_in_use(const ll::Blob&) { return false; }
u32 masked = 0;
u32 f_mask() { ++masked; return 0; }
void f_unmask(u32) { require(masked > 0, "unmask without mask"); --masked; }
const ll::Platform plat = {f_flag, f_store, f_copy, f_half, f_flush, f_in_use, f_mask, f_unmask};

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
// More engines (numbers 100..): `count` of `bytes` each, the table rebuilt around them.
void grow_table(u32 count, u32 bytes) {
    for (u32 i = 0; i < count; ++i) {
        ll::Blob b = blobs[i];
        b.number = 100 + i;
        b.bytes = bytes + 32 * i;
        blobs.push_back(b);
    }
    static std::vector<unsigned char> storage;
    const u32 n = blobs.size();
    storage.assign(sizeof(ll::Table) + sizeof(const ll::Blob*) * n, 0);
    ll::Table* grown = reinterpret_cast<ll::Table*>(storage.data());
    grown->count = n;
    grown->range[0] = table->range[0];
    grown->range[1] = table->range[1];
    for (u32 i = 0; i < n; ++i) grown->blob[i] = &blobs[i];
    table = grown;
}
void reset_state(u32 ready) {
    s = ll::State();
    for (u32 k = 0; k < ll::kSlots; ++k) s.wanted[k] = ll::kNone;
    s.wide = 1;
    s.data.ready = ready;
}
void run_job() {
    for (u32 guard = 0; guard < 10000; ++guard) {
        const ll::Result r = ll::step(s, *table, plat);
        require(masked == 0, "step left interrupts masked");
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
// loads (data never holds bytes the code reserve keeps).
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
    require(s.count.misses == 0, "a selected machine missed after data took its room");
}

// The invariants every step keeps.
void check_layout() {
    const u32 n = table->count;
    for (u32 k = 0; k < dd::kRegions; ++k) {
        const dd::Region& r = s.data.region[k];
        if (r.state == dd::kFree) continue;
        require(r.base >= dd::kBottom && r.base + r.bytes <= dd::kTop, "a data region outside the spare L2");
        require(r.base % 32 == 0, "a data region not on a cache line");
        for (u32 j = k + 1; j < dd::kRegions; ++j) {
            const dd::Region& o = s.data.region[j];
            if (o.state != dd::kFree)
                require(r.base + r.bytes <= o.base || o.base + o.bytes <= r.base, "two data regions overlap");
        }
        for (u32 i = 0; i < n; ++i)
            if (s.at[i])
                require(r.base + r.bytes <= s.at[i] || s.at[i] + blobs[i].bytes <= r.base, "a data region overlaps code");
    }
    require(code_into_data == 0, "code was written into a data region");
}
dd::Region& region_of(u32 track, u32 number) {
    for (u32 k = 0; k < dd::kRegions; ++k) {
        dd::Region& r = s.data.region[k];
        if (r.state != dd::kFree && r.track == track && r.number == number) return r;
    }
    require(false, "no region for the effect");
    return s.data.region[0];
}

// Stock's words, simulated: each send's requested and current (fading) effect.
u32 requested[16], current[16];
bool alive(u32 track, u32 number) { return requested[track] == number || current[track] == number; }

void fixed_cases() {
    make_table(8, 6000);
    // A lone buffer: at the top, on a whole way (phase 0).
    reset_state(1);
    ll::data_offer(s, *table, kEffects, 14, kLarge);
    dd::Region& m = region_of(14, kLarge);
    require(m.state == dd::kOffered && m.base % dd::kWay == 0 && m.base + m.bytes <= dd::kTop &&
            m.base + m.bytes + dd::kWay > dd::kTop, "a lone buffer is not at the top on phase 0");
    // The other send's (the first one's init has taken it): below it, 4 KB of cache phase away.
    require(ll::data_take(s, 14, kLarge) == m.base, "init did not take the offered region");
    ll::data_offer(s, *table, kEffects, 15, kPing);
    dd::Region& p = region_of(15, kPing);
    require(p.state == dd::kOffered && p.base % dd::kWay == dd::kWay / 2 && p.base + p.bytes <= m.base,
            "a second buffer is not below the first, half a way apart");
    require(s.data.count.fallbacks == 0, "a cache-phase placement fell back");
    check_layout();
    std::printf("spread ok: %#x %#x\n", m.base, p.base);

    // Offers no init has taken: placed again largest first (the larger above whichever came first).
    reset_state(1);
    ll::data_offer(s, *table, kEffects, 14, kLarge);
    ll::data_offer(s, *table, kEffects, 15, kHuge);
    require(region_of(15, kHuge).base > region_of(14, kLarge).base, "not largest first");
    // A taken region never moves.
    reset_state(1);
    ll::data_offer(s, *table, kEffects, 14, kLarge);
    const u32 taken = ll::data_take(s, 14, kLarge);
    require(taken && taken == region_of(14, kLarge).base && region_of(14, kLarge).taken, "init did not take its region");
    ll::data_offer(s, *table, kEffects, 15, kHuge);
    require(region_of(14, kLarge).base == taken, "a taken region moved");
    require(ll::data_take(s, 15, kLarge) == 0 && ll::data_take(s, 14, kPing) == 0, "init took another send's region");
    check_layout();
    std::printf("largest first ok\n");

    // Code first: the floor is the wide range's bottom plus the most code any selection can need at once (the 8
    // largest engine blobs and the 2 largest effect blobs), whatever is selected now; data never goes below it.
    // Engines of 20 KB (8 of them: 160 KB) and 4 smaller ones that do not count, effects of 12 KB (2 count).
    make_table(8, 4000);
    grow_table(4, 2048);
    for (ll::Blob& b : blobs) if (b.number <= 8) b.bytes = 20000; else if (b.cls && b.number != kPlain) b.bytes = 12000;
    reset_state(1);
    std::vector<u32> engines, effects;
    for (const ll::Blob& b : blobs) (b.cls ? effects : engines).push_back((b.bytes + 31) & ~31u);
    std::sort(engines.rbegin(), engines.rend());
    std::sort(effects.rbegin(), effects.rend());
    u32 reserve = 0;
    for (u32 i = 0; i < 8 && i < engines.size(); ++i) reserve += engines[i];
    for (u32 i = 0; i < 2 && i < effects.size(); ++i) reserve += effects[i];
    require(ll::code_reserve(*table) == reserve, "the code reserve is not the 8 largest engines and 2 largest effects");
    const u32 floor = ll::data_floor(s, *table);
    // Data first, on an empty arena: two buffers that would reach into the reserve, then the worst-case selection.
    // Every selected machine finds room for its code; the buffer that does not fit above the floor keeps scratch.
    ll::data_offer(s, *table, kEffects, 14, kHuge);
    ll::data_offer(s, *table, kEffects, 15, kLarge);
    for (u32 k = 0; k < dd::kRegions; ++k)
        if (s.data.region[k].state != dd::kFree) require(s.data.region[k].base >= floor, "data below the code's floor");
    select_worst();
    check_layout();
    require(floor == ((kA1 + reserve + 31) & ~31u), "the floor is not the code reserve");
    require(s.data.count.misses == 1, "the buffers did not leave the reserve to code");
    // Where the reserve leaves room, data does use the wide range.
    reset_state(1);
    ll::data_offer(s, *table, kEffects, 14, kHuge);
    ll::data_offer(s, *table, kEffects, 15, kMid);
    const u32 lowest = s.data.count.lowest;
    require(s.data.count.misses == 0 && lowest < dd::kUpper && lowest >= floor, "data did not use the wide range above the floor");
    select_worst();
    check_layout();
    // Machines selected one after another (the earlier ones linger in the arena until evicted): code that would land on
    // data steps over it or evicts what lingers, never takes its bytes.
    make_table(16, 4000);
    for (ll::Blob& b : blobs) b.bytes = b.cls ? 4000 : 20000;
    reset_state(1);
    ll::data_offer(s, *table, kEffects, 14, kHuge);
    ll::data_offer(s, *table, kEffects, 15, kMid);
    require(s.data.count.lowest < dd::kUpper, "the case never put data in the wide range");
    for (u32 round = 0; round < 2; ++round)
        for (u32 k = 0; k < 8; ++k) { select_code(k, 1 + k + 8 * round); check_layout(); }
    // A reserve as large as the wide range leaves data the data-only pages.
    make_table(10, 4000);
    for (ll::Blob& b : blobs) b.bytes = 40000;
    reset_state(1);
    require(ll::code_reserve(*table) >= kA1n && ll::data_floor(s, *table) == dd::kUpper, "a full reserve let data in");
    ll::data_offer(s, *table, kEffects, 14, kLarge);
    require(region_of(14, kLarge).base >= dd::kUpper, "data under a full reserve");
    std::printf("code first ok: floor %#x, lowest data %#x\n", floor, lowest);

    // Release: the send changes; the old region waits for stock's words and a block boundary; taken back first.
    make_table(4, 4000);
    reset_state(1);
    requested[14] = kLarge; current[14] = kLarge;
    ll::data_offer(s, *table, kEffects, 14, kLarge);
    const u32 large = ll::data_take(s, 14, kLarge);
    ll::data_offer(s, *table, kEffects, 14, kMid);       // the hook: before stock stores the number
    require(region_of(14, kLarge).state == dd::kLeaving, "the old region is not leaving");
    ll::data_release(s, alive, flagv, 0, 1000);
    ll::data_release(s, alive, flagv ^ 0x1000, 10, 1000);
    require(region_of(14, kLarge).state == dd::kLeaving, "freed while its effect was requested");
    requested[14] = kMid;                                // stock stored it; the old one fades out (current)
    ll::data_release(s, alive, flagv, 20, 1000);
    ll::data_release(s, alive, flagv ^ 0x1000, 30, 1000);
    require(region_of(14, kLarge).state == dd::kLeaving, "freed while its effect was current");
    // Selected again before it is freed: taken back where it was.
    ll::data_offer(s, *table, kEffects, 14, kLarge);
    require(region_of(14, kLarge).state == dd::kOffered && region_of(14, kLarge).base == large &&
            s.data.count.readopted == 1, "not taken back");
    ll::data_offer(s, *table, kEffects, 14, kMid);
    current[14] = kMid;                                  // the fade is over
    ll::data_release(s, alive, flagv, 40, 1000);           // first sight: not yet
    require(region_of(14, kLarge).state == dd::kLeaving, "freed at first sight");
    ll::data_release(s, alive, flagv, 50, 1000);           // no block boundary yet
    require(region_of(14, kLarge).state == dd::kLeaving, "freed before a block boundary");
    require(ll::data_release(s, alive, flagv ^ 0x1000, 60, 1000) == 1, "not freed after a block boundary");
    // Or after `settle` cycles with the flag seen the same (two flips between ticks).
    ll::data_offer(s, *table, kEffects, 15, kSquare);
    requested[15] = kSquare; current[15] = kSquare;
    ll::data_offer(s, *table, kEffects, 15, kSmall);
    requested[15] = kSmall; current[15] = kSmall;
    ll::data_release(s, alive, flagv, 100, 1000);
    ll::data_release(s, alive, flagv, 600, 1000);
    require(region_of(15, kSquare).state == dd::kLeaving, "freed before settling");
    require(ll::data_release(s, alive, flagv, 1200, 1000) == 1, "not freed after settling");
    check_layout();
    std::printf("release ok\n");

    // A selection without a declared buffer; a refused board; the benchmark's borrow.
    reset_state(1);
    ll::data_offer(s, *table, kEffects, 14, kPlain);
    require(s.data.count.no_buffer == 1 && ll::data_take(s, 14, kPlain) == 0, "an effect without a buffer got one");
    reset_state(2);
    ll::data_offer(s, *table, kEffects, 14, kLarge);
    require(s.data.count.refused == 1 && ll::data_take(s, 14, kLarge) == 0, "a refused board placed data");
    u32 status = 0;
    require(ll::data_borrow(s, *table, 270000, &status) == 0 && status == 6, "a refused board lent a region");
    reset_state(1);
    const u32 lent = ll::data_borrow(s, *table, 270000, &status);
    require(lent && status == 1 && lent % dd::kWay == 0 && lent + 270000 <= dd::kTop, "the borrow is not a send's place");
    ll::data_offer(s, *table, kEffects, 14, kPing);
    require(region_of(14, kPing).base + 352800 <= lent || region_of(14, kPing).state == dd::kFree, "borrow overlapped");
    ll::data_give_back(s, lent);
    require(ll::data_borrow(s, *table, 900000, &status) == 0 && status == 3, "a borrow larger than the spare L2");
    // Without the wide range checked usable, data keeps to the data-only pages.
    reset_state(1);
    s.wide = 2;
    ll::data_offer(s, *table, kEffects, 14, kHuge);
    ll::data_offer(s, *table, kEffects, 15, kPing);
    require(region_of(14, kHuge).base >= dd::kUpper && s.data.count.misses == 1, "data used a refused wide range");
    check_layout();
    std::printf("status ok\n");
}

// Random selections, inits, ticks and flips.
struct Object { bool live; u32 number, buffer; };
void random_cases() {
    u32 placed = 0, misses = 0, released = 0, takes = 0, l2_takes = 0;
    for (u32 round = 0; round < 40; ++round) {
        make_table(10, round % 2 ? 40000 : 12000);
        reset_state(1);
        for (u32 t = 0; t < 16; ++t) requested[t] = current[t] = 0;
        Object object[16] = {};
        u32 now = 0;
        for (u32 n = 0; n < 3000; ++n) {
            now += 100 + next() % 3000;
            const u32 what = next() % 10;
            if (what < 2) {
                select_code(next() % 8, 1 + next() % 10);
            } else if (what < 4) {
                // The user selects an effect on a send: the hook, then stock stores it; the old one fades out.
                const u32 track = 14 + next() % 2, number = kAll[next() % 8];
                const u32 slot = ll::slot_of(track);
                ll::request(s, *table, track, number);
                s.pending = 0;
                const u32 before = s.data.count.placed;
                ll::data_offer(s, *table, kEffects, track, number);
                const u32 floor = ll::data_floor(s, *table);
                if (s.data.count.placed != before)
                    for (u32 k = 0; k < dd::kRegions; ++k) {
                        const dd::Region& r = s.data.region[k];
                        if (r.state == dd::kOffered && !r.taken) require(r.base >= floor, "an offer below the floor");
                    }
                requested[track] = number;
                (void)slot;
                run_job();
            } else if (what < 6) {
                // The audio task builds the requested effect on a send (init): it takes its region or scratch.
                const u32 track = 14 + next() % 2;
                if (!requested[track]) continue;
                const u32 got = ll::data_take(s, track, requested[track]);
                ++takes;
                if (got) ++l2_takes;
                object[track] = Object{true, requested[track], got};
                current[track] = requested[track];
            } else if (what < 8) {
                // A fade ends: the old object is gone.
                const u32 track = 14 + next() % 2;
                if (object[track].live && object[track].number != requested[track]) object[track].live = false;
                current[track] = requested[track];
            } else {
                if (next() % 2) flagv ^= 0x1000;
                released += ll::data_release(s, alive, flagv, now, 20000);
            }
            check_layout();
            // An object that took L2 and may still run keeps its region where it was.
            for (u32 track = 14; track < 16; ++track) {
                const Object& o = object[track];
                if (!o.live || !o.buffer || !alive(track, o.number)) continue;
                bool kept = false;
                for (u32 k = 0; k < dd::kRegions; ++k) {
                    const dd::Region& r = s.data.region[k];
                    kept |= r.state != dd::kFree && r.track == track && r.number == o.number && r.base == o.buffer;
                }
                require(kept, "a region freed or moved while its effect may run");
            }
        }
        placed += s.data.count.placed;
        misses += s.data.count.misses;
    }
    require(l2_takes > 0 && released > 0 && placed > 0, "the random cases never exercised placement and release");
    std::printf("random ok: placed %u, misses %u, released %u, inits %u (%u in L2), code writes %u\n", placed, misses,
                released, takes, l2_takes, code_writes);
}
}

int main() {
    fixed_cases();
    random_cases();
    std::printf("ok\n");
    return 0;
}
