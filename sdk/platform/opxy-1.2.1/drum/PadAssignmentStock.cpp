/// @file

// Stock OS 1.2.1 side of sample assignment for owned pads: the header worker's
// frame-count hook, the region initializer hooks of file loads and completed
// recordings, and the retry decision. Stock calls the three hooks with the
// ordinary C ABI (each replaces a CALL to the function it forwards to); the
// retry stubs and the owned initializer call are in pad_assignment.s.
#include "SampleMachines.hpp"
#include "StockSample.hpp"
#include "Stock.hpp"
#include "Barrier.hpp"

extern "C" {
/// @brief The hooked stock key lookup: canonical pad for an owned drum page, else stock's.
/// @return Key selected for this operation.
opxy::u32 extensions_sample_key(opxy::u32, opxy::u32) __asm__("extensions_sample_key");
/// @brief Deliver the proposed sample before stock commits its region.
/// @param track Zero-based stock track index.
/// @param frames Frame count, independent of channel count.
/// @param rate Source frames per second.
/// @param path Storage path valid for this operation.
/// @param previous Snapshot retained from the preceding update.
/// @param recorded Enable the recorded path for this call.
/// @return Whether the assigned engine handles settings for individual pads.
opxy::u32 sdk_sample_assignment(opxy::u32, opxy::u32, opxy::u32, const opxy::u32*, opxy::u32, bool)
    __asm__("sdk_sample_assignment");
/// @brief Check whether the registered engine owns assignment handling.
/// @return Result of initializing the destination region for the active engine.
opxy::u32 sdk_sample_assign_owned(opxy::u32, opxy::u32, opxy::u32, opxy::u32, opxy::u32, opxy::u32)
    __asm__("sdk_sample_assign_owned");
/// @brief Read the loaded length in source frames.
/// @return Length of the assigned audio in sample frames.
opxy::u32 sdk_sample_assignment_frames(opxy::u32) __asm__("sdk_sample_assignment_frames");
/// @brief Deliver the proposed sample before stock commits its region.
/// @return Result of initializing the destination region for the active engine.
opxy::u32 sdk_sample_assign_region(opxy::u32, opxy::u32, opxy::u32, opxy::u32, opxy::u32, opxy::u32, opxy::u32)
    __asm__("sdk_sample_assign_region");
/// @brief Bind a newly recorded source to the selected region.
/// @return Result of initializing the destination region for the active engine.
opxy::u32 sdk_sample_record_region(opxy::u32, opxy::u32, opxy::u32, opxy::u32, opxy::u32, opxy::u32, opxy::u32)
    __asm__("sdk_sample_record_region");
/// @brief Request another preparation attempt for a previously unavailable sample.
/// @return Original equality flag, cleared when assignment must run again.
opxy::u32 sdk_sample_retry(opxy::u32, opxy::u32) __asm__("sdk_sample_retry");
}

namespace {
/// Local name for `__UINT32_TYPE__` in assigning samples to drum keys.
using opxy::u32;
using namespace opxy::platform;
/// Header worker job: +0 raw key, +4 track, +12 generation.
const u32 kJob = 0x0801f440;
/// Stock address for active generation in this firmware profile.
const u32 kActiveGeneration = 0x0801f44c;
/// Stock address for pending generation in this firmware profile.
const u32 kPendingGeneration = 0x0801f2e8;
/// The worker's own path, never the browser's pending choice.
const u32 kActivePath = 0x0801f424;
/// Stock address for worker busy in this firmware profile.
const u32 kWorkerBusy = 0x0801f404;         // byte
/// (track, key, ...) initializes a new pad region.
OPXY_STOCK_AT(kInitializeRegion, 8d589b8c);
/// The recorder's rate; assumed without verified header metadata.
const u32 kStockRate = 44100;
/// @brief Check the owned condition for assigning samples to drum keys.
/// @param track Zero-based stock track index.
/// @return True when `track < kTracks && pad_settings(track_engine(track))`.
bool owned(u32 track) { return track < kTracks && pad_settings(track_engine(track)); }

// The header worker's metadata for the job it just read, consumed once by the
// region initializer of the same job. valid is published last. Pad settings
// are read at commit time so edits made during loading are not lost.
/// The header worker's metadata for the job it just read, consumed once by the region initializer of the
///     same job.
struct Hint {
    u32 valid, /**< The associated data passed its availability checks. */
        rate, /**< Source frames per second. */
        track, /**< Stock track index for this operation. */
        key, /**< Key associated with this event. */
        generation, /**< Changes when the source is replaced so stale work can be discarded. */
        frames; /**< Frame count independent of channel count. */
};
/// Shared hint read at the point of use by assigning samples to drum keys.
volatile Hint hint;

/// @brief Prepare stock-owned fields before binding the machine.
/// @param track Zero-based stock track index.
/// @param key Key associated with the event.
/// @param third,fourth,fifth Additional field in the stock calling convention.
/// @param frames Frame count, independent of channel count.
/// @param last Endpoint of the selected range.
/// @return Initialize stock in the representation used by assigning samples to drum keys.
u32 initialize_stock(u32 track, u32 key, u32 third, u32 fourth, u32 fifth, u32 frames, u32 last) {
    return stock<u32(u32, u32, u32, u32, u32, u32, u32)>(kInitializeRegion)(track, key, third, fourth, fifth, frames, last);
}

/// @brief Initializes an owned pad's region with the settings the machine chooses.
/// @param track Zero-based stock track index.
/// @param key Key associated with the event.
/// @param frames Frame count, independent of channel count.
/// @param last Endpoint of the selected range.
/// @param rate Source frames per second.
/// @param path Storage path valid for this operation.
/// @param recorded Enable the recorded path for this call.
/// @return Assign owned in the representation used by assigning samples to drum keys.
u32 assign_owned(u32 track, u32 key, u32 frames, u32 last, u32 rate, const u32* path, bool recorded) {
    void* raw = pad_region(track, key);
    const SampleReplacement previous = sample_replacement(raw);
    const u32 settings = sdk_sample_assignment(track, frames, rate, path, previous.settings, recorded);
    // Stock normalizes its lookup key but stores the input key. Keep the raw
    // note for lookup; the owned fade hook supplies the canonical stored key.
    // Passing the canonical key into stock would apply the octave twice.
    const u32 result = sdk_sample_assign_owned(track, key, settings, frames, last, extensions_sample_key(track, key));
    // No publisher runs inside the stock initializer. Restore saved controls
    // before returning to the stock caller and subsequent GUI publication.
    sample_restore_replacement(raw, previous);
    return result;
}
}

