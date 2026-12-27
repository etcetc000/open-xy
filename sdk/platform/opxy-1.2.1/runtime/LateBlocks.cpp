/// @file

// Late blocks while a project plays (LateBlocks.hpp): the late_blocks service's hooks, each a stock call
// replaced by a call that makes it and counts. The audio task and the governor run on the DSP board only. Both
// boards run stock's live stage report, each for the link that subscribed it there: the host reaches the DSP
// board's through the GUI board's router (frame route 0x25, replies 0x52; tooling/late_blocks.py), and only the
// DSP board appends the counts, so a report from the GUI board, which plays nothing, carries none.
#include "Stock.hpp"
#include "AudioRelief.hpp"
#include "LateBlocks.hpp"

using namespace opxy;
using namespace opxy::platform;
namespace lb = opxy::platform::late_blocks;

extern "C" {
/// @brief Sample the processor clock around the measured workload.
/// @return Wrapping core cycle count.
u32 sdk_benchmark_cycles() __asm__("sdk_benchmark_cycles");
/// @brief 8d4d247e: the audio task's wait for the next block boundary (AudioRelief.cpp).
/// @param semaphore Stock's block semaphore.
/// @param timeout Stock's timeout.
/// @return Stock's result.
u32 sdk_audio_wait(u32 semaphore, u32 timeout) __asm__("sdk_audio_wait");
/// @return What the relief did since boot (AudioRelief.cpp).
extern audio_relief::Acts sdk_audio_relief_acts __asm__("sdk_audio_relief_acts");
// The same wait, with the counter around it.
u32 sdk_late_wait(u32 semaphore, u32 timeout) __asm__("sdk_late_wait");
// OutputSlack.cpp, right after it points the DMA at the block it delivered.
void sdk_late_delivered() __asm__("sdk_late_delivered");
// 8d51e5b2 and 8d51e5d2: the governor's budget cut kill (8d51cf3c) and its heavy-block tail kill (8d51e3fc).
u32 sdk_late_cut(u32 pool) __asm__("sdk_late_cut");
u32 sdk_late_tails(u32 pool, u32 two) __asm__("sdk_late_tails");
// 8c0c7b80: the live stage report's send (11a00ec0); 8d5aee38: the subscription (command 0x93) taking effect.
void sdk_late_send(u32 link, u32 command, const void* payload, u32 bytes, u32 sequence, u32 route, u32 target)
    __asm__("sdk_late_send");
void sdk_late_subscribe(u32 enable, u32 page, u32 route, u32 link) __asm__("sdk_late_subscribe");
}

namespace {
/// Stock address for cut kill in this firmware profile.
OPXY_STOCK_AT(kCutKill, 8d51cf3c);
/// Stock address for tail kill in this firmware profile.
OPXY_STOCK_AT(kTailKill, 8d51e3fc);
/// Stock address for subscribe in this firmware profile.
OPXY_STOCK_AT(kSubscribe, 8d5ae858);
/// 0 = the DSP board (OutputSlack.hpp).
OPXY_STOCK_AT(kRole, 86c05ca4);
/// Profile layout value for stage report in audio deadline monitoring.
const u32 kStageReport = 0x94;
/// Set in a subscription's page byte: reset the counts first.
const u32 kResetPage = 0x80;

// Zero-initialised (the loader runs no constructors). All counts change on the audio task alone; the report
// reads them word by word, and a reset is a request the audio task carries out.
/// Zero-initialised (the loader runs no constructors).
lb::Counters counts;
/// Bookkeeping retained between invocations.
lb::State state;
u32 started, /**< Start of the measured interval. */
    clock_hz, /**< Processor cycles per second used to convert the timing. */
    reset_done; /**< Last reset request acknowledged by the collector. */
/// The message thread's requests (sdk_late_subscribe).
volatile u32 reset_wanted;
volatile u32 slack_delivered, /**< Shared slack delivered read at the point of use by audio deadline monitoring. */
    slack_time; /**< Time remaining before the next block deadline. */
/// Fixed storage for report in audio deadline monitoring.
u32 report[1 + lb::kWords];

/// @brief Read the wrapping core cycle counter for elapsed-time comparisons.
/// @return Wrapping core-cycle reading.
inline u32 cycles() { return sdk_benchmark_cycles(); }
/// @brief Monotonic counter used to compare update times.
/// @return Clock in the representation used by audio deadline monitoring.
inline u32 clock() { return word(lb::kClockSet) != 0xffffffffu ? word(lb::kClockSet) : word(lb::kClockDefault); }
}

/// @brief Record delivery of the current slack report.
void sdk_late_delivered() {
    slack_time = cycles();
    slack_delivered = 1;
}

