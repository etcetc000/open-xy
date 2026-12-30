/// @file
/// @brief Built-in Player editing. No extra fields in loader or machine registration records.
#pragma once

#include <opxy/extension/PlayerEditor.hpp>
#include <opxy/player.hpp>

#include "ExtensionRecord.hpp"

namespace opxy::platform {
struct Player;
namespace sequence {
namespace api = extensions::player_editor;

/// Private registration for the unique built-in owner. Other records retain their original size.
struct Registration {
    ExtensionRecord record; ///< First member returned through the existing extension accessor.
    const api::Controls* controls{}; ///< Immutable bindings supplied by this owner.
};
static_assert(__builtin_offsetof(Registration, record) == 0);

/// @brief Query the owner's built-in registration on the controller.
/// @return Null when a kit has omitted the owner.
const api::Controls* controls();

/// Per-player facts generated with the collection. Never infer these from a player name.
struct Policy {
    bool renderable;     ///< Ordinary tones and self-contained state.
    bool patternShift;   ///< Shift controls are part of the stored eight words.
    bool instrumentOnly; ///< Extra state banks are unavailable on aux tracks.
};

/// @brief Find a statically linked player's capabilities by registration identity.
/// @param player Borrowed registry row. Loaded players have no such row.
/// @return Static policy, or null for unrecognized registrations.
const Policy* policy(const Player* player);

/// @brief Draw the last complete controller view once after all compositor layers.
void drawStrip() __asm__("sdk_player_editor_frame");
} // namespace sequence
namespace player_edit {
/// @brief Divert only the current private object's plans on the controller.
/// @param object Player instance supplied by the engine.
/// @param key MIDI root owning the plan.
/// @param plan Borrowed plan for this step.
/// @param update True for a modification of an active root.
/// @param add Append to the root instead of replacing it.
/// @return False to continue ordinary playback.
bool dryPlan(void* object, u32 key, const player::Plan& plan, bool update,
             bool add) __asm__("sdk_player_editor_plan");
} // namespace player_edit
} // namespace opxy::platform
