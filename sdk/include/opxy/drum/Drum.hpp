/// @file
// A drum kit's tone offsets (resources.tonePitch on a drum kit;
// docs/machines/drum.md#a-kits-tone-offsets). A note player declaring tonePitch moves a tone's
// sound by Plan.offset semitones while the kit still chooses the sound by the tone's key. Stock's
// drum voice already scales `pitch` (render's last argument) by 2^(offset/12); a kit that computes
// its rates from its key instead reads the offset its voice started with here and multiplies those
// rates by tone_ratio_q16(offset) / 65536. A kit that uses `pitch` must not apply it again. Only a
// kit declaring tonePitch may call these: with a player declaring tonePitch its build links the
// tone_voices service, which defines sdk_tone_voice_offset; without one the call resolves to a stub
// that answers 0 (no hooks, no memory).
#pragma once
#include <opxy/core/Types.hpp>
#include <opxy/detail/target/Tone.hpp>
#include <opxy/music/Pitch.hpp>
namespace opxy {
// The offset in semitones, -48..48, of the note the voice `owner` (render's owner argument) is
// playing: what it started with, or took at a legato retune; 0 for a note started without one.
// On the device, one call and a table read: about 10 instructions.
/// @param owner Nonzero voice identity.
/// @return The semitone displacement attached to this voice, zero without an offset.
#if defined(OPXY_SDK_V2) && !defined(OPXY_KIT_TONE_PITCH)
template <class Owner> static inline i32 tone_offset(Owner owner)
{
    static_assert(sizeof(Owner) == 0,
                  "Only a drum kit declaring resources.tonePitch can read tone_offset");
#else
inline i32 tone_offset(u32 owner)
{
#endif
    return detail::tone_offset(owner);
}

namespace drum {
/// @brief Encode the result of a kit's edit_model_parameter callback.
/// @param model Zero-based model index, 0..63. The kit must contain this model.
/// @param value New control value, 0..127.
/// @return A position or an ignored result if either input exceeds the encoding range.
/// @note Safe in any callback. The editor checks the kit's model count and slot.
constexpr u32 modelPosition(u32 model, u32 value)
{
    constexpr u32 kValuesPerModel = 128;
    constexpr u32 kMaxModels = 64;
    if (model >= kMaxModels || value >= kValuesPerModel) {
        return kMaxModels * kValuesPerModel;
    }
    return model * kValuesPerModel + value;
}
} // namespace drum
} // namespace opxy
