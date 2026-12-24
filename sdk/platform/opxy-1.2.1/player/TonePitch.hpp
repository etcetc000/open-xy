/// @file

// A note player's tone pitch (SDK 1.46, resources.tonePitch): the tone_pitch service's
// decisions, apart from the stock calls and hooks that reach them (TonePitch.cpp), so
// host tests run them as the device does. docs/abi-1.2.1.md#players-tone-pitch.
#pragma once
#include <opxy/player.hpp>
#include "PlayerActivity.hpp"
#include "PlayerPlans.hpp"
#include "../runtime/StockSymbol.hpp"

namespace opxy { namespace platform {
// The message the GUI sends the audio processor before a tone with an offset starts, and
// again (offset 0) after: stock's note-message channel, a kind stock's receiver has no
// handler for (its table's entry for 0x9a is its "no handler" exit, 8d5b1298), with two
// bytes, the track and the offset.
const u32 kToneKind = 0x9a, /**< Profile layout value for tone kind in per-tone pitch offsets. */
    kToneBytes = 2; /**< Byte budget for tone in per-tone pitch offsets. */
static_assert(player::tone_offset_most == 48, "tone_scaled's octave arithmetic covers -48..48");

/// @brief Resolve tone clamped for per-tone pitch offsets.
/// @param offset Displacement relative to the supplied base.
/// @return Tone clamped in the representation used by per-tone pitch offsets.
inline i32 tone_clamped(i32 offset) {
    return offset < -player::tone_offset_most ? -player::tone_offset_most
         : offset > player::tone_offset_most ? player::tone_offset_most : offset;
}

// A stock phase increment moved by `semitones`: increment * 2^(semitones / 12), from the
// twelve ratios of an octave in Q30 and the whole octaves folded into the shift, saturating
// at stock's most (0x7fffffff, as stock's own pitch arithmetic does). Increments stock computes are
// positive; any other is left as it is.
/// @brief Resolve tone scaled for per-tone pitch offsets.
/// @param increment Change to apply at each step.
/// @param semitones Signed displacement from the original pitch.
/// @return Tone scaled in the representation used by per-tone pitch offsets.
inline i32 tone_scaled(i32 increment, i32 semitones) {
    static const u32 kRatio[12] = {0x40000000, 0x43ce3e4b, 0x47d66b0f, 0x4c1bf829, 0x50a28be6, 0x556e0424,
                                   0x5a82799a, 0x5fe4435e, 0x6597fa95, 0x6ba27e65, 0x7208f81d, 0x78d0df9c};
    if (increment <= 0 || !semitones) return increment;
    // The octave and the semitone in it without a division: 0..96 up from -48, whose twelfths
    // (u * 683) >> 13 gives exactly.
    const u32 up = static_cast<u32>(tone_clamped(semitones) + player::tone_offset_most);
    const u32 octaves = (up * 683u) >> 13;
    const u32 step = up - octaves * 12u;
    const i32 octave = static_cast<i32>(octaves) - player::tone_offset_most / 12;
    // One rounding, after the octave: the product is below 2^62, and a shift of 30 - octave
    // (more than 0 for every octave of a clamped offset) leaves it below 2^36.
    const __UINT64_TYPE__ product = static_cast<__UINT64_TYPE__>(static_cast<u32>(increment)) * kRatio[step];
    const i32 shift = 30 - octave;
    if (shift <= 0) return 0x7fffffff;
    const __UINT64_TYPE__ moved = shift < 64 ? product >> shift : 0;
    return moved > 0x7fffffffu ? 0x7fffffff : static_cast<i32>(moved);
}

#if OPXY_PLAYER_TONE_PITCH
// The GUI side (TonePitch.cpp, compiled with the declaring player's Plan): which pitches of a
// root's chord record an Add leaves as they are (any not
// parked by a mute), so their offsets stay; every pitch the store then adds or re-arms takes
// its plan tone's offset, kept in the tone's spare byte (unused[0], which stock never reads:
// its step reads a tone's delay, pitch and velocity, its release the delay and pitch, and its
// compaction moves whole 72-byte records, the byte with them).
/// Per-note pitch displacement carried through voice start and retuning.
struct ToneKept {
    /// Number of elements accounted for by this operation.
    u32 count;
    /// Note identifier passed through stock routing.
    u8 pitch[player::max_tones];
};
/// @brief The root's record as player_store finds it: the last one held with that root.
/// @param records Live player chord used by per-tone pitch offsets.
/// @param held Whether the original press is still active.
/// @param root Note that owns the scheduled chord.
/// @return Borrowed pointer, null if no matching record is available.
inline PlayerChord* tone_record(PlayerChord* records, u32 held, u32 root) {
    if (held > kPlayerChords) held = kPlayerChords;
    PlayerChord* found = nullptr;
    for (u32 i = 0; i < held; ++i)
        if (records[i].count && records[i].count <= player::max_tones && records[i].root == root) found = &records[i];
    return found;
}
/// @brief Handle tone keep during per-tone pitch offsets.
/// @param records Live player chord used by per-tone pitch offsets.
/// @param held Whether the original press is still active.
/// @param root Note that owns the scheduled chord.
/// @param kept Live tone kept used by per-tone pitch offsets.
inline void tone_keep(PlayerChord* records, u32 held, u32 root, ToneKept& kept) {
    kept.count = 0;
    if (const PlayerChord* record = tone_record(records, held, root))
        for (u32 j = 0; j < record->count; ++j)
            if (!player_parked(record->tones[j].delay)) kept.pitch[kept.count++] = record->tones[j].pitch;
}
/// @brief Handle tone mark during per-tone pitch offsets.
/// @param records Live player chord used by per-tone pitch offsets.
/// @param held Whether the original press is still active.
/// @param root Note that owns the scheduled chord.
/// @param plan Read-only plan borrowed for this call.
/// @param kept Read-only tone kept borrowed for this call.
inline void tone_mark(PlayerChord* records, u32 held, u32 root, const player::Plan& plan, const ToneKept& kept) {
    PlayerChord* record = tone_record(records, held, root);
    if (!record || !valid_player_plan(plan)) return;
    for (u32 j = 0; j < record->count; ++j) {
        PlayerTone& tone = record->tones[j];
        bool keep = false;
        for (u32 k = 0; k < kept.count; ++k) keep = keep || kept.pitch[k] == tone.pitch;
        if (keep) continue;
        for (u32 i = 0; i < plan.count; ++i)
            if (plan.tones[i].pitch == tone.pitch) {
                tone.unused[0] = static_cast<u8>(static_cast<i8>(tone_clamped(plan.offset[i])));
                break;
            }
    }
}

#endif

// The audio side. pending: each track's offset for its next note-on, as the GUI's last
// message for it said; that note-on takes it (so a lost end message moves one note at most).
// offsets: each track's and key's offset, taken from pending at every note-on of that key (0
// for a note no message preceded), and read when stock computes a voice's pitch for a key: at
// the voice's start and at a legato retune to that key. key: the key stock is computing the
// pitch for (its argument, + 1; 0 outside those two calls, since a legato retune computes the
// new key's pitch before the voice holds it), and voice: the pitch state (voice + 0x74) it is
// computed for. voices: the offset each voice took there, with its key, which stock's renderer
// reads again when it recomputes a sounding voice's pitch, so a later note-on of the same key
// does not move a voice still sounding.
// voices: indexed by the voice wrapper's number, 0..26, which the wrapper constructor (8d51c546)
// stores in its byte 0 (the pitch state is the wrapper + 0x74) and nothing rewrites.
/// Profile constant for tone voices in per-tone pitch offsets.
const u32 kToneVoices = 32;
/// Profile constant for tone wrapper from pitch in per-tone pitch offsets.
const i32 kToneWrapperFromPitch = -0x74;
/// Per-note pitch displacement carried through voice start and retuning.
struct ToneVoice {
    /// Reference to voice used by per-tone pitch offsets.
    const void* voice;
    u8 key, /**< Key associated with this event. */ track; /**< Stock track index for this operation. */
    /// Displacement relative to the start of the owning record.
    i8 offset;
};
/// Per-note pitch displacement carried through voice start and retuning.
struct ToneAudio {
    /// Work submitted but not yet consumed.
    i8 pending[kPlayerTracks];
    /// Fixed storage for offsets in per-tone pitch offsets.
    i8 offsets[kPlayerTracks][128];
    /// Key associated with this event.
    u32 key;
    /// Reference to voice used by per-tone pitch offsets.
    const void* voice;
    /// Fixed storage for voices in per-tone pitch offsets.
    ToneVoice voices[kToneVoices];
};
/// @brief Resolve tone entry for per-tone pitch offsets.
/// @param audio Live tone audio used by per-tone pitch offsets.
/// @param pitch Note or increment provided by the caller.
/// @return Borrowed pointer, null if no matching record is available.
inline ToneVoice* tone_entry(ToneAudio& audio, const void* pitch) {
    const u32 number = *(static_cast<const volatile u8*>(pitch) + kToneWrapperFromPitch);
    return number < kToneVoices ? &audio.voices[number] : nullptr;
}
/// @brief Handle tone remember during per-tone pitch offsets.
/// @param audio Live tone audio used by per-tone pitch offsets.
/// @param pitch Note or increment provided by the caller.
/// @param track Zero-based stock track index.
/// @param key Key associated with the event.
/// @param offset Displacement relative to the supplied base.
inline void tone_remember(ToneAudio& audio, const void* pitch, u32 track, u32 key, i8 offset) {
    if (ToneVoice* entry = tone_entry(audio, pitch)) {
        entry->voice = pitch;
        entry->key = static_cast<u8>(key);
        entry->track = static_cast<u8>(track);
        entry->offset = offset;
    }
}
/// @brief A drum kit's voice owner (its stock voice index plus one, drum_voice.cpp.in owner(): the engine
///     factory's index is the wrapper's number) reads the offset its note took (opxy/tone.hpp).
/// @param audio Read-only tone audio borrowed for this call.
/// @param owner Identity used to validate continued ownership.
/// @return Pitch correction associated with this voice's owner.
inline i32 tone_voice_offset(const ToneAudio& audio, u32 owner) {
    const u32 number = owner - 1;
    return number < kToneVoices && audio.voices[number].voice ? audio.voices[number].offset : 0;
}
/// @brief Resolve tone recall for per-tone pitch offsets.
/// @param audio Live tone audio used by per-tone pitch offsets.
/// @param pitch Note or increment provided by the caller.
/// @param track Zero-based stock track index.
/// @param key Key associated with the event.
/// @return Borrowed pointer, null if no matching record is available.
inline const ToneVoice* tone_recall(ToneAudio& audio, const void* pitch, u32 track, u32 key) {
    const ToneVoice* entry = tone_entry(audio, pitch);
    return entry && entry->voice == pitch && entry->key == key && entry->track == track ? entry : nullptr;
}
// Whether stock's message queue sends the service's kind and its note-on as any other, in order: the
// queue object the note-message channel names (its word at + 0x3f4f8: the authenticated
// intercore queue, vtable 0803f134) with both kinds' bits clear in its per-kind bitmap at
// + 0x38, which stock's enqueue (11a00838) tests to send a kind another way. The telemetry
// service makes the same test for its own kind (telemetry/XyStock.hpp). Otherwise the
// service sends nothing and the tone plays unmoved.
/// @brief Check the tone queue plain condition for per-tone pitch offsets.
/// @param channel Destination channel of the message.
/// @param at Current position within the bounded range.
/// @return Whether the tone queue plain check succeeded.
inline bool tone_queue_plain(const volatile u8* channel, const volatile u8* (*at)(u32)) {
    const u32 pointer = *reinterpret_cast<const volatile u32*>(channel + 0x3f4f8);
    if (pointer != OPXY_STOCK(84185824)) return false;
    const volatile u8* queue = at(pointer);
    const u32 note_on = 0x98;  // stock's note-on, which must stay in order with the service's kind
    return *reinterpret_cast<const volatile u32*>(queue) == 0x0803f134u &&
           !(queue[0x38 + (kToneKind >> 3)] & (1u << (kToneKind & 7))) &&
           !(queue[0x38 + (note_on >> 3)] & (1u << (note_on & 7)));
}
/// @brief Handle tone receive during per-tone pitch offsets.
/// @param audio Live tone audio used by per-tone pitch offsets.
/// @param message Borrowed message for this call.
inline void tone_receive(ToneAudio& audio, const u8* message) {
    if (!message || message[2] != kToneKind || message[3] != kToneBytes) return;
    const u32 track = message[4];
    if (track < kPlayerTracks) audio.pending[track] = static_cast<i8>(tone_clamped(static_cast<i8>(message[5])));
}
/// @brief Handle tone note on during per-tone pitch offsets.
/// @param audio Live tone audio used by per-tone pitch offsets.
/// @param track Zero-based stock track index.
/// @param key Key associated with the event.
inline void tone_note_on(ToneAudio& audio, u32 track, u32 key) {
    if (track >= kPlayerTracks) return;
    if (key < 128) audio.offsets[track][key] = audio.pending[track];
    audio.pending[track] = 0;
}
// `held`: the key the voice holds (its byte at +0x50). While this voice's pitch is computed for
// a key (its start, a legato retune) it takes that key's offset and keeps it; otherwise (stock's
// renderer recomputing a sounding voice) it keeps the offset it took, or, for a voice the service
// never saw start, its key's.
/// @brief Held: the key the voice holds (its byte at +0x50).
/// @param audio Live tone audio used by per-tone pitch offsets.
/// @param pitch Note or increment provided by the caller.
/// @param track Zero-based stock track index.
/// @param held Whether the original press is still active.
/// @param increment Change to apply at each step.
/// @return Tone target in the representation used by per-tone pitch offsets.
inline i32 tone_target(ToneAudio& audio, const void* pitch, u32 track, u32 held, i32 increment) {
    if (track >= kPlayerTracks) return increment;
    if (audio.key && audio.voice == pitch) {
        const u32 key = audio.key - 1;
        const i8 offset = key < 128 ? audio.offsets[track][key] : 0;
        tone_remember(audio, pitch, track, key, offset);
        return tone_scaled(increment, offset);
    }
    if (const ToneVoice* voice = tone_recall(audio, pitch, track, held)) return tone_scaled(increment, voice->offset);
    return held < 128 ? tone_scaled(increment, audio.offsets[track][held]) : increment;
}
}}
