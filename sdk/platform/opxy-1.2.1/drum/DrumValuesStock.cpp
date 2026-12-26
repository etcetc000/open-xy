/// @file

// Selected-pad values and labels used by shared screen/control services.
#include "DrumValues.hpp"
#include "DrumLockStore.hpp"

/// @brief Build the parameter snapshot used to render this kit.
/// @param track Zero-based stock track index.
/// @param model Sound assigned to the selected key.
/// @param controls Current parameter bank.
/// @return Whether the drum values check succeeded.
bool sdk_drum_values(opxy::u32 track, opxy::u8* model, opxy::u8* controls) {
    using namespace opxy::platform;
    if (track >= kTracks || !model || !controls) return false;
    const DrumMachine* machine = sdk_drum_machine(track_engine(track));
    if (!machine) return false;
    const opxy::u32 key = drum_edit_key(track);
    return drum_region_values(*machine, track, key, pad_region(track, key), model, controls);
}

/// @brief Resolve the active pad from the stock key selection.
/// @param track Zero-based stock track index.
/// @return Key selected for this operation.
opxy::u32 sdk_drum_selected_pad(opxy::u32 track) {
    using namespace opxy::platform;
    if (track >= kTracks || !sdk_drum_machine(track_engine(track))) return 0;
    const opxy::u32 key = drum_edit_key(track);
    const void* region = pad_region(track, key);
    const opxy::u32 pad = region ? drum_canonical_key(track, key, region) : 0;
    return pad >= 53 && pad < 77 ? pad : 0;
}

/// @brief Resolve the active pad from the stock key selection.
/// @param track Zero-based stock track index.
/// @param note Note involved in this transition.
/// @return Key selected for this operation.
opxy::u32 sdk_drum_pad(opxy::u32 track, opxy::u32 note) {
    using namespace opxy::platform;
    if (track >= kTracks || note >= 128) return 0;
    const opxy::u32 pad = stock<opxy::u32(opxy::u32, opxy::u32)>(OPXY_STOCK(8d589210))(track, note);
    return pad >= 53 && pad < 77 ? pad : 0;
}

/// @brief Stop earlier hits in the newly triggered key's choke group.
/// @param track Zero-based stock track index.
/// @return Choke selection from 1 to 3, zero for no choke.
const char* sdk_drum_choke(opxy::u32 track) {
    using namespace opxy::platform;
    static const char* const names[kDrumChokeChoices] = {"NONE", "1", "2", "3"};
    if (track >= kTracks || !sdk_drum_machine(track_engine(track))) return "";
    const opxy::u32 key = drum_edit_key(track);
    const unsigned char* record = static_cast<const unsigned char*>(pad_region(track, key));
    return record ? names[drum_choke(record[24])] : "";
}

/// @brief Decode the choke group from the selected key.
/// @param track Zero-based stock track index.
/// @return Choke selection from 1 to 3, zero for no choke.
opxy::u32 sdk_drum_choke_choice(opxy::u32 track) {
    using namespace opxy::platform;
    if (track >= kTracks || !sdk_drum_machine(track_engine(track))) return 0;
    const opxy::u32 key = drum_edit_key(track);
    const unsigned char* record = static_cast<const unsigned char*>(pad_region(track, key));
    return record ? drum_choke(record[24]) : 0;
}

/// @brief Select the displayed parameter label for the active drum model.
/// @param engine Firmware engine assigned by this layout.
/// @param slot Slot within the owning table.
/// @return Pointer into the storage used for selection and editing of individual kit pads.
const char* sdk_drum_title(opxy::u32 engine, opxy::u32 slot) {
    using namespace opxy;
    using namespace opxy::platform;
    const DrumMachine* machine = sdk_drum_machine(engine);
    const u32 track = byte(kSelectedTrack);
    u8 model, controls[kDrumControlCount];
    if (!machine || slot >= kDrumControlCount || track >= kTracks || track_engine(track) != engine ||
        !sdk_drum_values(track, &model, controls)) return "";
    return machine->label(model, slot);
}

