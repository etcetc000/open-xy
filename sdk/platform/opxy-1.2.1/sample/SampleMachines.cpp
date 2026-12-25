/// @file

// Stock sample dispatch for every registered SDK sample engine. A matching
// engine number is not enough: the machine's registration must still be ours.
// The stubs in sample_hooks.s call these from inside stock functions.
#include "SampleMachines.hpp"
#include "DrumMachines.hpp"

/// Local name for `__UINT32_TYPE__` in sample voice playback.
using opxy::u32;
using opxy::platform::SampleMachine;

extern "C" {
u32 sdk_sample_drum_alias(u32) __asm__("sdk_sample_drum_alias");
u32 sdk_sample_note_route(u32) __asm__("sdk_sample_note_route");
u32 sdk_sample_alias(u32) __asm__("sdk_sample_alias");
}

/// @brief Look up callbacks for a registered sample-based engine.
/// @param engine Firmware engine assigned by this layout.
/// @return Borrowed pointer, null if no matching record is available.
const SampleMachine* sdk_sample_machine(u32 engine) {
    for (u32 i = 0; i < sdk_sample_machine_count; ++i) {
        const SampleMachine& m = sdk_sample_machines[i];
        if (m.engine() == engine) return m.ready() == 1 ? &m : nullptr;
    }
    return nullptr;
}

// Note-region hook, decoded by extensions_sample_note_region (sample_hooks.s).
// An owned engine on page 2 borrows the stock sampler's (2) payload and
// route: one sample played chromatically across the keyboard. On the drum
// page (7) notes map to its canonical pads.
/// Note-region hook, decoded by extensions_sample_note_region (sample_hooks.s).
enum NoteRoute : u32 { kStockRoute = 0, /**< Select stock route for sample voice playback. */
    kOwnedNearest = 1, /**< Select owned nearest for sample voice playback. */
    kOwnedDrumPads = 2, /**< Select owned drum pads for sample voice playback. */
    kOwnedSampler = 3, /**< Select owned sampler for sample voice playback. */
                       kOwnedSynthesis = 4  /**< Select owned synthesis for sample voice playback. */};
/// @brief Select the voice dispatch path for an incoming sample note.
/// @param engine Firmware engine assigned by this layout.
/// @return Value of `kOwnedSynthesis` on completion.
u32 sdk_sample_note_route(u32 engine) {
    if (sdk_drum_kit_engine(engine)) return kOwnedSynthesis;
    const u32 page = opxy::platform::sample_page(engine);
    return !page ? kStockRoute : page == 7 ? kOwnedDrumPads : kOwnedSampler;
}

// Stock's sample predicates know only stock engine IDs. Owned SDK engines
// borrow a stock payload, the sampler's (2) on page 2 and the multisampler's
// (30) on page 7; the track keeps the real engine.
/// @brief Stock's sample predicates know only stock engine IDs.
/// @return Stock page identifier used to route the sampler UI.
u32 sdk_sample_alias(u32 engine) {
    const u32 page = opxy::platform::sample_page(engine);
    return page == 2 ? 2 : page ? 30 : engine;
}

// Only the drum-page key handlers use this identity: stock ID 3 enables the
// held-pad overlay, slicing and individual pad copy/paste. Audio and sample
// loading still use the multisampler alias above. Never change the saved ID.
/// @brief Only the drum-page key handlers use this identity: stock ID 3 enables the held-pad overlay,
///     slicing and individual pad copy/paste.
/// @return Stock Drumline alias or the original engine for other pages.
u32 sdk_sample_drum_alias(u32 engine) { return opxy::platform::sample_page(engine) == 7 ? 3 : engine; }
