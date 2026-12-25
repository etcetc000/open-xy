// Host test of the overload relief's decision (AudioRelief.hpp): blocks of a chosen cost against a period, with
// voices that cost something each, a part no voice removes, and the relief as AudioRelief.cpp applies it.
#include <cstdio>
#include <cstdlib>
#include "AudioRelief.hpp"

using namespace opxy;
namespace ar = opxy::platform::audio_relief;

namespace {
const u32 kPeriod = 1000;

struct Run {
    u32 budget, active, cuts, given, longest;   // longest: blocks in a row that left the rest no time
};

/// `blocks` blocks costing `fixed` + `voice` per voice, starting from stock's floor (12 + 1); overloaded for the
/// first `overload` blocks only; `relief` off is stock's wait.
Run play(u32 fixed, u32 voice, u32 blocks, u32 overload, bool relief = true) {
    ar::State s = {};
    Run r = {12, 13, 0, 0, 0};
    u32 behind = 0, starved = 0;
    for (u32 i = 0; i < blocks; ++i) {
        const u32 cost = i < overload ? fixed + voice * r.active : kPeriod / 2;
        const u32 at = behind + cost, idle = at < kPeriod ? kPeriod - at : 0;
        behind = at < kPeriod ? 0 : (at - kPeriod) % kPeriod;   // a binary semaphore forgets whole periods
        starved = idle ? 0 : starved + 1;
        if (starved > r.longest) r.longest = starved;
        if (!relief || !ar::block(s, cost, idle, idle != 0)) continue;
        if (ar::cuts(r.budget, r.active)) {
            r.budget = ar::lower(r.budget, r.active);
            if (r.active > r.budget + 1) r.active = r.budget + 1;
            ++r.cuts;
        } else if (s.none) {
            ++r.given;
            behind = starved = 0;
        }
    }
    return r;
}

void require(bool ok, const char* message, const Run& r) {
    if (ok) return;
    std::fprintf(stderr, "%s: budget %u active %u cuts %u given %u longest %u\n", message, r.budget, r.active, r.cuts,
                 r.given, r.longest);
    std::exit(1);
}
}

int main() {
    Run r = play(400, 40, 4000, 4000);
    require(!r.cuts && !r.given, "a load that leaves time is left alone", r);
    r = play(400, 60, 4000, ar::kWindow * 3 / 4);
    require(!r.cuts && !r.given, "a short overload costs nothing", r);
    r = play(400, 60, 4000, 4000);
    require(400 + 60 * r.active < 1000 && r.active >= 8 && !r.given, "cuts only until there is time again", r);
    require(r.longest <= ar::kWindow + 8 * ar::kStep, "and soon", r);
    r = play(400, 60, 4000, 4000, false);
    require(r.active == 13 && r.longest == 4000, "without it the rest never runs again", r);
    r = play(1200, 60, 4000, 4000);
    require(r.active == 1 && r.given > 400, "too much without voices: the rest gets boundaries", r);
    require(r.longest <= ar::kWindow + 13 * ar::kStep, "from the last cut on", r);
    require(r.budget || r.active == 1, "the budget is only spent on voices", r);

    // Close to the boundary but on time, at the device's scale: voices may go, but no block is ever repeated.
    for (u32 percent = 90; percent < 100; ++percent) {
        const u32 device = 580498, cost = device / 100 * percent;
        ar::State near = {};
        for (u32 i = 0; i < 6890; ++i) {
            const bool acts = ar::block(near, cost, device - cost, true);
            if ((acts && percent < 97) || near.none) {
                std::fprintf(stderr, "on time at %u %%: block %u\n", percent, i);
                return 1;
            }
        }
    }
    // A stall is told from blocks that are on time by the boundary, whatever the wait itself costs.
    for (u32 cost = 100; cost < 20000; cost *= 3) {
        ar::State stall = {};
        u32 passes = 0;
        for (u32 i = 0; i < 4096; ++i) passes += ar::block(stall, 580498, cost, false) && stall.none;
        if (!passes && cost < 580498 >> ar::kShare) { std::fprintf(stderr, "stall missed, wait %u\n", cost); return 1; }
    }
    // Also after a time of blocks that were on time, and only when not one block of the window was.
    ar::State later = {};
    for (u32 i = 0; i < 2 * ar::kWindow; ++i) ar::block(later, 290249, 290249, true);
    u32 passes = 0;
    for (u32 i = 0; i < 2 * ar::kWindow; ++i) passes += ar::block(later, 580498, 0, false) && later.none;
    if (!passes) { std::fprintf(stderr, "a stall after playing on time is missed\n"); return 1; }
    ar::State once = {};
    for (u32 i = 0; i < ar::kWindow; ++i) ar::block(once, 580498, 0, i == 9);
    if (!once.starved || once.none) { std::fprintf(stderr, "one block on time still lets a boundary pass\n"); return 1; }
    r = play(985, 1, 4000, 4000);
    require(!r.given, "a fixed load that is on time keeps every block", r);
    if (ar::lower(24, 15) != 14 || ar::lower(12, 13) != 11 || ar::lower(1, 9) != 0) return 1;
    if (ar::cuts(0, 9) || ar::cuts(24, 0) || ar::cuts(24, 1) || !ar::cuts(1, 2)) return 1;

    // Waits and blocks that are not an overload, at the device's scale: a period of 580,498 cycles, 90 % busy.
    const u32 period = 580498, busy = period / 10 * 9;
    ar::State s = {};
    for (u32 i = 0; i < 4096; ++i) {
        const bool odd = i % ar::kWindow == 20;
        const u32 which = i / 512;
        // One block of about 1 s, one wait of about 10 s (the DMA stopped), or one that ends at once.
        const u32 b = odd && which % 3 == 0 ? 400000000u : busy;
        const u32 w = odd && which % 3 == 1 ? 4000000000u : odd && which % 3 == 2 ? 0 : period - busy;
        if (ar::block(s, b, w, w != 0)) { std::fprintf(stderr, "not an overload: block %u\n", i); return 1; }
    }
    std::puts("ok");
    return 0;
}
