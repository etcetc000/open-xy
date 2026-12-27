/// @file
// Unified memory pool for OP-XY 1.2.1 full-memory layout: main heap (C++ new/delete),
// sample allocations and the C-library malloc all share one dlmalloc mspace under the
// main heap's mutex. Linked only when the full-memory layout option is enabled.
#include "SharedPool.hpp"
#include "Stock.hpp"

using opxy::u32;
using opxy::platform::Address;
using opxy::platform::poolBlockBytes;
using opxy::platform::stock;

namespace {

/// Stock heap descriptor shared by sample and system allocations.
struct Heap {
    /// Lock protecting the mspace and usage counters.
    void* mutex;
    /// Allocator state for this heap.
    void* ms;
};

/// Memory meter record returned by the stock sample allocator.
struct Info {
    /// Ten stock counters. Only index 7 reports sample bytes in use.
    u32 fields[10];
};

// Non-SDRAM stock locations (L2 SRAM, L1 data and Boot ROM) do not move with the layout.
/// Address of the main heap descriptor.
const u32 kMainHeap = 0x08036aa4u;
/// Byte set once stock has initialized the main heap.
const u32 kMainReady = 0x11b006c0u;
/// Boot ROM byte copy routine.
const u32 kStockMemcpy = 0x040201c4u;

// Full-memory layout geometry (profiles/opxy-1.2.1-full-memory.json).
// The unified pool starts at a 64 KiB boundary immediately above the linked Open-XY module
// and runs to 0x8ffff000 (leaving the top 4 KiB page for stock GUI's fixed record).
/// Exclusive upper bound of the shared pool.
OPXY_STOCK_AT(kPoolEnd, 8ffff000);
/// Address of the original splash framebuffer.
OPXY_STOCK_AT(kBootScreen, 8c000000);
/// Low bits discarded to recover the 64 KiB aligned pool base.
const u32 kPoolAlignMask = 0xffffu;
/// Bytes reserved for the system and C library together.
const u32 kGuarantee = 21u << 20; // 20 MiB stock main heap + 1 MiB C library floor
/// What loaded mods may have had of the guarantee before they were counted besides it: they leave the
/// OS the rest of it.
const u32 kLoadedShare = 11u << 19; // 5.5 MiB, standard memory's budget for them
/// @var kBlockHeader
/// Bytes of a block's header, and stock's unit (8c0487a8: n + 0x23, & -0x20): every block begins on a multiple of it, is
/// a multiple of it with its header, and has at least one. The OS relies on it: its disk reads go straight into a block.
/// @var kBlockUnit
/// Stock's unit in bytes, a power of two.
const u32 kBlockHeader = 4u, kBlockUnit = 32u;
/// A block's two bits.
const u32 kBlocksInUse = 3u;
/// First address beyond the startup heap.
const u32 kStartupEnd = 0x80040000u; // C-library allocations before main heap is ready
/// Destination framebuffer address.
const u32 kScreenTo = 0x80080000u; // Moved primary framebuffer (0x8c000000 -> 0x80080000)
/// Splash image length in bytes.
const u32 kScreenBytes = 0x3c000u;
/// Pointer slot for the first project conversion buffer.
const u32 kConvertSlotA =
    0x800c0000u; // Fixed 8-byte pointer pair in unused [0x800c0000, 0x80100000)
/// Pointer slot for the second project conversion buffer.
const u32 kConvertSlotB = 0x800c0004u;
/// Project version that needs no conversion buffers.
const u32 kConvertCurrent = 0x914u;
/// Size in bytes of each conversion buffer.
const u32 kConvertSize = 0x580898u;

/// @return The stock descriptor for the unified heap.
inline Heap& mainHeap()
{
    return *reinterpret_cast<Heap*>(kMainHeap);
}
/// @return Whether the main allocator can accept C library requests.
inline bool mainReady()
{
    return *reinterpret_cast<const volatile unsigned char*>(kMainReady) != 0;
}
/// @return A writable reference to a conversion buffer pointer.
/// @param address Address of the pointer slot.
inline void* volatile& convertSlot(u32 address)
{
    return *reinterpret_cast<void* volatile*>(address);
}

/// Development (--loadable-leave): a block off stock's boundary stops the OS where it is given out, not at a later disk read.
/// @param p Block pointer, or null.
/// @return The same pointer.
inline void* given(void* p)
{
#if defined(OPXY_POOL_CHECK)
    if (reinterpret_cast<Address>(p) & (kBlockUnit - 1)) {
        static const volatile u32 kStop = 0x00010001u; // what fills a freed part: no instruction of the processor's
        reinterpret_cast<void (*)()>(reinterpret_cast<Address>(&kStop))();
    }
#endif
    return p;
}
/// Allocate bytes in a locked stock mspace.
/// @param ms Stock allocator state.
/// @param n Requested size in bytes.
/// @return Allocated storage, or null on failure.
inline void* msMalloc(void* ms, u32 n)
{
    return given(stock<void*(void*, u32)>(OPXY_STOCK(8c048788))(ms, n));
}
/// Allocate aligned storage in a locked stock mspace.
/// @param ms Stock allocator state.
/// @param align Required alignment in bytes.
/// @param n Requested size in bytes.
/// @return Allocated storage, or null on failure.
inline void* msMemalign(void* ms, u32 align, u32 n)
{
    return given(stock<void*(void*, u32, u32)>(OPXY_STOCK(8c049060))(ms, align, n));
}
/// Release a block in a locked stock mspace.
/// @param ms Stock allocator state.
/// @param p Block pointer.
inline void msFree(void* ms, void* p)
{
    stock<void(void*, void*)>(OPXY_STOCK(8c048a26))(ms, p);
}
/// Take the stock semaphore.
/// @param mutex Stock semaphore or mutex.
/// @param wait Timeout in ticks, all bits set for an indefinite wait.
/// @return Stock semaphore result.
inline int semTake(void* mutex, u32 wait)
{
    return stock<int(void*, u32)>(OPXY_STOCK(8c03e6f4))(mutex, wait);
}
/// Post to the stock queue. Posting a null item releases a mutex.
/// @param mutex Stock semaphore or mutex.
/// @param item Queue item, null for a mutex.
/// @param wait Timeout in ticks, all bits set for an indefinite wait.
/// @param position Stock queue insertion mode.
/// @return Stock queue result.
inline int queueSend(void* mutex, const void* item, u32 wait, u32 position)
{
    return stock<int(void*, const void*, u32, u32)>(OPXY_STOCK(8c03e9c8))(mutex, item, wait,
                                                                          position);
}
/// Copy non-overlapping storage using the boot ROM.
/// @param to Destination buffer.
/// @param from Source buffer.
/// @param n Requested size in bytes.
/// @return Destination buffer.
inline void* romMemcpy(void* to, const void* from, u32 n)
{
    return reinterpret_cast<void* (*)(void*, const void*, u32)>(kStockMemcpy)(to, from, n);
}

/// @return Heap bytes samples must leave alone: the OS guarantee, besides what loaded synths hold.
inline u32 reserve()
{
    return kGuarantee + sdk_pool_state.loadedUsed;
}
/// @return Pool capacity in bytes, or zero for an invalid base.
inline u32 poolSize()
{
    const Address base = reinterpret_cast<Address>(mainHeap().ms) & ~Address(kPoolAlignMask);
    const Address end = reinterpret_cast<Address>(kPoolEnd.pointer());
    return base && base < end ? end - base : 0u;
}
/// Identify blocks that must go back to the startup allocator.
/// @param p Block pointer.
/// @return True for a block from the startup heap.
inline bool isEarly(void* p)
{
    return reinterpret_cast<Address>(p) < kStartupEnd;
}
/// Wait for exclusive access to the heap. Never call from the audio callback.
inline void lockPool()
{
    semTake(mainHeap().mutex, ~0u);
}
/// Release the heap mutex acquired by lockPool().
inline void unlockPool()
{
    queueSend(mainHeap().mutex, nullptr, 0, 0);
}

} // namespace

