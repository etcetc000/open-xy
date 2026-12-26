/// @file

// A send effect's source dry, faded with its return (fx_object.cpp.in dry_level).
//
// Stock OS 1.2.1, audio side, read from the image (not measured on a device):
// - The audio loop (8d510760) builds a send's requested effect (84042700 + 4 track) at the
//   start of a block, before any mixing, once the send's fade gain (8404caf8 + 4 track) is
//   within 0x346dc of zero; it then calls the new object's init and makes it current
//   (8404cb38 + 4 track).
// - The track mix, later in the same block, asks each send's object for its dry level (+0x1c)
//   lowers the track's dry by each send's shaped send amount times 1 - d; without an object,
//   d is unity. That factor times the track level is ramped
//   sample by sample from the last block's value: stock smooths the dry over one block, no more.
// - The send call (8d50f594), after the mix, moves the fade gain towards full while the
//   requested effect is the current one and towards zero otherwise, by at most 2^29 (a
//   quarter of full scale) a block: a linear fade over 4 blocks down and 5 up (5.8 ms
//   and 7.3 ms), which its return coefficients follow sample by sample within each block.
//
// So with a dry level below unity the return fades on an effect change while the source
// dry, held down by the old object's answer, does not: the tracks sending to it dip for the
// whole fade out, and their dry steps when the next object answers. An effect that mixes
// its own dry (dryLevel 0) dips by the send's whole share.
//
// The fix: answer d' = 1 - g (1 - d), with g the gain this block's send call will reach
// (stock's step, below, from the gain the last block left). The source dry then moves
// opposite to the return, along the same per-block ramps, in both directions; at full gain
// d' is d, and at zero gain unity, which is what stock's absent object and stock's own
// unity-dry effects answer, so a change to or from them is continuous too. A call for an
// object that is in neither send (a benchmark, an insert) gets d unchanged.
#pragma once
#include <opxy/q31.hpp>
#include "../runtime/Stock.hpp"

namespace opxy { namespace platform { namespace send_fade {
// None of these is in a block the fast_memory capability moves (tests/test_send_fade.py).
/// The effect object per track.
OPXY_STOCK_AT(kObjects, 11b01d88);
/// The requested effect per track.
OPXY_STOCK_AT(kRequested, 84042700);
/// The current effect per track.
OPXY_STOCK_AT(kCurrent, 8404cb38);
/// The send's Q31 fade gain per track.
OPXY_STOCK_AT(kGain, 8404caf8);
const u32 first_send = 14, /**< Track index of the first send. */ sends = 2; /**< Number of effect sends. */
/// Gain at the end of the fade-in.
const i32 full = q31::maximum;

/// @brief Stock's gain after one send call (8d50f594): the distance to the target, saturated, limited to
///     -2^29..2^29 - 1 by a saturating shift left by two and back, then added.
/// @param gain Level multiplier in the current processing format.
/// @param settled Enable the settled path for this call.
/// @return Next gain in the representation used by the two effect sends.
inline i32 next_gain(i32 gain, bool settled) {
    const i32 distance = q31::subtract(settled ? full : 0, gain);
    const i32 step = q31::shift_right(q31::shift_left(distance, 2), 2);
    return q31::add(gain, step);
}

/// @brief The dry level that follows the return: 1 - g (1 - d).
/// @param dry Signal before wet processing.
/// @param gain Level multiplier in the current processing format.
/// @return Follow in the representation used by the two effect sends.
inline i32 follow(i32 dry, i32 gain) { return q31::subtract(full, q31::multiply(gain, q31::subtract(full, dry))); }

/// @brief The answer for object, whose own dry level is dry.
/// @param object Borrowed object supplied by the current stock callback.
/// @param dry Signal before wet processing.
/// @return Dry in the representation used by the two effect sends.
inline i32 dry(const void* object, i32 dry) {
    for (u32 track = first_send; track < first_send + sends; ++track) {
        if (*at<const void* const volatile>(kObjects + 4 * track) != object) continue;
        const bool settled = *at<const volatile u32>(kRequested + 4 * track) == *at<const volatile u32>(kCurrent + 4 * track);
        return follow(dry, next_gain(*at<const volatile i32>(kGain + 4 * track), settled));
    }
    return dry;
}
}}}
