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
const u32 kContact = 0x8d5974e0;
const u32 kController = 0x860c6adc;
const i32 kFullPressure = 8191;
const u32 kSendEveryUs = 20000;  // 50 a second at most: the strip sends a stream, not a burst
const u32 kHoldEveryUs = 100000; // re-sent while held, in case stock drops the value
// Stock's short popup: (text, line, 0, how long it shows as binary32 bits). It keeps its own
// copy of the text, so a literal is safe. One second reads a line of two words. Line 0 draws
// the text in the middle of the screen; line 1 keeps it in the top row over the track's own
// reading, where a change is easy to miss. Stock's renderer 0x8d5493e0 draws the same text
// at y 116 for 0 and y 17 for 1, both centred across the 480-pixel row.
const u32 kPopup = 0x8d549168;
const u32 kPopupMiddle = 0;
const u32 kPopupSeconds = 0x3f800000u;
const char kActive[] = "+/- pitch bend activated";
const char kInactive[] = "+/- pitch bend deactivated";
// Stock's tempo page, where - and + change the tempo with no control held.
const u32 kTempoScreen = 5;
// The queued control codes of - and +, in Minus and Plus order.
const u32 kCodes[Keys] = {53, 54};
// Stock's held-key query, 1 while the key is down (the one unmodified() uses).
const u32 kHeld = 0x8d5b7d7c;
// Stock gives - and + other jobs: the 1-4 BAR button makes them set the bar count, and a Shift
// press goes to stock's shifted key handler, which this unit does not trace. So a press is the
// bend's only when no other control and no Shift is held, as ExtensionStock.cpp's unmodified()
// asks; keyboard keys are left out, so a bend works with notes down.
//
// Metronome needs no case of its own: its job for - and + is on stock's tempo page, where the
// keys change the tempo, and that page keeps them while it is shown
// (ExtensionStock.cpp's normal_controls() lists it too, as a page stock's own controls act on).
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
        if (stock<u32(u32)>(kHeld)(other)) {
            return false;
        }
    }
    return true;
}
// Each key's press as routed: to stock (its repeats and release follow), or taken. A taken
// press is held until its release, and the bend follows only held keys.
enum Route : u8 {
    Idle,
    Stock,
    Taken,
};
Route routes[Keys];
bool latch;
bool shiftWasDown;
bool haveTap;    // a finished tap whose second tap may still come
Clock pressEdge; // when the current Shift press began
Clock lastTap;   // when the last finished tap ended
Clock lastTick;
bool ticked;
u32 usCarry; // time towards the next whole cent, carried between ticks
i32 bendCents;
// What the last contact said, and where, so only a change (or a slow repeat) is sent.
i32 lastPressure;
u32 lastTrack;
Clock lastSend;

Clock nowUs()
{
    Clock time = 0;
    stock<void(Clock*)>(kClock)(&time);
    return time;
}
// A finished tap: the second one inside the window toggles, the first waits.
void tapEnded(Clock now)
{
    if (haveTap && now - lastTap <= kDoubleTapUs) {
        latch = !latch;
        haveTap = false;
        stock<void(const char*, u32, u32, u32)>(kPopup)(latch ? kActive : kInactive, kPopupMiddle,
                                                        0, kPopupSeconds);
    } else {
        lastTap = now;
        haveTap = true;
    }
}
// Whether the key's press is taken and not yet released.
bool down(Key key)
{
    return routes[key] == Taken;
}
// The bend follows the keys: towards the range while one is held, back to 0 when neither
// is. Both use the same speed, so the bend glides instead of jumping.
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
// Tells stock the bend as the strip would: a value in the strip's unit on the selected
// track, source 0 for a bend, and 0 at once on release so the pitch comes back.
void apply(Clock now)
{
    const u32 track = selected_track();
    // The bend follows the selected track, and stock keeps the last value it was given. So a
    // track left mid-bend is cleared at once; nothing else would ever lower it.
    if (track != lastTrack) {
        if (lastPressure) {
            stock<void(u32, u32, i32, u32)>(kContact)(kController, lastTrack, 0, 0);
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
    stock<void(u32, u32, i32, u32)>(kContact)(kController, track, pressure, 0);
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
