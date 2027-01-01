/// @file

// The l2_loader capability's run-time loader (L2Loader.hpp; tooling/l2_loader.py). Experimental. It serves the DSP
// board's selections, and on either board the benchmark's synchronous loads (the GUI board runs the USB diagnostic).
//
// sdk_l2_request: called by the hook on stock's engine-change function 8d50e740 (l2_loader_hooks.s) before stock
//   stores the new number: records the slot's selection and posts at most one job to stock's background job
//   queue (8d4dd728; the job runs in bg_worker, stock's lowest-priority task). Called from stock's benchmark-one
//   routine (8d57c848, which then renders its case with interrupts off, so no job could run before the case), it
//   instead runs the job itself, so the case measures the machine as it runs when selected.
// sdk_l2_job: that job: steps until done; while a step waits for the audio task's block flag it re-reads the flag
//   for at most kWaitCycles, then gives up (a timeout; the next request's job continues the wait). In the
//   benchmark's synchronous run a wait that sees no flip in that time completes the drain instead (forced): the
//   flag only stops flipping when the audio task produces no blocks, and this thread, below the audio task, only
//   runs between its blocks, so no block that read an old word can still be running.
// sdk_l2_step: one step (the simulator calls it between blocks; it never waits by itself).
// sdk_l2_tick: the DSP board's background service tick (l2_loader_hooks.s sdk_l2_tick_hook, after stock's): compares each
//   slot's selection with stock's own engine and effect words and requests a difference seen on two ticks in a row
//   (L2Loader.hpp reconcile), and posts a job again for a drain still waiting on a machine in use (kick).
//
// In use (read from the 1.2.1 image, not measured): stock's voice pool is 27 voice wrappers (pointers at
// 84c69838, stock_voice_wrappers); a wrapper is taken while its byte +0x50 is not 0xff (it stays taken through release and the steal
// ramp); its voice start (8d51adf8) stores the track's engine number at +0x114 and the track's effect number at
// +0x48 (the per-voice effect object it creates from it). An engine's blob is in use while a taken wrapper's +0x114
// is its number; an effect's while any track's requested (0x84042700) or current (0x8404cb38, the effect still
// fading out on a send) effect is its number, or a taken wrapper's +0x48 is.
//
// The code loader runs nothing in the audio task: the audio task only reads the vtable words this stores (l2_data's
// sdk_l2_data_buffer is the exception: each buffered effect's init calls it there, a lookup). Only one of the
// job and a synchronous run works at a time: the job marks itself busy, then checks for a synchronous run; a
// synchronous run (on a thread above bg_worker, which therefore cannot run until it ends) marks itself, then
// checks for a busy job and gives up if there is one (the case then measures the machine from DDR).
//
// Status: each benchmark case's report carries the loader's state for that case (case_status). Stock's own log (8c042efc) stays on the processor that writes it.
//
// l2_data (OPXY_L2_DATA; L2Data.hpp): send effects' buffers in the spare L2. The hook offers the send a region for the
// effect it selects (DSP board only; data_offer, masked, bookkeeping only), the tick offers a selection the hook did
// not see and frees regions whose effect is gone (data_release, masked); the effect's init takes its region
// (sdk_l2_data_buffer, audio task: a lookup, else stock's scratch). The benchmark's effect runs borrow a region the same way
// (sdk_l2_data_borrow / sdk_l2_data_return, on the board that runs the diagnostic). Nothing is copied or zeroed.
#include "L2Loader.hpp"
#include "CodeCache.hpp"
#include "Stock.hpp"
#ifdef OPXY_FX_CHAIN
#include "FxChainUse.hpp"
#endif

namespace ll = opxy::platform::l2_loader;
/// Local name for `unsigned` in residency of relocated machine code in L2.
using ll::u32;
/// Local name for `unsigned short` in residency of relocated machine code in L2.
using ll::u16;

