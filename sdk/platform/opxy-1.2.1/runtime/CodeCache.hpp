/// @file
/// @brief Makes code written as data safe to run: the caches and the branch predictor.
#pragma once
#include <opxy/audio.hpp>

namespace opxy::platform {
/// Masks interrupts for its scope. Each processor has one core, so nothing else of it runs
/// meanwhile.
struct InterruptsMasked {
    u32 mask = 0; ///< What was enabled before.
#if defined(__bfin__)
    /// @brief Mask them.
    InterruptsMasked()
    {
        __asm__ __volatile__("CLI %0;" : "=d"(mask) : : "memory");
    }
    /// @brief Enable what was enabled before.
    ~InterruptsMasked()
    {
        __asm__ __volatile__("STI %0;" : : "d"(mask) : "memory");
    }
#else
    /// @brief A host masks nothing.
    InterruptsMasked()
    {
    }
#endif
    /// @brief Not copied: the mask is restored once.
    /// @param other The one not copied.
    InterruptsMasked(const InterruptsMasked& other) = delete;
    /// @brief Not assigned: the mask is restored once.
    /// @param other The one not assigned.
    /// @return Nothing.
    InterruptsMasked& operator=(const InterruptsMasked& other) = delete;
};

// The Blackfin+ branch predictor remembers branches by address. Code rewritten at an address it has
// predicted (a blob loaded where another machine's code ran) must not be predicted from the old
// code: a stale entry sends the new code to the old branch's target with whatever its registers
// hold (seen on a device: a store through a null pointer in a blob loaded over another). As the
// vendor's run-time library clears it after changing code (adi_code_cache_invalidate): interrupts
// off, the predictor enabled while BP_CFG's clear bit is set, then disabled for the clear's 150
// cycles, and SYSCFG restored. Costs about 200 cycles per load; a no-op for the predictions of a
// predictor stock left disabled.
/// @brief Forget every branch prediction.
inline void clearBranchPredictor()
{
#if defined(__bfin__)
    const u32 kPredictorEnable = 0x100, kClearPredictions = 1, kClearCycles = 150;
    volatile u32& config = *reinterpret_cast<volatile u32*>(0x1fc0a000); // BP_CFG
    const InterruptsMasked masked;
    u32 syscfg;
    __asm__ __volatile__("CSYNC; %0 = SYSCFG;" : "=d"(syscfg) : : "memory");
    __asm__ __volatile__("SYSCFG = %0; CSYNC;" : : "d"(syscfg | kPredictorEnable) : "memory");
    config = config | kClearPredictions;
    __asm__ __volatile__("SSYNC;" : : : "memory");
    __asm__ __volatile__("SYSCFG = %0; CSYNC;" : : "d"(syscfg & ~kPredictorEnable) : "memory");
    for (u32 i = 0; i < kClearCycles; ++i) {
        __asm__ __volatile__("NOP;" : : : "memory");
    }
    __asm__ __volatile__("SYSCFG = %0; CSYNC;" : : "d"(syscfg) : "memory");
#endif
}
/// @brief Make the code just written to [first, end) what the processor fetches: write the data
/// cache's lines back, drop the instruction cache's, and forget the branch predictions.
/// @param first Its first address.
/// @param end One past its last.
inline void publishCode(u32 first, u32 end)
{
#if defined(__bfin__)
    const u32 kLine = 32;
    for (u32 line = first & ~(kLine - 1); line < end; line += kLine) {
        __asm__ __volatile__("FLUSHINV [%0];" : : "a"(line) : "memory");
    }
    __asm__ __volatile__("SSYNC;" : : : "memory");
    for (u32 line = first & ~(kLine - 1); line < end; line += kLine) {
        __asm__ __volatile__("IFLUSH [%0];" : : "a"(line) : "memory");
    }
    __asm__ __volatile__("SSYNC; CSYNC;" : : : "memory");
    clearBranchPredictor();
#else
    static_cast<void>(first);
    static_cast<void>(end); // a host has no code of its own to publish
#endif
}
} // namespace opxy::platform
