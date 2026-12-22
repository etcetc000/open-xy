/// @file

#pragma once
#include <opxy/telemetry.hpp>
#include "../runtime/Stock.hpp"
namespace opxy { namespace platform {
// Both stock paths obtain these blocks through 8d518d94(base, track).
// Normal synth slot2 receives the pointer as its third argument. Reject every
// other pointer; selected_track() belongs to the GUI and is not an audio owner.
/// @brief Both stock paths obtain these blocks through 8d518d94(base, track).
/// @param parameters Borrowed parameters for this call.
/// @return Synth audio track in the representation used by cross-processor delivery of audio snapshots.
inline u32 synth_audio_track(const i32* parameters) {
    const Address address = reinterpret_cast<Address>(parameters);
    OPXY_STOCK_AT(base, 84eab39c);
    const Address stride = 0xe8;
    return address >= base && address < base + 8 * stride && (address - base) % stride == 0
        ? static_cast<u32>((address - base) / stride) : 8;
}
// Only the ordinary slot2 adapter calls this while the prepared amplitude
// buffer belongs to its voice. Raw, post-track and GUI contexts leave it null.
/// @brief Only the ordinary slot2 adapter calls this while the prepared amplitude buffer belongs to its
///     voice.
/// @param parameters Borrowed parameters for this call.
/// @return Borrowed pointer, null if no matching record is available.
inline const i32* synth_prepared_amplitude(const i32* parameters) {
    return synth_audio_track(parameters)<8 ? reinterpret_cast<const i32*>(0x11903400u) : nullptr;
}
}}