extern "C" {
void sdk_l2_startup() __asm__("sdk_l2_startup");
#ifdef OPXY_MULTI_LFO_FAST
void sdk_lfo_reserve(ll::data::Data*) __asm__("sdk_lfo_reserve");
#endif
void sdk_l2_request(u32 track, u32 number, u32 from) __asm__("sdk_l2_request");
/// @param unused Required by the stock worker callback ABI. No payload is read.
void sdk_l2_job(void* unused) __asm__("sdk_l2_job");
u32 sdk_l2_step() __asm__("sdk_l2_step");
void sdk_l2_note() __asm__("sdk_l2_note");
void sdk_l2_tick() __asm__("sdk_l2_tick");
/// @brief Registers a loaded machine's blob (L2Loader.hpp add).
/// @param blob Its record, valid until it is removed.
/// @param uses_pool Whether the machine needs the shared voice adapter.
/// @param entry Receives its one-based table index, or zero on failure.
/// @return An ll::Added.
u32 sdk_l2_add(const ll::Blob* blob, bool uses_pool, u32* entry) __asm__("sdk_l2_add");
/// @brief Removes a loaded machine's blob, called until it returns ll::kGone (L2Loader.hpp remove).
/// @param number Its machine number.
/// @param cls Its class.
/// @return An ll::Removed.
u32 sdk_l2_remove(u32 number, u32 cls) __asm__("sdk_l2_remove");
/// @brief Where a blob runs from now.
/// @param entry Index from sdk_l2_add.
/// @param blob Record held by the calling slot.
/// @return 1 it has no blob, 2 on-chip memory, 3 RAM, 4 RAM because on-chip memory had no room for it.
u32 sdk_l2_where(u32 entry, const ll::Blob* blob) __asm__("sdk_l2_where");
/// @brief Whose code an address in on-chip memory is. For the crash handler: it takes no lock and changes nothing.
/// @param pc The address.
/// @return The record of the blob copied there, or null.
const ll::Blob* sdk_l2_owner(u32 pc) __asm__("sdk_l2_owner");
/// @return Linker-supplied address for residency of relocated machine code in L2.
extern const ll::Table sdk_l2_table __asm__("sdk_l2_table");   // the generated records
#ifdef OPXY_L2_DATA
extern const ll::data::Effects sdk_l2_effects __asm__("sdk_l2_effects");   // generated (tooling/native.py l2_data_unit)
int* sdk_l2_data_buffer(u32 track, const char* id, u32 bytes) __asm__("sdk_l2_data_buffer");
int* sdk_l2_file_buffer(u32 track, u32 bytes) __asm__("sdk_l2_file_buffer");
u32 sdk_l2_data_borrow(u32 bytes, u32* status) __asm__("sdk_l2_data_borrow");
void sdk_l2_data_return(u32 base) __asm__("sdk_l2_data_return");
// The last borrow's status, address and bytes, for the benchmark's report (Benchmark.cpp callback_report).
u32 sdk_l2_data_case[3] __asm__("sdk_l2_data_case");
#endif
/// @return Linker-supplied address for residency of relocated machine code in L2.
ll::State sdk_l2_state __asm__("sdk_l2_state");                       // for diagnostics and the simulator
// Where the job is posted (stock's 8d4dd728: arg, priority byte, function, completion); a simulator may interpose.
/// Stock's job submission routine.
OPXY_STOCK_AT(kStockPost, 8d4dd728);
/// @return Address of the job submission routine, replaceable by the simulator.
u32 sdk_l2_post __asm__("sdk_l2_post") = reinterpret_cast<u32>(kStockPost.pointer());
}

