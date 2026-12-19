/// @file
#pragma once
#include <opxy/hardware/Track.hpp>
#include <opxy/ui/drawing.hpp>

namespace opxy {
namespace draw {
/// Maximum additional controls exposed while Shift is held.
const u32 shift_entries = 8;

// A synth's Shift row (docs/display.md#a-synths-shift-row) as its page
// shows it. held is 1 while Shift is held on the engine page, when the encoders
// turn the row; line is the page the encoders are on (0 or 1), whose entries
// 4 * line .. 4 * line + 3 Shift turns; values holds each entry's Q31 word, as
// render receives it in parameters[8 + i] (0 beyond the declared entries and for
// an absent one). Read-only and display-only: audio callbacks never call it.
/// Shift controls for the visible page, valid even between Shift gestures.
struct ShiftRow {
    /// Whether Shift is down on the synth page.
    u32 held;
    /// Zero-based row currently edited by the four encoders.
    u32 line;
    /// Current values in declaration order.
    i32 values[shift_entries];
};
} // namespace draw
} // namespace opxy

// The Shift row of the synth on a track; never null. The device fills it for the
// selected instrument track's synth; the browser preview from its host
// (PreviewDisplay.tick's shift row); every other track and machine reads zeros.
#include <opxy/detail/abi/synth_shift.hpp>

namespace opxy {
namespace draw {
/// Read a synth Shift row by instrument button, only during display rendering.
/// @param track Track receiving this operation.
/// @return The Shift bank corresponding to the current synth page.
// NOLINTNEXTLINE(readability-identifier-naming) Keep both overloads under the v1 name.
inline const ShiftRow& shift_row(hardware::InstrumentTrack track)
{
    return *opxy_synth_shift(track.number() - 1);
}

/// @param input Snapshot borrowed for this callback.
/// @return The Shift bank corresponding to the current synth page.
inline const ShiftRow& shift_row(const Input& input)
{
    return *opxy_synth_shift(input.track);
}
} // namespace draw
} // namespace opxy
