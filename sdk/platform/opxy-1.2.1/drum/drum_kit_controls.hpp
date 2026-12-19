/// @file

// The drum-kit controls (SDK 1.23; trackEnvelope SDK 1.44): resources.padVolume,
// padRandom, ampEnvelope and trackEnvelope, each asked for on its own by a kit without
// padMix. What they store in a key's pad record, the build's table of kits declaring
// them (sdk_drum_kits, built at startup from their records, machine_tables.cpp) and the
// GUI entry points
// drum_kit_controls.cpp defines (the kit_controls profile service).
//
// The shared GUI units reach those entry points only through calls compiled with
// OPXY_KIT_CONTROLS, which native.py defines for every SDK unit of a build with such
// a kit; every other build compiles them as before. Each call answers for the kit it
// is given, so a kit without the controls plays and edits as it does without them.
// A browser selection of such a build that leaves every such kit out resolves the
// entry points to kit_absent, which answers 0: a kit without the controls
// (native.service_fallbacks). A kit's voice adapter takes the audio side from
// drum_kit_voice.hpp.
#pragma once
#include <opxy/types.hpp>
#include "drum_machines.hpp"
#include "drum_storage.hpp"

namespace opxy { namespace platform {
// A kit's choice of them, one bit each.
const u32 kKitVolume = 1, /**< Profile constant for kit volume in selection and editing of individual kit pads. */
    kKitRandom = 2, /**< Profile constant for kit random in selection and editing of individual kit pads. */
    kKitAmp = 4, /**< Profile constant for kit amp in selection and editing of individual kit pads. */
    kKitTrack = 8; /**< Profile constant for kit track in selection and editing of individual kit pads. */

// trackEnvelope: M2 is the synth ADSR page (0x18) instead of the drum sampler's amp
// page, and its four values (track words 8..11: attack, decay, sustain, release) shape
// every voice of the track, on stock's synth curves (drum_kit_voice.hpp DrumKitVoice::
// adsr). Nothing is kept per key. Not with ampEnvelope.

// padVolume: the key's level, stock's signed whole-dB byte at +0x1d
// (drum_storage.hpp kDrumLevel), -30..+20 in 1 dB steps as stock's own pad
// editor offers it (8d4d60d8), exported by presets as the region's `gain`. Stock's
// payload builder puts it in word 7 as Q27 with 0 dB unity (kDrumGainWord). As a
// Shift choice, dB + 30: 0..50, 30 the unity.
const i32 kKitVolumeFloor = -30, /**< Profile constant for kit volume floor in selection and editing of individual kit pads. */
    kKitVolumeCeiling = 20; /**< Profile constant for kit volume ceiling in selection and editing of individual kit pads. */
/// @brief Resolve kit volume for selection and editing of individual kit pads.
/// @param db Gain expressed in decibels.
/// @return Kit volume in the representation used by selection and editing of individual kit pads.
static inline i32 kit_volume(i32 db) {
    return db < kKitVolumeFloor ? kKitVolumeFloor : db > kKitVolumeCeiling ? kKitVolumeCeiling : db;
}
/// @brief Resolve kit volume choice for selection and editing of individual kit pads.
/// @param db Gain expressed in decibels.
/// @return Kit volume choice in the representation used by selection and editing of individual kit pads.
static inline u32 kit_volume_choice(i32 db) { return static_cast<u32>(kit_volume(db) - kKitVolumeFloor); }

// padRandom: the key's random, stock Drumline's pad word +0x14 (kDrumPadWord) as
// Q31, set in 1% steps and exported by presets as the region's `random` (word >> 16).
// Stock delivers max(word, 0) as payload word 6. As a Shift choice, its percent.
/// PadRandom: the key's random, stock Drumline's pad word +0x14 (kDrumPadWord) as Q31, set in 1% steps and
///     exported by presets as the region's random (word >> 16).
const i32 kKitRandomStep = 0x7fffffff / 100;
/// @brief Resolve kit random choice for selection and editing of individual kit pads.
/// @param word 32-bit field in firmware order.
/// @return The encoded result `word <= 0 ? 0 : (static_cast<u32>(word >> 16) * 100 + 16383) >> 15`.
static inline u32 kit_random_choice(i32 word) {
    return word <= 0 ? 0 : (static_cast<u32>(word >> 16) * 100 + 16383) >> 15;
}
/// How far a full random moves each control of a hit, in 0..127 steps either way.
const i32 kKitRandomReach = 32;

// ampEnvelope: a key's amp envelope, M2's start, attack, hold and decay (track
// words 8..11), one value in the low half of each of its four parameter words as
// its top 15 bits plus one; 0 is unset and reads as the kit's default. Projects
// save the pad record raw (8d598e68) and stock's pad and track copies move it whole
// (8d581e50), so the values follow the key; a preset keeps the top halves only
// (>> 16 out, << 16 in), and its keys play the kit's defaults. Stock copies the
// words whole into payload words 1..4 (8d5ad70a..718). drum_pack leaves the low
// halves zero and drum_unpack refuses others, so an ampEnvelope kit's keys are read
// through kit_amp_unpack and kept across a pack (drum_kit_keep, drum_kit_restore).
/// AmpEnvelope: a key's amp envelope, M2's start, attack, hold and decay (track words 8..11), one value in
///     the low half of each of its four parameter words as its top 15 bits plus one; 0 is unset and reads as
///     the kit's default.
const u32 kKitAmpValues = 4;
static_assert(kKitAmpValues == kDrumStorageWords, "Each stored word keeps one amp value");
/// @brief Resolve kit amp for selection and editing of individual kit pads.
/// @param word 32-bit field in firmware order.
/// @param fallback Replacement if the requested value is unavailable.
/// @return Kit amp in the representation used by selection and editing of individual kit pads.
static inline i32 kit_amp(i32 word, i32 fallback) {
    const u32 low = static_cast<u32>(word) & 65535u;
    return low && low <= 32768u ? static_cast<i32>((low - 1) << 16) : fallback;
}
/// @brief Resolve kit amp store for selection and editing of individual kit pads.
/// @param word 32-bit field in firmware order.
/// @param value Source value in the caller's representation.
/// @return Kit amp store in the representation used by selection and editing of individual kit pads.
static inline i32 kit_amp_store(i32 word, i32 value) {
    const u32 q = value < 0 ? 0u : static_cast<u32>(value) >> 16;
    return static_cast<i32>((static_cast<u32>(word) & 0xffff0000u) | (q + 1));
}
/// @brief The stored words' top halves, when every low half is an amp value (0..32768); false for any other
///     (a stock engine's full Q31 values), leaving tops untouched.
/// @param words Contiguous words in firmware order.
/// @param tops Borrowed tops for this call.
/// @return False if `!words` or a subsequent check fails.
static inline bool kit_amp_tops(const i32* words, i32* tops) {
    if (!words) return false;
    for (u32 i = 0; i < kDrumStorageWords; ++i)
        if ((static_cast<u32>(words[i]) & 65535u) > 32768u) return false;
    for (u32 i = 0; i < kDrumStorageWords; ++i) tops[i] = static_cast<i32>(static_cast<u32>(words[i]) & 0xffff0000u);
    return true;
}
/// @brief Check the kit amp unpack condition for selection and editing of individual kit pads.
/// @param words Contiguous words in firmware order.
/// @param model Sound assigned to the selected key.
/// @param controls Current parameter bank.
/// @param codec Read-only drum codec borrowed for this call.
/// @return Whether the kit amp unpack check succeeded.
static inline bool kit_amp_unpack(const i32* words, u8* model, u8* controls, const DrumCodec& codec) {
    i32 tops[kDrumStorageWords];
    return kit_amp_tops(words, tops) && drum_unpack(tops, model, controls, codec);
}

/// A kit declaring any of them: its engine, its bits and, with ampEnvelope, its default amp words 8..11 (its
///     init preset's amp attack, decay, sustain and release << 16, which M2 names start, attack, hold and
///     decay).
struct DrumKit {
    /// Stable lookup key within the owning registry.
    const char* id;
    /// The words delivered with the current callback.
    u32 controls;
    /// Stock envelope or gain captured for the current hit.
    const i32* amp;
    /// @brief Firmware machine number in the current selection.
    /// @return Engine in the representation used by selection and editing of individual kit pads.
    u32 engine() const { return static_cast<u32>(reinterpret_cast<__UINTPTR_TYPE__>(id)); }
    /// @brief Resolve amp default for selection and editing of individual kit pads.
    /// @param i Zero-based iteration position.
    /// @return The encoded result `amp && i < kKitAmpValues ? amp[i] : 0`.
    i32 amp_default(u32 i) const { return amp && i < kKitAmpValues ? amp[i] : 0; }
    /// @brief What Shift and the encoder at a position (0..3) set beside DrumMachine::shift: the key's
    ///     volume on the third (with groups in the choke group's place), its random on the fourth; 0 for a
    ///     position the kit leaves to DrumMachine::shift.
    /// @param position Offset in the current sequence.
    /// @return Shift with an explicit zero fallback.
    u32 shift(u32 position) const {
        if (position == 3 && (controls & kKitRandom)) return kKitRandom;
        if (position == 2 && (controls & kKitVolume)) return kKitVolume;
        return 0;
    }
};
}}