namespace {
// Stock: the processor's role byte (0 = the DSP board); the audio task's block flag (flipped 0 / 0x1000 before
// every block by the task loop 8d4d247a); the return address of benchmark-one's call of the change function.
/// Processor role byte, zero on the audio board.
OPXY_STOCK_AT(kRole, 86c05ca4);
/// Audio task flag that toggles at each block boundary.
OPXY_STOCK_AT(kFlag, 84038a1c);
/// Return address identifying an engine change made by the benchmark.
OPXY_STOCK_AT(kBenchmarkCall, 8d57c87e);
/// A wait for the block flag gives up after about 20 ms at 400 MHz (two blocks take about 2.7 ms).
const u32 kWaitCycles = 8000000;

/// @brief Address of the method pointer to redirect.
/// @param address Profile-specific location of the target.
/// @return Value read at the requested address on this access.
inline volatile u32& word(u32 address) { return *reinterpret_cast<volatile u32*>(address); }
/// @brief Complete preceding writes before publishing a new shared state.
inline void barrier() { __asm__ __volatile__("" : : : "memory"); }
/// @brief Read the wrapping core cycle counter for elapsed-time comparisons.
/// @return Wrapping core-cycle reading.
inline u32 cycles() {
    u32 n;
    __asm__ __volatile__("%0 = CYCLES;" : "=d"(n) : : "memory");
    return n;
}

/// @brief Observed state used for the next transition.
/// @return Current synchronization word shared with the other core.
u32 flag() { return word(kFlag); }
/// @brief Store the current record for residency of relocated machine code in L2.
/// @param at Current position within the bounded range.
/// @param value Source value in the caller's representation.
void store(u32 at, u32 value) {
    word(at) = value;
    __asm__ __volatile__("SSYNC;" : : : "memory");
}
/// @brief Copy the current record for residency of relocated machine code in L2.
/// @param to Target position for the transfer.
/// @param from Starting position or source record.
/// @param bytes Extent in bytes.
void copy(u32 to, u32 from, u32 bytes) {
    volatile u16* d = reinterpret_cast<volatile u16*>(to);
    const volatile u16* s = reinterpret_cast<const volatile u16*>(from);
    for (u32 i = 0; i < bytes / 2; ++i) d[i] = s[i];
}
/// @brief Handle half during residency of relocated machine code in L2.
/// @param at Current position within the bounded range.
/// @param value Source value in the caller's representation.
void half(u32 at, u16 value) { *reinterpret_cast<volatile u16*>(at) = value; }
/// @brief Make copied code safe to run.
/// @param first Its first address.
/// @param end One past its last.
void flush(u32 first, u32 end) { opxy::platform::publishCode(first, end); }
// Stock's voice wrapper pointers (84c69838) through a data symbol (the profile's "data_symbols"): stock's
// address, or where a capability that moves stock data puts them, so the loader never reads a stale copy.
/// @return Linker-supplied address for residency of relocated machine code in L2.
extern const unsigned char stock_voice_wrappers[] __asm__("stock_voice_wrappers");
const u32 kVoiceCount = 27, /**< Hardware voice slots to check before reclaiming a copy. */
    kTaken = 0x50, /**< Stock field indicating a voice slot in use. */
    kVoiceEngine = 0x114, /**< Offset of the engine number in a voice. */
    kVoiceEffect = 0x48; /**< Offset of the effect binding in a voice. */
/// Requested effect number for each track.
OPXY_STOCK_AT(kRequested, 84042700);
/// Effect number currently installed on each track.
OPXY_STOCK_AT(kCurrent, 8404cb38);
const u32 kEngines = 0x11b01d48, /**< Stock address for engines in this firmware profile. */
    kTracks = 16; /**< Total track slots in the active profile. */
/// @brief Check whether active voices can still reference this copy.
/// @param b Read-only blob borrowed for this call.
/// @return True when active voices can still reference this copy.
bool in_use(const ll::Blob& b) {
    // The shared pool: no voice keeps an address in its code (its handles name rows, in DDR); a render running it
    // is past once two block flips have passed, as for every eviction.
    if (b.cls == ll::kShared) return false;
    for (u32 v = 0; v < kVoiceCount; ++v) {
        const u32 voice = word(reinterpret_cast<u32>(stock_voice_wrappers) + 4 * v);
        if (voice - 0x80000000u >= 0x10000000u || *reinterpret_cast<const volatile unsigned char*>(voice + kTaken) == 0xff) continue;
        if (word(voice + (b.cls ? kVoiceEffect : kVoiceEngine)) == b.number) return true;
    }
    if (b.cls)
        for (u32 t = 0; t < kTracks; ++t)
            if (word(kRequested + 4 * t) == b.number || word(kCurrent + 4 * t) == b.number) return true;
#ifdef OPXY_FX_CHAIN
    if (b.cls && sdkFxChainUses(b.number)) return true;
#endif
    return false;
}
/// Target-specific cache and synchronization operations.
const ll::Platform platform = {flag, store, copy, half, flush, in_use};

#ifdef OPXY_L2_WIDE
// l2_wide: the second range (0x08040000, 256 KB, banks 2 and 3 of L2) is used only after this board shows it is there.
// The image's page tables map it on both boards (tooling/l2_loader.py PAGE_EDITS); the chip of each board is checked
// here, on the board that runs the loader, once, before its first load, and the range is touched only after every
// register check passes: the chip's ID names the BF70x family (JTAG ID 0x280A, the vendor's manufacturer code; the
// revision is ignored; one OP-XY read 0x2280A0CB), both page tables hold the entry, and the L2 controller reports
// banks 2 and 3 powered (no shut-down bit), writable (no access-control bit) and initialised (their own bits in the
// initialisation status: no boot-wide "L2 initialised" message and no ECC-off bit stands in for them; the same OP-XY
// read all eight set). The family ID does not tell a 1 MB part from a 256 KB one: the bank bits do. Then a word
// written at the range's start and 8 KB in must change nothing at the same offset of stock's boot scratch at
// 0x08000000, which nothing uses after boot (no alias: a part whose L2 ends at 256 KB would wrap 0x08040000 onto
// 0x08000000). Any of these failing leaves the second range unused (State::wide 2): the loader then works in the
// 64 KB arena of the first range alone, as without l2_wide. A few hundred cycles; it holds no thread.
const u32 kL2Actl = 0x20008004, kL2Istat = 0x20008038, kL2Pctl = 0x2000803c, kIdCode = 0x20048000;
const u32 kFamilyMask = 0x0fffffffu, kFamily = 0x0280a0cbu;   // JTAG ID and manufacturer bits of the ID code
const u32 kDcplbAddr = 0x1fc00100, kDcplbData = 0x1fc00200, kIcplbAddr = 0x1fc01100, kIcplbData = 0x1fc01200;
const u32 kWide = 0x08040000, kWideBanks = 0x0c, kScratch = 0x08000000;
bool mapped(u32 addresses, u32 data) {
    for (u32 i = 0; i < 16; ++i)
        if ((word(data + 4 * i) & 1) && (word(addresses + 4 * i) & ~0x3ffu) == kWide && ((word(data + 4 * i) >> 16) & 15) == 4)
            return true;
    return false;
}
void line(u32 at) { __asm__ __volatile__("FLUSHINV [%0]; SSYNC;" : : "a"(at) : "memory"); }
void wide_check() {
    if (sdk_l2_state.wide) return;
    const u32 pctl = word(kL2Pctl);
    bool ok = (word(kIdCode) & kFamilyMask) == kFamily && mapped(kDcplbAddr, kDcplbData) && mapped(kIcplbAddr, kIcplbData) &&
              !(((pctl >> 16) | pctl) & kWideBanks) && !(word(kL2Actl) & kWideBanks) &&
              (word(kL2Istat) & kWideBanks) == kWideBanks;
    static const u32 offsets[2] = {0, 0x1ffc};
    for (u32 k = 0; ok && k < 2; ++k) {
        const u32 low = kScratch + offsets[k], high = kWide + offsets[k];
        line(low);
        const u32 before = word(low), kept = word(high);
        word(high) = before ^ 0x5a5aa5a5u;
        line(high);
        line(low);
        ok = word(low) == before && word(high) == (before ^ 0x5a5aa5a5u);
        word(high) = kept;
        line(high);
        if (word(low) != before) { word(low) = before; line(low); }
    }
    sdk_l2_state.wide = ok ? 1 : 2;
}
#endif

/// The request and the tick's reconcile change the same state from two threads (the message thread and the
///     background service): each does it with interrupts masked, so neither sees the other half-done.
struct Masked {
    /// Bits selected for the current update.
    u32 mask;
    /// @brief Fields selected for update while preserving the other bits.
    Masked() { __asm__ __volatile__("CLI %0;" : "=d"(mask) : : "memory"); }
    /// @brief Release the scoped resources acquired on entry to residency of relocated machine code in L2.
    ~Masked() { __asm__ __volatile__("STI %0;" : : "d"(mask) : "memory"); }
};
/// The table the loader works on (L2Loader.hpp Live): the generated blobs, then the runtime ones loaded machines add
///     (sdk_l2_add). Copied from the generated table at its first use, on whichever thread comes first, masked.
ll::Live live;
/// Whether live holds the generated table yet.
volatile bool live_started;
/// @brief The table the loader works on, started at its first use.
/// @return The live table.
const ll::Table& table() {
    if (!live_started) {
        Masked m;
        if (!live_started) {
            ll::start(live, sdk_l2_table);
            barrier();
            live_started = true;
        }
    }
    return ll::table_of(live);
}
/// @brief The live table, started, for a change to it.
/// @return live.
ll::Live& live_of() {
    table();
    return live;
}
#ifdef OPXY_L2_DATA
// l2_data: the spare L2 above the wide range (banks 4-7, 0x08080000-0x080FFFFF) is used only after this board shows it
// is there, as wide_check shows banks 2-3: the wide range checked usable; the data page table holding the two cached
// (write-back or write-through L1) 256 KB entries the l2_data edits add; the L2 controller reporting banks 4-7 powered,
// writable and initialised; and a word written at each bank's start and 8 KB in changing nothing at the same offset of
// stock's boot scratch at 0x08000000 (no alias: a part with less L2 wraps there); and the records' code ranges ending
// at or below kFloor (data_split_ok). Refused (ready 2): no data
// placement; the code loader is unaffected and every effect keeps stock's scratch. Once per board, interrupts masked.
const u32 kUpperBanks = 0xf0, kBank = 0x20000;
bool cached_page(u32 start) {
    for (u32 i = 0; i < 16; ++i) {
        const u32 d = word(kDcplbData + 4 * i);
        if ((d & 1) && (word(kDcplbAddr + 4 * i) & ~0x3ffu) == start && ((d >> 16) & 15) == 4 && ((d >> 12) & 1))
            return true;
    }
    return false;
}
void data_check() {
    ll::data::Data& d = sdk_l2_state.data;
    if (d.ready) return;
    wide_check();
    const u32 pctl = word(kL2Pctl);
    bool ok = sdk_l2_state.wide == 1 && ll::data_split_ok(sdk_l2_table) && cached_page(ll::data::kUpper) && cached_page(ll::data::kUpper + 0x40000) &&
              !(((pctl >> 16) | pctl) & kUpperBanks) && !(word(kL2Actl) & kUpperBanks) &&
              (word(kL2Istat) & kUpperBanks) == kUpperBanks;
    static const u32 offsets[2] = {0, 0x1ffc};
    for (u32 b = 0; ok && b < 4; ++b)
        for (u32 k = 0; ok && k < 2; ++k) {
            const u32 low = kScratch + offsets[k], high = ll::data::kUpper + b * kBank + offsets[k];
            line(low);
            const u32 before = word(low), kept = word(high);
            word(high) = before ^ 0x5a5aa5a5u;
            line(high);
            line(low);
            ok = word(low) == before && word(high) == (before ^ 0x5a5aa5a5u);
            word(high) = kept;
            line(high);
            if (word(low) != before) { word(low) = before; line(low); }
        }
    d.ready = ok ? 1 : 2;
}
// A send's selection (hook or tick), masked: the board's check first, then the offer.
void data_select(u32 track, u32 number) {
    Masked m;
    data_check();
    ll::data_offer(sdk_l2_state, sdk_l2_effects, track, number, word(kCurrent + 4 * track));
}
// Stock's words: the effect requested or current (still fading out) on the track.
bool effect_alive(u32 track, u32 number) {
    return word(kRequested + 4 * track) == number || word(kCurrent + 4 * track) == number;
}
// Stock's words: the effect is the send's object (built).
bool effect_built(u32 track, u32 number) { return word(kCurrent + 4 * track) == number; }
/// @brief First word of the send's live object, as in SendFx.cpp. Only tracks 14 and 15.
u32 file_owner(u32 track) {
    const u32 object = word(0x11b01d88 + 4 * track);
    return object ? word(object) : 0;
}
/// @brief A fading effect still owns its buffer until stock replaces the object.
bool file_alive(u32 track, u32 owner) { return file_owner(track) == owner; }
// A leaving region is freed after a block flag change, or this many cycles (8 blocks), without its effect.
const u32 kSettle = 8 * 580352;
#endif

/// @brief Handle post job during residency of relocated machine code in L2.
void post_job() { reinterpret_cast<void (*)(void*, u32, void (*)(void*), u32)>(sdk_l2_post)(nullptr, 0, sdk_l2_job, 0); }

// The benchmark case's loader status in its own report. Benchmark-one resets every timing record
// (8c0c7908) after its change call, so the hook only keeps the status (case_status) and sdk_l2_note, called by
// benchmark-one's note-on call after that reset and before the case's blocks (l2_loader_hooks.s), writes it into
// records a synth case leaves at zero (0, 1, 11, 14, 16, 18 and 19, as read on one OP-XY outside this repository).
// Each value is a record's maximum (words 4-10: maximum, minimum, total low/high, count; the encoded maximum is cycles * 65535 /
// 580352, rounded down, so a value v is stored as the fewest cycles that encode to v): metric 19 the state (1 the
// case's machine runs from the arena; 2 DDR: no blob; 3 DDR: it did not fit; 4 DDR: a job was running; 5 DDR: no
// load finished), 18 the loads so far, 16 the evictions, 14 the misses, 11 the skipped synchronous loads. And on
// every call, whatever the loader did: metric 0 the hook's calls so far, metric 1 the role byte + 1 (1 the DSP board,
// 2 the GUI board; 0 in a report means the hook never ran).
const u32 kRecords = 0x08034f3c, /**< Stock address for records in this firmware profile. */
    kRecordBytes = 0x2c, /**< Byte stride between registered records. */
    kBudget = 580352; /**< Profile constant for budget in residency of relocated machine code in L2. */
/// One reproducible workload in the native measurement sweep.
struct Case { u32 set, /**< Slots selected for residency in the current pass. */
    state, /**< Bookkeeping retained between invocations. */
    calls; /**< Observed invocations for this measurement. */
} kept; /**< Assignments that survive the current selection change. */
/// @brief Put the current record for residency of relocated machine code in L2.
/// @param metric Requested measurement for the readout.
/// @param value Source value in the caller's representation.
void put(u32 metric, u32 value) {
    volatile u32* r = reinterpret_cast<volatile u32*>(kRecords + kRecordBytes * metric);
    const u32 cycles = (value * kBudget + 65534) / 65535;
    r[4] = cycles; r[5] = 0; r[6] = cycles; r[7] = 0; r[8] = cycles; r[9] = 0; r[10] = 1;
}
/// @brief Handle case status during residency of relocated machine code in L2.
/// @param slot Slot within the owning table.
/// @param number Assignment in the current firmware layout.
/// @param skipped Enable the skipped path for this call.
void case_status(u32 slot, u32 number, bool skipped) {
    if (slot == ll::kNone) return;
    const ll::State& s = sdk_l2_state;
    const u32 i = ll::find(table(), number, ll::class_of(slot));
    // A split synth runs from L2 only with the shared pool there too (L2Loader.hpp kShared).
    const u32 pool = i != ll::kNone && s.uses_pool[i] ? ll::find(table(), ll::kSharedNumber, ll::kShared) : ll::kNone;
    const bool with_pool = pool == ll::kNone || (s.at[pool] && !s.leaving[pool]);
    kept.state = i == ll::kNone ? 2 : s.at[i] && !s.leaving[i] && with_pool ? 1 : skipped ? 4 : s.missed[i] ? 3 : 5;
    kept.set = 1;
}
/// @brief Advance residency of relocated machine code in L2 for one service pass.
/// @param sync Enable the sync path for this call.
void run(bool sync) {
#ifdef OPXY_L2_DATA
    { Masked m; wide_check(); }   // the hook's data_check may run it too (the check only; placement is unchanged)
#elif defined(OPXY_L2_WIDE)
    wide_check();
#endif
    ++sdk_l2_state.count.jobs;
    const u32 begin = cycles();
    for (;;) {
        const u32 r = sdk_l2_step();
        if (r == ll::kDone) break;
        if (r == ll::kAgain) continue;
        const u32 start = cycles(), seen = flag();
        bool flipped = true;
        while (flag() == seen)
            if (cycles() - start > kWaitCycles) { flipped = false; break; }
        if (flipped) continue;
        if (!sync) { ++sdk_l2_state.count.timeouts; break; }
        sdk_l2_state.flips = 2;   // see the file comment: no block can be running
        ++sdk_l2_state.count.forced;
    }
    const u32 spent = cycles() - begin;
    if (spent > sdk_l2_state.count.longest) sdk_l2_state.count.longest = spent;
}
}

