/// @file
#pragma once
#include <opxy/core/Types.hpp>
#include <opxy/detail/music/octave_q16.hpp>

namespace opxy {
// 2^(semitones / 12) in Q16 (65536 is 1.0), for -48..48 (held there): 4096 at -48, 1048576 at +48,
// within one Q16 unit plus 1 part in 100,000.
/// @param semitones Signed displacement in twelve-tone steps.
/// @return Signed semitones to a Q16 playback multiplier.
inline u32 tone_ratio_q16(i32 semitones)
{
    if (semitones < -48) {
        semitones = -48;
    }
    if (semitones > 48) {
        semitones = 48;
    }
    constexpr u32 kSemitonesPerOctave = 12u;
    const u32 up = static_cast<u32>(semitones + 48);
    const u32 octaves = (up * 683u) >> 13; // up / 12 for 0..96
    return ((music::octave_q16[up - octaves * kSemitonesPerOctave] << octaves) + 8u) >>
           4; // rounded
}
} // namespace opxy

namespace opxy::music {
/// Pitch multiplier in Q16, with 65536 at unison and 131072 one octave up.
/// @param semitones Signed offset clamped to -48 through 48.
/// @return The SDK tone ratio, within one Q16 unit plus 10 parts per million.
/// @see timestretch and chords for semitone offsets.
inline u32 semitoneRatioQ16(i32 semitones)
{
    return tone_ratio_q16(semitones);
}
} // namespace opxy::music
