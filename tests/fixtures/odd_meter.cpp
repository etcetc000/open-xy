// Host checks for the OddMeter.hpp rules: played steps, effective length and scale, position
// jump and the playback-only note copy. Prints nothing on success.
#include <cstdio>

#include "NoteContainer.hpp"
#include "OddMeter.hpp"

using namespace opxy;
using namespace opxy::platform;
namespace meter = opxy::platform::odd_meter;

#define CHECK(v)                                            \
    do {                                                    \
        if (!(v)) {                                         \
            std::printf("line %d: %s\n", __LINE__, #v);     \
            return 1;                                       \
        }                                                   \
    } while (false)

namespace {

notes::Note note(i32 position, u8 pitch = 60, u32 length = 240) {
    return notes::Note{position, length, pitch, 100, 0, 0};
}

notes::Container list(notes::Note* items, u32 count) {
    notes::Container c = {};
    for (u32 i = 0; i < count; ++i) {
        c.slots[i].note = items[i];
    }
    for (u32 i = 0; i < count; ++i) {
        c.slots[i].previous = i ? static_cast<i16>(i - 1) : -1;
        c.slots[i].next = i + 1 < count ? static_cast<i16>(i + 1) : -1;
    }
    for (u32 i = count; i < notes::capacity; ++i) {
        c.slots[i].next = i + 1 < notes::capacity ? static_cast<i16>(i + 1) : -1;
    }
    c.head = count ? 0 : -1;
    c.tail = count ? static_cast<i16>(count - 1) : -1;
    c.free = count < notes::capacity ? static_cast<i16>(count) : -1;
    c.count = static_cast<i16>(count);
    return c;
}

} // namespace

int main() {
    CHECK(meter::barSteps(meter::ThreeFour) == 12);
    CHECK(meter::barSteps(meter::FourFour) == 16);
    CHECK(meter::barSteps(meter::FiveFour) == 10);
    CHECK(meter::barSteps(meter::SixEight) == 12);
    CHECK(meter::barSteps(meter::SevenEight) == 14);
    CHECK(meter::barSteps(meter::TwelveEight) == 12);
    CHECK(meter::barSteps(0) == 12 && meter::barSteps(0xff) == 16 &&
          !meter::active(meter::FourFour) && meter::active(meter::SevenEight));

    CHECK(meter::effectiveLength(64, meter::FourFour) == 64);
    CHECK(meter::effectiveLength(64, meter::ThreeFour) == 48);
    CHECK(meter::effectiveLength(64, meter::FiveFour) == 40);
    CHECK(meter::effectiveLength(64, meter::SevenEight) == 56);
    CHECK(meter::effectiveLength(12, meter::ThreeFour) == 12);
    CHECK(meter::effectiveLength(20, meter::ThreeFour) == 16);
    CHECK(meter::effectiveLength(0, meter::ThreeFour) == 0);
    CHECK(meter::effectiveLength(30, meter::SevenEight) == 28);
    CHECK(meter::effectiveLength(31, meter::SevenEight) == 28);

    CHECK(meter::effectiveScale(meter::kScaleOne, meter::FourFour) == meter::kScaleOne);
    CHECK(meter::effectiveScale(meter::kScaleOne, meter::FiveFour) == meter::kScaleHalf);
    CHECK(meter::effectiveScale(meter::kScaleOne, meter::TwelveEight) == meter::kScaleHalf);
    CHECK(meter::effectiveScale(meter::kScaleOne, meter::SevenEight) == meter::kScaleOne);
    CHECK(meter::effectiveScale(4, meter::FiveFour) == 4);

    // Position jump: played steps stay, dropped steps go to the next bar start.
    const i32 s = static_cast<i32>(meter::kStepUnits);
    CHECK(meter::jumpPosition(0, meter::SevenEight) == 0);
    CHECK(meter::jumpPosition(13 * s, meter::SevenEight) == 13 * s);
    CHECK(meter::jumpPosition(14 * s, meter::SevenEight) == 16 * s);
    CHECK(meter::jumpPosition(15 * s + 100, meter::SevenEight) == 17 * s + 100);
    CHECK(meter::jumpPosition(30 * s, meter::SevenEight) == 32 * s);
    CHECK(meter::jumpPosition(29 * s + 5, meter::SevenEight) == 29 * s + 5);
    CHECK(meter::jumpPosition(12 * s, meter::ThreeFour) == 16 * s);
    CHECK(meter::jumpPosition(28 * s, meter::ThreeFour) == 32 * s);
    CHECK(meter::jumpPosition(10 * s, meter::FiveFour) == 16 * s);
    CHECK(meter::jumpPosition(14 * s, meter::FourFour) == 14 * s);
    CHECK(meter::jumpPosition(14 * s, 0xff) == 14 * s);

    // 3/4: keep steps 0..11 of each bar, drop 12..15; positions are unchanged.
    notes::Note in[6] = {
        note(0, 60), note(11 * 480, 61), note(12 * 480, 62),
        note(16 * 480, 63), note(27 * 480, 64), note(28 * 480, 65),
    };
    notes::Container source = list(in, 6);
    notes::Container out = {};
    CHECK(meter::project(source, meter::ThreeFour, out));
    CHECK(out.count == 4);
    CHECK(out.slots[0].note.position == 0 && out.slots[0].note.pitch == 60);
    CHECK(out.slots[1].note.position == 11 * 480 && out.slots[1].note.pitch == 61);
    CHECK(out.slots[2].note.position == 16 * 480 && out.slots[2].note.pitch == 63);
    CHECK(out.slots[3].note.position == 27 * 480 && out.slots[3].note.pitch == 64);
    bool used[notes::capacity];
    CHECK(notes::valid(out, used));

    // 5/4: 10 steps; bar 2 step 1 stays at 16, step 9 stays at 25.
    notes::Note five[3] = {note(9 * 480, 70), note(10 * 480, 71), note(25 * 480, 72)};
    notes::Container fivein = list(five, 3);
    CHECK(meter::project(fivein, meter::FiveFour, out));
    CHECK(out.count == 2);
    CHECK(out.slots[0].note.pitch == 70 && out.slots[0].note.position == 9 * 480);
    CHECK(out.slots[1].note.pitch == 72 && out.slots[1].note.position == 25 * 480);

    // 7/8: 14 steps.
    notes::Note seven[3] = {note(13 * 480, 80), note(14 * 480, 81), note(30 * 480, 82)};
    notes::Container sevenin = list(seven, 3);
    CHECK(meter::project(sevenin, meter::SevenEight, out));
    CHECK(out.count == 1 && out.slots[0].note.pitch == 80);

    // 4/4 is left untouched.
    CHECK(!meter::project(source, meter::FourFour, out));
    return 0;
}
