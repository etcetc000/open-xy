/// @file
/// Four LFOs on the instrument and Aux controllers' M4 page.
#include "MultiLfoInternal.hpp"
#include "Stock.hpp"

using namespace opxy;
using namespace opxy::platform;

extern "C" {
/// @return Whether a replacement Aux controller owns M4.
u32 sdkAuxOwnsM4(u32) __asm__("sdk_aux_owns_m4");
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
} // namespace

namespace opxy {
namespace platform {
namespace multi_lfo {
namespace page {
using namespace extensions;
/// One controller owns the menu until a tab, track, modal or project change.
u32 menuTrack = tracks;
/// Project generation which opened the menu, even when the project address is reused.
u32 generation;
/// Presses whose repeats and releases must not reach stock.
u32 held;
/// One aligned store publishes a complete frame to the display task.
volatile u32 published;

/// @return Wrapping microseconds. Only the controller may read this clock.
u32 micros()
{
    u32 clock[2] = {};
    stock<void(u32*)>(OPXY_STOCK(8d5be3a0))(clock);
    return clock[0];
}

/// @param t Selected track.
/// @return True if the stock controller is on the fourth tab.
bool fourth(u32 t)
{
    return word(t < instruments ? 0x080238bc : 0x0801eae4) == 3;
}

/// @param t Selected track.
/// @return Top instrument or shared Aux controller, or null outside normal editing.
const u32* owner(u32 t)
{
    const bool aux = t >= instruments;
    if (t >= tracks || word(kScreen) != u32(aux) || !word(OPXY_STOCK(840a0524)) ||
        word(kProjectLoading)) {
        return nullptr;
    }
    const u32* top = stock<const u32*()>(OPXY_STOCK(8c0944b0))();
    if (!top || *top != (aux ? 0x0803fb6cu : u32(OPXY_STOCK(8400dff8)))) {
        return nullptr;
    }
    if (aux && (sdkAuxOwnsM4(t) ||
                (fourth(t) && stock<u32(const u32*)>(OPXY_STOCK(8c08f53c))(top) != 31))) {
        return nullptr;
    }
    return top;
}

/// Resolve a logical slot to a physical copy. The front slot has no copy.
/// @param t Track number.
/// @param slot Logical slot index.
/// @return Copy index or copies for the front.
u32 physical(u32 t, u32 slot)
{
    for (u32 c = 0; c < copies; ++c) {
        if (holder(t, c) == slot) {
            return c;
        }
    }
    return copies;
}

/// @param t Track number.
/// @param front Current stock control values.
/// @return The four slots in menu order. An unused slot matches show()'s pristine sentinel.
LfoBank snapshot(u32 t, const Settings& front)
{
    LfoBank bank = {};
    bank.track = t;
    bank.pattern = view.current[t];
    bank.aux = t >= instruments;
    bank.selected = visible[t];
    bank.assigned = assignedZero[t];
    bank.visible = fourth(t);
    bank.menu = bank.visible && menuTrack == t && generation == word(OPXY_STOCK(840a0538));
    bank.shift = bank.menu && shift_held();
    // The holder map is already in copy order. Visit each physical slot once.
    for (u32 c = 0; c <= copies; ++c) {
        const u32 i = c == copies ? bank.selected : holder(t, c);
        if (i >= lfos) {
            continue;
        }
        const Settings& s = c == copies ? front : get(t, c);
        bank.type[i] = s.type;
        bank.enabled |= (s.on ? 1u : 0u) << i;
        if (!pristine(s)) {
            bank.assigned |= 1u << i;
        }
    }
    return bank;
}

/// Publish one aligned word. The host retains the low four bits for track ownership.
/// @param bank Current state after the edit, or an inactive page on exit.
/// @param input Consumed gesture or null for a controller tick.
void publish(const LfoBank& bank, const LfoInput* input = nullptr)
{
    const u32 frame = sdk_extension_parts.lfoPage->frame(bank, input, micros) << 4;
    published = bank.visible && frame ? frame | bank.track : 0;
}

/// @brief Preserve a type-zero assignment even if its last control is zeroed while off.
/// @param t Track number.
/// @param slot Logical slot in the bank.
/// @param type Stock oscillator type. Nonzero types already identify assigned slots.
/// @param present False only for an explicit clear.
void markAssignment(u32 t, u32 slot, u32 type, bool present)
{
    const u32 bit = 1u << slot;
    if (present && !type) {
        assignedZero[t] |= bit;
    } else {
        assignedZero[t] &= ~bit;
    }
}

/// Apply an edit to the front or a copy without moving another slot's locks.
/// @param t Track number.
/// @param bank Logical snapshot to update only after the edit succeeds.
/// @param front Current stock settings.
/// @param edit Requested slot operation.
void write(u32 t, LfoBank& bank, const Settings& front, const LfoEdit& edit)
{
    if (edit.slot >= lfos) {
        return;
    }
    const u32 bit = 1u << edit.slot;
    const u32 c = physical(t, edit.slot);
    Settings s = {};
    if (edit.action == LfoAction::Toggle) {
        if (!(bank.assigned & bit)) {
            return;
        }
        s = c == copies ? front : get(t, c);
        s.on = !s.on;
    } else if (edit.action == LfoAction::Choose) {
        if (!validType(edit.type) || (bank.aux && edit.type)) {
            return;
        }
        s.on = edit.enabled;
        s.type = edit.type;
        if (bank.aux) {
            for (u32 i = 0; i < settingWords(t); ++i) {
                s.words[i] = front.words[i];
            }
        } else {
            for (u32 i = 0; i < kLfoValues; ++i) {
                if (edit.values[i] > 32767) {
                    return;
                }
                s.words[i] = i32(edit.values[i]) << 16;
            }
        }
    } else if (edit.action != LfoAction::Clear) {
        return;
    }
    if (c == copies) {
        if (edit.slot != bank.selected) {
            return;
        }
        loadStock(t, s);
    } else if (!set(t, c, s)) {
        return;
    }
    const bool present = edit.action != LfoAction::Clear;
    markAssignment(t, edit.slot, s.type, present);
    // A menu edit touches one slot and never swaps the front. Use the values
    // just written for this frame. The next GUI tick still samples stock.
    bank.type[edit.slot] = s.type;
    bank.assigned = present ? bank.assigned | bit : bank.assigned & ~bit;
    bank.enabled = s.on ? bank.enabled | bit : bank.enabled & ~bit;
}

/// @param t Selected track.
/// @param top Active controller.
/// @param input M4, an encoder click or a turn.
/// @return Whether stock must skip the input, including a refused edit.
bool handle(u32 t, const u32* top, const LfoInput& input)
{
    const Turn turn(Turn::Short);
    if (!turn || !synchronize() || !view.count[t]) {
        return true;
    }
    Settings front = {};
    readStock(t, front);
    LfoBank bank = snapshot(t, front);
    const LfoEdit edit = sdk_extension_parts.lfoPage->control(bank, input);
    const bool shortcut = !bank.menu && input.position != lfos;
    if (shortcut) {
        if (!bank.visible || !input.shift || input.position || !(bank.assigned & (1u << bank.selected))) {
            return false;
        }
        if (edit.action == LfoAction::Stay) {
            return true; // Already off or on. Do not also turn the stock parameter.
        }
        if (edit.action != LfoAction::Toggle || edit.slot != bank.selected) {
            return false;
        }
    }
    if (edit.action == LfoAction::Stock) {
        // A lone assigned slot uses the normal M4 on/off gesture.
        if (bank.visible && !bank.menu && input.position == lfos && (bank.assigned & (1u << bank.selected))) {
            markAssignment(t, bank.selected, front.type, true);
        }
        return bank.menu;
    }
    if (edit.action == LfoAction::Menu || edit.action == LfoAction::Show) {
        if (edit.action == LfoAction::Show) {
            if (edit.slot >= lfos || !(bank.assigned & (1u << edit.slot)) || !show(t, edit.slot)) {
                return true;
            }
            markAssignment(t, edit.slot, bank.type[edit.slot], true);
        }
        if (!bank.visible) {
            // On empty entry the editor may request a front before stock initializes it.
            if (edit.action == LfoAction::Menu && !bank.assigned && edit.slot < lfos &&
                edit.slot != bank.selected) {
                show(t, edit.slot);
            }
            if (bank.aux) {
                stock<void(const u32*, u32)>(OPXY_STOCK(8c08f74c))(top, 3);
            } else {
                stock<void(u32)>(OPXY_STOCK(8c0b19c4))(3);
            }
        }
        generation = word(OPXY_STOCK(840a0538));
        menuTrack = edit.action == LfoAction::Menu ? t : tracks;
    } else if (edit.action == LfoAction::Close) {
        menuTrack = tracks;
    } else if (bank.menu || shortcut) {
        write(t, bank, front, edit);
        publish(bank, &input);
        return true;
    }
    if (fourth(t)) {
        readStock(t, front);
        publish(snapshot(t, front), &input);
    }
    return true;
}

/// @param t Selected track with a validated instrument or shared Aux owner.
/// @param pos Physical encoder index from 0 to 3.
/// @param shift Shift state at this event.
/// @return Whether the current menu or the editor's first shifted encoder can take this input.
bool acceptsEncoder(u32 t, u32 pos, bool shift)
{
    return fourth(t) && ((shift && pos == 0) ||
                         (menuTrack == t && generation == word(OPXY_STOCK(840a0538))));
}

/// @param position Encoder position including its alternate bank.
/// @param event Stock turn event.
/// @param aux Whether this turn came from the Aux controller.
/// @return True when the menu or the displayed assignment took the turn.
bool turnPage(u32 position, const i32* event, bool aux)
{
    if (!event || !event[1] || position >= 8) {
        return false;
    }
    const u32 pos = position % lfos;
    const bool shift = shift_held();
    if (menuTrack == tracks && !(shift && pos == 0)) {
        return false;
    }
    const u32 t = byte(kSelectedTrack);
    const u32* top = owner(t);
    if (!top || (t >= instruments) != aux || !acceptsEncoder(t, pos, shift)) {
        menuTrack = tracks;
        return false;
    }
    return handle(t, top, {pos, event[1], shift});
}
} // namespace page

/// Publish once per GUI update. The display task never touches mutable pattern rows.
void pageTick()
{
    if (!sdk_extension_parts.lfoPage || !enabled()) {
        return;
    }
    const u32 t = byte(kSelectedTrack);
    if (!page::fourth(t) || !page::owner(t)) {
        page::menuTrack = tracks;
        if (page::published) {
            page::publish({});
        }
        return;
    }
    prepareCaption(*sdk_extension_parts.lfoPage);
    const Turn turn(Turn::Never);
    if (turn && view.count[t]) {
        Settings front = {};
        readStock(t, front);
        const auto bank = page::snapshot(t, front);
        if (!bank.menu) {
            page::menuTrack = tracks;
        }
        page::publish(bank);
    } else if (const u32 prior = page::published) {
        // A file or sequencer task owns the rows. The controller can still advance timers.
        extensions::LfoBank held{};
        held.track = t;
        held.visible = (prior & 15) == t;
        held.retained = prior >> 4;
        page::publish(held);
    }
}

/// @param event Stock queued key and press level.
/// @param allow Whether stock would accept the gesture.
/// @return True if this editor owns the event.
bool pageKey(const u32* event, bool allow)
{
    if (!event || !sdk_extension_parts.lfoPage || !enabled()) {
        return false;
    }
    const u32 key = event[0];
    constexpr u32 kM4 = u32(hardware::Key::M4);
    if (key < kM4 || key > u32(hardware::Key::ClickWhite)) {
        return false;
    }
    const u32 bit = 1u << (key - kM4);
    if (page::held & bit) {
        if (!event[1]) {
            page::held &= ~bit;
        }
        return true;
    }
    if (!event[1] || !allow) {
        return false;
    }
    const u32 t = byte(kSelectedTrack);
    const u32* top = page::owner(t);
    if (!top) {
        return false;
    }
    const u32 pos = key == kM4 ? lfos : key - u32(hardware::Key::ClickDarkGray);
    const bool shift = shift_held();
    if (key != kM4 && !page::acceptsEncoder(t, pos, shift)) {
        return false;
    }
    if (!page::handle(t, top, {pos, 0, shift})) {
        return false;
    }
    page::held |= bit;
    return true;
}

/// @param t Track whose stock image has just finished.
/// @param canvas Clipped drawing calls valid for this frame.
/// @return False for the original Four LFOs markers.
bool drawPage(u32 t, const extensions::LfoCanvas& canvas)
{
    const auto* editor = sdk_extension_parts.lfoPage;
    if (!editor) {
        return false;
    }
    const u32 frame = page::published;
    if ((frame >> 4) && (frame & 15) == t) {
        editor->draw(t, frame >> 4, canvas);
    }
    return true;
}
} // namespace multi_lfo
} // namespace platform
} // namespace opxy

namespace {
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
    if (multi_lfo::enabled() && sdk_extension_parts.lfoPage) {
        return multi_lfo::page::turnPage(position, event, aux);
    }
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
