/// @file

// The aux_brain capability (docs/extensions.md#aux-brain): stock's Brain on the MIDI and CV aux tracks'
// note starts, live and sequenced, as stock maps the instrument tracks' (AuxBrain.hpp). Entered from
// aux_brain_hooks.s on the GUI and controller path, where stock starts and releases every note.
#include "AuxBrain.hpp"
#include "Stock.hpp"

extern "C" {
/// @brief Start Brain processing for an eligible auxiliary assignment.
/// @param track Zero-based stock track index.
/// @param pitch Note or increment provided by the caller.
/// @return Result of triggering the latched controller.
opxy::u32 sdk_aux_brain_start(opxy::u32 track, opxy::u32 pitch) __asm__("sdk_aux_brain_start");
/// @brief Test for an active Brain gesture on the auxiliary track.
/// @param track Zero-based stock track index.
/// @param pitch Note or increment provided by the caller.
/// @return Whether this track and pitch still own the latch.
opxy::u32 sdk_aux_brain_held(opxy::u32 track, opxy::u32 pitch) __asm__("sdk_aux_brain_held");
}

namespace {
using namespace opxy;
namespace brain = opxy::platform::aux_brain;

// 8d58c250: stock's Brain map, (track, pitch, two flag bytes) -> pitch. Flags {0, 0} are what its
// per-tick remap of the instrument tracks' held notes passes (8d58c4e4): the key's transpose, then the
// chord's or the scale's snap. With no Brain set it returns the pitch unchanged. The track is not read.
/// 8d58c250: stock's Brain map, (track, pitch, two flag bytes) -> pitch.
OPXY_STOCK_AT(kBrainMap, 8d58c250);

/// Track and pitch held by the auxiliary controller.
brain::Latch latch;

/// @brief Call the firmware implementation of brain through the current profile.
/// @param track Zero-based stock track index.
/// @param pitch Note or increment provided by the caller.
/// @return Stock brain in the representation used by the Brain auxiliary controller.
u32 stock_brain(u32 track, u32 pitch) {
    unsigned char flags[2] = {0, 0};
    return platform::stock<u32(u32, u32, unsigned char*)>(kBrainMap)(track, pitch, flags);
}
}

/// @brief 8d595a3c: the note start's source pitch, before stock's project transpose (8d58c418) at 8d595a40.
/// @param track Zero-based stock track index.
/// @param pitch Note or increment provided by the caller.
/// @return Result of triggering the latched controller.
u32 sdk_aux_brain_start(u32 track, u32 pitch) {
    return brain::start(latch, track, pitch, stock_brain);
}

/// @brief 8d59554c (a release) and 8d59285e (a retrigger's cut of the held note): the pitch its start sent.
/// @param track Zero-based stock track index.
/// @param pitch Note or increment provided by the caller.
/// @return Whether this track and pitch still own the latch.
u32 sdk_aux_brain_held(u32 track, u32 pitch) {
    return brain::held(latch, track, pitch);
}