/// @brief Recover spare L2 after a warm reset, once per processor before any machine registers.
/// Never called from audio. First use still requires all mapping, bank status and alias checks.
void sdk_l2_startup() {
#ifdef OPXY_L2_WIDE
    static bool attempted;
    if (attempted || sdk_l2_state.wide) return;
    attempted = true;
    if ((word(kIdCode) & kFamilyMask) != kFamily || !mapped(kDcplbAddr, kDcplbData) ||
        !mapped(kIcplbAddr, kIcplbData)) return;
    bool upper = false;
#ifdef OPXY_L2_DATA
    upper = ll::data_split_ok(sdk_l2_table) && cached_page(ll::data::kUpper) &&
            cached_page(ll::data::kUpper + 0x40000);
#endif
    // A software reset can clear even the two stock banks' status bits. Request only unused
    // banks through L2CTL0_INIT. Never issue a memory read or write to a bank to initialize it.
    const u32 banks = ll::startup_banks(word(kL2Istat), word(kL2Pctl), word(kL2Actl), upper);
    if (banks) {
        const u32 kL2Init = 0x20008024;
        word(kL2Init) = banks;
        __asm__ __volatile__("SSYNC;" : : : "memory");
        // A missing bank must never stall boot, even if the cycle counter is stopped.
        const u32 start = cycles();
        for (u32 i = 0; i < 65536 && cycles() - start < 1600000; ++i)
            if ((word(kL2Istat) & banks) == banks) break;
    }
#ifdef OPXY_L2_DATA
    // A file effect can initialize before the first send selection or background tick. Validate
    // the pool here, including on a cold boot. Leave a pending bank for the usual first-use check.
    const u32 required = kWideBanks | kUpperBanks;
    if (upper && (word(kL2Istat) & required) == required) {
        Masked m;
        data_check();
#ifdef OPXY_MULTI_LFO_FAST
        if (!opxy::platform::byte(kRole)) sdk_lfo_reserve(&sdk_l2_state.data);
#endif
    }
#endif
#endif
}

