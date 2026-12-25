/// @file

// The audio task's wait for the next block boundary (8d4d247e), with the relief of AudioRelief.hpp.
// It runs between blocks on the audio task, where stock's limiter also cuts voices.
#include "AudioRelief.hpp"

#include "Stock.hpp"

using namespace opxy;
using namespace opxy::platform;

extern "C" {
/// @return Stock's voice manager (84c69838), wherever this build keeps it (Stock.hpp).
extern volatile u32 stock_voice_wrappers[] __asm__("stock_voice_wrappers");
/// @return Wrapping count of the processor's cycles.
u32 sdkCycles() __asm__("sdk_benchmark_cycles");
u32 sdkAudioWait(u32 semaphore, u32 timeout) __asm__("sdk_audio_wait");
/// @return What the relief did since boot (LateBlocks.cpp reads it).
extern audio_relief::Acts sdk_audio_relief_acts __asm__("sdk_audio_relief_acts");
}

namespace {
/// Stock's semaphore take, which the transmit DMA's interrupt ends at each block boundary.
OPXY_STOCK_AT(kTake, 8c03e6f4);
/// Stock's cut of every voice over the budget, for the limiter.
OPXY_STOCK_AT(kCut, 8d51cf3c);
/// The semaphore's count: nonzero when a boundary passed before the wait for it.
const u32 kGiven = 0x38;
/// The voice manager's word of active voices.
const u32 kActive = 0xd4 / 4;
/// The voice manager's voice budget.
const u32 kBudget = 0xec / 4;
/// The voice manager's extra budget.
const u32 kExtra = 0xf0 / 4;

/// Zero-initialised (the loader runs no constructors), used by the audio task alone.
audio_relief::State state;
/// When the last wait ended; 0 before the first.
u32 woke;
} // namespace

/// Zero-initialised, written by the audio task alone.
audio_relief::Acts sdk_audio_relief_acts;

/// @brief Wait for the next block boundary, first giving the rest of the processor time if it had
///     none.
/// @param semaphore Stock's block semaphore.
/// @param timeout Stock's timeout.
/// @return Stock's result.
u32 sdkAudioWait(u32 semaphore, u32 timeout)
{
    const bool waited = !*reinterpret_cast<const volatile u32*>(semaphore + kGiven);
    const u32 asleep = sdkCycles();
    u32 result = stock<u32(u32, u32)>(kTake)(semaphore, timeout);
    const u32 now = sdkCycles();
    sdk_audio_relief_acts.waited = now;
    if (!audio_relief::block(state, woke ? asleep - woke : 0, now - asleep, waited)) {
        woke = now;
        return result;
    }
    volatile u32* const pool = stock_voice_wrappers;
    const u32 budget = pool[kBudget];
    const u32 active = pool[kActive];
    if (audio_relief::cuts(budget, active)) {
        pool[kBudget] = audio_relief::lower(budget, active);
        pool[kExtra] = 1; // as the limiter's own cut sets it (8d51e5a0)
        sdk_audio_relief_acts.kills += stock<u32(u32)>(kCut)(reinterpret_cast<Address>(pool));
        ++sdk_audio_relief_acts.cuts;
    } else if (state.none) {
        result = stock<u32(u32, u32)>(kTake)(semaphore, timeout);
        sdk_audio_relief_acts.waited = sdkCycles();
        ++sdk_audio_relief_acts.passed;
    }
    woke = sdkCycles(); // the relief itself counts for neither side
    return result;
}
