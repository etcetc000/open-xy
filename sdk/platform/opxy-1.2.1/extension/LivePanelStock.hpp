/// @file
/// @brief Included once in the generated extension collection when a panel is selected.
#pragma once
#include <opxy/extension/LivePanel.hpp>

#include "../../common/extension/ExtensionRuntime.hpp"
#include "../project/ProjectCompanion.hpp"
#include "../runtime/Stock.hpp"
#include "../synth/SynthControls.hpp"

/// @brief Get the descriptor from the selected input adapter.
/// @return The immutable panel, or null if this selection omits live input.
extern "C" const opxy::live_input::Panel* sdkLivePanel() __asm__("sdk_live_panel");

namespace opxy::platform::live_panel {
/// @brief Read the top controller without retaining the stock object.
/// @return Current controller type, or zero if there is no controller.
inline u32 controller()
{
    const auto* top = stock<const u32*()>(OPXY_STOCK(8c0944b0))();
    return top ? *top : 0;
}

/// @brief Check ownership at the time of the gesture, even between two GUI updates.
/// @param track Zero-based instrument track.
/// @return True only on the registered machine's first page with no step held.
inline bool owns(u32 track)
{
    const char* id = sdkLivePanel()->machine;
    if (!id || !*id || track >= 8 || track != byte(kSelectedTrack) ||
        controller() != OPXY_STOCK(8400dff8) || word(0x080238bc) ||
        stock<u32()>(OPXY_STOCK(8d5b7e34))()) {
        return false;
    }
    const u32 engine = track_engine(track);
    for (auto* row = sdk_companion_machines; row->id; ++row) {
        if (row->effect || reinterpret_cast<Address>(row->number) != engine) {
            continue;
        }
        u32 i = 0;
        while (row->id[i] && row->id[i] == id[i]) {
            ++i;
        }
        return !row->id[i] && !id[i];
    }
    return false;
}

/// @brief Offer an unshifted physical turn before parameter remapping.
/// @param track Zero-based instrument track.
/// @param index Physical encoder index.
/// @param event Stock turn data borrowed for this call.
/// @return True if the panel consumed this gesture.
inline bool turn(u32 track, u32 index, const i32* event)
{
    const auto callback = sdkLivePanel()->turn;
    if (!callback || !event || !event[0] || index >= 4 || !owns(track) || shift_held()) {
        return false;
    }
    const auto raw = static_cast<u32>(event[1]);
    const u32 count = event[1] < 0 ? 0u - raw : raw;
    const i32 steps = static_cast<i32>(count > 8 ? 8 : count ? count : 1);
    return callback(track, index, event[0] < 0 ? -steps : steps);
}

/// @brief Dispatch a GUI update independently of direct parameter publications.
/// @param notify True when the extension declared the notification action.
inline void update(bool notify)
{
    // A motion-only selection still links the full controller collection.
    if (!sdkLivePanel()) {
        sdk_panel_turn = nullptr;
        return;
    }
    sdk_panel_turn = turn;
    const u32 track = byte(kSelectedTrack);
    const bool shift = shift_held();
    const bool input = track == 12 && !shift && controller() == 0x0803fb6c && !word(0x0801eae4);
    const bool companion = owns(track);
    u32 held = 0;
    if (input || companion) {
        for (u32 i = 0; i < 4; ++i) {
            if (encoder_held(i)) {
                held |= 1u << i;
            }
        }
    }
    u32 time[2]{};
    stock<void(u32*)>(OPXY_STOCK(8d5be3a0))(time);
    const Transport transport{project_bpm_x10(), word(kTicks96),
                              byte(kPlaying) || byte(kPlaying + 1)};
    sdkLivePanel()->tick({time[0] / 1000u + time[1] * 4294967u, word(OPXY_STOCK(840a0538)),
                          transport, track, held, shift, companion, input,
                          notify ? extension_notify : nullptr});
}
} // namespace opxy::platform::live_panel