/// @brief Advance one bounded pass of the L2 loader state machine.
/// @return KDone to finish, kAgain for immediate work or kWait for a block boundary.
u32 sdk_l2_step() { return ll::step(sdk_l2_state, table(), platform); }

/// @brief Drain the pending residency requests on the stock background worker.
void sdk_l2_job(void*) {
    sdk_l2_state.pending = 0;
    sdk_l2_state.busy = 1;
    barrier();
    if (!sdk_l2_state.sync) run(false);
    barrier();
    sdk_l2_state.busy = 0;
}

/// @brief Record loader activity for the next diagnostic readout.
void sdk_l2_note() {
    put(0, ++kept.calls & 0xffff);
#ifdef OPXY_L2_WIDE
    // With l2_wide: + 4 when its range is in use on this board, + 8 when its check refused it (0: not checked yet).
    put(1, opxy::platform::byte(kRole) + 1u + 4u * sdk_l2_state.wide);
#else
    put(1, opxy::platform::byte(kRole) + 1u);
#endif
    if (!kept.set) return;
    kept.set = 0;
    const ll::Counters& c = sdk_l2_state.count;
    put(19, kept.state); put(18, c.loads & 0xffff); put(16, c.evictions & 0xffff); put(14, c.misses & 0xffff);
    put(11, c.skipped & 0xffff);
}

