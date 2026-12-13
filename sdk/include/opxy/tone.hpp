// A drum kit's tone offsets (SDK 1.46, resources.tonePitch on a drum kit; docs/api.md#a-kits-tone-offsets-sdk-146).
// A note player declaring tonePitch moves a tone's sound by Plan.offset semitones while the kit
// still chooses the sound by the tone's key. Stock's drum voice already scales `pitch` (render's
// last argument) by 2^(offset/12); a kit that computes its rates from its key instead reads the
// offset its voice started with here and multiplies those rates by tone_ratio_q16(offset) / 65536.
// A kit that uses `pitch` must not apply it again. Only a kit declaring tonePitch may call these:
// with a player declaring tonePitch its build links the tone_voices service, which defines
// sdk_tone_voice_offset; without one the call resolves to a stub that answers 0 (no hooks, no memory).
#pragma once
#include <opxy/types.hpp>

#if defined(__bfin__)
extern "C" opxy::i32 sdk_tone_voice_offset(opxy::u32 owner) __asm__("sdk_tone_voice_offset");
#endif

namespace opxy {
#if !defined(__bfin__)
// On the host (tests) and in the browser preview, which have no note players: 0 for every voice,
// unless a test supplies its own source.
namespace tone_detail {
typedef i32 (*Source)(u32 owner);
inline Source& preview_source() { static Source source = nullptr; return source; }
}
static inline void configure_preview_tone_offset(i32 (*source)(u32 owner)) { tone_detail::preview_source() = source; }
#endif

// The offset in semitones, -48..48, of the note the voice `owner` (render's owner argument) is
// playing: what it started with, or took at a legato retune; 0 for a note started without one.
// On the device, one call and a table read: about 10 instructions.
inline i32 tone_offset(u32 owner) {
#if defined(__bfin__)
    return sdk_tone_voice_offset(owner);
#else
    return tone_detail::preview_source() ? tone_detail::preview_source()(owner) : 0;
#endif
}

// 2^(semitones / 12) in Q16 (65536 is 1.0), for -48..48 (held there): 4096 at -48, 1048576 at +48,
// within one Q16 unit plus 1 part in 100,000.
inline u32 tone_ratio_q16(i32 semitones) {
    static const u32 kOctave[12] = {65536, 69433, 73562, 77936, 82570, 87480, 92682, 98193, 104032, 110218, 116772, 123715};
    if (semitones < -48) semitones = -48;
    if (semitones > 48) semitones = 48;
    const u32 up = static_cast<u32>(semitones + 48);
    const u32 octaves = (up * 683u) >> 13;  // up / 12 for 0..96
    return ((kOctave[up - octaves * 12u] << octaves) + 8u) >> 4;  // rounded
}
}
