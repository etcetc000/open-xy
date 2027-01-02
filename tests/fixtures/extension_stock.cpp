// The runtime and the 1.2.1 adapter end to end, with stock doubles at their mapped
// addresses and the SDK's probe extension (tests/fixtures/extension_probe) subscribed.
#include <ExtensionRuntime.cpp>
#include <extension_probe.cpp>
#include <extension_collection.cpp>
#include <ExtensionStock.cpp>
#include <InputMonitorStock.cpp>
opxy::u32 sdk_live_input_option_bits() { return 0; }
#include <ExtensionLoop.cpp>
void sdk_live_input_publish() {}
// Default to stock input. A page can redirect a live preview to a track and pitch.
static opxy::u32 preview_route;
static const void* offered_event;
opxy::u32 sdk_control_key_offer(opxy::u32, opxy::u32, opxy::u32, const void* event) { offered_event = event; return preview_route; }
opxy::u32 sdk_control_track_key(const opxy::u32*) { return 0; }
opxy::u32 sdk_control_record_key(const opxy::u32*) { return 0; }

void (*sdk_control_activity)(opxy::u32, opxy::u32, opxy::u32, bool) = nullptr;

#define CHECK(value) do { if (!(value)) return __LINE__; } while (false)
opxy::u32 stock_gui_role() { return 1; }
using namespace opxy;
using namespace opxy::platform;
namespace {
u32 project_id = 1, selected = 0, input_enabled = 1, screen = 0;
u32 project_loading, input_source, monitor_active, monitor_writes, monitoring_disabled;
u32 live_monitor_word;
i16 motion_axes[3] = {100, -200, 300};
u32 pattern_id = 2, track_length = 16, scale = 3, quantization = 0;
i32 position = 0;
u32 playing = 0, counting = 0, held_record = 0, recorder_mode = 0, recorder_alt = 0;
u32 other_held = 0, shift = 0, selected_page = 0, bar_down = 0, bar_lock = 0;
extensions::Time clock_time;
alignas(4) unsigned char pattern_notes[0x788];
u32 on_calls, off_calls, tick_calls, loop_calls, stop_calls, event_calls, writes, publishes, popups, resets, undos;
u32 popup_bits = 0x3f000000u;  // the display time the next popup must carry
u32 machine_activity_calls, machine_track, machine_pitch, machine_velocity;
bool machine_pressed;
void machine_activity(u32 track, u32 pitch, u32 velocity, bool pressed) {
    ++machine_activity_calls; machine_track=track; machine_pitch=pitch; machine_velocity=velocity; machine_pressed=pressed;
}
u32 args[11]; const void* last_event;
RecordedNote inserted[120];
i32 last_radius;
bool failed, consume_record, reject_note, step_entry;

// Any instrument track has a pattern; writes may target another than the selected one.
u32 last_track, last_delta;
u32 get_pattern(u32 t) { failed |= t >= 8; last_track = t; return pattern_id; }
// The sequencer view reads all 16 tracks; writes stay on instrument tracks (get_pattern).
u32 get_length(u32 t) { failed |= t >= 16; return track_length; }
u32 get_scale(u32 t) { failed |= t >= 16; return scale; }
u32 shown_bar = 0, bar_count = 4, refreshed = 0;
unsigned char follow = 1;
u32 get_shown(u32 t) { failed |= t >= 16; return shown_bar; }
u32 get_bars(u32 t) { failed |= t != selected; return bar_count; }
void show_bar(u32 t, u32 bar) { failed |= t != selected || bar >= bar_count; shown_bar = bar; }
Address bar_view() { return 0x1234; }
void refresh_bar(Address view, u32 bar) { failed |= view != 0x1234 || bar != shown_bar; ++refreshed; }
alignas(4) unsigned char track_objects[16][0x290];
u32 get_quantization(u32 t) { failed |= t != selected; return quantization; }
i32 get_position(u32 controller, u32 t) {
    failed |= controller != 0x860c6adc || t != selected;
    return position;
}
u32 scaled_delta(u32 t, u32 delta) { failed |= t != selected; return scale == 5 ? delta / 2 : delta; }
u32 shift_down() { return shift; }
u32 key_down(u32 key) { return (other_held && key == other_held) || (bar_down && key == 25); }
void get_clock(extensions::Time* out) { *out = clock_time; }
u32 get_input(u32 project,u32 track,u32 index) {
    failed |= project != 0x86bd027c || track != 12 || index != 0;
    return input_source;
}
u32 get_monitor() { return monitor_active; }
void set_monitor(u32 value) { monitor_active = value; ++monitor_writes; }
u32 monitor_disabled(u32 source) { failed |= source != 0; return monitoring_disabled; }
void live_monitor_set(u32 base,u32 track,u32 index,i32 value) {
    failed |= base != 0x86bd027c || track != 12 || index != 57; live_monitor_word = static_cast<u32>(value);
}
void forward_loop(u32 controller, u32 elapsed) {
    failed |= controller != 0x860c6adc || elapsed != 17; ++loop_calls;
}
void forward_tick(u32 state, u32 delta) {
    failed |= state != 0x860c072c; last_delta = delta; ++tick_calls;
}
void forward_stop(u32 controller) { failed |= controller != 0x860c6adc; ++stop_calls; }
// Stock's held-key record, which the bar menu's claimed Play and a held-back
// BAR press reach directly, and its press dispatch, which gets that BAR press
// at BAR's release.
u32 held_keys, replays;
void key_held(const u32* e) { failed |= !e[1] || (e[0] != 51 && e[0] != 25); ++held_keys; }
void replay(const u32* e) { failed |= !e[1] || e[0] != 25 || e[2] != 123 || e[3] != 456; ++replays; }
void forward_event(const u32* e) {
    ++event_calls;
    if (!input_enabled) return;
    if (e[0] == 50 && !consume_record && !shift) held_record = e[1] != 0;
    if (e[0] == 51 && e[1]) playing = 1;
    if (e[0] == 52 && e[1]) playing = counting = 0;
}
void forward_on(u32 a0,u32 a1,u32 a2,u32 a3,u32 a4,u32 a5,u32 a6,u32 a7,u32 a8,u32 a9,u32 a10,const void* e) {
    const u32 a[] = {a0,a1,a2,a3,a4,a5,a6,a7,a8,a9,a10};
    for (u32 i=0;i<11;++i) args[i]=a[i];
    last_event=e; ++on_calls;
    if (!reject_note) sdk_extensions_note_accepted(a1,a2);
}
void accepted_note(u32, u32) {}
// Whether track 4 has a player on, and one that routes its notes itself.
u32 player_on, player_routes;
u32 has_player(u32 track) { failed |= track != 3; return player_on; }
u32 routes_player(u32 track) { failed |= track != 3; return player_routes; }
u32 steps_held() { return step_entry; }
void forward_off(u32 a0,u32 a1,u32 a2,u32 a3,u32 a4,const void* e) {
    args[0]=a0; args[1]=a1; args[2]=a2; args[3]=a3; args[4]=a4;
    last_event=e; ++off_calls;
}
unsigned char* container(u32 t, u32 mode) { failed |= t >= 8 || mode != 0; last_track = t; return pattern_notes; }
void undo_reset(u32 controller) { failed |= controller != 0x860c6adc; ++resets; }
void undo_snapshot(u32 controller,u32 t) {
    failed |= controller != 0x860c6adc || t != last_track || resets != undos + 1; ++undos;
}
notes::Container& pattern() { return *reinterpret_cast<notes::Container*>(pattern_notes); }
// A valid stock list holding `filled` notes, the first `held` of them still recording.
void fill_pattern(u32 filled, u32 held = 0) {
    notes::Container& list = pattern();
    for (u32 i = 0; i < notes::capacity; ++i) {
        list.slots[i].previous = i < filled ? static_cast<i16>(i) - 1 : -1;
        list.slots[i].next = i + 1 < notes::capacity && i + 1 != filled ? static_cast<i16>(i + 1) : -1;
        list.slots[i].note = {static_cast<i32>(i) * 10, 10, 40, 50, static_cast<u8>(i < held ? notes::held_flag : 0), 0};
    }
    list.head = filled ? 0 : -1; list.tail = filled ? static_cast<i16>(filled - 1) : -1;
    list.free = filled < notes::capacity ? static_cast<i16>(filled) : -1;
    list.count = static_cast<i16>(filled);
}
// Stock insertion itself is qualified separately against authenticated firmware.
// Here the boundary double appends to the list, rejects at capacity and checks
// transaction/payloads.
__UINT64_TYPE__ insert(void* c, const PatternNote* note, i32 radius) {
    failed |= c != pattern_notes || resets != undos || undos == 0 || note->flags != 0;
    notes::Container& list = pattern();
    if (list.count == 120 || list.free < 0) return 0xffffull << 32;
    const i16 slot = list.free;
    list.free = list.slots[slot].next;
    list.slots[slot] = {list.tail, -1, *note};
    if (list.tail >= 0) list.slots[list.tail].next = slot; else list.head = slot;
    list.tail = slot; ++list.count;
    inserted[writes++ % 120] = {note->position,note->length,note->pitch,note->velocity};
    last_radius=radius;
    return static_cast<__UINT64_TYPE__>(slot) << 32;
}
void publish(u32 t) { failed |= t != last_track; ++publishes; }
void popup(const char* text,u32 a,u32 b,u32 duration) {
    const char expected[]="probed";
    for (u32 i=0;i<sizeof(expected);++i) failed |= text[i]!=expected[i];
    failed |= a!=1 || b || duration!=popup_bits; ++popups;
}
void key(u32 key, bool pressed, u32 elapsed=50000) {
    clock_time += elapsed;
    const u32 event[4]={key, pressed ? 100u : 0u, 123, 456};
    failed |= sdk_extensions_key_queue(event) != 0x08023c78;
}
void record() { key(50,true); key(50,false); }
void play() { key(51,true); key(51,false); }
void note(u32 pitch=60,u32 velocity=87) {
    sdk_extensions_live_note_on(0x860c6adc,selected,pitch,0xffffffffu,0xffffffffu,velocity,0,1,123,456,33,nullptr);
}
void advance(u32 delta) { sdk_extensions_recorder_tick(0x860c072c,delta); }
void release(u32 pitch=60) { sdk_extensions_live_note_off(0x860c6adc,selected,pitch,1,2,nullptr); }
}

