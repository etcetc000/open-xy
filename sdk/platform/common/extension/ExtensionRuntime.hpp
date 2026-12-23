/// @file

#pragma once
#include <opxy/extension.hpp>

namespace opxy { namespace platform {
using extensions::RecordingContext;
/// Local name for `extensions::Note` in permission-checked extension events.
using RecordedNote = extensions::Note;

/// Actions are one bit each in profiles/extensions.json registry order.
const u32 action_edit_notes = 1u << 0;
/// Request a notification on the GUI.
const u32 action_notify = 1u << 1;
#ifndef OPXY_PLAIN_EXTENSIONS
/// Request an input monitoring change.
const u32 action_monitor_input = 1u << 2;
/// Select the action scope policy for permission-checked extension events.
enum class ActionScope : u32 {
    claimed_control, /**< Select claimed control for permission-checked extension events. */
        motion /**< Select motion for permission-checked extension events. */
};
#endif
/// Request persistence of the current extension state.
const u32 action_checkpoint = 1u << 3;

/// Build-selected extension subscriptions and action permissions.
struct ExtensionEntry {
    /// Stable lookup key within the owning registry.
    const char* id;
    u32 claims, /**< Events routed to this extension. */
        actions; /**< Operations granted by the firmware profile. */  // Bits in registry order.
    /// Synchronous event callbacks supplied by the extension.
    const extensions::Hooks* hooks;
#ifndef OPXY_PLAIN_EXTENSIONS
    /// Reference to motion hooks used by permission-checked extension events.
    const extensions::MotionHooks* motion_hooks;
    /// @brief Build-selected extension subscriptions and action permissions.
    /// @param id Identifier used to resolve the registered entry.
    /// @param claims Events routed to this extension.
    /// @param actions Operations granted by the firmware profile.
    /// @param hooks Read-only hooks borrowed for this call.
    /// @param motion_hooks Read-only motion hooks borrowed for this call.
    constexpr ExtensionEntry(const char* id = nullptr, u32 claims = 0, u32 actions = 0,
                             const extensions::Hooks* hooks = nullptr,
                             const extensions::MotionHooks* motion_hooks = nullptr)
        : id(id), claims(claims), actions(actions), hooks(hooks), motion_hooks(motion_hooks) {}
#endif
};
/// When a claim fires, beside its key (claim_keys): on some stock pages, with Shift or Record
/// held or released; and whether its owner may keep a press from stock. A chord claim
/// (claim_chords) has no conditions.
enum class ClaimHold : u8 {
    any,      ///< Condition applies regardless of modifier state.
    held,     ///< Modifier must be held.
    released, ///< Modifier must be released.
};
/// Maximum stock pages attached to one claim condition.
const u32 pages_per_claim = 4;
/// Extra conditions checked when a claim fires.
struct ClaimCondition {
    u8 pages[pages_per_claim]; ///< Stock pages where this claim applies.
    u32 page_count;            ///< Active prefix of pages (0: any page).
    ClaimHold shift;           ///< Required Shift state.
    ClaimHold record;          ///< Required Record state.
    /// The owner is asked before stock sees a press of this claim's key (with its conditions
    /// met) and may keep it, and its release, from stock.
    bool withholds;
};
/// What a claim's conditions are checked against, as the key arrived.
struct ClaimState {
    u32 page;         ///< Selected stock page.
    bool shift_held,  ///< Whether Shift is held.
        record_held;  ///< Whether Record is held.
};
/// Build-selected extension subscriptions and action permissions.
struct ExtensionRegistry {
    /// Reference to claim keys used by permission-checked extension events.
    const u32* claim_keys;
    /// Valid prefix of the adjacent registration table.
    u32 claim_count;
    /// Reference to action claims used by permission-checked extension events.
    const u32* action_claims;
    /// Valid prefix of the adjacent registration table.
    u32 action_count;
    /// Nonempty chord masks make claim_keys[c] a deferred modifier.
    const __UINT64_TYPE__* claim_chords;
    /// Parallel conditions and withholding flags for each claim.
    const ClaimCondition* claim_conditions;
#ifndef OPXY_PLAIN_EXTENSIONS
    /// Reference to action scopes used by permission-checked extension events.
    const ActionScope* action_scopes;
    /// @brief Build-selected extension subscriptions and action permissions.
    /// @param keys Input identifiers in dispatch order.
    /// @param claims Events routed to this extension.
    /// @param required Borrowed required for this call.
    /// @param actions Operations granted by the firmware profile.
    /// @param chords Read-only uint64 type borrowed for this call.
    /// @param conditions Parallel claim condition table.
    /// @param scopes Read-only action scope borrowed for this call.
    constexpr ExtensionRegistry(const u32* keys, u32 claims, const u32* required, u32 actions,
                                const __UINT64_TYPE__* chords, const ClaimCondition* conditions,
                                const ActionScope* scopes = nullptr)
        : claim_keys(keys), claim_count(claims), action_claims(required), action_count(actions),
          claim_chords(chords), claim_conditions(conditions), action_scopes(scopes) {}
#endif
};
/// @brief Generated with the collection (tooling.extensions.generate_collection).
/// @param count Number of valid elements.
/// @return Pointer into the storage used for permission-checked extension events.
const ExtensionEntry* extension_collection(u32& count);
/// @brief Resolve extension registry for permission-checked extension events.
/// @return Reference into the active permission-checked extension events state.
const ExtensionRegistry& extension_registry();

// These entry points belong only to the version adapter.
void extensions_sync();
void extensions_input_activity(u32 track, u32 pitch, u32 velocity, bool pressed);
void extensions_recordable_note_on(u32 track, u32 pitch, u32 velocity);
void extensions_selected_note_off(u32 track, u32 pitch);
void extensions_recording_tick(u32 delta);
void extensions_queued_control(const extensions::Control& control, const ClaimState& state);
bool extensions_key_withheld(const extensions::Control& control, const ClaimState& state, bool enabled = true);
#ifndef OPXY_PLAIN_EXTENSIONS
void extensions_motion();
const char* extensions_monitor_owner();
const extensions::InputMonitorText* extensions_monitor_text();
bool extensions_monitor_available();
#endif
bool extensions_modifier(u32 key);
bool extensions_chord(u32 modifier, u32 key);

/// Profile-specific access to scene data used for checkpoint and undo.
struct CheckpointBackend {
    /// Dispatch sync through the registration for permission-checked extension events.
    void (*sync)();
    /// Dispatch command through the registration for permission-checked extension events.
    extensions::CheckpointResult (*command)(extensions::CheckpointCommand);
};
/// @brief Generated: no backend or storage is linked without a checkpoint subscriber.
/// @return Reference into the active permission-checked extension events state.
const CheckpointBackend& extension_checkpoint_backend();

// Once, while the stock USB host stack starts: every extension that takes the event
// adds its drivers to the registry.
void extensions_usb_host_ready(const usb::Registry& registry);
// The 1.2.1 adapter's USB host glue (opxy-1.2.1/usb_host.cpp): the stack's startup hook
// calls usb_host_start each time the host starts.
void usb_host_start();

/// An instrument track's pattern, as notes are written to it.
struct TrackPattern {
    u32 pattern, /**< Opaque stock identity. Do not retain across project changes. */
        length, /**< Extent of the active range. */
        scale; /**< Retained scale for permission-checked extension events. */
    bool editable; /**< Tracks whether editable applies during permission-checked extension events. */
};
TrackPattern extension_pattern(u32 track);
RecordingContext extension_context(bool& playing);
i32 extension_position(u32 track);
u32 extension_scaled_delta(u32 track, u32 delta);
i32 extension_collision_radius(u32 track);
bool extension_record_held();
u32 extension_write(u32 track, const RecordedNote* notes, u32 count, bool replace);
void extension_notify(const char* text, u32 seconds_bits = 0x3f000000u);
u32 extension_page();
#ifndef OPXY_PLAIN_EXTENSIONS
extensions::Motion extension_motion();
extensions::InputMonitor extension_input_monitor();
bool extension_monitor_input(bool enabled);
#endif
}}