extern "C" {
/// @return Linker-supplied address for selection and editing of individual kit pads.
extern const opxy::platform::DrumKit* sdk_drum_kits __asm__("sdk_drum_kits");
/// @return Linker-supplied address for selection and editing of individual kit pads.
extern opxy::u32 sdk_drum_kit_count __asm__("sdk_drum_kit_count");
// A kit's row, or null for a kit without the controls.
const opxy::platform::DrumKit* sdk_drum_kit(opxy::u32 engine) __asm__("sdk_drum_kit");
// drum_values.hpp drum_region_values: an ampEnvelope kit's key, unpacked past its amp
// values when marked (else left at its defaults), and true; false for any other kit.
bool sdk_drum_kit_unpack(const opxy::platform::DrumMachine& machine, const void* region, opxy::u8* model,
                         opxy::u8* controls) __asm__("sdk_drum_kit_unpack");
// Whether a pack of this key keeps its low halves: an ampEnvelope kit's key it has
// marked, whose halves are amp values.
bool sdk_drum_kit_keeps(const opxy::platform::DrumMachine& machine, const void* region) __asm__("sdk_drum_kit_keeps");
// A key a kit with the controls marks for the first time (an edit, a scramble): its
// level 0 dB (padVolume) and its random none (padRandom), as it played unmarked.
void sdk_drum_kit_setup(const opxy::platform::DrumMachine& machine, void* region) __asm__("sdk_drum_kit_setup");
// sdk_drum_edit's Shift turn at a position (0..3): true when the kit sets something
// there (the key's volume or random), which it then edited and published.
bool sdk_drum_kit_edit(const opxy::platform::DrumMachine& machine, opxy::u32 track, opxy::u32 key, void* region,
                       opxy::u32 position, opxy::i32 delta, opxy::u8 model, const opxy::u8* controls)
    __asm__("sdk_drum_kit_edit");
// A kit screen's Shift cell at a position (0..3): true when the kit sets something
// there, with its choice (the key's volume as dB + 30, or its random's percent), its
// title and its value's text (16 bytes).
bool sdk_drum_kit_readout(opxy::u32 track, opxy::u32 position, opxy::u8* choice, const char** title, char* value)
    __asm__("sdk_drum_kit_readout");
// Once a GUI frame (sdk_sample_gui_tick): M2's amp words follow the selected key of
// an ampEnvelope kit, and M2's edits go to that key.
void sdk_drum_amp_tick() __asm__("sdk_drum_amp_tick");
}

