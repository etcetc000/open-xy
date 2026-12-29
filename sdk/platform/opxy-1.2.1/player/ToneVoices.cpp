/// @file

// Notes moved by semitones, audio side: the tone_voices service, linked with a note
// player declaring resources.tonePitch (whose GUI side, TonePitch.cpp, sends the offsets); a
// drum kit declaring it reads them here (opxy/tone.hpp), or 0 from kit_absent in a build without
// such a player. Every other build links neither this unit nor its hooks (tone_voices_hooks.s
// and the profile's tone_voices hooks). Its decisions are TonePitch.hpp's.
//
// The receiver's exit for a message kind it has no handler for (8d5b1298) takes the offset
// (sdk_tone_receive); the voice manager's note-on (its call of 8d51ddc4 at 8d50e954) records it
// for the note's track and key (sdk_tone_note_on); and stock's pitch of a voice (8d51aa70, which
// computes the phase increment from the voice's key for every kind of instrument and hands it
// to 8d51a6d2 at three calls) is moved by the offset of the key it is computed for
// (sdk_tone_target): the key its hooked callers pass (sdk_tone_pitch: a voice's start, and a
// legato retune before the voice holds the new key), which the voice then keeps by its number;
// stock's renderer recomputing a sounding voice reads what the voice kept. The key and its
// release are stock's own, so a release ends exactly the voice its tone started, and the
// instrument chooses the sound by that key. A declaring kit reads its voice's offset
// (sdk_tone_voice_offset).
#include "TonePitch.hpp"
#include "Stock.hpp"

extern "C" {
opxy::platform::ToneAudio* sdk_tone_audio() __asm__("sdk_tone_audio");
void sdk_tone_adjust(void* pitch, opxy::u32 track, opxy::i32* increment) __asm__("sdk_tone_adjust");
void sdk_tone_receive(const opxy::u8* message) __asm__("sdk_tone_receive");
void sdk_tone_note_on(void* voices, opxy::u32 track, opxy::u32 key, opxy::u32 packed, opxy::u32 kind,
                      opxy::u32 manual, opxy::u32 fifth, opxy::u32 word) __asm__("sdk_tone_note_on");
void sdk_tone_target(void* pitch, opxy::u32 track, opxy::u32 flag, opxy::i32 increment, opxy::i32 glide,
                     opxy::u32 shape) __asm__("sdk_tone_target");
opxy::u32 sdk_tone_pitch(void* voice, opxy::u32 key, opxy::u32 flag) __asm__("sdk_tone_pitch");
opxy::i32 sdk_tone_voice_offset(opxy::u32 owner) __asm__("sdk_tone_voice_offset");
}

namespace opxy { namespace platform {
namespace {
/// (voices, track, key, packed, kind, manual, fifth, word): audio note-on.
OPXY_STOCK_AT(kVoiceNoteOn, 8d51ddc4);
/// (voice, key, flag): a voice's pitch for a key.
OPXY_STOCK_AT(kVoiceKeyPitch, 8d51aa70);
/// (voice + 0x74, track, flag, increment, glide, shape).
OPXY_STOCK_AT(kVoicePitch, 8d51a6d2);
/// The voice's key byte (+0x50) from its pitch state (+0x74).
const i32 kVoiceKeyFromPitch = 0x50 - 0x74;
/// Binding used on the audio processor.
ToneAudio audio;
}
}}

/// @return The player's audio state for shared note and pitch hooks.
opxy::platform::ToneAudio* sdk_tone_audio() { return &opxy::platform::audio; }

/// Apply the player's offset before either pitch setter consumes the increment.
void sdk_tone_adjust(void* pitch, opxy::u32 track, opxy::i32* increment) {
    using namespace opxy::platform;
    const opxy::u32 key = *(static_cast<const volatile opxy::u8*>(pitch) + kVoiceKeyFromPitch);
    *increment = tone_target(audio, pitch, track, key, *increment);
}

/// @brief 8d5b1298, through the receive hook, for a message of the service's kind.
/// @param message Borrowed message for this call.
void sdk_tone_receive(const opxy::u8* message) { opxy::platform::tone_receive(opxy::platform::audio, message); }

/// @brief 8d50e954: the voice manager's note-on of a track 0..7 key.
/// @param voices Number of simultaneous notes contributing to the block.
/// @param track Zero-based stock track index.
/// @param key Key associated with the event.
/// @param packed Encoded control fields in storage order.
/// @param kind Record discriminator used for dispatch.
/// @param manual Whether a physical gesture initiated the operation.
/// @param fifth Additional field in the stock calling convention.
/// @param word 32-bit field in firmware order.
void sdk_tone_note_on(void* voices, opxy::u32 track, opxy::u32 key, opxy::u32 packed, opxy::u32 kind,
                      opxy::u32 manual, opxy::u32 fifth, opxy::u32 word) {
    using namespace opxy::platform;
    tone_note_on(audio, track, key);
    stock<void(void*, opxy::u32, opxy::u32, opxy::u32, opxy::u32, opxy::u32, opxy::u32, opxy::u32)>(kVoiceNoteOn)(
        voices, track, key, packed, kind, manual, fifth, word);
}

/// @brief 8d51adf2 (a legato retune, before the voice takes the new key) and 8d51aed6 (a voice's start):
///     stock's calls of a voice's pitch for a key, which the target setter's hook reads.
/// @param voice Currently assigned voice instance.
/// @param key Key associated with the event.
/// @param flag Bit or state controlling this operation.
/// @return Value of `result` on completion.
opxy::u32 sdk_tone_pitch(void* voice, opxy::u32 key, opxy::u32 flag) {
    using namespace opxy::platform;
    audio.voice = static_cast<char*>(voice) + 0x74;
    audio.key = (key & 0xff) + 1;
    const opxy::u32 result = stock<opxy::u32(void*, opxy::u32, opxy::u32)>(kVoiceKeyPitch)(voice, key, flag);
    audio.key = 0;
    return result;
}

/// @brief A declaring drum kit's render (opxy/tone.hpp): the offset its voice's note took.
/// @param owner Identity used to validate continued ownership.
/// @return Pitch correction associated with this voice's owner.
opxy::i32 sdk_tone_voice_offset(opxy::u32 owner) { return opxy::platform::tone_voice_offset(opxy::platform::audio, owner); }

/// @brief 8d51abf6, 8d51ac7e, 8d51acf4: the three calls by which 8d51aa70 sets a voice's pitch (a synth's or
///     sample voice's from its key, Drumline's, and a drum sampler's or kit's).
/// @param pitch Note or increment provided by the caller.
/// @param track Zero-based stock track index.
/// @param flag Bit or state controlling this operation.
/// @param increment Change to apply at each step.
/// @param glide Pitch transition supplied by the voice.
/// @param shape Selected envelope or waveform profile.
void sdk_tone_target(void* pitch, opxy::u32 track, opxy::u32 flag, opxy::i32 increment, opxy::i32 glide,
                     opxy::u32 shape) {
    using namespace opxy::platform;
    sdk_tone_adjust(pitch, track, &increment);
    stock<void(void*, opxy::u32, opxy::u32, opxy::i32, opxy::i32, opxy::u32)>(kVoicePitch)(
        pitch, track, flag, increment, glide, shape);
}