namespace opxy { namespace platform {
Address host_stock_address(Address address) {
    switch (address) {
        case 0x840a0524: return reinterpret_cast<Address>(&project_id);
        case 0x840a0528: return reinterpret_cast<Address>(&project_loading);
        case 0x86bd4ec0: return reinterpret_cast<Address>(&live_monitor_word);
        case 0x8d5acea8: return reinterpret_cast<Address>(&live_monitor_set);
        case 0x08037ba0: return reinterpret_cast<Address>(motion_axes);
        case 0x8d4db490: return reinterpret_cast<Address>(&get_monitor);
        case 0x8d4db4a4: return reinterpret_cast<Address>(&set_monitor);
        case 0x8d4dc450: return reinterpret_cast<Address>(&monitor_disabled);
        case 0x8d5ac910: return reinterpret_cast<Address>(&get_input);
        case 0x840a0534: return reinterpret_cast<Address>(&selected);
        case 0x08023c48: return reinterpret_cast<Address>(&input_enabled);
        case 0x8400b9d0: return reinterpret_cast<Address>(&screen);
        case 0x84039230: return reinterpret_cast<Address>(&selected_page);
        case 0x860c9b39: return reinterpret_cast<Address>(&playing);
        case 0x860c9b3a: return reinterpret_cast<Address>(&counting);
        case 0x860c9b3c: return reinterpret_cast<Address>(&held_record);
        case 0x860c072c: return reinterpret_cast<Address>(&recorder_mode);
        case 0x860c072d: return reinterpret_cast<Address>(&recorder_alt);
        case 0x8d586014: return reinterpret_cast<Address>(&get_pattern);
        case 0x8d586800: return reinterpret_cast<Address>(&get_length);
        case 0x8d586b50: return reinterpret_cast<Address>(&get_scale);
        case 0x8d586c8c: return reinterpret_cast<Address>(&get_quantization);
        case 0x8d592a94: return reinterpret_cast<Address>(&get_position);
        case 0x8d5950e0: return reinterpret_cast<Address>(&scaled_delta);
        case 0x8d51f184: return reinterpret_cast<Address>(&shift_down);
        case 0x8d5b7d7c: return reinterpret_cast<Address>(&key_down);
        case 0x8d5be3a0: return reinterpret_cast<Address>(&get_clock);
        case 0x8d5986b8: return reinterpret_cast<Address>(&forward_loop);
        case 0x8d590b0a: return reinterpret_cast<Address>(&forward_tick);
        case 0x8d591964: return reinterpret_cast<Address>(&forward_stop);
        case 0x8c0b5d58: return reinterpret_cast<Address>(&forward_event);
        case 0x8d5b8100: return reinterpret_cast<Address>(&key_held);
        case 0x8c0b5b10: return reinterpret_cast<Address>(&replay);
        case 0x0801ec09: return reinterpret_cast<Address>(&bar_lock);
        case 0x8d595738: return reinterpret_cast<Address>(&forward_on);
        case 0x8d57f29c: return reinterpret_cast<Address>(&has_player);
        case 0x8d57f260: return reinterpret_cast<Address>(&routes_player);
        case 0x8d5b7d54: return reinterpret_cast<Address>(&accepted_note);
        case 0x8d5b7e34: return reinterpret_cast<Address>(&steps_held);
        case 0x8d595420: return reinterpret_cast<Address>(&forward_off);
        case 0x8d5875c8: return reinterpret_cast<Address>(&container);
        case 0x8d591930: return reinterpret_cast<Address>(&undo_reset);
        case 0x8d593c18: return reinterpret_cast<Address>(&undo_snapshot);
        case 0x8d58f24c: return reinterpret_cast<Address>(&insert);
        case 0x8d587668: return reinterpret_cast<Address>(&publish);
        case 0x8d549168: return reinterpret_cast<Address>(&popup);
        case 0x8d585fb4: return reinterpret_cast<Address>(&get_shown);
        case 0x8d585fe4: return reinterpret_cast<Address>(&get_bars);
        case 0x8d587458: return reinterpret_cast<Address>(&show_bar);
        case 0x8d54b438: return reinterpret_cast<Address>(&bar_view);
        case 0x8d54addc: return reinterpret_cast<Address>(&refresh_bar);
        case 0x860c9b50: return reinterpret_cast<Address>(&follow);
    }
    const Address objects = 0x860c6adc + 0x108;
    if (address >= objects && address < objects + sizeof(track_objects))
        return reinterpret_cast<Address>(&track_objects[0][0]) + (address - objects);
    static const u32 factors[16] = {5040, 3360, 2240, 1680, 1260, 840, 560, 420, 336, 280, 240, 210, 210, 140, 105, 105};
    if (address >= 0x840aa47c && address < 0x840aa4bc) return reinterpret_cast<Address>(factors) + (address - 0x840aa47c);
    static const u32 ratios[32]={3,1,2,1,4,3,1,1,3,4,1,2,1,3,1,4,1,5,1,6,1,7,1,8,1,9,1,12,1,16,1,32};
    if (address>=0x840a36e0 && address<0x840a3760) return reinterpret_cast<Address>(ratios)+(address-0x840a36e0);
    __builtin_trap();
}
}}

