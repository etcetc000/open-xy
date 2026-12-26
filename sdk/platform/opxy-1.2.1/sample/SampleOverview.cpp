/// @file

// Stock OS 1.2.1 sample overview for a sample engine's own screen. The screen
// shell asks for the selected track's region-0 sample before each of its frames
// (ScreenDrawing.hpp), and copies one when it is ready, without touching PCM.
// Only the file worker reads PCM, borrowing it from the stock manager as the sample
// cache does: long samples never stall a frame, and each pass asks the manager
// again, so a sample replaced under the same name is read again. Stock PCM is only
// read. Derived from the overview in #83 (etcetc000).
#include "SampleOverview.hpp"
#include "Barrier.hpp"
#include "Stock.hpp"
#include "StockSample.hpp"

extern "C" {
opxy::u32 sdk_sample_cache_stock_hash(const char*) __asm__("sdk_sample_cache_stock_hash");
/// @brief Hold the source sample while background analysis is running.
/// @return Pointer into the storage used for waveform overview rendering.
const void* sdk_sample_cache_sample_acquire(opxy::u32) __asm__("sdk_sample_cache_sample_acquire");
/// @brief Return the worker's reference to the stock sample manager.
void sdk_sample_cache_sample_release(opxy::u32) __asm__("sdk_sample_cache_sample_release");
}

namespace {
/// Local name for `__INT16_TYPE__` in waveform overview rendering.
using opxy::i16;
/// Local name for `__UINT32_TYPE__` in waveform overview rendering.
using opxy::u32;
using namespace opxy::platform;
/// Number of intervals in the reduced waveform.
using opxy::draw::overview_bins;

// A track record's region paths (SampleCache.cpp): 128 bytes each, at most 95 characters.
const u32 kRegionPaths = 0x396c, /**< Profile layout value for region paths in waveform overview rendering. */
    kPathBytes = 96; /**< Fixed buffer size in bytes, including termination where required. */
/// Profile constant for tracks overviewed in waveform overview rendering.
const u32 kTracksOverviewed = 8;

// One track's overview. The GUI writes wanted; the worker writes the rest,
// odd sequence while it does, and the GUI copies with one sequence check.
/// One track's overview.
struct Entry {
    volatile u32 wanted, /**< Shared wanted read at the point of use by waveform overview rendering. */
        sequence, /**< Wrapping counter used to distinguish successive publications. */
        key, /**< Key associated with this event. */
        generation, /**< Changes when the source is replaced so stale work can be discarded. */
        frames, /**< Frame count independent of channel count. */
        rate, /**< Source frames per second. */
        channels; /**< Interleaved channel count. */
    volatile i16 low[overview_bins], /**< Upper or lower boundary of the represented range. */
        high[overview_bins]; /**< Upper or lower boundary of the represented range. */
    /// Worker only: what was read, cleared before stock frees it.
    const void* owner;
    /// Storage for the current payload.
    const void* data;
};
/// Contiguous items in registration order.
Entry entries[kTracksOverviewed];

/// Waveform summary used by the display.
opxy::draw::SampleOverview overview;
/// The key the GUI's copy is of.
u32 shown_key;

/// @brief Establish the initial state for waveform overview rendering.
void clear() {
    overview.generation = overview.assigned = overview.loaded = 0;
    overview.frames = overview.rate = overview.channels = 0;
    overview.begin = overview.end = overview.reverse = 0;
    for (u32 i = 0; i < overview_bins; ++i) overview.low[i] = overview.high[i] = 0;
    overview.gain = opxy::draw::gain_unavailable;
    shown_key = 0;
}

/// @brief The published overview into the GUI's copy; false when none is ready for key.
/// @param entry Live entry used by waveform overview rendering.
/// @param key Key associated with the event.
/// @return Whether the copy check succeeded.
bool copy(Entry& entry, u32 key) {
    const u32 sequence = entry.sequence;
    if ((sequence & 1) || entry.key != key || !entry.frames) return false;
    barrier();
    if (shown_key == key && overview.generation == entry.generation) {
        barrier();
        return entry.sequence == sequence;
    }
    overview.frames = entry.frames;
    overview.rate = entry.rate;
    overview.channels = entry.channels;
    overview.generation = entry.generation;
    for (u32 i = 0; i < overview_bins; ++i) {
        overview.low[i] = entry.low[i];
        overview.high[i] = entry.high[i];
    }
    barrier();
    return entry.sequence == sequence && entry.key == key;
}

/// @brief Withdraw the current record for waveform overview rendering.
/// @param entry Live entry used by waveform overview rendering.
void withdraw(Entry& entry) {
    ++entry.sequence;
    barrier();
    entry.owner = nullptr;
    entry.data = nullptr;
    entry.key = 0;
    entry.frames = 0;
    barrier();
    ++entry.sequence;
}

/// @brief Cursor used for the next transfer.
/// @param entry Live entry used by waveform overview rendering.
/// @param key Key associated with the event.
/// @param object Borrowed object supplied by the current stock callback.
/// @param view Read-only sample view borrowed for this call.
void read(Entry& entry, u32 key, const void* object, const opxy::SampleView& view) {
    ++entry.sequence;
    barrier();
    // Frames per bin, whole and the remainder over 96, so no product leaves 32 bits.
    const u32 each = view.frames / overview_bins, over = view.frames % overview_bins;
    for (u32 bin = 0; bin < overview_bins; ++bin) {
        const u32 first = each * bin + over * bin / overview_bins;
        u32 stop = each * (bin + 1) + over * (bin + 1) / overview_bins;
        if (stop <= first) stop = first + 1;
        i16 low = 32767, high = -32768;
        for (u32 frame = first; frame < stop && frame < view.frames; ++frame)
            for (u32 channel = 0; channel < view.channels; ++channel) {
                const i16 value = view.data[frame * view.channels + channel];
                if (value < low) low = value;
                if (value > high) high = value;
            }
        if (low > high) low = high = 0;
        entry.low[bin] = low;
        entry.high[bin] = high;
    }
    entry.frames = view.frames;
    entry.rate = view.rate;
    entry.channels = view.channels;
    entry.owner = object;
    entry.data = view.data;
    entry.key = key;
    if (!++entry.generation) ++entry.generation;
    barrier();
    ++entry.sequence;
}
}

