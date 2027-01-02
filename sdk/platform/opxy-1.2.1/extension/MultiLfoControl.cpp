/// @file
/// Four LFOs on the instrument and Aux controllers' M4 page.
#include "MultiLfo.hpp"
#ifdef OPXY_PANEL
#include "PerformanceRuntime.hpp"
#endif
#include "Stock.hpp"

using namespace opxy;
using namespace opxy::platform;

extern "C" {
u32 sdkLfoNew(u32, u32, u32) __asm__("sdk_multi_lfo_clear_project");
u32 sdkLfoRandom(u32, u32, u32) __asm__("sdk_multi_lfo_clear_project_random");
void sdkPageTurn(void*, u32, const i32*) __asm__("sdk_page_turn");
void sdkPageAuxTurn(void*, u32, const i32*) __asm__("sdk_page_aux_turn");
/// Forward a turn to the Aux controller.
void sdkPageStockAuxTurn(void*, u32, const i32*) __asm__("sdk_page_stock_aux_turn");
/// Forward a turn to the instrument controller.
void sdkPageStockTurn(void*, u32, const i32*) __asm__("sdk_page_stock_turn");
void sdkLfoReceive(u32, u32, i32) __asm__("sdk_lfo_receive");
/// @return Placeholder for an omitted receiver. Only its address is used.
int kitAbsent() __asm__("kit_absent");
/// Receive a stock or device identity message.
void identityMessage(u32, u32, i32) __asm__("sdk_identity_receive");
/// Receive a stock or master bus message.
void masterMessage(u32, u32, i32) __asm__("sdk_master_receive");
}

namespace {
/// Stock ignores both new-project requests while a project is loading.
OPXY_STOCK_AT(kProjectLoading, 840a0528);
// Query the active Aux page, including any installed page owner. M4 alone
// does not imply an LFO on an Aux replacement.
/// Handle Shift plus encoder one only on a stock LFO page.
/// @param controller Active page owner.
/// @param position Encoder position including its alternate bank.
/// @param event Stock turn event with signed step count.
/// @param aux Whether the caller handles an Aux track.
/// @return True when the selector consumed the turn.
bool selectLfo(void* controller, u32 position, const i32* event, bool aux)
{
    if (!multi_lfo::enabled() || !controller || !event || !event[1] || (position != 0 && position != 4)) {
        return false;
    }
    const u32 track = byte(kSelectedTrack);
    if (track >= multi_lfo::tracks || (track >= multi_lfo::instruments) != aux || !shift_held()) {
        return false;
    }
    const u32* top = stock<const u32*()>(OPXY_STOCK(8c0944b0))();
    if (!top) {
        return false;
    }
    if (aux) {
        if (*top != 0x0803fb6c || word(0x0801eae4) != 3 ||
            stock<u32(void*)>(OPXY_STOCK(8c08f53c))(controller) != 0x1f) {
            return false;
        }
    } else if (*top != OPXY_STOCK(8400dff8) || word(0x080238bc) != 3) {
        return false;
    }
    const u32 step = event[1] > 0 ? 1 : multi_lfo::lfos - 1;
    const multi_lfo::Turn turn(multi_lfo::Turn::Short);
    if (!turn) {
        return true; // stock would take it for its own control
    }
    const u32 next = (multi_lfo::shown(track) + step) % multi_lfo::lfos;
    if (!multi_lfo::show(track, next)) {
        return false;
    }
    static char label[] = "LFO 1";
    label[4] = static_cast<char>('1' + next);
    stock<void(const char*, u32, u32, u32)>(OPXY_STOCK(8d549168))(label, 1, 0, 0x3f000000u);
    return true;
}
} // namespace

/// Preserve stock instrument turns outside the slot gesture.
/// @param controller Active page owner.
/// @param position Encoder position.
/// @param event Stock encoder event.
void sdkPageTurn(void* controller, u32 position, const i32* event)
{
#ifdef OPXY_PANEL
    // Take physical movement before stock remaps the knob (or turns on an
    // inactive LFO). Leave the AUX router and all unfocused gestures alone.
    if (controller && event && position < 8 &&
        opxy::platform::performance::instrumentTurn(position, event)) {
        return;
    }
#endif
    if (!selectLfo(controller, position, event, false)) {
        sdkPageStockTurn(controller, position, event);
    }
}

/// Leave every other turn to the Aux router and stock controller.
/// @param controller Active page owner.
/// @param position Encoder position.
/// @param event Stock encoder event.
void sdkPageAuxTurn(void* controller, u32 position, const i32* event)
{
    if (!selectLfo(controller, position, event, true)) {
        sdkPageStockAuxTurn(controller, position, event);
    }
}

/// Preserve the existing identity, master bus and stock receiver chain.
/// @param base Stock receiver context.
/// @param id Virtual parameter number.
/// @param value Encoded parameter value.
void sdkLfoReceive(u32 base, u32 id, i32 value)
{
    if (multi_lfo::receive(id, value)) {
        return;
    }
    // Personal kits may omit either receiver at selection time.
    using Receiver = void(u32, u32, i32);
    Receiver* identity = &identityMessage;
    Receiver* master = &masterMessage;
    Address absent = reinterpret_cast<Address>(&kitAbsent);
    __asm__("" : "+r"(identity), "+r"(master), "+r"(absent));
    if (reinterpret_cast<Address>(identity) != absent) {
        identity(base, id, value);
    } else if (reinterpret_cast<Address>(master) != absent) {
        master(base, id, value);
    } else {
        stock<Receiver>(OPXY_STOCK(8d50eb8c))(base, id, value);
    }
}

/// Clear background slots after stock accepts a new project, on builds without track control.
/// @param a First stock argument, forwarded unchanged.
/// @param b Second stock argument, forwarded unchanged.
/// @param c Third stock argument, forwarded unchanged.
/// @return Stock project initialization result.
u32 sdkLfoNew(u32 a, u32 b, u32 c)
{
    const bool clear = !word(kProjectLoading);
    const u32 result = stock<u32(u32, u32, u32)>(OPXY_STOCK(8d588114))(a, b, c);
    if (clear) {
        multi_lfo::clear();
    }
    return result;
}

/// Clear background slots after stock accepts a random project, on builds without track control.
/// @param a First stock argument, forwarded unchanged.
/// @param b Second stock argument, forwarded unchanged.
/// @param c Third stock argument, forwarded unchanged.
/// @return Stock project initialization result.
u32 sdkLfoRandom(u32 a, u32 b, u32 c)
{
    const bool clear = !word(kProjectLoading);
    const u32 result = stock<u32(u32, u32, u32)>(OPXY_STOCK(8d588988))(a, b, c);
    if (clear) {
        multi_lfo::clear();
    }
    return result;
}
