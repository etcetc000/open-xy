/// @file

#include "ExtensionRuntime.hpp"

namespace opxy { namespace platform {
namespace {
/// Selection observed by this update.
extensions::Context current;
/// Contiguous items in registration order.
const ExtensionEntry* entries;
/// Reference to registry used by permission-checked extension events.
const ExtensionRegistry* registry;
/// Valid prefix of the adjacent registration table.
u32 entry_count;
bool initialized, /**< Tracks whether initialized applies during permission-checked extension events. */
    dispatching; /**< Tracks whether dispatching applies during permission-checked extension events. */
/// Fixed storage for notification in permission-checked extension events.
char notification[32];

// The actions one callback may take, and what it has done with them: one stock
// undo transaction and at most one notification per callback.
#ifdef OPXY_PLAIN_EXTENSIONS
struct Transaction { u32 granted; bool attempted, notified; };
Transaction transaction;
#else
/// Edits collected for one stock undo transaction.
struct Transaction {
    u32 granted; /**< Permissions assigned to this extension. */
    bool attempted, /**< Tracks whether attempted applies during permission-checked extension events. */
        notified; /**< Tracks whether notified applies during permission-checked extension events. */
    ActionScope scope; /**< Limits of the current extension callback. */
};
/// Pending changes accumulated for this callback.
Transaction transaction;
/// Tracks whether monitor requested applies during permission-checked extension events.
bool monitor_requested;
#endif

/// @brief Check the same text condition for permission-checked extension events.
/// @param a,b Character range supplied by the caller.
/// @return Whether the same text check succeeded.
bool same_text(const char* a, const char* b) {
    if (!a || !b) return false;
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}
/// @brief Resolve bits for permission-checked extension events.
/// @param count Number of valid elements.
/// @return The encoded result `count >= 32 ? ~0u : (1u << count) - 1`.
u32 bits(u32 count) { return count >= 32 ? ~0u : (1u << count) - 1; }
#ifdef OPXY_PLAIN_EXTENSIONS

// The collection must agree with the registry, whatever the build checked:
// claims exclusive and known, every action backed by a claim its holder owns.
#else
/// @brief Limits of the current extension callback.
/// @param table Read-only extension registry borrowed for this call.
/// @param action Operation requested by the active extension.
/// @return Computed action scope for this operation.
ActionScope scope(const ExtensionRegistry& table, u32 action) {
    return table.action_scopes ? table.action_scopes[action] : ActionScope::claimed_control;
}

// The collection must agree with the registry, whatever the build checked:
// Claims are exclusive and known; actions need their claimed key or event scope.
#endif
/// @brief The producer has completed its update.
/// @return False if `scope(known, a) != ActionScope::claimed_control` or a subsequent check fails.
bool ready() {
    if (initialized) return entries != nullptr;
    initialized = true;
    u32 count = 0;
    const ExtensionEntry* list = extension_collection(count);
    const ExtensionRegistry& known = extension_registry();
    if (!list || count > 16 || known.claim_count > 32 || known.action_count > 32 ||
        !known.claim_keys || !known.claim_chords || !known.action_claims) return false;
    for (u32 c = 0; c < known.claim_count; ++c)
        if (known.claim_keys[c] >= 256 || (known.claim_chords[c] &&
            (known.claim_keys[c] >= 56 || (known.claim_keys[c] >= 26 && known.claim_keys[c] < 50) ||
             known.claim_chords[c] >> 56 || (known.claim_chords[c] & (((1ull << 24) - 1) << 26)) ||
             (known.claim_chords[c] & (1ull << known.claim_keys[c]))))) return false;
#ifdef OPXY_PLAIN_EXTENSIONS
    u32 claimed = 0;
#else
    u32 claimed = 0, monitor_owners = 0;
#endif
    bool checkpoint_owner = false;
    for (u32 i = 0; i < count; ++i) {
        const ExtensionEntry& entry = list[i];
        if (!entry.id || !*entry.id || !entry.hooks || (entry.claims & claimed) ||
            (entry.claims & ~bits(known.claim_count)) || (entry.actions & ~bits(known.action_count)) ||
            (entry.claims && !entry.hooks->queued_control)) return false;
        for (u32 a = 0; a < known.action_count; ++a) {
            if (!(entry.actions & (1u << a))) continue;
#ifndef OPXY_PLAIN_EXTENSIONS
            if (scope(known, a) == ActionScope::motion) {
                if (!entry.motion_hooks || !entry.motion_hooks->motion || known.action_claims[a]) return false;
                continue;
            }
            if (scope(known, a) != ActionScope::claimed_control) return false;
#endif
            const u32 needs = known.action_claims[a] ? known.action_claims[a] : bits(known.claim_count);
            if (!(entry.claims & needs)) return false;
        }
#ifndef OPXY_PLAIN_EXTENSIONS
        if (entry.actions & action_monitor_input) ++monitor_owners;
        if (monitor_owners > 1) return false;
#endif
        if (entry.actions & action_checkpoint) {
            if (checkpoint_owner) return false;
            checkpoint_owner = true;
        }
        claimed |= entry.claims;
        for (u32 j = 0; j < i; ++j)
            if (same_text(entry.id, list[j].id)) return false;
    }
    entries = list;
    registry = &known;
    entry_count = count;
    return true;
}

// Actions granted while a claimed key fires and stock accepted it.
/// @brief Permissions assigned to this extension.
/// @param entry Read-only extension entry borrowed for this call.
/// @param control Read-only control borrowed for this call.
/// @return Granted with an explicit zero fallback.
u32 granted(const ExtensionEntry& entry, const extensions::Control& control) {
    if (!control.accepted) return 0;
    u32 fired = 0;
    for (u32 c = 0; c < registry->claim_count; ++c)
        if (entry.claims & (1u << c)) {
            const auto chords = registry->claim_chords[c];
            if ((!chords && control.modifier == extensions::keys::none && registry->claim_keys[c] == control.key) ||
                (chords && control.key < 56 && control.modifier == registry->claim_keys[c] &&
                 (chords & (1ull << control.key)))) fired |= 1u << c;
        }
    u32 result = 0;
    for (u32 a = 0; fired && a < registry->action_count; ++a) {
#ifndef OPXY_PLAIN_EXTENSIONS
        if (scope(*registry, a) != ActionScope::claimed_control) continue;
#endif
        const u32 needs = registry->action_claims[a] ? registry->action_claims[a] : entry.claims;
        if ((entry.actions & (1u << a)) && (fired & needs)) result |= 1u << a;
    }
    return result;
}

/// @brief The caller's context must still be current: a stale one means the project, pattern or selection
///     moved on since the event it acts on.
/// @param expected Read-only context borrowed for this call.
/// @param track Zero-based stock track index.
/// @param notes Read-only recorded note borrowed for this call.
/// @param count Number of valid elements.
/// @param replace Enable the replace path for this call.
/// @return Write notes with an explicit zero fallback.
u32 write_notes(const extensions::Context& expected, u32 track, const RecordedNote* notes, u32 count,
                bool replace) {
#ifdef OPXY_PLAIN_EXTENSIONS
    if (!(transaction.granted & action_edit_notes) || transaction.attempted || !notes || !count ||
#else
    if (transaction.scope != ActionScope::claimed_control || !(transaction.granted & action_edit_notes) ||
        transaction.attempted || !notes || !count ||
#endif
        count > 120 || track >= 8) return 0;
    bool playing = false;
    const RecordingContext now = extension_context(playing);
    if (!(now == expected.recording) || playing != expected.playing ||
        !(now == current.recording) || playing != current.playing) return 0;
    const TrackPattern target = extension_pattern(track);
    if (!target.editable || !target.length || target.length >= (1u << 23)) return 0;
    for (u32 i = 0; i < count; ++i)
        if (notes[i].pitch > 127 || !notes[i].velocity || notes[i].velocity > 127 ||
            notes[i].position < -240 || notes[i].position >= static_cast<i32>(target.length) ||
            notes[i].length > target.length) return 0;
    transaction.attempted = true; // One undo transaction per callback, including failures.
    return extension_write(track, notes, count, replace);
}
/// @brief Notify the current record for permission-checked extension events.
/// @param text Character input for this operation.
void notify(const char* text) {
#ifdef OPXY_PLAIN_EXTENSIONS
    if (!(transaction.granted & action_notify) || transaction.notified || !text) return;
#else
    if (transaction.scope != ActionScope::claimed_control || !(transaction.granted & action_notify) ||
        transaction.notified || !text) return;
#endif
    u32 length = 0;
    while (length < 32 && text[length]) ++length;
    if (!length || length == 32) return;
    for (u32 i = 0; i <= length; ++i) notification[i] = text[i];
    transaction.notified = true;
    extension_notify(notification);
}
/// @brief Insert notes during permission-checked extension events.
/// @param expected Read-only context borrowed for this call.
/// @param track Zero-based stock track index.
/// @param notes Read-only recorded note borrowed for this call.
/// @param count Number of valid elements.
/// @return Insert notes in the representation used by permission-checked extension events.
u32 insert_notes(const extensions::Context& expected, u32 track, const RecordedNote* notes, u32 count) {
    return write_notes(expected, track, notes, count, false);
}
/// @brief Replace notes during permission-checked extension events.
/// @param expected Read-only context borrowed for this call.
/// @param track Zero-based stock track index.
/// @param notes Read-only recorded note borrowed for this call.
/// @param count Number of valid elements.
/// @return Replace notes in the representation used by permission-checked extension events.
u32 replace_notes(const extensions::Context& expected, u32 track, const RecordedNote* notes, u32 count) {
    return write_notes(expected, track, notes, count, true);
}
/// @brief Resolve checkpoint for permission-checked extension events.
/// @param expected Read-only context borrowed for this call.
/// @param command Request to deliver to the receiving handler.
/// @return Computed checkpoint result for this operation.
extensions::CheckpointResult checkpoint(const extensions::Context& expected, extensions::CheckpointCommand command) {
    using extensions::CheckpointResult;
    if (!(transaction.granted & action_checkpoint) || transaction.attempted) return CheckpointResult::unavailable;
    bool playing = false;
    const RecordingContext now = extension_context(playing);
    if (!(now == expected.recording) || playing != expected.playing ||
        !(now == current.recording) || playing != current.playing) return CheckpointResult::changed;
    transaction.attempted = true;
    const auto& backend = extension_checkpoint_backend();
    return backend.command ? backend.command(command) : CheckpointResult::unavailable;
}
/// Operations granted by the firmware profile.
const extensions::Actions actions = {insert_notes, notify, replace_notes, checkpoint};
#ifdef OPXY_PLAIN_EXTENSIONS
}
#else
/// @brief Check the monitor input condition for permission-checked extension events.
/// @param enabled Whether this feature participates in the update.
/// @return Whether the monitor input check succeeded.
bool monitor_input(bool enabled) {
    if (!dispatching || transaction.scope != ActionScope::motion ||
        !(transaction.granted & action_monitor_input) || transaction.attempted) return false;
    transaction.attempted = true;
    monitor_requested = true;
    return extension_monitor_input(enabled);
}
/// Actions available during motion processing.
const extensions::MotionActions motion_actions = {monitor_input};
}

/// @brief Resolve monitor owner for permission-checked extension events.
/// @return Borrowed pointer, null if no matching record is available.
static const ExtensionEntry* monitor_owner() {
    if (!ready()) return nullptr;
    for (u32 i = 0; i < entry_count; ++i)
        if (entries[i].actions & action_monitor_input) return &entries[i];
    return nullptr;
}

/// @brief Resolve extensions monitor owner for permission-checked extension events.
/// @return Borrowed pointer, null if no matching record is available.
const char* extensions_monitor_owner() {
    const auto* owner = monitor_owner();
    return owner ? owner->id : nullptr;
}

/// @brief Resolve extensions monitor text for permission-checked extension events.
/// @return Borrowed pointer, null if no matching record is available.
const extensions::InputMonitorText* extensions_monitor_text() {
    const auto* owner = monitor_owner();
    return owner && owner->motion_hooks ? owner->motion_hooks->monitor_text : nullptr;
}

/// @brief Check the extensions monitor available condition for permission-checked extension events.
/// @return True when `monitor_owner() != nullptr`.
bool extensions_monitor_available() { return monitor_owner() != nullptr; }
#endif

/// @brief Handle extensions sync during permission-checked extension events.
void extensions_sync() {
    if (dispatching || !ready()) return;
    if (extension_checkpoint_backend().sync) extension_checkpoint_backend().sync();
    current.recording = extension_context(current.playing);
    dispatching = true;
    for (u32 i = 0; i < entry_count; ++i)
        if (entries[i].hooks->context) entries[i].hooks->context(current);
    dispatching = false;
}

/// @brief Check the extensions chord condition for permission-checked extension events.
/// @param modifier Key held during the gesture.
/// @param key Key associated with the event.
/// @return False if `dispatching || key >= 56 || !ready()` or a subsequent check fails.
bool extensions_chord(u32 modifier, u32 key) {
    if (dispatching || key >= 56 || !ready()) return false;
    for (u32 i = 0; i < entry_count; ++i)
        for (u32 c = 0; c < registry->claim_count; ++c)
            if ((entries[i].claims & (1u << c)) && registry->claim_keys[c] == modifier &&
                (registry->claim_chords[c] & (1ull << key))) return true;
    return false;
}
/// @brief Check the extensions modifier condition for permission-checked extension events.
/// @param key Key associated with the event.
/// @return False if `dispatching || !ready()` or a subsequent check fails.
bool extensions_modifier(u32 key) {
    if (dispatching || !ready()) return false;
    for (u32 i = 0; i < entry_count; ++i)
        for (u32 c = 0; c < registry->claim_count; ++c)
            if ((entries[i].claims & (1u << c)) && registry->claim_keys[c] == key && registry->claim_chords[c]) return true;
    return false;
}
/// @brief Handle extensions input activity during permission-checked extension events.
/// @param track Zero-based stock track index.
/// @param pitch Note or increment provided by the caller.
/// @param velocity Note attack intensity.
/// @param pressed Enable the pressed path for this call.
void extensions_input_activity(u32 track, u32 pitch, u32 velocity, bool pressed) {
    if (dispatching || !ready()) return;
    const extensions::InputActivity activity = {track, pitch, velocity, pressed};
    dispatching = true;
    for (u32 i = 0; i < entry_count; ++i) {
        if (entries[i].hooks->input_activity) entries[i].hooks->input_activity();
        if (entries[i].hooks->input_activity_details) entries[i].hooks->input_activity_details(activity);
    }
    dispatching = false;
}
/// @brief Handle extensions recordable note on during permission-checked extension events.
/// @param track Zero-based stock track index.
/// @param pitch Note or increment provided by the caller.
/// @param velocity Note attack intensity.
void extensions_recordable_note_on(u32 track, u32 pitch, u32 velocity) {
    if (dispatching) return;
    extensions_sync();
    if (!entries || track != current.recording.track || !current.recording.recordable ||
        !current.playing || pitch > 127 || velocity > 127) return;
    const i32 radius = extension_collision_radius(track);
    if (radius < 0) return;
    const extensions::LiveNote note = {track, pitch, velocity, extension_position(track),
                                       static_cast<u32>(radius)};
    dispatching = true;
    for (u32 i = 0; i < entry_count; ++i)
        if (entries[i].hooks->recordable_note_on) entries[i].hooks->recordable_note_on(current, note);
    dispatching = false;
}
/// @brief Handle extensions selected note off during permission-checked extension events.
/// @param track Zero-based stock track index.
/// @param pitch Note or increment provided by the caller.
void extensions_selected_note_off(u32 track, u32 pitch) {
    if (dispatching) return;
    extensions_sync();
    extensions_input_activity(track, pitch, 0, false);
    if (!entries || track != current.recording.track) return;
    const extensions::NoteOff note = {track, pitch};
    dispatching = true;
    for (u32 i = 0; i < entry_count; ++i)
        if (entries[i].hooks->selected_note_off) entries[i].hooks->selected_note_off(current, note);
    dispatching = false;
}
/// @brief Handle extensions recording tick during permission-checked extension events.
/// @param delta Signed change relative to the preceding update.
void extensions_recording_tick(u32 delta) {
    if (dispatching) return;
    extensions_sync();
    if (!entries || !current.recording.recordable || !current.playing) return;
    const bool discontinuity = delta > 0x007fffffu;
    const extensions::Tick tick = {discontinuity ? 0 : extension_scaled_delta(current.recording.track, delta),
                                   discontinuity};
    dispatching = true;
    for (u32 i = 0; i < entry_count; ++i)
        if (entries[i].hooks->recording_tick) entries[i].hooks->recording_tick(current, tick);
    dispatching = false;
}
/// @brief Handle extensions queued control during permission-checked extension events.
/// @param control Read-only control borrowed for this call.
void extensions_queued_control(const extensions::Control& control) {
    if (dispatching) return;
    extensions_sync();
    if (!entries) return;
    dispatching = true;
    for (u32 i = 0; i < entry_count; ++i) {
#ifdef OPXY_PLAIN_EXTENSIONS
        transaction = {granted(entries[i], control), false, false};
        if (entries[i].hooks->queued_control) entries[i].hooks->queued_control(current, control, actions);
        transaction = {0, false, false};
#else
        transaction = {granted(entries[i], control), false, false, ActionScope::claimed_control};
        if (entries[i].hooks->queued_control) entries[i].hooks->queued_control(current, control, actions);
        transaction = {0, false, false, ActionScope::claimed_control};
#endif
    }
    dispatching = false;
}
#ifndef OPXY_PLAIN_EXTENSIONS

/// @brief Handle extensions motion during permission-checked extension events.
void extensions_motion() {
    if (dispatching || !ready()) return;
    extensions_sync();
    bool subscribed = false;
    for (u32 i = 0; i < entry_count; ++i) subscribed |= entries[i].motion_hooks && entries[i].motion_hooks->motion;
    if (!subscribed) return;
    const extensions::Motion motion = extension_motion();
    const extensions::InputMonitor monitor = extension_input_monitor();
    monitor_requested = false;
    dispatching = true;
    for (u32 i = 0; i < entry_count; ++i) {
        u32 granted = 0;
        for (u32 a = 0; a < registry->action_count; ++a)
            if (scope(*registry, a) == ActionScope::motion) granted |= entries[i].actions & (1u << a);
        transaction = {granted, false, false, ActionScope::motion};
        if (entries[i].motion_hooks && entries[i].motion_hooks->motion)
            entries[i].motion_hooks->motion(motion, monitor, motion_actions);
        transaction = {0, false, false, ActionScope::claimed_control};
    }
    dispatching = false;
    // A request is a lease for one update; an omitted renewal releases it.
    if (!monitor_requested) extension_monitor_input(false);
}

#endif
/// @brief Handle extensions USB host ready during permission-checked extension events.
/// @param registry Read-only registry borrowed for this call.
void extensions_usb_host_ready(const usb::Registry& registry) {
    if (dispatching || !ready()) return;
    dispatching = true;
    for (u32 i = 0; i < entry_count; ++i)
        if (entries[i].hooks->usb_host_ready) entries[i].hooks->usb_host_ready(registry);
    dispatching = false;
}
/// @brief Handle extensions host message during permission-checked extension events.
/// @param message Read-only message borrowed for this call.
/// @param services Read-only services borrowed for this call.
void extensions_host_message(const extensions::HostMessage& message, const extensions::HostServices& services) {
    if (dispatching || !ready()) return;
    dispatching = true;
    for (u32 i = 0; i < entry_count; ++i)
        if (entries[i].hooks->host_message) entries[i].hooks->host_message(message, services);
    dispatching = false;
}
}}