/// @brief Resolve opxy sample overview for waveform overview rendering.
/// @return Pointer into the storage used for waveform overview rendering.
extern "C" const opxy::draw::SampleOverview* opxy_sample_overview() { return &overview; }

/// @brief Publish waveform and playback bounds for the visible sample.
/// @param track Zero-based stock track index.
void sdk_sample_overview_update(u32 track) {
    if (track >= kTracksOverviewed) { clear(); return; }
    const unsigned char* record = stock<const unsigned char*(u32)>(OPXY_STOCK(8d587708))(track);
    const char* path = record ? reinterpret_cast<const char*>(record + kRegionPaths) : nullptr;
    u32 length = 0;
    while (path && length < kPathBytes && path[length]) ++length;
    const u32 key = length && length < kPathBytes ? sdk_sample_cache_stock_hash(path) : 0;
    Entry& entry = entries[track];
    // A display can open with the worker idle and the sample already cached: wake
    // it once for each new request. It looks again after every pass of its own.
    const bool asked = entry.wanted != key;
    entry.wanted = key;
    barrier();
    if (!key) { clear(); return; }
    if (asked) sdk_sample_overview_wake();
    if (!copy(entry, key)) {
        clear();
    } else {
        shown_key = key;
        overview.loaded = 1;
    }
    overview.assigned = 1;
    overview.gain = opxy::draw::gain_unavailable;
    // The outer markers as the engine plays them, and the gain, from the region's record.
    if (const void* region = pad_region(track, 0)) {
        if (static_cast<opxy::i32>(pad_word(region, pad_record::kFrames)) > 0) {
            const opxy::SampleRegion outer = sample_gui_region(region);
            overview.begin = outer.begin;
            overview.end = outer.end;
            overview.reverse = outer.reverse;
            // The sampler page's Shift + encoder 4 steps this signed byte, -30..+20.
            overview.gain = static_cast<signed char>(pad_byte(region, pad_record::kLevel));
            if (overview.frames) {
                if (overview.begin > overview.frames) overview.begin = overview.frames;
                if (overview.end > overview.frames) overview.end = overview.frames;
            }
        }
    }
}

/// @brief Compute waveform bins before the display requests them.
void sdk_sample_overview_prepare() {
    for (u32 track = 0; track < kTracksOverviewed; ++track) {
        Entry& entry = entries[track];
        const u32 key = entry.wanted;
        if (!key) continue;
        const void* object = sdk_sample_cache_sample_acquire(key);
        if (!object) {
            // Gone or still loading: what was read is no longer the sample.
            if (entry.owner) withdraw(entry);
            continue;
        }
        const opxy::SampleView view = stock_sample_view(object);
        if (view.data && view.frames) {
            const bool same = entry.key == key && entry.owner == object && entry.data == view.data &&
                              entry.frames == view.frames && entry.rate == view.rate && entry.channels == view.channels;
            if (!same) read(entry, key, object, view);
        } else if (entry.owner) {
            withdraw(entry);
        }
        sdk_sample_cache_sample_release(key);
    }
}

/// @brief Release cached waveform data for a retired source.
/// @param object Borrowed object supplied by the current stock callback.
void sdk_sample_overview_release(const void* object) {
    if (!object) return;
    for (u32 track = 0; track < kTracksOverviewed; ++track)
        if (entries[track].owner == object) withdraw(entries[track]);
}
