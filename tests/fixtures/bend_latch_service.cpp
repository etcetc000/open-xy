// Bend mode (sdk/platform/opxy-1.2.1/extension/BendLatch.cpp) against doubles of stock: the Shift
// double tap counted from Shift's live state, which queued key events it takes while the
// latch is set, what it tells stock's pitch contact while a taken key is held, and where
// the message goes.
//
// Stock's addresses reach these doubles through host_stock_address: tests/test_bend_latch.py
// builds this fixture with a Stock.hpp whose `at` maps them, as the other host fixtures do.
// Prints "ok".
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "BendLatch.hpp"
#include "Stock.hpp"  // the mapped one: its `at` reaches the doubles below

using opxy::u32;
using opxy::i32;
using opxy::platform::Address;
using Time = __UINT64_TYPE__;
namespace bend = opxy::platform::bend;

namespace {

void require(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL: %s\n", what);
        std::exit(1);
    }
}

// --- Stock doubles ---
bool shift_down;
Time clock_us;
u32 fake_shift() { return shift_down ? 1 : 0; }
void fake_clock(Time* out) { *out = clock_us; }
// Which controls are held, as stock's held-key query reports them.
bool held[56];
u32 fake_held(u32 which) { return which < 56 && held[which] ? 1 : 0; }

u32 track = 5;
u32 fake_track() { return track; }
// The GUI's current screen, which stock keeps in one word.
u32 screen = 0;

// Stock's own pitch contact: every value it was given, in order, and the last one.
struct Contact { u32 track; i32 pressure; };
const u32 kLog = 256;
Contact sent_log[kLog];
u32 contacts;
u32 last_controller, last_track, last_source;
i32 last_pressure;
void fake_contact(u32 controller, u32 at_track, i32 pressure, u32 source) {
    if (contacts < kLog) sent_log[contacts] = {at_track, pressure};
    ++contacts;
    last_controller = controller;
    last_track = at_track;
    last_pressure = pressure;
    last_source = source;
}

// Stock's popup: the text, the line (0 draws it in the middle of the screen) and the count.
char popup_text[64];
u32 popup_calls, popup_line;
void fake_popup(const char* text, u32 line, u32, u32) {
    u32 n = 0;
    for (; n + 1 < sizeof popup_text && text[n]; ++n) popup_text[n] = text[n];
    popup_text[n] = 0;
    popup_line = line;
    ++popup_calls;
}
}

namespace opxy { namespace platform {
// Stock.hpp's hook: the stock functions this unit uses, as host doubles.
Address host_stock_address(Address address) {
    if (address == 0x8d51f184) return reinterpret_cast<Address>(&fake_shift);
    if (address == 0x8d4d6f14) return reinterpret_cast<Address>(&fake_track);
    if (address == 0x8d5974e0) return reinterpret_cast<Address>(&fake_contact);
    if (address == 0x8d549168) return reinterpret_cast<Address>(&fake_popup);
    if (address == 0x8d5b7d7c) return reinterpret_cast<Address>(&fake_held);
    if (address == 0x8400b9d0) return reinterpret_cast<Address>(&screen);
    require(address == 0x8d5be3a0, "an address this unit does not use");
    return reinterpret_cast<Address>(&fake_clock);
}
}}

namespace {

// One controller update with Shift in this state, `us` after the previous clock read.
void edge(bool down, Time us) {
    clock_us += us;
    shift_down = down;
    bend::tick();
}
// One controller update with Shift unchanged. 20 ms keeps every change past the shortest
// gap between contacts, so each move the ramp makes reaches stock on its own.
const Time kUpdate = 20000;
void idle() { edge(shift_down, kUpdate); }
void updates(int count) { for (int i = 0; i < count; ++i) idle(); }
// One tap: a press and a release 50 ms later, so a tap and not a hold.
void tap(Time gap) {
    edge(true, gap);
    edge(false, 50000);
}
bool key(u32 code, bool pressed) {
    const u32 event[4] = {code, pressed ? 1u : 0u, 0, 0};
    return bend::take(event);
}
}