/// @brief Remember a new engine selection and defer relocation to the worker.
/// @param track Zero-based stock track index.
/// @param number Assignment in the current firmware layout.
/// @param from Starting position or source record.
void sdk_l2_request(u32 track, u32 number, u32 from) {
    // The USB-MIDI diagnostic runs on the GUI board (stock's USB device set-up is reached only from its GUI main,
    // 8c0b7268), so the benchmark's synchronous load runs on either board; jobs and every other request only on the
    // DSP board, the one that plays.
    const bool gui = opxy::platform::byte(kRole) != 0;
    if (gui && from != kBenchmarkCall) return;
    const u32 slot = ll::slot_of(track);
    const bool same = slot != ll::kNone && sdk_l2_state.wanted[slot] == number;
    bool post;
    { Masked m; post = ll::request(sdk_l2_state, table(), track, number); }
    if (slot != ll::kNone && !same && ll::find(table(), number, ll::class_of(slot)) == ll::kNone)
        ++sdk_l2_state.count.no_blob;
    if (from == kBenchmarkCall) {
        sdk_l2_state.sync = 1;
        barrier();
        const bool skipped = sdk_l2_state.busy != 0;
        if (!skipped) { sdk_l2_state.focus = slot + 1; run(true); sdk_l2_state.focus = 0; }
        else ++sdk_l2_state.count.skipped;
        barrier();
        sdk_l2_state.sync = 0;
        case_status(slot, number, skipped);
        // The synchronous run did the job's work: posting one anyway would leave a job that bg_worker may start
        // while the benchmark's thread waits (sending a report) and that a later case could find busy.
        if (post && !skipped) { sdk_l2_state.pending = 0; post = false; }
    }
    if (post && gui) { sdk_l2_state.pending = 0; post = false; }
#ifdef OPXY_L2_DATA
    // A send's new selection on the board that plays: offer its buffer a region before the audio task builds it.
    if (!gui && from != kBenchmarkCall && ll::data_wants(sdk_l2_state, track, number)) data_select(track, number);
#endif
    if (post) post_job();
}

