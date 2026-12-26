/// @file

#include "LiveInputTransport.hpp"
#include "StockBrowser.hpp"
#include "Stock.hpp"
#include "../../common/extension/ExtensionRuntime.hpp"
/// @brief Compute the packed width required by the external audio choices.
/// @return Encoded input choices, zero if no controls are available.
extern "C" opxy::u32 sdk_live_input_option_bits() __asm__("sdk_live_input_option_bits");
/// @brief Call the firmware implementation of GUI role through the current profile.
/// @return Stock GUI role in the representation used by live input monitoring.
extern "C" opxy::u32 stock_gui_role() __asm__("stock_gui_role");

namespace opxy { namespace platform { namespace input_monitor {
namespace {
/// Pointer to the project being monitored.
OPXY_STOCK_AT(kMonitorProject, 840a0524);
/// Recorder flags used to select the monitored input.
OPXY_STOCK_AT(kMonitorRecorder, 860c072c);
const u32 kMonitorInputEnabled = 0x08023c48; /**< Stock address for monitor input enabled in this firmware profile. */
/// Stock address for GUI parameters in this firmware profile.
OPXY_STOCK_AT(kGuiParameters, 86bd027c);
/// Shared automatic read at the point of use by live input monitoring.
volatile u32 automatic;
bool owned, /**< Tracks whether owned applies during live input monitoring. */
    blocked, /**< Tracks whether blocked applies during live input monitoring. */
    releasing, /**< Tracks whether releasing applies during live input monitoring. */
    release_pending; /**< Tracks whether release pending applies during live input monitoring. */
u32 project, /**< Opaque stock identity. Do not retain across project changes. */
    epoch; /**< Generation checked across handoffs. */
/// Deadline for releasing the monitor.
extensions::Time release_at;
/// Retained selector for live input monitoring.
stock_browser::StockSelector<2> selector = {};

// LIVE publication uses stock's existing parameter transport. Its stored
// counterpart is never touched; republish after stock clears its live values.
/// @brief LIVE publication uses stock's existing parameter transport.
/// @param value Source value in the caller's representation.
void publish(u32 value) {
    value |= sdk_live_input_option_bits();
    const u32 address = kGuiParameters + 0x4080 + (12 * 58 + word_index) * 4;
    if (word(address) != value)
        stock<void(u32,u32,u32,i32)>(OPXY_STOCK(8d5acea8))(kGuiParameters, 12, word_index, static_cast<i32>(value));
}
/// @brief Sentinel used to validate the record before use.
/// @param enabled Whether this feature participates in the update.
/// @return The encoded result `mark | (epoch << 1) | (enabled ? 1u : 0u)`.
u32 marker(bool enabled) { return mark | (epoch << 1) | (enabled ? 1u : 0u); }
/// @brief Handle status during live input monitoring.
/// @param text Character input for this operation.
void status(const char* text) {
    if (byte(kSelectedTrack) == 12 && word(kMonitorProject) && !word(kMonitorProject + 4) && byte(kMonitorInputEnabled))
        extension_notify(text);
}
/// @brief Release the current record for live input monitoring.
void release() {
    if (owned && stock<u32()>(OPXY_STOCK(8d4db490))()) stock<void(u32)>(OPXY_STOCK(8d4db4a4))(0);
    if (owned) {
        // The next stock controller update publishes the cleared monitor flag
        // before we release the envelope token. Releasing the token first would
        // briefly bypass the completed fade while audio still sees monitoring on.
        release_pending = true;
        const auto* text = extensions_monitor_text();
        if (automatic && text && text->idle) status(text->idle);
    }
    owned = releasing = false;
}
/// @brief Own bounded, versioned preference; invalid/missing data means Off.
/// @param write Cursor used for the next transfer.
/// @param choice Index into the declared choices.
/// @return False if `!id` or a subsequent check fails.
bool preference(bool write, u32& choice) {
    const char* id = extensions_monitor_owner();
    if (!id) return false;
    char path[sizeof("user/") - 1 + 32 + sizeof(".cfg")] = "user/";
    u32 length = 0;
    for (; id[length]; ++length) {
        const char c = id[length];
        if (length == 32 || !((c >= 'a' && c <= 'z') ||
            (length && ((c >= '0' && c <= '9') || c == '_')))) return false;
        path[sizeof("user/") - 1 + length] = c;
    }
    if (!length) return false;
    constexpr char suffix[] = ".cfg";
    for (u32 i = 0; i < sizeof(suffix); ++i)
        path[sizeof("user/") - 1 + length + i] = suffix[i];
    u8 bytes[8] = {'O','X','T','M',1,static_cast<u8>(choice),0,0};
    bytes[6] = bytes[5] ^ 0xa5u;
    void* file = stock<void*(const char*,const char*)>(OPXY_STOCK(8fed0348))(path, write ? "wb" : "rb");
    if (!file) return false;
    const u32 count = write
        ? stock<u32(const void*,u32,u32,void*)>(OPXY_STOCK(8fed0780))(bytes,1,sizeof(bytes),file)
        : stock<u32(void*,u32,u32,void*)>(OPXY_STOCK(8fed05bc))(bytes,1,sizeof(bytes),file);
    const int closed = stock<int(void*)>(OPXY_STOCK(8fed00ae))(file);
    if (closed || count != sizeof(bytes)) return false;
    if (bytes[0]!='O' || bytes[1]!='X' || bytes[2]!='T' || bytes[3]!='M' || bytes[4]!=1 ||
        bytes[5]>1 || bytes[6]!=(bytes[5]^0xa5u) || bytes[7]) return false;
    choice = bytes[5];
    return true;
}
/// @brief Current destination chosen by the GUI.
/// @param choice Index into the declared choices.
void selected(void*, u32 choice) {
    if (choice > 1 || choice == automatic) return;
    if (!preference(true, choice)) {
        const auto* text = extensions_monitor_text();
        if (text && text->save_failed)
            extension_notify(text->save_failed);
        return;
    }
    automatic = choice;
    // The next controller update releases our lease and disarms the gesture.
}
}
}}}

