/// @file
#pragma once
#include <opxy/core/Types.hpp>

namespace opxy {
namespace live_input {

// Rows 0–2 are encoders 2–4 on page one. Rows 3–6 are encoders
// 1–4 on page two. An empty row has no label or choices.
constexpr u32 first_rows = 3,             ///< Available encoder positions in this bank.
    second_rows = 4,                      ///< Available encoder positions in this bank.
    row_count = first_rows + second_rows; ///< Total controls across both pages.
constexpr u32 choice_bits = 18,           ///< Combined bit budget for the saved selections.
    max_choices = 32;                     ///< Maximum number of choices in one control.
/// One row of external audio encoder assignments.
struct Row {
    /// Short name shown above the control.
    const char* label;
    /// Display strings in saved choice order.
    const char* const* labels;
    u32 count,   ///< Valid elements in the active prefix.
        initial; ///< Choice index to use before any edits.
};
/// Select one live input choice that sends a custom payload to the audio callback.
struct Performance {
    u32 row,    ///< Zero-based row across both pages.
        choice; ///< Zero-based choice within the row.
    /// Bounded GUI callback. Read all row indices and the Brain code (0 through 24).
    /// Return a payload in the low 20 bits. Do not retain the array.
    u32 (*encode)(const u32*, u32);
};
/// Maximum number of independent banks on the live input page.
constexpr u32 max_banks = 8;
/// Select a group of controls that remembers its values for each selector choice.
struct Banks {
    u32 selector; ///< Zero-based row that selects a bank.
    u32 mask;     ///< One bit per banked row. Do not include the selector.
};
/// Both rows of the external audio page, including the optional Brain control.
struct Controls {
    /// Assignments in physical encoder order.
    Row rows[row_count];
    /// Optional help text for the corresponding bank.
    const char* first_page_hint;
    /// Optional help text for the corresponding bank.
    const char* second_page_hint;
    /// Optional performance choice. The descriptor must outlive the controls.
    const Performance* performance = nullptr;
    /// Optional bank layout. The descriptor must outlive the controls.
    const Banks* banks = nullptr;
};
/// Control values for the active external audio processing block.
struct Parameters {
    /// Choice labels or indices in the order declared by the machine.
    u32 choices[row_count]; // indices in Controls row order
    /// Current pitch-class mask, or zero when unavailable.
    u32 brain;
    /// Low 20 bits from the selected performance choice, or zero for ordinary choices.
    u32 performance;
};

/// @param count Number of valid elements.
/// @return The bit budget for the declared choices.
constexpr u32 width(u32 count)
{
    return count <= 1 ? 0 : 1 + width((count + 1) / 2);
}
/// @param caption Text to measure or display.
/// @param size Available storage in bytes.
/// @return Bytes required by a terminated control caption.
constexpr u32 caption_bytes(const char* caption, u32 size = 0)
{
    return !caption || size == 32 || !caption[size] ? size : caption_bytes(caption, size + 1);
}
/// @brief Check that a choice index fits the reserved storage.
/// @param row Encoder bank to draw.
/// @param prefix Initial portion of the buffer.
/// @param i Row position currently under validation.
/// @return True when the choice indices fit the available bits.
constexpr bool choices_fit(const Row& row, u32 prefix, u32 i = 0)
{
    return i == row.count || (row.labels[i] && prefix + caption_bytes(row.labels[i]) <= 31 &&
                              choices_fit(row, prefix, i + 1));
}
/// @brief Validate the bounded external input control layout before registration.
/// @param row Encoder bank to draw.
/// @param hint First-page display hint.
/// @return True when the choice layout fits the display and storage limits.
constexpr bool row_valid(const Row& row, const char* hint)
{
    return !row.count
               ? !row.label && !row.labels && !row.initial
               : row.label && row.labels && row.count <= max_choices && row.initial < row.count &&
                     choices_fit(row, caption_bytes(row.label) + 3 +
                                          (hint ? 3 + caption_bytes(hint) : 0));
}
/// @param controls Current control assignments.
/// @param from Source for this transfer.
/// @param end Exclusive end of the active range.
/// @return Whether the external input page has controls to render.
constexpr bool has_rows(const Controls& controls, u32 from, u32 end)
{
    return from < end && (controls.rows[from].count || has_rows(controls, from + 1, end));
}
/// @brief Validate the bounded external input control layout before registration.
/// @param controls Current control assignments.
/// @param i Row position currently under validation.
/// @param remaining Time left in the transition.
/// @return True when the choice layout fits the display and storage limits.
constexpr bool rows_valid(const Controls& controls, u32 i, u32 remaining)
{
    return i == row_count ||
           (row_valid(controls.rows[i], i == first_rows - 1  ? controls.second_page_hint
                                        : i == row_count - 1 ? controls.first_page_hint
                                                             : nullptr) &&
            width(controls.rows[i].count) <= remaining &&
            rows_valid(controls, i + 1, remaining - width(controls.rows[i].count)));
}
/// @brief Validate the bounded external input control layout before registration.
/// @param controls Current control assignments.
/// @return True when the choice layout fits the display and storage limits.
constexpr bool valid_banks(const Controls& controls)
{
    const auto* banks = controls.banks;
    if (!banks) {
        return true;
    }
    if (banks->selector >= row_count || !banks->mask || banks->mask >> row_count ||
        (banks->mask & (1u << banks->selector))) {
        return false;
    }
    const u32 count = controls.rows[banks->selector].count;
    if (count < 2 || count > max_banks) {
        return false;
    }
    for (u32 i = 0; i < row_count; ++i) {
        if ((banks->mask & (1u << i)) && !controls.rows[i].count) {
            return false;
        }
    }
    return true;
}
/// @brief Validate control captions, banks and the optional performance setting.
/// @param controls Current control assignments.
/// @return True when all rows and choices fit.
constexpr bool valid_controls(const Controls& controls)
{
    const auto* mode = controls.performance;
    return has_rows(controls, 0, first_rows) && rows_valid(controls, 0, choice_bits) &&
           valid_banks(controls) &&
           (!mode || (mode->row < row_count && mode->choice < controls.rows[mode->row].count &&
                      mode->encode));
}

/// @brief Read a live input choice on the GUI thread.
/// @param row Zero-based control row.
/// @return Current choice, or zero for an absent row.
u32 choice(u32 row);
/// @brief Move a choice by signed steps on the GUI thread. Stop at either end.
/// @param row Zero-based control row.
/// @param delta Signed number of detents.
/// @return Resulting choice, or zero for an absent row.
u32 step_row(u32 row, i32 delta);
/// @brief Restore a banked choice on the GUI thread. Ignore invalid arguments.
/// @param bank Zero-based selector choice.
/// @param row Zero-based banked control row.
/// @param value New choice index.
void set_banked(u32 bank, u32 row, u32 value);
} // namespace live_input
} // namespace opxy
