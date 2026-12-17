// Late blocks while a project plays (late_blocks.cpp): in a build with the late_blocks service (sdk.py build
// --profiling on), the DSP board counts what the CPU icon's late colour stands for and what it cost, and sends the
// counts beside stock's live stage report (docs/profiling.md#late-blocks-while-you-play).
//
// Stock (OS 1.2.1, DSP board), read from code, not measured:
// - The audio task (8d4d244c) waits on a binary semaphore (handle at 0x84038a08, created with length 1 at
//   8d4d2558) that the transmit DMA's interrupt gives at every block boundary (CALL 8c03e6f4 at 8d4d247e), then
//   calls the block function through 0x11b008cc and points the DMA at the half it rendered (0x11b008d4).
// - The block function (8c0c6f8c) stamps its entry and, after the callback and the output's post-processing,
//   sets the byte 0x840106c9 to (period <= its own run) at 8c0c7234, period = CCLK * 64 / 44100 (580,498 cycles at
//   400 MHz): the late flag, the only stock signal of an overrun, which recolours the CPU icon for ~0.25 s. Its
//   other path (0x840106ca nonzero, 8c0c76e0) writes no flag. Its timer record (metric 14, 0x080351a4) keeps the
//   block's run, entry to the end of the post-processing, in its elapsed words (0x080351ac, high at +4).
// - The governor (8d51e4c4) cuts the voice budget and kills every voice over it with 8d51cf3c (called at 8d51e5b2,
//   returns the voices killed), and on a single heavy block kills released tails with 8d51e3fc (8d51e5d2, returns
//   its kills). The load_governor capability edits its thresholds, not these calls.
//
// What is counted, all u32 since boot or the host's last reset:
// - late: blocks whose late flag stock set (the icon's late colour), and the block timer's worst run.
// - overruns: block boundaries at which the DMA did not get exactly one new block: it played the previous one
//   again (repeats) or a block was replaced before it played (skips): an audible glitch. Read from when each
//   block was handed to the DMA (the output slack's copy, else the task's pointer write after the block) against
//   the boundary times, which each wake that waited on the semaphore anchors (wake = boundary + interrupt
//   latency) and the period extrapolates while the task runs behind.
// - absorbed: late blocks handed over in time, so they played without a glitch: what the output slack buys.
// - behind: iterations that found the semaphore already given (a boundary passed during the previous one).
// - governor: blocks the budget cut ran and voices it killed; heavy-block tail kills.
//
// The pure parts are here, with no stock addresses touched, and run in a host test (tests/test_late_blocks.py).
#pragma once
#include <opxy/types.hpp>