int main() {
    // Nothing goes out before the first bend, so boot leaves stock alone.
    require(contacts == 0, "no contact at rest");
    require(!bend::latched(), "bend mode is off at boot");
    // With the latch off, both keys are stock's: press, repeat and release.
    require(!key(53, true) && !key(53, true) && !key(53, false), "- is stock's with the latch off");
    require(!key(54, true) && !key(54, false), "+ is stock's with the latch off");
    // Taps too far apart do not latch, and nothing is shown.
    tap(0);
    tap(400000);
    require(!bend::latched() && popup_calls == 0, "taps 400 ms apart do not latch");
    // The window is 200 ms between releases: 250 ms apart does not latch.
    tap(200000);
    require(!bend::latched() && popup_calls == 0, "releases 250 ms apart do not latch");
    // Two taps at the window's edge latch bend mode, and say so in the middle of the screen.
    tap(400000);
    tap(150000);
    require(bend::latched(), "releases exactly 200 ms apart latch");
    require(popup_calls == 1 && popup_line == 0 &&
                std::strcmp(popup_text, "+/- pitch bend activated") == 0,
            "the latch says it is on, in the middle of the screen");
    // Stock keeps its own use of - and + while a control is held: Metronome sets the
    // metronome, the 1-4 BAR button the bar count. Those presses are not the bend's.
    held[1] = true;
    require(!key(53, true) && !key(53, false), "Metronome keeps - from the bend");
    held[1] = false;
    held[2] = true;
    require(!key(54, true) && !key(54, false), "a control held keeps + from the bend");
    held[2] = false;
    require(contacts == 0, "no bend went out for a press stock keeps");
    // Stock's tempo page gives - and + the tempo with nothing held, so there they stay
    // stock's: no press, no release, and no bend.
    screen = 5;
    require(!key(53, true) && !key(54, true), "the tempo page keeps - and + from the bend");
    require(!key(53, false) && !key(54, false), "the tempo page keeps their releases too");
    require(contacts == 0, "no bend went out on the tempo page");
    screen = 0;
    require(key(53, true) && key(53, false), "away from the tempo page - is the bend's");
    // A keyboard key down is not a control: the bend still takes the keys.
    held[30] = true;
    require(key(53, true) && key(53, false), "- is taken with a note down");
    // A control still outranks a note: both held keeps the keys from the bend.
    held[2] = true;
    require(!key(53, true) && !key(53, false), "a control held outranks a note down");
    held[2] = false;
    held[30] = false;
    // Shift is stock's modifier too: it keeps the keys, as unmodified() has it. A Shift hold
    // longer than a tap is not a tap, so the latch stays set.
    edge(true, 0);
    require(!key(53, true), "Shift held keeps - from the bend");
    require(!key(54, true), "Shift held keeps + from the bend");
    require(!key(53, false) && !key(54, false), "Shift keeps their releases too");
    edge(false, 1000000);
    require(bend::latched(), "the Shift hold leaves the latch alone");
    require(contacts == 0, "no bend went out for a press Shift keeps");
    // A held - bends down at 600 cents a second: 20 ms is 12 cents of the 200-cent range,
    // which is -491 of the strip's 8191, on the selected track, from the controller stock's
    // own site passes, with its source byte for a bend.
    require(key(53, true), "- is taken");
    idle();
    require(contacts == 1 && last_controller == 0x860c6adc && last_track == 5 &&
                last_source == 0 && last_pressure == -491,
            "12 cents reach stock's contact");
    // It stops at the range, at the strip's full deflection.
    updates(20);
    require(last_pressure == -8191, "the bend stops at 200 cents");
    // The release ends the bend, and the latch keeps no pitch: the value glides back to 0.
    require(key(53, false), "- release is taken too");
    updates(20);
    require(last_pressure == 0 && bend::latched(), "the bend returns to 0");
    // + bends the other way and returns.
    require(key(54, true), "+ is taken");
    idle();
    require(last_pressure == 491, "+ bends up");
    require(key(54, false), "+ release is taken");
    updates(20);
    require(last_pressure == 0, "+ returns to 0");
    // A taken key is not a control: with - held as the bend's, + is the bend's too, and the
    // two keys cancel while both are down.
    require(key(53, true), "- is taken with + to come");
    idle();
    require(last_pressure == -491, "- bends before + comes");
    require(key(54, true), "+ is taken while - is held");
    idle();
    require(last_pressure == 0, "the two keys cancel");
    require(key(54, false) && key(53, false), "both releases are taken");
    // Other keys are stock's in bend mode too, and do not bend.
    require(!key(50, true) && !key(1, true), "other keys stay stock's");
    const u32 quiet = contacts;
    updates(20);
    require(contacts == quiet, "another key sends no contact");
    // The bend follows the selected track, and a track left mid-bend is cleared at once:
    // stock keeps the last value it was given, and nothing else could lower it.
    require(key(53, true), "- is taken on the first track");
    updates(20);
    require(last_track == 5 && last_pressure == -8191, "the first track is bent");
    const u32 before = contacts;
    track = 2;
    idle();
    require(contacts == before + 2, "a track change sends twice");
    require(sent_log[before].track == 5 && sent_log[before].pressure == 0,
            "the track left is cleared");
    require(last_track == 2 && last_pressure == -8191, "the new track takes the bend");
    require(key(53, false), "the release is taken on the new track");
    updates(20);
    require(last_track == 2 && last_pressure == 0, "the new track returns to 0");
    track = 5;
    // A taken press keeps its release when the latch clears during the hold, so the bend it
    // started still ends at that release.
    require(key(53, true), "- is taken again");
    updates(10);
    require(last_pressure == -4914, "200 ms is 120 cents");
    tap(100000);
    tap(100000);
    require(!bend::latched(), "the next double tap clears the latch");
    require(popup_calls == 2 && popup_line == 0 &&
                std::strcmp(popup_text, "+/- pitch bend deactivated") == 0,
            "the latch says it is off, in the middle of the screen");
    require(key(53, false), "the held press keeps its release");
    updates(20);
    require(last_pressure == 0, "the release ends the bend");
    // Off again: - is stock's, and no bend starts.
    require(!key(53, true) && !key(53, false), "- is stock's again");
    updates(20);
    require(bend::latched() == false && last_pressure == 0, "nothing bends with the latch off");
    // A long Shift hold is not a tap, so it cannot complete a double tap.
    edge(true, 0);
    edge(false, 1000000);
    tap(100000);
    require(!bend::latched(), "a hold and a tap do not latch");
    tap(100000);
    require(bend::latched(), "the next tap completes the pair");
    // A third tap does not undo the pair; the fourth starts a new one.
    tap(100000);
    require(bend::latched(), "a third tap does not undo the pair");
    tap(100000);
    require(!bend::latched(), "the fourth tap starts a new pair");
    require(popup_calls == 4, "one message for each change of the latch");
    std::puts("ok");
}
