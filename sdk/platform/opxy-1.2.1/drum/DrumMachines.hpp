/// @file

// Owned synthesis kits using stock's per-key Drumline region transport.
#pragma once
#include <opxy/types.hpp>
#include "DrumStorage.hpp"
#include "../runtime/ModNumbers.hpp"

namespace opxy { namespace platform {
/// Machine registration for a drum page and its playable models.
struct DrumMachine {
    /// Stable lookup key within the owning registry.
    const char* id;
    /// The producer has completed its update.
    int (*ready)();
    /// Available sounds in the registered kit.
    u32 model_count;
    /// Dispatch defaults through the registration for per-hit drum synthesis.
    void (*defaults)(u32 key, u8* model, u8* controls);
    /// Text shown on the active page.
    const char* (*label)(u32 model, u32 slot);
    /// Dispatch model name through the registration for per-hit drum synthesis.
    const char* (*model_name)(u32 model);
    /// Number of elements accounted for by this operation.
    u32 (*count)(u32 model);
    /// Optional named groups of consecutive models (resources.modelGroups): Shift and the first encoder
    ///     choose a group, the second a model in it (without padMix; with it they only title the models).
    u32 group_count;
    /// Model family metadata in the machine's declared order.
    const u8* group_sizes;
    /// Model family metadata in the machine's declared order.
    const char* const* group_names;
    /// Resources.padMix: Shift's first row is the model (all of them, groups or not), the choke
    ///     group and the key's stock pan and level; its second, every key's, the key's pad fields.
    u32 pad_mix;
    /// Resources.padControls: up to two of the kit's own pad fields, first on Shift's second row,
    ///     each with its bits, a signed mask, a label and the kit's caption for a value (null: the number).
    u32 pad_count;
    /// Reference to pad bits used by per-hit drum synthesis.
    const u8* pad_bits;
    /// Retained pad signs for per-hit drum synthesis.
    u32 pad_signs;
    /// Reference to pad labels used by per-hit drum synthesis.
    const char* const* pad_labels;
    /// Dispatch pad text through the registration for per-hit drum synthesis.
    bool (*pad_text)(u32 field, i32 value, char* text);
    /// The range the track menu's scramble draws a model's control from, 0..127 unless the machine narrows
    ///     it (its optional scramble_range).
    void (*scramble_range)(u32 model, u32 slot, u8* low, u8* high);
    // Optional GUI-side value editor. Input and output use stored 7-bit raw
    // values; delta is bounded to -127..127 and speed, stock's turn speed
    // (0 slow), to 0..127. Called only for a turn of an available control
    // (below the model's count and named), without Shift and with no step
    // held (docs/api.md, edit_parameter).
    /// Optional GUI-side value editor.
    u32 (*edit)(u32 model, u32 slot, u32 value, i32 delta, u32 speed);
    /// @brief Firmware machine number in the current selection.
    /// @return Engine in the representation used by per-hit drum synthesis.
    u32 engine() const { return static_cast<u32>(reinterpret_cast<__UINTPTR_TYPE__>(id)); }
    /// @brief A model's group (0 without groups) and the group's first model.
    /// @param model Sound assigned to the selected key.
    /// @return Group in the representation used by per-hit drum synthesis.
    u32 group(u32 model) const {
        u32 g = 0;
        for (u32 first = 0; g + 1 < group_count && model >= first + group_sizes[g]; ++g) first += group_sizes[g];
        return g;
    }
    /// @brief Resolve group first for per-hit drum synthesis.
    /// @param g Operand 1 in the stock calling convention.
    /// @return Group first in the representation used by per-hit drum synthesis.
    u32 group_first(u32 g) const {
        u32 first = 0;
        for (u32 i = 0; i < g && i < group_count; ++i) first += group_sizes[i];
        return first;
    }
    // The pad field at a second-row position (0..3) of a padMix kit: the
    // kit's pad controls first, then FX I and FX II on positions 2 and 3.
    // False when the position holds none.
    /// @brief The pad field at a second-row position (0..3) of a padMix kit: the kit's pad controls first,
    ///     then FX I and FX II on positions 2 and 3.
    /// @param position Offset in the current sequence.
    /// @param low Upper or lower boundary of the represented range.
    /// @param bits Packed representation of the selected fields.
    /// @param sign Borrowed sign for this call.
    /// @return False if `!pad_mix || position >= kDrumPadFields` or a subsequent check fails.
    bool pad_field(u32 position, u32& low, u32& bits, bool& sign) const {
        if (!pad_mix || position >= kDrumPadFields) return false;
        if (position >= kDrumKitPadFields) {
            low = kDrumSendLow + kDrumSendBits * (position - kDrumKitPadFields);
            bits = kDrumSendBits;
            sign = false;
            return true;
        }
        if (position >= pad_count) return false;
        low = drum_pad_low(position, pad_bits);
        bits = pad_bits[position];
        sign = (pad_signs >> position & 1u) != 0;
        return true;
    }
    // What Shift and the encoder at a position (0..3) choose for the selected
    // key, on the encoders' first row or (second) their second. A kit with
    // groups: the group, the model in it and the choke group, then nothing; one
    // without: the model and the choke group. A padMix kit: the model, the
    // choke group, pan and level on the first row, and its pad fields on the
    // second.
    /// What Shift and the encoder at a position (0..3) choose for the selected key, on the encoders' first
    ///     row or (second) their second.
    enum Shift { kShiftNone, /**< No Shift target at the current position. */
        kShiftGroup, /**< Select the family of models on this pad. */
        kShiftModel, /**< Change the sound assigned to this key. */
        kShiftChoke, /**< Select which earlier voices this hit stops. */
        kShiftPan, /**< Adjust stereo balance. */
        kShiftLevel, /**< Adjust pad volume. */
                 kShiftPad, /**< Machine-specific per-pad field selected by the current encoder. */
                     kShiftPad1, /**< Machine-specific per-pad field selected by the current encoder. */
                     kShiftPad2, /**< Machine-specific per-pad field selected by the current encoder. */
                     kShiftPad3 /**< Machine-specific per-pad field selected by the current encoder. */
                 };   // kShiftPad + i: pad field i
    /// @brief Every key of a padMix kit has a second row for Shift's pad fields.
    /// @return True when `pad_mix != 0`.
    bool second_shift_row() const { return pad_mix != 0; }
    /// @brief No tables: an inline function's statics would be defined in every translation unit that uses
    ///     it.
    /// @param position Offset in the current sequence.
    /// @param second Additional field in the stock calling convention.
    /// @return Computed shift for this operation.
    Shift shift(u32 position, bool second) const {
        if (position >= 4) return kShiftNone;
        if (pad_mix && second) {
            u32 low, bits;
            bool sign;
            return pad_field(position, low, bits, sign) ? static_cast<Shift>(kShiftPad + position) : kShiftNone;
        }
        if (pad_mix) return position == 0 ? kShiftModel : position == 1 ? kShiftChoke : position == 2 ? kShiftPan : kShiftLevel;
        if (group_count && position < 2) return position == 0 ? kShiftGroup : kShiftModel;
        if (position < 2) return position == 0 ? kShiftModel : kShiftChoke;
        return group_count && position == 2 ? kShiftChoke : kShiftNone;
    }
    /// @brief A pad field's label: the kit's, or FX I and FX II.
    /// @param position Offset in the current sequence.
    /// @return Pointer into the storage used for per-hit drum synthesis.
    const char* pad_label(u32 position) const {
        return position < kDrumKitPadFields ? (position < pad_count ? pad_labels[position] : "")
             : position == kDrumKitPadFields ? "FX I" : "FX II";
    }
    // A slot the model uses: below its count and named. An unnamed slot inside
    // the count is a gap in the machine's own layout: blank and inert.
    /// @brief A slot the model uses: below its count and named.
    /// @param model Sound assigned to the selected key.
    /// @param slot Slot within the owning table.
    /// @return Whether the used check succeeded.
    bool used(u32 model, u32 slot) const {
        const char* name = slot < count(model) ? label(model, slot) : nullptr;
        return name && name[0];
    }
};
}}