namespace opxy { namespace platform {
// A pack clears the stored words' low halves: an ampEnvelope kit's amp values, kept
// around it. A key the kit never stored may hold other halves from stock, which the
// pack then clears, so the key reads back as the kit's.
/// A pack clears the stored words' low halves: an ampEnvelope kit's amp values, kept around it.
struct DrumKitKept {
    /// Tracks whether kept applies during selection and editing of individual kit pads.
    bool kept;
    /// Upper or lower boundary of the represented range.
    i32 low[kKitAmpValues];
};
/// @brief Resolve drum kit keep for selection and editing of individual kit pads.
/// @param machine Read-only drum machine borrowed for this call.
/// @param region Playback bounds for the assigned sample.
/// @return Computed drum kit kept for this operation.
static inline DrumKitKept drum_kit_keep(const DrumMachine& machine, const void* region) {
    DrumKitKept kept;
    kept.kept = sdk_drum_kit_keeps(machine, region);
    for (u32 i = 0; i < kKitAmpValues; ++i) kept.low[i] = kept.kept ? static_cast<const i32*>(region)[1 + i] : 0;
    return kept;
}
/// @brief Handle drum kit restore during selection and editing of individual kit pads.
/// @param kept Read-only drum kit kept borrowed for this call.
/// @param region Playback bounds for the assigned sample.
static inline void drum_kit_restore(const DrumKitKept& kept, void* region) {
    if (!kept.kept) return;
    i32* words = static_cast<i32*>(region) + 1;
    for (u32 i = 0; i < kKitAmpValues; ++i)
        words[i] = static_cast<i32>((static_cast<u32>(words[i]) & 0xffff0000u) | (static_cast<u32>(kept.low[i]) & 65535u));
}
}}