/// @brief The record of the key the kit's screen shows and its edits change (Stock.hpp drum_edit_key).
/// @param track Zero-based stock track index.
/// @return Borrowed pointer, null if no matching record is available.
static const unsigned char* selected_record(opxy::u32 track) {
    using namespace opxy::platform;
    if (track >= kTracks || !sdk_drum_machine(track_engine(track))) return nullptr;
    const opxy::u32 key = drum_edit_key(track);
    return static_cast<const unsigned char*>(pad_region(track, key));
}
/// @brief While a step is held, the locks a padMix kit's track has on it (DrumLockStore.hpp), as stock's
///     editor shows a held step's value (8d5ac93c: its lock, else the stored word); otherwise none.
/// @param track Zero-based stock track index.
/// @param locks Live drum hit locks used by selection and editing of individual kit pads.
static void held_locks(opxy::u32 track, opxy::platform::DrumHitLocks& locks) {
    using namespace opxy::platform;
    drum_hit_clear(locks);
    const DrumMachine* machine = track < kTracks ? sdk_drum_machine(track_engine(track)) : nullptr;
    if (machine && machine->pad_mix && stock<opxy::u32()>(OPXY_STOCK(8d5b7e34))()) drum_lock_store_held(*machine, track, locks);
}
// The key's stock pan, which stock plays on every key, its level and its pad
// fields as a padMix kit plays them: 0 dB and neutral on a key the kit has not
// set up (DrumStorage.hpp). With a step held, each as that step plays it: PAN,
// LEVEL and the pad controls with their offsets, a send with its override.
/// @brief The key's stock pan, which stock plays on every key, its level and its pad fields as a padMix kit
///     plays them: 0 dB and neutral on a key the kit has not set up (DrumStorage.hpp).
/// @param track Zero-based stock track index.
/// @return Pan clamped to the pad's supported range.
opxy::i32 sdk_drum_pan(opxy::u32 track) {
    using namespace opxy::platform;
    DrumHitLocks locks;
    held_locks(track, locks);
    return drum_lock_clamp(drum_pan(selected_record(track)) + locks.offset[kHitPan], -kDrumPanLimit, kDrumPanLimit);
}
/// @brief Read the level override associated with a kit key.
/// @param track Zero-based stock track index.
/// @return Level clamped to the pad's supported range.
opxy::i32 sdk_drum_level(opxy::u32 track) {
    using namespace opxy::platform;
    DrumHitLocks locks;
    held_locks(track, locks);
    // A key the kit has not set up plays at 0 dB (DrumStorage.hpp).
    const unsigned char* record = selected_record(track);
    const opxy::i32 level = drum_ready(record) ? drum_level(record) : 0;
    return drum_lock_clamp(level + locks.offset[kHitLevel], kDrumLevelFloor, kDrumLevelCeiling);
}
/// @brief Decode per-key controls in the order expected by the kit.
/// @param track Zero-based stock track index.
/// @param values Words in slot order.
void sdk_drum_pad_values(opxy::u32 track, opxy::i32* values) {
    using namespace opxy::platform;
    const DrumMachine* machine = track < kTracks ? sdk_drum_machine(track_engine(track)) : nullptr;
    const unsigned char* record = machine ? selected_record(track) : nullptr;
    const bool ready = drum_ready(record);
    DrumHitLocks locks;
    held_locks(track, locks);
    for (opxy::u32 i = 0; i < kDrumPadFields; ++i) {
        opxy::u32 low, bits;
        bool sign;
        values[i] = 0;
        if (!record || !machine->pad_field(i, low, bits, sign)) continue;
        const opxy::i32 lock = locks.offset[kHitPad1 + i];   // the pad controls, then FX I and FX II
        if (i >= kDrumKitPadFields) {
            // A send's index (DrumSend.hpp): TRK on a key not set up.
            const opxy::u32 send = i - kDrumKitPadFields;
            opxy::u32 index = drum_send_index(drum_send_record_pair(record), send);
            if (lock) drum_send_lock_index(lock, index);
            values[i] = static_cast<opxy::i32>(index);
            continue;
        }
        if (ready) values[i] = drum_field_get(reinterpret_cast<const opxy::i32*>(record)[kDrumPadWord / 4], low, bits, sign);
        if (!lock) continue;
        values[i] = drum_lock_clamp(values[i] + lock, drum_field_min(bits, sign), drum_field_max(bits, sign));
    }
}
