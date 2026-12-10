// Bend mode (bend_latch.hpp): a Shift double tap latches, and while the latch is set the
// -/+ keys are taken before stock sees them, so they do not move the keyboard's octave and
// do not transpose the recorded track. The take follows player_buttons.cpp: a taken press
// keeps its repeats and its release even if the latch clears meanwhile. Each change of the
// latch says so in the middle of the screen, stock's short popup.
//
// The latch changes the keys' job and nothing else. It holds no pitch: while a taken key is
// down the bend ramps in cents towards the range, and when no key is down it ramps back to 0.
//
// The bend itself is stock's. Its strip dispatch loads 0x860c6adc and calls
// 0x8d5974e0(controller, track, pressure, source) (dis 0x8d5b27ee, CALL 0x8d5974e0 at
// 0x8d5b27f6), and that call moves a sounding voice of any engine by the track's own bend
// range. So the keys feed that entry the value the strip sends, and nothing here touches the
// audio board.
//
// The latch is counted here, not by an event: Shift never enters the key queue, so nothing
// delivers its press. Shift's live state is the byte at 0x0803be1c, which stock's 8d51f184
// reads (stock.hpp shift_held).
#include "bend_latch.hpp"
#include "stock.hpp"

namespace opxy { namespace platform { namespace bend {
namespace {
// A Shift press shorter than this is a tap; a longer one is a hold and cancels a pending
// tap. Two taps whose releases are no more than kDoubleTapUs apart toggle bend mode.
const u32 kTapMaxUs = 250000;
const u32 kDoubleTapUs = 200000;
// The ramp's speed, and what the strip's full pressure means here: 200 is the default
// preset's bend range. Stock scales the value by the track's own range, so the bend you
// hear follows the track, not this number.
const i32 kBendRangeCents = 200;
const u32 kCentsPerSecond = 600;
// Stock's microsecond clock; it writes a full 64-bit value through its argument.
const u32 kClock = 0x8d5be3a0;
using Clock = __UINT64_TYPE__;
// Stock's pitch contact and the controller argument its own dispatch site passes. The
// pressure is in the strip's unit, whose full deflection the machine API gives as 8191.
const u32 kContact = 0x8d5974e0, kController = 0x860c6adc;
const i32 kFullPressure = 8191;
const u32 kSendEveryUs = 20000;   // 50 a second at most: the strip sends a stream, not a burst
const u32 kHoldEveryUs = 100000;  // re-sent while held, in case stock drops the value
// Stock's short popup: (text, line, 0, how long it shows as binary32 bits). It keeps its own
// copy of the text, so a literal is safe. One second reads a line of two words. Line 0 draws
// the text in the middle of the screen; line 1 keeps it in the top row over the track's own
// reading, where a change is easy to miss. Stock's renderer 0x8d5493e0 draws the same text
// at y 116 for 0 and y 17 for 1, both centred across the 480-pixel row.
const u32 kPopup = 0x8d549168, kPopupMiddle = 0, kPopupSeconds = 0x3f800000u;
const char kActive[] = "+/- pitch bend activated";
const char kInactive[] = "+/- pitch bend deactivated";
// Stock's tempo page (kScreen), where - and + change the tempo with no control held.
const u32 kTempoScreen = 5;
// The queued control codes of - and +, in kMinus and kPlus order.
const u32 kCodes[kKeys] = {53, 54};
// Stock's held-key query, 1 while the key is down (the one unmodified() uses).
const u32 kHeld = 0x8d5b7d7c;
// Stock gives - and + other jobs: the 1-4 BAR button makes them set the bar count, and a Shift
// press goes to stock's shifted key handler, which this unit does not trace. So a press is the
// bend's only when no other control and no Shift is held, as extension_stock.cpp's unmodified()
// asks; keyboard keys are left out, so a bend works with notes down.
//
// Metronome needs no case of its own: its job for - and + is on stock's tempo page, where the
// keys change the tempo, and that page keeps them while it is shown
// (extension_stock.cpp's normal_controls() lists it too, as a page stock's own controls act on).
bool free_to_bend(Key key) {
    if (word(kScreen) == kTempoScreen) return false;
    if (shift_held()) return false;
    for (u32 other = 0; other < 56; ++other) {
        if (other == kCodes[key] || (other >= 26 && other <= 49)) continue;
        if (stock<u32(u32)>(kHeld)(other)) return false;
    }
    return true;
}
// Each key's press as routed: to stock (its repeats and release follow), or taken. A taken
// press is held until its release, and the bend follows only held keys.
enum Route : u8 { kIdle, kStock, kTaken };
Route routes[kKeys];
bool latch;
bool shift_was_down;
bool have_tap;      // a finished tap whose second tap may still come
Clock press_edge;   // when the current Shift press began
Clock last_tap;     // when the last finished tap ended
Clock last_tick;
bool ticked;
u32 us_carry;  // time towards the next whole cent, carried between ticks
i32 bend_cents;
// What the last contact said, and where, so only a change (or a slow repeat) is sent.
i32 last_pressure;
u32 last_track;
Clock last_send;

Clock now_us() {
    Clock time = 0;
    stock<void(Clock*)>(kClock)(&time);
    return time;
}
// A finished tap: the second one inside the window toggles, the first waits.
void tap_ended(Clock now) {
    if (have_tap && now - last_tap <= kDoubleTapUs) {
        latch = !latch;
        have_tap = false;
        stock<void(const char*, u32, u32, u32)>(kPopup)(latch ? kActive : kInactive,
                                                       kPopupMiddle, 0, kPopupSeconds);
    } else {
        last_tap = now;
        have_tap = true;
    }
}
// Whether the key's press is taken and not yet released.
bool down(Key key) { return routes[key] == kTaken; }
// The bend follows the keys: towards the range while one is held, back to 0 when neither
// is. Both use the same speed, so the bend glides instead of jumping.
void ramp(Clock now) {
    if (!ticked) {
        ticked = true;
        last_tick = now;
        return;
    }
    u32 elapsed = static_cast<u32>(now - last_tick);
    if (elapsed > 1000000) elapsed = 1000000;  // a long gap moves one second at most
    last_tick = now;
    // A tick is often shorter than one cent's time, so the remainder is carried, not
    // dropped: without this the ramp stalls whenever the updates come fast.
    const u32 cent_us = 1000000 / kCentsPerSecond;
    us_carry += elapsed;
    const i32 step = static_cast<i32>(us_carry / cent_us);
    us_carry %= cent_us;
    if (step == 0) return;
    const i32 direction = (down(kPlus) ? 1 : 0) - (down(kMinus) ? 1 : 0);
    if (direction) {
        bend_cents += direction * step;
        if (bend_cents > kBendRangeCents) bend_cents = kBendRangeCents;
        if (bend_cents < -kBendRangeCents) bend_cents = -kBendRangeCents;
    } else if (bend_cents > step) {
        bend_cents -= step;
    } else if (bend_cents < -step) {
        bend_cents += step;
    } else {
        bend_cents = 0;
    }
}
// Tells stock the bend as the strip would: a value in the strip's unit on the selected
// track, source 0 for a bend, and 0 at once on release so the pitch comes back.
void apply(Clock now) {
    const u32 track = selected_track();
    // The bend follows the selected track, and stock keeps the last value it was given. So a
    // track left mid-bend is cleared at once; nothing else would ever lower it.
    if (track != last_track) {
        if (last_pressure) {
            stock<void(u32, u32, i32, u32)>(kContact)(kController, last_track, 0, 0);
            last_pressure = 0;
        }
        last_track = track;
    }
    const i32 pressure = bend_cents * kFullPressure / kBendRangeCents;
    if (pressure == last_pressure) {
        // The same value goes out again only while it is held, and slowly.
        if (!pressure || now - last_send < kHoldEveryUs) return;
    } else if (now - last_send < kSendEveryUs) {
        return;  // a change waits for the shortest gap, so a fast ramp is a stream, not a burst
    }
    last_pressure = pressure;
    last_send = now;
    stock<void(u32, u32, i32, u32)>(kContact)(kController, track, pressure, 0);
}
}
bool latched() { return latch; }
void tick() {
    const Clock now = now_us();
    const bool down_now = shift_held();
    if (down_now && !shift_was_down) {
        press_edge = now;
    } else if (!down_now && shift_was_down) {
        if (now - press_edge <= kTapMaxUs) tap_ended(now);
        else have_tap = false;  // a hold is not a tap
    }
    shift_was_down = down_now;
    ramp(now);
    apply(now);
}
bool take(const u32* event) {
    u32 b = 0;
    while (b < kKeys && kCodes[b] != event[0]) ++b;
    if (b == kKeys) return false;
    // The first event of a press decides its route; repeats keep it.
    if (routes[b] == kIdle && event[1]) routes[b] = latch && free_to_bend(static_cast<Key>(b)) ? kTaken : kStock;
    const bool taken = routes[b] == kTaken;
    if (!event[1]) routes[b] = kIdle;  // the release ends it, taken or not
    return taken;
}
}}}

// The extensions' router's two call sites (extension_stock.cpp). They exist only in a build
// with the bend_keys capability: in any other, tooling.native.service_fallbacks resolves
// both names to kit_absent, whose 0 says "not taken" and "no tick". Each definition carries
// the name the router spells (`__asm__`, extension_stock.cpp): `extern "C"` alone would give
// the symbol Blackfin's leading underscore, and the link would miss it.
int sdk_bend_latch_take(const opxy::u32* event) __asm__("sdk_bend_latch_take");
int sdk_bend_latch_tick() __asm__("sdk_bend_latch_tick");
int sdk_bend_latch_take(const opxy::u32* event) {
    return opxy::platform::bend::take(event) ? 1 : 0;
}
int sdk_bend_latch_tick() {
    opxy::platform::bend::tick();
    return 0;
}