namespace opxy { namespace platform { namespace stock_browser { namespace detail {
bool open(Session&, Row*, u32, const char*, const char* const*, u32, Callbacks, i32) { return false; }
}}}}

using extensions::probe::seen;
using extensions::probe::command;
using extensions::probe::written;
using extensions::probe::guard;
using extensions::probe::confirming;

int main() {
    input_monitor::automatic = 1;
    fill_pattern(0);
    sdk_control_activity = machine_activity;
    // The controller update forwards and refreshes the context.
    sdk_extensions_controller_update(0x860c6adc,17); CHECK(loop_calls==1 && seen.contexts>=1);
    const extensions::RecordingContext& c = seen.context.recording;
    CHECK(c.project==1 && c.pattern==2 && c.track==0 && c.length==16*480 && c.scale==3);
    CHECK(c.editable && c.recordable && !seen.context.playing);
    CHECK(seen.motions == 1 && seen.motion.x == 100 && seen.motion.y == -200 && seen.motion.z == 300);
    CHECK(seen.motion.valid && seen.motion.time == clock_time && seen.monitor.available && !monitor_writes);

    // Live input is forwarded unchanged; while stopped it is only activity.
    note(64,91);
    const u32 expected[]={0x860c6adc,0,64,0xffffffffu,0xffffffffu,91,0,1,123,456,33};
    for (u32 i=0;i<11;++i) CHECK(args[i]==expected[i]);
    CHECK(on_calls==1 && seen.activity==1 && seen.notes_on==0);
    CHECK(seen.activity_details==1 && seen.input.track==0 && seen.input.pitch==64 && seen.input.velocity==91 && seen.input.pressed);
    CHECK(machine_activity_calls==1 && machine_track==0 && machine_pitch==64 && machine_velocity==91 && machine_pressed);
    release(64); CHECK(off_calls==1 && seen.notes_off==1 && seen.off.pitch==64);
    CHECK(seen.activity_details==2 && seen.input.track==0 && seen.input.pitch==64 && seen.input.velocity==0 && !seen.input.pressed);
    CHECK(machine_activity_calls==2 && machine_pitch==64 && machine_velocity==0 && !machine_pressed);

    preview_route=0x103u | (77u << 16);
    note(64,98);
    CHECK(args[1]==3 && args[2]==76 && args[5]==98 && args[10]==0 && !last_event);
    release(64);
    CHECK(args[1]==3 && args[2]==76 && args[4]==0 && !last_event);
    CHECK(seen.notes_on==0 && seen.notes_off==1);
    // With a player on, the redirected key goes through it, still not recordable.
    player_on=1; note(64,98); CHECK(args[1]==3 && args[10]==2); release(64); CHECK(args[4]==2);
    player_routes=1; note(64,98); CHECK(args[10]==10); release(64); CHECK(args[4]==2);
    player_on=player_routes=0; CHECK(seen.notes_on==0);
    preview_route=0x103u | (1u << 16);
    note(12,90); CHECK(args[2]==0);
    release(12); CHECK(args[2]==0);
    preview_route=0;

    // Playing: an accepted live onset on the selected track is recordable, with
    // stock's position and its scale's collision radius.
    play(); CHECK(seen.context.playing);
    position=123; note(60,87);
    CHECK(seen.notes_on==1 && seen.note.pitch==60 && seen.note.velocity==87);
    CHECK(seen.note.position==123 && seen.note.collision_radius==180);
    // Rejected notes, step entry, sequencer calls and other tracks are not.
    reject_note=true; note(); reject_note=false;
    step_entry=true; note(); step_entry=false;
    sdk_extensions_note_accepted(selected,60);
    const unsigned char midi[8]={0x97,72,80};
    sdk_extensions_live_note_on(0x860c6adc,7,72,1,2,80,3,4,5,6,7,midi+4); CHECK(offered_event==midi+4);
    sdk_extensions_live_note_off(0x860c6adc,7,72,1,2,midi+4); CHECK(offered_event==midi+4);
    sdk_extensions_live_note_on(0x860c6adc,7,72,1,2,80,3,4,5,6,7,nullptr); CHECK(!offered_event);
    CHECK(seen.notes_on==1);
    CHECK(seen.input.track==7 && seen.input.pitch==72 && seen.input.velocity==80 && seen.input.pressed);
    // A step or sample recorder workflow leaves the pattern editable, not recordable.
    recorder_mode=1; sdk_extensions_controller_update(0x860c6adc,17);
    CHECK(c.editable && !c.recordable); note(); CHECK(seen.notes_on==1);
    recorder_mode=0; sdk_extensions_controller_update(0x860c6adc,17);

    // Recorder ticks forward unchanged and reach the probe scaled to Q8.
    advance(60); CHECK(tick_calls==1 && last_delta==60 && seen.ticks==1 && seen.tick.delta_q8==(60u<<8) && !seen.tick.discontinuity);
    advance(0x00800000u); CHECK(seen.tick.discontinuity && seen.tick.delta_q8==0);

    // Stop forwards, and the context sees it within the same update.
    playing=counting=0; sdk_extensions_stop(0x860c6adc); CHECK(stop_calls==1 && !seen.context.playing);

    // Queued keys: stock's own handling first, then the event with the clock's time.
    record(); CHECK(seen.control.key==50 && !seen.control.pressed && seen.control.accepted);
    CHECK(seen.control.unmodified && seen.control.time==clock_time && event_calls==4);
    key(10,true); CHECK(seen.control.key==10 && seen.control.accepted);
    CHECK(!seen.control.shift);
    // The probe also holds bar_menu: Play with BAR held. It is asked before
    // stock; guarded, it withholds the press and its release (stock sees
    // neither; the probe gets both afterwards, not accepted). Unguarded, or
    // without BAR held, Play is stock's.
    {
        const u32 events = event_calls, asked = seen.asked, started = playing;
        bar_down=1; key(51,true);
        CHECK(seen.asked==asked+1 && event_calls==events+1 && playing);
        key(51,false); playing=started; CHECK(event_calls==events+2);
        guard=true; popup_bits=0x40000188u; const u32 shown=popups;
        key(51,true); CHECK(seen.asked==asked+2 && event_calls==events+2 && playing==started && popups==shown+1);
        CHECK(seen.control.key==51 && seen.control.pressed && !seen.control.accepted);
        key(51,false); CHECK(event_calls==events+2 && !seen.control.pressed && !seen.control.accepted);
        shift=1; key(51,true); CHECK(seen.asked==asked+3 && seen.control.shift && event_calls==events+2);
        key(51,false); shift=0;
        bar_down=0; key(51,true); CHECK(seen.asked==asked+3 && event_calls==events+3 && playing);
        key(51,false); playing=started; guard=false; popup_bits=0x3f000000u;
        CHECK(!failed);
    }
    // The bar menu locked open (Shift + BAR): a BAR press is only recorded held.
    // Released with no other key pressed, BAR alone shows the next bar (wrapping;
    // playing, stock's byte at kPlaying + 0x17 cleared), and Shift + BAR gets
    // stock's press (it unlocks and closes the menu). With Play (withheld) or any
    // other key pressed meanwhile, neither. Unlocked, on another screen or
    // without input, BAR is stock's.
    {
        u32 events = event_calls, held = held_keys;
        screen=0x23; bar_lock=1;
        key(25,true); CHECK(event_calls==events && held_keys==held+1 && seen.control.accepted && shown_bar==0);
        key(25,false); CHECK(shown_bar==1 && refreshed==1 && follow==1 && !replays && event_calls==events+1);
        shown_bar=3; playing=1; key(25,true); key(25,false); playing=0;
        CHECK(shown_bar==0 && refreshed==2 && follow==0 && !replays && event_calls==events+2);
        follow=1;
        // BAR + Play there: Play is withheld (the probe guards it), and BAR's
        // release shows nothing.
        guard=true; popup_bits=0x40000188u;
        key(25,true); bar_down=1; key(51,true); CHECK(held_keys==held+3 && event_calls==events+2 && !seen.control.accepted);
        key(51,false); bar_down=0; guard=false; popup_bits=0x3f000000u;
        key(25,false); CHECK(!replays && shown_bar==0 && event_calls==events+3);
        events = event_calls;
        key(25,true); key(6,true); key(6,false); key(25,false); CHECK(!replays && shown_bar==0 && event_calls==events+3);
        shift=1; key(25,true); key(25,false); shift=0; CHECK(replays==1 && shown_bar==0 && event_calls==events+4);
        shift=1; key(25,true); key(6,true); key(6,false); key(25,false); shift=0;
        CHECK(replays==1 && refreshed==2 && event_calls==events+7);
        events = event_calls; held = held_keys;
        bar_lock=0; key(25,true); key(25,false); shift=1; key(25,true); key(25,false); shift=0;
        CHECK(event_calls==events+4 && held_keys==held); bar_lock=1;
        screen=0; key(25,true); key(25,false); CHECK(event_calls==events+6 && held_keys==held); screen=0x23;
        input_enabled=0; key(25,true); key(25,false); CHECK(event_calls==events+8 && held_keys==held); input_enabled=1;
        // Locked meanwhile closed another way: the release alone reaches stock.
        key(25,true); bar_lock=0; key(25,false); CHECK(replays==1 && shown_bar==0 && event_calls==events+9);
        screen=0; bar_lock=0;
        CHECK(!failed);
    }
    other_held=55; key(50,true); CHECK(!seen.control.unmodified); key(50,false); other_held=0;
    // The sequencer view reaches the context: one bar of 16 steps at scale 3 (1680).
    CHECK(seen.context.sequencer.track[0].bars==1 && seen.context.sequencer.track[15].bar_ticks==7680);
    CHECK(seen.context.sequencer.track[0].loop==extensions::no_bar);
    shift=1; other_held=25; key(50,true); CHECK(!seen.control.unmodified && !seen.control.accepted && seen.control.shift); key(50,false); shift=0; other_held=0;
    consume_record=true; key(50,true); CHECK(!seen.control.accepted); key(50,false); consume_record=false;
    input_enabled=0; key(10,true); CHECK(!seen.control.accepted); input_enabled=1;
    // Only the probe's three withholding popups (BAR + Play, guarded) so far.
    CHECK(!writes && !undos && popups == 3); popups = 0;

    // A write replaces the sequence in one undo transaction and publishes once.
    fill_pattern(120);
    command=1; record();
    CHECK(written==2 && writes==2 && resets==1 && undos==1 && publishes==1 && popups==1);
    CHECK(pattern().count==2 && inserted[0].position==-12 && inserted[0].length==40 && inserted[0].pitch==60);
    CHECK(inserted[1].position==480 && inserted[1].velocity==100 && last_radius==180);
    bool used[notes::capacity]; CHECK(notes::valid(pattern(), used));
    // A note stock is still recording refuses the replacement before any undo.
    fill_pattern(5, 1); record();
    CHECK(written==0 && writes==2 && undos==1 && publishes==1 && popups==1 && pattern().count==5);
    // Inserting keeps the existing notes.
    fill_pattern(3); command=2; record();
    CHECK(written==2 && writes==4 && undos==2 && pattern().count==5);
    // Writes reach another instrument track.
    fill_pattern(0); command=3; record();
    CHECK(written==2 && writes==6 && last_track==3 && undos==3 && publishes==3);
    // Not accepted, nothing is granted.
    command=1; consume_record=true; key(50,true); key(50,false); consume_record=false;
    CHECK(writes==6 && undos==3);

    // The adapter leases only monitoring it enabled, and never edits routing.
    CHECK(extension_monitor_input(true) && monitor_active && monitor_writes == 1);
    CHECK(extension_input_monitor().owned && extension_monitor_input(true) && monitor_writes == 1);
    CHECK(extension_monitor_input(false) && monitor_active);
    clock_time += input_monitor::release_us;
    CHECK(extension_monitor_input(false) && !monitor_active && monitor_writes == 2);
    monitor_active = 1;
    CHECK(!extension_monitor_input(true) && !extension_input_monitor().owned);
    CHECK(extension_monitor_input(false) && monitor_active && monitor_writes == 2);
    monitor_active = 0;
    CHECK(extension_monitor_input(true));
    monitor_active = 0;  // A manual stop wins until the request is released.
    CHECK(!extension_monitor_input(true) && !extension_monitor_input(true) && !monitor_active);
    CHECK(extension_monitor_input(false) && extension_monitor_input(true));
    ++project_id;
    CHECK(!extension_monitor_input(true) && !monitor_active);
    CHECK(extension_monitor_input(false));
    input_source = 0x40000000u;
    CHECK(!extension_input_monitor().available && !extension_monitor_input(true));
    input_source = 0;
    u32* blockers[] = {&project_loading, &recorder_mode, &recorder_alt, &monitoring_disabled};
    for (u32* blocker : blockers) {
        *blocker = 1;
        CHECK(!extension_input_monitor().available && !extension_monitor_input(true));
        *blocker = 0;
    }
    CHECK(extension_monitor_input(true));
    recorder_mode = 1;
    CHECK(!extension_monitor_input(true) && !monitor_active);
    recorder_mode = 0;
    CHECK(extension_monitor_input(false));

    // The context carries the page stock selected.
    selected_page=48; sdk_extensions_controller_update(0x860c6adc,17); CHECK(seen.context.page==48);
    // Shift + M1 on the song page: the probe holds the withholding claim. Declining,
    // stock gets the press and the release; the claim fires after stock too.
    const u32 dispatched=event_calls, reported=seen.controls, asked0=seen.asked;
    shift=1; key(6,true); CHECK(seen.asked==asked0+1 && event_calls==dispatched+1 && seen.control.key==6);
    CHECK(seen.control.accepted && !seen.control.before_stock && seen.controls==reported+1);
    key(6,false); CHECK(seen.asked==asked0+1 && event_calls==dispatched+2);
    // Withholding: neither the press nor its release reaches stock's dispatch, even
    // with Shift let go first; both are still reported, not accepted. Its popup
    // carries two seconds.
    guard=true; popup_bits=0x40000188u; const u32 shown=popups;
    key(6,true); CHECK(seen.asked==asked0+2 && event_calls==dispatched+2 && popups==shown+1);
    CHECK(seen.control.key==6 && seen.control.pressed && !seen.control.accepted && !seen.control.before_stock);
    shift=0; key(55,false); CHECK(event_calls==dispatched+3);
    key(6,false); CHECK(seen.asked==asked0+2 && event_calls==dispatched+3 && !seen.control.accepted);
    // Off the song page or without Shift the probe is not asked and stock acts.
    key(6,true); key(6,false); CHECK(seen.asked==asked0+2 && event_calls==dispatched+5);
    shift=1; selected_page=12; key(6,true); key(6,false); CHECK(seen.asked==asked0+2 && event_calls==dispatched+7);
    // Input disabled: stock's turn as ever, nobody asked.
    selected_page=48; input_enabled=0; key(6,true); key(6,false);
    CHECK(seen.asked==asked0+2 && event_calls==dispatched+9);
    input_enabled=1; shift=0; guard=false; popup_bits=0x3f000000u;

    // Rec + Stop, on any page: with Record held (and not Shift) the probe is asked.
    // Withholding, neither Stop's press nor its release reaches stock's dispatch,
    // and Record's own events still do.
    command=0; selected_page=12; playing=1;
    const u32 asked_before=seen.asked, stop_dispatched=event_calls;
    key(50,true); CHECK(held_record && seen.asked==asked_before && event_calls==stop_dispatched+1);
    guard=true; popup_bits=0x40000188u;
    key(52,true); CHECK(seen.asked==asked_before+1 && event_calls==stop_dispatched+1 && playing);
    CHECK(seen.control.key==52 && seen.control.pressed && !seen.control.accepted);
    key(52,false); CHECK(event_calls==stop_dispatched+1 && !seen.control.accepted);
    key(50,false); CHECK(!held_record && event_calls==stop_dispatched+2);
    // A plain Stop (Record not held) is stock's: nobody asked, and it stops.
    key(52,true); CHECK(seen.asked==asked_before+1 && event_calls==stop_dispatched+3 && !playing);
    CHECK(seen.control.key==52 && seen.control.accepted);
    key(52,false); CHECK(event_calls==stop_dispatched+4);
    // Shift + Rec + Stop is another stock path: not asked either.
    key(50,true); shift=1; key(52,true); key(52,false); shift=0; key(50,false);
    CHECK(seen.asked==asked_before+1 && event_calls==stop_dispatched+8);

    // Confirm with a key repeat: a withheld press stays owned until its release.
    // A second key-down without a release is withheld without asking again, so it
    // cannot count as the confirming press; only the press after the release does.
    selected_page=48; shift=1; confirming=true;
    const u32 asked_first=seen.asked, repeat_dispatched=event_calls;
    key(6,true); CHECK(seen.asked==asked_first+1 && event_calls==repeat_dispatched);
    key(6,true); CHECK(seen.asked==asked_first+1 && event_calls==repeat_dispatched);
    CHECK(seen.control.key==6 && seen.control.pressed && !seen.control.accepted);
    key(6,true); CHECK(seen.asked==asked_first+1 && event_calls==repeat_dispatched);
    key(6,false); CHECK(event_calls==repeat_dispatched && !seen.control.accepted);
    // The release ended ownership: the next press is asked, confirms and reaches stock.
    key(6,true); CHECK(seen.asked==asked_first+2 && event_calls==repeat_dispatched+1 && seen.control.accepted);
    key(6,false); CHECK(event_calls==repeat_dispatched+2);
    // A release while input is disabled still ends ownership (stock takes it as ever).
    key(6,true); CHECK(seen.asked==asked_first+3 && event_calls==repeat_dispatched+2);
    input_enabled=0; key(6,false); CHECK(event_calls==repeat_dispatched+3);
    input_enabled=1; key(6,true); CHECK(seen.asked==asked_first+4 && event_calls==repeat_dispatched+4);
    key(6,false); confirming=false; shift=0;
    guard=false; popup_bits=0x3f000000u; selected_page=0;

    CHECK(!failed);
    return 0;
}
