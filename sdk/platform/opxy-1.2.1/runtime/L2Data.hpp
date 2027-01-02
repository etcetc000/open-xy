/// @file

// The l2_data capability (experimental; docs/cpu-capabilities.md#l2_data): machine data in the spare on-chip L2 that
// stock leaves unmapped, placed at run time. The planner for send buffers lives at the end of
// L2Loader.hpp (it lives in the loader's state), the device side L2Loader.cpp. Free of stock addresses so a host
// test drives it (tests/fixtures/l2_data.cpp).
//
// Code keeps 319 KiB, comprising the 63 KiB arena and the full 256 KiB wide page.
// Send buffers grow down from the top of the two cached data pages (banks 4-7).
// An optional 24 KiB Multi LFO reservation raises the buffer floor on the DSP board only.
//
// A send's buffer. The hook on stock's engine-change function (message thread, before stock stores the number, so
// before the audio task builds the effect) offers the send a region for the selected effect's declared bufferBytes:
// bookkeeping only, no copy, no zeroing (an effect buffer is never cleared by contract: docs/api.md Effect buffers).
// The effect's init (audio task) takes the region when one is offered to its send for its number (a lookup of a few
// words), else stock's per-send scratch as without the capability. An offer not yet taken may be placed again when
// the other send asks (largest first); a taken region never moves. When the send selects something else, the region
// leaves: it is freed only once stock's words show the effect neither requested nor current on that track (its fade
// is over) and a block boundary has passed since (no process call that read the old buffer is still running);
// selected again before that, it is taken back. The leaving region keeps only the other send out: stock builds the new
// effect in the send's one slot after the old object's fade, so the send's new region may overlap its own leaving ones
// (L2Loader.hpp data_place). An offer whose effect was built without it (stock's current word already its number,
// so its init ran before the offer: the tick's late offers) is not made, or is freed after a block boundary.
// Every decision runs with interrupts masked, in the hook or the background tick, never in the audio task.
//
// Cache. The data cache is 16 KB, 2-way, 32-byte lines: an address's set is its bits 5..12 (its place modulo
// 8 KB). A new region's start goes at the line phase modulo 8 KB farthest from the other send's regions' starts (two
// buffers: 4 KB apart), so their heads do not share sets; a region that does not fit so is placed at the highest free
// line instead (counted: fallbacks).
#pragma once

