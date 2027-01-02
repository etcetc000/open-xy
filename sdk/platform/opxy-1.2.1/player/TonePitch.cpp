/// @file

// A note player's tone pitch (SDK 1.46, resources.tonePitch), GUI side: the tone_pitch service,
// linked only with a player declaring it (tooling/native.py), always with the audio side
// (ToneVoices.cpp, the tone_voices service). Every other build links neither, nor their hooks,
// and compiles Players.cpp and every player's own units as they are without them. Its
// decisions are TonePitch.hpp's.
//
// On the sequencer role: the declaring player's press and updates store their plans as every
// player's do (Players.cpp), then keep each new tone's offset in its chord record (tone_play,
// tone_update). Stock's step (kMaestroStep) starts a due tone through note start at 8d57d6c8,
// which the service's hook enters while the declaring player's step runs (tone_step): for a
// tone with an offset it sends the offset to the audio processor, starts the note as stock
// would, and sends 0 after, so the offset goes with that note-on alone, whether note start
// sends one (a muted track or a full note list send none). A message goes only through a queue
// that sends its kind and stock's note-on in order (tone_queue_plain).
/// Enable per-voice pitch changes requested by players.
#define OPXY_PLAYER_TONE_PITCH 1
#include "TonePitch.hpp"
#include "Players.hpp"
#include "Stock.hpp"
#include <stddef.h>

extern "C" {
void sdk_tone_start(opxy::u32 controller, opxy::u32 track, opxy::u32 pitch, opxy::u32 a3, opxy::u32 a4,
                    opxy::u32 velocity, opxy::u32 a6, opxy::u32 source, opxy::u32 low, opxy::u32 high,
                    opxy::u32 flags, const void* event) __asm__("sdk_tone_start");
// Written by the start hook (tone_pitch_hooks.s): the declaring player whose step is running,
// and the offset of the tone it is starting.
/// @return Linker-supplied address for per-tone pitch offsets.
extern void* volatile sdk_tone_stepping __asm__("sdk_tone_stepping");
/// @return Linker-supplied address for per-tone pitch offsets.
extern volatile opxy::i8 sdk_tone_due __asm__("sdk_tone_due");
}
/// Reference to SDK tone stepping used by per-tone pitch offsets.
void* volatile sdk_tone_stepping;
/// Shared SDK tone due read at the point of use by per-tone pitch offsets.
volatile opxy::i8 sdk_tone_due;

namespace opxy { namespace platform {
// This unit sees Plan with offset and every other unit of Players.cpp's kind without: the shared
// members keep their places only while offset ends Plan and plan ends Update.
static_assert(offsetof(player::Plan, offset) == sizeof(u32) + sizeof(player::Tone) * player::max_tones &&
              offsetof(player::Update, plan) + sizeof(player::Plan) == sizeof(player::Update),
              "Plan.offset ends Plan, and plan ends Update");
namespace {
/// (controller, track, pitch, ... flags, event): stock's note start.
OPXY_STOCK_AT(kNoteStart, 8d595738);
/// Stock's note-message channel to the audio processor.
OPXY_STOCK_AT(kMessages, 841460b4);
/// @brief Resolve records for per-tone pitch offsets.
/// @param object Borrowed object supplied by the current stock callback.
/// @return Pointer into the storage used for per-tone pitch offsets.
PlayerChord* records(void* object) { return reinterpret_cast<PlayerChord*>(static_cast<char*>(object) + kPlayerRecordsAt); }
/// @brief Input retained until its matching release.
/// @param object Borrowed object supplied by the current stock callback.
/// @return Held in the representation used by per-tone pitch offsets.
u32 held(void* object) { return *reinterpret_cast<const volatile u32*>(static_cast<char*>(object) + kPlayerHeldAt); }
/// @brief Send the current record for per-tone pitch offsets.
/// @param track Zero-based stock track index.
/// @param offset Displacement relative to the supplied base.
void send(u32 track, i32 offset) {
    u8 payload[kToneBytes] = {static_cast<u8>(track), static_cast<u8>(static_cast<i8>(offset))};
    stock_whole<u32(u32, u32, const void*, u32, u32, u32, u32), 0x11a00ec0>()(kMessages, kToneKind, payload,
                                                                               kToneBytes, 0, 255, 255);
}
}

/// @brief Handle tone play during per-tone pitch offsets.
/// @param object Borrowed object supplied by the current stock callback.
/// @param root Note that owns the scheduled chord.
/// @param plan Read-only plan borrowed for this call.
void tone_play(void* object, u32 root, const player::Plan& plan) {
    const ToneKept none = {0, {}};
    play_plan(object, root, plan);
    tone_mark(records(object), held(object), root, plan, none);
}
/// @brief Handle tone update during per-tone pitch offsets.
/// @param object Borrowed object supplied by the current stock callback.
/// @param update Read-only update borrowed for this call.
void tone_update(void* object, const player::Update& update) {
    ToneKept kept = {0, {}};
    if (update.mode == player::Add) tone_keep(records(object), held(object), update.root, kept);
    update_plan(object, update);
    if (update.mode == player::Replace || update.mode == player::Add)
        tone_mark(records(object), held(object), update.root, update.plan, kept);
}
/// @brief Handle tone step during per-tone pitch offsets.
/// @param object Borrowed object supplied by the current stock callback.
void tone_step(void* object) {
    sdk_tone_stepping = object;
    stock<void(void*)>(kMaestroStep)(object);
    sdk_tone_stepping = nullptr;
}
}}

/// @brief 8d57d6c8, through the start hook, only for a tone with an offset while a declaring player's step
///     runs: note start between the offset and its end.
/// @param controller Active controller borrowed from stock.
/// @param track Zero-based stock track index.
/// @param pitch Note or increment provided by the caller.
/// @param a3,a4,a6 Positional value forwarded through the stock calling convention.
/// @param velocity Note attack intensity.
/// @param source Source record, valid for this operation.
/// @param low,high Upper or lower boundary of the represented range.
/// @param flags Bit mask controlling the optional paths in this record.
/// @param event Incoming event borrowed until return.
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

