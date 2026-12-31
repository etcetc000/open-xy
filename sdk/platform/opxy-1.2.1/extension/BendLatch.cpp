/// @file
// Bend mode (BendLatch.hpp): a Shift double tap latches, and while the latch is set the
// -/+ keys are taken before stock sees them, so they do not move the keyboard's octave and
// do not transpose the recorded track. The take follows PlayerButtons.cpp: a taken press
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
// delivers its press. Shift's live state is stock's 8d51f184 (Stock.hpp shift_held).
#include "BendLatch.hpp"

#include <opxy/core/Types.hpp>

#include "../runtime/Stock.hpp"

namespace opxy {
namespace platform {
namespace bend {
namespace {
/// @brief Longest Shift press, in microseconds, that counts as a tap.
/// A longer press is a hold and cancels a pending tap.
const u32 kTapMaxUs = 250000;
/// @brief Longest gap, in microseconds, between two tap releases that toggles bend mode.
const u32 kDoubleTapUs = 200000;
/// @brief Full-pressure bend range in cents, the default preset's range.
/// Stock scales the value by the track's own range, so the bend heard follows the track,
/// not this number.
const i32 kBendRangeCents = 200;
/// @brief Bend ramp speed in cents per second.
const u32 kCentsPerSecond = 600;
/// @brief Stock's microsecond clock; it writes a full 64-bit value through its argument.
using Clock = __UINT64_TYPE__;
/// @brief Full deflection of the strip's pressure unit, as the machine API gives it (8191).
/// Stock's pitch contact and the controller argument its own dispatch site passes.
const i32 kFullPressure = 8191;
/// @brief Shortest gap in microseconds between changes sent to stock; 50 a second at most.
/// The strip sends a stream, not a burst.
const u32 kSendEveryUs = 20000;
/// @brief Repeat gap in microseconds for a held value, in case stock drops the value.
const u32 kHoldEveryUs = 100000;
/// @brief Popup line argument that draws the text in the middle of the screen.
/// Stock's short popup takes (text, line, 0, how long it shows as binary32 bits) and keeps
/// its own copy of the text, so a literal is safe. Line 0 draws in the middle (y 116);
/// line 1 keeps it in the top row over the track's reading, where a change is easy to
/// miss (y 17). Stock's renderer 0x8d5493e0 centres both across the 480-pixel row.
const u32 kPopupMiddle = 0;
/// @brief Popup show time as binary32 bits; this is one second.
const u32 kPopupSeconds = 0x3f800000u;
/// @brief Popup text shown while bend mode is on.
const char kActive[] = "+/- pitch bend activated";
/// @brief Popup text shown while bend mode is off.
const char kInactive[] = "+/- pitch bend deactivated";
/// @brief Stock's tempo page, where - and + change the tempo with no control held.
const u32 kTempoScreen = 5;
/// @brief Queued control codes of - and +, in Minus and Plus order.
const u32 kCodes[Keys] = {53, 54};
/// @brief Whether the key may bend now instead of keeping its stock job.
/// Stock gives - and + other jobs: the 1-4 BAR button makes them set the bar count, and a
/// Shift press goes to stock's shifted key handler, which this unit does not trace. So a
/// press is the bend's only when no other control and no Shift is held, as
/// ExtensionStock.cpp's unmodified() asks; keyboard keys are left out, so a bend works with
/// notes down. Stock's held-key query 0x8d5b7d7c returns 1 while a control is down.
/// Metronome needs no case of its own: its job for - and + is on stock's tempo page, where
/// the keys change the tempo, and that page keeps them while it is shown
/// (ExtensionStock.cpp's normal_controls() lists it too, as a page stock's own controls
/// act on).
/// @param key Key to test.
/// @return True when no other control or Shift is held and the tempo page is not shown.
bool freeToBend(Key key)
{
    if (word(kScreen) == kTempoScreen) {
        return false;
    }
    if (shift_held()) {
        return false;
    }
    for (u32 other = 0; other < 56; ++other) {
        if (other == kCodes[key] || (other >= 26 && other <= 49)) {
            continue;
        }
        if (stock<u32(u32)>(OPXY_STOCK(8d5b7d7c))(other)) {
            return false;
        }
    }
    return true;
}
/// @brief Each key's press as routed: to stock (its repeats and release follow), or taken.
/// A taken press is held until its release, and the bend follows only held keys.
enum Route : u8 {
    /// No press routed yet.
    Idle,
    /// Stock keeps the press, its repeats and its release.
    Stock,
    /// Bend mode keeps the press until release.
    Taken,
};
/// @brief Route of each key, indexed by Key.
Route routes[Keys];
/// @brief True while the Shift double tap has latched bend mode.
bool latch;
/// @brief Shift's held state at the previous tick, to find press edges.
bool shiftWasDown;
/// @brief True when a finished tap may still be the first of a double tap.
bool haveTap;
/// @brief Time in microseconds when the current Shift press began.
Clock pressEdge;
/// @brief Time in microseconds when the last finished tap ended.
Clock lastTap;
/// @brief Time in microseconds of the previous ramp update.
Clock lastTick;
/// @brief True after the first ramp update has set lastTick.
bool ticked;
/// @brief Time in microseconds towards the next whole cent, carried between ticks.
u32 usCarry;
/// @brief Current bend in cents, clamped to +/-kBendRangeCents.
i32 bendCents;
/// @brief Pressure last sent to stock, so only a change or a slow repeat is sent.
i32 lastPressure;
/// @brief Track the last pressure was sent on.
u32 lastTrack;
/// @brief Time in microseconds of the last pressure sent to stock.
Clock lastSend;

/// @brief Read stock's microsecond clock.
/// @return Current time in microseconds.
Clock nowUs()
{
    Clock time = 0;
    stock<void(Clock*)>(OPXY_STOCK(8d5be3a0))(&time);
    return time;
}
/// @brief Finish a Shift tap; the second inside the window toggles bend mode, the first waits.
/// @param now Time in microseconds when the tap ended.
void tapEnded(Clock now)
{
    if (haveTap && now - lastTap <= kDoubleTapUs) {
        latch = !latch;
        haveTap = false;
        stock<void(const char*, u32, u32, u32)>(OPXY_STOCK(8d549168))(
            latch ? kActive : kInactive, kPopupMiddle, 0, kPopupSeconds);
    } else {
        lastTap = now;
        haveTap = true;
    }
}
/// @brief Whether the key's press is taken and not yet released.
/// @param key Key to test.
/// @return True while bend mode holds the press.
bool down(Key key)
{
    return routes[key] == Taken;
}
/// @brief Move the bend towards the range while a key is held, and back to 0 when neither is.
/// Both directions use the same speed, so the bend glides instead of jumping.
/// @param now Time in microseconds of this update.
void ramp(Clock now)
{
    if (!ticked) {
        ticked = true;
        lastTick = now;
        return;
    }
    u32 elapsed = static_cast<u32>(now - lastTick);
    if (elapsed > 1000000) {
        elapsed = 1000000; // a long gap moves one second at most
    }
    lastTick = now;
    // A tick is often shorter than one cent's time, so the remainder is carried, not
    // dropped: without this the ramp stalls whenever the updates come fast.
    const u32 centUs = 1000000 / kCentsPerSecond;
    usCarry += elapsed;
    const i32 step = static_cast<i32>(usCarry / centUs);
    usCarry %= centUs;
    if (step == 0) {
        return;
    }
    const i32 direction = (down(Plus) ? 1 : 0) - (down(Minus) ? 1 : 0);
    if (direction) {
        bendCents += direction * step;
        if (bendCents > kBendRangeCents) {
            bendCents = kBendRangeCents;
        }
        if (bendCents < -kBendRangeCents) {
            bendCents = -kBendRangeCents;
        }
    } else if (bendCents > step) {
        bendCents -= step;
    } else if (bendCents < -step) {
        bendCents += step;
    } else {
        bendCents = 0;
    }
}
/// @brief Tell stock the bend as the strip would on the selected track.
/// Sends a value in the strip's unit with source 0 for a bend, and 0 at once on release so
/// the pitch comes back.
/// @param now Time in microseconds of this update.
void apply(Clock now)
{
    const u32 track = selected_track();
    // The bend follows the selected track, and stock keeps the last value it was given. So a
    // track left mid-bend is cleared at once; nothing else would ever lower it.
    if (track != lastTrack) {
        if (lastPressure) {
            stock<void(u32, u32, i32, u32)>(OPXY_STOCK(8d5974e0))(OPXY_STOCK(860c6adc), lastTrack,
                                                                  0, 0);
            lastPressure = 0;
        }
        lastTrack = track;
    }
    const i32 pressure = bendCents * kFullPressure / kBendRangeCents;
    if (pressure == lastPressure) {
        // The same value goes out again only while it is held, and slowly.
        if (!pressure || now - lastSend < kHoldEveryUs) {
            return;
        }
    } else if (now - lastSend < kSendEveryUs) {
        return; // a change waits for the shortest gap, so a fast ramp is a stream, not a burst
    }
    lastPressure = pressure;
    lastSend = now;
    stock<void(u32, u32, i32, u32)>(OPXY_STOCK(8d5974e0))(OPXY_STOCK(860c6adc), track, pressure, 0);
}
} // namespace
bool latched()
{
    return latch;
}
void tick()
{
    const Clock now = nowUs();
    const bool downNow = shift_held();
    if (downNow && !shiftWasDown) {
        pressEdge = now;
    } else if (!downNow && shiftWasDown) {
        if (now - pressEdge <= kTapMaxUs) {
            tapEnded(now);
        } else {
            haveTap = false; // a hold is not a tap
        }
    }
    shiftWasDown = downNow;
    ramp(now);
    apply(now);
}
bool take(const u32* event)
{
    u32 b = 0;
    while (b < Keys && kCodes[b] != event[0]) {
        ++b;
    }
    if (b == Keys) {
        return false;
    }
    // The first event of a press decides its route; repeats keep it.
    if (routes[b] == Idle && event[1]) {
        routes[b] = latch && freeToBend(static_cast<Key>(b)) ? Taken : Stock;
    }
    const bool taken = routes[b] == Taken;
    if (!event[1]) {
        routes[b] = Idle; // the release ends it, taken or not
    }
    return taken;
}
} // namespace bend
} // namespace platform
} // namespace opxy

// The extensions' router's two call sites (ExtensionStock.cpp). They exist only in a build
// with the bend_keys capability: in any other, tooling.native.service_fallbacks resolves
// both names to kit_absent, whose 0 says "not taken" and "no tick". Each definition carries
// the name the router spells (`__asm__`, ExtensionStock.cpp): `extern "C"` alone would give
// the symbol Blackfin's leading underscore, and the link would miss it.
extern "C" {
/// @brief Take a queued -/+ event for bend mode, for ExtensionStock.cpp.
/// @param event Queued key event in stock's format.
/// @return 1 when taken, 0 when stock keeps the event.
int sdkBendLatchTake(const opxy::u32* event) __asm__("sdk_bend_latch_take");
/// @brief Run one controller update tick for bend mode, for ExtensionStock.cpp.
/// @return Always 0.
int sdkBendLatchTick() __asm__("sdk_bend_latch_tick");
}
int sdkBendLatchTake(const opxy::u32* event)
{
    return opxy::platform::bend::take(event) ? 1 : 0;
}
int sdkBendLatchTick()
{
    opxy::platform::bend::tick();
    return 0;
}
