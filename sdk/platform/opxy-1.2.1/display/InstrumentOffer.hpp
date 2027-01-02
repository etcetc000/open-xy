/// @file
/// @brief Frame-local handoff from AUX track control to the GUI compositor.
#pragma once

#include <opxy/track_control/InstrumentScreen.hpp>

namespace opxy::platform {
/// A zero page declines substitution. A registered provider still gets a decision.
struct InstrumentOffer {
    core::Optional<hardware::InstrumentTrack> track; ///< Empty outside an instrument.
#ifdef OPXY_INSTRUMENT_INPUT
    bool hideTrackMenu{}; ///< Omit only the menu layer if this offer wins.
#endif
    u32 page{}; ///< Registered destination page, never supplied by machine code.
    track_control::InstrumentScreen::Selected selected{}; ///< GUI decision callback.
};
#ifdef OPXY_INSTRUMENT_INPUT
#ifdef OPXY_INSTRUMENT_MAPPING
/// @param track Zero-based instrument track.
/// @return Current per-track scramble serial, including stock engines.
u32 instrumentScramble(u32 track);
/// @param track Zero-based instrument track of the selected display.
/// @param toggle True only on a paired bank click by the current owner.
/// @param out Copy of the control table and current selection after the optional switch.
void instrumentLayout(u32 track, bool toggle, track_control::InstrumentLayout& out);
#endif
/// Held track menu layer on the current profile.
constexpr u32 kTrackMenuPage = 74;

/// Dispatch installed by the controller service. Remains empty in a subset without that service.
struct PanelDispatch {
    /// Physical key, pressed, paired edges only. True consumes the event.
    bool (*key)(u32, bool, bool){};
    /// Track, stock index, native event and physical-index flag. True consumes the movement.
    bool (*turn)(u32, u32, const i32*, bool){};

    /// Offer physical motion once before the SDK handles a sampler or kit turn.
    bool sampleTurn(u32 track, u32 encoder, const i32* values) const
    {
        return values && turn && turn(track, encoder, values, true);
    }
};
#endif
} // namespace opxy::platform

#ifdef OPXY_INSTRUMENT_INPUT
/// Optional GUI dispatch, shared by the existing key and encoder handlers.
extern "C" opxy::platform::PanelDispatch sdk_instrument_input __asm__("sdk_instrument_input");
#endif

/// Installed only while a unique AUX controller renews its display request.
extern "C" void (*sdk_instrument_screen)(opxy::u32, opxy::platform::InstrumentOffer&) __asm__(
    "sdk_instrument_screen");

/// @return True only while drawing the selected AUX page at the instrument layer.
extern "C" bool sdk_drawing_instrument __asm__("sdk_drawing_instrument");
