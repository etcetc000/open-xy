// Host test of the late-block counter's pure parts (LateBlocks.hpp): a model of the audio task (a binary
// semaphore given at each block boundary, a block of a chosen length, its hand-over to the DMA by the output
// slack or by the task) drives wake() and block_end(), and the counts are checked against what the model's DMA
// actually played at each boundary.
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "LateBlocks.hpp"

using namespace opxy;
namespace lb = opxy::platform::late_blocks;

namespace {
void require(bool ok, const char* message) {
    if (!ok) { std::fprintf(stderr, "%s\n", message); std::exit(1); }
}

const u32 kHz = 400000000u;
u32 latency = 700;            // interrupt to task, cycles (the model's; the device's is not known)
u32 held = 0;                 // more of it for the next wake: another thread had interrupts masked
const u32 kCopy = 2500;       // the slack's copy before its hand-over

typedef unsigned long long u64;

struct Model {
    u32 period256;
    u64 start;                     // boundary k at start + k * period (64-bit model time; the counter sees its low word)
    lb::State state;
    lb::Counters counts;
    u64 now;                       // the task's time
    u64 consumed;                  // the last boundary whose give the task took
    std::vector<u64> handovers;    // every hand-over's time, in order
    u32 late_truth;

    explicit Model(u32 base) : period256(lb::period256(kHz)), start(base), state(), counts(), now(base + 1000ull),
                               consumed(0), late_truth(0) {
        state.period = period256;
        counts.period = period256 >> 8;
    }
    u64 boundary(u64 k) const { return start + ((k * period256) >> 8); }
    u64 last_boundary(u64 t) const { return ((t - start) << 8) / period256; }   // the latest at or before t
    // One iteration: wait, then a block of `run` cycles, handed over by the slack (at its start, the block
    // before) or by the task (after it).
    void block(u32 run, bool slack, u32 other_path = 0) {
        const u64 j = last_boundary(now);
        const bool waited = j <= consumed;
        if (waited) { ++consumed; now = boundary(consumed) + latency + held; }
        else consumed = j;
        held = 0;
        lb::wake(state.clock, counts, static_cast<u32>(now), waited, state.period);
        u64 slack_time = 0;
        if (slack) { slack_time = now + kCopy; handovers.push_back(slack_time); now += kCopy; }
        now += run;
        const bool late = !other_path && run >= (period256 >> 8);
        late_truth += late;
        if (!slack) handovers.push_back(now);
        const lb::Block b = {late ? 1u : 0u, other_path, run, 0, slack ? 1u : 0u, static_cast<u32>(slack_time)};
        lb::block_end(state, counts, static_cast<u32>(now), b);
        now += 50;   // back to the wait
    }
    // What the DMA did, boundary by boundary: hand-overs with no boundary between (the first never played: a
    // skip) and boundaries with no new block (each replayed the one before: a repeat).
    void truth(u32& repeats, u32& skips, u32& overruns) const {
        repeats = skips = overruns = 0;
        for (size_t i = 1; i < handovers.size(); ++i) {
            const u64 n = last_boundary(handovers[i]) - last_boundary(handovers[i - 1]);
            if (n == 1) continue;
            ++overruns;
            if (n == 0) ++skips; else repeats += static_cast<u32>(n - 1);
        }
    }
};

// Exact, or within `slack` of each: a boundary is anchored at the wake that follows it, so a hand-over within the
// interrupt latency after a boundary is taken as before it.
bool near(u32 a, u32 b, u32 slack) { return a <= b + slack && b <= a + slack; }
void check(const Model& m, const char* what, u32 slack = 0) {
    u32 repeats, skips, overruns;
    m.truth(repeats, skips, overruns);
    if (!near(m.counts.repeats, repeats, slack) || !near(m.counts.skips, skips, slack) ||
        !near(m.counts.overruns, overruns, slack) || m.counts.late != m.late_truth) {
        std::fprintf(stderr, "%s: counted late %u overruns %u repeats %u skips %u; played late %u overruns %u "
                     "repeats %u skips %u\n", what, m.counts.late, m.counts.overruns, m.counts.repeats,
                     m.counts.skips, m.late_truth, overruns, repeats, skips);
        std::exit(1);
    }
}
}

