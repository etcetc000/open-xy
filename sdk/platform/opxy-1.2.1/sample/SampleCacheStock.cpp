/// @file

// Stock OS 1.2.1 side of the sample-analysis cache: hooks, and the stock
// functions the cache uses. Most hooks replace a CALL to the stock function they
// forward to, so stock calls them with the ordinary C ABI; the two load hooks
// arrive through sample_cache_hooks.s. The firmware profile authenticates every
// site. Device-only: the host test fixture supplies its own doubles.
#include "SampleCache.hpp"
#include "SampleMachines.hpp"
#include "../runtime/Barrier.hpp"
#include "SampleRefresh.hpp"
#include "SampleOverview.hpp"
#include "Stock.hpp"

extern "C" {
/// Advance a pending update for the selected pad.
void sdk_refresh_idle() __asm__("sdk_refresh_idle");
/// @brief Read progress for a validated pad.
/// @return Stock sample key or zero.
opxy::u32 sdk_refresh_read(const void*, opxy::u32, opxy::DrumPanel*) __asm__("sdk_refresh_read");
/// Queue one step with the displayed settings.
void sdk_refresh_submit(opxy::u32, opxy::u32, const opxy::SampleRefresh*) __asm__("sdk_refresh_submit");
/// @brief Read the digest of the last published set of assignments.
/// @return Previous checksum, adjusted to force a refresh when the assigned keys change.
opxy::u32 sdk_sample_cache_old_sum(opxy::u32) __asm__("sdk_sample_cache_old_sum");
opxy::u32 sdk_sample_cache_message_priority(const unsigned char*) __asm__("sdk_sample_cache_message_priority");
/// @brief Reserve space for analysis within the shared memory limit.
/// @return Pointer into the storage used for sample assignment and analysis.
void* sdk_sample_cache_alloc(opxy::u32) __asm__("sdk_sample_cache_alloc");
void sdk_sample_cache_free(void*) __asm__("sdk_sample_cache_free");
opxy::u32 sdk_sample_cache_stock_hash(const char*) __asm__("sdk_sample_cache_stock_hash");
void sdk_sample_cache_keys_lock() __asm__("sdk_sample_cache_keys_lock");
void sdk_sample_cache_keys_unlock() __asm__("sdk_sample_cache_keys_unlock");
/// @brief Hold the source sample while background analysis is running.
/// @return Pointer into the storage used for sample assignment and analysis.
const void* sdk_sample_cache_sample_acquire(opxy::u32) __asm__("sdk_sample_cache_sample_acquire");
/// @brief Return the worker's reference to the stock sample manager.
void sdk_sample_cache_sample_release(opxy::u32) __asm__("sdk_sample_cache_sample_release");
opxy::u32 sdk_sample_cache_destroy(void*) __asm__("sdk_sample_cache_destroy");
/// @brief Collect a sample reference for the next analysis pass.
/// @return Stock enqueue result with the assigned key priority applied.
opxy::u32 sdk_sample_cache_gui_add(opxy::u32, opxy::u32, opxy::u32, opxy::u32) __asm__("sdk_sample_cache_gui_add");
/// @brief Collect a sample reference for the next analysis pass.
/// @return Stock enqueue result with the assigned key priority applied.
opxy::u32 sdk_sample_cache_audio_add(opxy::u32, opxy::u32, opxy::u32, opxy::u32) __asm__("sdk_sample_cache_audio_add");
/// @brief Clear outstanding assignment intent for the next collection pass.
/// @return Original cache operation status.
opxy::u32 sdk_sample_cache_reset(opxy::u32) __asm__("sdk_sample_cache_reset");
/// @brief Advance queued analysis within the worker budget.
/// @return Original cache operation status.
opxy::u32 sdk_sample_cache_worker(opxy::u32) __asm__("sdk_sample_cache_worker");
opxy::u32 sdk_sample_cache_send() __asm__("sdk_sample_cache_send");
}

