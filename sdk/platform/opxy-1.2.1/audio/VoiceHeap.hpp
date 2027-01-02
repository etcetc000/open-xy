/// @file

#pragma once
// Heap voices for a synth whose voice pool is too large for module memory
// (tooling/voice_heap.py, voice_heap_arena.cpp.in). The synth's adapter keeps
// one arena of its voices, reserved from the stock application heap the first
// time the synth registers on the audio role at boot; registering on the GUI
// role, or again, reserves nothing. The adapter's bookkeeping stays in module
// memory, and no note takes a voice until the arena exists, so a synth whose
// arena the heap refused stays silent and never asks again. Nothing here runs
// in an audio callback. Each adapter includes this once; its definitions have
// internal linkage, so several heap synths link side by side.
#include "../runtime/Stock.hpp"

/// @brief Call the firmware implementation of GUI role through the current profile.
/// @return Stock GUI role in the representation used by per-voice audio storage.
extern "C" opxy::u32 stock_gui_role() __asm__("stock_gui_role");

namespace opxy { namespace platform { namespace voice_heap {
/// An arena's status, as `<prefix>`_voice_heap_status reports it.
enum : u32 {
    kPending = 0, /**< Select pending for per-voice audio storage. */
        kReady = 1, /**< Select ready for per-voice audio storage. */
        kRefused = 2  /**< Select refused for per-voice audio storage. */
};
/// The heap an arena is reserved from: stock's role flag, whether the heap exists yet, and the heap's lock,
///     allocate (null when exhausted) and unlock.
struct Heap {
    /// Dispatch GUI role through the registration for per-voice audio storage.
    u32 (*gui_role)();
    /// Dispatch exists through the registration for per-voice audio storage.
    u32 (*exists)();
    /// Dispatch lock through the registration for per-voice audio storage.
    void (*lock)();
    /// Dispatch allocate through the registration for per-voice audio storage.
    void* (*allocate)(u32 bytes);
    /// Dispatch unlock through the registration for per-voice audio storage.
    void (*unlock)();
};
namespace {
/// The application heap as sample analysis takes it (SampleCacheStock.cpp): its mutex, then its pool,
///     allocating without stock's fatal error reporter.
const u32 kHeap = 0x08036aa4;
/// @brief Stock's malloc creates the mutex and pool on first use (8d4d0380); before that the mutex word is
///     0, and the arena is refused rather than lock handle 0.
/// @return Stock exists in the representation used by per-voice audio storage.
u32 stock_exists() { return word(kHeap) != 0; }
/// @brief Call the firmware implementation of lock through the current profile.
void stock_lock() { stock<void(u32, i32)>(OPXY_STOCK(8c03e6f4))(word(kHeap), -1); }
/// @brief Call the firmware implementation of allocate through the current profile.
/// @param bytes Extent in bytes.
/// @return The encoded result `stock<void*(u32, u32)>(0x8c048788)(word(kHeap + 4), bytes)`.
void* stock_allocate(u32 bytes) { return stock<void*(u32, u32)>(OPXY_STOCK(8c048788))(word(kHeap + 4), bytes); }
/// @brief Call the firmware implementation of unlock through the current profile.
void stock_unlock() { stock<void(u32, u32, u32, u32)>(OPXY_STOCK(8c03e9c8))(word(kHeap), 0, 0, 0); }
/// Profile constant for stock heap in per-voice audio storage.
const Heap kStockHeap = {stock_gui_role, stock_exists, stock_lock, stock_allocate, stock_unlock};

/// Bounded region from which the loader reserves executable space.
template <class Voice, u32 Count> struct Arena {
    /// Count voices, or null.
    Voice* voices;
    /// Retained status for per-voice audio storage.
    u32 status;
    // Reserves the voices while stock's role flag says audio, aligned and zeroed
    // as module memory starts; a heap stock has not created yet refuses. The
    // status is checked again under the heap's lock, so a second caller (even
    // one that misread the flag) never allocates; it returns the first one's status.
    /// @brief Reserves the voices while stock's role flag says audio, aligned and zeroed as module memory
    ///     starts; a heap stock has not created yet refuses.
    /// @param heap Read-only heap borrowed for this call.
    /// @return Reserve in the representation used by per-voice audio storage.
    // Never cloned: only the standard layout has an arena, and a clone here would take
    // a number from the counter GCC shares across the unit's clones, renaming the voice
    // pool's own clones in that layout alone. The on-chip L2 plan names them, and the
    // kit carries one plan for both layouts (tooling/native/loader.py l2_loader_layout). GCC's attribute;
    // the host traces' compiler has no such clones.
#ifdef __clang__
    u32 reserve(const Heap& heap) {
#else
    __attribute__((noclone)) u32 reserve(const Heap& heap) {
#endif
        static_assert(alignof(Voice) >= 4 && sizeof(Voice) % 4 == 0, "A voice is cleared in whole words");
        if (status != kPending || heap.gui_role()) return status;
        if (!heap.exists()) return status = kRefused;
        heap.lock();
        if (status == kPending) {
            const u32 bytes = sizeof(Voice) * Count + alignof(Voice) - 1;
            void* const block = heap.allocate(bytes);
            if (block) {
                typedef __UINTPTR_TYPE__ Address;
                const Address mask = alignof(Voice) - 1;
                typedef u32 __attribute__((may_alias)) Word;
                Word* const words = reinterpret_cast<Word*>((reinterpret_cast<Address>(block) + mask) & ~mask);
                for (u32 i = 0; i < sizeof(Voice) * Count / 4; ++i) words[i] = 0;
                __asm__ volatile("" ::: "memory");  // the zeroed voices before the pointer and status that publish them
                voices = reinterpret_cast<Voice*>(words);
            }
            status = block ? kReady : kRefused;
        }
        heap.unlock();
        return status;
    }
};
}
} } }