// 8c0a22fe: the header worker holds this reader until its completion is
// queued. Keep stock's full frame count; the rate is another constant-time getter.
/// @brief 8c0a22fe: the header worker holds this reader until its completion is queued.
/// @param reader Bounded source for the encoded payload.
/// @return Length of the assigned audio in sample frames.
u32 sdk_sample_assignment_frames(u32 reader) {
    const u32 frames = stock<u32(u32)>(OPXY_STOCK(8d4fd436))(reader);
    hint.valid = 0;
    barrier();
    const u32 track = word(kJob + 4), key = word(kJob), generation = word(kJob + 12);
    if (!owned(track)) return frames;
    hint.rate = stock<u32(u32)>(OPXY_STOCK(8d4fd41c))(reader);
    hint.track = track;
    hint.key = key;
    hint.generation = generation;
    hint.frames = frames;
    barrier();
    hint.valid = 1;
    return frames;
}

// 8c0a23f4: stock initializes a new region for a loaded file. For an owned
// pad, let the machine combine saved settings with metadata from this exact
// job. Stock has replaced the path but not yet reset pad metadata.
/// @brief 8c0a23f4: stock initializes a new region for a loaded file.
/// @param track Zero-based stock track index.
/// @param key Key associated with the event.
/// @param third,fourth,fifth Additional field in the stock calling convention.
/// @param frames Frame count, independent of channel count.
/// @param last Endpoint of the selected range.
/// @return Result of initializing the destination region for the active engine.
u32 sdk_sample_assign_region(u32 track, u32 key, u32 third, u32 fourth, u32 fifth, u32 frames, u32 last) {
    if (!owned(track)) return initialize_stock(track, key, third, fourth, fifth, frames, last);
    u32 rate = kStockRate;
    const u32* path = nullptr;
    if (hint.valid == 1) {
        barrier();
        hint.valid = 0;
        if (hint.track == track && hint.key == key && hint.frames == frames &&
            word(kActiveGeneration) == hint.generation && word(kPendingGeneration) == hint.generation) {
            rate = hint.rate;
            path = reinterpret_cast<const u32*>(kActivePath);
        }
    }
    return assign_owned(track, key, frames, last, rate, path, false);
}

// 8c0a4440: the recorder initializes the region of its completed file at the
// raw target key. It records at 44.1 kHz and has no header job, so the
// worker's hint is neither used nor consumed, even if key and frames match.
/// @brief 8c0a4440: the recorder initializes the region of its completed file at the raw target key.
/// @param track Zero-based stock track index.
/// @param key Key associated with the event.
/// @param third,fourth,fifth Additional field in the stock calling convention.
/// @param frames Frame count, independent of channel count.
/// @param last Endpoint of the selected range.
/// @return Result of initializing the destination region for the active engine.
u32 sdk_sample_record_region(u32 track, u32 key, u32 third, u32 fourth, u32 fifth, u32 frames, u32 last) {
    if (!owned(track)) return initialize_stock(track, key, third, fourth, fifth, frames, last);
    return assign_owned(track, key, frames, last, kStockRate, nullptr, true);
}

// Retry stubs: stock's path-equality result, cleared when an owned pad on the
// selected track may retry. Active: the active and pending generations differ.
// Pending: the worker is idle.
/// @brief Retry stubs: stock's path-equality result, cleared when an owned pad on the selected track may
///     retry.
/// @param equal Compare the fields required for reuse under this profile.
/// @param pending Work submitted but not yet consumed.
/// @return Original equality flag, cleared when assignment must run again.
u32 sdk_sample_retry(u32 equal, u32 pending) {
    if (!equal) return 0;
    if (pending ? byte(kWorkerBusy) != 0 : word(kActiveGeneration) == word(kPendingGeneration)) return equal;
    return owned(byte(kSelectedTrack)) ? 0 : equal;
}
