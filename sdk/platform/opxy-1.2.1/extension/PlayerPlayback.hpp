/// @file
/// @brief Private stock calls used only in the extension controller translation unit.
#pragma once
#include "DrumHoldStrip.hpp"
#include "NoteContainer.hpp"
#include "PlayerActivity.hpp"
#include "PlayerEditing.hpp"
#include "Players.hpp"
#include "Stock.hpp"
#include "SynthControls.hpp"

namespace opxy::platform::player_edit {
/// Controller, recorder and project slots used by ExtensionStock.cpp.
OPXY_STOCK_AT(kController, 860c6adc);
/// Sequencer recording flags.
OPXY_STOCK_AT(kRecorder, 860c072c);
/// Loaded project and transition flag.
OPXY_STOCK_AT(kProject, 840a0524);
/// Physical Record key state.
OPXY_STOCK_AT(kRecordHeld, 860c9b3c);
/// Controller input enable byte.
constexpr u32 kInputEnabled = 0x08023c48;

/// @brief Low 32 bits of stock's monotonic microsecond counter.
/// @return Wrapping microsecond timestamp.
inline u32 timeUs()
{
    extensions::Time time{};
    stock<void(extensions::Time*)>(OPXY_STOCK(8d5be3a0))(&time);
    return static_cast<u32>(time);
}

/// @brief Track a clean opening press across screens. Reads and writes require Player.
/// @param project Receives the selected project identity.
/// @param generation Receives its change counter.
/// @param track Zero-based destination track.
/// @param inEditor Optional page-state output, permitting a pre-entry query.
/// @return Pattern identity or zero when unavailable.
inline u32 current(u32& project, u32& generation, u32& track, bool* inEditor)
{
    const bool playerPage = word(kScreen) == 8;
    if (inEditor) {
        *inEditor = playerPage;
    }
    track = byte(kSelectedTrack);
    project = word(kProject);
    generation = word(OPXY_STOCK(840a0538));
    if ((!inEditor && !playerPage) || track >= 16 || !project || word(kProject + 4) ||
        !byte(kInputEnabled) || shift_held() || byte(kRecorder) || byte(kRecorder + 1)) {
        return 0;
    }
    return stock<u32(u32)>(OPXY_STOCK(8d586014))(track);
}

/// @brief Keep a private stock strip so neither a drum pad nor BAR can inherit our captions.
/// @param visible Whether to animate in or out.
/// @param elapsed Elapsed frame time in 1/1024 seconds.
/// @param view Static captions for this frame.
/// @return True while the strip is still animating or visible.
inline bool strip(bool visible, u32 elapsed, const extensions::player_editor::Strip& view)
{
    static u32 widget[0x80 / sizeof(u32)];
    static bool built;
    if (!built) {
        if (!visible) {
            return false;
        }
        stock<void(void*)>(OPXY_STOCK(8d56a790))(widget);
        StockHoldStrip::hide(widget);
        built = true;
    }
    if (word(kScreen) != 8 || (!visible && !StockHoldStrip::sliding(widget))) {
        StockHoldStrip::hide(widget);
        return false;
    }
    for (u32 i = 0; i < 4; ++i) {
        // Stock's fourth argument shows the label. The fifth selects bright or dim text.
        const auto& slot = view.slots[i];
        const char* label = slot.label ? slot.label : "";
        const bool present = label[0] != 0;
        stock<void(void*, u32, const char*, u32, u32)>(OPXY_STOCK(8d56a758))(
            widget, i, label, present, present && slot.enabled);
    }
    StockHoldStrip::animate(widget, static_cast<i32>(elapsed));
    return true;
}

/// @brief Playback itself does not imply a recording or a live key.
/// @return True while either playback flag is set.
inline bool playing()
{
    return byte(kPlaying) || byte(kPlaying + 1);
}

/// @brief Check recording modes and the physical Record key.
/// @return Recording when blocked, Ok otherwise.
inline Status recording()
{
    if (byte(kRecordHeld) || byte(kPlaying + 2) || byte(kRecorder) || byte(kRecorder + 1)) {
        return Status::Recording;
    }
    return Status::Ok;
}

/// @brief Track only admitted live presses. Device keys and incoming MIDI can
/// share a pitch. The sequencer and generated player notes never own these bits.
static u32 localKeys[16][4];
/// Accepted MIDI-in pitches per track, independent of local keys.
static u32 midiKeys[16][4];

/// @brief Track accepted presses separately for physical and MIDI input.
/// @param track Zero-based destination track.
/// @param note Incoming key or validated note.
/// @param midi True for the incoming MIDI route.
/// @param pressed True for admission, false for release.
inline void liveKey(u32 track, u32 note, bool midi, bool pressed)
{
    if (track >= 16 || note >= 128) {
        return;
    }
    auto& bits = (midi ? midiKeys : localKeys)[track][note / 32];
    const u32 bit = 1u << (note & 31);
    bits = pressed ? bits | bit : bits & ~bit;
}

/// @brief Confirm remembered input against current hardware on either transport path.
/// A missed release, a latched arp or the display map alone cannot hold an edit open.
/// @param track Zero-based destination track.
/// @return True if live input still owns an admitted pitch.
inline bool noteHeld(u32 track)
{
    if (track >= 16) {
        return true;
    }
    auto& keys = localKeys[track];
    if (keys[0] | keys[1] | keys[2] | keys[3]) {
        // The same immediate keyboard range and key-state reader as unmodified().
        for (u32 key = 26; key <= 49; ++key) {
            if (stock<u32(u32)>(OPXY_STOCK(8d5b7d7c))(key)) {
                return true;
            }
        }
        keys[0] = keys[1] = keys[2] = keys[3] = 0;
    }
    // Only check pitches admitted from MIDI. Forget a lost release as soon
    // as stock has cleared that pitch, before a later sequence can reuse it.
    bool held = false;
    for (u32 i = 0; i < 4; ++i) {
        auto& bits = midiKeys[track][i];
        if (!bits) {
            continue;
        }
        for (u32 j = 0; j < 32; ++j) {
            const u32 bit = 1u << j;
            if (bits & bit) {
                if (byte(OPXY_STOCK(86bda258) + static_cast<Address>(track) * 128 +
                         static_cast<Address>(i) * 32 + j)) {
                    held = true;
                } else {
                    bits &= ~bit;
                }
            }
        }
    }
    return held;
}

/// @brief Current duration in pattern ticks and scale index.
/// @param track Zero-based destination track.
/// @param scale Track clock scale index.
/// @return Pattern length in track ticks or zero on invalid bounds.
inline u32 bounds(u32 track, u32& scale)
{
    // extension_pattern is scoped to the eight recordable instruments. Stock's
    // own sequencer resolves these same two fields for all sixteen pattern slots.
    if (track >= 16 || !word(kProject)) {
        return 0;
    }
    scale = stock<u32(u32)>(OPXY_STOCK(8d586b50))(track);
    const u32 steps = stock<u32(u32)>(OPXY_STOCK(8d586800))(track);
    return scale < 16 && steps <= 64 ? steps * 480 : 0;
}

/// @brief Use the sequencer's actual pickup, fractional amount and scale conversion.
/// @param position Onset in track ticks.
/// @param amount Quantize strength from 0 through 255.
/// @param scale Track clock scale index.
/// @return Quantized onset in track ticks.
inline i32 quantize(i32 position, u32 amount, u32 scale)
{
    return stock<i32(i32, u32, u32)>(OPXY_STOCK(8d5ac3e4))(position, amount, scale);
}

/// @brief Never insert into the live list. Radius -1 keeps close same-pitch arp repeats.
/// @param list Private note list under construction.
/// @param note Incoming key or validated note.
inline void insert(notes::Container& list, const notes::Note& note)
{
    stock<__UINT64_TYPE__(void*, const notes::Note*, i32)>(OPXY_STOCK(8d58f24c))(&list, &note, -1);
}

/// @brief Snapshot the stock note/step region. Stock undo does not include BAR or the Player
/// switch.
/// @param track Zero-based destination track.
inline void undo(u32 track)
{
    stock<void(u32)>(OPXY_STOCK(8d591930))(kController);
    stock<void(u32, u32)>(OPXY_STOCK(8d593c18))(kController, track);
}

/// @brief Only the selected instrument's own sound can receive flattened glide.
/// Stock skips engine 29. Do not follow a sound lock into another pattern.
/// @param track Zero-based destination track.
/// @param pattern Identity of the selected pattern.
/// @param engine Receives the instrument type.
/// @param value Base control word in Q31 units.
/// @return True for an available and writable base glide word.
inline bool readGlide(u32 track, u32 pattern, u32& engine, u32& value)
{
    if (track >= 8 || !pattern || stock<u32(u32)>(OPXY_STOCK(8d587708))(track) != pattern) {
        return false;
    }
    const u32 id = word(pattern + 0x18);
    const u32 base = word(pattern + 0x3864 + 13 * 4);
    if (id == 29 || base > 0x7fffffffu) {
        return false;
    }
    engine = id;
    value = base;
    return true;
}

/// @brief Use the encoder's setter on the GUI parameter bank, not the project pointer.
/// This stores the base word and publishes it to audio. No step locks are created.
/// @param track Zero-based destination track.
/// @param value Base control word in Q31 units.
inline void setGlide(u32 track, u32 value)
{
    set_parameter(OPXY_STOCK(86bd027c), track, 13, static_cast<i32>(value));
}

/// @brief Use the stock factory with the load flag so Maestro keeps its copied intervals.
/// @param track Zero-based destination track.
/// @param rebuild Reconstruct the player after a type change.
/// @param refresh Refresh the active playback iterator.
inline void publish(u32 track, bool rebuild, bool refresh)
{
    if (rebuild) {
        const u32 type = stock<u32(u32)>(OPXY_STOCK(8d586298))(track);
        stock<void(u32, u32, u32)>(OPXY_STOCK(8d57f114))(track, type, 0);
    }
    stock<void(u32)>(OPXY_STOCK(8d57f004))(track);
    stock<void(u32)>(OPXY_STOCK(8d587668))(track);
    if (refresh) {
        // Only the current-time iterator refresh from pattern paste (8d59773e).
        // The remaining calls reload the sound and clear the stock undo identity.
        stock<void(u32, u32, u32)>(OPXY_STOCK(8d592144))(kController, track, 0);
    }
}

/// @brief GUI scratch, never registered in the OS player table. No calls to the sound dispatcher.
alignas(8) static u32 scratch[0x400 / 4];
/// @brief Stock's longest order vector visits up to 24 keys * 4 octaves twice.
static u32 order[hardware::kPlayerArpKeys * 4 * 2];

/// @brief Construct only a local arpeggiator. Maestro's planner needs just track and flip state.
/// @param track Zero-based destination track.
/// @param arp Construct an arpeggiator instead of a chord planner.
/// @param scale Track clock scale index.
/// @param numerator Receives the track rate numerator.
/// @param denominator Receives the track rate divisor.
/// @return Pulse interval in transport ticks.
inline u32 begin(u32 track, bool arp, u32 scale, u32& numerator, u32& denominator)
{
    __builtin_memset(scratch, 0, sizeof(scratch));
    scratch[1] = track;
    numerator = word(OPXY_STOCK(840aa3fc) + static_cast<Address>(scale) * 8);
    denominator = word(OPXY_STOCK(840aa400) + static_cast<Address>(scale) * 8);
    if (!arp) {
        return 8;
    }
    stock<void(void*)>(OPXY_STOCK(8d57d1f8))(scratch);
    scratch[1] = track;
    // The vector in the +0x364 order state has begin, end and end-of-capacity at +0x28..30.
    scratch[0x38c / 4] = scratch[0x390 / 4] = reinterpret_cast<Address>(order);
    scratch[0x394 / 4] = reinterpret_cast<Address>(order + sizeof(order) / sizeof(order[0]));
    stock<void(void*)>(OPXY_STOCK(8d57cc78))(scratch);
    const u32 interval = stock<u32(void*)>(OPXY_STOCK(8d57e976))(scratch);
    stock<void(void*, u32, u32)>(OPXY_STOCK(8d580ed4))(
        scratch + 0x364 / 4, stock<u32(void*)>(OPXY_STOCK(8d57ce08))(scratch),
        stock<u32(void*)>(OPXY_STOCK(8d57ce80))(scratch));
    return interval;
}

/// @brief Sample the same audio tempo as the SDK's linked players.
/// @return Tempo in tenths of BPM.
inline u32 tempo()
{
    return audio_bpm_x10();
}

/// @brief Stock 8d57cda0 keeps the order active for 100 ms after the final release.
inline void idle()
{
    stock<void(void*)>(OPXY_STOCK(8d580eb8))(scratch + 0x364 / 4);
}

/// @brief Insert a sequenced key with stock's duplicate and play-order rules.
/// @param pitch MIDI key number.
/// @param velocity MIDI note-on velocity.
/// @return True if the private key bank accepted the onset.
inline bool press(u32 pitch, u32 velocity)
{
    const u32 before = scratch[0x220 / 4];
    if (before >= hardware::kPlayerArpKeys) {
        return false;
    }
    stock<u32(void*, u32, u32, u32)>(OPXY_STOCK(8d580458))(scratch + 0x100 / 4, pitch, velocity, 1);
    return scratch[0x220 / 4] == before + 1;
}

/// @brief Release one root on the private arpeggiator.
/// @param pitch MIDI key number.
inline void release(u32 pitch)
{
    stock<void(void*, u32)>(OPXY_STOCK(8d580514))(scratch + 0x100 / 4, pitch);
}

/// @brief The same ordering and octave selection as 8d57cf50, before pan and note routing.
/// @param pitch MIDI key number.
/// @param velocity MIDI note-on velocity.
/// @return Ok when pitch and velocity were populated, otherwise the refusal.
inline Status next(u8& pitch, u8& velocity)
{
    u8 sequenced = 0;
    const u32 range = stock<u32(void*)>(OPXY_STOCK(8d57ce2e))(scratch);
    if (!scratch[0x220 / 4]) {
        return Status::InvalidPlayer;
    }
    if (!range || range > 4) {
        return Status::InvalidPlayer;
    }
    stock<void(void*, void*, u32, u8*, u8*, u8*)>(OPXY_STOCK(8d5818c4))(
        scratch + 0x364 / 4, scratch + 0x100 / 4, range, &pitch, &velocity, &sequenced);
    return Status::Ok;
}

/// @brief Stock's final pitch lookup for a dry note, including the current project transpose.
/// @param track Zero-based destination track.
/// @param pitch MIDI key number.
/// @return Pitch in the stock playback domain.
inline u32 playbackPitch(u32 track, u32 pitch)
{
    return stock<u32(u32, u32)>(OPXY_STOCK(8d58c418))(track, pitch);
}

/// @brief Plan one chord on a fresh record. Preserve the up/down direction byte between roots.
/// @param pitch MIDI key number.
/// @param velocity MIDI note-on velocity.
/// @return Count of tones in the new chord.
inline u32 plan(u32 pitch, u32 velocity)
{
    scratch[0x34c / 4] = 0;
    stock<void(void*, u32, u32)>(OPXY_STOCK(8d57d9f0))(scratch, pitch, velocity);
    if (scratch[0x34c / 4] != 1) {
        return 0;
    }
    return reinterpret_cast<const PlayerChord*>(scratch + 0x10c / 4)->count;
}

/// @brief Read a validated tone in player clock steps, before any external routing.
/// @param index Validated tone index.
/// @param pitch MIDI key number.
/// @param velocity MIDI note-on velocity.
/// @return Tone delay in player clocks.
inline u32 tone(u32 index, u8& pitch, u8& velocity)
{
    const auto& tone = reinterpret_cast<const PlayerChord*>(scratch + 0x10c / 4)->tones[index];
    pitch = tone.pitch;
    velocity = tone.velocity;
    return tone.delay;
}
} // namespace opxy::platform::player_edit
