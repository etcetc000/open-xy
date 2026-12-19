/// @file

// The aux_brain capability's pure part (aux_brain.cpp, docs/extensions.md#aux-brain): stock's Brain on the
// MIDI and CV aux tracks. A note start maps its pitch through the Brain and remembers what it sent for that
// track and source pitch; that note's release and stock's retrigger cut send the remembered pitch, so a chord
// change while a note is held never leaves a MIDI or CV note on. Bounded: two tracks of 128 bytes, no
// allocation. Host-tested (tests/test_aux_brain.py).
#pragma once
#include <opxy/types.hpp>

namespace opxy { namespace platform { namespace aux_brain {

/// Stock's track numbers, from 0: 10 the MIDI aux track, 11 the CV aux track.
const u32 kMidiTrack = static_cast<u32>(hardware::AuxId::ExternalMidi);
/// Profile constant for CV track in the Brain auxiliary controller.
const u32 kCvTrack = static_cast<u32>(hardware::AuxId::ExternalCv);

/// The pitch each aux track last sent for a source pitch, plus one; 0 for a pitch never started.
struct Latch {
    /// Fixed storage for sent in the Brain auxiliary controller.
    u8 sent[2][128];
};

/// @brief Zero-based position in the owning table.
/// @param track Zero-based stock track index.
/// @return The encoded result `track == kMidiTrack ? 0 : track == kCvTrack ? 1 : -1`.
inline int slot(u32 track) {
    return track == kMidiTrack ? 0 : track == kCvTrack ? 1 : -1;
}

// A note start on `track`: an aux track's `pitch` through `brain(track, pitch)`, which the latch keeps. A
// result outside 0..127 sends the source pitch. Any other track, or a pitch outside 0..127, passes unchanged.
/// @brief A note start on track: an aux track's pitch through brain(track, pitch), which the latch keeps.
/// @param latch Live latch used by the Brain auxiliary controller.
/// @param track Zero-based stock track index.
/// @param pitch Note or increment provided by the caller.
/// @param brain Active pitch-class mask.
/// @return Start in the representation used by the Brain auxiliary controller.
template <class Brain> u32 start(Latch& latch, u32 track, u32 pitch, Brain brain) {
    const int s = slot(track);
    if (s < 0 || pitch > 127) return pitch;
    u32 mapped = brain(track, pitch);
    if (mapped > 127) mapped = pitch;
    latch.sent[s][pitch] = static_cast<u8>(mapped + 1);
    return mapped;
}

/// @brief A held note's release (or stock's cut of it): the pitch its start sent, or pitch when none
///     started.
/// @param latch Read-only latch borrowed for this call.
/// @param track Zero-based stock track index.
/// @param pitch Note or increment provided by the caller.
/// @return Held in the representation used by the Brain auxiliary controller.
inline u32 held(const Latch& latch, u32 track, u32 pitch) {
    const int s = slot(track);
    if (s < 0 || pitch > 127 || !latch.sent[s][pitch]) return pitch;
    return latch.sent[s][pitch] - 1u;
}

}}}
