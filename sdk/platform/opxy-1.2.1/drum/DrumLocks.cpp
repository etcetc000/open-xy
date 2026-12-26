/// @file

// Per-hit locks of a padMix kit's Shift fields (DrumLocks.hpp), latched at
// note start. GUI role: stock's sequencer copies a track's base words into its
// live words (8d5accf8), writes the step's locks over them (8d5936c0), then
// starts the step's notes (8d595738). For a drum track, note start asks the
// pad payload builder 8d5ad660 (its call at 8d595b50) to fill the eight words
// at 0x86bd025c from the played pad's record and publish them to the audio
// side through 8d5ad194 (its call at 8d5ad776). Both calls are hooked: the
// first notes the note's track, engine and key, and takes the step the
// sequencer's step hook noted for it (drum_lock_store_take); the second folds
// that step's locks for the key (drum_lock_store_note) into the payload on the
// way, after publishing the track's live words that changed (8d5acb9c), so a
// word the sequencer restored without publishing reaches the audio side before
// the note. Every other caller of the builder (the per-key editor and
// its previews) publishes the key's own values.
//
// Every publication of a padMix kit's pad also carries the key's two sends (its
// own amounts or TRK, DrumSend.hpp) in the payload's word 0, a note's with its
// step's send locks in their place: the kit's adapter reads them there.
//
// With a drumline_page extension the same two hooks serve stock Drumline
// (Drumline.hpp): every publication of a Drumline pad carries its page-2
// choices, and a note's its step's locks of them for its key.
#include "DrumLocks.hpp"
#include "DrumLockStore.hpp"
#include "Drumline.hpp"
#include "DrumValues.hpp"
#include "Stock.hpp"
#include "SynthControls.hpp"

extern "C" {
/// @brief Associate a played hit with its per-step overrides.
/// @return Stock note result after resolving the pad locks.
opxy::u32 sdk_drum_lock_note(opxy::u32, opxy::u32, opxy::u32, opxy::u32, opxy::u32, opxy::u32, opxy::u32)
    __asm__("sdk_drum_lock_note");
/// @brief Make the completed set of drum step locks visible to playback.
/// @return Result of publishing the locked controls to the track.
opxy::u32 sdk_drum_lock_publish(opxy::u32, opxy::u32, opxy::u32, opxy::i32*) __asm__("sdk_drum_lock_publish");
/// @brief 1 when `engine` is a loadable machine's that is not active (startup.cpp.in).
/// @param engine Engine number.
/// @return Nonzero for such a machine: 1 when it is missing, off or refused, 2 when it is only not
/// loaded.
int sdk_engine_waiting(opxy::u32 engine) __asm__("sdk_engine_waiting");
}

namespace {
/// Local name for `__INT32_TYPE__` in storage and recall of drum step locks.
using opxy::i32;
/// Local name for `__UINT32_TYPE__` in storage and recall of drum step locks.
using opxy::u32;
/// Local name for `__UINT8_TYPE__` in storage and recall of drum step locks.
using opxy::u8;
using namespace opxy::platform;

/// The note the builder is filling, while it is.
const u32 kNoTrack = 0xffffffffu;
u32 note_track = kNoTrack, /**< Stock track index for this operation. */
    note_key, /**< Key associated with the captured event. */
    note_handle, /**< Reference to the note's lock data. */
    note_line = kNoTrack; /**< Line associated with the locked note. */
/// Reference to note kit used by storage and recall of drum step locks.
const DrumMachine* note_kit;

/// @brief Call the firmware implementation of gain through the current profile.
/// @param db Gain expressed in decibels.
/// @return Stock gain in the representation used by storage and recall of drum step locks.
i32 stock_gain(i32 db) { return stock<i32(i32)>(OPXY_STOCK(8d5ad604))(db); }

/// @brief The pad record the builder publishes: slot slot (0..23) of the track's current pattern, as the
///     region lookup 8d58926c found it (track object + 0x394c + slot * 0x80).
/// @param track Zero-based stock track index.
/// @param slot Slot within the owning table.
/// @return Borrowed pointer, null if no matching record is available.
const unsigned char* slot_record(u32 track, u32 slot) {
    const Address object = stock<Address(u32)>(OPXY_STOCK(8d587708))(track);
    return object && slot < kDrumPatternPads ? at<const unsigned char>(object + kDrumPatternPadsAt + slot * kDrumPatternPadBytes)
                                              : nullptr;
}

/// @brief A note's locks into its payload; returns the hit's send pair.
/// @param kit Read-only drum machine borrowed for this call.
/// @param track Zero-based stock track index.
/// @param key Key associated with the event.
/// @param payload Borrowed message contents.
/// @return Fold with an explicit zero fallback.
u32 fold(const DrumMachine& kit, u32 track, u32 key, i32* payload) {
    DrumHitLocks locks;
    drum_lock_store_note(kit, note_handle, key, locks);
    const unsigned char* record = static_cast<const unsigned char*>(pad_region(track, key));
    if (!record) return 0;
    const u32 pair = drum_send_record_pair(record);
    if (!locks.any()) return pair;
    const bool ready = drum_ready(record);
    if (!ready && drum_lock_needs_setup(locks)) {
        u8 model, controls[kDrumControlCount];
        const bool known = drum_region_values(kit, track, key, record, &model, controls) &&
                           drum_lock_setup(payload, record[24], model, controls, drum_codec(kit.model_count, kit.count),
                                           stock_gain(0));
        if (!known)
            for (u32 field = kHitLevel; field < kHitFields; ++field) locks.offset[field] = 0;
    }
    drum_lock_fold(kit, locks, drum_pan(record), ready ? drum_level(record) : 0, payload, stock_gain);
    return drum_lock_sends(locks, pair);
}
}

