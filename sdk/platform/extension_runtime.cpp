#include "extension_runtime.hpp"

namespace opxy { namespace platform {
namespace {
extensions::Context current;
const ExtensionEntry* entries;
const ExtensionRegistry* registry;
u32 entry_count;
bool initialized, dispatching;
char notification[32];
const u32 min_notify_milliseconds = 250, max_notify_milliseconds = 5000;

// The actions one callback may take, and what it has done with them: one stock
// undo transaction and at most one notification per callback. `deciding` is set
// only for the call a withholding claim's owner gets before stock; `withheld` is
// its answer. declared: the actions the extension declares; looped and started:
// its one loop change and start; moving: a sequencer_change callback, where
// loops that hold may move.
#ifdef OPXY_PLAIN_EXTENSIONS
struct Transaction {
    u32 granted; bool attempted, notified, deciding, withheld;
    u32 declared; bool looped, started, moving;
};
Transaction transaction;
#else
struct Transaction {
    u32 granted; bool attempted, notified; ActionScope scope; bool deciding, withheld;
    u32 declared; bool looped, started, moving;
};
Transaction transaction;
bool monitor_requested;
#endif
// Keys whose withheld press is still owned, until its release: one for every
// key a claim may name (ready() refuses a key above 255).
const u32 claim_key_limit = 256;
bool withheld_keys[claim_key_limit];
// The tracks as the bar-loop service reads them; without it, none.
void read_sequencer(extensions::Sequencer& sequencer) {
    if (const auto read = extension_loop_backend().sequencer) return read(sequencer);
    sequencer = extensions::Sequencer();
    for (u32 t = 0; t < extensions::sequencer_tracks; ++t)
        sequencer.track[t].bar = sequencer.track[t].shown = sequencer.track[t].loop = extensions::no_bar;
}
// Each track's bar count and song-time bar length at the last sync.
struct Shape { u8 bars[extensions::sequencer_tracks]; u32 ticks[extensions::sequencer_tracks]; };
Shape shape;

bool any_loop(const extensions::Sequencer& s) {
    for (u32 t = 0; t < extensions::sequencer_tracks; ++t)
        if (s.track[t].loop != extensions::no_bar) return true;
    return false;
}
// Whether any track's bar count or scale changed since the last sync.
bool reshaped(const extensions::Sequencer& s) {
    bool changed = false;
    for (u32 t = 0; t < extensions::sequencer_tracks; ++t) {
        changed |= shape.bars[t] != s.track[t].bars || shape.ticks[t] != s.track[t].bar_ticks;
        shape.bars[t] = s.track[t].bars;
        shape.ticks[t] = s.track[t].bar_ticks;
    }
    return changed;
}

bool same_text(const char* a, const char* b) {
    if (!a || !b) return false;
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}
u32 bits(u32 count) { return count >= 32 ? ~0u : (1u << count) - 1; }
#ifdef OPXY_PLAIN_EXTENSIONS

// The collection must agree with the registry, whatever the build checked:
// claims exclusive and known, every action backed by a claim its holder owns.
#else
ActionScope scope(const ExtensionRegistry& table, u32 action) {
    return table.action_scopes ? table.action_scopes[action] : ActionScope::claimed_control;
}

// The collection must agree with the registry, whatever the build checked:
// Claims are exclusive and known; actions need their claimed key or event scope.
#endif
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
             known.claim_conditions[c].bar != ClaimHold::any ||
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

// Whether a claim's conditions hold, as the key arrived.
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
bool fires(u32 c, const extensions::Control& control, const ClaimState& state) {
    const auto chords = registry->claim_chords[c];
    if (chords) return control.key < 56 && control.modifier == registry->claim_keys[c] &&
                       (chords & (1ull << control.key));
    return control.modifier == extensions::keys::none && registry->claim_keys[c] == control.key &&
           holds(registry->claim_conditions[c], state);
}

// The entry's claims that fire for this control; `withholding` keeps only those
// that withhold.
u32 fired(const ExtensionEntry& entry, const extensions::Control& control, const ClaimState& state,
          bool withholding) {
    u32 result = 0;
    for (u32 c = 0; c < registry->claim_count; ++c)
        if ((entry.claims & (1u << c)) && (!withholding || registry->claim_conditions[c].withholds) &&
            fires(c, control, state)) result |= 1u << c;
    return result;
}

// The claimed-control actions a set of fired claims grants their holder.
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

// The caller's context must still be current: a stale one means the project,
// pattern or selection moved on since the event it acts on.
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
u32 seconds_bits(u32 milliseconds) {
    const u32 scaled = milliseconds * 8389u;
    u32 top = 0;
    while (scaled >> (top + 1)) ++top;
    const u32 mantissa = top >= 23 ? scaled >> (top - 23) : scaled << (23 - top);
    return ((127 + top - 23) << 23) | (mantissa & 0x7fffffu);
}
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
void notify(const char* text) { show(text, 0x3f000000u); }  // 0.5 s
void notify_for(const char* text, u32 milliseconds) {
    show(text, seconds_bits(milliseconds < min_notify_milliseconds ? min_notify_milliseconds
                            : milliseconds > max_notify_milliseconds ? max_notify_milliseconds : milliseconds));
}
void withhold() {
    if (transaction.deciding) transaction.withheld = true;
}
u32 insert_notes(const extensions::Context& expected, u32 track, const RecordedNote* notes, u32 count) {
    return write_notes(expected, track, notes, count, false);
}
u32 replace_notes(const extensions::Context& expected, u32 track, const RecordedNote* notes, u32 count) {
    return write_notes(expected, track, notes, count, true);
}
// Loop and start actions work only in a key or sequencer_change callback.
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
const extensions::Actions actions = {insert_notes, notify, replace_notes, checkpoint, withhold, notify_for,
                                     loop_bars, play_from, loop_at_bar_end};
#ifdef OPXY_PLAIN_EXTENSIONS
}
#else
bool monitor_input(bool enabled) {
    if (!dispatching || transaction.scope != ActionScope::motion ||
        !(transaction.granted & action_monitor_input) || transaction.attempted) return false;
    transaction.attempted = true;
    monitor_requested = true;
    return extension_monitor_input(enabled);
}
const extensions::MotionActions motion_actions = {monitor_input};
}

static const ExtensionEntry* monitor_owner() {
    if (!ready()) return nullptr;
    for (u32 i = 0; i < entry_count; ++i)
        if (entries[i].actions & action_monitor_input) return &entries[i];
    return nullptr;
}

const char* extensions_monitor_owner() {
    const auto* owner = monitor_owner();
    return owner ? owner->id : nullptr;
}

const extensions::InputMonitorText* extensions_monitor_text() {
    const auto* owner = monitor_owner();
    return owner && owner->motion_hooks ? owner->motion_hooks->monitor_text : nullptr;
}

bool extensions_monitor_available() { return monitor_owner() != nullptr; }
#endif

void extensions_sync() {
    if (dispatching || !ready()) return;
    if (extension_checkpoint_backend().sync) extension_checkpoint_backend().sync();
    current.recording = extension_context(current.playing);
    current.page = extension_page();
    read_sequencer(current.sequencer);
    dispatching = true;
    for (u32 i = 0; i < entry_count; ++i)
        if (entries[i].hooks->context) entries[i].hooks->context(current);
    if (reshaped(current.sequencer) && any_loop(current.sequencer)) {
        for (u32 i = 0; i < entry_count; ++i) {
            if (!entries[i].hooks->sequencer_change) continue;
            transaction = {};
            transaction.declared = entries[i].actions;
            transaction.moving = true;
            entries[i].hooks->sequencer_change(current, actions);
            transaction = {};
        }
        current.recording = extension_context(current.playing);
        read_sequencer(current.sequencer);
    }
    dispatching = false;
}

bool extensions_chord(u32 modifier, u32 key) {
    if (dispatching || key >= 56 || !ready()) return false;
    for (u32 i = 0; i < entry_count; ++i)
        for (u32 c = 0; c < registry->claim_count; ++c)
            if ((entries[i].claims & (1u << c)) && registry->claim_keys[c] == modifier &&
                (registry->claim_chords[c] & (1ull << key))) return true;
    return false;
}
bool extensions_modifier(u32 key) {
    if (dispatching || !ready()) return false;
    for (u32 i = 0; i < entry_count; ++i)
        for (u32 c = 0; c < registry->claim_count; ++c)
            if ((entries[i].claims & (1u << c)) && registry->claim_keys[c] == key && registry->claim_chords[c]) return true;
    return false;
}
void extensions_input_activity() {
    if (dispatching || !ready()) return;
    dispatching = true;
    for (u32 i = 0; i < entry_count; ++i)
        if (entries[i].hooks->input_activity) entries[i].hooks->input_activity();
    dispatching = false;
}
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
void extensions_selected_note_off(u32 track, u32 pitch) {
    if (dispatching) return;
    extensions_sync();
    extensions_input_activity();
    if (!entries || track != current.recording.track) return;
    const extensions::NoteOff note = {track, pitch};
    dispatching = true;
    for (u32 i = 0; i < entry_count; ++i)
        if (entries[i].hooks->selected_note_off) entries[i].hooks->selected_note_off(current, note);
    dispatching = false;
}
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
void extensions_queued_control(const extensions::Control& control, const ClaimState& state) {
    if (dispatching) return;
    extensions_sync();
    if (!entries) return;
    dispatching = true;
    for (u32 i = 0; i < entry_count; ++i) {
        // Actions are granted while a claim fires and stock accepted the key.
        const u32 claims = control.accepted ? fired(entries[i], control, state, false) : 0;
#ifdef OPXY_PLAIN_EXTENSIONS
        transaction = {grants(entries[i], claims), false, false, false, false, entries[i].actions, false, false, false};
#else
        transaction = {grants(entries[i], claims), false, false, ActionScope::claimed_control, false, false,
                       entries[i].actions, false, false, false};
#endif
        if (entries[i].hooks->queued_control) entries[i].hooks->queued_control(current, control, actions);
        transaction = {};
    }
    dispatching = false;
}
bool extensions_bar_claimed() {
    if (!ready()) return false;
    for (u32 i = 0; i < entry_count; ++i)
        for (u32 c = 0; c < registry->claim_count; ++c)
            if ((entries[i].claims & (1u << c)) && registry->claim_conditions[c].bar == ClaimHold::held) return true;
    return false;
}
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
        transaction.declared = entries[i].actions;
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
        transaction = {granted, false, false, ActionScope::motion, false, false, 0, false, false, false};
        if (entries[i].motion_hooks && entries[i].motion_hooks->motion)
            entries[i].motion_hooks->motion(motion, monitor, motion_actions);
        transaction = {};
    }
    dispatching = false;
    // A request is a lease for one update; an omitted renewal releases it.
    if (!monitor_requested) extension_monitor_input(false);
}

#endif
void extensions_usb_host_ready(const usb::Registry& registry) {
    if (dispatching || !ready()) return;
    dispatching = true;
    for (u32 i = 0; i < entry_count; ++i)
        if (entries[i].hooks->usb_host_ready) entries[i].hooks->usb_host_ready(registry);
    dispatching = false;
}
}}
