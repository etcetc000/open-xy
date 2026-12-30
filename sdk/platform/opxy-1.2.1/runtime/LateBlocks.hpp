/// @file

// Late blocks while a project plays (LateBlocks.cpp): in a build with the late_blocks service (sdk.py build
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
#include "StockSymbol.hpp"

namespace opxy { namespace platform { namespace late_blocks {

/// Byte: stock's late flag for the block just run.
OPXY_STOCK_AT(kLateFlag, 840106c9);
/// Byte: nonzero, the block function wrote no flag.
OPXY_STOCK_AT(kOtherPath, 840106ca);
/// Stock's block timer (metric 14): this block's cycles, low then high word.
const u32 kBlockRun = 0x080351ac;
/// CCLK in Hz, or -1 for the default below.
OPXY_STOCK_AT(kClockSet, 840c59b8);
/// CCLK in Hz (low word).
OPXY_STOCK_AT(kClockDefault, 84010948);
/// A FreeRTOS queue's uxMessagesWaiting (8c03e738 reads it).
const u32 kWaiting = 0x38;
/// The voice manager: the audio engine + 0x13c.
const u32 kPool = 0x13c;
const u32 kBudget = 0xec, /**< Profile layout value for budget in audio deadline monitoring. */
    kExtra = 0xf0, /**< Profile layout value for extra in audio deadline monitoring. */
    kActive = 0xd4; /**< Profile layout value for active in audio deadline monitoring. */   // its budget, extra budget and active voices

// The report: kMagic, then Counters' words in order. Version 1.
/// The report: kMagic, then Counters' words in order.
const u32 kMagic = 0x314b424cu;        // "LBK1"
/// The frame's command, sent after each 0x94 stage report.
const u32 kCommand = 0x9b;

/// Every word the host reads (tooling/late_blocks.py NAMES), in order; zero at boot (the loader runs no
///     constructors) and after a reset, but resets, period and the anchored bit.
struct Counters {
    /// Bit 0: the output slack delivered a block; bit 1: boundaries anchored; bits 8-15: role.
    u32 flags;
    /// Expected interval between consecutive blocks.
    u32 period;           // cycles per block period (stock's formula)
    /// Blocks seen.
    u32 blocks;
    /// Stock's late flag set.
    u32 late;
    /// Late blocks handed over in time.
    u32 absorbed;
    /// Boundaries without exactly one new block.
    u32 overruns;
    /// Boundaries that replayed the previous block.
    u32 repeats;
    /// Blocks replaced before they played.
    u32 skips;
    /// Iterations that started without waiting.
    u32 behind;
    /// The block timer's worst run, cycles.
    u32 worst;
    /// Blocks at it.
    u32 worst_at;
    /// Blocks at the last late block (blocks count from 1; 0: none).
    u32 last_late;
    /// Blocks at the last overrun (0: none).
    u32 last_overrun;
    /// Blocks the governor's budget cut ran.
    u32 cut_blocks;
    /// Voices it killed.
    u32 cut_kills;
    /// Heavy blocks whose tail kill killed a voice.
    u32 tail_events;
    /// Voices those killed.
    u32 tail_kills;
    /// The lowest budget a cut left (0: no cut; stock never cuts below 12).
    u32 budget_min;
    /// Blocks the output slack delivered.
    u32 slack_blocks;
    /// Blocks the function's other path ran (no late flag written).
    u32 unflagged;
    /// Host resets so far.
    u32 resets;
    /// At the report: the governor's budget, extra budget and active voices.
    u32 budget;
    /// Cumulative extra since the last statistics reset.
    u32 extra;
    /// This instance currently owns the resource.
    u32 active;
    /// The overload relief's budget steps (AudioRelief.hpp).
    u32 relief_cuts;
    /// Voices those steps cut.
    u32 relief_kills;
    /// Block boundaries it let pass.
    u32 relief_passed;
};
/// 32-bit words available in this payload.
const u32 kWords = sizeof(Counters) / 4;

/// The DMA's block boundaries as cycle-counter times (the counter's low word; wraps every ~10.7 s at 400
///     MHz).
struct Clock {
    /// A waited wake has set next.
    u32 anchored;
    /// The next boundary's time.
    u32 next;
    /// Its 1/256 cycles.
    u32 fraction;
    /// Boundaries passed since the last hand-over.
    u32 since;
};

/// @brief Cycles per period in 1/256 cycles: CCLK * 64 / 44100 = CCLK * 16 / 11025, in 32-bit steps.
/// @param cclk Core clock rate used for time conversion.
/// @return Period256 in the representation used by audio deadline monitoring.
inline u32 period256(u32 cclk) {
    const u32 q = cclk / 11025, r = cclk % 11025;
    return q * 4096 + r * 4096 / 11025;
}

/// @brief Check the reached condition for audio deadline monitoring.
/// @param t Operand 1 in the stock calling convention.
/// @param at Current position within the bounded range.
/// @return Whether the reached check succeeded.
inline bool reached(u32 t, u32 at) { return static_cast<i32>(t - at) >= 0; }

/// @brief Advance audio deadline monitoring for one service pass.
/// @param c Live clock used by audio deadline monitoring.
/// @param period Clock units per cycle.
inline void step(Clock& c, u32 period) {
    c.next += period >> 8;
    c.fraction += period & 255;
    if (c.fraction >= 256) { c.fraction -= 256; ++c.next; }
}

/// @brief Count the boundaries at or before t: one at a time for a few, then the rest at once (a long
///     stall).
/// @param c Live clock used by audio deadline monitoring.
/// @param t Operand 2 in the stock calling convention.
/// @param period Clock units per cycle.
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

// The task woke from the semaphore at `t`. One that waited woke at a boundary, or a little after it when something had
// interrupts masked: count it (the grid's boundary within half a period of `t`). The earliest wakes set the grid: an
// early one anchors the next boundary one period after `t`, a late one moves it by period / 4096 at most, for clocks
// that drift apart. Anchored at every wake, a late one made the next block, handed over just after its boundary, look
// like a glitch. The first anchors without judging.
/// @brief The task woke from the semaphore at t.
/// @param c Live clock used by audio deadline monitoring.
/// @param k Live counters used by audio deadline monitoring.
/// @param t Operand 3 in the stock calling convention.
/// @param waited Enable the waited path for this call.
/// @param period Clock units per cycle.
inline void wake(Clock& c, Counters& k, u32 t, bool waited, u32 period) {
    if (!waited) { ++k.behind; return; }
    if (c.anchored) {
        advance(c, t + (period >> 9), period);
        const u32 held = t - (c.next - (period >> 8)), drift = period >> 20;
        if (reached(held, drift)) { c.next += drift; return; }
    } else {
        c.anchored = 1;
        c.since = 1;   // the hand-over before is taken as on time
    }
    c.next = t + (period >> 8);
    c.fraction = period & 255;
    k.flags |= 2;
}

/// @brief A block handed to the DMA at t (late: stock flagged it): on time when exactly one boundary passed
///     since the hand-over before; none, it replaced a block that never played; more, the boundaries between
///     replayed one.
/// @param c Live clock used by audio deadline monitoring.
/// @param k Live counters used by audio deadline monitoring.
/// @param t Operand 3 in the stock calling convention.
/// @param late Enable the late path for this call.
/// @param period Clock units per cycle.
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
/// One bounded unit of work owned by the current callback.
struct Block {
    /// The late flag byte.
    u32 flag;
    /// The other-path byte (nonzero: no flag written).
    u32 other_path;
    u32 run_low, /**< Part of the running cycle total. */ run_high; /**< Part of the running cycle total. */
    /// The slack delivered this iteration.
    u32 slack;
    /// Time remaining before the next block deadline.
    u32 slack_time;
};
/// Persistent bookkeeping for this instance.
struct State {
    /// Monotonic counter used to compare update times.
    Clock clock;
    /// Last observed late for change detection.
    u32 previous_late;
    /// Expected interval between consecutive blocks.
    u32 period;
};

/// @brief Handle block end during audio deadline monitoring.
/// @param s Live state used by audio deadline monitoring.
/// @param k Live counters used by audio deadline monitoring.
/// @param now Current reading of the service clock.
/// @param b Read-only block borrowed for this call.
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

/// @brief A reset: every count zero but the resets and period; the boundaries stay anchored.
/// @param k Live counters used by audio deadline monitoring.
inline void reset(Counters& k) {
    const u32 resets = k.resets + 1, period = k.period, flags = k.flags & 2u;
    k = Counters();
    k.resets = resets;
    k.period = period;
    k.flags = flags;
}

/// @brief The governor's budget cut killed kills voices and left budget.
/// @param k Live counters used by audio deadline monitoring.
/// @param kills Number of voices retired early.
/// @param budget Maximum work or storage available to this pass.
inline void cut(Counters& k, u32 kills, u32 budget) {
    ++k.cut_blocks;
    k.cut_kills += kills;
    if (!k.budget_min || budget < k.budget_min) k.budget_min = budget;
}

/// @brief Handle tails during audio deadline monitoring.
/// @param k Live counters used by audio deadline monitoring.
/// @param kills Number of voices retired early.
inline void tails(Counters& k, u32 kills) {
    if (!kills) return;
    ++k.tail_events;
    k.tail_kills += kills;
}
}}}