int main() {
    // The period: stock's CCLK * 64 / 44100, 580,498 whole cycles at 400 MHz, with the fraction kept.
    require((lb::period256(kHz) >> 8) == 580498u && (lb::period256(kHz) & 255) == 221u, "period at 400 MHz");
    require((lb::period256(500000000u) >> 8) == 725623u, "period at 500 MHz");
    const u32 T = 580498;

    // Stock, steady: every block waits, half a period long: nothing late, nothing missed.
    for (u32 base : {1000u, 0xfff00000u}) {   // the second wraps the cycle counter
        Model m(base);
        for (u32 i = 0; i < 2000; ++i) m.block(T / 2, false);
        check(m, "stock steady");
        require(m.counts.blocks == 2000 && m.counts.overruns == 0 && m.counts.behind == 0 && m.counts.late == 0,
                "stock steady counts");
        require(m.counts.worst == T / 2 && m.counts.last_late == 0 && m.counts.last_overrun == 0, "stock steady worst");
        require((m.counts.flags & 3) == 2, "anchored, no slack");
    }

    // Stock, one late block: the boundary after it replays the block before (a repeat), and the next block, started
    // at once, is replaced before it plays (a skip). Never absorbed.
    {
        Model m(5000);
        for (u32 i = 0; i < 100; ++i) m.block(T / 2, false);
        m.block(T + T / 10, false);
        m.block(T / 4, false);
        for (u32 i = 0; i < 100; ++i) m.block(T / 2, false);
        check(m, "stock late");
        require(m.counts.late == 1 && m.counts.absorbed == 0 && m.counts.overruns == 2 && m.counts.repeats == 1 &&
                m.counts.skips == 1 && m.counts.behind == 1, "stock late counts");
        require(m.counts.last_late == 101 && m.counts.worst == T + T / 10 && m.counts.worst_at == 101, "stock late at");
    }

    // The slack: a block up to about two periods is absorbed; the iteration after starts behind.
    {
        Model m(7000);
        for (u32 i = 0; i < 100; ++i) m.block(T / 2, true);
        m.block(T + T / 2, true);
        for (u32 i = 0; i < 100; ++i) m.block(T / 2, true);
        check(m, "slack absorbed");
        require(m.counts.late == 1 && m.counts.absorbed == 1 && m.counts.overruns == 0 && m.counts.behind >= 1 &&
                m.counts.slack_blocks == 201 && (m.counts.flags & 1), "slack absorbed counts");
    }

    // The slack: a block past two periods replays one block; several heavy blocks in a row run behind until the
    // load drops, and every boundary the model's DMA missed is counted.
    {
        Model m(9000);
        for (u32 i = 0; i < 50; ++i) m.block(T / 2, true);
        m.block(2 * T + T / 5, true);
        for (u32 i = 0; i < 50; ++i) m.block(T / 2, true);
        for (u32 i = 0; i < 20; ++i) m.block(T + T / 20, true);
        for (u32 i = 0; i < 50; ++i) m.block(T / 3, true);
        check(m, "slack overrun");
        require(m.counts.late == 21 && m.counts.overruns >= 2 && m.counts.repeats >= 2, "slack overrun counts");
        require(m.counts.absorbed + m.counts.overruns >= 1 && m.counts.absorbed < 21, "slack overrun absorbed");
    }

    // A random mix, stock and slack, against the model: exact with no interrupt latency; with one, off by at most
    // the hand-overs that fall within it after a boundary (about latency / period of them).
    for (u32 run = 0; run < 4; ++run) {
        const u32 slack = run & 1;
        latency = run < 2 ? 0 : 700;
        Model m(123456789u);
        u32 seed = 12345;
        for (u32 i = 0; i < 20000; ++i) {
            seed = seed * 1103515245u + 12345u;
            const u32 heavy = (seed >> 24) < 16;   // about one block in 16
            const u32 run = heavy ? T / 2 + (seed >> 3) % (2 * T) : T / 4 + (seed >> 3) % (T / 2);
            m.block(run, slack != 0);
        }
        check(m, slack ? "random slack" : "random stock", latency ? 20000 * latency / T + 1 : 0);
        require(m.counts.overruns > 0 && m.counts.late > 0, "random: something late");
    }

    latency = 700;

    // A wake held up for a moment, then a block that ends just after the next boundary: every block still plays.
    for (u32 slack = 0; slack < 2; ++slack) {
        Model m(4242);
        for (u32 i = 0; i < 400; ++i) {
            if (i % 40 == 20) held = T / 20;
            m.block(i % 40 == 20 ? T - T / 25 : T / 2, slack != 0);
        }
        check(m, slack ? "held slack" : "held stock");
        require(slack ? m.counts.overruns == 0 && m.counts.behind == 10 : m.counts.overruns == 20, "held counts");
    }

    // The two clocks drift apart by 100 parts in a million: the boundaries are still followed.
    for (u32 i = 0; i < 2; ++i) {
        Model m(4242);
        m.period256 += i ? m.period256 / 10000 : 0 - m.period256 / 10000;
        for (u32 k = 0; k < 40000; ++k) m.block(T - T / 50, true);
        check(m, "drift");
        require(m.counts.overruns == 0, "drift counts");
    }

    // A long stall (the task held for ~20 periods): the boundaries between are counted at once.
    {
        Model m(1);
        for (u32 i = 0; i < 10; ++i) m.block(T / 2, false);
        m.block(20 * T + 123, false);
        for (u32 i = 0; i < 10; ++i) m.block(T / 2, false);
        check(m, "stall");
        require(m.counts.repeats >= 19, "stall repeats");
    }

    // The other path writes no flag: its stale flag is not counted, nor its timer.
    {
        Model m(77);
        for (u32 i = 0; i < 10; ++i) m.block(T / 2, false);
        m.block(T / 3, false, 1);
        require(m.counts.unflagged == 1 && m.counts.late == 0 && m.counts.worst == T / 2, "other path");
    }

    // Before the first waited wake nothing is judged.
    {
        lb::Clock c = lb::Clock();
        lb::Counters k = lb::Counters();
        lb::handed(c, k, 12345, true, lb::period256(kHz));
        lb::wake(c, k, 99, false, lb::period256(kHz));
        require(k.overruns == 0 && k.absorbed == 0 && k.behind == 1 && !(k.flags & 2), "unanchored");
    }

    // A reset: all zero but resets, the period and the anchor; counting carries on.
    {
        Model m(31337);
        for (u32 i = 0; i < 10; ++i) m.block(T / 2, true);
        m.block(T + 1000, true);
        lb::cut(m.counts, 3, 14);
        lb::reset(m.counts);
        require(m.counts.resets == 1 && m.counts.period == T && (m.counts.flags & 3) == 2 && m.counts.blocks == 0 &&
                m.counts.late == 0 && m.counts.cut_blocks == 0 && m.counts.budget_min == 0 && m.counts.worst == 0,
                "reset");
        m.block(T / 2, true);
        m.block(T / 2, true);
        require(m.counts.blocks == 2 && m.counts.absorbed == 1 && m.counts.overruns == 0, "after reset");
    }

    // The governor: cuts count blocks and kills and keep the lowest budget; tail kills count only kills.
    {
        lb::Counters k = lb::Counters();
        lb::cut(k, 2, 20);
        lb::cut(k, 0, 14);
        lb::cut(k, 1, 16);
        lb::tails(k, 0);
        lb::tails(k, 2);
        require(k.cut_blocks == 3 && k.cut_kills == 3 && k.budget_min == 14 && k.tail_events == 1 && k.tail_kills == 2,
                "governor");
    }

    // The report: the magic, then the counters' words, within one frame (at most 249 bytes).
    require(lb::kWords == 24 && 4 * (1 + lb::kWords) <= 249, "report size");
    std::printf("ok\n");
    return 0;
}
