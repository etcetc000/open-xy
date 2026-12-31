/// @file

#include "NoteActivity.hpp"
#include "Stock.hpp"

namespace {
// Stock 8d5b7d10 reads map[track * 128 + note]; 8d5b7d54 sets it,
// 8d5b7d2c clears it. Both note-off routes in 8d595420 call the latter.
// The same map paints stock's keyboard, independently of voice/envelope life.
/// Stock 8d5b7d10 reads map[track * 128 + note]; 8d5b7d54 sets it, 8d5b7d2c clears it.
OPXY_STOCK_AT(kNoteMap, 86bda258);
/// Fixed storage for releases in note changes between display frames.
opxy::u32 releases[opxy::platform::kTracks];
/// Fixed storage for pitch releases in note changes between display frames.
opxy::u8 pitch_releases[opxy::platform::kTracks][128];
}

/// @brief Record the end of a note for the next display update.
/// @param track Zero-based stock track index.
/// @param note Note involved in this transition.
/// @return Value of `result` on completion.
extern "C" opxy::u32 sdk_note_off(opxy::u32 track, opxy::u32 note) {
    using namespace opxy::platform;
    const bool held = track < kTracks && note < 128 && byte(kNoteMap + track * 128 + note);
    // Always delegate, including unowned engines and tracks outside the display
    // API. Preserve stock's return value and exactly one clear per call.
    const opxy::u32 result = stock<opxy::u32(opxy::u32, opxy::u32)>(OPXY_STOCK(8d5b7d2c))(track, note);
    if (held) {
        ++releases[track];
        ++pitch_releases[track][note];
    }
    return result;
}

/// @brief Collect note counters and any requested held pitches in one GUI scan.
/// @param track Zero-based instrument track. Other tracks have no gate snapshot.
/// @param input Initialized frame input. Extended synths set kRequestHeldPitches before the call.
extern "C" void sdk_display_note_activity(opxy::u32 track, opxy::draw::Input* input) {
    using namespace opxy::platform;
    using namespace opxy::draw::detail;
    auto& words = input->trigger_controls;
    const bool capture = words[kHeldPitchWords] == kRequestHeldPitches;
    if (capture) {
        for (opxy::u32 i = 0; i < kHeldPitchWords; ++i) {
            words[i] = 0;
        }
        words[kHeldPitchWords] = track < kTracks ? 1 : 0;
    }
    input->held_notes = 0;
    input->note_off_serial = track < kTracks ? releases[track] : 0;
    if (track >= kTracks) return;
    for (opxy::u32 note = 0; note < 128; ++note) {
        if (byte(kNoteMap + track * 128 + note)) {
            ++input->held_notes;
            if (capture) {
                words[note / 32] |= opxy::u32(1) << (note % 32);
            }
        }
    }
}

/// @brief Copy held and released note information for the selected track.
/// @param track Zero-based stock track index.
/// @param held Whether the original press is still active.
/// @param released Borrowed released for this call.
extern "C" void sdk_note_pitches(opxy::u32 track, opxy::u8* held, opxy::u8* released) {
    using namespace opxy::platform;
    for (opxy::u32 note = 0; note < 128; ++note) {
        held[note] = track < kTracks && byte(kNoteMap + track * 128 + note) ? 1 : 0;
        released[note] = track < kTracks ? pitch_releases[track][note] : 0;
    }
}
