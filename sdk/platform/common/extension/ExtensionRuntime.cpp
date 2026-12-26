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
const u32 min_notify_milliseconds = 250, ///< Minimum timed notification duration in ms.
    max_notify_milliseconds = 5000;     ///< Maximum timed notification duration in ms.

// The actions one callback may take, and what it has done with them: one stock
// undo transaction and at most one notification per callback. `deciding` is set
// only for the call a withholding claim's owner gets before stock; `withheld` is
// its answer.
#ifdef OPXY_PLAIN_EXTENSIONS
struct Transaction { u32 granted; bool attempted, notified, deciding, withheld; };
Transaction transaction;
#else
/// Edits collected for one stock undo transaction.
struct Transaction {
    u32 granted; /**< Permissions assigned to this extension. */
    bool attempted, /**< Tracks whether attempted applies during permission-checked extension events. */
        notified; /**< Tracks whether notified applies during permission-checked extension events. */
    ActionScope scope; /**< Limits of the current extension callback. */
    bool deciding, /**< True in the before-stock call for a withholding claim. */
        withheld; /**< Whether the owner called Actions::withhold. */
};
/// Pending changes accumulated for this callback.
Transaction transaction;
/// Tracks whether monitor requested applies during permission-checked extension events.
bool monitor_requested;
#endif
// Keys whose withheld press is still owned, until its release: one for every
// key a claim may name (ready() refuses a key above 255).
/// Key code limit for `withheld_keys`.
const u32 claim_key_limit = 256;
/// Keys whose withheld press is still owned until release.
bool withheld_keys[claim_key_limit];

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
        !known.claim_keys || !known.claim_chords || !known.claim_conditions || !known.action_claims) return false;
    for (u32 c = 0; c < known.claim_count; ++c)
        if (known.claim_keys[c] >= claim_key_limit || known.claim_conditions[c].page_count > pages_per_claim ||
            // A chord claim has no conditions and never withholds: the router owns its keys.
            (known.claim_chords[c] && (known.claim_conditions[c].page_count ||
             known.claim_conditions[c].shift != ClaimHold::any || known.claim_conditions[c].record != ClaimHold::any ||
             known.claim_conditions[c].withholds)) ||
            (known.claim_chords[c] &&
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

/// @brief Whether a claim's page and modifier conditions hold as the key arrived.
/// @param claim Claim condition from the registry.
/// @param state Live controller state at key dispatch.
/// @return True when every condition matches.
bool holds(const ClaimCondition& claim, const ClaimState& state) {
    if (claim.page_count) {
        bool on = false;
        for (u32 i = 0; i < claim.page_count && i < pages_per_claim; ++i) on = on || claim.pages[i] == state.page;
        if (!on) return false;
    }
    if (claim.shift == ClaimHold::held && !state.shift_held) return false;
    if (claim.shift == ClaimHold::released && state.shift_held) return false;
    if (claim.record == ClaimHold::held && !state.record_held) return false;
    if (claim.record == ClaimHold::released && state.record_held) return false;
    return true;
}

/// @brief Whether claim `c` fires for this control.
/// @param c Claim index in the registry.
/// @param control Dispatched control event.
/// @param state Live controller state at key dispatch.
/// @return True when the key, modifier, and conditions match.
bool fires(u32 c, const extensions::Control& control, const ClaimState& state) {
    const auto chords = registry->claim_chords[c];
    if (chords) return control.key < 56 && control.modifier == registry->claim_keys[c] &&
                       (chords & (1ull << control.key));
    return control.modifier == extensions::keys::none && registry->claim_keys[c] == control.key &&
           holds(registry->claim_conditions[c], state);
}

/// @brief The entry's claims that fire for this control.
/// @param entry Extension entry to test.
/// @param control Dispatched control event.
/// @param state Live controller state at key dispatch.
/// @param withholding When true, keep only withholding claims.
/// @return Bitmask of matching claims.
u32 fired(const ExtensionEntry& entry, const extensions::Control& control, const ClaimState& state,
          bool withholding) {
    u32 result = 0;
    for (u32 c = 0; c < registry->claim_count; ++c)
        if ((entry.claims & (1u << c)) && (!withholding || registry->claim_conditions[c].withholds) &&
            fires(c, control, state)) result |= 1u << c;
    return result;
}

/// @brief The claimed-control actions a set of fired claims grants their holder.
/// @param entry Extension entry to test.
/// @param claims Bitmask of fired claims.
/// @return Bitmask of granted actions.
u32 grants(const ExtensionEntry& entry, u32 claims) {
    u32 result = 0;
    for (u32 a = 0; claims && a < registry->action_count; ++a) {
#ifndef OPXY_PLAIN_EXTENSIONS
        if (scope(*registry, a) != ActionScope::claimed_control) continue;
#endif
        const u32 needs = registry->action_claims[a] ? registry->action_claims[a] : entry.claims;
        if ((entry.actions & (1u << a)) && (claims & needs)) result |= 1u << a;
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
/// @brief IEEE binary32 bits of `milliseconds` / 1000 seconds without soft-float or divide.
/// @param milliseconds Duration in milliseconds.
/// @return Encoded IEEE binary32 bit pattern.
u32 seconds_bits(u32 milliseconds) {
    const u32 scaled = milliseconds * 8389u;
    u32 top = 0;
    while (scaled >> (top + 1)) ++top;
    const u32 mantissa = top >= 23 ? scaled >> (top - 23) : scaled << (23 - top);
    return ((127 + top - 23) << 23) | (mantissa & 0x7fffffu);
}
/// @brief Show a notification popup for permission-checked extension events.
/// @param text Character input for this operation.
/// @param bits IEEE binary32 display time in seconds.
void show(const char* text, u32 bits) {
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
    extension_notify(notification, bits);
}
/// @brief Show a notification for the default 0.5 s duration.
/// @param text Null-terminated message text.
void notify(const char* text) { show(text, 0x3f000000u); }  // 0.5 s
/// @brief Show a notification for a clamped duration in milliseconds.
/// @param text Null-terminated message text.
/// @param milliseconds Requested display duration in milliseconds.
void notify_for(const char* text, u32 milliseconds) {
    show(text, seconds_bits(milliseconds < min_notify_milliseconds ? min_notify_milliseconds
                            : milliseconds > max_notify_milliseconds ? max_notify_milliseconds : milliseconds));
}
/// @brief Withhold the current press from stock during a before-stock call.
void withhold() {
    if (transaction.deciding) transaction.withheld = true;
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
const extensions::Actions actions = {insert_notes, notify, replace_notes, checkpoint, withhold, notify_for};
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
    current.page = extension_page();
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
/// @param state Claim state captured when the key arrived.
void extensions_queued_control(const extensions::Control& control, const ClaimState& state) {
    if (dispatching) return;
    extensions_sync();
    if (!entries) return;
    dispatching = true;
    for (u32 i = 0; i < entry_count; ++i) {
        // Actions are granted while a claim fires and stock accepted the key.
        const u32 claims = control.accepted ? fired(entries[i], control, state, false) : 0;
#ifdef OPXY_PLAIN_EXTENSIONS
        transaction = {grants(entries[i], claims), false, false, false, false};
#else
        transaction = {grants(entries[i], claims), false, false, ActionScope::claimed_control, false, false};
#endif
        if (entries[i].hooks->queued_control) entries[i].hooks->queued_control(current, control, actions);
        transaction = {};
    }
    dispatching = false;
}
/// @brief Decide whether a key press or release should be withheld from stock.
/// @param control Dispatched control event.
/// @param state Live controller state at key dispatch.
/// @param enabled False when the withholding path is bypassed; still clears held releases.
/// @return True if the event is withheld from stock.
bool extensions_key_withheld(const extensions::Control& control, const ClaimState& state, bool enabled) {
    if (dispatching || control.key >= claim_key_limit) return false;
    if (!control.pressed) {
        // A release ends ownership, whether or not stock would take it.
        const bool paired = withheld_keys[control.key];
        withheld_keys[control.key] = false;
        return paired && enabled;
    }
    // A press of a key whose withheld press is still held (a key repeat, or a
    // second key-down without a release) stays withheld: only a release ends
    // ownership, so a repeat can never answer the owner's question.
    if (withheld_keys[control.key]) return true;
    if (!enabled) return false;
    extensions_sync();
    if (!entries) return false;
    bool withheld = false;
    dispatching = true;
    for (u32 i = 0; i < entry_count; ++i) {
        const u32 claims = fired(entries[i], control, state, true);
        if (!claims || !entries[i].hooks->queued_control) continue;
        // Only events stock would take are asked: input is enabled.
        extensions::Control asked = control;
        asked.accepted = true;
        asked.before_stock = true;
        transaction = {};  // zero: no actions taken, scope claimed_control
        transaction.granted = grants(entries[i], claims);
        transaction.deciding = true;
        entries[i].hooks->queued_control(current, asked, actions);
        withheld = withheld || transaction.withheld;
        transaction = {};
    }
    dispatching = false;
    withheld_keys[control.key] = withheld;
    return withheld;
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
        transaction = {granted, false, false, ActionScope::motion, false, false};
        if (entries[i].motion_hooks && entries[i].motion_hooks->motion)
            entries[i].motion_hooks->motion(motion, monitor, motion_actions);
        transaction = {0, false, false, ActionScope::claimed_control, false, false};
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
}}