/// @brief Measure the wait for block completion.
/// @param semaphore Stock synchronization handle.
/// @param timeout Maximum wait in service clock units.
/// @return Value of `result` on completion.
u32 sdk_late_wait(u32 semaphore, u32 timeout) {
    lb::State& s = state;
    lb::Counters& k = counts;
    const u32 now = cycles();
    if (started) {
        const lb::Block b = {byte(lb::kLateFlag), byte(lb::kOtherPath), word(lb::kBlockRun), word(lb::kBlockRun + 4),
                             slack_delivered, slack_time};
        slack_delivered = 0;
        lb::block_end(s, k, now, b);
    }
    started = 1;
    if (reset_wanted != reset_done) {
        reset_done = reset_wanted;
        lb::reset(k);
    }
    const u32 hz = clock();
    if (hz != clock_hz) {   // the period, once (and again if the clock changes): the boundaries start over
        clock_hz = hz;
        s.period = lb::period256(hz);
        k.period = s.period >> 8;
        s.clock = lb::Clock();
        k.flags &= ~2u;
    }
    const bool waited = word(semaphore + lb::kWaiting) == 0;
    const audio_relief::Acts before = sdk_audio_relief_acts;
    const u32 result = sdk_audio_wait(semaphore, timeout);
    k.relief_cuts += sdk_audio_relief_acts.cuts - before.cuts;
    k.relief_kills += sdk_audio_relief_acts.kills - before.kills;
    const u32 passed = sdk_audio_relief_acts.passed - before.passed;
    k.relief_passed += passed;
    if (passed && !waited) ++k.behind;
    // When the wait ended, not when the relief was done; one that let a boundary pass waited for the next.
    lb::wake(s.clock, k, sdk_audio_relief_acts.waited, waited || passed, s.period);
    return result;
}

/// @brief Account for voices stopped to recover audio headroom.
/// @param pool Allocation area shared by the owning service.
/// @return Value of `kills` on completion.
u32 sdk_late_cut(u32 pool) {
    const u32 kills = stock<u32(u32)>(kCutKill)(pool);
    lb::cut(counts, kills, word(pool + lb::kBudget));
    return kills;
}

/// @brief Account for tail processing during an overrun.
/// @param pool Allocation area shared by the owning service.
/// @param two Whether the second position is active.
/// @return Value of `kills` on completion.
u32 sdk_late_tails(u32 pool, u32 two) {
    const u32 kills = stock<u32(u32, u32)>(kTailKill)(pool, two);
    lb::tails(counts, kills);
    return kills;
}

/// @brief Publish the pending deadline report.
/// @param link Binding to the referenced record.
/// @param command Request to deliver to the receiving handler.
/// @param payload Borrowed message contents.
/// @param bytes Extent in bytes.
/// @param sequence Wrapping counter used to distinguish successive publications.
/// @param route Destination selected for this message.
/// @param target Requested destination of the operation.
void sdk_late_send(u32 link, u32 command, const void* payload, u32 bytes, u32 sequence, u32 route, u32 target) {
    typedef void Send(u32, u32, const void*, u32, u32, u32, u32);
    Send* const send = stock_whole<Send, 0x11a00ec0>();   // stock L1 code: loaded whole
    send(link, command, payload, bytes, sequence, route, target);
    if (command != kStageReport || byte(kRole) != 0) return;   // the DSP board's report only
    const u32 pool = reinterpret_cast<u32>(stock_audio_engine) + lb::kPool;
    report[0] = lb::kMagic;
    const u32* from = reinterpret_cast<const u32*>(&counts);
    for (u32 i = 0; i < lb::kWords; ++i) report[1 + i] = from[i];
    lb::Counters* now = reinterpret_cast<lb::Counters*>(report + 1);
    now->flags = (now->flags & 0xffu) | byte(kRole) << 8;       // 0: the host checks the board
    now->budget = word(pool + lb::kBudget);
    now->extra = word(pool + lb::kExtra);
    now->active = word(pool + lb::kActive);
    send(link, lb::kCommand, report, sizeof report, 0, route, target);
}

/// @brief Enable deadline reports for the requesting consumer.
/// @param enable Whether to activate this operation.
/// @param page Assigned firmware screen number.
/// @param route Destination selected for this message.
/// @param link Binding to the referenced record.
void sdk_late_subscribe(u32 enable, u32 page, u32 route, u32 link) {
    if (page & kResetPage) {
        ++reset_wanted;
        page &= ~kResetPage;
    }
    stock<void(u32, u32, u32, u32)>(kSubscribe)(enable, page, route, link);
}
