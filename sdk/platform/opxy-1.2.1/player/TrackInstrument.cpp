/// @file

// A note player's track instrument (resources.trackInstrument, SDK 1.31): the kind of
// instrument each instrument track holds, as Controls.instrument gives it. Linked only
// with the track_instrument service, which a player declaring the resource (or SDK
// 1.25 to 1.30) selects
// (tooling/native.py); every other build links neither this unit nor its hook, and
// compiles Players.cpp and every player's own units as they are without it.
//
// The GUI publishes each track's kind once per compositor frame, at the frame's first
// slot (sdk_instrument_advance, track_instrument_hooks.s, enters here in place of
// sdk_screen_advance), so note callbacks never call stock's project getters. A player
// declaring the resource compiles its own units with OPXY_PLAYER_INSTRUMENT: its calls
// to player_controls then reach sdk_instrument_controls (Players.hpp), which adds the
// kind to the controls Players.cpp builds for every player.
/// A note player's track instrument (resources.trackInstrument, SDK 1.31): the kind of instrument each
///     instrument track holds, as Controls.instrument gives it.
#define OPXY_PLAYER_INSTRUMENT 1
#include <opxy/player.hpp>
#include "ScreenOrder.hpp"
#include "Stock.hpp"

namespace opxy { namespace platform {
// Players.cpp's controls, which end before instrument, written to the first bytes of
// *into (Players.hpp, which this unit does not include).
void player_base_controls(void* object, void* into);
namespace {

// Stock's drum predicate (1 for its drum sampler, engine 3, or its drum synth, engine 4)
// on the track's engine (stock's getter). The drums service hooks that predicate's entry
// to alias an SDK kit to 4 (drum_hooks.s), so in a build with kits it answers for them
// too; without that service there are none.
/// Stock's drum predicate (1 for its drum sampler, engine 3, or its drum synth, engine 4) on the track's
///     engine (stock's getter).
OPXY_STOCK_AT(kDrumPredicate, 8d5b79f0);
/// Fixed storage for instrument published in player awareness of the selected instrument.
volatile u8 instrument_published[kTracks];

/// @brief Track instrument during player awareness of the selected instrument.
/// @param track Zero-based stock track index.
/// @return Track instrument in the representation used by player awareness of the selected instrument.
u32 track_instrument(u32 track) {
    return stock<u32(u32)>(kDrumPredicate)(track_engine(track)) ? opxy::player::DrumInstrument
                                                                 : opxy::player::OtherInstrument;
}
}
}}

extern "C" {
/// @brief Advance through eligible machine pages in the active layout.
/// @param cursor Live screen cursor used by player awareness of the selected instrument.
/// @param selected Current selection observed by the host.
/// @return Screen selected for the next draw.
opxy::u32 sdk_screen_next(opxy::platform::ScreenCursor* cursor, opxy::u32 selected) __asm__("sdk_screen_next");
opxy::u32 sdk_instrument_next(opxy::platform::ScreenCursor* cursor, opxy::u32 selected) __asm__("sdk_instrument_next");
opxy::player::Controls sdk_instrument_controls(void* object) __asm__("sdk_instrument_controls");
void sdk_instrument_controls_into(void* object, void* into) __asm__("sdk_instrument_controls_into");
}

// The track's controls (Players.cpp) with its kind of instrument: OtherInstrument on a
// track outside the eight instrument tracks. Written to the first bytes of *into, which
// a player declaring shiftButtons extends (Players.hpp), or returned.
/// @brief The track's controls (Players.cpp) with its kind of instrument: OtherInstrument on a track outside
///     the eight instrument tracks.
/// @param object Borrowed object supplied by the current stock callback.
/// @param into Borrowed into for this call.
void sdk_instrument_controls_into(void* object, void* into) {
    using namespace opxy::platform;
    player_base_controls(object, into);
    const opxy::u32 track = *reinterpret_cast<const opxy::u32*>(static_cast<const char*>(object) + 4);
    static_cast<opxy::player::Controls*>(into)->instrument =
        track < kTracks ? instrument_published[track] : opxy::player::OtherInstrument;
}
/// @brief Resolve the control mapping for the active instrument.
/// @param object Borrowed object supplied by the current stock callback.
/// @return Value of `controls` on completion.
opxy::player::Controls sdk_instrument_controls(void* object) {
    opxy::player::Controls controls;
    sdk_instrument_controls_into(object, &controls);
    return controls;
}

/// @brief Each frame's first slot publishes every track's kind, then the compositor goes on as without the
///     service (screen_order.cpp.in).
/// @param cursor Live screen cursor used by player awareness of the selected instrument.
/// @param selected Current selection observed by the host.
/// @return Value of `sdk_screen_next(cursor, selected)` on completion.
opxy::u32 sdk_instrument_next(opxy::platform::ScreenCursor* cursor, opxy::u32 selected) {
    using namespace opxy::platform;
    if (cursor->page == 0)
        for (opxy::u32 track = 0; track < kTracks; ++track)
            instrument_published[track] = static_cast<opxy::u8>(track_instrument(track));
    return sdk_screen_next(cursor, selected);
}
