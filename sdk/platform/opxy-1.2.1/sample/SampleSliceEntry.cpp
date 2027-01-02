/// @file

#include "SampleMachines.hpp"
#include "Stock.hpp"
#include "StockSample.hpp"

extern "C" {
void sdk_sample_slice_octave(opxy::u32, opxy::i32) __asm__("sdk_sample_slice_octave");
opxy::u32 sdk_sample_slice_key(opxy::u32) __asm__("sdk_sample_slice_key");
}

/// Local name for `__UINT32_TYPE__` in the source clock for slice audition.
using opxy::u32;
/// Local name for `__INT32_TYPE__` in the source clock for slice audition.
using opxy::i32;
using namespace opxy::platform;

// M1 checks the selected region before entering the slicer. Its controller
// resets the keyboard octave (8c0a5944), then reads the key (8c0a5950).
// Stock drum tracks step in pairs of octaves. Owned drum-page samples can
// step by one, so the reset can move the same key twelve pads away.
/// @brief M1 checks the selected region before entering the slicer.
/// @param track Zero-based stock track index.
/// @return True when `track < kTracks && sample_page(track_engine(track)) == 7`.
static bool slice_uses_pad_key(u32 track) {
    return track < kTracks && sample_page(track_engine(track)) == 7;
}

/// @brief Track keyboard transposition during a slice audition.
/// @param track Zero-based stock track index.
/// @param octave Keyboard transposition in octaves.
void sdk_sample_slice_octave(u32 track, i32 octave) {
    if (slice_uses_pad_key(track)) return;  // reset just after resolving its source below
    stock<void(u32, i32)>(OPXY_STOCK(8d58f5b0))(track, octave);
}

/// @brief Select the source key used for the next slice tap.
/// @param track Zero-based stock track index.
/// @return Key selected for this operation.
u32 sdk_sample_slice_key(u32 track) {
    const u32 note = drum_selected_key(track);
    if (!slice_uses_pad_key(track)) return note;
    const i32 octave = stock<i32(u32)>(OPXY_STOCK(8d58f65c))(track);
    stock<void(u32, i32)>(OPXY_STOCK(8d58f5b0))(track, 0);
    return octave % 2 ? sample_drum_key(note, octave) : note;
}