namespace opxy { namespace platform { namespace l2_loader { namespace data {

/// Local name for `unsigned` in L2 data.
typedef unsigned u32;

/// The data range's start, the code's end (tooling/l2_loader.py CODE_END).
const u32 kFloor = 0x08080000;
/// The l2_data pages' start, the wide page's end (tooling/l2_loader.py DATA_START).
const u32 kUpper = 0x08080000;
/// The spare L2's end (tooling/l2_loader.py DATA_END).
const u32 kTop = 0x08100000;
/// One data-cache way: a set is an address's bits 5..12.
const u32 kWay = 8192;
/// The two sends' offered regions and up to two leaving.
const u32 kRegions = 4;
/// The track of the benchmark's borrowed region (never a stock track).
const u32 kBench = 0xfe;

/// Select the @277371254363334374375262151276304134136230275173 policy for L2 data.
enum : u32 {
    kFree = 0, /**< Select free for L2 data. */
        kOffered = 1, /**< Select offered for L2 data. */
        kLeaving = 2, /**< Select leaving for L2 data. */
        kBorrowed = 3, /**< The GUI benchmark owns this region. */
        kFile = 4      /**< A file effect owns this region until its send object changes. */
};

// A region: its state, the send track (14, 15; kBench) and effect number it is for, where, how big; taken: the
// effect's init took it (it never moves again); seen/flag/since: a leaving region's release (see release).
/// Retained allocation and ownership history for one send.
struct Region {
    u32 state, /**< Current ownership and drain status. */
        track, /**< Stock track index for this operation. */
        number, /**< Effect number, or the owning method table for a file effect. */
        base, /**< Origin for relative addressing. */
        bytes, /**< Size of the payload in bytes. */
        taken, /**< Space reserved by the current selection. */
        seen, /**< Most recent selection observed by the loader. */
        flag, /**< Audio block flag observed during retirement. */
        since; /**< Start of the current wait for the audio task. */
};

// The generated table (tooling/native.py l2_data_unit): each linked effect that declares bufferBytes, by its number
// (its `<prefix>_fx_id` symbol's address; weak, 0 when the effect is not linked).
/// Send that requested external delay storage.
struct Effect {
    const void* id; /**< Absolute effect-number symbol supplied by the linker. */
    u32 bytes; /**< Size of the payload in bytes. */
};
/// Linker-supplied table of send buffer requests.
struct Effects {
    u32 count; /**< Number of elements accounted for by this operation. */
    const Effect* effect; /**< Beginning of the linked send table. */
};

// Diagnostics. offers: hook/tick requests for a send; placed: regions placed; misses: an effect's buffer that did not
// fit (it uses stock's scratch); full: no free region record; no_buffer: a selection without a declared buffer;
// refused: requests while the spare L2 is refused on this board; taken: inits that took a region; scratch: send inits
// that found none; released, readopted: leaving regions freed, taken back; fallbacks: placements that lost the cache
// phase; lowest: the lowest address any region took (0: none yet); built: selections already the send's object (no
// offer); orphaned: offers freed untaken because their effect was built without them; displaced: an earlier offer no
// init had taken that lost its place when a larger one was placed with it (its effect will use scratch).
/// Cumulative diagnostic observations. Read deltas between runs.
struct Counters { u32 offers, /**< Cumulative offers since the last statistics reset. */
    placed, /**< Cumulative placed since the last statistics reset. */
    misses, /**< Selections served from DDR because no resident copy was available. */
    full, /**< Cumulative full since the last statistics reset. */
    no_buffer, /**< Cumulative no buffer since the last statistics reset. */
    refused, /**< Cumulative refused since the last statistics reset. */
    taken, /**< Space reserved by the current selection. */
    scratch, /**< Cumulative scratch since the last statistics reset. */
    released, /**< Cumulative released since the last statistics reset. */
    readopted, /**< Still-live copies restored without another copy or flush. */
    fallbacks, /**< Cumulative fallbacks since the last statistics reset. */
                  lowest, /**< Cumulative lowest since the last statistics reset. */
                      built, /**< Cumulative built since the last statistics reset. */
                      orphaned, /**< Cumulative orphaned since the last statistics reset. */
                      displaced; /**< Cumulative displaced since the last statistics reset. */
                  };

// ready: 0 not checked yet, 1 usable on this board, 2 refused (L2Loader.cpp data_check: banks 4-7 and the wide range).
// asked[k]: the number last offered for send k (track 14 + k), so the tick offers a selection the hook missed once.
/// Ready: 0 not checked yet, 1 usable on this board, 2 refused (L2Loader.cpp data_check: banks 4-7 and the
///     wide range).
struct Data {
    /// The producer has completed its update.
    u32 ready;
    /// Fixed storage for region in L2 data.
    Region region[kRegions];
    /// Fixed storage for asked in L2 data.
    u32 asked[2];
    /// Number of elements accounted for by this operation.
    Counters count;
#ifdef OPXY_MULTI_LFO_FAST
    /// Only set once, on the audio board before the first offer.
    bool lfo_reserved;
#endif
};

#ifdef OPXY_MULTI_LFO_FAST
const u32 kLfoBytes = 24 * 1024;
/// Reserve the low end of the data pages without consuming an effect record.
inline bool reserve_lfo(Data& d) {
    if (d.ready != 1 || d.lfo_reserved) return false;
    for (u32 i = 0; i < kRegions; ++i)
        if (d.region[i].state != kFree) return false;
    d.lfo_reserved = true;
    return true;
}
inline u32 buffer_floor(const Data& d) { return kFloor + (d.lfo_reserved ? kLfoBytes : 0); }
#endif

}}}}
