/// @file
/// @brief Built-in Player editing. No extra fields in loader or machine registration records.
#pragma once

#include <opxy/extension/PlayerEditor.hpp>
#include <opxy/hardware/Facts.hpp>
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
const Registration* registration();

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

/// @brief Validate a candidate before passing its fields to stock insertion.
/// @param n Note provided by the editor.
/// @param loop Selected pattern duration in ticks.
/// @return True when the note fits the stock storage and playback domain.
constexpr bool validNote(const api::Event& n, u32 loop)
{
    return loop && loop <= 64 * 480 && n.position >= -240 && n.position < static_cast<i32>(loop) &&
           n.length && n.length <= loop && n.pitch < 128 && n.velocity && n.velocity < 128 &&
           !(n.flags & 2);
}
/// @brief Enforce the boundary between note replacement and a player swap.
/// @param old Snapshot confirmed against the live pattern.
/// @param next Proposed replacement.
/// @param kind Requested category of fields.
/// @return False for a malformed or out-of-scope request.
inline bool validChange(const api::Pattern& old, const api::Pattern& next, api::Change kind)
{
    if (!next.player.supported() || old.loop != next.loop || old.scale != next.scale) {
        return false;
    }
    if (kind == api::Change::Settings) {
        return !next.player.missingShift && old.length == next.length &&
               old.quantize == next.quantize && old.glide == next.glide &&
               old.phrase == next.phrase;
    }
    if (kind != api::Change::Notes && kind != api::Change::Restore) {
        return false;
    }
    auto p = next.player;
    p.enabled = old.player.enabled;
    return p == old.player && next.length && next.length <= 480 && next.quantize <= 255 &&
           old.glide.available == next.glide.available && old.glide.engine == next.glide.engine &&
           (!next.glide.available || next.glide.value <= 0x7fffffffu) &&
           next.phrase.count <= api::kCapacity;
}

/// Own the original four stock words. An extension can request replay but cannot synthesize input.
struct DeferredPress {
    u32 down[4];  ///< First admitted Player press.
    bool pending; ///< True until released or paired with another key.

    /// @brief Restrict consumption to the Player and module keys. Replay only a stored edge.
    /// @param route Requested handling of this event.
    /// @param event Four queued words borrowed from stock.
    /// @param admit True on a permitted, unmodified Player press.
    /// @param forward Original stock dispatcher.
    /// @return True when routing is complete.
    template <class Forward>
    bool dispatch(api::Route route, const u32* event, bool admit, Forward forward)
    {
        const bool player = event[0] == static_cast<u32>(hardware::Key::Player);
        if (pending && route == api::Route::Replay) {
            pending = false;
            forward(down);
            if (player && !event[1]) {
                forward(event);
                return true;
            }
            return false;
        }
        if (player && !event[1]) {
            pending = false;
        }
        if (route != api::Route::Take) {
            return false;
        }
        if (!player) {
            return event[0] - static_cast<u32>(hardware::Key::M1) < 4;
        }
        if (event[1] && !pending && admit) {
            pending = true;
            for (u32 i = 0; i < 4; ++i) {
                down[i] = event[i];
            }
        }
        return true;
    }
};

/// @brief Draw the last complete controller view once after all compositor layers.
void drawStrip() __asm__("sdk_player_editor_frame");
} // namespace sequence
namespace player_edit {
using extensions::player_editor::Receive;
using extensions::player_editor::Status;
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