using namespace opxy;
using namespace opxy::platform;
/// @brief Read the owner's saved choice before its first GUI update: at startup for a built-in one, else once
///     the loader has activated it.
void sdk_input_monitor_startup() {
    if (!stock_gui_role() || !extensions_monitor_available()) return;
    u32 choice = 0;
    if (input_monitor::preference(false, choice)) input_monitor::automatic = choice;
}
/// @brief Report whether the input monitor owns the menu.
/// @return False if `!extensions_monitor_available()` or a subsequent check fails.
bool sdk_input_monitor_menu() {
    if (!extensions_monitor_available()) return false;
    const auto* text = extensions_monitor_text();
    if (!text || !text->title || !text->choices[0] || !text->choices[1]) return false;
    if (!input_monitor::selector.open(text->title, text->choices, input_monitor::automatic,
                                    {nullptr, input_monitor::selected, nullptr, nullptr})) return false;
    return true;
}

/// @brief Check whether Shift exposes monitor controls.
/// @return True when Shift exposes monitor controls.
bool sdk_input_monitor_shift_visible() {
    return extensions_monitor_available() && byte(kSelectedTrack) == 12 &&
        word(0x0801eae4) == 0 && shift_held();
}
/// @brief Read the active monitoring option.
/// @return Value of `input_monitor::automatic` on completion.
u32 sdk_input_monitor_choice() { return input_monitor::automatic; }
/// @brief Offer a knob turn to the input overlay before the stock page.
/// @param encoder Physical control position before parameter remapping.
/// @param event Incoming event borrowed until return.
/// @return Whether the gesture was handled by this path.
bool sdk_input_monitor_turn(u32 encoder, const i32* event) {
    if (encoder >= 8 || encoder % 4 || !sdk_input_monitor_shift_visible()) return false;
    if (event) {
        const i32 delta = event[0];
        if (delta) input_monitor::selected(nullptr, delta > 0 ? 1u : 0u);
    }
    return true;
}

namespace opxy { namespace platform {
extensions::InputMonitor extension_input_monitor() {
    using namespace input_monitor;
    const bool active = stock<u32()>(OPXY_STOCK(8d4db490))() != 0;
    bool available = automatic && word(kMonitorProject) && !word(kMonitorProject + 4) && byte(kMonitorInputEnabled) &&
        !byte(kMonitorRecorder) && !byte(kMonitorRecorder + 1);
    if (available) {
        const u32 source = stock<u32(u32,u32,u32)>(OPXY_STOCK(8d5ac910))(kGuiParameters, 12, 0);
        available = ((source >> 8) * 5u >> 23) == 0 && !stock<u32(u32)>(OPXY_STOCK(8d4dc450))(0);
    }
    return {active, owned && active, available};
}
bool extension_monitor_input(bool enabled) {
    using namespace input_monitor;
    if (release_pending) { publish(released); release_pending = false; }
    const extensions::InputMonitor input = extension_input_monitor();
    const extensions::Time now = extension_motion().time;
    if (owned && (!input.active || !input.available || project != word(kMonitorProject))) {
        release();
        blocked = true;
    }
    if (!enabled) {
        blocked = false;
        if (!owned) return true;
        if (!releasing) { releasing = true; release_at = now + release_us; }
        publish(marker(false));
        if (now >= release_at) release();
        return true;
    }
    if (blocked || !input.available) return false;
    if (owned) { releasing = false; publish(marker(true)); return true; }
    if (input.active) { blocked = true; return false; }
    project = word(kMonitorProject);
    epoch = (epoch + 1) & 31u;
    publish(marker(true));
    stock<void(u32)>(OPXY_STOCK(8d4db4a4))(1);
    owned = true;
    const auto* text = extensions_monitor_text();
    if (text && text->active) status(text->active);
    return true;
}
}}
