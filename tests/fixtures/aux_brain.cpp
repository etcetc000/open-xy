// Host test of the aux_brain capability's pure part (aux_brain.hpp): which tracks it maps, what a start
// remembers, and that a release sends what its start sent even after the Brain changed.
#include <cstdio>
#include <cstdlib>
#include "aux_brain.hpp"

using namespace opxy;
namespace ab = opxy::platform::aux_brain;

namespace {
void require(bool ok, const char* message) {
    if (!ok) { std::fprintf(stderr, "%s\n", message); std::exit(1); }
}

// A stand-in for stock's Brain: a transpose, changeable mid-test, counting its calls.
int shift = 0;
u32 calls = 0;
u32 last_track = 0;
u32 brain(u32 track, u32 pitch) {
    ++calls;
    last_track = track;
    return static_cast<u32>(static_cast<int>(pitch) + shift);
}

ab::Latch latch;
}

int main() {
    require(ab::kMidiTrack == 10 && ab::kCvTrack == 11, "the aux tracks moved");
    // Instrument tracks, the Brain track, the sampler-input and tape tracks: unchanged, Brain never asked.
    shift = 5;
    for (u32 track = 0; track < 16; ++track) {
        if (track == ab::kMidiTrack || track == ab::kCvTrack) continue;
        require(ab::start(latch, track, 60, brain) == 60, "a non-aux track was mapped");
        require(ab::held(latch, track, 60) == 60, "a non-aux track's release was mapped");
    }
    require(calls == 0, "the Brain was asked for a non-aux track");
    // Both aux tracks: mapped, with the track passed through.
    require(ab::start(latch, ab::kMidiTrack, 60, brain) == 65 && last_track == ab::kMidiTrack, "MIDI start");
    require(ab::start(latch, ab::kCvTrack, 48, brain) == 53 && last_track == ab::kCvTrack, "CV start");
    require(calls == 2, "one Brain call per start");
    // A chord change while held: the release still sends what the start sent.
    shift = -3;
    require(ab::held(latch, ab::kMidiTrack, 60) == 65, "MIDI release after a change");
    require(ab::held(latch, ab::kCvTrack, 48) == 53, "CV release after a change");
    require(calls == 2, "a release asked the Brain");
    // The tracks keep apart: the same source pitch on the other aux track never started.
    require(ab::held(latch, ab::kCvTrack, 60) == 60, "the latch is shared between the aux tracks");
    // A new start of the same key takes the new mapping.
    require(ab::start(latch, ab::kMidiTrack, 60, brain) == 57 && ab::held(latch, ab::kMidiTrack, 60) == 57,
            "a restart kept the old mapping");
    // A pitch never started releases as itself.
    require(ab::held(latch, ab::kMidiTrack, 61) == 61, "an unstarted release was mapped");
    // The ends of the range, and a map outside it, which sends the source pitch.
    shift = 0;
    require(ab::start(latch, ab::kMidiTrack, 0, brain) == 0 && ab::held(latch, ab::kMidiTrack, 0) == 0, "pitch 0");
    require(ab::start(latch, ab::kMidiTrack, 127, brain) == 127 && ab::held(latch, ab::kMidiTrack, 127) == 127,
            "pitch 127");
    shift = 12;
    require(ab::start(latch, ab::kCvTrack, 120, brain) == 120 && ab::held(latch, ab::kCvTrack, 120) == 120,
            "a map above 127 was sent");
    shift = -12;
    require(ab::start(latch, ab::kCvTrack, 5, brain) == 5 && ab::held(latch, ab::kCvTrack, 5) == 5,
            "a map below 0 was sent");
    // A source pitch outside 0..127 (stock's 0xff, a dropped step) passes and is never remembered.
    const u32 before = calls;
    require(ab::start(latch, ab::kMidiTrack, 255, brain) == 255 && ab::held(latch, ab::kMidiTrack, 255) == 255,
            "pitch 255");
    require(calls == before, "the Brain was asked for pitch 255");
    std::printf("ok\n");
    return 0;
}
