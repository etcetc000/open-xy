/// @file
// The odd_meter capability (drop steps in odd meter, docs/extensions.md): stock 1.2.1 always
// runs a 16-step bar. The time signature is the low nibble of byte 0x1f of the live project
// header (stock's getter 8d584418).
//
// The profile hooks:
//  - 8d5ab800 (function entry, jump): returns a playback-only copy of the pattern notes with
//    the notes in each bar's dropped steps removed. Later bars keep their stock positions.
//  - 8d5ab82c (function entry, jump): advances the track player's position. A position inside a
//    bar's dropped steps maps to the next bar's step 1, so each bar plays only its first steps
//    and the dropped steps take no time. A position at the pattern end snaps to the stock loop
//    length so stock wraps it to zero.
//  - 8d5ac630, 8d592f8c and L1 11a0ac16/ada0/af46/b05e (calls to 8d586b50): the default
//    sixteenth-note step scale becomes eighth-note timing for 5/4 and 12/8, when the track
//    still has stock's default 1/1 scale.
//  - L1 11a0a770 (the pattern-record call inside stock's loop-duration function 11a0a740): the
//    returned record carries the effective played length and scale, so the transport and
//    metronome loop duration wraps after the played bars instead of the raw 16-step bars. Both
//    callers of 11a0a740 use it.
//
// No project or pattern bytes are changed; the stock editor and saver keep their 16-step bar
// layout.
#include "OddMeter.hpp"

#include <opxy/core/Types.hpp>

#include "../runtime/Stock.hpp"

namespace opxy {
namespace platform {
namespace odd_meter {
namespace {

/// @brief Track index byte in a player object.
constexpr u32 kTrackOffset = 0x194;
/// @brief Position word in a player object, in fixed-point position units.
constexpr u32 kPositionOffset = 0x198;

/// @brief The live project's time signature.
/// @return Stock's time signature enum; 4/4 with no project or an unknown value.
u8 signature()
{
    const u32 project = word(kProject);
    if (!project || word(kProject + 4)) {
        return FourFour;
    }
    return static_cast<u8>(byte(project + kTimeSignatureOffset) & kTimeSignatureMask);
}

/// @brief Stock's pattern record with the effective played length and scale bytes.
/// @param track Zero-based track index.
/// @return The stock record, or a copy with bytes +0 and +8 made effective for the signature.
u32 record(u32 track)
{
    const u32 original = stock<u32(u32)>(OPXY_STOCK(8d586014))(track);
    const u8 sig = signature();
    if (!original || !active(sig) || track >= kTracks) {
        return original;
    }
    static u8 copy[kTracks][16];
    for (u32 i = 0; i < 16; ++i) {
        copy[track][i] = static_cast<u8>(byte(original + i));
    }
    copy[track][0] = static_cast<u8>(effectiveLength(byte(original), sig));
    copy[track][8] = effectiveScale(static_cast<u8>(byte(original + 8)), sig);
    return static_cast<u32>(reinterpret_cast<Address>(copy[track]));
}

/// @brief Advance the track player over the dropped steps of each bar.
/// @param player Track player object.
/// @param delta Position advance for this tick.
/// @return Result of stock's trigger call.
u32 advance(u32 player, i32 delta)
{
    if (!player) {
        return stock<u32(u32, i32, u32, u32, u32)>(OPXY_STOCK(8d5ac4d8))(player, delta, 1, 1, 0);
    }
    i32 next = static_cast<i32>(word(player + kPositionOffset)) + delta;
    const u8 sig = signature();
    const u32 track = byte(player + kTrackOffset);
    if (active(sig) && track < kTracks) {
        next = jumpPosition(next, sig);
        const i32 loop =
            static_cast<i32>(stock<u32(u32)>(OPXY_STOCK(8d586800))(track) * kStepUnits);
        if (loop > 0 && next >= loop) {
            next = loop;
        }
    }
    return stock<u32(u32, i32, u32, u32, u32)>(OPXY_STOCK(8d5ac4d8))(player, next, 1, 1, 0);
}

} // namespace

/// @brief The track's effective scale for the live project's time signature.
/// @param track Zero-based track index.
/// @return Stock's scale, or 1/2 for 5/4 and 12/8 when the track still has 1/1.
u32 scale(u32 track)
{
    const u8 original = static_cast<u8>(stock<u32(u32)>(OPXY_STOCK(8d586b50))(track));
    return effectiveScale(original, signature());
}

/// @brief The pattern notes stock's track clock plays.
/// @param trackClock Stock's track clock object.
/// @return A playback-only container without the notes in dropped steps, or stock's container.
notes::Container* clock(void* trackClock)
{
    const u32 address = static_cast<u32>(reinterpret_cast<Address>(trackClock));
    const u32 track = byte(address + kTrackOffset);
    auto* source = stock<notes::Container*(u32, u32)>(OPXY_STOCK(8d5875c8))(track, 0);
    if (!source) {
        return source;
    }
    const u8 sig = signature();
    if (!active(sig) || track >= kTracks) {
        return source;
    }
    static notes::Container projected;
    if (!project(*source, sig, projected)) {
        return source;
    }
    return &projected;
}

} // namespace odd_meter
} // namespace platform
} // namespace opxy

// The profile's hooks name these symbols without Blackfin's leading underscore. Each
// definition carries the name through `__asm__`; a plain `extern "C"` definition would get the
// leading underscore, and the hook would miss it.
extern "C" {
/// @brief 8d5ab800: pattern notes without the notes in the dropped steps.
/// @param trackClock Stock's track clock object.
/// @return The playback-only note container, or stock's container.
opxy::platform::notes::Container* sdkOddMeterClock(void* trackClock) __asm__("sdk_odd_meter_clock");
/// @brief 8d5ab82c: player position advance over the dropped steps.
/// @param player Track player object.
/// @param delta Position advance for this tick.
/// @return Result of stock's trigger call.
opxy::u32 sdkOddMeterAdvance(opxy::u32 player, opxy::i32 delta) __asm__("sdk_odd_meter_advance");
/// @brief 8d5ac630 and other scale calls: the track's effective scale.
/// @param track Zero-based track index.
/// @return The effective scale index.
opxy::u32 sdkOddMeterScale(opxy::u32 track) __asm__("sdk_odd_meter_scale");
/// @brief 11a0a740's record call: the effective pattern length and scale.
/// @param track Zero-based track index.
/// @return The stock record, or the effective copy.
opxy::u32 sdkOddMeterRecord(opxy::u32 track) __asm__("sdk_odd_meter_record");
}
opxy::platform::notes::Container* sdkOddMeterClock(void* trackClock)
{
    return opxy::platform::odd_meter::clock(trackClock);
}
opxy::u32 sdkOddMeterAdvance(opxy::u32 player, opxy::i32 delta)
{
    return opxy::platform::odd_meter::advance(player, delta);
}
opxy::u32 sdkOddMeterScale(opxy::u32 track)
{
    return opxy::platform::odd_meter::scale(track);
}
opxy::u32 sdkOddMeterRecord(opxy::u32 track)
{
    return opxy::platform::odd_meter::record(track);
}
