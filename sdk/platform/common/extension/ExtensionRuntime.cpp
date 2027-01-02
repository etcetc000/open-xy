/// @file

#include "ExtensionRuntime.hpp"

/// This processor's parts, from its active extensions (ExtensionRecord.hpp).
opxy::platform::ExtensionParts sdk_extension_parts;

namespace opxy { namespace platform {
namespace {
/// Selection observed by this update.
extensions::Context current;
/// An extension's place in callback order: held once it has a record, called while it is active.
struct Row {
    const ExtensionRecord* record; /**< Its record, or null. */
    bool active; /**< Its callbacks run. */
    const master_processor::Registration* master; /**< Its master processor, or null: none, or none that can run. */
};
/// The extension table (ExtensionRecord.hpp).
Row rows[extension_rows];
u32 row_count, /**< Rows up to the last one ever held. */
    active_count, /**< Rows whose callbacks run: with none, every event returns at once. */
    built_in; /**< Rows of the build's own collection. */
/// Null until ready() accepts the build's registry and collection.
const ExtensionRegistry* registry;
/// Sole active monitor for this boot. Audio must never search the extension table per block.
const ExtensionRecord* activeMonitor;
/// The extension whose callback runs (sdkExtensionsRunning).
const ExtensionRecord* volatile running;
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
#ifndef OPXY_PLAIN_EXTENSIONS
/// @brief Limits of the current extension callback.
/// @param table Read-only extension registry borrowed for this call.
/// @param action Operation requested by the active extension.
/// @return Computed action scope for this operation.
ActionScope scope(const ExtensionRegistry& table, u32 action) {
    return table.action_scopes ? table.action_scopes[action] : ActionScope::claimed_control;
}
#endif
/// @brief Claims that grant an action to an extension.
/// @param record The extension's record.
/// @param action The action's place in the registry.
/// @param any The claims to take when neither names one.
/// @return A claim mask.
u32 needed(const ExtensionRecord& record, u32 action, u32 any) {
    const u32 named = 1u << action == action_edit_notes ? record.editClaims : registry->action_claims[action];
    return named ? named : any;
}
/// @brief Check a master processor: all the host calls is there, and its name fits stock's list.
/// @param master The processor.
/// @return Whether it can be chosen.
bool valid(const master_processor::Registration& master) {
    const master::Processor* const p = master.processor;
    if (!master.id || !*master.id || !p || !p->label || !*p->label || !p->reset || !p->prepare || !p->process ||
        master.parameterCount > parameter_slots || (master.parameterCount && !master.parameters) ||
        !master.display || !master.display->frame || !master.display->reset ||
        !master.display->parameterReset) return false;
    for (u32 i = 0; i < 16; ++i) if (!p->label[i]) return true;
    return false;
}
/// @brief Check one record against the registry, whatever the build or the file's package checked: its claims
///     and actions are known, and each action has the claimed key or the event it needs.
/// @param record The extension's record.
/// @return Whether its callbacks may run.
bool valid(const ExtensionRecord& record) {
    if (record.kind != extension_kind || !record.id || !*record.id || !record.hooks ||
        (record.claims & ~bits(registry->claim_count)) || (record.actions & ~bits(registry->action_count)) ||
        (record.editClaims & ~record.claims) || (record.claims && !record.hooks->queued_control) ||
        (record.live && (!record.live->reset || !record.live->process ||
                         !record.live->controls != !record.live->prepare))) return false;
    for (u32 a = 0; a < registry->action_count; ++a) {
        if (!(record.actions & (1u << a))) continue;
#ifndef OPXY_PLAIN_EXTENSIONS
        if (scope(*registry, a) == ActionScope::motion) {
            if (!record.motion || !record.motion->motion || registry->action_claims[a]) return false;
            continue;
        }
        if (scope(*registry, a) != ActionScope::claimed_control) return false;
#endif
        if (!(record.claims & needed(record, a, record.claims))) return false;
    }
    return true;
}
/// @brief Check an extension's master processor apart from the rest: one of the build's own that can't run is left out
///     alone, so the extension and every other go on.
/// @param record The extension's record.
/// @return It, or null when it has none, or none that can run.
const master_processor::Registration* usable_master(const ExtensionRecord& record) {
    return record.master && record.artwork && valid(*record.master) ? record.master : nullptr;
}
/// @brief Find the extension that already has something a new one can't share: an ID, a claim, a master processor's
///     name in projects, an artwork file, or the one input monitor, live input processor, Drumline page,
///     Sample Studio or checkpoint.
/// @param record The new extension's record.
/// @return The other's record, or null.
const ExtensionRecord* conflict(const ExtensionRecord& record) {
    for (u32 i = 0; i < row_count; ++i) {
        const ExtensionRecord* const other = rows[i].record;
        if (other && ((other->claims & record.claims) ||
                      (other->actions & record.actions & (action_monitor_input | action_checkpoint)) ||
                      (other->hooks->name_editor_command && record.hooks->name_editor_command) ||
                      (other->live && record.live) || (other->page && record.page) ||
                      (other->editor && record.editor) ||
                      (rows[i].master && record.master && same_text(rows[i].master->id, record.master->id)) ||
                      same_text(other->artwork, record.artwork) ||
                      same_text(other->id, record.id))) return other;
    }
    return nullptr;
}
/// @brief Give the hooks what an active extension supplies: conflict() lets a start have one of each.
/// @param record The extension's record.
void supply(const ExtensionRecord& record) {
    if (record.actions & action_monitor_input) activeMonitor = &record;
    if (record.live) sdk_extension_parts.live = record.live;
    if (record.page) sdk_extension_parts.page = record.page;
    if (record.editor) {
        sdk_extension_parts.editor = record.editor;
        sdk_extension_parts.player = record.player;
    }
}
/// @brief Take the build's registry and collection, once. One bad record turns the whole collection off.
/// @return Whether extensions can run.
bool ready() {
    if (initialized) return registry != nullptr;
    initialized = true;
    activeMonitor = nullptr;
    u32 count = 0;
    const ExtensionRecord* const* const list = extension_collection(count);
    const ExtensionRegistry& known = extension_registry();
    if (!list || count > extension_rows || known.claim_count > 32 || known.action_count > 32 ||
        !known.claim_keys || !known.claim_chords || !known.action_claims) return false;
    for (u32 c = 0; c < known.claim_count; ++c)
        if (known.claim_keys[c] >= 256 || (known.claim_chords[c] &&
            (known.claim_keys[c] >= 56 || (known.claim_keys[c] >= 26 && known.claim_keys[c] < 50) ||
             known.claim_chords[c] >> 56 || (known.claim_chords[c] & (((1ull << 24) - 1) << 26)) ||
             (known.claim_chords[c] & (1ull << known.claim_keys[c]))))) return false;
    registry = &known;
    for (row_count = 0; row_count < count; ++row_count) {
        const ExtensionRecord* const record = list[row_count];
        if (!record || !valid(*record) || conflict(*record)) {
            registry = nullptr;
            row_count = active_count = 0;
            activeMonitor = nullptr;
            sdk_extension_parts = {};
            return false;
        }
        rows[row_count] = {record, true, usable_master(*record)};
        supply(*record);
    }
    active_count = built_in = count;
    return true;
}
/// @brief The record of a row whose callbacks run.
/// @param row The row.
/// @return The record, or null for a row that is empty or only held.
const ExtensionRecord* active(u32 row) { return rows[row].active ? rows[row].record : nullptr; }
/// @brief Whether an event has anyone to go to.
/// @return False during another event's callbacks and with no active extension.
bool listening() { return !dispatching && ready() && active_count; }

// Actions granted while a claimed key fires and stock accepted it.
/// @brief Permissions assigned to this extension.
/// @param entry Read-only extension record borrowed for this call.
/// @param control Read-only control borrowed for this call.
/// @return Granted with an explicit zero fallback.
u32 granted(const ExtensionRecord& entry, const extensions::Control& control) {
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
        if ((entry.actions & (1u << a)) && (fired & needed(entry, a, entry.claims))) result |= 1u << a;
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
static const ExtensionRecord* monitor_owner() {
    return ready() ? activeMonitor : nullptr;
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
    return owner && owner->motion ? owner->motion->monitor_text : nullptr;
}

/// @brief Check the extensions monitor available condition for permission-checked extension events.
/// @return True when `monitor_owner() != nullptr`.
bool extensions_monitor_available() { return monitor_owner() != nullptr; }

/// @brief Find the live input processor, on either processor and from an audio block.
/// @return Its callbacks, or null while no active extension has one.
const LiveInput* extensions_live_input() { return ready() ? sdk_extension_parts.live : nullptr; }
#endif

/// @brief Handle extensions sync during permission-checked extension events.
void extensions_sync() {
    if (!listening()) return;
    if (extension_checkpoint_backend().sync) extension_checkpoint_backend().sync();
    current.recording = extension_context(current.playing);
    dispatching = true;
    for (u32 i = 0; i < row_count; ++i)
        if (const auto* e = active(i))
            if (e->hooks->context) running = e, e->hooks->context(current);
    running = nullptr;
    dispatching = false;
}

/// @brief Check the extensions chord condition for permission-checked extension events.
/// @param modifier Key held during the gesture.
/// @param key Key associated with the event.
/// @return False if `key >= 56 || !listening()` or a subsequent check fails.
bool extensions_chord(u32 modifier, u32 key) {
    if (key >= 56 || !listening()) return false;
    for (u32 i = 0; i < row_count; ++i)
        for (u32 c = 0; active(i) && c < registry->claim_count; ++c)
            if ((rows[i].record->claims & (1u << c)) && registry->claim_keys[c] == modifier &&
                (registry->claim_chords[c] & (1ull << key))) return true;
    return false;
}
/// @brief Check the extensions modifier condition for permission-checked extension events.
/// @param key Key associated with the event.
/// @return False if `!listening()` or a subsequent check fails.
bool extensions_modifier(u32 key) {
    if (!listening()) return false;
    for (u32 i = 0; i < row_count; ++i)
        for (u32 c = 0; active(i) && c < registry->claim_count; ++c)
            if ((rows[i].record->claims & (1u << c)) && registry->claim_keys[c] == key && registry->claim_chords[c]) return true;
    return false;
}
/// @brief Handle extensions input activity during permission-checked extension events.
/// @param track Zero-based stock track index.
/// @param pitch Note or increment provided by the caller.
/// @param velocity Note attack intensity.
/// @param pressed Enable the pressed path for this call.
void extensions_input_activity(u32 track, u32 pitch, u32 velocity, bool pressed) {
    if (!listening()) return;
    const extensions::InputActivity activity = {track, pitch, velocity, pressed};
    dispatching = true;
    for (u32 i = 0; i < row_count; ++i) {
        const ExtensionRecord* const e = active(i);
        if (!e) continue;
        running = e;
        if (e->hooks->input_activity) e->hooks->input_activity();
        if (e->hooks->input_activity_details) e->hooks->input_activity_details(activity);
    }
    running = nullptr;
    dispatching = false;
}
/// @brief Handle extensions recordable note on during permission-checked extension events.
/// @param track Zero-based stock track index.
/// @param pitch Note or increment provided by the caller.
/// @param velocity Note attack intensity.
void extensions_recordable_note_on(u32 track, u32 pitch, u32 velocity) {
    if (!listening()) return;
    extensions_sync();
    if (track != current.recording.track || !current.recording.recordable ||
        !current.playing || pitch > 127 || velocity > 127) return;
    const i32 radius = extension_collision_radius(track);
    if (radius < 0) return;
    const extensions::LiveNote note = {track, pitch, velocity, extension_position(track),
                                       static_cast<u32>(radius)};
    dispatching = true;
    for (u32 i = 0; i < row_count; ++i)
        if (const auto* e = active(i))
            if (e->hooks->recordable_note_on) running = e, e->hooks->recordable_note_on(current, note);
    running = nullptr;
    dispatching = false;
}
/// @brief Handle extensions selected note off during permission-checked extension events.
/// @param track Zero-based stock track index.
/// @param pitch Note or increment provided by the caller.
void extensions_selected_note_off(u32 track, u32 pitch) {
    if (!listening()) return;
    extensions_sync();
    extensions_input_activity(track, pitch, 0, false);
    if (track != current.recording.track) return;
    const extensions::NoteOff note = {track, pitch};
    dispatching = true;
    for (u32 i = 0; i < row_count; ++i)
        if (const auto* e = active(i))
            if (e->hooks->selected_note_off) running = e, e->hooks->selected_note_off(current, note);
    running = nullptr;
    dispatching = false;
}
/// @brief Handle extensions recording tick during permission-checked extension events.
/// @param delta Signed change relative to the preceding update.
void extensions_recording_tick(u32 delta) {
    if (!listening()) return;
    extensions_sync();
    if (!current.recording.recordable || !current.playing) return;
    const bool discontinuity = delta > 0x007fffffu;
    const extensions::Tick tick = {discontinuity ? 0 : extension_scaled_delta(current.recording.track, delta),
                                   discontinuity};
    dispatching = true;
    for (u32 i = 0; i < row_count; ++i)
        if (const auto* e = active(i))
            if (e->hooks->recording_tick) running = e, e->hooks->recording_tick(current, tick);
    running = nullptr;
    dispatching = false;
}
/// @brief Find the active editor subscriber outside nested dispatch.
/// @return Active record, or null for stock editing.
static const ExtensionRecord* name_provider() {
    if (!listening()) return nullptr;
    for (u32 i = 0; i < row_count; ++i)
        if (const auto* e = active(i))
            if (e->hooks->name_editor_command) return e;
    return nullptr;
}
/// @brief Check whether the editor can offer suggestions.
/// @return True only while a provider is active.
bool extensions_name_editor_enabled() { return name_provider() != nullptr; }
/// @brief Ask the single active provider for editable text.
/// @param request Borrowed editor context.
/// @return An empty draft when no extension handles the command.
extensions::NameDraft extensions_name_editor_command(const extensions::NameRequest& request) {
    const auto* provider = name_provider();
    if (!provider) return {};
    dispatching = true;
    running = provider;
    const auto draft = provider->hooks->name_editor_command(request);
    running = nullptr;
    dispatching = false;
    return draft;
}

/// @brief Handle extensions queued control during permission-checked extension events.
/// @param control Read-only control borrowed for this call.
void extensions_queued_control(const extensions::Control& control) {
    if (!listening()) return;
    extensions_sync();
    dispatching = true;
    for (u32 i = 0; i < row_count; ++i) {
        const ExtensionRecord* const e = active(i);
        if (!e) continue;
        running = e;
#ifdef OPXY_PLAIN_EXTENSIONS
        transaction = {granted(*e, control), false, false};
        if (e->hooks->queued_control) e->hooks->queued_control(current, control, actions);
        transaction = {0, false, false};
#else
        transaction = {granted(*e, control), false, false, ActionScope::claimed_control};
        if (e->hooks->queued_control) e->hooks->queued_control(current, control, actions);
        transaction = {0, false, false, ActionScope::claimed_control};
#endif
    }
    running = nullptr;
    dispatching = false;
}
#ifndef OPXY_PLAIN_EXTENSIONS

/// @brief Handle extensions motion during permission-checked extension events.
void extensions_motion() {
    if (!listening()) return;
    extensions_sync();
    bool subscribed = false;
    for (u32 i = 0; i < row_count; ++i) subscribed |= active(i) && active(i)->motion && active(i)->motion->motion;
    if (!subscribed) return;
    const extensions::Motion motion = extension_motion();
    const extensions::InputMonitor monitor = extension_input_monitor();
    monitor_requested = false;
    dispatching = true;
    for (u32 i = 0; i < row_count; ++i) {
        const ExtensionRecord* const e = active(i);
        if (!e || !e->motion || !e->motion->motion) continue;
        u32 granted = 0;
        for (u32 a = 0; a < registry->action_count; ++a)
            if (scope(*registry, a) == ActionScope::motion) granted |= e->actions & (1u << a);
        transaction = {granted, false, false, ActionScope::motion};
        running = e;
        e->motion->motion(motion, monitor, motion_actions);
        transaction = {0, false, false, ActionScope::claimed_control};
    }
    running = nullptr;
    dispatching = false;
    // A request is a lease for one update; an omitted renewal releases it.
    if (!monitor_requested) extension_monitor_input(false);
}

#endif
/// @brief Handle extensions USB host ready during permission-checked extension events.
/// @param registry Read-only registry borrowed for this call.
void extensions_usb_host_ready(const usb::Registry& registry) {
    if (!listening()) return;
    dispatching = true;
    for (u32 i = 0; i < row_count; ++i)
        if (const auto* e = active(i))
            if (e->hooks->usb_host_ready) running = e, e->hooks->usb_host_ready(registry);
    running = nullptr;
    dispatching = false;
}
}}

using namespace opxy;
using namespace opxy::platform;

u32 sdkExtensionsBuiltIn() { return ready() ? built_in : 0; }
bool sdkExtensionsHold(u32 row, const ExtensionRecord* record, const char** other) {
    *other = nullptr;
    if (!ready() || row >= extension_rows || rows[row].record || !valid(*record) ||
        !usable_master(*record) != !record->master) return false;
    if (const ExtensionRecord* const has = conflict(*record)) {
        *other = has->id;
        return false;
    }
    rows[row].record = record;
    rows[row].master = record->master;
    if (row_count <= row) row_count = row + 1;
    return true;
}
void sdkExtensionsActivate(u32 row) {
    // Its record has been in place since before both processors agreed: the flag alone starts its events.
    rows[row].active = true;
    supply(*rows[row].record);
    ++active_count;
}
bool sdkExtensionsRelease(u32 row) {
    if (rows[row].active) return false;
    rows[row].record = nullptr;
    rows[row].master = nullptr;
    return true;
}
const master_processor::Registration* sdkExtensionsMaster(u32 row) {
    return ready() && row < extension_rows && rows[row].active ? rows[row].master : nullptr;
}
const ExtensionRecord* sdkExtensionsRunning() { return running; }
