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
// cycles, and SYSCFG restored. Costs about 350 cycles per load; a no-op for the predictions of a
// predictor stock left disabled.
//
// Where the sequence sits matters. On a device, one whose CSYNC after switching the predictor off was
// the last instruction of its 32-byte cache line stopped the processor for good, at every start; the
// same bytes elsewhere in a line ran, and so did that image without the sequence. So the code from
// that switch to the restored SYSCFG is in one line, wherever the linker puts it. Why the processor
// stops isn't known; the image that froze at every start runs with this placement.
// Each unit that uses it has its own copy (the image's link refuses a shared one), out of line.
/// @brief Forget every branch prediction.
__attribute__((noinline)) static inline void clearBranchPredictor()
{
#if defined(__bfin__)
    volatile u32* const config = reinterpret_cast<volatile u32*>(0x1fc0a000); // BP_CFG
    const u32 kClearCycles = 150;
    u32 mask;
    u32 syscfg;
    u32 value;
    // SYSCFG bit 8 enables the predictor; BP_CFG bit 0 clears it. The padding is NOPs (zeros).
    __asm__ __volatile__(".p2align 5;"
                         "CLI %0; CSYNC;"
                         "%1 = SYSCFG; %2 = %1; BITSET (%2, 8); SYSCFG = %2; CSYNC;"
                         "%2 = [%3]; BITSET (%2, 0); [%3] = %2; SSYNC;"
                         "%2 = %1; BITCLR (%2, 8);"
                         ".p2align 5;"
                         "SYSCFG = %2; CSYNC;"
                         "LSETUP (1f, 2f) LC0 = %4;"
                         "1: NOP; 2: NOP;"
                         "SYSCFG = %1; CSYNC;"
                         "STI %0;"
                         : "=&d"(mask), "=&d"(syscfg), "=&d"(value)
                         : "a"(config), "a"(kClearCycles)
                         : "LC0", "LT0", "LB0", "memory");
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
