#include <extension_runtime.cpp>
#define CHECK(value) do { if (!(value)) return __LINE__; } while (false)
using namespace opxy;
using namespace opxy::platform;
namespace {
RecordingContext stock_context = {1, 2, 0, 7680, 3, 255, true, true};
bool playing = true;
u32 writes, notices, notice_bits, observations, order[16], order_count, result, mode, written_track;
u32 monitor_calls, motion_callbacks, stock_page;
bool monitor_result, monitor_request = true, renew = true;
extensions::MotionActions saved_motion;
extensions::Actions saved;
extensions::Context saved_context;
const RecordedNote good = {-12, 60, 60, 100};
void first_note(const extensions::Context&, const extensions::LiveNote& note) {
    order[order_count++] = 1;
    observations += note.position == -12 && note.collision_radius == 180;
    // Reentrant callbacks are ignored, not delivered out of order.
    extensions_recordable_note_on(0, 60, 100);
}
void second_note(const extensions::Context&, const extensions::LiveNote&) { order[order_count++] = 2; }
void observe_motion(const extensions::Motion&, const extensions::InputMonitor&, const extensions::MotionActions& actions) {
    if (actions.monitor_input(true)) __builtin_trap();
}
void write_motion(const extensions::Motion& motion, const extensions::InputMonitor&, const extensions::MotionActions& actions) {
    ++motion_callbacks;
    if (motion.x != 100 || motion.time != 500) __builtin_trap();
    saved_motion = actions;
    if (renew) {
        monitor_result = actions.monitor_input(monitor_request);
        if (actions.monitor_input(true)) __builtin_trap();
    }
    extensions_motion();  // Reentry must not dispatch again.
}
void observe_control(const extensions::Context& context, const extensions::Control&, const extensions::Actions& actions) {
    result = actions.insert_notes(context, 0, &good, 1);
    actions.notify("unauthorized");
}
void edit_control(const extensions::Context& context, const extensions::Control&, const extensions::Actions& actions) {
    saved = actions; saved_context = context;
    RecordedNote note = good;
    u32 track = context.recording.track;
    if (mode == 1) ++stock_context.pattern;
    if (mode == 2) note.pitch = 128;
    if (mode == 3) note.position = -241;
    if (mode == 4) note.length = stock_context.length + 1;
    if (mode == 8) track = 3;  // another instrument track
    if (mode == 9) track = 7;  // a track whose pattern cannot be edited
    if (mode == 10) track = 8;
    result = mode == 6 ? actions.replace_notes(context, track, &note, 1) : actions.insert_notes(context, track, &note, 1);
    actions.notify("done");
    actions.notify("duplicate");  // one notification per callback
    if (mode == 5) result += actions.insert_notes(context, track, &good, 1);
    if (mode == 7) result += actions.replace_notes(context, track, &good, 1);  // one write per callback
}
const extensions::Hooks first = extensions::Hooks().with_recordable_note_on(first_note)
                                                   .with_queued_control(observe_control);
const extensions::Hooks second = extensions::Hooks().with_recordable_note_on(second_note)
                                                    .with_queued_control(edit_control);
const extensions::Hooks deaf = extensions::Hooks().with_recordable_note_on(second_note);
// The guard owns the withholding claim: it answers before stock, and sees the press
// again afterwards like any claim's owner.
u32 guard_before, guard_after, guard_after_granted, guard_edits, guard_for;
bool guard_withhold, guard_accepted;
void guard_control(const extensions::Context& context, const extensions::Control& control,
                   const extensions::Actions& actions) {
    if (control.before_stock) {
        ++guard_before;
        guard_accepted = control.accepted;
        if (guard_for) actions.notify_for("press again", guard_for);
        else actions.notify("press again");
        actions.notify("duplicate");  // one popup per callback
        actions.notify_for("duplicate", 1000);
        // Only the permission it holds: no writes.
        guard_edits += actions.insert_notes(context, 0, &good, 1);
        if (guard_withhold) actions.withhold();
        return;
    }
    ++guard_after;
    const u32 posted = notices;
    actions.notify("after");
    guard_after_granted += notices != posted;
    actions.withhold();  // after stock's turn it does nothing
}
const extensions::Hooks guard = extensions::Hooks().with_queued_control(guard_control);
// Two claims on different keys. edit_notes needs the first (or any claim once
// set to 0); notify needs any claim its holder owns. The third withholds: Shift
// held, on page 48, key 6 (the guard's, once it joins the collection).
const extensions::Hooks motion_owner_hooks;
const extensions::MotionHooks reader_motion = {observe_motion, nullptr};
const extensions::MotionHooks writer_motion = {write_motion, nullptr};
u32 claim_keys[] = {50, 51, 6}, action_claims[] = {1u, 0, 0};
const ActionScope action_scopes[] = {ActionScope::claimed_control, ActionScope::claimed_control, ActionScope::motion};
const __UINT64_TYPE__ claim_chords[] = {0, 0, 0};
const ClaimCondition claim_conditions[] = {{{0}, 0, ClaimHold::any, ClaimHold::any, false, ClaimHold::any},
                                           {{0}, 0, ClaimHold::any, ClaimHold::any, false, ClaimHold::any},
                                           {{48}, 1, ClaimHold::held, ClaimHold::any, true, ClaimHold::any}};
const ExtensionRegistry tables = {claim_keys, 3, action_claims, 3, claim_chords, claim_conditions, action_scopes};
u32 collection_count = 3;
ExtensionEntry collection[] = {{"observer", 0, 0, &first, &reader_motion},
                               {"writer", 1u, action_edit_notes | action_notify, &second},
                               {"motion_writer", 0, action_monitor_input, &motion_owner_hooks, &writer_motion},
                               {"guard", 4u, action_notify, &guard}};
}
namespace opxy { namespace platform {
const ExtensionEntry* extension_collection(u32& count) { count = collection_count; return collection; }
const ExtensionRegistry& extension_registry() { return tables; }
const CheckpointBackend& extension_checkpoint_backend() { static const CheckpointBackend b = {}; return b; }
TrackPattern extension_pattern(u32 track) {
    return {stock_context.pattern, stock_context.length, stock_context.scale, track < 7};
}
RecordingContext extension_context(bool& p) { p = playing; return stock_context; }
i32 extension_position(u32) { return -12; }
u32 extension_scaled_delta(u32, u32 delta) { return delta << 8; }
i32 extension_collision_radius(u32) { return 180; }
bool replaced;
u32 extension_write(u32 track, const RecordedNote*, u32 count, bool replace) {
    ++writes; replaced = replace; written_track = track; return count;
}
void extension_notify(const char*, u32 bits) { ++notices; notice_bits = bits; }
u32 extension_page() { return stock_page; }
extensions::Motion extension_motion() { return {100, 200, 300, 500, true}; }
extensions::InputMonitor extension_input_monitor() { return {false, false, true}; }
bool extension_monitor_input(bool) { ++monitor_calls; return true; }
const LoopBackend& extension_loop_backend() { static const LoopBackend b = {}; return b; }
}}
void control(u32 key, bool accepted) {
    const extensions::Control event(key, false, accepted, true, 100);
    const ClaimState state = {0, false, false, false};
    extensions_queued_control(event, state);
}
void usb_ready(const usb::Registry&) {}
int main() {
    const auto combined = extensions::Hooks().with_usb_host_ready(usb_ready).with_context(nullptr)
        .with_recordable_note_on(first_note).with_selected_note_off(nullptr).with_recording_tick(nullptr)
        .with_input_activity(nullptr).with_queued_control(observe_control);
    CHECK(combined.usb_host_ready == usb_ready && reader_motion.motion == observe_motion);
    extensions_recordable_note_on(0, 60, 100);
    CHECK(order_count == 2 && order[0] == 1 && order[1] == 2 && observations == 1);
    extensions_recordable_note_on(7, 60, 100); CHECK(order_count == 2);
    // Only the claim owner acts: one write and one notification per callback.
    control(50, true);
    CHECK(writes == 1 && notices == 1 && result == 1 && written_track == 0);
    CHECK(saved.insert_notes(saved_context, 0, &good, 1) == 0);
    saved.notify("late"); CHECK(notices == 1);
    // Refused writes; notify is its own action, so each callback may still post.
    for (mode = 1; mode <= 4; ++mode) {
        control(50, true);
        CHECK(result == 0 && writes == 1 && notices == 1 + mode);
    }
    mode = 5;
    control(50, true);
    CHECK(result == 1 && writes == 2 && notices == 6 && !replaced);
    mode = 6;
    control(50, true);
    CHECK(result == 1 && writes == 3 && replaced);
    mode = 7;
    control(50, true);
    CHECK(result == 1 && writes == 4 && !replaced);
    // Writes reach any editable instrument track, not only the selected one.
    mode = 8;
    control(50, true);
    CHECK(result == 1 && writes == 5 && written_track == 3);
    for (mode = 9; mode <= 10; ++mode) {
        control(50, true);
        CHECK(result == 0 && writes == 5);
    }
    // Nothing is granted for a key stock did not accept or the extension does not claim.
    mode = 0; const u32 posted = notices;
    control(50, false);
    control(12, true);
    CHECK(result == 0 && writes == 5 && notices == posted);
    // Guard the generated registry at runtime as well as build time.
    initialized = false; entries = nullptr; collection[0].claims = 1u;
    extensions_recordable_note_on(0, 60, 100); CHECK(order_count == 2);
    initialized = false; collection[0].claims = 0; collection[0].actions = action_edit_notes;
    extensions_recordable_note_on(0, 60, 100); CHECK(order_count == 2);
    initialized = false; collection[0].actions = 0; collection[0].id = "writer";
    extensions_recordable_note_on(0, 60, 100); CHECK(order_count == 2);
    // A second claim, on key 51, grants the same actions with no runtime change.
    initialized = false; entries = nullptr; collection[0].id = "observer";
    collection[1].claims = 2u; action_claims[0] = 0;  // edit_notes: any claim its holder owns
    const u32 before = writes;
    control(50, true); CHECK(writes == before);
    control(51, true); CHECK(writes == before + 1);
    control(51, false); CHECK(writes == before + 1);
    const u32 before_notices = notices;
    extensions_motion();
    CHECK(motion_callbacks == 1 && monitor_calls == 1 && monitor_result && notices == before_notices);
    CHECK(!saved_motion.monitor_input(true));
    renew = false; extensions_motion();
    CHECK(motion_callbacks == 2 && monitor_calls == 2);  // Missing renewal releases the lease.
    initialized = false; collection[0].actions = action_monitor_input;
    extensions_motion(); CHECK(motion_callbacks == 2);  // Exclusive at runtime too.
    initialized = false; collection[0].actions = 0;
    // An action whose claim its holder lacks disables the collection.
    initialized = false; entries = nullptr; action_claims[0] = 1u;
    control(51, true); CHECK(writes == before + 1);

    // Claim conditions: one of the claim's pages (none: any), Shift and Record.
    const ClaimCondition anywhere = {{0}, 0, ClaimHold::any, ClaimHold::any, false, ClaimHold::any};
    const ClaimCondition pages = {{48, 12}, 2, ClaimHold::any, ClaimHold::any, false, ClaimHold::any};
    const ClaimCondition shifted = {{0}, 0, ClaimHold::held, ClaimHold::any, false, ClaimHold::any};
    const ClaimCondition plain = {{48}, 1, ClaimHold::released, ClaimHold::any, false, ClaimHold::any};
    CHECK(holds(anywhere, {3, true, true, false}) && holds(anywhere, {48, false, false, false}));
    CHECK(holds(pages, {48, false, false, false}) && holds(pages, {12, true, true, false}) && !holds(pages, {13, false, false, false}));
    CHECK(holds(shifted, {0, true, false, false}) && !holds(shifted, {0, false, false, false}));
    CHECK(holds(plain, {48, false, true, false}) && !holds(plain, {48, true, false, false}) && !holds(plain, {0, false, false, false}));
    // Record held or released, as Shift; both conditions together (Rec + Stop without Shift).
    const ClaimCondition recording = {{0}, 0, ClaimHold::any, ClaimHold::held, false, ClaimHold::any};
    const ClaimCondition idle = {{0}, 0, ClaimHold::any, ClaimHold::released, false, ClaimHold::any};
    const ClaimCondition rec_stop = {{0}, 0, ClaimHold::released, ClaimHold::held, false, ClaimHold::any};
    CHECK(holds(recording, {0, false, true, false}) && holds(recording, {48, true, true, false}) && !holds(recording, {0, false, false, false}));
    CHECK(holds(idle, {0, true, false, false}) && !holds(idle, {0, false, true, false}));
    CHECK(holds(rec_stop, {5, false, true, false}) && !holds(rec_stop, {5, true, true, false}) && !holds(rec_stop, {5, false, false, false}));
    CHECK(holds(anywhere, {0, false, true, false}) && holds(shifted, {0, true, true, false}));
    // BAR held or released (Bar tools' BAR + Play and Shift + Play).
    const ClaimCondition bar_menu = {{0}, 0, ClaimHold::any, ClaimHold::any, true, ClaimHold::held};
    const ClaimCondition shift_play = {{0}, 0, ClaimHold::held, ClaimHold::any, false, ClaimHold::released};
    CHECK(holds(bar_menu, {0, true, false, true}) && !holds(bar_menu, {0, false, false, false}));
    CHECK(holds(shift_play, {0, true, false, false}) && !holds(shift_play, {0, true, false, true}));
    CHECK(holds(anywhere, {0, false, false, true}));

    // A withholding claim: its owner decides before stock for a press, and the
    // release is paired. The claim's conditions must hold (page 48, Shift held).
    initialized = false; entries = nullptr;
    collection_count = 4; collection[1].claims = 1u;
    // The context carries the stock page selected.
    stock_page = 48; extensions_sync(); CHECK(current.page == 48);
    const u32 notices_before = notices;
    const ClaimState on = {48, true, false, false}, off_page = {0, true, false, false}, no_shift = {48, false, false, false};
    // The adapter passes accepted false: stock has not had the key yet.
    const extensions::Control press(6, true, false, false, 100);
    extensions::Control release = press; release.pressed = false;
    // Owner declines: stock gets the press, and the release. Its claim's actions are
    // granted (one popup), and the call says stock would take the key.
    guard_withhold = false;
    CHECK(!extensions_key_withheld(press, on) && guard_before == 1 && notices == notices_before + 1);
    CHECK(guard_accepted && guard_edits == 0 && notice_bits == 0x3f000000u);
    CHECK(!extensions_key_withheld(release, on) && guard_before == 1);
    // Owner withholds: stock gets neither, even if Shift and the page changed before the release.
    guard_withhold = true;
    CHECK(extensions_key_withheld(press, on) && guard_before == 2 && notices == notices_before + 2);
    CHECK(extensions_key_withheld(release, no_shift) && guard_before == 2);
    CHECK(!extensions_key_withheld(release, no_shift));  // paired once only
    // Conditions not met: the owner is not asked and stock gets it.
    CHECK(!extensions_key_withheld(press, off_page) && !extensions_key_withheld(press, no_shift) && guard_before == 2);
    extensions::Control other = press; other.key = 7;
    CHECK(!extensions_key_withheld(other, on) && guard_before == 2);
    // A withheld press stays owned until its release: another press of the key
    // first (a repeat) is withheld without asking the owner, so it can never
    // answer the owner's question, whatever the owner would say now.
    CHECK(extensions_key_withheld(press, on) && guard_before == 3);
    guard_withhold = false;
    CHECK(extensions_key_withheld(press, on) && extensions_key_withheld(press, off_page) && guard_before == 3);
    CHECK(extensions_key_withheld(release, on));
    CHECK(!extensions_key_withheld(press, on) && guard_before == 4 && !extensions_key_withheld(release, on));
    // A release ends ownership even while input is disabled, when stock takes it.
    guard_withhold = true;
    CHECK(extensions_key_withheld(press, on) && guard_before == 5);
    CHECK(!extensions_key_withheld(release, on, false));
    guard_withhold = false;
    CHECK(!extensions_key_withheld(press, on) && guard_before == 6 && !extensions_key_withheld(release, on));
    // Input disabled: a press is stock's to ignore, and nobody is asked.
    guard_withhold = true;
    CHECK(!extensions_key_withheld(press, on, false) && guard_before == 6);
    // The after-stock call reaches every owner as before: before_stock false, withhold
    // ignored, the claim's actions granted only when stock accepted the key.
    guard_withhold = true;
    CHECK(extensions_key_withheld(press, on));
    const u32 after = guard_after;
    extensions_queued_control(press, on);  // withheld: reported with accepted false
    CHECK(guard_after == after + 1 && guard_after_granted == 0);
    extensions::Control taken = press; taken.accepted = true;
    extensions_queued_control(taken, on);  // stock took it: the claim fires
    CHECK(guard_after == after + 2 && guard_after_granted == 1);
    extensions_queued_control(taken, no_shift);  // conditions not met: nothing granted
    CHECK(guard_after == after + 3 && guard_after_granted == 1);
    CHECK(extensions_key_withheld(release, on));  // the withheld press's release, still paired
    // Claims that do not withhold never go through this path: key 50's owner is not asked.
    extensions::Control record = press; record.key = 50;
    const u32 asked = guard_before, edits = writes;
    CHECK(!extensions_key_withheld(record, on) && guard_before == asked && writes == edits);
    // A withholding claim needs its holder to take queued_control.
    initialized = false; entries = nullptr;
    collection[3].hooks = &deaf;
    CHECK(!extensions_key_withheld(press, on) && guard_before == asked);
    collection[3].hooks = &guard;
    // Every key a claim may name can be withheld, up to the registry's 255.
    initialized = false; entries = nullptr;
    claim_keys[2] = 255;
    extensions::Control high = press; high.key = 255;
    extensions::Control high_release = high; high_release.pressed = false;
    CHECK(extensions_key_withheld(high, on) && extensions_key_withheld(high_release, on));
    claim_keys[2] = 6;

    // notify stays up half a second; notify_for passes binary32 seconds, clamped
    // to 250..5000 ms, whichever of the two comes first in a callback.
    initialized = false; entries = nullptr;
    guard_withhold = false;
    guard_for = 2000; const u32 for_before = notices;
    extensions_key_withheld(press, on);
    CHECK(notices == for_before + 1 && notice_bits == 0x40000188u);  // 2.0001 s
    guard_for = 1000; extensions_key_withheld(press, on); CHECK(notice_bits == 0x3f800188u);
    guard_for = 100; extensions_key_withheld(press, on); CHECK(notice_bits == 0x3e800188u);   // 0.25 s
    guard_for = 99999; extensions_key_withheld(press, on); CHECK(notice_bits == 0x40a001eau);  // 5 s
    for (u32 ms = 250; ms <= 5000; ms += 50) {
        // Within 0.01% of ms / 1000 s: compare against the exact quotient's bits.
        const u32 bits = seconds_bits(ms);
        const u32 exponent = (bits >> 23) - 127 + 23;  // value = mantissa * 2^(exponent - 46)
        const u32 mantissa = (bits & 0x7fffffu) | 0x800000u;
        // ms * 2^46 / 1000 == mantissa * 2^exponent, within 1 part in 10^4.
        const __UINT64_TYPE__ want = (static_cast<__UINT64_TYPE__>(ms) << 40) / 1000;
        const __UINT64_TYPE__ have = static_cast<__UINT64_TYPE__>(mantissa) << (exponent - 6);
        const __UINT64_TYPE__ gap = have > want ? have - want : want - have;
        CHECK(gap * 10000 <= want);
    }
    guard_for = 0;
    return 0;
}