namespace {
/// Local name for `__INT32_TYPE__` in sample assignment and analysis.
using opxy::i32;
/// Local name for `__UINT32_TYPE__` in sample assignment and analysis.
using opxy::u32;
/// @brief Resolve stock for sample assignment and analysis.
/// @param address Profile-specific location of the target.
/// @return Pointer into the storage used for sample assignment and analysis.
using opxy::platform::stock;
using opxy::platform::word;
/// Stock heap: mutex, then pool.
const u32 kHeap = 0x08036aa4;
/// Stock sample cache manager pointer.
OPXY_STOCK_AT(kSampleManager, 84048894);
/// Desired-list send state: +12 sent sum, +16 current sum.
OPXY_STOCK_AT(kSendState, 84297630);
/// The gather's previous path sum.
OPXY_STOCK_AT(kOldSum, 840393d0);
/// Gather's pending track list (SampleCache.cpp PendingTrack).
OPXY_STOCK_AT(kPendingTracks, 8429d1ac);
/// Stock address for pending count in this firmware profile.
OPXY_STOCK_AT(kPendingCount, 8429d5ac);
/// @brief Check the analysis ready condition for sample assignment and analysis.
/// @return True when `opxy::platform::any_sample_analysis()`.
bool analysis_ready() { return opxy::platform::any_sample_analysis(); }
}

// Gather completion (8d4daf7e): the stock track array is stable while its busy
// flag is set. Ownership-only changes must also enter stock desired-list
// rebuilding. Stock auditions replace the current region while its browser is
// open, so this GUI-role capture publishes an empty request set then; the
// stock leave callback marks the desired list dirty, so closing republishes
// the final assignment even when the path sum is unchanged. Existing ready
// cache stays valid.
/// @brief Gather completion (8d4daf7e): the stock track array is stable while its busy flag is set.
/// @param new_sum Digest of the corresponding set of assigned keys.
/// @return Previous checksum, adjusted to force a refresh when the assigned keys change.
u32 sdk_sample_cache_old_sum(u32 new_sum) {
    const u32 old_sum = word(kOldSum);
    if (!analysis_ready()) return old_sum;
    const bool browsing = word(opxy::platform::kScreen) == opxy::platform::kSampleBrowserScreen;
    return sdk_sample_cache_snapshot_keys(new_sum, old_sum, browsing ? nullptr : opxy::platform::at<const void>(kPendingTracks),
                                          browsing ? 0 : word(kPendingCount));
}
// Cache message construction (8d4da57c) loads the priority byte at +100 of the
// message whose key is at +96. Only this IPC copy carries the assigned marker.
/// @brief Cache message construction (8d4da57c) loads the priority byte at +100 of the message whose key is
///     at +96.
/// @param message Byte range for message.
/// @return Value of `priority` on completion.
u32 sdk_sample_cache_message_priority(const unsigned char* message) {
    const u32 priority = message[100];
    if (!analysis_ready()) return priority;
    return sdk_sample_cache_tag_priority(*reinterpret_cast<const u32*>(message + 96), priority);
}

/// @brief 8d4d03fc's lock, allocate and unlock on the stock heap, returning null on exhaustion instead of
///     calling its fatal error reporter.
/// @param bytes Extent in bytes.
/// @return Pointer into the storage used for sample assignment and analysis.
void* sdk_sample_cache_alloc(u32 bytes) {
    stock<void(u32, i32)>(OPXY_STOCK(8c03e6f4))(word(kHeap), -1);
    void* const block = stock<void*(u32, u32)>(OPXY_STOCK(8c048788))(word(kHeap + 4), bytes);
    stock<void(u32, u32, u32, u32)>(OPXY_STOCK(8c03e9c8))(word(kHeap), 0, 0, 0);
    return block;
}
/// @brief Release the allocator block used by a retired analysis.
void sdk_sample_cache_free(void* block) { stock<void(void*)>(OPXY_STOCK(8d4d2910))(block); }
/// @brief Compute the cache key using the stock path mapping.
/// @param path Storage path valid for this operation.
/// @return Value of `stock<u32(const char*)>(0x8d4e813a)(path)` on completion.
u32 sdk_sample_cache_stock_hash(const char* path) { return stock<u32(const char*)>(OPXY_STOCK(8d4e813a))(path); }
/// @brief Serialize access to the active preparation priorities.
void sdk_sample_cache_keys_lock() { stock<void(u32)>(OPXY_STOCK(8d5be032))(word(kSampleManager)); }
/// @brief Serialize access to the active preparation priorities.
void sdk_sample_cache_keys_unlock() { stock<void(u32)>(OPXY_STOCK(8d5be060))(word(kSampleManager)); }
/// @brief Hold the source sample while background analysis is running.
/// @param key Key associated with the event.
/// @return Pointer into the storage used for sample assignment and analysis.
const void* sdk_sample_cache_sample_acquire(u32 key) {
    return stock<const void*(u32, u32)>(OPXY_STOCK(8d509d70))(word(kSampleManager), key);
}
/// @brief Return the worker's reference to the stock sample manager.
/// @param key Key associated with the event.
void sdk_sample_cache_sample_release(u32 key) { stock<void(u32, u32)>(OPXY_STOCK(8d509df8))(word(kSampleManager), key); }

