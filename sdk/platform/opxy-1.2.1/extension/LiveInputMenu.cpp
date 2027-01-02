/// @file

#include "LiveInputTransport.hpp"
#include "Stock.hpp"
#include "../../common/extension/ExtensionRuntime.hpp"
#include <opxy/live_input.hpp>

extern "C" {
opxy::u32 sdk_live_input_page() __asm__("sdk_live_input_page");
bool sdk_live_input_toggle_page() __asm__("sdk_live_input_toggle_page");
bool sdk_live_input_turn(opxy::u32, const opxy::i32*) __asm__("sdk_live_input_turn");
const char* sdk_live_input_caption(opxy::u32, bool) __asm__("sdk_live_input_caption");
const char* sdk_live_input_page_hint() __asm__("sdk_live_input_page_hint");
void sdk_live_input_publish() __asm__("sdk_live_input_publish");
opxy::u32 sdk_live_input_option_bits() __asm__("sdk_live_input_option_bits");
}

namespace {
using namespace opxy;
using namespace opxy::platform;
using namespace live_input_transport;

/// Controls published to the live input page.
OPXY_STOCK_AT(gui_parameters, 86bd027c);
/// Current page of the live input menu.
constexpr u32 selected_page = 0x0801eae4;
/// Current destination chosen by the GUI.
u32 selected[live_input::row_count];
/// Whether the scale follows the active context.
u32 automatic_scale;
bool initialized, /**< Tracks whether initialized applies during the external audio page. */
    extra_page; /**< Tracks whether extra page applies during the external audio page. */

/// Transport state at the last live input publication.
bool wasPlaying;
/// Remaining controller updates to refresh the audio copy after a transport edge.
u32 resends;

/// @brief Resolve shift controls for the external audio page.
/// @return Pointer into the storage used for the external audio page.
const live_input::Controls* shift_controls() {
    const auto* live = extensions_live_input();
    const auto* controls = live ? live->controls : nullptr;
    if (controls && !initialized) {
        for (u32 row = 0; row < live_input::row_count; ++row) selected[row] = controls->rows[row].initial;
        initialized = true;
    }
    return controls;
}

/// @brief Test for extra before using the optional data.
/// @param controls Read-only controls borrowed for this call.
/// @return True when `live_input::has_rows(controls, live_input::first_rows, live_input::row_count)`.
bool has_extra(const live_input::Controls& controls) {
    return live_input::has_rows(controls, live_input::first_rows, live_input::row_count);
}

/// @brief Resolve the row associated with the current selection.
/// @param encoder Physical control position before parameter remapping.
/// @return Row for in the representation used by the external audio page.
u32 row_for(u32 encoder) {
    return extra_page ? live_input::first_rows + encoder :
        encoder ? encoder - 1 : live_input::row_count;
}

/// @brief Resolve brain scale for the external audio page.
/// @return Brain scale with an explicit zero fallback.
u32 brain_scale() {
    // The stock Brain M1 renderer selects its manual scale triple or the
    // resolved triple returned by 8d58b324. Its keyboard uses the first word
    // as the pitch-class base and the third as the scale family (8d5ab190).
    OPXY_STOCK_AT(project, 840a0524);
    OPXY_STOCK_AT(manual, 84eb5584);
    OPXY_STOCK_AT(resolved, 860bf520);
    if (!word(project) || word(project + 4)) return 0;
    const bool follows_brain = byte(manual) || byte(manual + 8);
    const u32 source = follows_brain
        ? resolved + (byte(resolved) ? 0x0c : byte(resolved + 8) ? 0x40 : 0x74)
        : manual + 0x74;
    const u32 base = word(source), family = word(source + 8);
    if (base >= 12 || family >= 2) return 0;
    return 1 + base + 12 * family;
}

/// @brief Advance the external audio page for one service pass.
/// @param value Source value in the caller's representation.
/// @param count Number of valid elements.
/// @param event Incoming event borrowed until return.
/// @return Whether the step check succeeded.
bool step(u32& value, u32 count, const i32* event) {
    if (event && event[0]) {
        if (event[0] > 0 && value + 1 < count) ++value;
        if (event[0] < 0 && value) --value;
        sdk_live_input_publish();
    }
    return true;
}

}

