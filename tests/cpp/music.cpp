#include <opxy/music/MidiNote.hpp>
#include <opxy/music/Euclid.hpp>
#include <opxy/music/Pitch.hpp>
#include <opxy/text/TextBuilder.hpp>

#include "require.hpp"

namespace {
using namespace opxy;
using music::euclid;
using music::MidiNote;

static_assert(sizeof(MidiNote) == 1);
static_assert(MidiNote::fromNumber(60).value().octave() == 4);
static_assert(!MidiNote::fromNumber(128));
static_assert(euclid(8, 3) == 0x49);
static_assert(euclid(8, 3, 2) == 0x25);
static_assert(euclid(32, 1, 31) == 0x80000000u);
static_assert(euclid(32, 32) == 0xffffffffu);

bool same(const char* a, const char* b)
{
    while (*a && *a == *b) {
        ++a;
        ++b;
    }
    return *a == *b;
}

void notes()
{
    using text::NoteStyle;
    using text::TextBuilder;
    for (u32 i = 0; i < 128; ++i) {
        const auto key = MidiNote::fromNumber(i);
        OPXY_REQUIRE(key && key.value().number() == i);
        OPXY_REQUIRE(key.value().pitchClass() == i % 12);
        OPXY_REQUIRE(key.value().octave() == static_cast<i32>(i / 12) - 1);
    }
    OPXY_REQUIRE(!MidiNote::fromNumber(256) && !MidiNote::fromNumber(0xffffffffu));
    char out[32]{};
    TextBuilder(out)
        .appendNoteName(MidiNote::fromNumber(0).value())
        .append(" ")
        .appendNoteName(60)
        .append(" ")
        .appendNoteName(MidiNote::fromNumber(61).value(), NoteStyle::Flat)
        .append(" ")
        .appendNoteName(127)
        .append(" ")
        .appendNoteName(128);
    OPXY_REQUIRE(same(out, "C-1 C4 Db4 G9 ?"));
}

void rhythms()
{
    OPXY_REQUIRE(!euclid(0, 1) && !euclid(33, 1) && !euclid(4, 5));
    OPXY_REQUIRE(!euclid(8, 3, 8) && !euclid(32, 1, 0xffffffffu));
    for (u32 steps = 1; steps <= 32; ++steps) {
        for (u32 pulses = 0; pulses <= steps; ++pulses) {
            for (u32 rotation = 0; rotation < steps; ++rotation) {
                u32 expected = 0;
                for (u32 i = 0; i < steps; ++i) {
                    const u32 position = (i + steps - rotation) % steps;
                    if ((position * pulses) % steps < pulses) {
                        expected |= u32{1} << i;
                    }
                }
                OPXY_REQUIRE(euclid(steps, pulses, rotation) == expected);
            }
        }
    }
}

void pitch()
{
    using music::semitoneRatioQ16;
    OPXY_REQUIRE(semitoneRatioQ16(-49) == 4096 && semitoneRatioQ16(49) == 1048576);
    OPXY_REQUIRE(semitoneRatioQ16(-12) == 32768 && semitoneRatioQ16(12) == 131072);
    OPXY_REQUIRE(semitoneRatioQ16(0) == 65536 && semitoneRatioQ16(7) == 98193);
    for (i32 offset = -48; offset <= 48; ++offset) {
        OPXY_REQUIRE(semitoneRatioQ16(offset) == tone_ratio_q16(offset));
    }
}
} // namespace

int main()
{
    notes();
    rhythms();
    pitch();
    return 0;
}