namespace opxy { namespace platform {
/// A machine's mark in sdk_drum_possible.
enum DrumMark : u8 { kDrumRow = 1, /**< Its row may be in the table: only sdk_drum_machine can tell. */
    kDrumKnown = 2, /**< It is this kit's number for good, whether or not the kit is loaded (the loader's). */
    kDrumPadMix = 4, /**< With kDrumKnown: a padMix kit's. */
    kSampleKeys = 8, /**< A loadable sample engine's number for good: one sample across the keys (sample_page 2), */
    kSampleOwn = 16, /**< the same with its own controls, */
    kSamplePads = 32 /**< or a sample a pad (7). */ };
}}

extern "C" {
// The table startup builds from the selected machines' records (MachineTables.cpp).
/// @return Linker-supplied address for per-hit drum synthesis.
extern const opxy::platform::DrumMachine* sdk_drum_machines __asm__("sdk_drum_machines");
/// @return Linker-supplied address for per-hit drum synthesis.
extern opxy::u32 sdk_drum_machine_count __asm__("sdk_drum_machine_count");
/// By an engine's low byte, what kits may have it (DrumMark): zero rules one out. For numbers below kFirstModNumber.
/// @return The table's address: a byte of DrumMark bits for each value of the low byte.
extern opxy::u8 sdk_drum_possible[256] __asm__("sdk_drum_possible");
/// The same for the mods' numbers: exact, a byte for each slot, the loader's. A table of its own, as files can import
/// the other one, with its size.
/// @return The table's address.
extern opxy::u8* sdk_mod_marks __asm__("sdk_mod_marks");
/// How many slots sdk_mod_marks has a byte for, set after it.
/// @return The count's address, on this processor.
extern opxy::u32 sdk_mod_mark_count __asm__("sdk_mod_mark_count");
const opxy::platform::DrumMachine* sdk_drum_machine(opxy::u32 engine) __asm__("sdk_drum_machine");
/// @brief Whether an engine is a kit's: one that plays, or a loadable one that is out of memory or refused, whose
///     pads stock must go on reading as Drumline's in projects and presets. Only sdk_drum_machine gives its callbacks.
/// @param engine Firmware engine assigned by this layout.
/// @return False for stock's own drum engines.
bool sdk_drum_kit_engine(opxy::u32 engine) __asm__("sdk_drum_kit_engine");
opxy::u32 sdk_drum_alias(opxy::u32 engine) __asm__("sdk_drum_alias");
// Project load's check of a pattern's track object: the alias, after a padMix
// kit's per-hit lock words get their base with no lock there.
opxy::u32 sdk_drum_load_engine(opxy::u32 engine, opxy::u32 object) __asm__("sdk_drum_load_engine");
// GUI projection: the selected key's model and stored controls; track offsets
// (step locks, modulation) remain separate.
bool sdk_drum_values(opxy::u32 track, opxy::u8* model, opxy::u8* controls) __asm__("sdk_drum_values");
const char* sdk_drum_title(opxy::u32 engine, opxy::u32 slot) __asm__("sdk_drum_title");
// The selected key's canonical pad, 53..76, or 0 when the track is not an owned kit.
opxy::u32 sdk_drum_selected_pad(opxy::u32 track) __asm__("sdk_drum_selected_pad");
// The canonical pad a played note sounds on a track, 53..76, or 0. GUI only.
opxy::u32 sdk_drum_pad(opxy::u32 track, opxy::u32 note) __asm__("sdk_drum_pad");
// The selected key's choke group, as the Shift page names it.
const char* sdk_drum_choke(opxy::u32 track) __asm__("sdk_drum_choke");
// The same as a choice, 0 (none) to 3.
opxy::u32 sdk_drum_choke_choice(opxy::u32 track) __asm__("sdk_drum_choke_choice");
// The selected key's stock pan, -100..100 (0 centre), and its level in whole
// dB as a padMix kit plays it, -30..0; 0 when the track is not an owned kit
// (and the level 0 when the kit has not set the key up, DrumStorage.hpp).
opxy::i32 sdk_drum_pan(opxy::u32 track) __asm__("sdk_drum_pan");
opxy::i32 sdk_drum_level(opxy::u32 track) __asm__("sdk_drum_level");
// The selected key's four pad fields (the kit's pad controls, FX I, FX II),
// each 0 when the kit has not set the key up or the field is not there.
void sdk_drum_pad_values(opxy::u32 track, opxy::i32* values) __asm__("sdk_drum_pad_values");
opxy::u32 sdk_drum_edit(opxy::u32 key, opxy::u32 control, const opxy::u32* event, opxy::u32 fine)
    __asm__("sdk_drum_edit");
// The instrument turn's key when it holds none (8c0b14b4) and the key it latches
// then (8c0b167a): on an owned kit's track the selected key and none (-1), so
// the SDK never holds a key itself (Stock.hpp drum_edit_key); else stock's.
opxy::u32 sdk_drum_unheld_key(opxy::u32 track) __asm__("sdk_drum_unheld_key");
opxy::u32 sdk_drum_latch_key(opxy::u32 track) __asm__("sdk_drum_latch_key");
// Stock's preset import (8d4e35a8, its three calls hooked), then a padMix kit's
// loaded keys set up as the preset holds them (DrumSynthesisStock.cpp).
opxy::u32 sdk_drum_preset_load(opxy::u32 preset, opxy::u32 flag) __asm__("sdk_drum_preset_load");
// A region's `random` in a preset (drum_hooks.s): its export, the pad word >>> 16
// with a set-up padMix key's send amounts above bit 16; and its import, stock's
// converter's word, the amounts into the pad record's bytes (`record` + 4).
opxy::i32 sdk_drum_export_random(const opxy::i32* word, const unsigned char* record) __asm__("sdk_drum_export_random");
opxy::i32 sdk_drum_import_random(const void* value, unsigned char* record_4) __asm__("sdk_drum_import_random");
// A Shift press of encoder 0..3 on a kit with a second Shift row
// (SynthControls.cpp): moves the encoders, and Shift with them, to the other row.
// True when it did.
/// @brief A Shift press of encoder 0..3 on a kit with a second Shift row (SynthControls.cpp): moves the
///     encoders, and Shift with them, to the other row.
/// @param track Zero-based stock track index.
/// @param encoder Physical control position before parameter remapping.
/// @return Whether the gesture was handled by this path.
bool sdk_drum_shift_press(opxy::u32 track, opxy::u32 encoder) __asm__("sdk_drum_shift_press");
// The track menu's scramble: the selected track's engine as its drum check
// reads it, and the drum branch, which re-rolls an owned kit's keys.
opxy::u32 sdk_scramble_engine(opxy::u32 track) __asm__("sdk_scramble_engine");
void sdk_drum_scramble() __asm__("sdk_drum_scramble");
// A held pad's actions, as stock Drumline's (DrumSynthesisStock.cpp): the engine
// 8c0b2068 picks its held-pad page by, and M1's scramble and M4's reset of the held key.
opxy::u32 sdk_drum_held_pad_engine(opxy::u32 track) __asm__("sdk_drum_held_pad_engine");
void sdk_drum_pad_scramble(opxy::u32 key) __asm__("sdk_drum_pad_scramble");
opxy::u32 sdk_drum_pad_reset(opxy::u32 track, opxy::u32 key) __asm__("sdk_drum_pad_reset");
// The shifted key handler's pad check (8c0b2978): on an owned kit's track Shift and a
// pad hold the pad for per-key editing, as on Drumline.
opxy::u32 sdk_drum_shift_pad(opxy::u32 code) __asm__("sdk_drum_shift_pad");
}