#ifdef OPXY_L2_DATA
// The effect's init on send `track` (audio task; fx_object's l2_data INIT): the region offered to this send for the
// effect whose number is `id`, else stock's per-send scratch (8d50e048), as an effect without the capability gets.
int* sdk_l2_data_buffer(u32 track, const char* id, u32 bytes) {
    if (const u32 at = ll::data_take(sdk_l2_state, track, reinterpret_cast<u32>(id))) return reinterpret_cast<int*>(at);
    return opxy::platform::stock<int*(u32, u32)>(OPXY_STOCK(8d50e048))(track, bytes);
}
/// @brief File effects call the existing scratch export from init. No heap, clearing or bank probes here.
/// @param track Send number.
/// @param bytes Buffer size in bytes.
/// @return The fixed pool region, or the original scratch result on a miss.
int* sdk_l2_file_buffer(u32 track, u32 bytes) {
    if ((track == 14 || track == 15) && opxy::platform::byte(kRole) == 0) {
        Masked m;
        const u32 at = ll::data_file_take(sdk_l2_state, track, file_owner(track), bytes);
        if (at) return reinterpret_cast<int*>(at);
        ++sdk_l2_state.data.count.scratch;
    }
    return opxy::platform::stock<int*(u32, u32)>(OPXY_STOCK(8d50e048))(track, bytes);
}
u32 sdk_l2_data_borrow(u32 bytes, u32* status) {
    u32 at;
    {
        Masked m;
        data_check();
        at = ll::data_borrow(sdk_l2_state, bytes, status);
    }
    sdk_l2_data_case[0] = *status; sdk_l2_data_case[1] = at; sdk_l2_data_case[2] = bytes;
    return at;
}
void sdk_l2_data_return(u32 base) {
    Masked m;
    ll::data_give_back(sdk_l2_state, base);
}
#endif

#ifdef OPXY_L2_PLACEMENT
// The mixed workload's loads (BenchmarkMix.hpp; a profiling build with the mixed workload compiles this, every other
// build compiles the loader without it). Synchronous, as benchmark-one's: the members' engine numbers go to slots 0..
// count-1 (the other slots select nothing), every loaded blob is re-pointed to DDR and freed (forced drain: no block
// runs while the diagnostic does), and the members are loaded in slot order with the cache-aware placement on or off
// (`spread`), so each group is placed as a project selecting just those machines would place them. The slots' choices
// are the diagnostic's own: on the board that plays, the background tick's reconcile requests stock's own again.
// where[2p]: member p's code (case_status's states: 1 the arena; 2 DDR, no blob; 3 DDR, it did not fit; 4 DDR, a job
// was running; 5 DDR, no load finished); where[2p + 1]: its entry's place modulo 4 KiB plus one (0: not in the arena).
// Returns the bytes the placement left free (padded) for this group; *fallbacks: its placements that fell back to
// first fit.
extern "C" u32 sdk_l2_mix_load(const u32* numbers, u32 count, u32 spread, u32* where, u32* fallbacks)
    __asm__("sdk_l2_mix_load");
