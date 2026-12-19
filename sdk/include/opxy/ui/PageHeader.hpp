/// @file
#pragma once
#include <opxy/text/Format.hpp>
#include <opxy/ui/Drawing.hpp>
#include <opxy/ui/Easing.hpp>

namespace opxy {
namespace draw {
// Fixed two-row synth header. Pair with the artwork emitted by
// sdk.py new --controls 8: eight consecutive bar nodes and text slots 0..15.
// Store this state in DisplayState; reset() also works on uninitialized storage.
/// Per-display animation history for the two four-knob rows.
struct PageHeader {
    u32 initialized, ///< A previous snapshot exists for comparison.
        track,       ///< Track identity for this callback, independent of the selected page.
        page;        ///< Active bank of four parameter positions.
    i32 position,    ///< Offset within the current timeline.
        elapsed;     ///< Q10 seconds since the previous display update.
    /// @brief Restart header animation on the next valid input.
    void reset()
    {
        initialized = 0;
    }
};
const u32 page_header_nodes = 8, ///< Number of nodes reserved for both parameter rows.
    page_header_texts = 16;      ///< Number of texts reserved for both parameter rows.
/// Number of slots reserved for both parameter rows.
const u8 page_header_slots[2][4] = {{0, 1, 2, 3}, {4, 5, 6, 7}};

namespace page_header_detail {
/// @brief Interpolate between row animation endpoints.
/// @param a First operand.
/// @param b Second operand.
/// @param position Interpolation weight.
/// @return Value at the supplied animation position.
static inline i32 mix(i32 a, i32 b, i32 position)
{
    return a + floor_q10((b - a) * position);
}
/// @brief Convert an ASCII capital for the inactive header row.
/// @param out Caller-owned destination.
/// @param title Header labels in display order.
static inline void lowercase(char* out, const char* title)
{
    copy(out, text_capacity, title);
    for (u32 i = 0; out[i]; ++i) {
        if (out[i] >= 'A' && out[i] <= 'Z') {
            out[i] += 'a' - 'A';
        }
    }
}
} // namespace page_header_detail

// titles and values are indexed by saved parameter slot, never by the current
// encoder selection. Supply real-unit captions; use header_amount for amounts.
// slots maps page/column to parameter slot when alternates are not in column order.
// Other artwork belongs below y=38. No audio state or drawing ABI changes.
/// @brief Animate a pair of four-control rows using caller-provided titles and values.
/// @param state Persistent history owned by the caller.
/// @param input Snapshot borrowed for this callback.
/// @param frame Retained display frame for this GUI update.
/// @param titles Header labels in display order.
/// @param values Visible captions or control values.
/// @param first_node First artwork index reserved for header nodes.
/// @param slots Saved positions assigned to visible columns.
template <class F>
static inline void page_header(PageHeader& state, const Input& input, F& frame,
                               const char* const (&titles)[8],
                               const char (&values)[8][header_capacity], u32 first_node,
                               const u8 (&slots)[2][4] = page_header_slots)
{
    static_assert(F::text_count >= page_header_texts, "Two-page header needs 16 text slots");
    static_assert(F::node_count >= page_header_nodes, "Two-page header needs eight bar nodes");
    u32 page = 0;
    for (u32 col = 0; col < 4; ++col) {
        if (slots[1][col] != slots[0][col] && input.shown[col] == slots[1][col]) {
            page = 1;
        }
    }
    const i32 target = page ? unit : 0, settle = 154;
    if (!state.initialized || state.track != input.track || input.reduced_motion) {
        state.position = target;
        state.elapsed = settle;
    } else if (state.page != page) {
        // Reverse from the current position, including presses during a transition.
        state.elapsed = 0;
    } else if (state.elapsed < settle) {
        const i32 dt = clamp(input.elapsed, 0, settle);
        state.elapsed += dt;
        state.position =
            state.elapsed >= settle
                ? target
                : target + floor_q10((state.position - target) *
                                     static_cast<i32>(page_header_detail::remaining(dt) >> 6));
    }
    state.initialized = 1;
    state.track = input.track;
    state.page = page;
    const i32 p = state.position;
    const u32 bright = p >= unit / 2 ? 1 : 0;
    constexpr i32 kBarSpacingPixels = 60;
    constexpr i32 kRowTravelPixels = 18;
    for (u32 i = 0; i < page_header_nodes; ++i) {
        place(frame, first_node + i, i * kBarSpacingPixels * unit, kRowTravelPixels * p, unit, 0,
              Paint::keep);
    }
    for (u32 row = 0; row < 2; ++row) {
        const i32 title_y =
            page_header_detail::mix((row ? 33 : 10) * unit, (row ? 28 : 13) * unit, p);
        const i32 value_y =
            page_header_detail::mix(row ? 33 * unit : 17818, row ? 36250 : 13 * unit, p);
        const i32 size = page_header_detail::mix(row ? 666 : unit, row ? unit : 666, p);
        const u32 title_slot = row == bright ? 0 : 8, value_slot = row == bright ? 4 : 12;
        const i32 scale = row == bright ? size : floor_q10(size * 1575);
        for (u32 col = 0; col < 4; ++col) {
            const u32 slot = slots[row][col];
            char title[text_capacity];
            page_header_detail::lowercase(title, titles[slot]);
            text(frame, title_slot + col, (5 + 120 * col) * unit, title_y, unit, title);
            text(frame, value_slot + col, (65 + 120 * col) * unit, value_y, scale, values[slot]);
        }
    }
    for (u32 col = 0; col < 4; ++col) {
        header(frame, col, values[slots[page][col]]);
    }
}

// The same header for a synth with a Shift row: pass draw::shift_row(input)
// (opxy/synth/Synth.hpp) as `shift`, with the row's titles and captions indexed by
// entry, 0..7. While Shift is held, both rows name and show the row instead, as a
// padMix kit's header shows its two Shift rows: page 1's entries (0..3) on top and
// page 2's (4..7) under them, the page the encoders are on bright on the bar and
// the other small and grey. A press, with Shift held or not, moves the bar as it
// does without Shift. Absent entries take an empty title and caption. Shift's press
// and release change only the sixteen texts and the four header strings.
template <class F, class Row>
static inline void
/// @brief Animate a pair of four-control rows using caller-provided titles and values.
/// @param state Persistent history owned by the caller.
/// @param input Snapshot borrowed for this callback.
/// @param frame Retained display frame for this GUI update.
/// @param titles Header labels in display order.
/// @param values Visible captions or control values.
/// @param first_node First artwork index reserved for header nodes.
/// @param slots Saved positions assigned to visible columns.
/// @param shift Current Shift state or row.
/// @param shift_titles Additional header contents for the Shift row.
/// @param shift_values Additional header contents for the Shift row.
page_header(PageHeader& state, const Input& input, F& frame, const char* const (&titles)[8],
            const char (&values)[8][header_capacity], u32 first_node, const u8 (&slots)[2][4],
            const Row& shift, const char* const (&shift_titles)[8],
            const char (&shift_values)[8][header_capacity])
{
    if (!shift.held) {
        page_header(state, input, frame, titles, values, first_node, slots);
        return;
    }
    u32 page = 0;
    for (u32 col = 0; col < 4; ++col) {
        if (slots[1][col] != slots[0][col] && input.shown[col] == slots[1][col]) {
            page = 1;
        }
    }
    // The entries in column order: the shown slots select the same page, so the bar
    // keeps its place and the rows their order.
    Input row_input = input;
    for (u32 col = 0; col < 4; ++col) {
        row_input.shown[col] = static_cast<u8>(4 * page + col);
    }
    page_header(state, row_input, frame, shift_titles, shift_values, first_node);
}
#if defined(OPXY_SDK_V2)
/// @brief Draw a two-row header from a typed screen snapshot.
/// @param state Persistent history owned by the caller.
/// @param input Snapshot borrowed for this callback.
/// @param frame Retained display frame for this GUI update.
/// @param args Optional header placement and Shift values.
template <class F, class... Args>
static inline void page_header(PageHeader& state, const ScreenInput& input, F& frame,
                               const Args&... args)
{
    page_header(state, opxy::detail::abi::ScreenAccess::snapshot(input), frame, args...);
}
#endif
} // namespace draw
} // namespace opxy
