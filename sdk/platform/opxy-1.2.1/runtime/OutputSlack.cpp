/// @file

// One block of output slack on the DSP board (OutputSlack.hpp). DSP board, audio task only.
#include "OutputSlack.hpp"
#include "Stock.hpp"

namespace os = opxy::platform::output_slack;
/// Local name for `__UINT32_TYPE__` in audio deadline monitoring.
using opxy::u32;

extern "C" {
/// @brief The wrapper the audio task calls once armed (output_slack_hooks.s).
/// @param tx,rx Transport direction associated with this exchange.
void sdk_slack_block(u32 tx, u32 rx) __asm__("sdk_slack_block");
// Called by the wrapper first: returns the buffer stock's block function renders into.
u32 sdk_slack_prepare(u32 tx, u32 rx) __asm__("sdk_slack_prepare");
// The per-block hook's arming step (DspBlock.cpp).
void sdk_slack_tick() __asm__("sdk_slack_tick");
#ifdef OPXY_LATE_BLOCKS
// A build with the late_blocks service: when the delivered block reached the DMA (LateBlocks.cpp).
void sdk_late_delivered() __asm__("sdk_late_delivered");
#endif
}

namespace {
/// The state (zero-initialised) and the queue: one block, every plane, as stock's block function leaves a
///     transmit half.
os::Slack slack;
/// Fixed storage for queue in audio deadline monitoring.
u32 queue[os::kWords] __attribute__((aligned(32)));

/// @brief Resolve word for audio deadline monitoring.
/// @param address Profile-specific location of the target.
/// @return Reference into the active audio deadline monitoring state.
inline volatile u32& word(u32 address) { return *reinterpret_cast<volatile u32*>(address); }
/// @brief Resolve half for audio deadline monitoring.
/// @param index Zero-based position in the selected table.
/// @return Pointer into the storage used for audio deadline monitoring.
inline volatile u32* half(u32 index) { return reinterpret_cast<volatile u32*>(os::kTxBase + index * os::kHalfBytes); }
/// @brief Complete preceding writes before publishing a new shared state.
inline void ssync() { __asm__ __volatile__("SSYNC;" : : : "memory"); }
}

/// @brief 8c0c6ffe's hook, after the whole DSP callback (DSP board): after kArmBlocks blocks, install the
///     wrapper.
void sdk_slack_tick() {
    os::Slack& s = slack;
    if (s.state != os::kIdle) return;
    const bool dsp_board = opxy::platform::byte(os::kRole) == 0;
    if (os::arm(s, dsp_board, word(os::kTaskBlock))) word(os::kTaskBlock) = reinterpret_cast<u32>(&sdk_slack_block);
}

/// @brief The audio task's iteration, before stock's block function: tx is the half the task will point the
///     DMA at when the block returns, rx its receive half (passed on unchanged by the wrapper).
/// @param tx,rx Transport direction associated with this exchange.
/// @return Original transmit buffer or the queue buffer selected for this block.
u32 sdk_slack_prepare(u32 tx, u32 rx) {
    (void)rx;
    os::Slack& s = slack;
    const u32 i = os::half_of(tx);
    if (i > 1) return tx;
    // Deliver the previous block to this half and point the DMA at it now; render the new block into the queue.
    volatile u32* const halves[2] = {half(0), half(1)};
    if (!os::deliver(s, halves, i, queue, word(os::kUsbMode) == 2)) return tx;   // stock this block
    ssync();
    word(os::kDmaStart) = tx;
    ssync();
#ifdef OPXY_LATE_BLOCKS
    sdk_late_delivered();
#endif
#ifdef OPXY_RECORDER
    // The complete main output, after the transmit pointer is committed and
    // before stock renders the next block over the queue. No writes or waits.
    extern void sdkRecorderAudio(const volatile u32*);
    sdkRecorderAudio(queue);
#endif
    return reinterpret_cast<u32>(queue);
}
