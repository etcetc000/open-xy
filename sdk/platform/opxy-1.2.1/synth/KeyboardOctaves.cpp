/// @file

// Stock OS 1.2.1 keyboard octaves, published for the audio side
// (KeyboardOctaves.hpp). Linked with the octaves service, which every machine
// kind that maps keys by position uses.
#include "KeyboardOctaves.hpp"
#include "Barrier.hpp"
#include "Stock.hpp"

extern "C" {
opxy::u32 sdk_octave_store(opxy::u32, opxy::i32) __asm__("sdk_octave_store");
}
/// Fixed storage for SDK track octaves in the octave selected on each instrument.
volatile opxy::i32 sdk_track_octaves[8];

/// Local name for `__INT32_TYPE__` in the octave selected on each instrument.
using opxy::i32;
/// Local name for `__UINT32_TYPE__` in the octave selected on each instrument.
using opxy::u32;
using namespace opxy::platform;

/// @brief Publish octave during the octave selected on each instrument.
/// @param track Zero-based stock track index.
/// @param octave Keyboard transposition in octaves.
void sdk_publish_octave(u32 track, i32 octave) {
    if (track >= kTracks) return;
    sdk_track_octaves[track] = octave;
    barrier();
}

void opxy::platform::refresh_keyboard_octave(u32 track) {
    if (track >= kTracks) return;
    sdk_publish_octave(track, stock<i32(u32)>(OPXY_STOCK(8d58f65c))(track));
}

void opxy::platform::refresh_keyboard_octaves() {
    for (u32 track = 0; track < kTracks; ++track) refresh_keyboard_octave(track);
}

// 8d58f5c2: stock clamps and stores the octave on the GUI side. Read back its
// effective keyboard octave: some instrument types step by two octaves.
/// @brief 8d58f5c2: stock clamps and stores the octave on the GUI side.
/// @param track Zero-based stock track index.
/// @param octave Keyboard transposition in octaves.
/// @return Value of `result` on completion.
u32 sdk_octave_store(u32 track, i32 octave) {
    const u32 result = stock<u32(u32, i32)>(OPXY_STOCK(8d58573c))(track, octave);
    refresh_keyboard_octave(track);
    return result;
}
