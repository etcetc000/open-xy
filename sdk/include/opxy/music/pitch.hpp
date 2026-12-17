#pragma once
#include <opxy/core/Types.hpp>

namespace opxy {
// 2^(semitones / 12) in Q16 (65536 is 1.0), for -48..48 (held there): 4096 at -48, 1048576 at +48,
// within one Q16 unit plus 1 part in 100,000.
inline u32 tone_ratio_q16(i32 semitones)
{
    static const u32 kOctave[12] = {65536, 69433, 73562,  77936,  82570,  87480,
                                    92682, 98193, 104032, 110218, 116772, 123715};
    if (semitones < -48) {
        semitones = -48;
    }
    if (semitones > 48) {
        semitones = 48;
    }
    const u32 up = static_cast<u32>(semitones + 48);
    const u32 octaves = (up * 683u) >> 13;                       // up / 12 for 0..96
    return ((kOctave[up - octaves * 12u] << octaves) + 8u) >> 4; // rounded
}
} // namespace opxy
