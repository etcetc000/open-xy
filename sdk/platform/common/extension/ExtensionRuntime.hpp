/// @file

#pragma once
#include "ExtensionRecord.hpp"

namespace opxy { namespace platform {
using extensions::RecordingContext;
/// Local name for `extensions::Note` in permission-checked extension events.
using RecordedNote = extensions::Note;

/// Actions are one bit each in profiles/extensions.json registry order.
const u32 action_edit_notes = 1u << 0;
/// Request a notification on the GUI.
const u32 action_notify = 1u << 1;
/// Request an input monitoring change.
const u32 action_monitor_input = 1u << 2;
#ifndef OPXY_PLAIN_EXTENSIONS
/// Select the action scope policy for permission-checked extension events.
enum class ActionScope : u32 {
    claimed_control, /**< Select claimed control for permission-checked extension events. */
        motion /**< Select motion for permission-checked extension events. */
};
#endif
/// Request persistence of the current extension state.
const u32 action_checkpoint = 1u << 3;
/// @brief Permission to change bar loops.
const u32 action_loop_bars = 1u << 4;
/// @brief Permission to start from a song tick.
const u32 action_play_from = 1u << 5;
// When a claim fires, beside its key (claim_keys): on some stock pages, with
// Shift, Record or BAR held or released; and whether its owner may keep a press
// from stock. A chord claim (claim_chords) has no conditions.
/// @brief Modifier requirement for a key claim.
enum class ClaimHold : u8 {
    any, ///< Either state.
    held, ///< Must be down.
    released, ///< Must be up.
};
/// @brief Maximum number of page alternatives.
const u32 pages_per_claim = 4;
/// @brief Conditions evaluated before stock dispatch.
struct ClaimCondition {
    /// @brief Accepted stock pages.
    u8 pages[pages_per_claim];
    /// @brief Number of page filters, zero for all pages.
    u32 page_count;  // 0: any page
    /// @brief Shift requirement.
    ClaimHold shift;
    /// @brief Record requirement.
    ClaimHold record;
    // The owner is asked before stock sees a press of this claim's key (with its
    // conditions met) and may keep it, and its release, from stock.
    /// @brief Whether the owner may suppress the stock key event.
    bool withholds;
    // BAR in stock's held-key list (the bar menu open).
    /// @brief BAR requirement.
    ClaimHold bar;
};
// What a claim's conditions are checked against, as the key arrived.
/// @brief Modifier and page snapshot before dispatch.
struct ClaimState {
    u32 page; ///< Selected page.
    bool shift_held; ///< Shift state.
    bool record_held; ///< Record state.
    bool bar_held; ///< BAR state.
};

/// Maximum number of installed COM pages.
const u32 kSettingPages = 4;
/// Maximum number of rows per page.
const u32 kSettingRows = 12;
/// Maximum number of choices per editable row.
const u32 kSettingValues = 8;
/// A choice row, or an informational row with one fixed value.
struct SettingRow {
    const char* label; ///< Text at the left of the menu.
    const char* const* values; ///< Values in saved order.
    u32 value_count; ///< Number of choices or one for an informational row.
    u32 initial; ///< Default index.
    const char* key; ///< Persistent name, null for informational rows.
};
/// One built-in extension's page.
struct ExtensionSettings {
    const char* title; ///< List entry and page heading.
    const SettingRow* rows; ///< Rows in display order.
    u32 row_count; ///< Valid prefix of rows.
};
/// Stock settings operations linked only for selected built-in pages.
struct SettingsBackend {
    void (*load)(); ///< Restore the registry before the first context update.
    bool (*key)(const u32*); ///< Handle the menu's navigation keys.
};
/// @brief Find a built-in settings page in display order.
/// @param page Zero-based menu index.
/// @param entry Receives its extension collection index.
/// @return Page definition or null at the end.
const ExtensionSettings* extensions_settings_page(u32 page, u32& entry);
/// @brief Queue a restored or edited row for the next context update.
/// @param entry Owning extension index.
/// @param row Menu row index.
/// @param value Chosen value index.
void extensions_setting(u32 entry, u32 row, u32 value);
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
    /// @brief Conditions in the same order as the claim keys.
    const ClaimCondition* claim_conditions;
#ifndef OPXY_PLAIN_EXTENSIONS
    /// Reference to action scopes used by permission-checked extension events.
    const ActionScope* action_scopes;
    /// @brief Build-selected extension subscriptions and action permissions.
    /// @param pages Optional COM pages, parallel to the built-in records.
    /// @param backend Optional service lookup for the selected collection.
    /// @param conditions Restrictions for each claim.
    /// @param keys Input identifiers in dispatch order.
    /// @param claims Events routed to this extension.
    /// @param required Borrowed required for this call.
    /// @param actions Operations granted by the firmware profile.
    /// @param chords Read-only uint64 type borrowed for this call.
    /// @param scopes Read-only action scope borrowed for this call.
    constexpr ExtensionRegistry(const u32* keys, u32 claims, const u32* required, u32 actions,
                                const __UINT64_TYPE__* chords, const ClaimCondition* conditions, const ActionScope* scopes = nullptr,
                                const ExtensionSettings* const* pages = nullptr, const SettingsBackend* (*backend)() = nullptr)
        : claim_keys(keys), claim_count(claims), action_claims(required), action_count(actions), claim_chords(chords), claim_conditions(conditions), action_scopes(scopes),
          settings(pages), settings_backend(backend) {}
#endif
    /// Generated alongside the built-in records, never indexed by a loaded row.
    const ExtensionSettings* const* settings = nullptr;
    /// Resolves to null when no page was selected in the browser builder.
    const SettingsBackend* (*settings_backend)() = nullptr;
};
/// @brief Generated with the collection (tooling.extensions.generate_collection).
/// @param count Number of valid elements.
/// @return The built-in extensions' records, in callback order.
const ExtensionRecord* const* extension_collection(u32& count);
/// @brief Resolve extension registry for permission-checked extension events.
/// @return Reference into the active permission-checked extension events state.
const ExtensionRegistry& extension_registry();

// These entry points belong only to the version adapter.
void extensions_sync();
void extensions_input_activity(u32 track, u32 pitch, u32 velocity, bool pressed);
void extensions_recordable_note_on(u32 track, u32 pitch, u32 velocity);
void extensions_selected_note_off(u32 track, u32 pitch);
void extensions_recording_tick(u32 delta);
void extensions_queued_control(const extensions::Control& control, const ClaimState& state = {});
// Before stock gets a key event: true when stock must not see it. A press that
// fires a withholding claim goes to that claim's owner first (queued_control
// with Control::before_stock; the owner answers with Actions::withhold). A
// withheld press stays owned until its release: a repeated press of the key
// before then is withheld without asking again, and the release is withheld
// too. The adapter then skips stock for the event and still reports it
// through extensions_queued_control (accepted false). `enabled`: stock would
// take the event (input enabled); a release clears ownership either way.
// Whether a claim that needs BAR held has an owner (the adapter then keeps the
// locked bar menu open for it).
bool extensions_bar_claimed();
bool extensions_key_withheld(const extensions::Control& control, const ClaimState& state, bool enabled = true);

#ifndef OPXY_PLAIN_EXTENSIONS
void extensions_motion();
const char* extensions_monitor_owner();
const extensions::InputMonitorText* extensions_monitor_text();
bool extensions_monitor_available();
const LiveInput* extensions_live_input();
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
u32 extension_page();  // the stock page selected now
// The bar-loop service (opxy-1.2.1/extension/ExtensionLoop.cpp), linked only for an
// extension declaring loop_bars or play_from. Without it, the context shows no
// tracks and loops and starts are refused.
/// @brief Optional bar transport operations selected at build time.
struct LoopBackend {
    /// @brief Read all tracks.
    void (*sequencer)(extensions::Sequencer&);
    /// @brief Apply the loop selection immediately.
    bool (*loop)(const extensions::BarLoop&);
    /// @brief Start at a song tick.
    bool (*play_from)(u32 song_tick);
    /// @brief Change loops and position after the current bar.
    bool (*loop_at_bar_end)(const extensions::BarLoop&, u32 song_tick, u32 track);
};
// Generated with the collection: the service's, or all null.
/// @brief Resolve the linked transport service.
/// @return Backend with null callbacks if absent.
const LoopBackend& extension_loop_backend();
// The service's own entry points (the backend's).
// The sequencer's tracks, and the bars they are held in (no_bar: none).
void extension_sequencer(extensions::Sequencer& sequencer);
bool extension_loop(const extensions::BarLoop& loop);
// Start playback with the song clock at a point of the scene.
bool extension_play_from(u32 song_tick);
// Playing: at the end of `track`'s playing bar, the loop and the start from
// `song_tick`; a later loop change, start or stop drops it.
/// @brief Queue a loop and playback change.
/// @param loop Target bar for each track.
/// @param song_tick Destination in scene ticks.
/// @param track Track whose bar end triggers the move.
/// @return Whether the change was queued.
bool extension_loop_at_bar_end(const extensions::BarLoop& loop, u32 song_tick, u32 track);
// The bar menu was built again (its texts are stock's again).
/// @brief Invalidate cached labels after the stock bar menu is rebuilt.
void extension_bar_menu_built();

#ifndef OPXY_PLAIN_EXTENSIONS
extensions::Motion extension_motion();
extensions::InputMonitor extension_input_monitor();
bool extension_monitor_input(bool enabled);
#endif
}}