namespace {
/// Single active drum-page update.
opxy::platform::RefreshJob refresh_job;
/// GUI-only copy of the last request. No borrowed address survives the paint.
struct VisibleRequest {
    u32 selection; ///< Generation when the request was made.
    u32 key; ///< Stock sample key.
    u32 engine; ///< Selected machine number.
    u32 pad; ///< Track and pad index of the last paint.
    u32 remaining; ///< Idle frames left to service this request.
    opxy::SampleRefresh request; ///< Parameters from the latest paint.
};
/// Most recent request from the drum page.
VisibleRequest visible_request;
/// Identity of the selected sample on the GUI.
opxy::platform::RefreshSelection painted;
/// @brief Check the active project before using deferred GUI state.
/// @return Stock project buffer or zero during a load.
u32 refresh_project() {
    if (opxy::platform::word(OPXY_STOCK(840a0528))) return 0;
    return stock<u32()>(OPXY_STOCK(8d584210))();
}
/// Stock instrument controller.
OPXY_STOCK_AT(kRefreshController, 8400dff8);
/// Execute one bounded step on the stock file queue.
void run_refresh(u32) {
    auto& job = refresh_job;
    if (!job.busy) return;
    opxy::platform::barrier();
    if (!job.accept(refresh_project())) return;
    const u32 key = job.key;
    const void* object = sdk_sample_cache_sample_acquire(key);
    const auto* machine = sdk_sample_machine(job.engine);
    const auto* analysis = object ? sdk_sample_cache_find(object, job.engine) : nullptr;
    u32 result = object && sdk_sample_cache_failed(object, job.engine) ? 101 : 0;
    if (analysis && machine && machine->refresh)
        result = machine->refresh(analysis, &job.request, job.restart || object != job.owner);
    job.complete(analysis || result == 101 ? object : nullptr, result, !analysis && result == 101);
    if (object) sdk_sample_cache_sample_release(key);
}
}
/// @brief Resolve only records in the selected track's 24-pad array.
/// @param raw Stock region being painted.
/// @param engine Current machine number.
/// @param panel GUI status destination.
/// @return Stock sample key or zero if the region has no usable path.
u32 sdk_refresh_read(const void* raw, u32 engine, opxy::DrumPanel* panel) {
    const u32 track = opxy::platform::selected_track();
    if (track >= 8) return 0;
    const auto* record = stock<const unsigned char*(u32)>(OPXY_STOCK(8d587708))(track);
    if (!record) return 0;
    for (u32 i = 0; i < 24; ++i) {
        if (record + 0x394c + i * 128 != raw) continue;
        const char* path = reinterpret_cast<const char*>(record + 0x396c + i * 128);
        u32 n = 0;
        while (n < 96 && path[n]) ++n;
        if (!n || n == 96) break;
        const u32 key = sdk_sample_cache_stock_hash(path);
        // GUI only. Store numeric identity, never a borrowed region pointer.
        const u32 project = refresh_project();
        painted.select(project, key, track * 24 + i, engine);
        if (!project) return 0;
        panel->selection = painted.generation;
        refresh_job.read(key, engine, *panel);
        return key;
    }
    return 0;
}
/// @brief Wake the file queue once when an analysis update is due.
/// @param key Stock sample key.
/// @param engine Current machine number.
/// @param request Parameters from the visible drum page.
void sdk_refresh_submit(u32 key, u32 engine, const opxy::SampleRefresh* request) {
    if (!painted.current(refresh_project(), painted.generation)) return;
    visible_request = VisibleRequest{painted.generation, key, engine, painted.pad, request->values[0] ? 3600u : 0u, *request};
    if (refresh_job.submit(key, engine, *request, painted.project))
        stock<void(u32, u32, void (*)(u32), u32)>(OPXY_STOCK(8d4dd728))(0, 0, &run_refresh, 0);
}

