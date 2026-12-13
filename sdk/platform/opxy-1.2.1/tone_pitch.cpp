// A note player's tone pitch (SDK 1.46, resources.tonePitch): the tone_pitch service, linked
// only with a player declaring it (tooling/native.py); every other build links neither this
// unit nor its hooks (tone_pitch_hooks.s), and compiles players.cpp and every player's own
// units as they are without them. Its decisions are tone_pitch.hpp's.
//
// GUI, on the sequencer role: the declaring player's press and updates store their plans as
// every player's do (players.cpp), then keep each new tone's offset in its chord record
// (tone_play, tone_update). Stock's step (kMaestroStep) starts a due tone through note start
// at 8d57d6c8, which the service's hook enters while the declaring player's step runs
// (tone_step): for a tone with an offset it sends the offset to the audio processor, starts
// the note as stock would, and sends 0 after, so the offset goes with that note-on alone,
// whether note start sends one (a muted track or a full note list send none).
//
// Audio: the receiver's exit for a message kind it has no handler for (8d5b1298) takes the
// offset (sdk_tone_receive); the voice manager's note-on (its call of 8d51ddc4 at 8d50e954)
// records it for the note's track and key (sdk_tone_note_on); and stock's pitch of a voice
// (8d51aa70, which computes the phase increment from the voice's key for every kind of
// instrument and hands it to 8d51a6d2 at three calls) is moved by the offset of the key it is
// computed for (sdk_tone_target): the key its hooked callers pass (sdk_tone_pitch), which at a
// legato retune is the new key before the voice holds it, else (stock's renderer recomputing a
// sounding voice) the key the voice holds. A message goes only through a queue that sends its
// kind in order (tone_queue_plain). The key and its release are stock's own, so a release ends
// exactly the voice its tone started, and the instrument chooses the sound by that key.
#define OPXY_PLAYER_TONE_PITCH 1
#include "tone_pitch.hpp"
#include "players.hpp"
#include "stock.hpp"
#include <stddef.h>

extern "C" {
void sdk_tone_start(opxy::u32 controller, opxy::u32 track, opxy::u32 pitch, opxy::u32 a3, opxy::u32 a4,
                    opxy::u32 velocity, opxy::u32 a6, opxy::u32 source, opxy::u32 low, opxy::u32 high,
                    opxy::u32 flags, const void* event) __asm__("sdk_tone_start");
void sdk_tone_receive(const opxy::u8* message) __asm__("sdk_tone_receive");
void sdk_tone_note_on(void* voices, opxy::u32 track, opxy::u32 key, opxy::u32 packed, opxy::u32 kind,
                      opxy::u32 manual, opxy::u32 fifth, opxy::u32 word) __asm__("sdk_tone_note_on");
void sdk_tone_target(void* pitch, opxy::u32 track, opxy::u32 flag, opxy::i32 increment, opxy::i32 glide,
                     opxy::u32 shape) __asm__("sdk_tone_target");
opxy::u32 sdk_tone_pitch(void* voice, opxy::u32 key, opxy::u32 flag) __asm__("sdk_tone_pitch");
// Written by the start hook (tone_pitch_hooks.s): the declaring player whose step is running,
// and the offset of the tone it is starting.
extern void* volatile sdk_tone_stepping __asm__("sdk_tone_stepping");
extern volatile opxy::i8 sdk_tone_due __asm__("sdk_tone_due");
}
void* volatile sdk_tone_stepping;
volatile opxy::i8 sdk_tone_due;