extern "C" {

/// @return Heap counters exported for inspection through the assembly symbol.
PoolState sdk_pool_state;

/// Allocate through the original C library entry point during startup.
/// @param heap Stock C library heap identifier.
/// @param n Requested size in bytes.
/// @return Allocated storage, or null on failure.
void* sdkPoolCMallocStock(u32 heap, u32 n) __asm__("sdk_pool_c_malloc_stock");
/// Release an early allocation through the original C library entry point.
/// @param heap Stock C library heap identifier.
/// @param p Block pointer.
void sdkPoolCFreeStock(u32 heap, void* p) __asm__("sdk_pool_c_free_stock");
/// Resize an early allocation through the original C library entry point.
/// @param heap Stock C library heap identifier.
/// @param p Block pointer.
/// @param n Requested size in bytes.
/// @return Resized block, or null on failure or release.
void* sdkPoolCReallocStock(u32 heap, void* p, u32 n) __asm__("sdk_pool_c_realloc_stock");
/// Run the original project converter with its scratch slots prepared.
/// @param file Stock file handle.
/// @param major Project major version.
/// @param minor Project minor version.
/// @param project Destination project.
/// @return Stock conversion result.
int sdkPoolConvertStock(void* file, u32 major, u32 minor,
                        void* project) __asm__("sdk_pool_convert_stock");

u32 sdkPoolScreenStart(u32 r0) __asm__("sdk_pool_screen_start");
void* sdkPoolHMemalign(void* ms, u32 align, u32 n) __asm__("sdk_pool_h_memalign");
void sdkPoolHFree(void* ms, void* p) __asm__("sdk_pool_h_free");
void* sdkPoolSMutex() __asm__("sdk_pool_s_mutex");
void* sdkPoolSMspace() __asm__("sdk_pool_s_mspace");
u32 sdkPoolSLimit(void* ms, u32 n) __asm__("sdk_pool_s_limit");
void* sdkPoolSMemalign(void* ms, u32 align, u32 n) __asm__("sdk_pool_s_memalign");
void sdkPoolSFree(void* ms, void* p) __asm__("sdk_pool_s_free");
Info sdkPoolSInfo(void* ms) __asm__("sdk_pool_s_info");
u32 sdkPoolSCapacity() __asm__("sdk_pool_s_capacity");
void* sdkPoolCMalloc(u32 heap, u32 n) __asm__("sdk_pool_c_malloc");
void sdkPoolCFree(u32 heap, void* p) __asm__("sdk_pool_c_free");
void* sdkPoolCRealloc(u32 heap, void* p, u32 n) __asm__("sdk_pool_c_realloc");
int sdkPoolConvert(void* file, u32 major, u32 minor, void* project) __asm__("sdk_pool_convert");

namespace {

/// Account for one successful allocation while holding the heap mutex.
/// @param p Block pointer.
inline void addHeap(void* p)
{
    sdk_pool_state.heapUsed += poolBlockBytes(p);
    if (sdk_pool_state.heapUsed > sdk_pool_state.heapPeak) {
        sdk_pool_state.heapPeak = sdk_pool_state.heapUsed;
    }
}

} // namespace

/// @param r0 Register value passed through the splash hook.
/// @return The input register unchanged.
/// @brief Copy the bootloader splash image into the moved framebuffer and clear conversion slots.
u32 sdkPoolScreenStart(u32 r0)
{
    const volatile u32* from = reinterpret_cast<const volatile u32*>(kBootScreen.pointer());
    volatile u32* to = reinterpret_cast<volatile u32*>(kScreenTo);
    for (u32 k = 0; k < kScreenBytes / 4; ++k) {
        to[k] = from[k];
    }
    convertSlot(kConvertSlotA) = nullptr;
    convertSlot(kConvertSlotB) = nullptr;
    return r0;
}

/// @param ms Stock allocator state.
/// @param n Requested size in bytes.
/// @return Allocated storage, or null on failure.
/// @brief Main heap malloc wrapper (called with main heap lock held).
void* sdkPoolHMalloc(void* ms, u32 n)
{
    void* p = msMalloc(ms, n);
    if (p) {
        addHeap(p);
    }
    return p;
}

void* sdkPoolLoadedMalloc(void* ms, u32 n)
{
    const u32 os = sdk_pool_state.heapUsed - sdk_pool_state.loadedUsed;
    const u32 leave = kGuarantee - kLoadedShare > os ? kGuarantee - kLoadedShare - os : 0;
    // The largest request that succeeds, asked for as the sample allocator does.
    u32 low = n + leave;
    u32 high = poolSize();
    if (low < n || low >= high) {
        return nullptr;
    }
    void* probe = msMalloc(ms, low);
    if (!probe) {
        return nullptr;
    }
    msFree(ms, probe);
    while (high - low > kBlockUnit) {
        const u32 middle = low + (high - low) / 2;
        probe = msMalloc(ms, middle);
        if (probe) {
            low = middle;
            msFree(ms, probe);
        } else {
            high = middle;
        }
    }
    // All of the piece is taken, and what the block doesn't need of its low end is freed again: each block's size
    // stands before it, with two bits that say whether it and the one before it are in use.
    void* p = msMalloc(ms, low);
    const u32 whole = p ? poolBlockBytes(p) : 0;
    const u32 block = (n + kBlockHeader + kBlockUnit - 1) & ~(kBlockUnit - 1);
    if (whole >= block + kBlockUnit) {
        u32* const front = static_cast<u32*>(p);
        u32* const back = front + (whole - block) / sizeof(u32);
        back[-1] = block | kBlocksInUse;
        front[-1] = (whole - block) | (front[-1] & kBlocksInUse);
        msFree(ms, front);
        p = given(back);
    }
    if (p) {
        addHeap(p);
        sdk_pool_state.loadedUsed += poolBlockBytes(p);
    }
    return p;
}

/// @param ms Stock allocator state.
/// @param align Required alignment in bytes.
/// @param n Requested size in bytes.
/// @return Allocated storage, or null on failure.
/// @brief Main heap memalign wrapper (called with main heap lock held).
void* sdkPoolHMemalign(void* ms, u32 align, u32 n)
{
    void* p = msMemalign(ms, align, n);
    if (p) {
        addHeap(p);
    }
    return p;
}

/// @param ms Stock allocator state.
/// @param p Block pointer.
/// @brief Main heap free wrapper (called with main heap lock held).
void sdkPoolHFree(void* ms, void* p)
{
    if (p) {
        sdk_pool_state.heapUsed -= poolBlockBytes(p);
    }
    msFree(ms, p);
}

/// @return The main heap mutex.
/// @brief Share main heap mutex with the sample allocator.
void* sdkPoolSMutex()
{
    return mainHeap().mutex;
}

/// @return The main heap allocator state.
/// @brief Share main heap dlmalloc mspace with the sample allocator.
void* sdkPoolSMspace()
{
    return mainHeap().ms;
}

/// @param ms Unused stock allocator argument.
/// @param n Requested size in bytes.
/// @return Requested bytes before the reserve check.
/// @brief Keep the unified pool unlimited for samples (bounded by system guarantee).
u32 sdkPoolSLimit(void* ms, u32 n)
{
    return n;
}

/// @param ms Stock allocator state.
/// @param align Required alignment in bytes.
/// @param n Requested size in bytes.
/// @return Allocated storage, or null on failure.
/// @brief Allocate sample memory while preserving the system heap guarantee.
void* sdkPoolSMemalign(void* ms, u32 align, u32 n)
{
    const u32 keep =
        reserve() > sdk_pool_state.heapUsed ? reserve() - sdk_pool_state.heapUsed : 0;
    const u32 total = poolSize();
    if (n > total) {
        return nullptr;
    }
    void* probe = msMalloc(ms, n + align + keep + 64u);
    if (!probe) {
        ++sdk_pool_state.refused;
        return nullptr;
    }
    msFree(ms, probe);
    void* p = msMemalign(ms, align, n);
    if (p) {
        sdk_pool_state.sampleUsed += poolBlockBytes(p);
        if (sdk_pool_state.sampleUsed > sdk_pool_state.samplePeak) {
            sdk_pool_state.samplePeak = sdk_pool_state.sampleUsed;
        }
    }
    return p;
}

/// @param ms Stock allocator state.
/// @param p Block pointer.
/// @brief Free sample memory and update sample accounting.
void sdkPoolSFree(void* ms, void* p)
{
    if (p) {
        sdk_pool_state.sampleUsed -= poolBlockBytes(p);
    }
    msFree(ms, p);
}

/// @param ms Unused stock allocator argument.
/// @return The sample usage record in stock layout.
/// @brief Report sample-only memory usage to the OP-XY memory meter.
Info sdkPoolSInfo(void* ms)
{
    // The explicit loop keeps the Blackfin compiler from emitting a larger clear.
    Info info; // NOLINT(cppcoreguidelines-pro-type-member-init)
    for (u32 k = 0; k != 10; ++k) {
        info.fields[k] = 0;
    }
    info.fields[7] = sdk_pool_state.sampleUsed;
    return info;
}

/// @return Bytes available to samples after the reserve.
/// @brief Report total sample pool capacity after reserving the system guarantee.
u32 sdkPoolSCapacity()
{
    const u32 total = poolSize();
    const u32 floor = sdk_pool_state.heapUsed > reserve() ? sdk_pool_state.heapUsed : reserve();
    return total > floor ? total - floor : 0u;
}

/// @param heap Stock C library heap identifier.
/// @param n Requested size in bytes.
/// @return Allocated storage, or null on failure.
/// @brief Route C-library malloc to the unified pool once the main heap is initialized.
void* sdkPoolCMalloc(u32 heap, u32 n)
{
    if (!mainReady()) {
        return sdkPoolCMallocStock(heap, n);
    }
    lockPool();
    void* p = sdkPoolHMalloc(mainHeap().ms, n);
    if (p) {
        sdk_pool_state.cUsed += poolBlockBytes(p);
    }
    unlockPool();
    return p;
}

/// @param heap Stock C library heap identifier.
/// @param p Block pointer.
/// @brief Route C-library free to the early startup heap or unified pool.
void sdkPoolCFree(u32 heap, void* p)
{
    if (!p) {
        return;
    }
    if (isEarly(p)) {
        sdkPoolCFreeStock(heap, p);
        return;
    }
    lockPool();
    sdk_pool_state.cUsed -= poolBlockBytes(p);
    sdkPoolHFree(mainHeap().ms, p);
    unlockPool();
}

/// @param heap Stock C library heap identifier.
/// @param p Block pointer.
/// @param n Requested size in bytes.
/// @return Resized block, or null on failure or release.
/// @brief Route C-library realloc to the early startup heap or unified pool.
void* sdkPoolCRealloc(u32 heap, void* p, u32 n)
{
    if (!p) {
        return sdkPoolCMalloc(heap, n);
    }
    if (isEarly(p)) {
        return sdkPoolCReallocStock(heap, p, n);
    }
    if (!n) {
        sdkPoolCFree(heap, p);
        return nullptr;
    }
    const u32 have = poolBlockBytes(p) - 4u;
    if (n <= have) {
        return p;
    }
    void* q = sdkPoolCMalloc(heap, n);
    if (q) {
        romMemcpy(q, p, have);
        sdkPoolCFree(heap, p);
    }
    return q;
}

/// @param file Stock file handle.
/// @param major Project major version.
/// @param minor Project minor version.
/// @param project Destination project.
/// @return Stock conversion result, or zero if scratch allocation failed.
/// @brief Allocate the two legacy project conversion buffers on demand from the unified pool.
int sdkPoolConvert(void* file, u32 major, u32 minor, void* project)
{
    if (((major << 8) | minor) == kConvertCurrent) {
        return sdkPoolConvertStock(file, major, minor, project);
    }
    lockPool();
    void* a = sdkPoolHMalloc(mainHeap().ms, kConvertSize);
    void* b = a ? sdkPoolHMalloc(mainHeap().ms, kConvertSize) : nullptr;
    unlockPool();
    int ok = 0;
    if (b) {
        volatile u32* pa = static_cast<volatile u32*>(a);
        volatile u32* pb = static_cast<volatile u32*>(b);
        for (u32 k = 0; k < kConvertSize / 4; ++k) {
            pa[k] = 0;
            pb[k] = 0;
        }
        convertSlot(kConvertSlotA) = a;
        convertSlot(kConvertSlotB) = b;
        ok = sdkPoolConvertStock(file, major, minor, project);
        convertSlot(kConvertSlotA) = nullptr;
        convertSlot(kConvertSlotB) = nullptr;
    }
    lockPool();
    if (b) {
        sdkPoolHFree(mainHeap().ms, b);
    }
    if (a) {
        sdkPoolHFree(mainHeap().ms, a);
    }
    unlockPool();
    return ok;
}

} // extern "C"