/// Continue an update between stock paints. Stop on navigation or after 3600 idle frames.
void sdk_refresh_idle() {
    using namespace opxy::platform;
    auto& v = visible_request;
    if (!v.remaining) return;
    --v.remaining;
    const u32 track = selected_track();
    if (!painted.current(refresh_project(), v.selection) ||
        track >= 8 || track != v.pad / 24 || track_engine(track) != v.engine ||
        !byte(0x08023c48) || word(0x080238bc) != 0) {
        v.remaining = 0;
        return;
    }
    const auto* controller = stock<const u32*()>(OPXY_STOCK(8c0944b0))();
    if (!controller || *controller != kRefreshController) {
        v.remaining = 0;
        return;
    }
    const void* raw = pad_region(track, drum_edit_key(track));
    opxy::DrumPanel state{};
    if (!raw || sdk_refresh_read(raw, v.engine, &state) != v.key || painted.pad != v.pad || painted.generation != v.selection) {
        v.remaining = 0;
        return;
    }
    if (refresh_job.busy) return;
    if (!refresh_job.submit(v.key, v.engine, v.request, painted.project)) {
        if (refresh_job.finished()) v.remaining = 0;
        return;
    }
    stock<void(u32, u32, void (*)(u32), u32)>(OPXY_STOCK(8d4dd728))(0, 0, &run_refresh, 0);
}

// 8d50bc58: eviction found no remaining references. Release the analysis
// before stock destroys the PCM.
/// @brief 8d50bc58: eviction found no remaining references.
/// @param object Borrowed object supplied by the current stock callback.
/// @return Value of `stock<u32(void*)>(0x8d508230)(object)` on completion.
u32 sdk_sample_cache_destroy(void* object) {
    refresh_job.retire(object);
    sdk_sample_overview_release(object);
    sdk_sample_cache_release(object);
    return stock<u32(void*)>(OPXY_STOCK(8d508230))(object);
}
// Desired-list additions from the GUI (8d4daa06) and audio (8d4d8544) roles.
// Only GUI additions mark assigned keys; both admit them to the wanted list.
/// @brief Desired-list additions from the GUI (8d4daa06) and audio (8d4d8544) roles.
/// @param manager Owning stock service.
/// @param entry Item in the owning registry.
/// @param key Key associated with the event.
/// @param priority Scheduling order for the requested work.
/// @return Stock enqueue result with the assigned key priority applied.
u32 sdk_sample_cache_gui_add(u32 manager, u32 entry, u32 key, u32 priority) {
    if (analysis_ready()) priority = sdk_sample_cache_accept_key(key, sdk_sample_cache_tag_priority(key, priority));
    return stock<u32(u32, u32, u32, u32)>(OPXY_STOCK(8d50b7f4))(manager, entry, key, priority);
}
/// @brief Collect a sample reference for the next analysis pass.
/// @param manager Owning stock service.
/// @param entry Item in the owning registry.
/// @param key Key associated with the event.
/// @param priority Scheduling order for the requested work.
/// @return Stock enqueue result with the assigned key priority applied.
u32 sdk_sample_cache_audio_add(u32 manager, u32 entry, u32 key, u32 priority) {
    if (analysis_ready()) priority = sdk_sample_cache_accept_key(key, priority);
    return stock<u32(u32, u32, u32, u32)>(OPXY_STOCK(8d50b7f4))(manager, entry, key, priority);
}
/// @brief Stock reset locks manager+0 until commit; wanted keys reset in the same transaction (8d4da9be,
///     8d4d84d8).
/// @param manager Owning stock service.
/// @return Original cache operation status.
u32 sdk_sample_cache_reset(u32 manager) {
    const u32 result = stock<u32(u32)>(OPXY_STOCK(8d509d4c))(manager);
    if (analysis_ready()) sdk_sample_cache_reset_keys();
    return result;
}
/// @brief 8d50c59c: after the stock file worker loads assigned samples, prepare analysis.
/// @param manager Owning stock service.
/// @return Original cache operation status.
u32 sdk_sample_cache_worker(u32 manager) {
    const u32 result = stock<u32(u32)>(OPXY_STOCK(8d50bca0))(manager);
    if (analysis_ready()) sdk_sample_cache_prepare_keys();
    sdk_sample_overview_prepare();
    return result;
}
// 8d4da9b2: stock's second path-sum gate ignores ownership. Re-send the exact
// desired list when assignment membership changed without changing paths.
/// @brief 8d4da9b2: stock's second path-sum gate ignores ownership.
/// @return Value of `result` on completion.
u32 sdk_sample_cache_send() {
    const bool unchanged = word(kSendState + 12) == word(kSendState + 16);
    const u32 result = stock<u32()>(OPXY_STOCK(8d4da8c8))();
    if (analysis_ready() && sdk_sample_cache_take_force_send() && unchanged) stock<void(u32)>(OPXY_STOCK(8d4da2d0))(1);
    return result;
}