/// @brief 8d595b50: note start's call of the pad payload builder, for a Drumline track (an owned kit's
///     alias): project, track, key, the track's engine and three of note start's own pointers, as stock
///     passes them.
/// @param project Current project binding, invalidated on project change.
/// @param track Zero-based stock track index.
/// @param key Key associated with the event.
/// @param engine Firmware engine assigned by this layout.
/// @param a Left operand.
/// @param b Right operand.
/// @param c Character or code from the current record.
/// @return Stock note result after resolving the pad locks.
u32 sdk_drum_lock_note(u32 project, u32 track, u32 key, u32 engine, u32 a, u32 b, u32 c) {
    const DrumMachine* kit = track < kTracks ? sdk_drum_machine(engine) : nullptr;
    note_kit = kit && kit->pad_mix ? kit : nullptr;
    note_track = note_kit ? track : kNoTrack;
    note_key = key;
    note_line = drumline_track(track) ? track : kNoTrack;
    note_handle = note_kit || note_line != kNoTrack ? drum_lock_store_take(track) : 0;
    const u32 result = stock<u32(u32, u32, u32, u32, u32, u32, u32)>(OPXY_STOCK(8d5ad660))(project, track, key, engine, a, b, c);
    note_track = note_line = kNoTrack;
    return result;
}

// 8d5ad776: the builder's one publication of the payload it filled. `kind` is
// the pad's slot, as the region lookup 8d58926c gave it (8d5ad766).
/// @brief 8d5ad776: the builder's one publication of the payload it filled.
/// @param project Current project binding, invalidated on project change.
/// @param track Zero-based stock track index.
/// @param kind Record discriminator used for dispatch.
/// @param payload Borrowed message contents.
/// @return Result of publishing the locked controls to the track.
u32 sdk_drum_lock_publish(u32 project, u32 track, u32 kind, i32* payload) {
    if (payload && note_kit && track == note_track) {
        stock<void(u32, u32)>(OPXY_STOCK(8d5acb9c))(project, track);
        drum_send_carry(payload, fold(*note_kit, track, note_key, payload));
    } else if (payload && track < kTracks) {
        // Any other publication of a padMix kit's pad: the key's own sends.
        const DrumMachine* kit = sdk_drum_machine(track_engine(track));
        if (kit && kit->pad_mix) {
            const unsigned char* record = slot_record(track, kind);
            drum_send_carry(payload, record ? drum_send_record_pair(record) : 0);
        }
    }
    if (payload && drumline_track(track))
        drumline_service()->publish(track, kind, payload, track == note_line ? note_handle : 0, note_key);
    note_track = note_line = kNoTrack;
    return stock<u32(u32, u32, u32, i32*)>(OPXY_STOCK(8d5ad194))(project, track, kind, payload);
}

// The step-lock handles' client checks (LockHandles.hpp): an owned padMix kit, or a
// synth with a Shift row, on an instrument track or as a pattern's machine,
// or stock Drumline in a build that can have a second page (its locks, kept while no
// extension with one is active), or a loadable machine that is not active
// (startup.cpp.in): its locks stay for when it is.
bool opxy::platform::step_locks::pattern_client(u32 engine) {
    const DrumMachine* kit = sdk_drum_machine(engine);
    return (kit && kit->pad_mix) || sdk_synth_shift_engine(engine) ||
           (engine == kDrumlineEngine && drumline_service()) || sdk_engine_waiting(engine);
}
// After a step's lock pass: a synth with a Shift row plays the step's locks of its row
// (its handle's step-wide entry, field = entry) from its live words, which the pass
// has just given the handle (SynthControls.cpp sdk_synth_shift_play); a step with
// none plays the track's own row. A kit takes its step's locks at note start.
void opxy::platform::step_locks::step_applied(u32 project, u32 track, u32 handle) {
    // A build without a Shift-row synth (every kit-only one) asks stock nothing more.
    if (track >= kTracks || !sdk_synth_shift_present() || !sdk_synth_shift_engine(track_engine(track))) return;
    i32 values[kFields] = {};
    const u32 mask = handle ? handle_fields(handle, kStepWide, values) : 0;
    sdk_synth_shift_play(project, track, mask, values);
}
bool opxy::platform::step_locks::handle_client(u32 track) {
    return track < kTracks && pattern_client(track_engine(track));
}
