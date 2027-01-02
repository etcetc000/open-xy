#include <ExtensionRuntime.cpp>
#define CHECK(value) do { if (!(value)) return __LINE__; } while (false)
using namespace opxy;
using namespace opxy::platform;
namespace {
RecordingContext stock_context = {1, 2, 0, 7680, 3, 255, true, true};
bool playing = true;
u32 writes, notices, observations, order[16], order_count, result, mode, written_track;
u32 monitor_calls, motion_callbacks;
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
// Two claims on different keys. edit_notes needs the first (or any claim once
// set to 0); notify needs any claim its holder owns.
const extensions::Hooks motion_owner_hooks;
const extensions::MotionHooks reader_motion = {observe_motion, nullptr};
const extensions::MotionHooks writer_motion = {write_motion, nullptr};
u32 claim_keys[] = {50, 51}, action_claims[] = {0, 0, 0};
const ActionScope action_scopes[] = {ActionScope::claimed_control, ActionScope::claimed_control, ActionScope::motion};
const __UINT64_TYPE__ claim_chords[] = {0, 0};
const ExtensionRegistry tables = {claim_keys, 2, action_claims, 3, claim_chords, action_scopes};
ExtensionRecord collection[] = {
    {extension_kind, "observer", 0, 0, 0, &first, &reader_motion, 0, nullptr, nullptr, nullptr},
    {extension_kind, "writer", 1u, action_edit_notes | action_notify, 1u, &second, nullptr, 0, nullptr, nullptr, nullptr},
    {extension_kind, "motion_writer", 0, action_monitor_input, 0, &motion_owner_hooks, &writer_motion, 0, nullptr, nullptr, nullptr}};
const ExtensionRecord* const listed[] = {&collection[0], &collection[1], &collection[2]};
}
namespace opxy { namespace platform {
const ExtensionRecord* const* extension_collection(u32& count) { count = 3; return listed; }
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
void extension_notify(const char*) { ++notices; }
extensions::Motion extension_motion() { return {100, 200, 300, 500, true}; }
extensions::InputMonitor extension_input_monitor() { return {false, false, true}; }
bool extension_monitor_input(bool) { ++monitor_calls; return true; }
}}
void control(u32 key, bool accepted) {
    const extensions::Control event = {key, false, accepted, true, 100};
    extensions_queued_control(event);
}
void usb_ready(const usb::Registry&) {}
void input_basic() {}
void input_details(const extensions::InputActivity&) {}
void clear_rows() {
    for (ExtensionRow& row : own_rows) row = {};
    rows = own_rows; row_room = extension_rows;
}
// The rows the startup loader gives its extensions, after the built-in ones.
const ExtensionRecord* seen_running;
u32 seen;
void loaded_note(const extensions::Context&, const extensions::LiveNote&) {
    ++seen; order[order_count++] = 3; seen_running = sdkExtensionsRunning();
}
void loaded_control(const extensions::Context& context, const extensions::Control&, const extensions::Actions& actions) {
    result = actions.insert_notes(context, 0, &good, 1);
}
void reset_input() {}
void process_input(i32*) {}
void master_reset() {}
void master_prepare(Parameters) {}
void master_process(i32*, i32*) {}
void page_frame(i32, const i32*, const u8*) {}
void page_reset() {}
void page_parameter(u32) {}
// Master processors: any number, each with a name of its own in projects and an artwork file of its own.
int loaded_master() {
    using namespace master_processor;
    const extensions::Hooks hooks;
    master::Processor audio = {"filter", master_reset, master_prepare, master_process};
    const Display page = {page_frame, page_reset, page_parameter};
    const Parameter parameters[9] = {};
    Registration one = {"one", &audio, parameters, 1, &page}, two = {"two", &audio, parameters, 1, &page};
    initialized = false;
    clear_rows();
    const char* other;
    const ExtensionRecord first = {extension_kind, "first", 0, 0, 0, &hooks, nullptr, 0, nullptr, &one, "one.svg"};
    ExtensionRecord next = {extension_kind, "next", 0, 0, 0, &hooks, nullptr, 0, nullptr, &two, "one.svg"};
    CHECK(sdkExtensionsHold(4, &first, &other) && !sdkExtensionsMaster(4));  // held: not yet
    CHECK(!sdkExtensionsHold(5, &next, &other) && same_text(other, "first"));
    next.artwork = "two.svg"; two.id = "one";
    CHECK(!sdkExtensionsHold(5, &next, &other) && same_text(other, "first"));
    two.id = "two"; next.artwork = nullptr; CHECK(!sdkExtensionsHold(5, &next, &other) && !other);
    next.artwork = "two.svg"; two.parameterCount = 9; CHECK(!sdkExtensionsHold(5, &next, &other) && !other);
    two.parameterCount = 1; audio.label = "sixteen letters!"; CHECK(!sdkExtensionsHold(5, &next, &other) && !other);
    audio.label = "filter"; audio.process = nullptr; CHECK(!sdkExtensionsHold(5, &next, &other) && !other);
    audio.process = master_process; CHECK(sdkExtensionsHold(5, &next, &other));
    sdkExtensionsActivate(5);
    CHECK(!sdkExtensionsMaster(0) && !sdkExtensionsMaster(4) && sdkExtensionsMaster(5) == &two && !sdkExtensionsMaster(extension_rows));
    sdkExtensionsActivate(4); CHECK(sdkExtensionsMaster(4) == &one);
    // One of the build's own that can't run is left out alone: its extension and the others go on.
    static Registration broken = {"one", nullptr, nullptr, 0, nullptr};
    collection[1].master = &broken; collection[1].artwork = "broken.svg"; initialized = false;
    clear_rows();
    CHECK(sdkExtensionsBuiltIn() == 3 && active_count == 3 && !sdkExtensionsMaster(1));
    CHECK(sdkExtensionsHold(4, &first, &other));  // nor does it hold the name
    collection[1].master = nullptr; collection[1].artwork = nullptr; initialized = false;
    return 0;
}
// Drumline's second page: the hooks see the active extension's, built in or from a file, and there is one.
int loaded_page() {
    static const extensions::Hooks hooks;  // the built-in row keeps its address
    const DrumlinePage* const page = reinterpret_cast<const DrumlinePage*>(&hooks);  // never read here
    clear_rows();
    collection[0].page = page; initialized = false; sdk_extension_parts = {};
    CHECK(sdkExtensionsBuiltIn() == 3 && sdk_extension_parts.page == page && !sdk_extension_parts.live);
    const char* other;
    const ExtensionRecord first = {extension_kind, "first", 0, 0, 0, &hooks, nullptr, 0, nullptr, nullptr, nullptr, page};
    const ExtensionRecord next = {extension_kind, "next", 0, 0, 0, &hooks, nullptr, 0, nullptr, nullptr, nullptr, page};
    CHECK(!sdkExtensionsHold(3, &first, &other) && same_text(other, collection[0].id));
    collection[0].page = nullptr; initialized = false; sdk_extension_parts = {};
    clear_rows();
    CHECK(sdkExtensionsBuiltIn() == 3 && !sdk_extension_parts.page);
    CHECK(sdkExtensionsHold(3, &first, &other) && !sdk_extension_parts.page);  // held: not yet
    CHECK(!sdkExtensionsHold(4, &next, &other) && same_text(other, "first"));
    sdkExtensionsActivate(3); CHECK(sdk_extension_parts.page == page);
    return 0;
}
// A Sample Studio's editor and player, as a page: from one extension, and only once it is active.
int loaded_studio() {
    const extensions::Hooks hooks;
    const auto* const editor = reinterpret_cast<const studio::Editor*>(&hooks);  // neither read here
    const auto* const player = reinterpret_cast<const studio::Player*>(&hooks);
    clear_rows();
    initialized = false; sdk_extension_parts = {};
    CHECK(sdkExtensionsBuiltIn() == 3 && !sdk_extension_parts.editor && !sdk_extension_parts.player);
    const char* other;
    const ExtensionRecord first = {extension_kind, "first", 0, 0, 0, &hooks, nullptr, 0, nullptr, nullptr, nullptr, nullptr, editor, player};
    const ExtensionRecord next = {extension_kind, "next", 0, 0, 0, &hooks, nullptr, 0, nullptr, nullptr, nullptr, nullptr, editor, player};
    CHECK(sdkExtensionsHold(3, &first, &other) && !sdk_extension_parts.editor);  // held: not yet
    CHECK(!sdkExtensionsHold(4, &next, &other) && same_text(other, "first"));
    sdkExtensionsActivate(3); CHECK(sdk_extension_parts.editor == editor && sdk_extension_parts.player == player);
    return 0;
}
// The live input processor and the input monitor of files: one of each, and only once its file is active.
int loaded_input() {
    const extensions::Hooks hooks;
    const LiveInput live = {nullptr, reset_input, nullptr, process_input}, broken = {nullptr, reset_input, nullptr, nullptr};
    static const char* const choices[] = {"off", "auto"};
    static const extensions::InputMonitorText text = {"tilt", {choices[0], choices[1]}, "idle", "live", "failed"};
    const extensions::MotionHooks motion = {write_motion, &text};
    collection[2].actions = 0; collection[2].motion = nullptr;  // no built-in input monitor
    initialized = false; sdk_extension_parts = {};
    clear_rows();
    const char* other;
    ExtensionRecord tuner = {extension_kind, "tuner", 0, 0, 0, &hooks, nullptr, 0, &live, nullptr, nullptr};
    ExtensionRecord tilt = {extension_kind, "tilt", 0, action_monitor_input, 0, &hooks, &motion, 0, nullptr, nullptr, nullptr};
    CHECK(!extensions_live_input() && !extensions_monitor_owner());
    CHECK(sdkExtensionsHold(3, &tuner, &other) && sdkExtensionsHold(4, &tilt, &other));
    CHECK(!extensions_live_input() && !extensions_monitor_owner() && !extensions_monitor_text());
    ExtensionRecord late = {extension_kind, "late", 0, 0, 0, &hooks, nullptr, 0, &live, nullptr, nullptr};
    CHECK(!sdkExtensionsHold(5, &late, &other) && same_text(other, "tuner"));
    late.live = &broken; CHECK(!sdkExtensionsHold(5, &late, &other) && !other);
    // A refused file leaves nothing behind, and its place goes to the next.
    sdkExtensionsRelease(3); late.live = &live;
    CHECK(!extensions_live_input() && sdkExtensionsHold(5, &late, &other));
    sdkExtensionsActivate(5); CHECK(extensions_live_input() == &live);
    const u32 calls = motion_callbacks;
    extensions_motion(); CHECK(motion_callbacks == calls);
    sdkExtensionsActivate(4);
    CHECK(same_text(extensions_monitor_owner(), "tilt") && extensions_monitor_text() == &text);
    extensions_motion(); CHECK(motion_callbacks == calls + 1);
    return 0;
}
int loaded_rows() {
    const extensions::Hooks hooks = extensions::Hooks().with_recordable_note_on(loaded_note).with_queued_control(loaded_control);
    ExtensionRecord loaded = {extension_kind, "loaded", 1u, action_edit_notes, 1u, &hooks, nullptr, 0, nullptr, nullptr, nullptr};
    const char* other;
    initialized = false;
    CHECK(sdkExtensionsBuiltIn() == 3);  // the built-in writer holds the second claim
    // Held: its claims are taken, and nothing reaches it until it is active, after the built-in ones.
    CHECK(sdkExtensionsHold(3, &loaded, &other) && !other);
    order_count = 0;
    extensions_recordable_note_on(0, 60, 100); CHECK(order_count == 2 && !seen);
    const u32 before = writes;
    control(50, true); CHECK(writes == before);
    // A row is given once, and the later of two that clash is refused, by name.
    ExtensionRecord late = {extension_kind, "late", 1u, 0, 0, &hooks, nullptr, 0, nullptr, nullptr, nullptr};
    CHECK(!sdkExtensionsHold(3, &late, &other) && !other);
    CHECK(!sdkExtensionsHold(4, &late, &other) && same_text(other, "loaded"));
    late.claims = 2u; CHECK(!sdkExtensionsHold(4, &late, &other) && same_text(other, "writer"));
    late.claims = 0; late.id = "writer"; CHECK(!sdkExtensionsHold(4, &late, &other) && same_text(other, "writer"));
    late.id = "late"; late.motion = &writer_motion; late.actions = action_monitor_input;
    CHECK(!sdkExtensionsHold(4, &late, &other) && same_text(other, "motion_writer"));
    // Records this build can't run: another kind, an unknown claim or action, no callbacks, too many rows.
    late.actions = 0; late.kind = 4; CHECK(!sdkExtensionsHold(4, &late, &other) && !other);
    late.kind = extension_kind; late.claims = 4u; CHECK(!sdkExtensionsHold(4, &late, &other) && !other);
    late.claims = 0; late.actions = 8u; CHECK(!sdkExtensionsHold(4, &late, &other) && !other);
    late.actions = 0; late.hooks = nullptr; CHECK(!sdkExtensionsHold(4, &late, &other) && !other);
    late.hooks = &hooks; CHECK(!sdkExtensionsHold(extension_rows, &late, &other) && !other);
    // The loader brings room for its own, however many: the rows there are move with it.
    static ExtensionRow room[1000];
    sdkExtensionsGrow(room, 1000);
    late.id = "last"; CHECK(sdkExtensionsHold(999, &late, &other) && !sdkExtensionsHold(1000, &late, &other));
    CHECK(room[1].active && sdkExtensionsRelease(999));
    CHECK(sdkExtensionsHold(5, &late, &other));  // a row left empty before it changes nothing
    // Only held rows are gone over, in their order, whichever was held first.
    ExtensionRecord far = {extension_kind, "far", 0, 0, 0, &hooks, nullptr, 0, nullptr, nullptr, nullptr};
    ExtensionRecord between = far; between.id = "between";
    CHECK(sdkExtensionsHold(998, &far, &other) && sdkExtensionsHold(500, &between, &other));
    const u32 places[] = {1, 2, 3, 4, 6, 501, 999, 0};
    u32 place = 0;
    for (u32 expected : places) CHECK((place = sdkExtensionsNext(place)) == expected);
    CHECK(sdkExtensionsRelease(500) && sdkExtensionsNext(6) == 999);
    CHECK(sdkExtensionsRelease(998) && !sdkExtensionsNext(6) && sdkExtensionsRelease(998));
    sdkExtensionsActivate(3);
    order_count = 0;
    extensions_recordable_note_on(0, 60, 100);
    CHECK(order_count == 3 && order[2] == 3 && seen == 1 && seen_running == &loaded && !sdkExtensionsRunning());
    control(50, true); CHECK(writes == before + 1);
    // Refused before it was active: its row and claims are free again.
    CHECK(sdkExtensionsRelease(5) && sdkExtensionsHold(5, &late, &other));
    CHECK(!sdkExtensionsRelease(3));  // it runs: nothing changes
    order_count = 0; extensions_recordable_note_on(0, 60, 100); CHECK(order_count == 3);
    return 0;
}
int main() {
    const auto combined = extensions::Hooks().with_usb_host_ready(usb_ready).with_context(nullptr)
        .with_recordable_note_on(first_note).with_selected_note_off(nullptr).with_recording_tick(nullptr)
        .with_input_activity(nullptr).with_queued_control(observe_control);
    CHECK(combined.usb_host_ready == usb_ready && reader_motion.motion == observe_motion);
    const auto cleared = combined.with_input_activity(input_basic).with_input_activity(input_details)
        .with_input_activity(nullptr);
    CHECK(!cleared.input_activity && !cleared.input_activity_details && cleared.usb_host_ready == usb_ready);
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
    initialized = false; collection[0].claims = 1u;
    extensions_recordable_note_on(0, 60, 100); CHECK(order_count == 2);
    initialized = false; collection[0].claims = 0; collection[0].actions = action_edit_notes;
    extensions_recordable_note_on(0, 60, 100); CHECK(order_count == 2);
    initialized = false; collection[0].actions = 0; collection[0].id = "writer";
    extensions_recordable_note_on(0, 60, 100); CHECK(order_count == 2);
    // A second claim, on key 51, grants the same actions with no runtime change.
    initialized = false; collection[0].id = "observer";
    collection[1].claims = 2u; collection[1].editClaims = 0;  // edit_notes: any claim its holder owns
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
    initialized = false; collection[1].editClaims = 1u;
    control(51, true); CHECK(writes == before + 1);
    collection[1].editClaims = 0; action_claims[1] = 1u;
    initialized = false; control(51, true); CHECK(writes == before + 1);
    action_claims[1] = 0;
    if (const int line = loaded_rows()) return line;
    if (const int line = loaded_page()) return line;
    if (const int line = loaded_studio()) return line;
    const int input = loaded_input();
    return input ? input : loaded_master();
}
