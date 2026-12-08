// Late blocks while a project plays (late_blocks.hpp): the late_blocks service's hooks, each a stock call
// replaced by a call that makes it and counts. The audio task and the governor run on the DSP board only. Both
// boards run stock's live stage report, each for the link that subscribed it there: the host reaches the DSP
// board's through the GUI board's router (frame route 0x25, replies 0x52; tooling/late_blocks.py), and only the
// DSP board appends the counts, so a report from the GUI board, which plays nothing, carries none.
#include "stock.hpp"
#include "late_blocks.hpp"

using namespace opxy;
using namespace opxy::platform;
namespace lb = opxy::platform::late_blocks;

extern "C" {
u32 sdk_benchmark_cycles() __asm__("sdk_benchmark_cycles");
// 8d4d247e: the audio task's wait for the next block boundary (8c03e6f4, the semaphore take).
u32 sdk_late_wait(u32 semaphore, u32 timeout) __asm__("sdk_late_wait");
// output_slack.cpp, right after it points the DMA at the block it delivered.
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
const u32 kTake = 0x8c03e6f4;
const u32 kCutKill = 0x8d51cf3c;
const u32 kTailKill = 0x8d51e3fc;
const u32 kSubscribe = 0x8d5ae858;
const u32 kRole = 0x86c05ca4;       // 0 = the DSP board (output_slack.hpp)
const u32 kStageReport = 0x94;
const u32 kResetPage = 0x80;        // set in a subscription's page byte: reset the counts first

// Zero-initialised (the loader runs no constructors). All counts change on the audio task alone; the report
// reads them word by word, and a reset is a request the audio task carries out.
lb::Counters counts;
lb::State state;
u32 started, clock_hz, reset_done;
volatile u32 reset_wanted;   // the message thread's requests (sdk_late_subscribe)
volatile u32 slack_delivered, slack_time;
u32 report[1 + lb::kWords];

inline u32 cycles() { return sdk_benchmark_cycles(); }
inline u32 clock() { return word(lb::kClockSet) != 0xffffffffu ? word(lb::kClockSet) : word(lb::kClockDefault); }
}

void sdk_late_delivered() {
    slack_time = cycles();
    slack_delivered = 1;
}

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
    const u32 result = stock<u32(u32, u32)>(kTake)(semaphore, timeout);
    lb::wake(s.clock, k, cycles(), waited, s.period);
    return result;
}

u32 sdk_late_cut(u32 pool) {
    const u32 kills = stock<u32(u32)>(kCutKill)(pool);
    lb::cut(counts, kills, word(pool + lb::kBudget));
    return kills;
}

u32 sdk_late_tails(u32 pool, u32 two) {
    const u32 kills = stock<u32(u32, u32)>(kTailKill)(pool, two);
    lb::tails(counts, kills);
    return kills;
}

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

void sdk_late_subscribe(u32 enable, u32 page, u32 route, u32 link) {
    if (page & kResetPage) {
        ++reset_wanted;
        page &= ~kResetPage;
    }
    stock<void(u32, u32, u32, u32)>(kSubscribe)(enable, page, route, link);
}