/// @brief Identify the active bank of external audio controls.
/// @return Page selected for live input controls.
opxy::u32 sdk_live_input_page() {
    if (byte(kSelectedTrack) != track || word(selected_page) != 0 ||
        !shift_held() || !shift_controls()) return 0;
    return extra_page ? 2 : 1;
}

/// @brief Switch between the two input control banks.
/// @return False if `!sdk_live_input_page() || !has_extra(*shift_controls())` or a subsequent check fails.
bool sdk_live_input_toggle_page() {
    if (!sdk_live_input_page() || !has_extra(*shift_controls())) return false;
    extra_page = !extra_page;
    return true;
}

/// @brief Read the prompt associated with the selected control bank.
/// @return Borrowed pointer, null if no matching record is available.
const char* sdk_live_input_page_hint() {
    const auto* controls = shift_controls();
    if (!controls || !has_extra(*controls)) return nullptr;
    return extra_page ? controls->first_page_hint : controls->second_page_hint;
}

/// @brief Handle encoder movement on the external audio page.
/// @return Whether the gesture was handled by this path.
bool sdk_live_input_turn(opxy::u32 encoder, const opxy::i32* event) {
    if (encoder >= 8 || !sdk_live_input_page()) return false;
    const u32 row = row_for(encoder % 4);
    const auto& controls = *shift_controls();
    if (row >= live_input::row_count || !controls.rows[row].count) return false;
    return step(selected[row], controls.rows[row].count, event);
}

/// @brief Format the choice shown for an external audio control.
/// @return Borrowed pointer, null if no matching record is available.
const char* sdk_live_input_caption(opxy::u32 encoder, bool label) {
    if (encoder >= live_input::second_rows) return nullptr;
    const u32 row = row_for(encoder);
    const auto* controls = shift_controls();
    if (!controls || row >= live_input::row_count || !controls->rows[row].count) return nullptr;
    const auto& spec = controls->rows[row];
    return label ? spec.label : spec.labels[selected[row]];
}

/// @brief Compute the packed width required by the external audio choices.
/// @return Encoded input choices, zero if no controls are available.
opxy::u32 sdk_live_input_option_bits() {
    const auto* controls = shift_controls();
    return controls ? option_bits(*controls, selected, automatic_scale) : 0;
}

/// @brief Make updated GUI selections visible to the audio board.
void sdk_live_input_publish() {
    if (extra_page && !sdk_live_input_page()) extra_page = false;
    if (!shift_controls()) return;
    automatic_scale = brain_scale();
    const u32 options = sdk_live_input_option_bits();
    const u32 address = gui_parameters + 0x4080 + (track * words + slot) * 4;
    const u32 previous = word(address);
    const bool monitored = monitoring(previous) && extensions_monitor_available();
    const u32 value = (monitored ? previous & ~option_mask : tag) | options;
    // Stock may overwrite the audio copy during or just after a transport change.
    const bool playing = byte(kPlaying) || byte(kPlaying + 1);
    if (playing != wasPlaying) resends = 2;
    wasPlaying = playing;
    const auto publishWord = [](u32 next) {
        stock<void(u32, u32, u32, i32)>(OPXY_STOCK(8d5acea8))(gui_parameters, track, slot, static_cast<i32>(next));
    };
    // The setter skips equal words. Preserve every control and the scale in both writes.
    // The monitor envelope tolerates a brief unmarked word during a live-value reset.
    if (previous == value && resends)
        publishWord(monitored ? (value & ~input_monitor::mask) | tag : value ^ 1u);
    if (previous != value || resends) publishWord(value);
    if (resends) --resends;
}
