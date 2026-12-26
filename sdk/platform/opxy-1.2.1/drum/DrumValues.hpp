/// @file

// GUI-region decoding shared by the screen and the optional pad editor.
#pragma once
#include "DrumMachines.hpp"
#include "DrumStorage.hpp"
#include "../runtime/Stock.hpp"
#if OPXY_KIT_CONTROLS
#include "DrumKitControls.hpp"   // an ampEnvelope kit's keys (sdk_drum_kit_unpack)
#endif

namespace opxy { namespace platform {
// Stock's GUI record stores its canonical pad key at +26; the selected key
// passed by the controller can instead be the transposed parent note. The
// audio adapter also uses this canonical 53..76 pad for defaults.
/// @brief Stock's GUI record stores its canonical pad key at +26; the selected key passed by the controller
///     can instead be the transposed parent note.
/// @param track Zero-based stock track index.
/// @param key Key associated with the event.
/// @param region Playback bounds for the assigned sample.
/// @return Key selected for this operation.
inline u32 drum_canonical_key(u32 track, u32 key, const void* region) {
    const u32 stored_key = static_cast<const unsigned char*>(region)[26];
    return stored_key >= 53 && stored_key < 77 ? stored_key : stock<u32(u32, u32)>(OPXY_STOCK(8d589210))(track, key);
}
/// @brief Check the drum region values condition for selection and editing of individual kit pads.
/// @param machine Read-only drum machine borrowed for this call.
/// @param track Zero-based stock track index.
/// @param key Key associated with the event.
/// @param region Playback bounds for the assigned sample.
/// @param model Sound assigned to the selected key.
/// @param controls Current parameter bank.
/// @return Whether the drum region values check succeeded.
inline bool drum_region_values(const DrumMachine& machine, u32 track, u32 key,
                               const void* region, u8* model, u8* controls) {
    if (!region || !model || !controls) return false;
    const unsigned char* record = static_cast<const unsigned char*>(region);
    const DrumCodec codec = drum_codec(machine.model_count, machine.count);
    if (!codec.fits()) return false;   // more than 15 models with eight controls
    const u32 canonical = drum_canonical_key(track, key, region);
    machine.defaults(canonical, model, controls);
    // A pad the kit has not stored (stock's defaults, or the eight-value
    // layout of earlier SDK builds) keeps the key's defaults.
#if OPXY_KIT_CONTROLS
    // An ampEnvelope kit's key, past its amp values (DrumKitControls.cpp); any other's as before.
    if (sdk_drum_kit_unpack(machine, region, model, controls)) {} else
#endif
    if (drum_marked(record[24])) drum_unpack(static_cast<const i32*>(region) + 1, model, controls, codec);
    if (*model >= machine.model_count) machine.defaults(canonical, model, controls);
    return *model < machine.model_count;
}
}}
