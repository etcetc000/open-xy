/// @file

#include "ExtensionRuntime.hpp"

/// This processor's parts, from its active extensions (ExtensionRecord.hpp).
opxy::platform::ExtensionParts sdk_extension_parts;

namespace opxy { namespace platform {
namespace {
/// Restored settings have been read once for this boot.
bool settings_loaded;
/// Last valid value of each built-in setting.
u8 setting_values[extension_rows][kSettingRows];
/// Rows to deliver at the next controller update.
u32 setting_changed[extension_rows];
/// @brief Validate a generated menu before any callback can see it.
/// @param page Built-in page definition.
/// @return Whether all row and choice indices fit the fixed arrays.
bool valid_settings(const ExtensionSettings& page) {
    if (!page.title || !*page.title || !page.rows || !page.row_count || page.row_count > kSettingRows) return false;
    for (u32 r = 0; r < page.row_count; ++r) {
        const SettingRow& row = page.rows[r];
        // A key for an edited row, none for an info row (never saved).
        if (!row.label || !*row.label || !row.values || !row.value_count || row.value_count > kSettingValues ||
            row.initial >= row.value_count || (row.value_count > 1) != (row.key && *row.key)) return false;
        for (u32 v = 0; v < row.value_count; ++v)
            if (!row.values[v] || (!*row.values[v] && row.value_count > 1)) return false;
    }
    return true;
}
/// Selection observed by this update.
extensions::Context current{};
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
/// @brief Shortest notification duration in milliseconds.
const u32 min_notify_milliseconds = 250;
/// Longest notification duration in milliseconds.
const u32 max_notify_milliseconds = 5000;

// The actions one callback may take, and what it has done with them: one stock
// undo transaction and at most one notification per callback. `deciding` is set
// only for the call a withholding claim's owner gets before stock; `withheld` is
// its answer. declared: the actions the extension declares; looped and started:
// its one loop change and start; moving: a sequencer_change callback, where
// loops that hold may move.
/// @brief Permissions and operations for one callback.
struct Transaction {
    u32 granted; ///< Action permissions for this event.
    bool attempted; ///< A pattern write has been attempted.
    bool notified; ///< A message has been displayed.
#ifndef OPXY_PLAIN_EXTENSIONS
    ActionScope scope; ///< Current callback scope.
#endif
    bool deciding; ///< Handling a press before stock dispatch.
    bool withheld; ///< Owner kept the key.
    u32 declared; ///< All actions declared by this extension.
    bool looped; ///< A loop change was attempted.
    bool started; ///< A playback start was attempted.
    bool moving; ///< A sequencer change may realign active loops.
};
/// @brief Current callback state.
Transaction transaction;
#ifndef OPXY_PLAIN_EXTENSIONS
/// @brief Whether an extension requested the input monitor.
bool monitor_requested;
#endif
// Keys whose withheld press is still owned, until its release: one for every
// key a claim may name (ready() refuses a key above 255).
/// @brief Number of physical key codes supported by claims.
const u32 claim_key_limit = 256;
/// @brief Press ownership retained until release.
bool withheld_keys[claim_key_limit];
// The tracks as the bar-loop service reads them; without it, none.
/// @brief Populate the track snapshot, marking absent bars unavailable.
/// @param sequencer Destination snapshot.
void read_sequencer(extensions::Sequencer& sequencer) {
    if (const auto read = extension_loop_backend().sequencer) return read(sequencer);
    sequencer = extensions::Sequencer();
    for (u32 t = 0; t < extensions::sequencer_tracks; ++t)
        sequencer.track[t].bar = sequencer.track[t].shown = sequencer.track[t].loop = extensions::no_bar;
}
// Each track's bar count and song-time bar length at the last sync.
/// @brief Track lengths at the last synchronization.
struct Shape {
    u8 bars[extensions::sequencer_tracks]; ///< Bar counts.
    u32 ticks[extensions::sequencer_tracks]; ///< Durations in song ticks per bar.
};
/// @brief Last observed pattern geometry.
Shape shape;

/// @brief Check for active loops.
/// @param s Current tracks.
/// @return True if any track is looped.
bool any_loop(const extensions::Sequencer& s) {
    for (u32 t = 0; t < extensions::sequencer_tracks; ++t)
        if (s.track[t].loop != extensions::no_bar) return true;
    return false;
}
// Whether any track's bar count or scale changed since the last sync.
/// @brief Record any change in bar count or duration.
/// @param s Current tracks.
/// @return True if a track changed shape.
bool reshaped(const extensions::Sequencer& s) {
    bool changed = false;
    for (u32 t = 0; t < extensions::sequencer_tracks; ++t) {
        changed |= shape.bars[t] != s.track[t].bars || shape.ticks[t] != s.track[t].bar_ticks;
        shape.bars[t] = s.track[t].bars;
        shape.ticks[t] = s.track[t].bar_ticks;
    }
    return changed;
}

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
        !known.claim_keys || !known.claim_chords || !known.claim_conditions || !known.action_claims) return false;
    for (u32 c = 0; c < known.claim_count; ++c)
        if (known.claim_keys[c] >= claim_key_limit || known.claim_conditions[c].page_count > pages_per_claim ||
            // A chord claim has no conditions and never withholds: the router owns its keys.
            (known.claim_chords[c] && (known.claim_conditions[c].page_count ||
             known.claim_conditions[c].shift != ClaimHold::any || known.claim_conditions[c].record != ClaimHold::any ||
             known.claim_conditions[c].bar != ClaimHold::any ||
             known.claim_conditions[c].withholds)) ||
            (known.claim_chords[c] &&
            (known.claim_keys[c] >= 56 || (known.claim_keys[c] >= 26 && known.claim_keys[c] < 50) ||
             known.claim_chords[c] >> 56 || (known.claim_chords[c] & (((1ull << 24) - 1) << 26)) ||
             (known.claim_chords[c] & (1ull << known.claim_keys[c]))))) return false;
    u32 pages = 0;
    if (known.settings) {
        if (!known.settings_backend) return false;
        for (u32 i = 0; i < count; ++i) {
            const auto* page = known.settings[i];
            if (!page) continue;
            if (++pages > kSettingPages || !valid_settings(*page) || !list[i] || !list[i]->hooks ||
                !list[i]->hooks->setting) return false;
            for (u32 r = 0; r < page->row_count; ++r)
                setting_values[i][r] = static_cast<u8>(page->rows[r].initial);
        }
    }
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
    // An absent service never changes. Initialize its empty snapshot only once.
    if (!extension_loop_backend().sequencer) read_sequencer(current.sequencer);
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

/// @brief Match the page and modifier requirements.
/// @param claim Conditions declared by the owner.
/// @param state Input snapshot.
/// @return Whether all requirements hold.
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
    if (claim.bar == ClaimHold::held && !state.bar_held) return false;
    if (claim.bar == ClaimHold::released && state.bar_held) return false;
    return true;
}

// Whether claim `c` fires for this control. A chord claim fires only for a
// claimed chord the router reports; any other claim only for its own key, with
// no deferred modifier and its conditions met.
/// @brief Test a key against one claim.
/// @param c Claim index.
/// @param control Current key event.
/// @param state Input snapshot.
/// @return Whether this claim matches.
bool fires(u32 c, const extensions::Control& control, const ClaimState& state) {
    const auto chords = registry->claim_chords[c];
    if (chords) return control.key < 56 && control.modifier == registry->claim_keys[c] &&
                       (chords & (1ull << control.key));
    return control.modifier == extensions::keys::none && registry->claim_keys[c] == control.key &&
           holds(registry->claim_conditions[c], state);
}

// The entry's claims that fire for this control; `withholding` keeps only those
// that withhold.
/// @brief Collect the matching claims of one extension.
/// @param entry Extension subscriptions.
/// @param control Current key event.
/// @param state Input snapshot.
/// @param withholding Restrict to decisions before stock dispatch.
/// @return Mask of matching claims.
u32 fired(const ExtensionRecord& entry, const extensions::Control& control, const ClaimState& state,
          bool withholding) {
    u32 result = 0;
    for (u32 c = 0; c < registry->claim_count; ++c)
        if ((entry.claims & (1u << c)) && (!withholding || registry->claim_conditions[c].withholds) &&
            fires(c, control, state)) result |= 1u << c;
    return result;
}

/// @brief Resolve actions enabled by the matching claims.
/// @param entry Extension permissions.
/// @param claims Fired claim mask.
/// @return Granted action mask.
u32 grants(const ExtensionRecord& entry, u32 claims) {
    u32 result = 0;
    for (u32 a = 0; claims && a < registry->action_count; ++a) {
#ifndef OPXY_PLAIN_EXTENSIONS
        if (scope(*registry, a) != ActionScope::claimed_control) continue;
#endif
        if ((entry.actions & (1u << a)) && (claims & needed(entry, a, entry.claims))) result |= 1u << a;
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

// IEEE binary32 bits of `milliseconds` / 1000 seconds, by 32-bit integer arithmetic
// only (no soft-float helpers, no divide). seconds = ms * 8389 / 2^23 (8389 / 8192 is
// 1.024 to 0.005%): a 26-bit integer at most, scaled by 2^-23, then normalised.
/// @brief Convert a bounded notification duration without floating point.
/// @param milliseconds Clamped display time.
/// @return Binary32 encoding in seconds.
u32 seconds_bits(u32 milliseconds) {
    const u32 scaled = milliseconds * 8389u;
    u32 top = 0;
    while (scaled >> (top + 1)) ++top;
    const u32 mantissa = top >= 23 ? scaled >> (top - 23) : scaled << (23 - top);
    return ((127 + top - 23) << 23) | (mantissa & 0x7fffffu);
}
/// @brief Show a notification if the callback has permission.
/// @param text Message to display.
/// @param bits Binary32 duration in seconds.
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
/// @brief Display a half-second message.
/// @param text Message to display.
void notify(const char* text) { show(text, 0x3f000000u); }  // 0.5 s
/// @brief Display a message for a bounded duration.
/// @param text Message to display.
/// @param milliseconds Requested duration.
void notify_for(const char* text, u32 milliseconds) {
    show(text, seconds_bits(milliseconds < min_notify_milliseconds ? min_notify_milliseconds
                            : milliseconds > max_notify_milliseconds ? max_notify_milliseconds : milliseconds));
}
/// @brief Claim the key during a before-stock callback.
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
/// @brief Restrict transport actions to key and sequencer change callbacks.
/// @return Whether the current callback is in the control scope.
bool control_scope() {
#ifdef OPXY_PLAIN_EXTENSIONS
    return true;
#else
    return transaction.scope == ActionScope::claimed_control;
#endif
}
// Ending a loop only gives playback back to stock, so a holder of the action
// may do it in any queued_control callback; holding bars needs the grant, or
// a sequencer_change callback while bars already loop (moving them, never
// starting a loop). Bars must exist in the playing pattern of a context that
// is still current.
// The context is still current, and the loop's bars exist in the playing
// patterns as the context saw them. `sequencer` receives the tracks now.
/// @brief Validate all selected bars against the current tracks.
/// @param expected Context at callback entry.
/// @param loop Requested bars.
/// @param sequencer Fresh playback snapshot.
/// @return Whether the context and bars are valid.
bool loop_fits(const extensions::Context& expected, const extensions::BarLoop& loop,
               extensions::Sequencer& sequencer) {
    bool playing = false;
    const RecordingContext now = extension_context(playing);
    if (!(now == expected.recording) || playing != expected.playing ||
        !(now == current.recording) || playing != current.playing) return false;
    read_sequencer(sequencer);
    for (u32 t = 0; t < extensions::sequencer_tracks; ++t) {
        const u8 bar = loop.bar[t];
        if (bar != extensions::no_bar && (bar >= sequencer.track[t].bars ||
            sequencer.track[t].bars != expected.sequencer.track[t].bars)) return false;
    }
    return true;
}
/// @brief Apply a permitted loop change.
/// @param expected Context at callback entry.
/// @param loop Requested bars.
/// @return Whether the loop changed successfully.
bool loop_bars(const extensions::Context& expected, const extensions::BarLoop& loop) {
    if (!control_scope() || !(transaction.declared & action_loop_bars) || transaction.looped) return false;
    bool any = false;
    for (u32 t = 0; t < extensions::sequencer_tracks; ++t) any |= loop.bar[t] != extensions::no_bar;
    extensions::Sequencer sequencer;
    if (!loop_fits(expected, loop, sequencer)) return false;
    if (any && !(transaction.granted & action_loop_bars) && !(transaction.moving && any_loop(sequencer)))
        return false;
    transaction.looped = true;  // One loop change per callback, including failures.
    const auto hold = extension_loop_backend().loop;
    return hold && hold(loop);
}
// Both grants, while playing, once for the callback's loop change and start.
/// @brief Schedule a permitted change at the current bar end.
/// @param expected Context at callback entry.
/// @param loop Requested bars.
/// @param song_tick New playback position.
/// @return Whether the change was queued.
bool loop_at_bar_end(const extensions::Context& expected, const extensions::BarLoop& loop, u32 song_tick) {
    const u32 needs = action_loop_bars | action_play_from;
    if ((transaction.granted & needs) != needs || transaction.looped || transaction.started) return false;
    extensions::Sequencer sequencer;
    if (!expected.playing || !loop_fits(expected, loop, sequencer)) return false;
    transaction.looped = transaction.started = true;
    const auto later = extension_loop_backend().loop_at_bar_end;
    return later && later(loop, song_tick, current.recording.track);
}
// Starting (or, playing, restarting) playback needs the grant, once per
// callback, from a current context.
/// @brief Request playback from a scene position.
/// @param expected Context at callback entry.
/// @param song_tick Requested scene position.
/// @return Whether the backend accepted the request.
bool play_from(const extensions::Context& expected, u32 song_tick) {
    if (!(transaction.granted & action_play_from) || transaction.started) return false;
    bool playing = false;
    const RecordingContext now = extension_context(playing);
    if (playing != expected.playing || !(now == expected.recording) || !(now == current.recording) ||
        playing != current.playing) return false;
    transaction.started = true;
    const auto start = extension_loop_backend().play_from;
    return start && start(song_tick);
}
/// @brief Permission-checked callbacks shared by extensions.
const extensions::Actions actions = {insert_notes, notify, replace_notes, checkpoint, withhold, notify_for,
                                     loop_bars, play_from, loop_at_bar_end};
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

const ExtensionSettings* extensions_settings_page(u32 page, u32& entry) {
    if (!ready() || !registry->settings) return nullptr;
    for (u32 i = 0; i < built_in; ++i) {
        if (registry->settings[i] && !page--) {
            entry = i;
            return registry->settings[i];
        }
    }
    return nullptr;
}

void extensions_setting(u32 entry, u32 row, u32 value) {
    if (!ready() || !registry->settings || entry >= built_in) return;
    const auto* page = registry->settings[entry];
    if (!page || row >= page->row_count || !page->rows[row].key ||
        value >= page->rows[row].value_count || setting_values[entry][row] == value) return;
    setting_values[entry][row] = static_cast<u8>(value);
    setting_changed[entry] |= 1u << row;
}

/// @brief Restore first, then coalesce edits to one callback per changed row.
static void deliver_settings() {
    if (!registry->settings) return;
    if (!settings_loaded) {
        const auto* backend = registry->settings_backend();
        if (!backend) return;
        backend->load();
        settings_loaded = true;
        for (u32 i = 0; i < built_in; ++i)
            if (const auto* page = registry->settings[i])
                for (u32 r = 0; r < page->row_count; ++r)
                    if (page->rows[r].key) setting_changed[i] |= 1u << r;
    }
    for (u32 i = 0; i < built_in; ++i) {
        const u32 changed = setting_changed[i];
        if (!changed) continue;
        setting_changed[i] = 0;
        running = active(i);
        if (running)
            for (u32 r = 0; r < kSettingRows; ++r)
                if (changed & (1u << r)) running->hooks->setting(r, setting_values[i][r]);
        running = nullptr;
    }
}

/// @brief Handle extensions sync during permission-checked extension events.
void extensions_sync() {
    if (!listening()) return;
    if (extension_checkpoint_backend().sync) extension_checkpoint_backend().sync();
    current.recording = extension_context(current.playing);
    current.page = extension_page();
    const auto read = extension_loop_backend().sequencer;
    if (read) read(current.sequencer);
    dispatching = true;
    deliver_settings();
    for (u32 i = 0; i < row_count; ++i)
        if (const auto* e = active(i))
            if (e->hooks->context) running = e, e->hooks->context(current);
    if (read && reshaped(current.sequencer) && any_loop(current.sequencer)) {
        for (u32 i = 0; i < row_count; ++i) {
            const auto* e = active(i);
            if (!e || !e->hooks->sequencer_change) continue;
            transaction = {};
            transaction.declared = e->actions;
            transaction.moving = true;
            running = e;
            e->hooks->sequencer_change(current, actions);
            transaction = {};
        }
        current.recording = extension_context(current.playing);
        read_sequencer(current.sequencer);
    }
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
/// @brief Handle extensions queued control during permission-checked extension events.
/// @param state Input snapshot taken before stock dispatch.
/// @param control Read-only control borrowed for this call.
void extensions_queued_control(const extensions::Control& control, const ClaimState& state) {
    if (!listening()) return;
    extensions_sync();
    dispatching = true;
    for (u32 i = 0; i < row_count; ++i) {
        const ExtensionRecord* const e = active(i);
        if (!e) continue;
        running = e;
        transaction = {};
        transaction.granted = control.accepted ? grants(*e, fired(*e, control, state, false)) : 0;
        transaction.declared = e->actions;
        if (e->hooks->queued_control) e->hooks->queued_control(current, control, actions);
        transaction = {};
    }
    running = nullptr;
    dispatching = false;
}
/// @brief Check active subscriptions for BAR gestures.
/// @return Whether a claim requires BAR to be held.
bool extensions_bar_claimed() {
    if (!ready()) return false;
    for (u32 i = 0; i < row_count; ++i)
        if (const auto* e = active(i)) for (u32 c = 0; c < registry->claim_count; ++c)
            if ((e->claims & (1u << c)) && registry->claim_conditions[c].bar == ClaimHold::held) return true;
    return false;
}
/// @brief Pair withheld presses with repeats and releases.
/// @param control Current key event.
/// @param state Input snapshot.
/// @param enabled Whether stock accepts input.
/// @return Whether to skip stock dispatch.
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
    // forward_control already synchronized the context before reading the key.
    if (!enabled || !listening()) return false;
    bool withheld = false;
    dispatching = true;
    for (u32 i = 0; i < row_count; ++i) {
        const auto* e = active(i);
        if (!e) continue;
        const u32 claims = fired(*e, control, state, true);
        if (!claims || !e->hooks->queued_control) continue;
        // Only events stock would take are asked: input is enabled.
        extensions::Control asked = control;
        asked.accepted = true;
        asked.before_stock = true;
        transaction = {};  // zero: no actions taken, scope claimed_control
        transaction.granted = grants(*e, claims);
        transaction.declared = e->actions;
        transaction.deciding = true;
        running = e;
        e->hooks->queued_control(current, asked, actions);
        withheld = withheld || transaction.withheld;
        transaction = {};
    }
    running = nullptr;
    dispatching = false;
    withheld_keys[control.key] = withheld;
    return withheld;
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
        transaction = {};
        transaction.granted = granted;
        transaction.scope = ActionScope::motion;
        running = e;
        e->motion->motion(motion, monitor, motion_actions);
        transaction = {};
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
