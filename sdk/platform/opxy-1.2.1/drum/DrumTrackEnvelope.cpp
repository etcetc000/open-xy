/// @file

// GUI role: a trackEnvelope kit's M2 page (DrumKitControls.hpp kKitTrack). Linked and
// hooked only with the track_envelope service, which such a kit selects (tooling/native.py).
//
// Stock picks M2's page in the instrument controller's page choice (8c0b1198): its M2
// case gives Drumline (engine 4) its own envelope page 9, then asks the drum predicate
// (8d5b79f0, at 8c0b127c): a drum engine gets the drum sampler's amp page 0x19, any other
// the synth ADSR page 0x18. The envelope page's frame (8d5292bc) asks it once more (at
// 8d529384) to leave out the amp tab on a drum track's filter envelope (Shift + M2). Both
// calls come here with the engine in R0: a trackEnvelope kit answers 0, as a synth does
// there, so M2 shows and draws the synth ADSR page, whose knobs write track words 8..11
// as the drum page's do. Every other engine gets stock's answer; nowhere else changes.
#include <opxy/types.hpp>
#include "DrumKitControls.hpp"
#include "Stock.hpp"

extern "C" opxy::u32 sdk_track_envelope_drum(opxy::u32 engine) __asm__("sdk_track_envelope_drum");

/// @brief Track envelope drum during per-hit gain shaping.
/// @param engine Firmware engine assigned by this layout.
/// @return Whether stock should apply its drum-specific envelope.
opxy::u32 sdk_track_envelope_drum(opxy::u32 engine) {
    using namespace opxy::platform;
    const DrumKit* kit = sdk_drum_kit(engine);
    if (kit && (kit->controls & kKitTrack)) return 0;
    return stock<opxy::u32(opxy::u32)>(OPXY_STOCK(8d5b79f0))(engine);
}
