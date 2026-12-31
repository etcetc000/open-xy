/// @file

// Authenticated OS 1.2.1 pattern records are value objects: stock's pattern
// clipboard (8d581a2c/8d581a74) copies all 0x53f4 bytes with memcpy. Sample
// paths are inline, not PCM pointers. Keep their resident cache entries alive
// until both the checkpoint and its recovery state release them.
#include "Checkpoint.hpp"
#ifdef OPXY_MULTI_LFO
#include "MultiLfo.hpp"
#endif
#include "Benchmark.hpp"
#include "NoteContainer.hpp"
#include "Stock.hpp"
#include "StockSample.hpp"
#include <ExtensionRuntime.hpp>
#include <CheckpointStorage.hpp>

namespace opxy { namespace platform { namespace checkpoint {
namespace {
/// Select the checkpoint command policy for scene snapshots and single-step undo.
using extensions::CheckpointCommand;
/// Select the checkpoint result policy for scene snapshots and single-step undo.
using extensions::CheckpointResult;
/// Pointer to the active project.
OPXY_STOCK_AT(kProject, 840a0524);
/// Project generation used to invalidate stale snapshots.
OPXY_STOCK_AT(kGeneration, 840a0538);
/// Controller whose track undo records must be cleared on restore.
OPXY_STOCK_AT(kController, 860c6adc);
/// Recorder flags checked before a checkpoint can be taken.
OPXY_STOCK_AT(kRecorder, 860c072c);
/// Stock address for sample manager in this firmware profile.
OPXY_STOCK_AT(kSampleManager, 84048894);
const u32 kPatternBytes = 0x53f4, /**< Storage occupied by one stock pattern. */
    kTrackBytes = 0x53f44, /**< Storage occupied by one stock track. */
    kPatternsOffset = 0xd7c; /**< Profile layout value for patterns offset in scene snapshots and single-step undo. */
const u32 kSceneOffset = 0x98, /**< Profile layout value for scene offset in scene snapshots and single-step undo. */
    kSceneBytes = 33, /**< Storage occupied by one scene. */
    kTracks = 16, /**< Total track slots in the active profile. */
    kRecords = 64; /**< Profile constant for records in scene snapshots and single-step undo. */
/// Profile constant for scenes in scene snapshots and single-step undo.
const u32 kScenes = (kPatternsOffset - kSceneOffset) / kSceneBytes;
const u32 kExtraBytes = 65536, /**< Byte budget for extra in scene snapshots and single-step undo. */
    kPins = kRecords * 24; /**< Profile constant for pins in scene snapshots and single-step undo. */
/// Pattern words reserved for scene snapshots and single-step undo.
const u32 kPatternWords = kPatternBytes / sizeof(u32);
const u32 kPatternLimit = 384 * 1024 / sizeof(u32), /**< Profile constant for pattern limit in scene snapshots and single-step undo. */
    kPoolWords = 640 * 1024 / sizeof(u32); /**< Pool words reserved for scene snapshots and single-step undo. */

/// Stored representation used when exchanging this data with stock.
struct Record {
    PatternRef ref; /**< Retained ref for scene snapshots and single-step undo. */
    u32 offset, /**< Displacement relative to the start of the owning record. */
        words, /**< 32-bit storage in the order expected by the adapter. */
        base; /**< Origin for relative addressing. */
};
/// Coherent copy retained for comparison or restoration.
struct Snapshot {
#ifdef OPXY_MULTI_LFO
    /// Stock stores the visible controls and locks. These follow the same pattern refs.
    multi_lfo::Snapshot* lfo;
    /// Bit set of pattern indices covered by the transaction on each track.
    u32 lfoPatterns[kTracks];
#endif
    u32 project, /**< Opaque stock identity. Do not retain across project changes. */
        generation, /**< Changes when the source is replaced so stale work can be discarded. */
        scene, /**< Scene owning the current pattern selection. */
        counts[kTracks], /**< Fixed storage for counts in scene snapshots and single-step undo. */
        count, /**< Number of elements accounted for by this operation. */
        pin_count, /**< Valid pin entries in the adjacent storage. */
        pins[kPins], /**< Fixed storage for pins in scene snapshots and single-step undo. */
        extra_bytes; /**< Extent of extra in bytes. */
    u8 scene_data[kSceneBytes], /**< Fixed storage for scene data in scene snapshots and single-step undo. */
        links[18]; /**< Fixed storage for links in scene snapshots and single-step undo. */
    /// Fixed storage for records in scene snapshots and single-step undo.
    Record records[kRecords];
    /// Backing memory retained for the lifetime of this instance.
    CheckpointStorage storage;
    /// The associated data passed its availability checks.
    bool valid;
};
/// Staging uses only the space after both committed snapshots.
u32* pool;
/// Fixed storage for snapshots in scene snapshots and single-step undo.
Snapshot snapshots[3];
/// State preserved across replacement of the active selection.
Snapshot* saved = &snapshots[0];
/// Reference to recovery used by scene snapshots and single-step undo.
Snapshot* recovery = &snapshots[1];
/// Incomplete words kept apart from the last complete publication.
Snapshot* staging = &snapshots[2];

/// @brief Resolve extent for scene snapshots and single-step undo.
/// @param s Read-only snapshot borrowed for this call.
/// @return The encoded result `s.storage.used + (s.extra_bytes + 3) / 4`.
u32 extent(const Snapshot& s) { return s.storage.used + (s.extra_bytes + 3) / 4; }
/// @brief Resolve extra for scene snapshots and single-step undo.
/// @param s Read-only snapshot borrowed for this call.
/// @return Pointer into the storage used for scene snapshots and single-step undo.
u8* extra(const Snapshot& s) { return reinterpret_cast<u8*>(s.storage.words + s.storage.used); }

/// @brief Copy the current record for scene snapshots and single-step undo.
/// @param to Target position for the transfer.
/// @param from Starting position or source record.
/// @param bytes Extent in bytes.
void copy(void* to, const void* from, u32 bytes) {
    auto* dst = static_cast<u8*>(to);
    const auto* src = static_cast<const u8*>(from);
    for (u32 i = 0; i < bytes; ++i) dst[i] = src[i];
}
/// @brief Compare the fields required for reuse under this profile.
/// @param a,b Backing storage borrowed for this call.
/// @param bytes Extent in bytes.
/// @return False if `x[i] != y[i]` or a subsequent check fails.
bool equal(const void* a, const void* b, u32 bytes) {
    const auto* x = static_cast<const u8*>(a);
    const auto* y = static_cast<const u8*>(b);
    for (u32 i = 0; i < bytes; ++i) if (x[i] != y[i]) return false;
    return true;
}
/// @brief Resolve block for scene snapshots and single-step undo.
/// @param project Current project binding, invalidated on project change.
/// @param track Zero-based stock track index.
/// @param index Zero-based position in the selected table.
/// @return The encoded result `project + kPatternsOffset + track * kTrackBytes + index * kPatternBytes`.
u32 block(u32 project, u32 track, u32 index) {
    return project + kPatternsOffset + track * kTrackBytes + index * kPatternBytes;
}
/// @brief Number of elements accounted for by this operation.
/// @param project Current project binding, invalidated on project change.
/// @param track Zero-based stock track index.
/// @return The encoded result `word(block(project, track, 0) + 16 * kPatternBytes)`.
u32 count(u32 project, u32 track) { return word(block(project, track, 0) + 16 * kPatternBytes); }
/// @brief Resolve scene address for scene snapshots and single-step undo.
/// @param project Current project binding, invalidated on project change.
/// @return The encoded result `project + kSceneOffset + byte(project + 6) * kSceneBytes`.
u32 scene_address(u32 project) { return project + kSceneOffset + byte(project + 6) * kSceneBytes; }

/// @brief Release the current record for scene snapshots and single-step undo.
/// @param s Live snapshot used by scene snapshots and single-step undo.
void release(Snapshot& s) {
    const u32 manager = word(kSampleManager);
    for (u32 i = 0; i < s.pin_count; ++i)
        stock<void(u32, u32)>(OPXY_STOCK(8d509df8))(manager, s.pins[i]);
    s.pin_count = 0;
    s.valid = false;
}
/// @brief Check the pin condition for scene snapshots and single-step undo.
/// @param s Live snapshot used by scene snapshots and single-step undo.
/// @param path Storage path valid for this operation.
/// @return False if `length == 96 || !word(kSampleManager)` or a subsequent check fails.
bool pin(Snapshot& s, const char* path) {
    if (!*path) return true;
    u32 length = 0;
    while (length < 96 && path[length]) ++length;
    if (length == 96 || !word(kSampleManager)) return false;
    const u32 key = stock<u32(const char*)>(OPXY_STOCK(8d4e813a))(path);
    for (u32 i = 0; i < s.pin_count; ++i) if (s.pins[i] == key) return true;
    if (s.pin_count == kPins) return false;
    const void* object = stock<const void*(u32, u32)>(OPXY_STOCK(8d509d70))(word(kSampleManager), key);
    if (!object) return false;
    const SampleView sample = stock_sample_view(object);
    if (!sample.data || !sample.frames) {
        stock<void(u32, u32)>(OPXY_STOCK(8d509df8))(word(kSampleManager), key);
        return false;
    }
    s.pins[s.pin_count++] = key;
    return true;
}
/// @brief Resolve find for scene snapshots and single-step undo.
/// @param s Read-only snapshot borrowed for this call.
/// @param track Zero-based stock track index.
/// @param index Zero-based position in the selected table.
/// @return Borrowed pointer, null if no matching record is available.
const Record* find(const Snapshot& s, u32 track, u32 index) {
    for (u32 i = 0; i < s.count; ++i)
        if (s.records[i].ref.track == track && s.records[i].ref.index == index) return &s.records[i];
    return nullptr;
}
/// @brief Encode the current record for scene snapshots and single-step undo.
/// @param s Live snapshot used by scene snapshots and single-step undo.
/// @param r Live record used by scene snapshots and single-step undo.
/// @param data Storage valid for the current call.
/// @param baseline Read-only snapshot borrowed for this call.
/// @return Whether the encode check succeeded.
bool encode(Snapshot& s, Record& r, const u32* data, const Snapshot* baseline) {
    r.base = kRecords;
    if (baseline) {
        const Record* original = find(*baseline, r.ref.track, r.ref.index);
        CheckpointStorage::Reader read;
        if (original && baseline->storage.reader(original->offset, original->words, kPatternWords, read) &&
            s.storage.append_difference(data, kPatternWords, read, r.offset, r.words)) {
            r.base = static_cast<u32>(original - baseline->records);
            return true;
        }
    }
    return s.storage.append(data, kPatternWords, r.offset, r.words);
}
/// @brief Add the current record for scene snapshots and single-step undo.
/// @param s Live snapshot used by scene snapshots and single-step undo.
/// @param track Zero-based stock track index.
/// @param index Zero-based position in the selected table.
/// @param baseline Read-only snapshot borrowed for this call.
/// @return False if `s.count == kRecords || index >= s.counts[track]` or a subsequent check fails.
bool add(Snapshot& s, u32 track, u32 index, const Snapshot* baseline) {
    if (find(s, track, index)) return true;
    if (s.count == kRecords || index >= s.counts[track]) return false;
    Record& r = s.records[s.count++];
    r.ref = {track, index};
    const auto* data = at<const u8>(block(s.project, track, index));
    if (!notes::clearable(*reinterpret_cast<const notes::Container*>(data + 0x457c))) return false;
    if (!encode(s, r, reinterpret_cast<const u32*>(data), baseline)) return false;
    const u32 engine = *reinterpret_cast<const u32*>(data + 0x18);
    if (track < 8 && (stock<u32(u32)>(OPXY_STOCK(8d5b79c0))(engine) ||
                     sample_engine(engine)))
        for (u32 pad = 0; pad < 24; ++pad)
            if (!pin(s, reinterpret_cast<const char*>(data + 0x396c + pad * 128))) return false;
    return true;
}
/// @brief Whether the producer supplied current data.
/// @return Whether the available check succeeded.
bool available() {
    return word(kProject) && !word(kProject + 4) &&
        !byte(kRecorder) && !byte(kRecorder + 1) && !byte(kPlaying + 2) && !byte(kPlaying + 3);
}
/// @brief Snapshot the active scene and its referenced pattern data.
/// @param s Live snapshot used by scene snapshots and single-step undo.
/// @param start Beginning of the active interval.
/// @param affected Read-only snapshot borrowed for this call.
/// @return False if `start >= kPoolWords` or a subsequent check fails.
bool capture(Snapshot& s, u32 start, const Snapshot* affected = nullptr) {
    release(s);
    if (start >= kPoolWords) return false;
    const u32 space = kPoolWords - start;
    s.project = word(kProject);
    s.generation = word(kGeneration);
    s.scene = byte(s.project + 6);
    if (s.scene >= kScenes) return false;
    s.count = 0;
    s.storage = {pool + start, space < kPatternLimit ? space : kPatternLimit, 0};
    copy(s.scene_data, at<const void>(scene_address(s.project)), kSceneBytes);
    copy(s.links, at<const void>(s.project + 0xc), sizeof s.links);
    const u32 linked = s.links[0] | static_cast<u32>(s.links[1]) << 8;
    for (u32 t = 0; t < kTracks; ++t) {
        s.counts[t] = count(s.project, t);
        if (!s.counts[t] || s.counts[t] > 16 || !add(s, t, s.scene_data[t], affected) ||
            ((linked & (1u << t)) && !add(s, t, s.links[2 + t], affected))) {
            release(s);
            return false;
        }
    }
    // Recovery must include the original targets as well as the current scene's
    // selections. Otherwise changing a scene assignment could lose edits to an
    // original pattern that recall overwrites but recovery no longer selected.
    if (affected)
        for (u32 i = 0; i < affected->count; ++i)
            if (!add(s, affected->records[i].ref.track, affected->records[i].ref.index, affected)) {
                release(s);
                return false;
            }
#ifdef OPXY_MULTI_LFO
    if (multi_lfo::enabled()) {
        for (u32& mask : s.lfoPatterns) mask = 0;
        for (u32 i = 0; i < s.count; ++i) {
            const PatternRef& ref = s.records[i].ref;
            s.lfoPatterns[ref.track] |= 1u << ref.index;
        }
        s.lfo = multi_lfo::checkpoint(static_cast<u32>(&s - snapshots));
        if (!s.lfo || !multi_lfo::capture(*s.lfo)) {
            release(s);
            return false;
        }
    }
#endif
    s.extra_bytes = 0;
    if (support().save) {
        PatternRef refs[kRecords];
        for (u32 i = 0; i < s.count; ++i) refs[i] = s.records[i].ref;
        const u32 bytes = (space - s.storage.used) * sizeof(u32);
        if (!support().save(extra(s), s.extra_bytes, bytes < kExtraBytes ? bytes : kExtraBytes, refs, s.count)) {
            release(s);
            return false;
        }
    }
    s.valid = true;
    return true;
}
/// @brief Check the base reader condition for scene snapshots and single-step undo.
/// @param r Read-only record borrowed for this call.
/// @param baseline Read-only snapshot borrowed for this call.
/// @param read Live reader used by scene snapshots and single-step undo.
/// @return Whether the base reader check succeeded.
bool base_reader(const Record& r, const Snapshot* baseline, CheckpointStorage::Reader& read) {
    if (!baseline || !baseline->valid || r.base >= baseline->count) return false;
    const Record& original = baseline->records[r.base];
    return original.base == kRecords && original.ref.track == r.ref.track && original.ref.index == r.ref.index &&
        baseline->storage.reader(original.offset, original.words, kPatternWords, read);
}
/// @brief Visit the current record for scene snapshots and single-step undo.
/// @param s,baseline Read-only snapshot borrowed for this call.
/// @param r Read-only record borrowed for this call.
/// @param sink Destination accepting the encoded payload.
/// @return Whether the visit check succeeded.
template <class Sink> bool visit(const Snapshot& s, const Record& r, const Snapshot* baseline, Sink sink) {
    if (r.base == kRecords) return s.storage.visit(r.offset, r.words, kPatternWords, sink);
    CheckpointStorage::Reader read;
    if (!base_reader(r, baseline, read)) return false;
    return s.storage.visit(r.offset, r.words, kPatternWords, [&read, &sink](u32 i, u32 delta) {
        u32 value;
        return read.next(value) && sink(i, value ^ delta);
    }) && read.done();
}
/// @brief Reject a snapshot that no longer matches the current project.
/// @param s,baseline Read-only snapshot borrowed for this call.
/// @return Computed checkpoint result for this operation.
CheckpointResult validate(const Snapshot& s, const Snapshot* baseline) {
    if (!s.valid) return CheckpointResult::empty;
    const u32 project = word(kProject);
    if (project != s.project || word(kGeneration) != s.generation) return CheckpointResult::empty;
    if (byte(project + 6) != s.scene) return CheckpointResult::wrong_scene;
    for (u32 t = 0; t < kTracks; ++t)
        if (count(project, t) != s.counts[t]) return CheckpointResult::changed;
    if (s.count > kRecords || s.extra_bytes > kExtraBytes || s.storage.used > kPatternLimit)
        return CheckpointResult::changed;
    const u32 start = baseline ? extent(*baseline) : 0;
    if (start > kPoolWords || s.storage.words != pool + start || extent(s) > kPoolWords - start)
        return CheckpointResult::changed;
#ifdef OPXY_MULTI_LFO
    if (multi_lfo::enabled() && !multi_lfo::canRestore(*s.lfo, s.lfoPatterns))
        return CheckpointResult::changed;
#endif
    if (support().validate && !support().validate(extra(s), s.extra_bytes)) return CheckpointResult::changed;
    // Validate every destination and every currently selected pattern before
    // opening the transaction. A still-recording note cannot be overwritten.
    for (u32 i = 0; i < s.count; ++i) {
        const PatternRef& p = s.records[i].ref;
        if (p.track >= kTracks || p.index >= s.counts[p.track] ||
            !visit(s, s.records[i], baseline, [](u32, u32) { return true; }))
            return CheckpointResult::changed;
        if (!notes::clearable(*at<const notes::Container>(block(project, p.track, p.index) + 0x457c)))
            return CheckpointResult::busy;
    }
    return CheckpointResult::success;
}
/// @brief Compare the retained snapshot against the current scene.
/// @param s Read-only snapshot borrowed for this call.
/// @return False if `!support().matches(extra(s), s.extra_bytes, refs, s.count)` or a subsequent check
///     fails.
bool matches_live(const Snapshot& s) {
    if (!equal(s.scene_data, at<const void>(scene_address(s.project)), kSceneBytes) ||
        !equal(s.links, at<const void>(s.project + 0xc), sizeof s.links)) return false;
    for (u32 i = 0; i < s.count; ++i) {
        const Record& r = s.records[i];
        const u32* live = at<const u32>(block(s.project, r.ref.track, r.ref.index));
        if (!s.storage.visit(r.offset, r.words, kPatternWords, [live](u32 k, u32 stored) {
            const u32 mask = k == 0x14 / 4 ? ~8u : ~0u;
            return (stored & mask) == (live[k] & mask);
        })) return false;
    }
#ifdef OPXY_MULTI_LFO
    if (multi_lfo::enabled() && !multi_lfo::compare(*s.lfo, s.lfoPatterns)) return false;
#endif
    if (support().matches) {
        PatternRef refs[kRecords];
        for (u32 i = 0; i < s.count; ++i) refs[i] = s.records[i].ref;
        if (!support().matches(extra(s), s.extra_bytes, refs, s.count)) return false;
    }
    return true;
}
/// @brief Restore the selected checkpoint after validating the editing context.
/// @param s,baseline Read-only snapshot borrowed for this call.
void apply(const Snapshot& s, const Snapshot* baseline = nullptr) {
    stock<void(u32)>(OPXY_STOCK(8d591948))(kController);  // discard stock's stale single-track undo identities
    for (u32 i = 0; i < s.count; ++i) {
        const Record& r = s.records[i];
        const u32 target = block(s.project, r.ref.track, r.ref.index);
        u32* destination = at<u32>(target);
        visit(s, r, baseline, [destination](u32 index, u32 value) {
            destination[index] = value;
            return true;
        });
        *at<u8>(target + 0x14) &= static_cast<u8>(~8u);  // stock's edited-pattern flag
    }
    copy(at<void>(s.project + 0xc), s.links, sizeof s.links);
    // Stock's scene paste validates the assignments, marks the project dirty
    // and advances its edit revision, without touching transport or the clipboard.
    stock<void(const void*)>(OPXY_STOCK(8d585b90))(s.scene_data);
#ifdef OPXY_MULTI_LFO
    if (multi_lfo::enabled()) multi_lfo::recall(*s.lfo, s.lfoPatterns);
#endif
    if (support().load) support().load(extra(s), s.extra_bytes);
    for (u32 t = 0; t < kTracks; ++t) {
        stock<void(u32)>(OPXY_STOCK(8d587668))(t);
        // The same refresh stock uses after pasting a pattern: publish sound,
        // sample assignments and sequencer iterators at the current clock time.
        stock<void(u32, u32)>(OPXY_STOCK(8d597730))(kController, t);
    }
}
}

/// @brief Handle free unused pool during scene snapshots and single-step undo.
void free_unused_pool() {
    if (pool && !saved->valid && !recovery->valid) {
        benchmark::release(pool);
        pool = nullptr;
    }
}

/// @brief Discard the current record for scene snapshots and single-step undo.
void discard() {
    for (auto& snapshot : snapshots) release(snapshot);
    free_unused_pool();
}

/// @brief Handle sync during scene snapshots and single-step undo.
void sync() {
    for (auto& s : snapshots)
        if (s.valid && (s.project != word(kProject) || s.generation != word(kGeneration))) release(s);
    free_unused_pool();
}

/// @brief Resolve staging start for scene snapshots and single-step undo.
/// @return Staging start in the representation used by scene snapshots and single-step undo.
static u32 staging_start() {
    return (saved->valid ? extent(*saved) : 0) + (recovery->valid ? extent(*recovery) : 0);
}

/// @brief Handle move snapshot during scene snapshots and single-step undo.
/// @param snapshot Live snapshot used by scene snapshots and single-step undo.
/// @param destination Caller-owned target of the transfer.
static void move_snapshot(Snapshot& snapshot, u32* destination) {
    const u32 words = extent(snapshot);
    for (u32 i = 0; i < words; ++i) destination[i] = snapshot.storage.words[i];
    snapshot.storage.words = destination;
}

/// @brief Resolve command for scene snapshots and single-step undo.
/// @param cmd Request to deliver to the receiving handler.
/// @return Computed checkpoint result for this operation.
extensions::CheckpointResult command(extensions::CheckpointCommand cmd) {
    sync();
    if (!available()) return CheckpointResult::busy;
    if (cmd == CheckpointCommand::store) {
        if (!pool) pool = static_cast<u32*>(benchmark::allocate(kPoolWords * sizeof(u32)));
        if (!pool || !capture(*staging, staging_start())) {
            free_unused_pool();
            return CheckpointResult::unavailable;
        }
        release(*saved);
        release(*recovery);
        move_snapshot(*staging, pool);
        Snapshot* old = saved; saved = staging; staging = old;
        return CheckpointResult::success;
    }
    const bool undo = cmd == CheckpointCommand::undo;
    Snapshot& target = undo ? *recovery : *saved;
    const Snapshot* baseline = undo ? saved : nullptr;
    const CheckpointResult result = validate(target, baseline);
    if (result != CheckpointResult::success) return result;
    if (undo) {
        apply(target, baseline);
        release(target);
        return CheckpointResult::success;
    }
    // Preserve a useful recovery state when repeatedly recalling an unchanged
    // checkpoint. Capture uses the spare buffer and never alters the baseline.
    if (matches_live(*saved)) return CheckpointResult::success;
    if (!capture(*staging, staging_start(), saved)) return CheckpointResult::unavailable;
    release(*recovery);
    move_snapshot(*staging, pool + extent(*saved));
    Snapshot* old = recovery; recovery = staging; staging = old;
    apply(*saved);
    return CheckpointResult::success;
}
}}}

/// @brief Bind scene storage operations to the current firmware profile.
/// @return Pointer into the storage used for scene snapshots and single-step undo.
extern "C" const opxy::platform::CheckpointBackend* sdk_checkpoint_backend() {
    static const opxy::platform::CheckpointBackend backend = {
        opxy::platform::checkpoint::sync, opxy::platform::checkpoint::command};
    return &backend;
}

extern "C" void sdk_checkpoint_discard() __asm__("sdk_checkpoint_discard");
/// @brief Invalidate the temporary scene and undo state.
void sdk_checkpoint_discard() { opxy::platform::checkpoint::discard(); }