namespace opxy { namespace platform {
/// @brief Mark a kit's engine, before its row or its number is used.
/// @param engine Its number, below 256 or a slot's.
/// @param marks DrumMark bits, added to those it has.
inline void drum_mark_engine(u32 engine, u32 marks) {
    const u32 slot = engine - kFirstModNumber;
    u8& mark = slot < sdk_mod_mark_count ? sdk_mod_marks[slot] : sdk_drum_possible[engine & 255];
    mark = static_cast<u8>(mark | marks);
}
/// @brief An engine's marks.
/// @param engine Its number.
/// @return DrumMark bits, 0 for a number that is neither below 256 nor a slot's.
inline u32 drum_marks(u32 engine) {
    if (engine < 256) return sdk_drum_possible[engine];
    const u32 slot = engine - kFirstModNumber;
    return slot < sdk_mod_mark_count ? sdk_mod_marks[slot] : 0;
}
/// @brief Whether a loadable machine's file may state these marks for its number.
/// @param marks DrumMark bits, 0 for a machine that is neither a kit nor a sample engine.
/// @param kit Whether the file is a kit's.
/// @param sample Whether it is a sample engine's.
/// @return Whether they are a kit's for a kit, one sample engine's for a sample engine, and none for anything else.
inline bool known_marks(u32 marks, bool kit, bool sample) {
    return kit      ? marks == kDrumKnown || marks == (kDrumKnown | kDrumPadMix)
           : sample ? marks == kSampleKeys || marks == kSampleOwn || marks == kSamplePads
                    : !marks;
}
/// @brief The marks of a loadable kit's own number.
/// @param engine Firmware engine assigned by this layout.
/// @return 0 for an engine that is no loadable kit's.
inline u32 drum_known(u32 engine) {
    const u32 marks = drum_marks(engine);
    return marks & kDrumKnown ? marks : 0;
}
}}
