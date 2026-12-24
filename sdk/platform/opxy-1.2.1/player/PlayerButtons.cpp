/// @file

// Note players' Shift buttons: the player_buttons service, linked only with a
// player declaring resources.shiftButtons (tooling/native.py). Every other build links
// neither this unit nor its entry, and compiles Players.cpp and every player's own unit
// as it is without them.
//
// Stock's queued key dispatch (the call at 8c0b6184, Record, minus, plus and the other
// keys outside the keyboard's immediate 26..49) is one hook site, which the extensions
// service also needs. With this service the site enters sdk_buttons_key_queue here (the
// record's `symbols`, the control_keys service): a press of a claimed button with Shift
// held, while the selected track's player claims it and its page is shown with nothing
// over it (the GUI's screen is the player page's own, 8), is counted
// in that player's input (Players.hpp PlayerInput::shift_presses) and never reaches
// stock, nor do its repeats and its release. Every other event goes on as without the
// service: to the extensions' router (ExtensionStock.cpp sdk_extensions_key) in a build
// that links it, else to stock's dispatcher. A press stock received keeps its repeats
// and release with stock, even when Shift is pressed meanwhile.
#include "Players.hpp"
#include "Stock.hpp"

extern "C" {
opxy::u32 sdk_buttons_key_queue(const opxy::u32* event) __asm__("sdk_buttons_key_queue");
/// @brief The extensions' key router in a build that links it; in any other, kit_absent (startup.cpp, linked
///     in every build), as tooling.native.service_fallbacks resolves it.
/// @param event Incoming event borrowed until return.
void sdk_extensions_key(const opxy::u32* event) __asm__("sdk_extensions_key");
/// @brief Resolve kit absent for player input delivered by the GUI.
/// @return Kit absent in the representation used by player input delivered by the GUI.
int kit_absent() __asm__("kit_absent");
}

namespace opxy { namespace platform {
namespace {
/// The selected track's live or stored type (Players.cpp).
OPXY_STOCK_AT(kSelectedType, 8d57efb8);
/// Stock's queued key dispatch (event).
OPXY_STOCK_AT(kDispatch, 8c0b5d58);
/// The queue address stock loads after the call.
const u32 kQueue = 0x08023c78;
/// Byte: stock takes key input.
const u32 kInputEnabled = 0x08023c48;
/// KScreen while the player page's controller (stock's seq manager, built with mode 8) is on top; a menu or
///     overlay pushed over it sets its own mode.
const u32 kPlayerScreen = 8;
/// The buttons by opxy::player's index: minus and plus (opxy/extension.hpp keys).
const u32 kButtons = 2;
/// Profile constant for button keys in player input delivered by the GUI.
const u32 kButtonKeys[kButtons] = {53, 54};
/// Each button's press as routed: to stock (its repeats and release follow), or taken.
enum Route : u8 {
    kIdle, /**< No handoff in progress. */
        kStock, /**< Stock retains ownership. */
        kTaken /**< SDK owns the current gesture. */
};
/// Fixed storage for routes in player input delivered by the GUI.
Route routes[kButtons];

// The input of the player that takes button b now: Shift held, key input enabled, the
// player page's screen with no menu or overlay over it, the player's page shown (the last
// frame selected the Maestro page, which it replaces) on the selected track, and that
// track's player claiming b. Null otherwise.
/// @brief Resolve taker for player input delivered by the GUI.
/// @param b Right operand.
/// @return Borrowed pointer, null if no matching record is available.
volatile PlayerInput* taker(u32 b) {
    if (!shift_held() || !byte(kInputEnabled) || word(kScreen) != kPlayerScreen ||
        player_page_selected != kMaestroPage)
        return nullptr;
    const u32 track = selected_track();
    const Player* p = track < kTracks ? player_owned(stock<u32()>(kSelectedType)()) : nullptr;
    if (!p || !(p->shift_buttons >> b & 1)) return nullptr;
    void* object = player_object(track, p->vtable);
    return object ? player_input(object) : nullptr;
}

/// @brief Forward the current record for player input delivered by the GUI.
/// @param event Incoming event borrowed until return.
void forward(const u32* event) {
    typedef void Router(const u32*);
    Router* router = &sdk_extensions_key;
    Address absent = reinterpret_cast<Address>(&kit_absent);
    // The empty asm keeps the compiler from assuming two functions' addresses differ.
    __asm__("" : "+r"(router), "+r"(absent));
    if (reinterpret_cast<Address>(router) == absent) stock<Router>(kDispatch)(event);
    else router(event);
}

/// @brief Whether the service takes the event: a claimed press, or a taken press's repeat or release.
/// @param event Incoming event borrowed until return.
/// @return Whether the take button check succeeded.
bool take_button(const u32* event) {
    u32 b = 0;
    while (b < kButtons && kButtonKeys[b] != event[0]) ++b;
    if (b == kButtons) return false;
    const bool pressed = event[1] != 0;
    if (routes[b] == kIdle && pressed) {
        volatile PlayerInput* input = taker(b);
        routes[b] = input ? kTaken : kStock;
        if (input) input->shift_presses[b] = static_cast<u8>(input->shift_presses[b] + 1);
    }
    const bool taken = routes[b] == kTaken;
    if (!pressed) routes[b] = kIdle;
    return taken;
}
}
}}

/// @brief Offer shifted keys to the selected player before extension routing.
/// @param event Incoming event borrowed until return.
/// @return Value of `opxy::platform::kQueue` on completion.
opxy::u32 sdk_buttons_key_queue(const opxy::u32* event) {
    if (!opxy::platform::take_button(event)) opxy::platform::forward(event);
    // The hook's span includes stock's following R0 = queue address (ExtensionStock.cpp).
    return opxy::platform::kQueue;
}