u32 sdk_l2_mix_load(const u32* numbers, u32 count, u32 spread, u32* where, u32* fallbacks) {
    ll::State& s = sdk_l2_state;
    const u32 padded = s.padded, fell = s.fallbacks;
    s.sync = 1;
    barrier();
    const bool skipped = s.busy != 0;
    if (!skipped) {
        {
            Masked m;
            for (u32 k = 0; k < ll::kSlots; ++k) s.wanted[k] = k < count ? numbers[k] : ll::kNone;
            s.generation = s.generation + 1;
            s.spread = spread;
            ll::release_all(s, table(), platform);
        }
        run(true);
        s.spread = 0;
    } else {
        ++s.count.skipped;
    }
    barrier();
    s.sync = 0;
    for (u32 p = 0; p < count; ++p) {
        const u32 i = ll::find(table(), numbers[p], 0);
        const bool there = i != ll::kNone && s.at[i] && !s.leaving[i];
        where[2 * p] = i == ll::kNone ? 2 : there ? 1 : skipped ? 4 : s.missed[i] ? 3 : 5;
        where[2 * p + 1] = there ? ((s.at[i] + (table().blob[i]->entries ? table().blob[i]->entry[0].offset : 0))
                                    & (ll::kWay - 1)) + 1 : 0;
    }
    *fallbacks = s.fallbacks - fell;
    return s.padded - padded;
}
#endif

/// @brief Reconcile live assignments with the selections seen by the hook.
void sdk_l2_tick() {
    if (opxy::platform::byte(kRole) != 0) return;   // the DSP board only
    u32 stock[ll::kSlots];
    for (u32 k = 0; k < ll::kSlots; ++k)
        stock[k] = k < 8 ? word(kEngines + 4 * k) : word(kRequested + 4 * ll::track_of(k));
    bool post;
    // A lingering blob (in use at its drain), or a held machine whose blocker went idle, gets a job every 16th tick.
    static u32 ticks;
    {
        Masked m;
        post = ll::reconcile(sdk_l2_state, table(), stock);
        if (!post && (++ticks & 15) == 0) post = ll::kick(sdk_l2_state, table(), platform);
    }
#ifdef OPXY_L2_DATA
    // The sends' selections the hook did not see (the loader's own, after reconcile), then the leaving regions.
    for (u32 track = 14; track < 16; ++track) {
        const u32 number = ll::data_late(sdk_l2_state, track);
        if (number != ll::kNone) data_select(track, number);
    }
    {
        Masked m;
        ll::data_release(sdk_l2_state, effect_alive, effect_built, flag(), cycles(), kSettle, file_alive);
    }
#endif
    if (post) post_job();
}

// A machine loaded from a file (loadable/loadable.cpp.in): its blob added to the live table (L2Loader.hpp
// add: ll::kAdded, else why not). On the board that plays, in bg_worker as the job runs, with a job posted when a slot
// selects it already; on the GUI board (a preloading build, for the benchmark's synchronous loads) never a job, as
// sdk_l2_request. In a build without the capability the module loader's call answers 0 (kit_absent).
u32 sdk_l2_add(const ll::Blob* blob, bool uses_pool, u32* entry) {
    const bool gui = opxy::platform::byte(kRole) != 0;
    bool post = false;
    if (entry) *entry = 0;
    // Outside the mask: a record of thousands of patches would hold the audio task's wake up.
    u32 result = ll::check(blob, table());
    if (result) return result;
    {
        Masked m;
        result = ll::enter(sdk_l2_state, live_of(), blob, &post, uses_pool, entry);
        if (gui) post = false;
        if (post && !sdk_l2_state.pending) {
            sdk_l2_state.pending = 1;
            ++sdk_l2_state.count.posts;
        } else {
            post = false;
        }
    }
    if (post) post_job();
    return result;
}
// Its removal (L2Loader.hpp remove), called again until it answers ll::kGone; only then may the memory behind its
// originals and its record go. A drain it starts gets a job.
u32 sdk_l2_remove(u32 number, u32 cls) {
    if (opxy::platform::byte(kRole) != 0) return ll::kBuiltIn;
    bool post = false;
    u32 result;
    {
        Masked m;
        if (sdk_l2_state.sync) return ll::kRemoving;
        result = ll::remove(sdk_l2_state, live_of(), number, cls, platform);
        if (result == ll::kRemoving && !sdk_l2_state.pending && !sdk_l2_state.busy) {
            sdk_l2_state.pending = 1;
            ++sdk_l2_state.count.posts;
            post = true;
        }
    }
    if (post) post_job();
    return result;
}
// Where a machine's code runs, for the module loader's status (LoadStatus.hpp writeStatus; 0, kit_absent's, is a build
// without the on-chip loader): 1 it has no blob, 2 from L2, 3 from RAM (no track selects it, or its load has not run
// yet), 4 from RAM because L2 had no room for it (its last miss, or held: what was in its way plays).
u32 sdk_l2_where(u32 entry, const ll::Blob* blob) {
    return ll::where(sdk_l2_state, table(), entry, blob);
}
const ll::Blob* sdk_l2_owner(u32 pc) { return live_started ? ll::owner(sdk_l2_state, live.table, pc) : nullptr; }