namespace opxy { namespace platform { namespace late_blocks {

const u32 kLateFlag = 0x840106c9;      // byte: stock's late flag for the block just run
const u32 kOtherPath = 0x840106ca;     // byte: nonzero, the block function wrote no flag
const u32 kBlockRun = 0x080351ac;      // stock's block timer (metric 14): this block's cycles, low then high word
const u32 kClockSet = 0x840c59b8;      // CCLK in Hz, or -1 for the default below
const u32 kClockDefault = 0x84010948;  // CCLK in Hz (low word)
const u32 kWaiting = 0x38;             // a FreeRTOS queue's uxMessagesWaiting (8c03e738 reads it)
const u32 kPool = 0x13c;               // the voice manager: the audio engine + 0x13c
const u32 kBudget = 0xec, kExtra = 0xf0, kActive = 0xd4;   // its budget, extra budget and active voices

// The report: kMagic, then Counters' words in order. Version 1.
const u32 kMagic = 0x314b424cu;        // "LBK1"
const u32 kCommand = 0x9b;             // the frame's command, sent after each 0x94 stage report

// Every word the host reads (tooling/late_blocks.py NAMES), in order; zero at boot (the loader runs no
// constructors) and after a reset, but `resets`, `period` and the anchored bit.
struct Counters {
    u32 flags;            // bit 0: the output slack delivered a block; bit 1: boundaries anchored; bits 8-15: role
    u32 period;           // cycles per block period (stock's formula)
    u32 blocks;           // blocks seen
    u32 late;             // stock's late flag set
    u32 absorbed;         // late blocks handed over in time
    u32 overruns;         // boundaries without exactly one new block
    u32 repeats;          // boundaries that replayed the previous block
    u32 skips;            // blocks replaced before they played
    u32 behind;           // iterations that started without waiting
    u32 worst;            // the block timer's worst run, cycles
    u32 worst_at;         // `blocks` at it
    u32 last_late;        // `blocks` at the last late block (blocks count from 1; 0: none)
    u32 last_overrun;     // `blocks` at the last overrun (0: none)
    u32 cut_blocks;       // blocks the governor's budget cut ran
    u32 cut_kills;        // voices it killed
    u32 tail_events;      // heavy blocks whose tail kill killed a voice
    u32 tail_kills;       // voices those killed
    u32 budget_min;       // the lowest budget a cut left (0: no cut; stock never cuts below 12)
    u32 slack_blocks;     // blocks the output slack delivered
    u32 unflagged;        // blocks the function's other path ran (no late flag written)
    u32 resets;           // host resets so far
    u32 budget;           // at the report: the governor's budget, extra budget and active voices
    u32 extra;
    u32 active;
};
const u32 kWords = sizeof(Counters) / 4;

// The DMA's block boundaries as cycle-counter times (the counter's low word; wraps every ~10.7 s at 400 MHz).
struct Clock {
    u32 anchored;   // a waited wake has set `next`
    u32 next;       // the next boundary's time
    u32 fraction;   // its 1/256 cycles
    u32 since;      // boundaries passed since the last hand-over
};

// Cycles per period in 1/256 cycles: CCLK * 64 / 44100 = CCLK * 16 / 11025, in 32-bit steps.
inline u32 period256(u32 cclk) {
    const u32 q = cclk / 11025, r = cclk % 11025;
    return q * 4096 + r * 4096 / 11025;
}

inline bool reached(u32 t, u32 at) { return static_cast<i32>(t - at) >= 0; }

inline void step(Clock& c, u32 period) {
    c.next += period >> 8;
    c.fraction += period & 255;
    if (c.fraction >= 256) { c.fraction -= 256; ++c.next; }
}

// Count the boundaries at or before `t`: one at a time for a few, then the rest at once (a long stall).
inline void advance(Clock& c, u32 t, u32 period) {
    if (!c.anchored) return;
    for (u32 i = 0; i < 8; ++i) {
        if (!reached(t, c.next)) return;
        ++c.since;
        step(c, period);
    }
    if (!reached(t, c.next)) return;
    const u32 whole = period >> 8;
    const u32 n = (t - c.next) / whole + 1;
    c.since += n;
    c.next += n * whole;
    c.fraction = 0;
}

// The task woke from the semaphore at `t`. One that waited woke at a boundary: count it (the grid's boundary
// within half a period of `t`) and anchor the next one period after `t`. The first anchors without judging.
inline void wake(Clock& c, Counters& k, u32 t, bool waited, u32 period) {
    if (!waited) { ++k.behind; return; }
    if (c.anchored) {
        advance(c, t + (period >> 9), period);
    } else {
        c.anchored = 1;
        c.since = 1;   // the hand-over before is taken as on time
    }
    c.next = t + (period >> 8);
    c.fraction = period & 255;
    k.flags |= 2;
}

// A block handed to the DMA at `t` (`late`: stock flagged it): on time when exactly one boundary passed since the
// hand-over before; none, it replaced a block that never played; more, the boundaries between replayed one.
inline void handed(Clock& c, Counters& k, u32 t, bool late, u32 period) {
    if (!c.anchored) return;
    advance(c, t, period);
    const u32 n = c.since;
    c.since = 0;
    if (n == 1) {
        if (late) ++k.absorbed;
        return;
    }
    ++k.overruns;
    k.last_overrun = k.blocks;
    if (n == 0) ++k.skips;
    else k.repeats += n - 1;
}

// One iteration's end, as the task goes back to wait: the block just run (its flag and timer), then its
// hand-over: the slack's (at `slack_time`, of the block before, earlier in this iteration), else the task's
// pointer write just now (`now`), of this block.
struct Block {
    u32 flag;          // the late flag byte
    u32 other_path;    // the other-path byte (nonzero: no flag written)
    u32 run_low, run_high;
    u32 slack;         // the slack delivered this iteration
    u32 slack_time;
};
struct State {
    Clock clock;
    u32 previous_late;
    u32 period;
};

inline void block_end(State& s, Counters& k, u32 now, const Block& b) {
    ++k.blocks;
    const bool flagged = b.other_path == 0;
    const bool late = flagged && b.flag != 0;
    if (!flagged) ++k.unflagged;
    if (late) { ++k.late; k.last_late = k.blocks; }
    const u32 run = b.run_high ? 0xffffffffu : b.run_low;
    if (flagged && run > k.worst) { k.worst = run; k.worst_at = k.blocks; }
    if (b.slack) {
        ++k.slack_blocks;
        k.flags |= 1;
        handed(s.clock, k, b.slack_time, s.previous_late != 0, s.period);
    } else {
        handed(s.clock, k, now, late, s.period);
    }
    s.previous_late = late;
}

// A reset: every count zero but the resets and period; the boundaries stay anchored.
inline void reset(Counters& k) {
    const u32 resets = k.resets + 1, period = k.period, flags = k.flags & 2u;
    k = Counters();
    k.resets = resets;
    k.period = period;
    k.flags = flags;
}

// The governor's budget cut killed `kills` voices and left `budget`.
inline void cut(Counters& k, u32 kills, u32 budget) {
    ++k.cut_blocks;
    k.cut_kills += kills;
    if (!k.budget_min || budget < k.budget_min) k.budget_min = budget;
}

inline void tails(Counters& k, u32 kills) {
    if (!kills) return;
    ++k.tail_events;
    k.tail_kills += kills;
}
}}}
