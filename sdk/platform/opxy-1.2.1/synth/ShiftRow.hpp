/// @file

// An effect's shift row: up to four enum controls that Shift and the
// send page's encoders choose. Their choices are packed into one word of the
// send track, which no stock page edits and no stock code reads, so stock
// stores, saves and sends it to the audio side as any track word
// (docs/abi-1.2.1.md#effect-pages-and-shift-rows). The GUI (SynthControls.cpp)
// packs it; the effect's adapter (fx_object.cpp.in) unpacks it for the DSP.
#pragma once
#include <opxy/types.hpp>
#include "../runtime/StockSymbol.hpp"

namespace opxy { namespace platform { namespace shift_row {
/// The send track's word, and the audio side's copy of every track's words.
const u32 kWord = 36;
/// First track parameter word on the audio board.
OPXY_STOCK_AT(kAudioWords, 84eab39c);
const u32 kTrackBytes = 0xe8; /**< Storage occupied by one stock track. */
/// Profile constant for controls in the active synth control bank.
const u32 kControls = 4;

/// @brief Resolve states for the active synth control bank.
/// @param choices Available options in declaration order.
/// @param count Number of valid elements.
/// @return States in the representation used by the active synth control bank.
inline u32 states(const u8* choices, u32 count) {
    u32 total = 1;
    for (u32 i = 0; i < count; ++i) total *= choices[i];
    return total;
}

/// @brief The word as stock stores a stepped choice: the middle of its bucket.
/// @param choice Index into the declared choices.
/// @param count Number of valid elements.
/// @return Midpoint in the representation used by the active synth control bank.
inline i32 midpoint(u32 choice, u32 count) {
    const u32 bucket = 0x7fffffffu / count;
    return static_cast<i32>(choice * bucket + bucket / 2);
}

/// @brief The packed word's choices, the first control most significant.
/// @param word 32-bit field in firmware order.
/// @param choices Available options in declaration order.
/// @param count Number of valid elements.
/// @param fields Borrowed fields for this call.
inline void decode(i32 word, const u8* choices, u32 count, u32* fields) {
    const u32 total = states(choices, count);
    u32 index = word < 0 ? 0 : static_cast<u32>(word) / (0x7fffffffu / total);
    if (index >= total) index = total - 1;
    for (u32 i = count; i-- > 0;) {
        fields[i] = index % choices[i];
        index /= choices[i];
    }
}

/// @brief Encode the current record for the active synth control bank.
/// @param fields Borrowed fields for this call.
/// @param choices Available options in declaration order.
/// @param count Number of valid elements.
/// @return Encode in the representation used by the active synth control bank.
inline i32 encode(const u32* fields, const u8* choices, u32 count) {
    u32 index = 0;
    for (u32 i = 0; i < count; ++i) index = index * choices[i] + fields[i];
    return midpoint(index, states(choices, count));
}
}}}