namespace opxy { namespace platform {
// This unit sees Plan with offset and every other unit of players.cpp's kind without: the shared
// members keep their places only while offset ends Plan and plan ends Update.
static_assert(offsetof(player::Plan, offset) == sizeof(u32) + sizeof(player::Tone) * player::max_tones &&
              offsetof(player::Update, plan) + sizeof(player::Plan) == sizeof(player::Update),
              "Plan.offset ends Plan, and plan ends Update");
namespace {
const u32 kNoteStart = 0x8d595738;     // (controller, track, pitch, ... flags, event): stock's note start
const u32 kVoiceNoteOn = 0x8d51ddc4;   // (voices, track, key, packed, kind, manual, fifth, word): audio note-on
const u32 kVoiceKeyPitch = 0x8d51aa70;  // (voice, key, flag): a voice's pitch for a key
const u32 kVoicePitch = 0x8d51a6d2;    // (voice + 0x74, track, flag, increment, glide, shape)
const i32 kVoiceKeyFromPitch = 0x50 - 0x74;  // the voice's key byte (+0x50) from its pitch state (+0x74)
const u32 kMessages = 0x841460b4;      // stock's note-message channel to the audio processor
ToneAudio audio;

PlayerChord* records(void* object) { return reinterpret_cast<PlayerChord*>(static_cast<char*>(object) + kPlayerRecordsAt); }
u32 held(void* object) { return *reinterpret_cast<const volatile u32*>(static_cast<char*>(object) + kPlayerHeldAt); }
void send(u32 track, i32 offset) {
    u8 payload[kToneBytes] = {static_cast<u8>(track), static_cast<u8>(static_cast<i8>(offset))};
    stock_whole<u32(u32, u32, const void*, u32, u32, u32, u32), 0x11a00ec0>()(kMessages, kToneKind, payload,
                                                                               kToneBytes, 0, 255, 255);
}
}

void tone_play(void* object, u32 root, const player::Plan& plan) {
    const ToneKept none = {0, {}};
    play_plan(object, root, plan);
    tone_mark(records(object), held(object), root, plan, none);
}
void tone_update(void* object, const player::Update& update) {
    ToneKept kept = {0, {}};
    if (update.mode == player::Add) tone_keep(records(object), held(object), update.root, kept);
    update_plan(object, update);
    if (update.mode == player::Replace || update.mode == player::Add)
        tone_mark(records(object), held(object), update.root, update.plan, kept);
}
void tone_step(void* object) {
    sdk_tone_stepping = object;
    stock<void(void*)>(kMaestroStep)(object);
    sdk_tone_stepping = nullptr;
}
}}

// 8d57d6c8, through the start hook, only for a tone with an offset while a declaring
// player's step runs: note start between the offset and its end.
void sdk_tone_start(opxy::u32 controller, opxy::u32 track, opxy::u32 pitch, opxy::u32 a3, opxy::u32 a4,
                    opxy::u32 velocity, opxy::u32 a6, opxy::u32 source, opxy::u32 low, opxy::u32 high,
                    opxy::u32 flags, const void* event) {
    using namespace opxy::platform;
    const opxy::i32 offset =
        tone_queue_plain(stock<const volatile opxy::u8>(kMessages),
                         [](opxy::u32 at) -> const volatile opxy::u8* { return stock<const volatile opxy::u8>(at); })
            ? sdk_tone_due : 0;
    if (offset) send(track, offset);
    stock<void(opxy::u32, opxy::u32, opxy::u32, opxy::u32, opxy::u32, opxy::u32, opxy::u32, opxy::u32, opxy::u32,
               opxy::u32, opxy::u32, const void*)>(kNoteStart)(controller, track, pitch, a3, a4, velocity, a6, source,
                                                               low, high, flags, event);
    if (offset) send(track, 0);
}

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

// 8d51abf6, 8d51ac7e, 8d51acf4: the three calls by which 8d51aa70 sets a voice's pitch (a
// synth's or sample voice's from its key, Drumline's, and a drum sampler's or kit's).
void sdk_tone_target(void* pitch, opxy::u32 track, opxy::u32 flag, opxy::i32 increment, opxy::i32 glide,
                     opxy::u32 shape) {
    using namespace opxy::platform;
    const opxy::u32 key = *(static_cast<const volatile opxy::u8*>(pitch) + kVoiceKeyFromPitch);
    stock<void(void*, opxy::u32, opxy::u32, opxy::i32, opxy::i32, opxy::u32)>(kVoicePitch)(
        pitch, track, flag, tone_target(audio, pitch, track, key, increment), glide, shape);
}
