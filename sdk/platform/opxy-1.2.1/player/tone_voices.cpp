// Notes moved by semitones (SDK 1.46), audio side: the tone_voices service, linked with a note
// player declaring resources.tonePitch (whose GUI side, tone_pitch.cpp, sends the offsets); a
// drum kit declaring it reads them here (opxy/tone.hpp), or 0 from kit_absent in a build without
// such a player. Every other build links neither this unit nor its hooks (tone_voices_hooks.s
// and the profile's tone_voices hooks). Its decisions are tone_pitch.hpp's.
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
#include "tone_pitch.hpp"
#include "stock.hpp"

extern "C" {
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
const u32 kVoiceNoteOn = 0x8d51ddc4;   // (voices, track, key, packed, kind, manual, fifth, word): audio note-on
const u32 kVoiceKeyPitch = 0x8d51aa70;  // (voice, key, flag): a voice's pitch for a key
const u32 kVoicePitch = 0x8d51a6d2;    // (voice + 0x74, track, flag, increment, glide, shape)
const i32 kVoiceKeyFromPitch = 0x50 - 0x74;  // the voice's key byte (+0x50) from its pitch state (+0x74)
ToneAudio audio;
}
}}

// 8d5b1298, through the receive hook, for a message of the service's kind.
void sdk_tone_receive(const opxy::u8* message) { opxy::platform::tone_receive(opxy::platform::audio, message); }

// 8d50e954: the voice manager's note-on of a track 0..7 key.
void sdk_tone_note_on(void* voices, opxy::u32 track, opxy::u32 key, opxy::u32 packed, opxy::u32 kind,
                      opxy::u32 manual, opxy::u32 fifth, opxy::u32 word) {
    using namespace opxy::platform;
    tone_note_on(audio, track, key);
    stock<void(void*, opxy::u32, opxy::u32, opxy::u32, opxy::u32, opxy::u32, opxy::u32, opxy::u32)>(kVoiceNoteOn)(
        voices, track, key, packed, kind, manual, fifth, word);
}

// 8d51adf2 (a legato retune, before the voice takes the new key) and 8d51aed6 (a voice's
// start): stock's calls of a voice's pitch for a key, which the target setter's hook reads.
opxy::u32 sdk_tone_pitch(void* voice, opxy::u32 key, opxy::u32 flag) {
    using namespace opxy::platform;
    audio.voice = static_cast<char*>(voice) + 0x74;
    audio.key = (key & 0xff) + 1;
    const opxy::u32 result = stock<opxy::u32(void*, opxy::u32, opxy::u32)>(kVoiceKeyPitch)(voice, key, flag);
    audio.key = 0;
    return result;
}

// A declaring drum kit's render (opxy/tone.hpp): the offset its voice's note took.
opxy::i32 sdk_tone_voice_offset(opxy::u32 owner) { return opxy::platform::tone_voice_offset(opxy::platform::audio, owner); }

// 8d51abf6, 8d51ac7e, 8d51acf4: the three calls by which 8d51aa70 sets a voice's pitch (a
// synth's or sample voice's from its key, Drumline's, and a drum sampler's or kit's).
void sdk_tone_target(void* pitch, opxy::u32 track, opxy::u32 flag, opxy::i32 increment, opxy::i32 glide,
                     opxy::u32 shape) {
    using namespace opxy::platform;
    const opxy::u32 key = *(static_cast<const volatile opxy::u8*>(pitch) + kVoiceKeyFromPitch);
    stock<void(void*, opxy::u32, opxy::u32, opxy::i32, opxy::i32, opxy::u32)>(kVoicePitch)(
        pitch, track, flag, tone_target(audio, pitch, track, key, increment), glide, shape);
}
