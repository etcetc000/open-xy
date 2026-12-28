/// @file Four LFOs on the instrument and Aux controllers' M4 page.
#include "MultiLfo.hpp"
#include "Stock.hpp"

using namespace opxy;
using namespace opxy::platform;

extern "C" {
void sdk_page_turn(void*, u32, const i32*) __asm__("sdk_page_turn");
void sdk_page_aux_turn(void*, u32, const i32*) __asm__("sdk_page_aux_turn");
void sdk_page_stock_aux_turn(void*, u32, const i32*) __asm__("sdk_page_stock_aux_turn");
void sdk_page_stock_turn(void*, u32, const i32*) __asm__("sdk_page_stock_turn");
void sdk_lfo_receive(u32, u32, i32) __asm__("sdk_lfo_receive");
int kit_absent() __asm__("kit_absent");
void identity_message(u32, u32, i32) __asm__("sdk_identity_receive");
void master_message(u32, u32, i32) __asm__("sdk_master_receive");
}

namespace {
// Query the active Aux page, including any installed page owner. M4 alone
// does not imply an LFO on an Aux replacement.
bool select_lfo(void* controller, u32 position, const i32* event, bool aux) {
    if (!controller || !event || !event[1] || (position != 0 && position != 4)) return false;
    const u32 track = byte(kSelectedTrack);
    if (track >= multi_lfo::tracks || (track >= multi_lfo::instruments) != aux || !shift_held()) return false;
    const u32* top = stock<const u32*()>(OPXY_STOCK(8c0944b0))();
    if (!top) return false;
    if (aux) {
        if (*top != 0x0803fb6c || word(0x0801eae4) != 3 ||
            stock<u32(void*)>(OPXY_STOCK(8c08f53c))(controller) != 0x1f) return false;
    } else if (*top != OPXY_STOCK(8400dff8) || word(0x080238bc) != 3) return false;
    const u32 step = event[1] > 0 ? 1 : multi_lfo::lfos - 1;
    const u32 next = (multi_lfo::shown(track) + step) % multi_lfo::lfos;
    if (!multi_lfo::show(track, next)) return false;
    static char label[] = "LFO 1";
    label[4] = static_cast<char>('1' + next);
    stock<void(const char*, u32, u32, u32)>(OPXY_STOCK(8d549168))(label, 1, 0, 0x3f000000u);
    return true;
}
}

/// Preserve stock instrument turns outside the slot gesture.
void sdk_page_turn(void* controller, u32 position, const i32* event) {
    if (!select_lfo(controller, position, event, false)) sdk_page_stock_turn(controller, position, event);
}

/// Leave every other turn to the Aux router and stock controller.
void sdk_page_aux_turn(void* controller, u32 position, const i32* event) {
    if (!select_lfo(controller, position, event, true)) sdk_page_stock_aux_turn(controller, position, event);
}

/// Preserve the existing identity, master bus and stock receiver chain.
void sdk_lfo_receive(u32 base, u32 id, i32 value) {
    if (multi_lfo::receive(id, value)) return;
    // Personal kits may omit either receiver at selection time.
    using Receiver = void(u32, u32, i32);
    Receiver* identity = &identity_message;
    Receiver* master = &master_message;
    Address absent = reinterpret_cast<Address>(&kit_absent);
    __asm__("" : "+r"(identity), "+r"(master), "+r"(absent));
    if (reinterpret_cast<Address>(identity) != absent) identity(base, id, value);
    else if (reinterpret_cast<Address>(master) != absent) master(base, id, value);
    else stock<Receiver>(OPXY_STOCK(8d50eb8c))(base, id, value);
}
