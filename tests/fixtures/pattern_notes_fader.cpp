// The real pattern_notes.cpp paths on the host: tap-latched fader pages with
// persistent values, held single temporary faders with restore, scene save
// gestures, the Shift pad, Performance mode and the held-note Brain bypass.
// Stock functions and memory are doubles mapped through host_stock_address.
#include "Stock.hpp"
#include "PatternNotes.hpp"
#include "NoteContainer.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace opxy { namespace platform {
namespace pattern_cc {
static bool on = true;
static u32 root = 0, scale_value = 0, quant = 0, order = 0;
static u32 custom_mask_value = 0xfff;
static u32 custom_slots[7];
static u8 custom_slot_valid;
static u32 scene_quant = 0, new_bars = 1, long_press_value = kLongPressLong;
static u32 queued_scenes[64], queued_scene_count, queued_scene_value;
static u32 song_queue_calls, last_song_queue_slot, queued_song_value;
static bool brain_on = false, empty_pattern = true;
static bool pattern_filled[16];
static u32 pattern_count_value = 16, bars_value = 1, playing_bar_value = 0;
static u32 remaining_ticks_value = 0;
static u32 copy_calls, last_copy_track, last_copy_source, last_copy_target;
static u32 length_calls, last_length_track, last_length_pattern, last_length_bars;
static u32 double_calls, last_double_track, last_double_pattern;
static u32 delete_calls, last_delete_track, last_delete_pattern;
static u32 create_calls;
u32 launches;
void ensure_settings() {}
bool enabled() { return on; }
void set_enabled(bool value) { on = value; }
u32 quantization() { return quant; }
void set_quantization(u32 value) { quant = value; }
u32 scene_quantization() { return scene_quant; }
void set_scene_quantization(u32 value) { scene_quant = value; }
u32 new_pattern_length() { return new_bars; }
void set_new_pattern_length(u32 value) { new_bars = value; }
u32 long_press() { return long_press_value; }
void set_long_press(u32 value) { long_press_value = value; }
u32 default_key_mode() { return opxy::platform::pattern_cc::kKeyModeKeysPage; }
void set_default_key_mode(u32) {}
void queue_scene(u32 scene) {
    if (queued_scene_count < 64) queued_scenes[queued_scene_count++] = scene;
}
u32 queued_scene() { return queued_scene_value; }
void queue_song(u32 slot) {
    ++song_queue_calls;
    last_song_queue_slot = slot;
    queued_song_value = slot + 1u;
}
u32 queued_song() { return queued_song_value; }
u32 root_note() { return root; }
void set_root_note(u32 value) { root = value; brain_on = false; }
u32 scale() { return scale_value; }
void set_scale(u32 value) { scale_value = value; brain_on = false; }
u32 custom_mask() { return (custom_mask_value & 0xfff) | 1u; }
void set_custom_mask(u32 value) { custom_mask_value = (value & 0xfff) | 1u; }
u32 custom_scale_slot(u32 slot) {
    if (slot >= kCustomScaleSlots || !(custom_slot_valid & (1u << slot))) return 0;
    return (custom_slots[slot] & 0xfff) | 1u;
}
bool save_custom_scale_slot(u32 slot, u32 value) {
    if (slot >= kCustomScaleSlots) return false;
    custom_slots[slot] = (value & 0xfff) | 1u;
    custom_slot_valid |= static_cast<u8>(1u << slot);
    return true;
}
bool delete_custom_scale_slot(u32 slot) {
    if (slot >= kCustomScaleSlots || !(custom_slot_valid & (1u << slot))) return false;
    custom_slots[slot] = 0;
    custom_slot_valid = static_cast<u8>(custom_slot_valid & ~(1u << slot));
    return true;
}
void set_custom_scale(u32 value) {
    scale_value = kScaleCustom;
    custom_mask_value = (value & 0xfff) | 1u;
    brain_on = false;
}
void set_custom_key(u32 value_root, u32 value_mask) {
    root = value_root;
    custom_mask_value = (value_mask & 0xfff) | 1u;
    scale_value = kScaleCustom;
    brain_on = false;
}
bool brain() { return brain_on; }
void set_brain(bool value) { brain_on = value; }
u32 scene_order() { return order; }
void set_scene_order(u32 value) { order = value; }
static bool auto_capture_value = false;
bool auto_capture() { return auto_capture_value; }
void set_auto_capture(bool on) { auto_capture_value = on; }
static u32 track11_mode_value = 0;
u32 track11_mode() { return track11_mode_value; }
void set_track11_mode(u32 value) { track11_mode_value = value; }
u32 project_state(u32* out) {
    if (!out) return 0;
    out[0] = root; out[1] = scale_value; out[2] = brain_on ? 1u : 0u;
    out[3] = (custom_mask_value & 0xfff) | 1u; out[4] = quant; out[5] = scene_quant;
    out[6] = new_bars; out[7] = order; out[8] = long_press_value;
    out[9] = auto_capture_value ? 1u : 0u; out[10] = track11_mode_value;
    out[11] = on ? 1u : 0u; out[12] = custom_slot_valid;
    for (u32 i = 0; i < kCustomScaleSlots; ++i)
        out[13 + i] = (custom_slot_valid & (1u << i)) ? ((custom_slots[i] & 0xfff) | 1u) : 0u;
    return kProjectStateWords;
}
void project_set_state(const u32* values) {
    if (!values) return;
    root = values[0]; scale_value = values[1]; brain_on = values[2] != 0;
    custom_mask_value = (values[3] & 0xfff) | 1u; quant = values[4]; scene_quant = values[5];
    new_bars = values[6]; order = values[7]; long_press_value = values[8];
    auto_capture_value = values[9] != 0; track11_mode_value = values[10]; on = values[11] != 0;
    custom_slot_valid = static_cast<u8>(values[12] & 0x7f);
    for (u32 i = 0; i < kCustomScaleSlots; ++i)
        custom_slots[i] = (values[13 + i] & 0xfff) | 1u;
}
u32 pattern_count(u32 track) { return track < kTracks ? pattern_count_value : 0; }
u32 pattern_bars(u32, u32) { return bars_value; }
u32 pattern_playing_bar(u32) { return playing_bar_value; }
static u32 playing_step_value = 0xffffffffu;
u32 pattern_playing_step(u32) { return playing_step_value; }
static u32 remaining_ticks_track;
u32 pattern_remaining_ticks(u32 track) {
    remaining_ticks_track = track;
    return remaining_ticks_value;
}
u32 queued(u32) { return 0; }
bool pattern_empty(u32, u32 pattern) {
    return empty_pattern && (pattern >= 16 || !pattern_filled[pattern]);
}
void queue_create(u32) { ++create_calls; }
void queue_length(u32 track, u32 pattern, u32 bars) {
    ++length_calls; last_length_track = track; last_length_pattern = pattern; last_length_bars = bars;
}
void queue_double(u32 track, u32 pattern) {
    ++double_calls; last_double_track = track; last_double_pattern = pattern;
}
void repair_edit_pages() {}
void queue_delete(u32 track, u32 pattern) {
    ++delete_calls; last_delete_track = track; last_delete_pattern = pattern;
}
void queue_copy(u32 track, u32 source, u32 target) {
    ++copy_calls; last_copy_track = track; last_copy_source = source; last_copy_target = target;
}
static u32 last_launch_number, last_launch_value;
void control_change(u32 number, u32 value) {
    ++launches;
    last_launch_number = number;
    last_launch_value = value;
}
void controller_update(u32) {}
}
}}

extern "C" {
opxy::u32 sdk_pattern_notes_note_on(opxy::u8*) __asm__("sdk_pattern_notes_note_on");
opxy::u32 sdk_pattern_notes_note_off(opxy::u8*) __asm__("sdk_pattern_notes_note_off");
opxy::u32 sdk_pattern_notes_send_mode() __asm__("sdk_pattern_notes_send_mode");
opxy::u32 sdk_pattern_notes_selected_track() __asm__("sdk_pattern_notes_selected_track");
opxy::u32 sdk_pattern_notes_keys_track() __asm__("sdk_pattern_notes_keys_track");
opxy::u32 sdk_pattern_notes_keys_recording() __asm__("sdk_pattern_notes_keys_recording");
opxy::u32 sdk_pattern_notes_send_fader(opxy::u32) __asm__("sdk_pattern_notes_send_fader");
opxy::u32 sdk_pattern_notes_active_pattern() __asm__("sdk_pattern_notes_active_pattern");
opxy::u32 sdk_pattern_notes_pattern_delete_view()
    __asm__("sdk_pattern_notes_pattern_delete_view");
opxy::u32 sdk_pattern_notes_pattern_delete_hold()
    __asm__("sdk_pattern_notes_pattern_delete_hold");
opxy::u32 sdk_pattern_notes_pattern_length_hold()
    __asm__("sdk_pattern_notes_pattern_length_hold");
opxy::u32 sdk_pattern_notes_pattern_bar_view()
    __asm__("sdk_pattern_notes_pattern_bar_view");
opxy::u32 sdk_pattern_notes_pattern_mute_view()
    __asm__("sdk_pattern_notes_pattern_mute_view");
opxy::u32 sdk_pattern_notes_keys_pattern_launch()
    __asm__("sdk_pattern_notes_keys_pattern_launch");
opxy::u32 sdk_pattern_notes_keys_pattern_launch_page()
    __asm__("sdk_pattern_notes_keys_pattern_launch_page");
opxy::u32 sdk_pattern_notes_pattern_remaining_ticks(opxy::u32)
    __asm__("sdk_pattern_notes_pattern_remaining_ticks");
opxy::u32 sdk_pattern_notes_pattern_remaining_us(opxy::u32)
    __asm__("sdk_pattern_notes_pattern_remaining_us");
opxy::u32 sdk_pattern_notes_mode() __asm__("sdk_pattern_notes_mode");
void sdk_pattern_notes_set_mode(opxy::u32) __asm__("sdk_pattern_notes_set_mode");
void sdk_pattern_notes_set_launchpad_pro(opxy::u32)
    __asm__("sdk_pattern_notes_set_launchpad_pro");
opxy::u32 sdk_pattern_notes_keys_corner() __asm__("sdk_pattern_notes_keys_corner");
opxy::u32 sdk_pattern_notes_seq_page() __asm__("sdk_pattern_notes_seq_page");
opxy::u32 sdk_pattern_notes_seq_page_view() __asm__("sdk_pattern_notes_seq_page_view");
opxy::u32 sdk_pattern_notes_right_mode() __asm__("sdk_pattern_notes_right_mode");
opxy::u32 sdk_pattern_notes_right_track_page() __asm__("sdk_pattern_notes_right_track_page");
opxy::u32 sdk_pattern_notes_keys_mute() __asm__("sdk_pattern_notes_keys_mute");
opxy::u32 sdk_pattern_notes_keys_mute_available()
    __asm__("sdk_pattern_notes_keys_mute_available");
opxy::u32 sdk_pattern_notes_scene_page() __asm__("sdk_pattern_notes_scene_page");
opxy::u32 sdk_pattern_notes_scene_modifiers() __asm__("sdk_pattern_notes_scene_modifiers");
opxy::u32 sdk_pattern_notes_keys_column8() __asm__("sdk_pattern_notes_keys_column8");
opxy::u32 sdk_pattern_notes_keys_column8_fader()
    __asm__("sdk_pattern_notes_keys_column8_fader");
opxy::u32 sdk_pattern_notes_pattern_create_shift()
    __asm__("sdk_pattern_notes_pattern_create_shift");
opxy::u32 sdk_pattern_notes_key_state(opxy::u32, opxy::u32)
    __asm__("sdk_pattern_notes_key_state");
void sdk_pattern_notes_settings_poll(opxy::u32) __asm__("sdk_pattern_notes_settings_poll");
void sdk_pattern_notes_control_change_hook(opxy::u8*)
    __asm__("sdk_pattern_notes_control_change_hook");
void sdk_pattern_notes_reset() __asm__("sdk_pattern_notes_reset");
opxy::u32 sdk_pattern_notes_brain_start(opxy::u32, opxy::u32, const void*)
    __asm__("sdk_pattern_notes_brain_start");
opxy::u32 sdk_pattern_notes_project_size() __asm__("sdk_pattern_notes_project_size");
opxy::u32 sdk_pattern_notes_project_byte(opxy::u32) __asm__("sdk_pattern_notes_project_byte");
void sdk_pattern_notes_project_begin() __asm__("sdk_pattern_notes_project_begin");
void sdk_pattern_notes_project_byte_in(opxy::u32) __asm__("sdk_pattern_notes_project_byte_in");
void sdk_pattern_notes_project_apply() __asm__("sdk_pattern_notes_project_apply");
}

namespace {
using namespace opxy;
using namespace opxy::platform;
namespace pn = opxy::platform::pattern_notes;
const u32 kProjectAt = 0xa0000000;
const u32 kParameters = 0x86bd027c + 0x4080;
const u32 kNoteControllerAt = 0x860c6adc, kNoteMapAt = 0x86bda258;
u32 project_word = kProjectAt, loading, generation = 1;
u32 engine_id;
u8 selected = 0;
u32 stock_held_step = 0xffffffffu;
u16 project_bpm_value = 1200;
u8 record_armed = 0, record_held = 0;
u8 stock_input_enabled = 1;
u32 pro_key_calls, pro_key_count, pro_key_last_key, pro_key_last_value;
u32 pro_key_keys[16], pro_key_values[16];
char last_popup[48];
u8 project_bytes[0x560000];
u8 note_map[16 * 128];
u8 note_controller[0x4700];  // includes the stock undo identity at +0x4610
u8 brain_resolved[0x100];
i32 live_word[pattern_cc::kTracks][58], stored_word[pattern_cc::kTracks][58];
u32 live_sets, stored_sets, mute_sets, passed_cc, dirty_marks, last_stored_index;
u32 last_mute_track, last_mute_flags;
u32 publish_calls, last_publish_note;
u32 refresh_calls, publish_track_calls, last_refresh_track, last_publish_track;
u32 arp_all_off_calls;
u32 arp_note_off_calls;
u32 last_arp_note_off_track, last_arp_note_off_note;
u32 song_redraw_calls;
u32 song_play_calls, song_tick_calls, last_song_cue_scene;
void* player_objects[16];
void fake_player_all_off(void*) { ++arp_all_off_calls; }
void* fake_player_vtable[16];
alignas(8) u8 fake_player_object[16];
u8 last_on_note, last_on_velocity;
u32 bend_calls, bend_controller, bend_track, bend_source;
i32 bend_pressure;
alignas(8) u8 drum_records[24][128];
u32 arp_types[16], arp_on_flags[16], arp_on_sets, arp_type_sets, arp_ensure_calls,
    arp_rebuild_calls, arp_param_sets, last_arp_track, last_arp_set_on, last_arp_type,
    last_arp_slot;
i32 arp_params[16][8], last_arp_param;
u32 filter_types[pattern_cc::kTracks], filter_ons[pattern_cc::kTracks];
u32 filter_type_sets, filter_on_sets, filter_publish_calls;
u32 last_filter_type, last_filter_on, last_filter_publish_track,
    last_filter_publish_type, last_filter_publish_on;
u32 automation_resets, clear_undo_calls, undo_calls;

void require_at(bool ok, int line) {
    if (!ok) { std::fprintf(stderr, "FAIL line %d\n", line); std::abort(); }
}
#define require(ok) require_at(ok, __LINE__)

void stock_live_set(u32 project, u32 track, u32 index, i32 value) {
    require(project == 0x86bd027c && track < pattern_cc::kTracks && index < 58);
    live_word[track][index] = value;
    ++live_sets;
}
void stock_stored_set(u32 project, u32 track, u32 index, i32 value) {
    require(project == 0x86bd027c && track < pattern_cc::kTracks && index < 58);
    stored_word[track][index] = value;
    live_word[track][index] = value;
    last_stored_index = index;
    ++stored_sets;
}
void stock_mute(u32 controller, u32 track, u32 flags) {
    require(controller == 0x860c6adc && track < pattern_cc::kTracks);
    last_mute_track = track;
    last_mute_flags = flags;
    ++mute_sets;
}
void stock_note_off_handler(u8* record) { (void)record; }
void stock_cc_pass(const void*) { ++passed_cc; }
void stock_key_dispatch(const u32* event) {
    ++pro_key_calls;
    pro_key_last_key = event[0];
    pro_key_last_value = event[1];
    if (pro_key_count < 16) {
        pro_key_keys[pro_key_count] = event[0];
        pro_key_values[pro_key_count] = event[1];
        ++pro_key_count;
    }
}
void stock_dirty() { ++dirty_marks; }
void stock_publish_pad(u32 note) { ++publish_calls; last_publish_note = note; }
void stock_refresh_track(u32 track) { ++refresh_calls; last_refresh_track = track; }
void stock_publish_track(u32 controller, u32 track) {
    require(controller == 0x860c6adc);
    ++publish_track_calls;
    last_publish_track = track;
}
u32 stock_engine(u32) { return engine_id; }
u32 stock_drum(u32 engine) { return engine == 3u || engine == 4u; }
void stock_player_note_off(u32 track, u32 note) {
    ++arp_note_off_calls;
    last_arp_note_off_track = track;
    last_arp_note_off_note = note;
}
const volatile u16* stock_project_bpm() { return &project_bpm_value; }
void stock_song_redraw() { ++song_redraw_calls; }
void stock_song_mode_clear() {
    project_bytes[7] = static_cast<u8>(project_bytes[7] & ~0x10u);
}
void stock_song_insert(u32 position, u32 scene) {
    require(!(project_bytes[7] & 0x10u));  // stock refuses while Scene mode bit is set
    const u32 song = project_bytes[7] & 0x0fu;
    u8* base = project_bytes + 0x5401bc + song * 0x68;
    const u32 length = *reinterpret_cast<u32*>(base + 0x60);
    if (position > length || length >= 0x60) return;
    for (u32 i = length; i > position; --i) base[i] = base[i - 1];
    base[position] = static_cast<u8>(scene);
    *reinterpret_cast<u32*>(base + 0x60) = length + 1;
    project_bytes[8] = 1;
}
void stock_song_remove(u32 index) {
    require(!(project_bytes[7] & 0x10u));  // stock refuses while Scene mode bit is set
    const u32 song = project_bytes[7] & 0x0fu;
    u8* base = project_bytes + 0x5401bc + song * 0x68;
    const u32 length = *reinterpret_cast<u32*>(base + 0x60);
    if (index >= length) return;
    for (u32 i = index; i + 1 < length; ++i) base[i] = base[i + 1];
    *reinterpret_cast<u32*>(base + 0x60) = length - 1;
    project_bytes[8] = 1;
}
void stock_song_tick(u32 controller) {
    require(controller == 0x860c6adc);
    ++song_tick_calls;
    if (project_bytes[7] & 0x10u) {
        *reinterpret_cast<u32*>(note_controller + 0x3064) = 0;
        *reinterpret_cast<u32*>(note_controller + 0x3068) = 0;
        return;
    }
    const u32 song = project_bytes[7] & 0x0fu;
    u8* base = project_bytes + 0x5401bc + song * 0x68;
    const u32 length = *reinterpret_cast<u32*>(base + 0x60);
    if (!length) {
        *reinterpret_cast<u32*>(note_controller + 0x3064) = 0;
        *reinterpret_cast<u32*>(note_controller + 0x3068) = 0;
        *reinterpret_cast<u8*>(note_controller + 0x306c) = 0;
        return;
    }
    u32 position = *reinterpret_cast<u32*>(note_controller + 0x3064);
    if (position >= length) position = 0;
    last_song_cue_scene = base[position];
    *reinterpret_cast<u32*>(note_controller + 0x3064) = position + 1;
    *reinterpret_cast<u8*>(note_controller + 0x306c) = 0;
}
void stock_song_play(u32 controller) {
    require(controller == 0x860c6adc);
    ++song_play_calls;
    if (*reinterpret_cast<u8*>(note_controller + 0x306c))
        *reinterpret_cast<u8*>(note_controller + 0x306c) = 0;
    else {
        *reinterpret_cast<u32*>(note_controller + 0x3064) = 0;
        *reinterpret_cast<u32*>(note_controller + 0x3068) = 0;
    }
    *reinterpret_cast<u8*>(note_controller + 0x305d) = 1;
    stock_song_tick(controller);
}
void stock_pitch_bend(u32 controller, u32 track, i32 pressure, u32 source) {
    ++bend_calls;
    bend_controller = controller;
    bend_track = track;
    bend_pressure = pressure;
    bend_source = source;
}
void* stock_pad_region(u32, u32 note, u32*, u32) {
    if (note < 53 || note >= 77) return nullptr;
    return drum_records[note - 53];
}
u32 stock_player_on_get(u32 track) { return track < 16 ? arp_on_flags[track] : 0; }
u32 stock_player_type(u32 track) { return track < 16 ? arp_types[track] : 0; }
void stock_set_player_type(u32 track, u32 type) {
    if (track < 16) arp_types[track] = type;
    ++arp_type_sets; last_arp_track = track; last_arp_type = type;
}
void stock_set_player_on(u32 track, u32 value) {
    if (track < 16) arp_on_flags[track] = value ? 1u : 0u;
    ++arp_on_sets; last_arp_set_on = value;
}
void stock_player_ensure(u32 track) { (void)track; ++arp_ensure_calls; }
void stock_player_rebuild(u32 track, u32 type, u32) {
    ++arp_rebuild_calls;
    if (track < 16) arp_types[track] = type;
}
const i32* stock_player_params(u32 track) { return track < 16 ? arp_params[track] : nullptr; }
void stock_set_player_param(u32 track, u32 slot, i32 value) {
    if (track < 16 && slot < 8) arp_params[track][slot] = value;
    ++arp_param_sets; last_arp_track = track; last_arp_slot = slot; last_arp_param = value;
}
u32 stock_brain_map(u32, u32 note, const void*) { return (note + 1u) & 0xffu; }
void stock_popup(const char* text, u32 line, u32, u32) {
    if (line != 0) { last_popup[0] = 0; return; }
    u32 i = 0;
    if (text) for (; i + 1 < sizeof last_popup && text[i]; ++i) last_popup[i] = text[i];
    last_popup[i] = 0;
}
u32 stock_filter_type_get(u32 track) { return track < pattern_cc::kTracks ? filter_types[track] : 0u; }
void stock_filter_type_set(u32 track, u32 type) {
    if (track < pattern_cc::kTracks) filter_types[track] = type;
    ++filter_type_sets;
    last_filter_type = type;
}
u32 stock_filter_on_get(u32 track) { return track < pattern_cc::kTracks ? filter_ons[track] : 0u; }
void stock_filter_on_set(u32 track, u32 on) {
    if (track < pattern_cc::kTracks) filter_ons[track] = on;
    ++filter_on_sets;
    last_filter_on = on;
}
void stock_filter_publish(u32 track, u32 type, u32 on) {
    ++filter_publish_calls;
    last_filter_publish_track = track;
    last_filter_publish_type = type;
    last_filter_publish_on = on;
}
void stock_reset_automation(u32 record) {
    require(record >= kProjectAt && record < kProjectAt + sizeof project_bytes);
    u8* const r = project_bytes + (record - kProjectAt);
    *reinterpret_cast<u32*>(r + 0x4f04) = 0;
    *reinterpret_cast<u32*>(r + 0x5108) = 0;
    *reinterpret_cast<u32*>(r + 0x530c) = 0;
    *reinterpret_cast<u32*>(r + 0x5390) = 0;
    ++automation_resets;
}
void stock_clear_undo(u32 controller) {
    require(controller == 0x860c6adc);
    *reinterpret_cast<u32*>(note_controller + 0x4610) = 0xffffffffu;
    note_controller[0x4618] = 0;
    note_controller[0x4619] = 0;
    ++clear_undo_calls;
}
u32 stock_undo(u32 controller) {
    require(controller == 0x860c6adc);
    ++undo_calls;
    const u32 track = *reinterpret_cast<const u32*>(note_controller + 0x4610);
    if (track == 0xffffffffu || note_controller[0x4618] != 0) return 0;
    note_controller[0x4618] = 1;
    return 1;
}

void cc(u8 number, u8 value) {
    u8 record[3] = {0xb0, number, value};
    sdk_pattern_notes_control_change_hook(record);
}
void tap_cc(u8 number) { cc(number, 127); cc(number, 0); }
void tap_arrow_shifted(u8 number) {
    cc(pn::kPatternShiftPadCc, 127);
    tap_cc(number);
    cc(pn::kPatternShiftPadCc, 0);
}
u32 pad(u8 note) {
    u8 record[0x14] = {};
    record[0] = 0x90;
    record[1] = note;
    record[2] = 127;
    last_on_note = record[1];
    last_on_velocity = record[2];
    const u32 track = sdk_pattern_notes_note_on(record);
    last_on_note = record[1];
    last_on_velocity = record[2];
    if (record[2] == 0) {
        // Stock's note-on handler takes its release path for a silenced press.
        record[0] = 0x90;
        sdk_pattern_notes_note_off(record);
    }
    return track;
}
u32 pad_velocity(u8 note, u8 velocity) {
    u8 record[0x14] = {};
    record[0] = 0x90;
    record[1] = note;
    record[2] = velocity;
    const u32 track = sdk_pattern_notes_note_on(record);
    last_on_note = record[1];
    last_on_velocity = record[2];
    return track;
}
u32 release_pad(u8 note) {
    u8 record[0x14] = {};
    record[0] = 0x80;
    record[1] = note;
    record[2] = 0;
    const u32 track = sdk_pattern_notes_note_off(record);
    require(record[1] != note || track == pn::kPunchInTrack);
    return track;
}
u32 release_pad_note_on(u8 note) {
    u8 record[0x14] = {};
    record[0] = 0x90;
    record[1] = note;
    record[2] = 0;
    sdk_pattern_notes_note_on(record);
    return sdk_pattern_notes_note_off(record);
}
u32 press_pad_raw(u8 note) {
    u8 record[0x14] = {};
    record[0] = 0x90;
    record[1] = note;
    record[2] = 127;
    return sdk_pattern_notes_note_on(record);
}
void hold_button(u8 number) {
    cc(number, 127);
    sdk_pattern_notes_settings_poll(1000);
    sdk_pattern_notes_settings_poll(401000);
}
void reset_memory() {
    sdk_pattern_notes_reset();
    project_word = kProjectAt;
    loading = 0;
    generation = 1;
    selected = 0;
    record_armed = 0;
    record_held = 0;
    stock_input_enabled = 1;
    pro_key_calls = pro_key_count = 0;
    pro_key_last_key = pro_key_last_value = 0;
    stock_held_step = 0xffffffffu;
    project_bpm_value = 1200;
    pattern_cc::remaining_ticks_value = 0;
    pattern_cc::remaining_ticks_track = 0xffffffffu;
    last_popup[0] = 0;
    std::memset(project_bytes, 0, sizeof project_bytes);
    std::memset(note_map, 0, sizeof note_map);
    std::memset(note_controller, 0, sizeof note_controller);
    *reinterpret_cast<u32*>(note_controller + 0x4610) = 0xffffffffu;
    std::memset(brain_resolved, 0, sizeof brain_resolved);
    brain_resolved[0x78] = 1;  // resolved key C# is not in its C major parent

    for (u32 track = 0; track < pattern_cc::kTracks; ++track)
        for (u32 index = 0; index < 58; ++index) {
            live_word[track][index] = static_cast<i32>(0x10000000u + track * 0x100u + index);
            stored_word[track][index] = live_word[track][index];
        }
    live_sets = stored_sets = mute_sets = passed_cc = dirty_marks = last_stored_index = 0;
    last_mute_track = last_mute_flags = 0;
    publish_calls = last_publish_note = 0;
    refresh_calls = publish_track_calls = last_refresh_track = last_publish_track = 0;
    arp_all_off_calls = 0;
    arp_note_off_calls = 0;
    last_arp_note_off_track = last_arp_note_off_note = 0;
    song_redraw_calls = 0;
    song_play_calls = song_tick_calls = last_song_cue_scene = 0;
    for (u32 i = 0; i < 16; ++i) player_objects[i] = nullptr;
    pattern_cc::launches = 0;
    pattern_cc::queued_scene_count = 0;
    pattern_cc::queued_scene_value = 0;
    pattern_cc::song_queue_calls = 0;
    pattern_cc::last_song_queue_slot = 0;
    pattern_cc::queued_song_value = 0;
    pattern_cc::playing_step_value = 0xffffffffu;
    pattern_cc::root = 0;
    pattern_cc::scale_value = 0;
    pattern_cc::custom_mask_value = 0xfff;
    pattern_cc::custom_slot_valid = 0;
    std::memset(pattern_cc::custom_slots, 0, sizeof pattern_cc::custom_slots);
    pattern_cc::brain_on = false;
    pattern_cc::quant = 0;
    pattern_cc::order = 0;
    pattern_cc::auto_capture_value = false;
    pattern_cc::track11_mode_value = 0;
    pattern_cc::scene_quant = 0;
    pattern_cc::new_bars = 1;
    pattern_cc::long_press_value = opxy::platform::pattern_cc::kLongPressLong;
    pattern_cc::empty_pattern = true;
    std::memset(pattern_cc::pattern_filled, 0, sizeof pattern_cc::pattern_filled);
    pattern_cc::last_launch_number = pattern_cc::last_launch_value = 0;
    pattern_cc::pattern_count_value = 16;
    pattern_cc::bars_value = 1;
    pattern_cc::playing_bar_value = 0;
    pattern_cc::copy_calls = pattern_cc::length_calls = pattern_cc::create_calls = 0;
    pattern_cc::delete_calls = 0;
    pattern_cc::last_delete_track = pattern_cc::last_delete_pattern = 0;
    pattern_cc::last_copy_track = pattern_cc::last_copy_source = pattern_cc::last_copy_target = 0;
    pattern_cc::last_length_track = pattern_cc::last_length_pattern = pattern_cc::last_length_bars = 0;
    for (u32 track = 0; track < 16; ++track) {
        arp_types[track] = 0;
        arp_on_flags[track] = 0;
        for (u32 slot = 0; slot < 8; ++slot) arp_params[track][slot] = 0;
    }
    arp_on_sets = arp_type_sets = arp_ensure_calls = arp_rebuild_calls = arp_param_sets = 0;
    last_arp_track = last_arp_set_on = last_arp_type = last_arp_slot = 0;
    last_arp_param = 0;
    for (u32 i = 0; i < 24; ++i) {
        std::memset(drum_records[i], 0, sizeof drum_records[i]);
        *reinterpret_cast<u32*>(drum_records[i]) = 1;  // one sample frame: key has a sample
    }
    engine_id = 0;
    bend_calls = bend_controller = bend_track = bend_source = 0;
    bend_pressure = 0;
    for (u32 track = 0; track < pattern_cc::kTracks; ++track) {
        filter_types[track] = 10u;
        filter_ons[track] = 0u;
    }
    filter_type_sets = filter_on_sets = filter_publish_calls = 0;
    last_filter_type = last_filter_on = last_filter_publish_track = 0;
    last_filter_publish_type = last_filter_publish_on = 0;
    automation_resets = clear_undo_calls = undo_calls = 0;
    sdk_pattern_notes_reset();
    sdk_pattern_notes_set_mode(pn::kModePatterns);
    sdk_pattern_notes_settings_poll(0);
}
}

Address opxy::platform::host_stock_address(Address address) {
    if (address == 0x840a0524) return reinterpret_cast<Address>(&project_word);
    if (address == 0x840a0528) return reinterpret_cast<Address>(&loading);
    if (address == 0x840a0534) return reinterpret_cast<Address>(&selected);
    if (address == 0x86bda0c8) return reinterpret_cast<Address>(&stock_held_step);
    if (address == 0x840a0538) return reinterpret_cast<Address>(&generation);
    if (address == 0x8d584210) return reinterpret_cast<Address>(&stock_project_bpm);
    if (address == 0x860c9b3b) return reinterpret_cast<Address>(&record_armed);
    if (address == 0x860c9b3c) return reinterpret_cast<Address>(&record_held);
    if (address == 0x08023c48) return reinterpret_cast<Address>(&stock_input_enabled);
    if (address == 0x8c0b5d58) return reinterpret_cast<Address>(&stock_key_dispatch);
    if (address >= kParameters && address < kParameters + sizeof live_word)
        return reinterpret_cast<Address>(live_word) + (address - kParameters);
    if (address >= kProjectAt && address < kProjectAt + sizeof project_bytes)
        return reinterpret_cast<Address>(project_bytes) + (address - kProjectAt);
    if (address >= kNoteMapAt && address < kNoteMapAt + sizeof note_map)
        return reinterpret_cast<Address>(note_map) + (address - kNoteMapAt);
    if (address >= kNoteControllerAt && address < kNoteControllerAt + sizeof note_controller)
        return reinterpret_cast<Address>(note_controller) + (address - kNoteControllerAt);
    if (address >= 0x860bf520 && address < 0x860bf520 + sizeof brain_resolved)
        return reinterpret_cast<Address>(brain_resolved) + (address - 0x860bf520);
    if (address == 0x8d5acea8) return reinterpret_cast<Address>(&stock_live_set);
    if (address == 0x8d5acf28) return reinterpret_cast<Address>(&stock_stored_set);
    if (address == 0x8d5934fc) return reinterpret_cast<Address>(&stock_mute);
    if (address == 0x8d58e44a) return reinterpret_cast<Address>(&stock_note_off_handler);
    if (address == 0x8d58e708) return reinterpret_cast<Address>(&stock_cc_pass);
    if (address == 0x8d585ee8) return reinterpret_cast<Address>(&stock_dirty);
    if (address == 0x8d4d5f18) return reinterpret_cast<Address>(&stock_publish_pad);
    if (address == 0x8d587668) return reinterpret_cast<Address>(&stock_refresh_track);
    if (address == 0x8d597730) return reinterpret_cast<Address>(&stock_publish_track);
    if (address >= 0x84efc768 && address < 0x84efc768 + 16u * sizeof(void*))
        return reinterpret_cast<Address>(player_objects) + (address - 0x84efc768);
    if (address == 0x8d58781c) return reinterpret_cast<Address>(&stock_engine);
    if (address == 0x8d5b79f0) return reinterpret_cast<Address>(&stock_drum);
    if (address == 0x8d57ed70) return reinterpret_cast<Address>(&stock_player_note_off);
    if (address == 0x8d55adf0) return reinterpret_cast<Address>(&stock_song_redraw);
    if (address == 0x8d5842a0) return reinterpret_cast<Address>(&stock_song_mode_clear);
    if (address == 0x8d585898) return reinterpret_cast<Address>(&stock_song_insert);
    if (address == 0x8d5859f8) return reinterpret_cast<Address>(&stock_song_remove);
    if (address == 0x8d597f7c) return reinterpret_cast<Address>(&stock_song_play);
    if (address == 0x8d597e10) return reinterpret_cast<Address>(&stock_song_tick);
    if (address == 0x8d5974e0) return reinterpret_cast<Address>(&stock_pitch_bend);
    if (address == 0x8d586150) return reinterpret_cast<Address>(&stock_player_on_get);
    if (address == 0x8d586298) return reinterpret_cast<Address>(&stock_player_type);
    if (address == 0x8d5861f0) return reinterpret_cast<Address>(&stock_set_player_type);
    if (address == 0x8d5860a8) return reinterpret_cast<Address>(&stock_set_player_on);
    if (address == 0x8d57ef3c) return reinterpret_cast<Address>(&stock_player_ensure);
    if (address == 0x8d57f114) return reinterpret_cast<Address>(&stock_player_rebuild);
    if (address == 0x8d5863d8) return reinterpret_cast<Address>(&stock_player_params);
    if (address == 0x8d586474) return reinterpret_cast<Address>(&stock_set_player_param);
    if (address == 0x8d58926c) return reinterpret_cast<Address>(&stock_pad_region);
    if (address == 0x8d58c250) return reinterpret_cast<Address>(&stock_brain_map);
    if (address == 0x8d549168) return reinterpret_cast<Address>(&stock_popup);
    if (address == 0x8d5878d4) return reinterpret_cast<Address>(&stock_filter_type_get);
    if (address == 0x8d58789c) return reinterpret_cast<Address>(&stock_filter_type_set);
    if (address == 0x8d587970) return reinterpret_cast<Address>(&stock_filter_on_get);
    if (address == 0x8d587934) return reinterpret_cast<Address>(&stock_filter_on_set);
    if (address == 0x8d4dc6dc) return reinterpret_cast<Address>(&stock_filter_publish);
    if (address == 0x8d587a68) return reinterpret_cast<Address>(&stock_reset_automation);
    if (address == 0x8d591948) return reinterpret_cast<Address>(&stock_clear_undo);
    if (address == 0x8d5929f0) return reinterpret_cast<Address>(&stock_undo);
    std::fprintf(stderr, "missing stock address %08x\n", static_cast<unsigned>(address));
    std::abort();
}

int main() {
    reset_memory();
    require(sdk_pattern_notes_send_mode() == opxy::pattern_notes::kSendModeOff);
    // Stock's record flags: held or latched recording reports active.
    require(sdk_pattern_notes_keys_recording() == 0);
    record_held = 1;
    require(sdk_pattern_notes_keys_recording() == 1);
    record_held = 0;
    record_armed = 1;
    require(sdk_pattern_notes_keys_recording() == 1);
    record_armed = 0;
    require(sdk_pattern_notes_keys_recording() == 0);

    // A tap on the mixer opens the latched volume faders and a second tap
    // closes them. Values sent while open are stored and persist on close.
    reset_memory();
    cc(pn::kPatternMixerCc, 127);
    require(sdk_pattern_notes_send_mode() == opxy::pattern_notes::kSendModeVolume);
    cc(pn::kPatternMixerCc, 0);
    require(sdk_pattern_notes_send_mode() == opxy::pattern_notes::kSendModeVolume);
    tap_cc(pn::kPatternMixerCc);
    require(sdk_pattern_notes_send_mode() == opxy::pattern_notes::kSendModeOff);
    tap_cc(pn::kPatternMixerCc);
    require(sdk_pattern_notes_send_mode() == opxy::pattern_notes::kSendModeVolume);
    pad(51);  // column 0, row_up 4 (-15 dB)
    require(stored_sets == 1 && last_stored_index == 41 && mute_sets == 0);
    require(stored_word[0][41] == pn::pattern_volume_level_word(4));
    tap_cc(pn::kPatternMixerCc);
    require(sdk_pattern_notes_send_mode() == opxy::pattern_notes::kSendModeOff);
    require(stored_word[0][41] == pn::pattern_volume_level_word(4));
    require(live_word[0][41] == stored_word[0][41]);
    // The Shift pad leaves a latched page open.
    tap_cc(pn::kPatternSend1Cc);
    require(sdk_pattern_notes_send_mode() == opxy::pattern_notes::kSendModeFx1);
    pad(51);  // row_up 4 on track 0 FX I
    require(stored_sets == 2 && last_stored_index == 22);
    require(stored_word[0][22] == pn::pattern_send_level_word(4));
    cc(pn::kPatternShiftPadCc, 127);
    require(sdk_pattern_notes_send_mode() == opxy::pattern_notes::kSendModeFx1);
    cc(pn::kPatternShiftPadCc, 0);
    require(stored_word[0][22] == pn::pattern_send_level_word(4));
    // A different send/mixer tap switches the open page.
    tap_cc(pn::kPatternSend1Cc);
    tap_cc(pn::kPatternSend2Cc);
    require(sdk_pattern_notes_send_mode() == opxy::pattern_notes::kSendModeFx2);
    tap_cc(pn::kPatternSend2Cc);
    require(sdk_pattern_notes_send_mode() == opxy::pattern_notes::kSendModeOff);
    require(passed_cc == 0 && pattern_cc::launches == 0);

    // Pressing send 1 immediately opens a temporary fader page. Changing a
    // level while held changes only the live words and refreshes them after
    // stock's bar reload; release restores all saved live words and does not
    // latch the page.
    reset_memory();
    const i32 saved0 = live_word[0][22], saved1 = live_word[1][22];
    cc(pn::kPatternSend1Cc, 127);
    require(sdk_pattern_notes_send_mode() == opxy::pattern_notes::kSendModeFx1);
    sdk_pattern_notes_settings_poll(1000);
    sdk_pattern_notes_settings_poll(401000);
    pad(51);  // column 0, row_up 4: track 1
    require(sdk_pattern_notes_send_fader(0) == 4);
    require(live_word[0][22] == pn::pattern_send_level_word(4));
    require(stored_word[0][22] == saved0 && stored_sets == 0);
    pad(52);  // column 1, row_up 4: track 2
    require(sdk_pattern_notes_send_fader(1) == 4);
    require(live_word[1][22] == pn::pattern_send_level_word(4));
    require(stored_word[1][22] == saved1 && stored_sets == 0);
    live_word[0][22] = saved0;  // stock's per-bar reload
    sdk_pattern_notes_settings_poll(502000);
    require(live_word[0][22] == pn::pattern_send_level_word(4));
    cc(pn::kPatternSend1Cc, 0);
    require(sdk_pattern_notes_send_mode() == opxy::pattern_notes::kSendModeOff);
    require(live_word[0][22] == saved0 && live_word[1][22] == saved1);
    require(stored_word[0][22] == saved0 && stored_word[1][22] == saved1);

    // Holding the mixer turns every track column into a temporary volume fader
    // using all eight rows; the bottom row is 0 gain (off).
    reset_memory();
    const i32 saved_volume0 = live_word[0][41], saved_volume1 = live_word[1][41];
    hold_button(pn::kPatternMixerCc);
    require(sdk_pattern_notes_send_mode() == opxy::pattern_notes::kSendModeVolume);
    pad(51);  // column 0, row_up 4: track 1 volume
    require(live_word[0][41] == pn::pattern_volume_level_word(4));
    require(stored_word[0][41] == saved_volume0);
    require(sdk_pattern_notes_send_fader(0) == 4);
    pad(12);  // column 1, bottom row: 0 gain
    require(live_word[1][41] == 0 && sdk_pattern_notes_send_fader(1) == 0);
    require(stored_word[1][41] == saved_volume1 && mute_sets == 0);
    cc(pn::kPatternMixerCc, 0);
    require(live_word[0][41] == saved_volume0 && live_word[1][41] == saved_volume1);
    require(mute_sets == 0);
    require(sdk_pattern_notes_send_mode() == opxy::pattern_notes::kSendModeOff);

    // Right-column Mute pad (CC 59): holding it shows the bottom-row track
    // mute pads; a quick tap latches the view. Tapping the bottom pad toggles
    // that track's mute and the mute persists after the view closes.
    reset_memory();
    cc(pn::kPatternMuteCc, 127);
    sdk_pattern_notes_settings_poll(1000);
    sdk_pattern_notes_settings_poll(401000);
    require(sdk_pattern_notes_pattern_mute_view() != 0);
    pad(12);  // column 1 bottom row: track 2 mute
    require(mute_sets == 1);
    pad(11);  // column 0 bottom row: track 1 mute
    require(mute_sets == 2);
    cc(pn::kPatternMuteCc, 0);
    require(sdk_pattern_notes_pattern_mute_view() == 0);
    require(mute_sets == 2);
    tap_cc(pn::kPatternMuteCc);
    require(sdk_pattern_notes_pattern_mute_view() != 0);
    pad(12);  // unmute track 2
    require(mute_sets == 3);
    tap_cc(pn::kPatternMuteCc);
    require(sdk_pattern_notes_pattern_mute_view() == 0);
    pad(11);  // bottom row is a pattern pad again when the view is closed
    require(mute_sets == 3);

    // A same-buffer project reload bumps the generation: polling ends the
    // held fader without restoring old saved words into the new project.
    reset_memory();
    const i32 before_reload = live_word[1][22];
    hold_button(pn::kPatternSend1Cc);
    pad(52);
    const i32 target = pn::pattern_send_level_word(4);
    const u32 before_live = live_sets;
    ++generation;
    sdk_pattern_notes_settings_poll(503000);
    require(sdk_pattern_notes_send_mode() == opxy::pattern_notes::kSendModeOff);
    require(live_sets == before_live);
    require(live_word[1][22] == target && stored_word[1][22] == before_reload);

    // Disconnect reset while a temporary fader is held restores the saved word.
    reset_memory();
    const i32 saved_reset = live_word[0][22];
    hold_button(pn::kPatternSend1Cc);
    pad(51);
    sdk_pattern_notes_reset();
    require(sdk_pattern_notes_send_mode() == opxy::pattern_notes::kSendModeOff);
    require(live_word[0][22] == saved_reset && stored_word[0][22] == saved_reset);

    // Scene button hold: tapping an empty scene saves the active scene there;
    // holding Scene and tapping Session saves it to the next empty slot;
    // releasing Scene after a save returns to Pattern view. A normal Scene tap
    // queues scene selection. Shift + long press on a used scene flashes it red;
    // a second press deletes it and any other pad cancels.
    reset_memory();
    project_bytes[6] = 0;
    project_bytes[0x98 + 1] = 7;
    cc(pn::kScene, 127);
    require(sdk_pattern_notes_mode() == opxy::pattern_notes::kModeScenes);
    pad(11);  // descending bottom-left of page 0: scene 24
    require(project_bytes[0x98 + 24 * 33 + 0x20] == 1);
    require(project_bytes[0x98 + 24 * 33 + 1] == 7);
    cc(pn::kScene, 0);
    require(sdk_pattern_notes_mode() == opxy::pattern_notes::kModePatterns);
    // Hold Scene, tap Session: saves the current scene to lowest free slot 1.
    cc(pn::kScene, 127);
    cc(pn::kSession, 127);
    require(project_bytes[0x98 + 1 * 33 + 0x20] == 1);
    require(project_bytes[0x98 + 1 * 33 + 1] == 7);
    require(sdk_pattern_notes_mode() == opxy::pattern_notes::kModeScenes);
    cc(pn::kSession, 0);
    cc(pn::kScene, 0);
    require(sdk_pattern_notes_mode() == opxy::pattern_notes::kModePatterns);
    // A normal Scene tap selects a used scene through pattern_cc.
    cc(pn::kScene, 127);
    cc(pn::kScene, 0);
    require(sdk_pattern_notes_mode() == opxy::pattern_notes::kModeScenes);
    pad(11);
    require(pattern_cc::queued_scene_count == 1 && pattern_cc::queued_scenes[0] == 24);
    // A queued scene pad shows the queued bit (used, purple pulse); an unused
    // queued scene still shows the queued bit so it can pulse too.
    pattern_cc::queued_scene_value = 25;
    const u32 queued_state = sdk_pattern_notes_key_state(0, 0);
    require((queued_state & pn::kLedSceneQueued) != 0 &&
            (queued_state & pn::kLedSceneUsed) != 0 &&
            (queued_state & pn::kLedSceneCurrent) == 0);
    pattern_cc::queued_scene_value = 4;  // scene 3 (queued value is scene + 1)
    require(sdk_pattern_notes_key_state(3, 3) == (1u | pn::kLedSceneQueued));
    pattern_cc::queued_scene_value = 0;
    // Shift + long press on a used scene arms it to flash red; a short Shift
    // tap selects the scene and an armed delete cancels on any other pad.
    pattern_cc::queued_scene_count = 0;
    cc(pn::kPatternShiftPadCc, 127);
    sdk_pattern_notes_settings_poll(100000);
    pad(11);
    release_pad_note_on(11);  // short Shift tap selects scene 24
    require(pattern_cc::queued_scene_count == 1 && pattern_cc::queued_scenes[0] == 24);
    require((sdk_pattern_notes_key_state(0, 0) & pn::kLedSceneDelete) == 0);
    pattern_cc::queued_scene_count = 0;
    sdk_pattern_notes_settings_poll(200000);
    pad(11);
    sdk_pattern_notes_settings_poll(450000);  // 250 ms: not armed yet
    require((sdk_pattern_notes_key_state(0, 0) & pn::kLedSceneDelete) == 0);
    sdk_pattern_notes_settings_poll(550000);  // 350 ms: armed to flash red
    require((sdk_pattern_notes_key_state(0, 0) & pn::kLedSceneDelete) != 0);
    require((sdk_pattern_notes_key_state(1, 0) & pn::kLedSceneDelete) == 0);
    release_pad_note_on(11);  // release keeps the armed delete
    require((sdk_pattern_notes_key_state(0, 0) & pn::kLedSceneDelete) != 0);
    // Another pad cancels the armed delete and does nothing else.
    pad(12);
    release_pad_note_on(12);
    require((sdk_pattern_notes_key_state(0, 0) & pn::kLedSceneDelete) == 0);
    require(project_bytes[0x98 + 24 * 33 + 0x20] == 1);
    require(pattern_cc::queued_scene_count == 0);
    // Re-arm and press the same pad again: scene 24 is deleted.
    sdk_pattern_notes_settings_poll(600000);
    pad(11);
    sdk_pattern_notes_settings_poll(950000);
    release_pad_note_on(11);
    require((sdk_pattern_notes_key_state(0, 0) & pn::kLedSceneDelete) != 0);
    pad(11);  // second press confirms
    require(project_bytes[0x98 + 24 * 33 + 0x20] == 0);
    require(sdk_pattern_notes_key_state(0, 0) == 0);
    require(pattern_cc::queued_scene_count == 0);
    release_pad_note_on(11);
    // An unused scene does not arm a delete with Shift + long press.
    sdk_pattern_notes_settings_poll(1000000);
    pad(12);  // unused scene
    sdk_pattern_notes_settings_poll(1350000);
    require((sdk_pattern_notes_key_state(1, 0) & pn::kLedSceneDelete) == 0);
    release_pad_note_on(12);
    require(pattern_cc::queued_scene_count == 0);  // unused scenes do not queue
    // Changing mode cancels an armed scene delete.
    sdk_pattern_notes_settings_poll(1400000);
    pad(11);
    sdk_pattern_notes_settings_poll(1750000);
    release_pad_note_on(11);
    require((sdk_pattern_notes_key_state(1, 0) & pn::kLedSceneDelete) == 0);  // scene 25 unused
    require((sdk_pattern_notes_key_state(0, 0) & pn::kLedSceneDelete) == 0);  // scene 24 deleted
    cc(pn::kKeys, 127);
    cc(pn::kKeys, 0);
    require(sdk_pattern_notes_mode() == opxy::pattern_notes::kModeKeys);
    cc(pn::kScene, 127);
    cc(pn::kScene, 0);
    require(sdk_pattern_notes_mode() == opxy::pattern_notes::kModeScenes);
    cc(pn::kPatternShiftPadCc, 0);

    // Scene mode pages: bottom 4 rows show 32 scenes per page; Left/Right step
    // pages 0..3 and clamp. Top 4 rows show 32 song slots; holding a scene pad
    // and pressing the next slot appends the scene to the active song. The
    // playhead flag marks the current song entry while playback is enabled.
    reset_memory();
    project_bytes[6] = 0;
    project_bytes[7] = 0;
    project_bytes[0x98 + 24 * 33 + 0x20] = 1;  // scene 24 used
    project_bytes[0x98 + 3 * 33 + 0x20] = 1;   // scene 3 used
    project_bytes[0x98 + 56 * 33 + 0x20] = 1;  // scene 56 used (page 1)
    cc(pn::kScene, 127);
    cc(pn::kScene, 0);
    require(sdk_pattern_notes_mode() == opxy::pattern_notes::kModeScenes);
    require(sdk_pattern_notes_scene_page() == 0);
    require(sdk_pattern_notes_key_state(0, 0) ==
            (1u | pn::kLedSceneUsed));  // scene 24
    require(sdk_pattern_notes_key_state(3, 3) ==
            (1u | pn::kLedSceneUsed));  // scene 3
    require(sdk_pattern_notes_key_state(0, 7) == 0);  // song slot 0 empty
    tap_cc(pn::kArrowRight);
    require(sdk_pattern_notes_scene_page() == 1);
    require(sdk_pattern_notes_key_state(0, 0) ==
            (1u | pn::kLedSceneUsed));  // scene 56
    require(sdk_pattern_notes_key_state(3, 3) == 0);  // scene 59 unused
    tap_cc(pn::kArrowRight);
    require(sdk_pattern_notes_scene_page() == 2);
    tap_cc(pn::kArrowRight);
    require(sdk_pattern_notes_scene_page() == 3);
    tap_cc(pn::kArrowRight);
    require(sdk_pattern_notes_scene_page() == 3);  // clamped
    tap_cc(pn::kArrowLeft);
    tap_cc(pn::kArrowLeft);
    tap_cc(pn::kArrowLeft);
    require(sdk_pattern_notes_scene_page() == 0);
    tap_cc(pn::kArrowLeft);
    require(sdk_pattern_notes_scene_page() == 0);  // clamped
    // Hold scene 24 pad (col 0, row_up 0 = pad 11), press song slot 0 (col 0,
    // row_up 7 = pad 81): the slot appends scene 24.
    dirty_marks = 0;
    song_redraw_calls = 0;
    require(press_pad_raw(11) == 0);
    require(sdk_pattern_notes_key_state(0, 7) ==
            (1u | pn::kLedSongSlot | pn::kLedSongNext));
    require(pad(81) == 0 && last_on_velocity == 0);
    require(project_bytes[0x5401bc] == 24);
    require(*reinterpret_cast<u32*>(project_bytes + 0x5401bc + 0x60) == 1);
    require(project_bytes[8] == 1 && song_redraw_calls == 1);
    require((sdk_pattern_notes_key_state(0, 7) &
             (1u | pn::kLedSongSlot | pn::kLedSongPlayhead)) ==
            (1u | pn::kLedSongSlot | pn::kLedSongPlayhead));
    require((sdk_pattern_notes_key_state(1, 7) &
             (1u | pn::kLedSongSlot | pn::kLedSongNext)) ==
            (1u | pn::kLedSongSlot | pn::kLedSongNext));
    release_pad_note_on(11);
    require(sdk_pattern_notes_key_state(1, 7) == 0);
    // Hold scene 3 pad (col 3, row_up 3 = pad 44), append to slot 1 (pad 82).
    require(press_pad_raw(44) == 0);
    require(pad(82) == 0 && last_on_velocity == 0);
    release_pad_note_on(44);
    require(project_bytes[0x5401bc + 1] == 3);
    require(*reinterpret_cast<u32*>(project_bytes + 0x5401bc + 0x60) == 2);
    require(song_redraw_calls == 2);
    require(sdk_pattern_notes_key_state(2, 7) == 0);
    // Pressing a song slot without a held scene pad appends nothing.
    pad(81);
    require(*reinterpret_cast<u32*>(project_bytes + 0x5401bc + 0x60) == 2);
    // Playhead follows the controller song position (entry position - 1).
    *reinterpret_cast<u32*>(note_controller + 0x3064) = 1;
    require((sdk_pattern_notes_key_state(0, 7) & pn::kLedSongPlayhead) != 0);
    require((sdk_pattern_notes_key_state(1, 7) & pn::kLedSongPlayhead) == 0);
    *reinterpret_cast<u32*>(note_controller + 0x3064) = 2;
    require((sdk_pattern_notes_key_state(0, 7) & pn::kLedSongPlayhead) == 0);
    require((sdk_pattern_notes_key_state(1, 7) & pn::kLedSongPlayhead) != 0);
    *reinterpret_cast<u32*>(note_controller + 0x3064) = 3;  // past length
    require((sdk_pattern_notes_key_state(0, 7) & pn::kLedSongPlayhead) == 0);
    require((sdk_pattern_notes_key_state(1, 7) & pn::kLedSongPlayhead) == 0);
    *reinterpret_cast<u32*>(note_controller + 0x3064) = 1;
    project_bytes[7] = 0x10;  // song playback off
    require((sdk_pattern_notes_key_state(0, 7) & pn::kLedSongPlayhead) == 0);
    project_bytes[7] = 0;
    require((sdk_pattern_notes_key_state(0, 7) & pn::kLedSongPlayhead) != 0);
    require(press_pad_raw(11) == 0);
    require((sdk_pattern_notes_key_state(2, 7) &
             (1u | pn::kLedSongSlot | pn::kLedSongNext)) ==
            (1u | pn::kLedSongSlot | pn::kLedSongNext));
    release_pad_note_on(11);
    require(sdk_pattern_notes_key_state(2, 7) == 0);

    // Scene/Song: song slot taps queue a quantized cue, scene pads queue a
    // quantized launch, CC 69 is the held Label modifier and the fourth button
    // is Mute. Label cycles scene colours and pulses all song instances.
    reset_memory();
    project_bytes[6] = 0;
    project_bytes[7] = 0x10;  // Scene mode bit set (song playback off)
    project_bytes[0x98 + 24 * 33 + 0x20] = 1;
    project_bytes[0x98 + 3 * 33 + 0x20] = 1;
    project_bytes[0x98 + 5 * 33 + 0x20] = 1;
    project_bytes[0x5401bc] = 24;
    project_bytes[0x5401bc + 1] = 3;
    project_bytes[0x5401bc + 2] = 24;
    *reinterpret_cast<u32*>(project_bytes + 0x5401bc + 0x60) = 3;
    cc(pn::kScene, 127);
    cc(pn::kScene, 0);
    require(sdk_pattern_notes_mode() == opxy::pattern_notes::kModeScenes);
    // Tapping a used song slot queues that slot; nothing starts immediately.
    pattern_cc::song_queue_calls = 0;
    pattern_cc::queued_song_value = 0;
    pad(82);  // slot 1: scene 3
    require(pattern_cc::song_queue_calls == 1 &&
            pattern_cc::last_song_queue_slot == 1);
    require(project_bytes[7] == 0x10);
    require((sdk_pattern_notes_key_state(1, 7) & pn::kLedSceneQueued) != 0);
    require((sdk_pattern_notes_key_state(0, 7) & pn::kLedSceneQueued) == 0);
    pad(81);  // slot 0 queues and replaces the earlier cue
    require(pattern_cc::song_queue_calls == 2 &&
            pattern_cc::last_song_queue_slot == 0);
    require((sdk_pattern_notes_key_state(0, 7) & pn::kLedSceneQueued) != 0);
    // Tapping a used scene queues that scene.
    pattern_cc::queued_scene_count = 0;
    pad(11);  // scene 24
    require(pattern_cc::queued_scene_count == 1 && pattern_cc::queued_scenes[0] == 24);
    // The fourth right-column button (CC 59) is Mute, not Label; the third
    // (CC 69) is the held Label modifier.
    tap_cc(pn::kPatternMuteCc);  // short tap latches the mute view
    require(sdk_pattern_notes_scene_modifiers() == 0);
    require(sdk_pattern_notes_pattern_mute_view() != 0);
    tap_cc(pn::kPatternMuteCc);
    require(sdk_pattern_notes_pattern_mute_view() == 0);
    // A held Mute button is temporary and the bottom row mutes the current
    // bank; the held Label modifier (CC 69) is separate.
    cc(pn::kPatternMuteCc, 127);
    sdk_pattern_notes_settings_poll(900000);
    sdk_pattern_notes_settings_poll(1300000);
    require(sdk_pattern_notes_pattern_mute_view() != 0);
    pad(12);  // track 2 mute
    require(mute_sets == 1 && last_mute_track == 1 && last_mute_flags == pn::kMuteFlag);
    cc(pn::kPatternMuteCc, 0);
    require(sdk_pattern_notes_pattern_mute_view() == 0);
    // Shift + Left/Right switches banks in Scene mode so the mute pads reach
    // tracks 9-16.
    tap_arrow_shifted(pn::kArrowRight);
    require(pn::track_bank() == 1);
    cc(pn::kPatternMuteCc, 127);
    sdk_pattern_notes_settings_poll(1900000);
    sdk_pattern_notes_settings_poll(2300000);
    pad(11);  // bank 1, column 0: track 9 mute
    require(mute_sets == 2 && last_mute_track == 8);
    cc(pn::kPatternMuteCc, 0);
    tap_arrow_shifted(pn::kArrowLeft);
    require(pn::track_bank() == 0);
    // View pad in Scene mode shows the bottom-row bar lengths.
    pattern_cc::length_calls = 0;
    tap_cc(pn::kPatternViewCc);
    require(sdk_pattern_notes_pattern_bar_view() != 0);
    pad(11);  // bar 1
    require(pattern_cc::length_calls == 1 && pattern_cc::last_length_bars == 1);
    tap_cc(pn::kPatternViewCc);
    require(sdk_pattern_notes_pattern_bar_view() == 0);
    // Send and mixer buttons open the fader page in Scene mode too.
    tap_cc(pn::kPatternMixerCc);
    require(sdk_pattern_notes_send_mode() == opxy::pattern_notes::kSendModeVolume);
    pad(51);  // track 1 volume row_up 4
    require(stored_sets == 1 && last_stored_index == 41);
    tap_cc(pn::kPatternMixerCc);
    require(sdk_pattern_notes_send_mode() == opxy::pattern_notes::kSendModeOff);
    // Performance opens from Scene mode and returns to Scene mode.
    tap_cc(pn::kPatternPerformanceCc);
    require(sdk_pattern_notes_mode() == opxy::pattern_notes::kModePerformance);
    tap_cc(pn::kPatternPerformanceCc);
    require(sdk_pattern_notes_mode() == opxy::pattern_notes::kModeScenes);
    // Label on CC 69: tap cycles all instances of the scene; hold pulses all
    // its song instances and does not change the colour on release. The song
    // holds scene 3 at slot 1 ([24, 3, 24]); its default colour 0 shows as
    // Purple in the launchpad song column.
    pattern_cc::queued_scene_count = 0;
    pattern_cc::song_queue_calls = 0;
    const u32 colour_mask = pn::kLedSceneColourMask << pn::kLedSceneColourShift;
    require((sdk_pattern_notes_key_state(1, 7) & colour_mask) == 0);
    cc(pn::kSceneLabelCc, 127);
    require(sdk_pattern_notes_scene_modifiers() == pn::kSceneModifierLabel);
    pad(44);  // scene 3: colour 0 -> 1
    require(pattern_cc::queued_scene_count == 0);
    require(pattern_cc::song_queue_calls == 0);
    require((sdk_pattern_notes_key_state(3, 3) & colour_mask) ==
            (1u << pn::kLedSceneColourShift));
    require((sdk_pattern_notes_key_state(1, 7) & colour_mask) ==
            (1u << pn::kLedSceneColourShift));
    require((sdk_pattern_notes_key_state(0, 7) & colour_mask) == 0);
    require((sdk_pattern_notes_key_state(2, 7) & colour_mask) == 0);
    pad(82);  // slot 1 scene 3: colour 1 -> 2
    require((sdk_pattern_notes_key_state(3, 3) & colour_mask) ==
            (2u << pn::kLedSceneColourShift));
    require((sdk_pattern_notes_key_state(1, 7) & colour_mask) ==
            (2u << pn::kLedSceneColourShift));
    require(pattern_cc::queued_scene_count == 0 && pattern_cc::song_queue_calls == 0);
    sdk_pattern_notes_settings_poll(2400000);
    require(press_pad_raw(44) == 0);
    sdk_pattern_notes_settings_poll(2750000);
    require((sdk_pattern_notes_key_state(1, 7) & pn::kLedScenePulse) != 0);
    require((sdk_pattern_notes_key_state(0, 7) & pn::kLedScenePulse) == 0);
    require((sdk_pattern_notes_key_state(2, 7) & pn::kLedScenePulse) == 0);
    release_pad_note_on(44);
    require((sdk_pattern_notes_key_state(3, 3) & colour_mask) ==
            (2u << pn::kLedSceneColourShift));
    require((sdk_pattern_notes_key_state(1, 7) & pn::kLedScenePulse) == 0);
    cc(pn::kSceneLabelCc, 0);
    // Label blocks a scene pad that was pressed before Label was held.
    pattern_cc::queued_scene_count = 0;
    sdk_pattern_notes_settings_poll(2800000);
    press_pad_raw(46);  // scene 5 held
    cc(pn::kSceneLabelCc, 127);
    release_pad_note_on(46);
    require(pattern_cc::queued_scene_count == 0);
    cc(pn::kSceneLabelCc, 0);
    // Holding a scene pad and tapping a song slot appends that scene to the
    // song and clears the Scene-mode bit.
    project_bytes[7] = 0x10;
    pattern_cc::song_queue_calls = 0;
    sdk_pattern_notes_settings_poll(2900000);
    require(press_pad_raw(44) == 0);  // scene 3 held
    pad(81);  // append at slot 0
    require(project_bytes[7] == 0);
    require(*reinterpret_cast<u32*>(project_bytes + 0x5401bc + 0x60) == 4);
    require(project_bytes[0x5401bc] == 3 && project_bytes[0x5401bc + 1] == 24 &&
            project_bytes[0x5401bc + 2] == 3 && project_bytes[0x5401bc + 3] == 24);
    require(pattern_cc::song_queue_calls == 0);
    release_pad_note_on(44);
    // A short Shift tap on a used song slot queues its cue on release.
    project_bytes[7] = 0x10;
    cc(pn::kPatternShiftPadCc, 127);
    pattern_cc::song_queue_calls = 0;
    sdk_pattern_notes_settings_poll(3000000);
    press_pad_raw(82);  // slot 1: scene 24 now
    release_pad_note_on(82);
    require(pattern_cc::song_queue_calls == 1 &&
            pattern_cc::last_song_queue_slot == 1);
    // Shift + long press on a song slot arms delete (red pulse); a second
    // press removes that entry and shifts later entries down.
    sdk_pattern_notes_settings_poll(3100000);
    require(press_pad_raw(82) == 0);
    sdk_pattern_notes_settings_poll(3500000);
    release_pad_note_on(82);
    require((sdk_pattern_notes_key_state(1, 7) &
             (1u | pn::kLedSongSlot | pn::kLedSceneDelete)) ==
            (1u | pn::kLedSongSlot | pn::kLedSceneDelete));
    // Another pad cancels the armed delete even with a modifier held, and
    // does nothing else.
    cc(pn::kSceneLabelCc, 127);
    pad(46);  // scene 5
    require((sdk_pattern_notes_key_state(1, 7) & pn::kLedSceneDelete) == 0);
    release_pad_note_on(46);
    cc(pn::kSceneLabelCc, 0);
    // Re-arm the song-slot delete and confirm it.
    sdk_pattern_notes_settings_poll(3600000);
    require(press_pad_raw(82) == 0);
    sdk_pattern_notes_settings_poll(4000000);
    release_pad_note_on(82);
    pad(82);  // confirm delete
    require(*reinterpret_cast<u32*>(project_bytes + 0x5401bc + 0x60) == 3);
    require(project_bytes[0x5401bc] == 3 && project_bytes[0x5401bc + 1] == 3 &&
            project_bytes[0x5401bc + 2] == 24);
    // Shift + long press on a used scene deletes the scene and removes all
    // its entries from the song, even while the Scene-mode song bit is set.
    project_bytes[7] = 0x10;
    project_bytes[0x98 + 3 * 33 + 1] = 7;
    sdk_pattern_notes_settings_poll(4100000);
    require(press_pad_raw(44) == 0);  // scene 3
    sdk_pattern_notes_settings_poll(4500000);
    release_pad_note_on(44);
    require((sdk_pattern_notes_key_state(3, 3) & pn::kLedSceneDelete) != 0);
    pad(44);  // confirm delete
    require(project_bytes[0x98 + 3 * 33 + 0x20] == 0);
    require(project_bytes[0x98 + 3 * 33 + 1] == 0);
    require(*reinterpret_cast<u32*>(project_bytes + 0x5401bc + 0x60) == 1);
    require(project_bytes[0x5401bc] == 24);
    require(project_bytes[7] == 0);
    require(sdk_pattern_notes_key_state(3, 3) == 0);
    cc(pn::kPatternShiftPadCc, 0);
    // Deleting the current scene clears its record, so it cannot come back.
    reset_memory();
    project_bytes[6] = 3;  // current scene
    project_bytes[7] = 0x10;
    project_bytes[0x98 + 3 * 33 + 0] = 2;
    project_bytes[0x98 + 3 * 33 + 1] = 5;
    project_bytes[0x98 + 3 * 33 + 0x20] = 1;
    project_bytes[0x98 + 24 * 33 + 0x20] = 1;
    project_bytes[0x5401bc] = 3;
    project_bytes[0x5401bc + 1] = 24;
    project_bytes[0x5401bc + 2] = 3;
    *reinterpret_cast<u32*>(project_bytes + 0x5401bc + 0x60) = 3;
    cc(pn::kScene, 127);
    cc(pn::kScene, 0);
    require(sdk_pattern_notes_mode() == opxy::pattern_notes::kModeScenes);
    cc(pn::kPatternShiftPadCc, 127);
    sdk_pattern_notes_settings_poll(5000000);
    require(press_pad_raw(44) == 0);  // current scene 3
    sdk_pattern_notes_settings_poll(5400000);
    release_pad_note_on(44);
    pad(44);  // confirm delete
    require(project_bytes[0x98 + 3 * 33 + 0] == 0);
    require(project_bytes[0x98 + 3 * 33 + 1] == 0);
    require(project_bytes[0x98 + 3 * 33 + 0x20] == 0);
    require(*reinterpret_cast<u32*>(project_bytes + 0x5401bc + 0x60) == 1);
    require(project_bytes[0x5401bc] == 24);
    require(project_bytes[7] == 0);
    require(sdk_pattern_notes_key_state(3, 3) == 0);
    cc(pn::kPatternShiftPadCc, 0);

    // The Shift pad is a modifier only: holding Launchpad CC 19 and tapping a
    // used pattern pad launches it on release, and a short Shift tap never
    // deletes.
    reset_memory();
    cc(pn::kPatternShiftPadCc, 127);
    pad(71);  // track 1, pattern 2 (page 0, row 1)
    require(pattern_cc::launches == 0);  // waits for release
    release_pad_note_on(71);
    require(pattern_cc::launches == 1 && pattern_cc::last_launch_value == 2);
    require(pattern_cc::delete_calls == 0);
    require(sdk_pattern_notes_active_pattern() == 2);
    cc(pn::kPatternShiftPadCc, 0);
    // Selecting another track, from the XY or the Launchpad, drops the last
    // triggered pattern so the bar display follows the selected track's
    // current pattern instead of keeping the old track's pattern.
    selected = 1;  // XY selects track 2
    sdk_pattern_notes_settings_poll(1000);
    require(sdk_pattern_notes_selected_track() == 1);
    require(sdk_pattern_notes_active_pattern() == 17);  // track 2 pattern 1
    selected = 15;  // XY selects track 16
    sdk_pattern_notes_settings_poll(2000);
    require(sdk_pattern_notes_selected_track() == 15);
    require(sdk_pattern_notes_active_pattern() == 241);  // track 16 pattern 1
    reset_memory();
    selected = 4;
    require(sdk_pattern_notes_selected_track() == 4);
    selected = 200;  // invalid stock byte falls back to the chosen track
    require(sdk_pattern_notes_selected_track() == 0);
    reset_memory();
    pad(71);
    require(sdk_pattern_notes_active_pattern() == 2);
    selected = 1;  // XY selects track 2
    tap_cc(pn::kKeys);
    require(sdk_pattern_notes_keys_track() == 1);
    require(sdk_pattern_notes_selected_track() == 1);
    require(sdk_pattern_notes_active_pattern() == 2);  // Pattern view cache unchanged
    // The right column no longer selects a Keys track in primary mode or sets
    // pattern length. Pattern length is the default Keys top-corner page:
    // Left/Right cycle BAR -> ARP -> SNAPSHOT -> BAR, and a long press
    // on a bar pad sets the active track's current pattern length directly.
    require(sdk_pattern_notes_pattern_length_hold() == 0);
    pattern_cc::length_calls = 0;
    cc(pn::kTrackTopCc - 10, 127);
    sdk_pattern_notes_settings_poll(401000);
    cc(pn::kTrackTopCc - 10, 0);
    require(pattern_cc::length_calls == 0);
    require(sdk_pattern_notes_keys_track() == 1);
    require(sdk_pattern_notes_selected_track() == 1);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerBars);
    tap_cc(pn::kArrowRight);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerArp);
    tap_cc(pn::kArrowRight);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerSnapshot);
    tap_cc(pn::kArrowRight);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerBars);
    pattern_cc::bars_value = 4;
    pattern_cc::playing_bar_value = 2;
    // Bars page: 2x4 pads, row_up 7 columns 0..3 are bars 1..4 and row_up 6
    // columns 0..3 are bars 5..8. Columns 4..6 of row_up 6 hold Double and
    // Clear; column 7 is the full-height column 8 view.
    require(sdk_pattern_notes_key_state(0, 7) ==
            (1u | opxy::pattern_notes::kLedPatternBar | 2u));
    require(sdk_pattern_notes_key_state(1, 7) ==
            (1u | opxy::pattern_notes::kLedPatternBar | 2u | 4u));
    require(sdk_pattern_notes_key_state(2, 7) ==
            (1u | opxy::pattern_notes::kLedPatternBar | 2u));
    require(sdk_pattern_notes_key_state(3, 7) ==
            (1u | opxy::pattern_notes::kLedPatternBar | 2u));
    for (u32 column = 4; column < 8; ++column)
        require(sdk_pattern_notes_key_state(column, 7) == 0);
    require(sdk_pattern_notes_key_state(0, 6) ==
            (1u | opxy::pattern_notes::kLedPatternBar));
    require(sdk_pattern_notes_key_state(3, 6) ==
            (1u | opxy::pattern_notes::kLedPatternBar));
    require(sdk_pattern_notes_key_state(5, 6) ==
            (1u | opxy::pattern_notes::kLedClear));
    require(sdk_pattern_notes_key_state(6, 6) ==
            (1u | opxy::pattern_notes::kLedClear));
    require(sdk_pattern_notes_key_state(4, 6) ==
            (1u | opxy::pattern_notes::kLedDouble | 2u));
    require(sdk_pattern_notes_key_state(7, 6) == 0);
    require(sdk_pattern_notes_key_state(6, 5) ==
            (1u | opxy::pattern_notes::kLedUndo));
    // Short tap does nothing; a 0.4 s long press queues bar 2 for track 2's
    // current pattern while the pad is still held.
    sdk_pattern_notes_settings_poll(1000);
    require(pad(82) == 1 && last_on_velocity == 0);
    sdk_pattern_notes_settings_poll(101000);
    require(pattern_cc::length_calls == 0);
    release_pad_note_on(82);
    require(pattern_cc::length_calls == 0);
    sdk_pattern_notes_settings_poll(200000);
    require(pad(82) == 1 && last_on_velocity == 0);
    sdk_pattern_notes_settings_poll(600000);
    require(pattern_cc::length_calls == 1 &&
            pattern_cc::last_length_track == 1 &&
            pattern_cc::last_length_pattern == 0 &&
            pattern_cc::last_length_bars == 2);
    release_pad_note_on(82);
    require(pattern_cc::length_calls == 1);
    // Bar 8 is row_up 6 column 3 (note 74); a long press sets 8 bars.
    sdk_pattern_notes_settings_poll(700000);
    require(pad(74) == 1 && last_on_velocity == 0);
    sdk_pattern_notes_settings_poll(1100000);
    require(pattern_cc::length_calls == 2 && pattern_cc::last_length_bars == 8);
    release_pad_note_on(74);
    tap_cc(pn::kArrowLeft);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerSnapshot);
    tap_cc(pn::kArrowLeft);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerArp);
    pattern_cc::bars_value = 1;
    pattern_cc::playing_bar_value = 0;

    // Changing the Keys subpage with Left/Right shows the page name on the XY
    // screen as a reminder popup.
    reset_memory();
    tap_cc(pn::kKeys);
    tap_cc(pn::kArrowRight);
    sdk_pattern_notes_settings_poll(1000);
    require(std::strcmp(last_popup, "ARP") == 0);
    tap_cc(pn::kArrowRight);
    sdk_pattern_notes_settings_poll(2000);
    require(std::strcmp(last_popup, "SNAPSHOT") == 0);
    tap_cc(pn::kArrowRight);
    sdk_pattern_notes_settings_poll(3000);
    require(std::strcmp(last_popup, "BAR") == 0);
    tap_cc(pn::kArrowLeft);
    sdk_pattern_notes_settings_poll(4000);
    require(std::strcmp(last_popup, "SNAPSHOT") == 0);
    // The popup is not shown in expanded view or other modes.
    tap_cc(pn::kKeys);  // expanded view
    last_popup[0] = 0;
    tap_cc(pn::kArrowRight);
    sdk_pattern_notes_settings_poll(7000);
    require(last_popup[0] == 0);
    tap_cc(pn::kKeys);

    // Keys view follows the XY's active track, including tracks 9 to 16.
    // Keys notes route there; column 8 bars and keys page bars act on that
    // track's current pattern. Changing the XY track resets the column 8 view.
    reset_memory();
    project_bytes[0x98 + 1] = 2;  // track 2 current pattern 3 (index 2)
    project_bytes[0x98 + 4] = 1;  // track 5 current pattern 2 (index 1)
    selected = 1;  // XY active track 2
    tap_cc(pn::kKeys);
    require(sdk_pattern_notes_keys_track() == 1);
    require(sdk_pattern_notes_selected_track() == 1);
    require(pad(11) == 1 && last_on_velocity == 127);  // plays on track 2
    release_pad(11);
    selected = 4;  // XY selects track 5 while Keys view is open
    sdk_pattern_notes_settings_poll(1000);
    require(sdk_pattern_notes_keys_track() == 4);
    require(sdk_pattern_notes_selected_track() == 4);
    require(pad(11) == 4 && last_on_velocity == 127);  // plays on track 5
    release_pad(11);
    selected = 15;  // XY selects track 16: custom keys page, blank
    sdk_pattern_notes_settings_poll(2000);
    require(sdk_pattern_notes_keys_track() == 15);
    require(pad(11) == 15 && last_on_velocity == 0);  // track 16 page is blank
    release_pad_note_on(11);
    selected = 7;  // XY selects track 8 (last hybrid instrument track)
    sdk_pattern_notes_settings_poll(2000);
    require(sdk_pattern_notes_keys_track() == 7);
    require(pad(11) == 7 && last_on_velocity == 127);
    release_pad(11);
    // The active instrument track is already on the hybrid keys page.
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Blank);
    pattern_cc::length_calls = 0;
    cc(pn::kTrackTopCc - 10, 127);
    sdk_pattern_notes_settings_poll(401000);
    cc(pn::kTrackTopCc - 10, 0);
    require(pattern_cc::length_calls == 0);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerBars);
    require(sdk_pattern_notes_key_state(5, 6) ==
            (1u | opxy::pattern_notes::kLedClear));
    require(sdk_pattern_notes_key_state(6, 6) ==
            (1u | opxy::pattern_notes::kLedClear));
    require(sdk_pattern_notes_key_state(4, 6) ==
            (1u | opxy::pattern_notes::kLedDouble | 2u));
    // Switch to the Arp page: the top-left cells hold the arpeggiator, and
    // Double/Clear are dark outside the Bars page.
    tap_cc(pn::kArrowRight);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerArp);
    require(sdk_pattern_notes_key_state(0, 7) ==
            (1u | opxy::pattern_notes::kLedArpToggle));
    require(sdk_pattern_notes_key_state(5, 6) == 0);
    require(sdk_pattern_notes_key_state(6, 6) == 0);
    require(sdk_pattern_notes_key_state(4, 6) == 0);
    // The top-left column 2 row 1 cell is the arpeggiator rate-up pad.
    arp_on_flags[7] = 1;
    const u32 arp_sets_before = arp_param_sets;
    require(pad(82) == 7 && last_on_velocity == 0);
    require(arp_param_sets > arp_sets_before && last_arp_track == 7 &&
            last_arp_slot == 0);
    // Return to XY track 2: the active track's current pattern is pattern 3
    // and the track change keeps the Arp subpage.
    selected = 1;
    sdk_pattern_notes_settings_poll(3000);
    require(sdk_pattern_notes_keys_track() == 1);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Blank);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerArp);
    tap_cc(pn::kArrowLeft);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerBars);
    require(sdk_pattern_notes_key_state(5, 6) ==
            (1u | opxy::pattern_notes::kLedClear));
    pattern_cc::length_calls = 0;
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerBars);
    pattern_cc::bars_value = 1;
    sdk_pattern_notes_settings_poll(3100);
    require(pad(82) == 1 && last_on_velocity == 0);  // bar 2, top row
    sdk_pattern_notes_settings_poll(403100);
    require(pattern_cc::length_calls == 1 &&
            pattern_cc::last_length_track == 1 &&
            pattern_cc::last_length_pattern == 2 &&
            pattern_cc::last_length_bars == 2);
    release_pad_note_on(82);
    // A track change keeps the top-corner subpage.
    tap_cc(pn::kArrowRight);  // Bars -> Arp
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerArp);
    selected = 4;
    sdk_pattern_notes_settings_poll(4100);
    require(sdk_pattern_notes_keys_track() == 4);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerArp);
    selected = 1;
    sdk_pattern_notes_settings_poll(4200);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerArp);
    tap_cc(pn::kArrowLeft);
    // Leaving and re-entering Keys follows the XY track chosen in Pattern view.
    tap_cc(pn::kSession);
    require(sdk_pattern_notes_mode() == opxy::pattern_notes::kModePatterns);
    selected = 4;
    sdk_pattern_notes_settings_poll(4000);
    require(sdk_pattern_notes_selected_track() == 4);
    require(sdk_pattern_notes_active_pattern() == 4u * 16u + 2u);
    tap_cc(pn::kKeys);
    require(sdk_pattern_notes_mode() == opxy::pattern_notes::kModeKeys);
    require(sdk_pattern_notes_keys_track() == 4);
    require(sdk_pattern_notes_selected_track() == 4);

    // Pattern copy: hold a used pattern pad and press an empty pad in the same
    // track. The target queues a copy and does not launch; the physical release
    // of the source ends the copy chord.
    reset_memory();
    require(sdk_pattern_notes_active_pattern() == 1);
    pattern_cc::copy_calls = 0;
    require(pad(81) == 0 && last_on_velocity == 0);  // source: track 1 pattern 1
    require(pattern_cc::copy_calls == 0);
    require(pad(71) == 0 && last_on_velocity == 0);  // empty pattern 2
    require(pattern_cc::copy_calls == 1 && pattern_cc::last_copy_track == 0 &&
            pattern_cc::last_copy_source == 0 && pattern_cc::last_copy_target == 1);
    require(pattern_cc::launches == 1);
    release_pad_note_on(81);
    require(pad(71) == 0 && last_on_velocity == 0);  // no source held: normal launch
    require(pattern_cc::copy_calls == 1 && pattern_cc::launches == 2);
    // Copying to the next slot past the count uses the create pad without
    // creating an empty pattern first.
    reset_memory();
    pattern_cc::pattern_count_value = 2;
    require(pad(81) == 0 && last_on_velocity == 0);
    require(pad(61) == 0 && last_on_velocity == 0);  // pattern 3 is the next slot
    require(pattern_cc::copy_calls == 1 && pattern_cc::last_copy_target == 2 &&
            pattern_cc::create_calls == 0 && pattern_cc::launches == 1);
    // Pattern creation needs Shift: without it a pad past the last existing
    // pattern does nothing, and with the Shift pad held only the next pattern
    // pad creates and makes active.
    reset_memory();
    pattern_cc::pattern_count_value = 2;
    require(sdk_pattern_notes_pattern_create_shift() == 0);
    require(pad(61) == 0 && last_on_velocity == 0);  // pattern 3, no Shift
    require(pattern_cc::create_calls == 0 && pattern_cc::launches == 0);
    cc(pn::kPatternShiftPadCc, 127);
    require(sdk_pattern_notes_pattern_create_shift() == 1);
    require(pad(61) == 0 && last_on_velocity == 0);  // pattern 3 creates pattern 3
    require(pattern_cc::create_calls == 1);
    pattern_cc::pattern_count_value = 3;  // stock adds the new pattern
    require(sdk_pattern_notes_active_pattern() == 3);
    require(pad(51) == 0 && last_on_velocity == 0);  // pattern 4 also creates the next
    require(pattern_cc::create_calls == 2);
    require(pad(41) == 0 && last_on_velocity == 0);  // pattern 5 is beyond the next slot
    require(pattern_cc::create_calls == 2);
    pattern_cc::pattern_count_value = 4;
    require(pad(31) == 0 && last_on_velocity == 0);  // pattern 6 is beyond the next slot
    require(pattern_cc::create_calls == 2);
    require(sdk_pattern_notes_active_pattern() == 4);
    cc(pn::kPatternShiftPadCc, 0);
    require(sdk_pattern_notes_pattern_create_shift() == 0);
    // A non-empty pattern is not overwritten: the pad launches it normally.
    reset_memory();
    pattern_cc::empty_pattern = false;
    require(pad(81) == 0 && last_on_velocity == 0);
    require(pad(71) == 0 && last_on_velocity == 0);
    require(pattern_cc::copy_calls == 0 && pattern_cc::launches == 2);

    // Pattern view right-column bar buttons are gone: the top four buttons
    // are dark and inert, and pattern_length_hold() always reports nothing.
    reset_memory();
    pattern_cc::length_calls = 0;
    sdk_pattern_notes_settings_poll(1000);
    cc(pn::kTrackTopCc, 127);
    sdk_pattern_notes_settings_poll(401000);
    require(sdk_pattern_notes_pattern_length_hold() == 0);
    cc(pn::kTrackTopCc, 0);
    cc(pn::kTrackTopCc - 10, 127);
    sdk_pattern_notes_settings_poll(801000);
    cc(pn::kTrackTopCc - 10, 0);
    cc(pn::kTrackTopCc - 20, 127);
    sdk_pattern_notes_settings_poll(1201000);
    cc(pn::kTrackTopCc - 20, 0);
    cc(pn::kTrackTopCc - 30, 127);
    sdk_pattern_notes_settings_poll(1601000);
    cc(pn::kTrackTopCc - 30, 0);
    require(pattern_cc::length_calls == 0);
    require(sdk_pattern_notes_pattern_length_hold() == 0);

    // Tapping the right-column Performance pad (CC 89) while in Pattern view
    // opens Performance and keeps it open; the bottom three rows hold the 24
    // punch-in FX and pressing one triggers it on track 9. A second tap returns
    // to Pattern view. Session no longer opens Performance.
    reset_memory();
    tap_cc(pn::kSession);
    require(sdk_pattern_notes_mode() == opxy::pattern_notes::kModePatterns);
    cc(pn::kPatternPerformanceCc, 127);
    cc(pn::kPatternPerformanceCc, 0);
    require(sdk_pattern_notes_mode() == opxy::pattern_notes::kModePerformance);
    require(sdk_pattern_notes_key_state(0, 2) ==
            (1u | 16u | opxy::pattern_notes::kLedPerformancePercussion));
    require(sdk_pattern_notes_key_state(3, 2) ==
            (1u | 16u | opxy::pattern_notes::kLedPerformancePercussion));
    require(sdk_pattern_notes_key_state(4, 2) == (1u | 16u));
    require(sdk_pattern_notes_key_state(0, 3) ==
            (1u | opxy::pattern_notes::kLedPerformanceTape));
    require(sdk_pattern_notes_key_state(7, 5) ==
            (1u | opxy::pattern_notes::kLedPerformanceTape));
    require(sdk_pattern_notes_key_state(0, 6) ==
            (1u | 16u | opxy::pattern_notes::kLedPerformanceSendLow));
    require(sdk_pattern_notes_key_state(7, 7) ==
            (1u | 16u | opxy::pattern_notes::kLedPerformanceSendHigh));
    require(pad(31) == pn::kPunchInTrack && last_on_velocity == 127 &&
            last_on_note == 53);  // bottom-left drum group, top row
    require((sdk_pattern_notes_key_state(0, 2) & 4u) != 0);
    require(release_pad(31) == pn::kPunchInTrack);
    require((sdk_pattern_notes_key_state(0, 2) & 4u) == 0);
    // Tape keys play on track 13 (track 14) with velocity and keep their note
    // through the Brain map. Bottom-left is MIDI 53.
    require(pad(41) == pn::kTapeTrack && last_on_note == 53 &&
            last_on_velocity == 127);
    require((sdk_pattern_notes_key_state(0, 3) & 4u) != 0);
    require(sdk_pattern_notes_brain_start(pn::kTapeTrack, 53, nullptr) == 53);
    require(release_pad(41) == pn::kTapeTrack);
    require(sdk_pattern_notes_brain_start(pn::kTapeTrack, 53, nullptr) == 54);
    require(pad(68) == pn::kTapeTrack && last_on_note == 76 &&
            last_on_velocity == 127);  // top-right tape key
    require(release_pad(68) == pn::kTapeTrack);
    // Send rows: the top row (row_up 7) sets Send 1 (word 22) to maximum while
    // held and the second row (row_up 6) sets Send 2 (word 23) to maximum.
    // Each row restores only its own send on release; a press plays no note
    // and changes live words only.
    const i32 perf_saved22 = live_word[0][22], perf_saved23 = live_word[0][23];
    const i32 perf_saved7_22 = live_word[7][22], perf_saved7_23 = live_word[7][23];
    const u32 stored_before = stored_sets;
    require(pad(71) == 0 && last_on_velocity == 0);  // row_up 6, column 0
    require(live_word[0][22] == perf_saved22 && live_word[0][23] == 0x7fffffff);
    require(stored_word[0][22] == perf_saved22 &&
            stored_word[0][23] == perf_saved23);
    // Holding the top row on the same track sets Send 1 too and leaves
    // Send 2; releasing the second row restores Send 2 but not Send 1.
    require(pad(81) == 0 && last_on_velocity == 0);  // row_up 7, column 0
    require(live_word[0][22] == 0x7fffffff && live_word[0][23] == 0x7fffffff);
    require(release_pad(71) == 0);
    require(live_word[0][22] == 0x7fffffff && live_word[0][23] == perf_saved23);
    require(release_pad(81) == 0);
    require(live_word[0][22] == perf_saved22 && live_word[0][23] == perf_saved23);
    require(pad(88) == 0 && last_on_velocity == 0);  // row_up 7, column 7
    require(live_word[7][22] == 0x7fffffff && live_word[7][23] == perf_saved7_23);
    require(release_pad(88) == 0);
    require(live_word[7][22] == perf_saved7_22 && live_word[7][23] == perf_saved7_23);
    // Disconnect reset restores active send previews too.
    require(pad(71) == 0 && last_on_velocity == 0);
    require(live_word[0][23] == 0x7fffffff);
    sdk_pattern_notes_reset();
    require(live_word[0][22] == perf_saved22 && live_word[0][23] == perf_saved23);
    require(stored_sets == stored_before);
    cc(pn::kPatternPerformanceCc, 127);
    require(sdk_pattern_notes_mode() == opxy::pattern_notes::kModePerformance);
    cc(pn::kPatternPerformanceCc, 0);
    require(sdk_pattern_notes_mode() == opxy::pattern_notes::kModePatterns);

    // Pattern delete: Shift + long press on an existing pattern pad arms it
    // (pulsing red); a second press deletes it; any other pad cancels. A short
    // Shift tap launches the pattern on release. No separate view opens.
    reset_memory();
    cc(pn::kPatternShiftPadCc, 127);
    sdk_pattern_notes_settings_poll(1000);
    pad(81);  // track 1 pattern 1: Shift + short press, launch on release
    require(pattern_cc::launches == 0);
    sdk_pattern_notes_settings_poll(2000);
    release_pad_note_on(81);
    require(pattern_cc::launches == 1 && pattern_cc::last_launch_value == 1);
    require(pattern_cc::delete_calls == 0);
    require(sdk_pattern_notes_active_pattern() == 1);
    // Hold for 250 ms: below the 350 ms default long press time.
    sdk_pattern_notes_settings_poll(10000);
    pad(81);
    require(sdk_pattern_notes_pattern_delete_hold() == 0);
    sdk_pattern_notes_settings_poll(260000);
    require(sdk_pattern_notes_pattern_delete_hold() == 0);
    sdk_pattern_notes_settings_poll(360000);  // 350 ms: armed to pulse red
    require(sdk_pattern_notes_pattern_delete_hold() == 1);
    release_pad_note_on(81);  // release keeps it armed for a second press
    require(sdk_pattern_notes_pattern_delete_hold() == 1);
    require(pattern_cc::delete_calls == 0);
    pad(81);  // second press confirms the delete
    require(sdk_pattern_notes_pattern_delete_hold() == 0);
    require(pattern_cc::delete_calls == 1 && pattern_cc::last_delete_track == 0 &&
            pattern_cc::last_delete_pattern == 0);
    require(sdk_pattern_notes_active_pattern() == 1);  // cache cleared, falls back
    release_pad_note_on(81);
    require(pattern_cc::delete_calls == 1);
    // Another pad cancels an armed pattern delete and does nothing else.
    sdk_pattern_notes_settings_poll(1000000);
    pad(81);
    sdk_pattern_notes_settings_poll(1350000);
    release_pad_note_on(81);
    require(sdk_pattern_notes_pattern_delete_hold() == 1);
    const u32 launches_cancel = pattern_cc::launches;
    pad(82);  // track 2 pattern 1
    release_pad_note_on(82);
    require(sdk_pattern_notes_pattern_delete_hold() == 0);
    require(pattern_cc::delete_calls == 1 && pattern_cc::launches == launches_cancel);
    // A project generation change while held cancels the candidate.
    sdk_pattern_notes_settings_poll(2000000);
    pad(81);
    sdk_pattern_notes_settings_poll(2350000);
    require(sdk_pattern_notes_pattern_delete_hold() == 1);
    ++generation;
    sdk_pattern_notes_settings_poll(2350001);
    require(sdk_pattern_notes_pattern_delete_hold() == 0);
    release_pad_note_on(81);
    require(pattern_cc::delete_calls == 1);
    // The long press time setting changes the threshold: short is 150 ms.
    reset_memory();
    pattern_cc::long_press_value = opxy::platform::pattern_cc::kLongPressShort;
    cc(pn::kPatternShiftPadCc, 127);
    sdk_pattern_notes_settings_poll(3000000);
    pad(81);
    sdk_pattern_notes_settings_poll(3140000);  // 140 ms: not armed
    require(sdk_pattern_notes_pattern_delete_hold() == 0);
    sdk_pattern_notes_settings_poll(3150000);  // 150 ms: armed
    require(sdk_pattern_notes_pattern_delete_hold() == 1);
    release_pad_note_on(81);
    pad(81);
    require(pattern_cc::delete_calls == 1);
    release_pad_note_on(81);
    pattern_cc::long_press_value = opxy::platform::pattern_cc::kLongPressLong;
    // Deleting another track's pattern keeps the active pattern on track 1.
    reset_memory();
    cc(pn::kPatternShiftPadCc, 127);
    pad(81);  // launch track 1, pattern 1 on a short Shift tap
    release_pad_note_on(81);
    require(pattern_cc::launches == 1);
    require(sdk_pattern_notes_active_pattern() == 1);
    sdk_pattern_notes_settings_poll(4000000);
    pad(82);  // track 2 pattern 1
    sdk_pattern_notes_settings_poll(4350000);
    require(sdk_pattern_notes_pattern_delete_hold() == 17);  // track 2 pattern 1
    release_pad_note_on(82);
    pad(82);  // confirm
    require(pattern_cc::delete_calls == 1 && pattern_cc::last_delete_track == 1 &&
            pattern_cc::last_delete_pattern == 0);
    release_pad_note_on(82);
    require(sdk_pattern_notes_active_pattern() == 1);
    // A short Session tap selects Pattern view and does not open Performance.
    cc(pn::kSession, 127);
    cc(pn::kSession, 0);
    require(sdk_pattern_notes_mode() == opxy::pattern_notes::kModePatterns);
    cc(pn::kSession, 127);
    cc(pn::kSession, 0);
    require(sdk_pattern_notes_mode() == opxy::pattern_notes::kModePatterns);
    cc(pn::kPatternShiftPadCc, 0);
    require(sdk_pattern_notes_pattern_delete_view() == 0);
    // Normal pattern launches still work and right-column controls stay active.
    const u32 launches_before = pattern_cc::launches;
    const u32 lengths_before = pattern_cc::length_calls;
    pad(81);
    require(pattern_cc::length_calls == lengths_before &&
            pattern_cc::launches == launches_before + 1);
    release_pad_note_on(81);

    // Drum page: the right-column Mute pad (CC 59) is a held or tap-latched
    // modifier that replaces Shift + drum pad to turn that pad's volume off
    // or restore its saved level. Clear pads sit at row_up 6 columns 5 and 6;
    // the three green velocity modifiers sit in column 6 rows 0..2.
    reset_memory();
    {
        notes::Container list = {};
        list.slots[0].note = notes::Note{0, 480, 53, 100, 0, 0};
        list.slots[1].note = notes::Note{480, 480, 60, 90, 0, 0};
        list.slots[0].previous = -1;
        list.slots[0].next = 1;
        list.slots[1].previous = 0;
        list.slots[1].next = -1;
        for (u32 i = 2; i < notes::capacity; ++i) {
            list.slots[i].previous = -1;
            list.slots[i].next = i + 1 < notes::capacity ? static_cast<i16>(i + 1) : -1;
        }
        list.head = 0;
        list.tail = 1;
        list.free = 2;
        list.count = 2;
        std::memcpy(project_bytes + 0xd7c + 0x457c, &list, sizeof list);
    }
    engine_id = 3;
    tap_cc(pn::kKeys);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerBars);
    require(sdk_pattern_notes_keys_mute() == 0);
    require(sdk_pattern_notes_key_state(5, 6) ==
            (1u | opxy::pattern_notes::kLedClear));
    require(sdk_pattern_notes_key_state(6, 6) ==
            (1u | opxy::pattern_notes::kLedClear));
    require(sdk_pattern_notes_key_state(4, 6) ==
            (1u | opxy::pattern_notes::kLedDouble | 2u));
    require(sdk_pattern_notes_key_state(6, 3) ==
            (1u | opxy::pattern_notes::kLedPitchBendUp | 4u));
    require(sdk_pattern_notes_key_state(6, 2) ==
            (1u | opxy::pattern_notes::kLedPitchBendUp));
    require(sdk_pattern_notes_key_state(6, 1) ==
            (1u | opxy::pattern_notes::kLedPitchBendUp));
    require(sdk_pattern_notes_key_state(6, 0) ==
            (1u | opxy::pattern_notes::kLedPitchBendUp));
    // Switch to the Arp page: the 2x7 submenu holds the arpeggiator. Cells
    // right of the arp grid stay dark, and Double/Clear are hidden.
    tap_cc(pn::kArrowRight);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerArp);
    require(sdk_pattern_notes_key_state(0, 7) ==
            (1u | opxy::pattern_notes::kLedArpToggle));
    require(sdk_pattern_notes_key_state(0, 6) ==
            (1u | opxy::pattern_notes::kLedArpOption));
    require(sdk_pattern_notes_key_state(1, 7) ==
            (1u | opxy::pattern_notes::kLedArpOption));
    require(sdk_pattern_notes_key_state(1, 6) ==
            (1u | opxy::pattern_notes::kLedArpOption));
    require(sdk_pattern_notes_key_state(3, 6) ==
            (1u | opxy::pattern_notes::kLedArpOption));
    require(sdk_pattern_notes_key_state(4, 6) == 0);
    require(sdk_pattern_notes_key_state(5, 6) == 0);
    require(sdk_pattern_notes_key_state(6, 6) == 0);
    require(sdk_pattern_notes_key_state(5, 7) == 0);
    require(sdk_pattern_notes_key_state(6, 7) == 0);
    require(sdk_pattern_notes_key_state(7, 7) == 0);
    notes::Container* pattern =
        reinterpret_cast<notes::Container*>(project_bytes + 0xd7c + 0x457c);
    // Drum pad note 53 is pad 11; set its saved level to 5 dB.
    drum_records[0][0x1d] = 5;
    dirty_marks = publish_calls = 0;
    // Tap Mute (CC 59) to latch it, then press the drum pad: the level is saved
    // and turned down to muted (-30 dB), it is published and the project is
    // marked changed. The press plays no note.
    sdk_pattern_notes_settings_poll(1000);
    cc(pn::kPatternMuteCc, 127);
    sdk_pattern_notes_settings_poll(1100);
    cc(pn::kPatternMuteCc, 0);
    require(sdk_pattern_notes_keys_mute() == 1);
    require(pad(11) == 0 && last_on_velocity == 0);
    require(static_cast<signed char>(drum_records[0][0x1d]) == pn::kVolumeMutedDb);
    require(pattern->slots[0].note.velocity == 100 &&
            pattern->slots[0].note.padding == 0);
    require(pattern->slots[1].note.velocity == 90);
    require(dirty_marks == 1 && publish_calls == 1 && last_publish_note == 53);
    require((sdk_pattern_notes_key_state(0, 0) & 32u) != 0);
    // Unlatch Mute: a muted drum pad does not play while muted and no
    // modifier is held.
    sdk_pattern_notes_settings_poll(1200);
    cc(pn::kPatternMuteCc, 127);
    sdk_pattern_notes_settings_poll(1300);
    cc(pn::kPatternMuteCc, 0);
    require(sdk_pattern_notes_keys_mute() == 0);
    require(pad(11) == 0 && last_on_velocity == 0);
    require(static_cast<signed char>(drum_records[0][0x1d]) == pn::kVolumeMutedDb);
    require(dirty_marks == 1 && publish_calls == 1);
    // Latch Mute again and press the pad: the saved 5 dB level is restored.
    sdk_pattern_notes_settings_poll(1400);
    cc(pn::kPatternMuteCc, 127);
    sdk_pattern_notes_settings_poll(1500);
    cc(pn::kPatternMuteCc, 0);
    require(sdk_pattern_notes_keys_mute() == 1);
    require(pad(11) == 0 && last_on_velocity == 0);
    require(static_cast<signed char>(drum_records[0][0x1d]) == 5);
    require((sdk_pattern_notes_key_state(0, 0) & 32u) == 0);
    require(dirty_marks == 2 && publish_calls == 2);
    // Unlatch, mute again, then reload the project: the muted state follows
    // the pad level byte, and unmuting after the reload restores 0 dB (the
    // saved default) because the saved level was lost.
    sdk_pattern_notes_settings_poll(1600);
    cc(pn::kPatternMuteCc, 127);
    sdk_pattern_notes_settings_poll(1700);
    cc(pn::kPatternMuteCc, 0);
    require(sdk_pattern_notes_keys_mute() == 0);
    sdk_pattern_notes_settings_poll(1800);
    cc(pn::kPatternMuteCc, 127);
    sdk_pattern_notes_settings_poll(1900);
    cc(pn::kPatternMuteCc, 0);
    require(sdk_pattern_notes_keys_mute() == 1);
    require(pad(11) == 0 && last_on_velocity == 0);
    require(static_cast<signed char>(drum_records[0][0x1d]) == pn::kVolumeMutedDb);
    sdk_pattern_notes_settings_poll(2000);
    cc(pn::kPatternMuteCc, 127);
    sdk_pattern_notes_settings_poll(2100);
    cc(pn::kPatternMuteCc, 0);
    require(sdk_pattern_notes_keys_mute() == 0);
    require(sdk_pattern_notes_keys_mute_available() == 1);
    require(dirty_marks == 3 && publish_calls == 3);
    ++generation;
    require((sdk_pattern_notes_key_state(0, 0) & 32u) != 0);
    require(pad(11) == 0 && last_on_velocity == 0);
    sdk_pattern_notes_settings_poll(2200);
    cc(pn::kPatternMuteCc, 127);
    sdk_pattern_notes_settings_poll(2300);
    cc(pn::kPatternMuteCc, 0);
    require(sdk_pattern_notes_keys_mute() == 1);
    require(pad(11) == 0 && last_on_velocity == 0);
    require(static_cast<signed char>(drum_records[0][0x1d]) == 0);
    require(pattern->slots[0].note.velocity == 100 &&
            pattern->slots[1].note.velocity == 90);
    require(dirty_marks == 4 && publish_calls == 4);
    require((sdk_pattern_notes_key_state(0, 0) & 32u) == 0);
    sdk_pattern_notes_settings_poll(2400);
    cc(pn::kPatternMuteCc, 127);
    sdk_pattern_notes_settings_poll(2500);
    cc(pn::kPatternMuteCc, 0);
    require(sdk_pattern_notes_keys_mute() == 0);
    // Holding Mute is a temporary modifier: it is active while held and does
    // not latch when released after the long press time.
    sdk_pattern_notes_settings_poll(3000000);
    cc(pn::kPatternMuteCc, 127);
    sdk_pattern_notes_settings_poll(3001000);
    require(sdk_pattern_notes_keys_mute() == 1);
    require(pad(11) == 0 && last_on_velocity == 0);
    require(static_cast<signed char>(drum_records[0][0x1d]) == pn::kVolumeMutedDb);
    sdk_pattern_notes_settings_poll(3500000);
    cc(pn::kPatternMuteCc, 0);
    require(sdk_pattern_notes_keys_mute() == 0);
    // Holding Mute and pressing the muted pad again restores it; release does
    // not latch.
    cc(pn::kPatternMuteCc, 127);
    sdk_pattern_notes_settings_poll(3501000);
    require(sdk_pattern_notes_keys_mute() == 1);
    require(pad(11) == 0 && last_on_velocity == 0);
    require(static_cast<signed char>(drum_records[0][0x1d]) == 0);
    sdk_pattern_notes_settings_poll(4000000);
    cc(pn::kPatternMuteCc, 0);
    require(sdk_pattern_notes_keys_mute() == 0);
    // Shift + drum pad no longer mutes: the drum pad plays normally.
    cc(pn::kPatternShiftPadCc, 127);
    require(pad(11) == 0 && last_on_note == 53 && last_on_velocity > 0);
    require(static_cast<signed char>(drum_records[0][0x1d]) == 0);
    require(sdk_pattern_notes_keys_mute() == 0);
    release_pad(11);
    cc(pn::kPatternShiftPadCc, 0);
    // Five green velocity pads in column 7 rows 1..5 (row_up 0..4, notes
    // 17,27,37,47,57): top is maximum 127 and bottom is very low 1. The
    // default is level 3 (96) at row_up 3. Tap a pad to latch it; the selected
    // pad pulses.
    for (u32 row_up = 0; row_up < pn::kDrumVelocityPads; ++row_up)
        require(sdk_pattern_notes_key_state(6, row_up) ==
                (1u | opxy::pattern_notes::kLedPitchBendUp |
                 (row_up == pn::kDrumVelocityDefaultLevel ? 4u : 0u)));
    require(pad(11) == 0 && last_on_velocity == 96);  // default level 3
    release_pad(11);
    require(pad(57) == 0 && last_on_velocity == 0);  // top pad: level 4 = 127
    require(sdk_pattern_notes_key_state(6, 4) ==
            (1u | opxy::pattern_notes::kLedPitchBendUp | 4u));
    require(sdk_pattern_notes_key_state(6, 3) ==
            (1u | opxy::pattern_notes::kLedPitchBendUp));
    require(pad(11) == 0 && last_on_velocity == 127);
    release_pad(11);
    require(pad(17) == 0 && last_on_velocity == 0);  // bottom pad: level 0 = 1
    require(pad(11) == 0 && last_on_velocity == 1);
    release_pad(11);
    require(pad(37) == 0 && last_on_velocity == 0);  // level 2 = 64
    require(pad(11) == 0 && last_on_velocity == 64);
    release_pad(11);
    require(pad(47) == 0 && last_on_velocity == 0);  // back to default 96
    require(sdk_pattern_notes_keys_column8_fader() == pn::kKeysColumn8None);
    require(pad(11) == 0 && last_on_velocity == 96);
    release_pad(11);
    require(bend_calls == 0);  // drum velocity pads do not bend pitch
    // The drum column 8 velocity view shows the five levels at rows
    // 0,1,4,5,7 and opens at the default row 5 (96).
    tap_arrow_shifted(pn::kArrowRight);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Velocity);
    require(sdk_pattern_notes_keys_column8_fader() == 5);
    pad(88);  // column 7, row_up 7: top row, drum velocity 127
    require(sdk_pattern_notes_keys_column8_fader() == 7);
    require(pad(11) == 0 && last_on_velocity == 127);
    release_pad(11);
    pad(68);  // column 7, row_up 5: drum velocity 96
    require(sdk_pattern_notes_keys_column8_fader() == 5);
    require(pad(11) == 0 && last_on_velocity == 96);
    release_pad(11);
    pad(18);  // column 7, row_up 0: drum velocity 1
    require(sdk_pattern_notes_keys_column8_fader() == 0);
    require(pad(11) == 0 && last_on_velocity == 1);
    release_pad(11);
    pad(58);  // column 7, row_up 4: drum velocity 64
    require(sdk_pattern_notes_keys_column8_fader() == 4);
    require(pad(11) == 0 && last_on_velocity == 64);
    release_pad(11);
    pad(68);  // back to default 96
    require(sdk_pattern_notes_keys_column8_fader() == 5);
    for (u32 i = 0; i < 4; ++i) tap_arrow_shifted(pn::kArrowRight);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Blank);
    // The Arp page stays open after the column 8 velocity view: col 0 row 1
    // turns the arp on, col 1 row 2 steps the rate down, and col 0 row 1 turns
    // it off again.
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerArp);
    require(pad(81) == 0 && last_on_velocity == 0);  // col 0, row 1: arp toggle on
    require(arp_on_flags[0] == 1 && arp_type_sets == 1 && last_arp_type == 2);
    require(pad(72) == 0 && last_on_velocity == 0);  // col 1, row 2: rate down
    require(last_arp_slot == 0 &&
            last_arp_param == pn::arp_option_word(1, pn::kArpSpeedChoices));
    require(pad(81) == 0 && last_on_velocity == 0);  // arp toggle off
    require(arp_on_flags[0] == 0);
    // Right switches to the combined SNAPSHOT page; Double and Clear are hidden
    // there. Rows 6 and 7 hold two 2x4 groups across all eight columns: the
    // left group has 7 parameter snapshots and a yellow modulator at row_up 6
    // column 3; the right group has 7 filter snapshots and a light blue-green
    // modulator at row_up 6 column 7.
    tap_cc(pn::kArrowRight);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerSnapshot);
    require(sdk_pattern_notes_key_state(6, 2) ==
            (1u | opxy::pattern_notes::kLedPitchBendUp));
    require(sdk_pattern_notes_key_state(6, 1) ==
            (1u | opxy::pattern_notes::kLedPitchBendUp));
    require(sdk_pattern_notes_key_state(6, 0) ==
            (1u | opxy::pattern_notes::kLedPitchBendUp));
    const u32 empty_snap = 1u | opxy::pattern_notes::kLedSnapshotPad |
                           (pn::kSnapshotRoleEmpty << pn::kSnapshotRoleShift);
    for (u32 row_up = 6; row_up <= 7; ++row_up)
        for (u32 column = 0; column < 8; ++column) {
            if (column == 3 && row_up == 6) {
                require(sdk_pattern_notes_key_state(column, row_up) ==
                        (1u | opxy::pattern_notes::kLedSnapshotTransition | 8u));
            } else if (column == 7 && row_up == 6) {
                require(sdk_pattern_notes_key_state(column, row_up) ==
                        (1u | opxy::pattern_notes::kLedSnapshotTransition));
            } else {
                const u32 expected = empty_snap |
                    (column < 4 ? opxy::pattern_notes::kLedSnapshotParameter : 0u);
                require(sdk_pattern_notes_key_state(column, row_up) == expected);
            }
        }
    filter_on_sets = filter_type_sets = stored_sets = 0;
    live_word[0][pn::kFilterCutoffParam] = 0x20000000;
    require(pad(85) == 0 && last_on_velocity == 0);  // filter slot 0 only
    release_pad_note_on(85);
    require(filter_on_sets == 0 && filter_type_sets == 0 && stored_sets == 0);
    tap_cc(pn::kArrowRight);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerBars);
    tap_cc(pn::kArrowRight);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerArp);

    // Stuck-note guard: a Launchpad Keys note keeps its mapped pitch through
    // stock's Brain map (start and per-tick remap) so its release matches;
    // other notes still take the stock map.
    reset_memory();
    tap_cc(pn::kKeys);
    tap_cc(pn::kKeys);  // expanded view: top-left pad is MIDI 83
    require(sdk_pattern_notes_mode() == opxy::pattern_notes::kModeKeys);
    require(pad(81) == 0);  // top-left chromatic: MIDI 83, track 1
    require(sdk_pattern_notes_brain_start(0, 83, nullptr) == 83);
    require(sdk_pattern_notes_brain_start(0, 60, nullptr) == 61);
    release_pad(81);
    require(sdk_pattern_notes_brain_start(0, 83, nullptr) == 84);
    // Two pads that map to the same pitch: the second press is suppressed and
    // does not own the note. The owner's release must release the note even
    // when the suppressed pad's release is missing.
    reset_memory();
    tap_cc(pn::kKeys);
    require(pad(21) == 0);  // column 0, row_up 1: MIDI 53
    require(pad(16) == 0 && last_on_velocity == 0);  // same pitch, suppressed
    {
        u8 record[0x14] = {};
        record[0] = 0x80;
        record[1] = 21;
        require(sdk_pattern_notes_note_off(record) == 0);
        require(record[1] == 53);
        require((record[0x11] & 1u) != 0);
        // Pad 16 is still down with no release. A new press of pad 21 must
        // start the note, and pad 16's late release must not cut it.
        require(pad(21) == 0 && last_on_velocity == 127 && last_on_note == 53);
        record[0] = 0x80;
        record[1] = 16;
        require(sdk_pattern_notes_note_off(record) == 0);
        require(record[1] != 53);
        record[0] = 0x80;
        record[1] = 21;
        require(sdk_pattern_notes_note_off(record) == 0);
        require(record[1] == 53);
    }

    // Keys mode always enters on the hybrid keys page: a 6x6 isomorphic grid,
    // top-corner arpeggiator (default) and filter pages in rows 1 and 2, Clear
    // pads in column 7 rows 5 and 6 and pitch bend pads in column 7 rows 7 and 8.
    reset_memory();
    std::memset(fake_player_vtable, 0, sizeof fake_player_vtable);
    {
        void (*all_off)(void*) = fake_player_all_off;
        std::memcpy(&fake_player_vtable[10], &all_off, sizeof all_off);
    }
    *reinterpret_cast<void**>(fake_player_object) = fake_player_vtable;
    player_objects[0] = fake_player_object;
    tap_cc(pn::kKeys);
    require(sdk_pattern_notes_mode() == opxy::pattern_notes::kModeKeys);
    // 6x6 grid: bottom-left still C (MIDI 48), top-right of the grid MIDI 78;
    // cells outside the grid and not controls are dark.
    require(sdk_pattern_notes_key_state(0, 0) == 3u);
    require(sdk_pattern_notes_key_state(5, 5) == 1u);
    require(sdk_pattern_notes_key_state(7, 2) == 0);
    require(sdk_pattern_notes_key_state(7, 3) == 0);
    require(sdk_pattern_notes_key_state(5, 6) ==
            (1u | opxy::pattern_notes::kLedClear));
    require(sdk_pattern_notes_key_state(6, 6) ==
            (1u | opxy::pattern_notes::kLedClear));
    // Instrument Keys pitch bend is two pads: row_up 2 up, row_up 0 down;
    // the middle row pad does nothing.
    require(sdk_pattern_notes_key_state(6, 2) ==
            (1u | opxy::pattern_notes::kLedPitchBendUp));
    require(sdk_pattern_notes_key_state(6, 1) == 0);
    require(sdk_pattern_notes_key_state(6, 0) ==
            (1u | opxy::pattern_notes::kLedPitchBendDown));
    // Right-column Mute (CC 59) does nothing on the instrument isomorphic grid:
    // it never latches and does not open the Pattern mute view.
    sdk_pattern_notes_settings_poll(900000);
    cc(pn::kPatternMuteCc, 127);
    sdk_pattern_notes_settings_poll(901000);
    cc(pn::kPatternMuteCc, 0);
    require(sdk_pattern_notes_keys_mute() == 0);
    require(sdk_pattern_notes_keys_mute_available() == 0);
    require(sdk_pattern_notes_pattern_mute_view() == 0);
    // The default top-corner page is the pattern bar length page: Double,
    // Clear and Undo sit in the top-right 2x3 block.
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerBars);
    require(sdk_pattern_notes_key_state(4, 6) ==
            (1u | opxy::pattern_notes::kLedDouble | 2u));
    require(sdk_pattern_notes_key_state(5, 6) ==
            (1u | opxy::pattern_notes::kLedClear));
    require(sdk_pattern_notes_key_state(6, 6) ==
            (1u | opxy::pattern_notes::kLedClear));
    // Switch to the Arp page: column 0 is toggle and hold, columns 1 to 3 are
    // up/down pairs for rate, type and range, and Double/Clear are hidden.
    tap_cc(pn::kArrowRight);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerArp);
    require(sdk_pattern_notes_key_state(0, 7) ==
            (1u | opxy::pattern_notes::kLedArpToggle));
    require(sdk_pattern_notes_key_state(5, 6) == 0);
    require(sdk_pattern_notes_key_state(6, 6) == 0);
    require(sdk_pattern_notes_key_state(0, 6) ==
            (1u | opxy::pattern_notes::kLedArpOption));
    require(sdk_pattern_notes_key_state(1, 6) ==
            (1u | opxy::pattern_notes::kLedArpOption));
    require(sdk_pattern_notes_key_state(1, 7) ==
            (1u | opxy::pattern_notes::kLedArpOption));
    require(sdk_pattern_notes_key_state(2, 6) ==
            (1u | opxy::pattern_notes::kLedArpOption));
    require(sdk_pattern_notes_key_state(2, 7) ==
            (1u | opxy::pattern_notes::kLedArpOption));
    require(sdk_pattern_notes_key_state(3, 6) ==
            (1u | opxy::pattern_notes::kLedArpOption));
    require(sdk_pattern_notes_key_state(3, 7) ==
            (1u | opxy::pattern_notes::kLedArpOption));
    require(sdk_pattern_notes_key_state(4, 6) == 0);
    require(sdk_pattern_notes_key_state(4, 7) == 0);
    require(sdk_pattern_notes_key_state(5, 7) == 0);
    require(sdk_pattern_notes_key_state(6, 7) == 0);
    // The old right-column bar buttons do nothing in Keys mode.
    pattern_cc::length_calls = 0;
    cc(pn::kTrackTopCc - 10, 127);
    sdk_pattern_notes_settings_poll(401000);
    cc(pn::kTrackTopCc - 10, 0);
    require(pattern_cc::length_calls == 0);
    require(sdk_pattern_notes_pattern_length_hold() == 0);
    require(pad(81) == 0 && last_on_velocity == 0);  // toggle on
    require(arp_on_flags[0] == 1);
    require(arp_type_sets == 1 && last_arp_track == 0 && last_arp_type == 2);
    require(arp_rebuild_calls == 1 && arp_on_sets == 1 && last_arp_set_on == 1);
    require(arp_param_sets == 8);
    require(arp_params[0][0] == static_cast<i32>(8000u << 16) &&
            arp_params[0][4] == static_cast<i32>(8000u << 16));
    require(arp_params[0][1] == 0 && arp_params[0][2] == 0 && arp_params[0][3] == 0);
    require(sdk_pattern_notes_key_state(0, 7) ==
            (1u | opxy::pattern_notes::kLedArpToggle | 2u));
    require(sdk_pattern_notes_key_state(1, 6) ==
            (1u | opxy::pattern_notes::kLedArpOption | 2u | 16u));
    require(sdk_pattern_notes_key_state(0, 6) ==
            (1u | opxy::pattern_notes::kLedArpOption | 16u));
    // Hold toggles parameter word 3 between off and 0x7fffffff.
    require(pad(71) == 0 && last_on_velocity == 0);  // hold on
    require(last_arp_slot == 3 && last_arp_param == pn::kArpHoldOn &&
            arp_params[0][3] == pn::kArpHoldOn);
    require(sdk_pattern_notes_key_state(0, 6) ==
            (1u | opxy::pattern_notes::kLedArpOption | 2u | 16u));
    require(pad(71) == 0 && last_on_velocity == 0);  // hold off
    require(last_arp_slot == 3 && last_arp_param == 0 && arp_params[0][3] == 0);
    require(sdk_pattern_notes_key_state(0, 6) ==
            (1u | opxy::pattern_notes::kLedArpOption | 16u));
    // Rate down and up step and wrap the 9 speed choices.
    require(pad(72) == 0 && last_on_velocity == 0);  // rate down
    require(last_arp_slot == 0 &&
            last_arp_param == pn::arp_option_word(1, pn::kArpSpeedChoices));
    require(pad(82) == 0 && last_on_velocity == 0);  // rate up
    require(last_arp_slot == 0 &&
            last_arp_param == pn::arp_option_word(2, pn::kArpSpeedChoices));
    require(pad(72) == 0 && last_on_velocity == 0);
    require(pad(72) == 0 && last_on_velocity == 0);
    require(last_arp_param == pn::arp_option_word(0, pn::kArpSpeedChoices));
    require(pad(72) == 0 && last_on_velocity == 0);  // wraps to the fastest
    require(last_arp_param == pn::arp_option_word(pn::kArpSpeedChoices - 1,
                                                   pn::kArpSpeedChoices));
    // Type up and down step and wrap the 6 pattern choices.
    require(pad(83) == 0 && last_on_velocity == 0);  // type up
    require(last_arp_slot == 1 &&
            last_arp_param == pn::arp_option_word(1, pn::kArpPatternChoices));
    require(pad(73) == 0 && last_on_velocity == 0);  // type down
    require(last_arp_param == pn::arp_option_word(0, pn::kArpPatternChoices));
    require(pad(73) == 0 && last_on_velocity == 0);  // wraps
    require(last_arp_param == pn::arp_option_word(pn::kArpPatternChoices - 1,
                                                   pn::kArpPatternChoices));
    // Range up and down step and wrap the 4 choices.
    require(pad(84) == 0 && last_on_velocity == 0);  // range up
    require(last_arp_slot == 2 &&
            last_arp_param == pn::arp_option_word(1, pn::kArpRangeChoices));
    require(pad(74) == 0 && last_on_velocity == 0);  // range down
    require(last_arp_param == pn::arp_option_word(0, pn::kArpRangeChoices));
    require(pad(74) == 0 && last_on_velocity == 0);  // wraps
    require(last_arp_param == pn::arp_option_word(pn::kArpRangeChoices - 1,
                                                   pn::kArpRangeChoices));
    const u32 option_sets = arp_param_sets;
    // Turning the arpeggiator off calls the player object's all-notes-off so a
    // note that was still held by the arpeggiator does not stick.
    require(pad(81) == 0 && last_on_velocity == 0);  // toggle off
    require(arp_on_flags[0] == 0 && last_arp_set_on == 0);
    require(arp_rebuild_calls == 1 && arp_type_sets == 1);
    require(arp_all_off_calls == 1);
    require(sdk_pattern_notes_key_state(0, 7) ==
            (1u | opxy::pattern_notes::kLedArpToggle));
    require(sdk_pattern_notes_key_state(0, 6) ==
            (1u | opxy::pattern_notes::kLedArpOption));  // hold pad dark while off
    require(sdk_pattern_notes_key_state(1, 6) ==
            (1u | opxy::pattern_notes::kLedArpOption));
    require(pad(72) == 0 && last_on_velocity == 0);  // controls ignored while off
    require(arp_param_sets == option_sets);
    require(pad(81) == 0 && last_on_velocity == 0);  // toggle on again, type 2
    require(arp_on_flags[0] == 1 && arp_ensure_calls == 1);
    require(arp_rebuild_calls == 1 && arp_type_sets == 1 &&
            arp_param_sets == option_sets);
    require(sdk_pattern_notes_key_state(1, 6) ==
            (1u | opxy::pattern_notes::kLedArpOption | 2u | 16u));
    require(sdk_pattern_notes_key_state(0, 6) ==
            (1u | opxy::pattern_notes::kLedArpOption | 16u));
    require(pad(81) == 0 && last_on_velocity == 0);  // off again: all-notes-off too
    require(arp_all_off_calls == 2 && arp_on_flags[0] == 0);
    tap_cc(pn::kArrowLeft);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerBars);

    // The arpeggiator controls follow the XY's active track in Keys view. A
    // track change resets the top-corner page to the default bar length page.
    reset_memory();
    tap_cc(pn::kKeys);  // hybrid keys page
    selected = 1;  // XY selects track 2
    sdk_pattern_notes_settings_poll(1000);
    require(sdk_pattern_notes_keys_track() == 1);
    require(sdk_pattern_notes_selected_track() == 1);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerBars);
    tap_cc(pn::kArrowRight);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerArp);
    require(pad(81) == 1 && last_on_velocity == 0);  // arp toggle on, track 2
    require(arp_on_flags[1] == 1 && arp_on_flags[0] == 0);
    require(last_arp_track == 1 && arp_type_sets == 1 && last_arp_type == 2);
    require(arp_params[1][0] == static_cast<i32>(8000u << 16) &&
            arp_params[0][0] == 0);
    require(pad(71) == 1 && last_on_velocity == 0);  // hold on
    require(last_arp_track == 1 && arp_params[1][3] == pn::kArpHoldOn &&
            arp_params[0][3] == 0);
    require(pad(72) == 1 && last_on_velocity == 0);  // rate down
    require(last_arp_track == 1);
    require(sdk_pattern_notes_key_state(0, 7) ==
            (1u | opxy::pattern_notes::kLedArpToggle | 2u));
    require(pad(81) == 1 && last_on_velocity == 0);  // toggle off
    require(arp_on_flags[1] == 0 && arp_on_flags[0] == 0);
    require(sdk_pattern_notes_key_state(0, 7) ==
            (1u | opxy::pattern_notes::kLedArpToggle));
    // Leaving the arp page for SNAPSHOT and changing track keeps SNAPSHOT.
    tap_cc(pn::kArrowRight);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerSnapshot);
    selected = 0;
    sdk_pattern_notes_settings_poll(2000);
    require(sdk_pattern_notes_keys_track() == 0);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerSnapshot);
    tap_cc(pn::kArrowLeft);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerArp);
    require(pad(81) == 0 && last_on_velocity == 0);  // arp toggle on, track 1
    require(arp_on_flags[0] == 1 && last_arp_track == 0 && arp_type_sets == 2);
    require(pad(81) == 0 && last_on_velocity == 0);  // off again for Clear tests
    require(arp_on_flags[0] == 0);
    tap_cc(pn::kArrowLeft);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerBars);

    // Clear notes / Clear parameters pads moved to the bottom right of the
    // top-corner block: row 2 columns 6 and 7 (row_up 6, columns 5 and 6),
    // dim amber. A long press of 0.4 s arms the pad pulsing; pressing the same
    // pad again clears the active pattern's notes (keeping locks) or locks
    // (keeping notes), and pressing the other Clear pad cancels the armed
    // action.
    require(sdk_pattern_notes_key_state(5, 6) ==
            (1u | opxy::pattern_notes::kLedClear));
    require(sdk_pattern_notes_key_state(6, 6) ==
            (1u | opxy::pattern_notes::kLedClear));
    {
        u8* const record = project_bytes + 0xd7c;
        notes::Container list = {};
        list.slots[0].note = notes::Note{0, 480, 60, 100, 0, 0};
        list.slots[1].note = notes::Note{480, 480, 62, 90, 0, 0};
        list.slots[0].previous = -1;
        list.slots[0].next = 1;
        list.slots[1].previous = 0;
        list.slots[1].next = -1;
        for (u32 i = 2; i < notes::capacity; ++i) {
            list.slots[i].previous = -1;
            list.slots[i].next = i + 1 < notes::capacity ? static_cast<i16>(i + 1) : -1;
        }
        list.head = 0;
        list.tail = 1;
        list.free = 2;
        list.count = 2;
        std::memcpy(record + 0x457c, &list, sizeof list);
        std::memset(record + 0x258, 0x5a, 0x54 * 128);
        std::memset(record + 0x2c58, 0x7f, 8 * 128);
        std::memset(record + 0x3058, 3, 8);
        record[0x3060] = 7;
        *reinterpret_cast<u32*>(record + 0x4f04) = 3;
        *reinterpret_cast<u32*>(record + 0x5108) = 1;
        *reinterpret_cast<u32*>(record + 0x530c) = 2;
        *reinterpret_cast<u32*>(record + 0x5390) = 4;
        notes::Container* pattern = reinterpret_cast<notes::Container*>(record + 0x457c);
        dirty_marks = refresh_calls = publish_track_calls = 0;
        sdk_pattern_notes_settings_poll(2000000);
        require(pad(76) == 0 && last_on_velocity == 0);  // short press: no clear
        sdk_pattern_notes_settings_poll(2100000);
        release_pad_note_on(67);
        require(pattern->count == 2 && dirty_marks == 0);
        // Hold Clear notes 0.4 s and release: the pad pulses armed and the
        // notes stay until the same pad is pressed again.
        sdk_pattern_notes_settings_poll(2200000);
        require(pad(76) == 0 && last_on_velocity == 0);
        sdk_pattern_notes_settings_poll(2600000);
        require(sdk_pattern_notes_key_state(5, 6) ==
                (1u | opxy::pattern_notes::kLedClear | 4u));
        release_pad_note_on(67);
        require(pattern->count == 2 && dirty_marks == 0);
        require(sdk_pattern_notes_key_state(5, 6) ==
                (1u | opxy::pattern_notes::kLedClear | 4u));
        // Pressing the pulsing Clear notes pad again clears the notes and
        // keeps every lock byte.
        require(pad(76) == 0 && last_on_velocity == 0);
        release_pad_note_on(67);
        require(pattern->count == 0);
        require(record[0x258] == 0x5a && record[0x2c58] == 0x7f &&
                record[0x3058] == 3 && record[0x3060] == 7);
        require(*reinterpret_cast<u32*>(record + 0x4f04) == 3);
        require(clear_undo_calls == 1 && automation_resets == 0);
        require(dirty_marks == 1 && refresh_calls == 1 &&
                publish_track_calls == 1 && last_refresh_track == 0 &&
                last_publish_track == 0);
        require(sdk_pattern_notes_key_state(5, 6) ==
                (1u | opxy::pattern_notes::kLedClear));
        // Restore the notes and hold Clear parameters 0.4 s and release: the
        // pad pulses armed, the notes and locks stay unchanged.
        std::memcpy(record + 0x457c, &list, sizeof list);
        std::memset(record + 0x258, 0x5a, 0x54 * 128);
        std::memset(record + 0x2c58, 0x7f, 8 * 128);
        std::memset(record + 0x3058, 3, 8);
        record[0x3060] = 7;
        sdk_pattern_notes_settings_poll(2700000);
        require(pad(77) == 0 && last_on_velocity == 0);
        sdk_pattern_notes_settings_poll(3100000);
        require(sdk_pattern_notes_key_state(6, 6) ==
                (1u | opxy::pattern_notes::kLedClear | 4u));
        release_pad_note_on(77);
        require(pattern->count == 2 && dirty_marks == 1 &&
                record[0x258] == 0x5a && record[0x3060] == 7);
        require(sdk_pattern_notes_key_state(6, 6) ==
                (1u | opxy::pattern_notes::kLedClear | 4u));
        // Pressing the other Clear pad cancels the armed action without
        // clearing the notes or the locks.
        sdk_pattern_notes_settings_poll(3200000);
        require(pad(76) == 0 && last_on_velocity == 0);
        require(sdk_pattern_notes_key_state(6, 6) ==
                (1u | opxy::pattern_notes::kLedClear));
        require(pattern->count == 2 && dirty_marks == 1 &&
                record[0x258] == 0x5a && record[0x3060] == 7);
        release_pad_note_on(67);
        require(pattern->count == 2 && dirty_marks == 1);
        // Hold Clear parameters 0.4 s, release, then press it again: the notes
        // stay and every lock row, mask, union and the slide byte are zeroed.
        sdk_pattern_notes_settings_poll(3300000);
        require(pad(77) == 0 && last_on_velocity == 0);
        sdk_pattern_notes_settings_poll(3700000);
        require(sdk_pattern_notes_key_state(6, 6) ==
                (1u | opxy::pattern_notes::kLedClear | 4u));
        release_pad_note_on(77);
        require(pattern->count == 2 && record[0x258] == 0x5a);
        require(pad(77) == 0 && last_on_velocity == 0);
        release_pad_note_on(77);
        require(pattern->count == 2);
        bool locks_zero = true, masks_zero = true, union_zero = true;
        for (u32 i = 0; i < 0x54 * 128; ++i)
            if (record[0x258 + i] != 0) locks_zero = false;
        for (u32 i = 0; i < 8 * 128; ++i)
            if (record[0x2c58 + i] != 0) masks_zero = false;
        for (u32 i = 0; i < 8; ++i)
            if (record[0x3058 + i] != 0) union_zero = false;
        require(locks_zero && masks_zero && union_zero && record[0x3060] == 0);
        require(*reinterpret_cast<u32*>(record + 0x4f04) == 0 &&
                *reinterpret_cast<u32*>(record + 0x5108) == 0 &&
                *reinterpret_cast<u32*>(record + 0x530c) == 0 &&
                *reinterpret_cast<u32*>(record + 0x5390) == 0);
        require(automation_resets == 1 && clear_undo_calls == 2);
        require(dirty_marks == 2 && refresh_calls == 2 && publish_track_calls == 2);
        // Toggling Keys page/expanded view cancels an armed Clear.
        sdk_pattern_notes_settings_poll(3800000);
        require(pad(76) == 0 && last_on_velocity == 0);
        sdk_pattern_notes_settings_poll(4200000);
        release_pad_note_on(67);
        require(sdk_pattern_notes_key_state(5, 6) ==
                (1u | opxy::pattern_notes::kLedClear | 4u));
        tap_cc(pn::kKeys);  // expanded view hides the controls
        require((sdk_pattern_notes_key_state(5, 6) &
                 opxy::pattern_notes::kLedClear) == 0);
        tap_cc(pn::kKeys);  // back to keys page
        require(sdk_pattern_notes_key_state(5, 6) ==
                (1u | opxy::pattern_notes::kLedClear));
        require(pad(76) == 0 && last_on_velocity == 0);
        release_pad_note_on(67);
        require(pattern->count == 2 && dirty_marks == 2);
        // A project generation change cancels an armed Clear and its pulse.
        sdk_pattern_notes_settings_poll(4300000);
        require(pad(76) == 0 && last_on_velocity == 0);
        sdk_pattern_notes_settings_poll(4700000);
        release_pad_note_on(67);
        require(sdk_pattern_notes_key_state(5, 6) ==
                (1u | opxy::pattern_notes::kLedClear | 4u));
        ++generation;
        sdk_pattern_notes_settings_poll(4800000);
        require(sdk_pattern_notes_key_state(5, 6) ==
                (1u | opxy::pattern_notes::kLedClear));
        require(pad(76) == 0 && last_on_velocity == 0);
        release_pad_note_on(67);
        require(pattern->count == 2 && dirty_marks == 2);
    }
    // Double pad: row 2 column 5 (row_up 6, column 4). It is lit when the active
    // track's current pattern is 4 bars or less and dark above 4 bars. A 0.4 s
    // long press arms it pulsing red; a second press doubles the loop, and any
    // other pad or button cancels the armed Double and does nothing else.
    {
        reset_memory();
        tap_cc(pn::kKeys);
        pattern_cc::bars_value = 4;
        pattern_cc::double_calls = 0;
        require(sdk_pattern_notes_key_state(4, 6) ==
                (1u | opxy::pattern_notes::kLedDouble | 2u));
        sdk_pattern_notes_settings_poll(5000000);
        require(pad(75) == 0 && last_on_velocity == 0);  // Double pad press
        sdk_pattern_notes_settings_poll(5100000);
        release_pad_note_on(75);  // release before the long press cancels it
        sdk_pattern_notes_settings_poll(5200000);
        require(sdk_pattern_notes_key_state(4, 6) ==
                (1u | opxy::pattern_notes::kLedDouble | 2u));
        require(pad(75) == 0 && last_on_velocity == 0);
        sdk_pattern_notes_settings_poll(5600000);
        require(sdk_pattern_notes_key_state(4, 6) ==
                (1u | opxy::pattern_notes::kLedDouble | 2u | 4u));
        release_pad_note_on(75);
        require(sdk_pattern_notes_key_state(4, 6) ==
                (1u | opxy::pattern_notes::kLedDouble | 2u | 4u));
        require(pattern_cc::double_calls == 0);
        // Another pad cancels the armed Double and does nothing else.
        const u32 arp_before = arp_on_flags[0];
        require(pad(81) == 0 && last_on_velocity == 0);
        require(arp_on_flags[0] == arp_before);
        require(sdk_pattern_notes_key_state(4, 6) ==
                (1u | opxy::pattern_notes::kLedDouble | 2u));
        // Re-arm and confirm: the same pad again queues the double.
        sdk_pattern_notes_settings_poll(5700000);
        require(pad(75) == 0 && last_on_velocity == 0);
        sdk_pattern_notes_settings_poll(6100000);
        release_pad_note_on(75);
        require(sdk_pattern_notes_key_state(4, 6) ==
                (1u | opxy::pattern_notes::kLedDouble | 2u | 4u));
        require(pad(75) == 0 && last_on_velocity == 0);
        require(pattern_cc::double_calls == 1 &&
                pattern_cc::last_double_track == 0 &&
                pattern_cc::last_double_pattern == 0);
        release_pad_note_on(75);
        require(sdk_pattern_notes_key_state(4, 6) ==
                (1u | opxy::pattern_notes::kLedDouble | 2u));
        // Over 4 bars the pad is dark and a long press does nothing.
        pattern_cc::bars_value = 5;
        require(sdk_pattern_notes_key_state(4, 6) ==
                (1u | opxy::pattern_notes::kLedDouble));
        sdk_pattern_notes_settings_poll(6200000);
        require(pad(75) == 0 && last_on_velocity == 0);
        sdk_pattern_notes_settings_poll(6600000);
        release_pad_note_on(75);
        require(sdk_pattern_notes_key_state(4, 6) ==
                (1u | opxy::pattern_notes::kLedDouble));
        require(pattern_cc::double_calls == 1);
        // An armed Double is cancelled by leaving the keys page or a button.
        pattern_cc::bars_value = 4;
        sdk_pattern_notes_settings_poll(6700000);
        require(pad(75) == 0 && last_on_velocity == 0);
        sdk_pattern_notes_settings_poll(7100000);
        release_pad_note_on(75);
        require((sdk_pattern_notes_key_state(4, 6) &
                 (opxy::pattern_notes::kLedDouble | 4u)) ==
                (opxy::pattern_notes::kLedDouble | 4u));
        tap_cc(pn::kKeys);  // expanded view
        require((sdk_pattern_notes_key_state(4, 6) &
                 opxy::pattern_notes::kLedDouble) == 0);
        tap_cc(pn::kKeys);  // back to the keys page
        require(sdk_pattern_notes_key_state(4, 6) ==
                (1u | opxy::pattern_notes::kLedDouble | 2u));
        pattern_cc::bars_value = 1;
    }
    // Undo pad: column 7 row 3 above the three green pads. It is dim red when stock
    // undo is not available and bright red when the active track and pattern
    // match the stock snapshot identity. A short press does nothing; a 0.4 s
    // long press pulses and applies stock's undo on release, then dims because
    // the undo is spent. A project generation change cancels an armed hold.
    reset_memory();
    tap_cc(pn::kKeys);
    require(sdk_pattern_notes_key_state(6, 5) ==
            (1u | opxy::pattern_notes::kLedUndo));
    *reinterpret_cast<u32*>(note_controller + 0x4610) = 0;  // track 1
    *reinterpret_cast<u32*>(note_controller + 0x4614) = 0;  // pattern 1
    note_controller[0x4618] = 0;  // undo not spent
    require(sdk_pattern_notes_key_state(6, 5) ==
            (1u | opxy::pattern_notes::kLedUndo | 2u));
    sdk_pattern_notes_settings_poll(5000000);
    require(pad(67) == 0 && last_on_velocity == 0);  // short press
    sdk_pattern_notes_settings_poll(5100000);
    release_pad_note_on(67);
    require(undo_calls == 0 && dirty_marks == 0 && refresh_calls == 0);
    require(sdk_pattern_notes_key_state(6, 5) ==
            (1u | opxy::pattern_notes::kLedUndo | 2u));
    // Long press 0.4 s: the pad pulses, release calls stock undo once and
    // marks the project dirty, refreshes and publishes the track.
    sdk_pattern_notes_settings_poll(5200000);
    require(pad(67) == 0 && last_on_velocity == 0);
    sdk_pattern_notes_settings_poll(5600000);
    require(sdk_pattern_notes_key_state(6, 5) ==
            (1u | opxy::pattern_notes::kLedUndo | 2u | 4u));
    release_pad_note_on(67);
    require(undo_calls == 1 && dirty_marks == 1 && refresh_calls == 1 &&
            publish_track_calls == 1 && last_refresh_track == 0 &&
            last_publish_track == 0);
    require(sdk_pattern_notes_key_state(6, 5) ==
            (1u | opxy::pattern_notes::kLedUndo));
    // A mismatched pattern identity stays dim and cannot be undone.
    *reinterpret_cast<u32*>(note_controller + 0x4610) = 0;
    *reinterpret_cast<u32*>(note_controller + 0x4614) = 1;
    note_controller[0x4618] = 0;
    require(sdk_pattern_notes_key_state(6, 5) ==
            (1u | opxy::pattern_notes::kLedUndo));
    // A matching identity arms, but a project generation change cancels it.
    *reinterpret_cast<u32*>(note_controller + 0x4614) = 0;
    sdk_pattern_notes_settings_poll(5700000);
    require(pad(67) == 0 && last_on_velocity == 0);
    sdk_pattern_notes_settings_poll(6100000);
    ++generation;
    sdk_pattern_notes_settings_poll(6200000);
    require(sdk_pattern_notes_key_state(6, 5) ==
            (1u | opxy::pattern_notes::kLedUndo | 2u));
    release_pad_note_on(67);
    require(undo_calls == 1);
    require(pad(11) == 0 && last_on_note == 48 && last_on_velocity == 127);
    release_pad(11);
    require(pad(66) == 0 && last_on_note == 78 && last_on_velocity == 127);
    release_pad(66);
    // Undo stays fixed at column 6 row_up 5 and works on every Keys subpage;
    // it is not linked to the Bars page.
    reset_memory();
    tap_cc(pn::kKeys);
    tap_cc(pn::kArrowRight);  // Arp
    require((sdk_pattern_notes_key_state(6, 5) &
             opxy::pattern_notes::kLedUndo) != 0);
    tap_cc(pn::kArrowRight);  // Filter
    require((sdk_pattern_notes_key_state(6, 5) &
             opxy::pattern_notes::kLedUndo) != 0);
    tap_cc(pn::kArrowRight);  // Synth
    require((sdk_pattern_notes_key_state(6, 5) &
             opxy::pattern_notes::kLedUndo) != 0);
    tap_cc(pn::kArrowRight);  // Bars again
    require((sdk_pattern_notes_key_state(6, 5) &
             opxy::pattern_notes::kLedUndo) != 0);
    *reinterpret_cast<u32*>(note_controller + 0x4610) = 0;
    *reinterpret_cast<u32*>(note_controller + 0x4614) = 0;
    note_controller[0x4618] = 0;
    sdk_pattern_notes_settings_poll(1000000);
    require(sdk_pattern_notes_key_state(6, 5) ==
            (1u | opxy::pattern_notes::kLedUndo | 2u));
    require(pad(67) == 0 && last_on_velocity == 0);
    sdk_pattern_notes_settings_poll(1400000);
    require(sdk_pattern_notes_key_state(6, 5) ==
            (1u | opxy::pattern_notes::kLedUndo | 2u | 4u));
    release_pad_note_on(67);
    require(undo_calls == 1 && dirty_marks == 1 && refresh_calls == 1 &&
            publish_track_calls == 1);
    // Pitch bend pads ramp at 600 cents a second to +/-200 cents and back,
    // send at most every 20 ms, and re-send held pressure every 100 ms.
    reset_memory();
    tap_cc(pn::kSession);
    tap_cc(pn::kKeys);
    bend_calls = 0;
    require(pad(17) == 0 && last_on_velocity == 0);  // bend down held
    sdk_pattern_notes_settings_poll(0);
    sdk_pattern_notes_settings_poll(100000);
    require(bend_calls == 1);
    require(bend_controller == 0x860c6adc);
    require(bend_track == 0);
    require(bend_source == 0);
    require(bend_pressure < 0 && bend_pressure > -8191);
    require(sdk_pattern_notes_key_state(6, 0) ==
            (1u | opxy::pattern_notes::kLedPitchBendDown | 4u));
    sdk_pattern_notes_settings_poll(400000);
    require(bend_calls == 2 && bend_pressure == -8191);
    sdk_pattern_notes_settings_poll(450000);
    require(bend_calls == 2);  // held resend waits for 100 ms
    sdk_pattern_notes_settings_poll(500000);
    require(bend_calls == 3 && bend_track == 0 && bend_pressure == -8191);
    release_pad_note_on(17);
    sdk_pattern_notes_settings_poll(600000);
    require(bend_calls == 4 && bend_pressure < 0 && bend_pressure > -8191);
    sdk_pattern_notes_settings_poll(900000);
    require(bend_calls == 5 && bend_track == 0 && bend_pressure == 0);
    require(sdk_pattern_notes_key_state(6, 0) ==
            (1u | opxy::pattern_notes::kLedPitchBendDown));
    require(pad(37) == 0 && last_on_velocity == 0);  // bend up held
    sdk_pattern_notes_settings_poll(1000000);
    require(bend_calls == 6 && bend_pressure > 0 && bend_pressure < 8191);
    sdk_pattern_notes_settings_poll(1300000);
    require(bend_calls == 7 && bend_pressure == 8191);
    require(sdk_pattern_notes_key_state(6, 2) ==
            (1u | opxy::pattern_notes::kLedPitchBendUp | 4u));
    release_pad(37);
    sdk_pattern_notes_settings_poll(1400000);
    require(bend_calls == 8 && bend_pressure > 0 && bend_pressure < 8191);
    sdk_pattern_notes_settings_poll(1700000);
    require(bend_calls == 9 && bend_track == 0 && bend_pressure == 0);
    require(sdk_pattern_notes_key_state(6, 2) ==
            (1u | opxy::pattern_notes::kLedPitchBendUp));
    // The middle row pad in column 7 does nothing in pitch mode.
    require(sdk_pattern_notes_key_state(6, 1) == 0);
    require(pad(27) == 0 && last_on_velocity == 0);
    sdk_pattern_notes_settings_poll(1750000);
    require(bend_calls == 9 && bend_pressure == 0);
    release_pad_note_on(27);
    require(sdk_pattern_notes_key_state(6, 1) == 0);
    // Changing track while a bend is held clears the old track at once; the
    // new track receives the bend on a later update.
    reset_memory();
    tap_cc(pn::kSession);
    tap_cc(pn::kKeys);
    bend_calls = 0;
    require(pad(17) == 0 && last_on_velocity == 0);
    sdk_pattern_notes_settings_poll(0);
    sdk_pattern_notes_settings_poll(100000);
    require(bend_calls == 1 && bend_track == 0 && bend_pressure < 0);
    selected = 1;  // XY selects track 2
    sdk_pattern_notes_settings_poll(105000);
    require(bend_calls == 2 && bend_track == 0 && bend_pressure == 0);
    sdk_pattern_notes_settings_poll(130000);
    require(bend_calls == 3 && bend_track == 1 &&
            bend_pressure < 0 && bend_pressure >= -8191);
    release_pad_note_on(17);
    // Pressing Keys again returns to the expanded 8x8 grid; another press
    // returns to the keys page, and leaving then re-entering Keys starts on the
    // hybrid keys page again.
    tap_cc(pn::kKeys);
    require((sdk_pattern_notes_key_state(5, 6) &
             opxy::pattern_notes::kLedClear) == 0);
    require((sdk_pattern_notes_key_state(0, 7) & 1u) != 0);
    require((sdk_pattern_notes_key_state(6, 0) &
             (opxy::pattern_notes::kLedPitchBendDown |
              opxy::pattern_notes::kLedPitchBendUp)) == 0);
    require((sdk_pattern_notes_key_state(6, 0) & 1u) != 0);
    tap_cc(pn::kKeys);  // keys page on
    require((sdk_pattern_notes_key_state(5, 6) &
             opxy::pattern_notes::kLedClear) != 0);
    tap_cc(pn::kSession);  // leave Keys for Pattern view
    require(sdk_pattern_notes_mode() == opxy::pattern_notes::kModePatterns);
    tap_cc(pn::kKeys);  // Keys again: starts on the hybrid keys page
    require((sdk_pattern_notes_key_state(5, 6) &
             opxy::pattern_notes::kLedClear) != 0);
    // On a drum track pressing Keys again keeps the drum layout.
    reset_memory();
    engine_id = 3;
    tap_cc(pn::kKeys);
    require(sdk_pattern_notes_mode() == opxy::pattern_notes::kModeKeys);
    require((sdk_pattern_notes_key_state(0, 0) & 8u) != 0);
    tap_cc(pn::kKeys);
    require((sdk_pattern_notes_key_state(0, 0) & 8u) != 0);
    require(sdk_pattern_notes_key_state(6, 3) ==
            (1u | opxy::pattern_notes::kLedPitchBendUp | 4u));
    require(sdk_pattern_notes_key_state(6, 2) ==
            (1u | opxy::pattern_notes::kLedPitchBendUp));
    require(sdk_pattern_notes_key_state(6, 1) ==
            (1u | opxy::pattern_notes::kLedPitchBendUp));
    require(sdk_pattern_notes_key_state(6, 0) ==
            (1u | opxy::pattern_notes::kLedPitchBendUp));
    // A drum key whose pad record has no frames is dark and silent when it
    // also has no sample path.
    reset_memory();
    engine_id = 3;
    *reinterpret_cast<u32*>(drum_records[0]) = 0;
    tap_cc(pn::kKeys);
    require(sdk_pattern_notes_key_state(0, 0) == 0);
    require(pad(11) == 0 && last_on_velocity == 0);
    require((sdk_pattern_notes_key_state(1, 0) & 8u) != 0);
    // A fresh project can have the sample path before the frame count:
    // the pad still lights and plays.
    reset_memory();
    engine_id = 3;
    *reinterpret_cast<u32*>(drum_records[0]) = 0;
    std::memcpy(drum_records[0] + 0x20, "/samples/kick.wav", 18);
    tap_cc(pn::kKeys);
    require((sdk_pattern_notes_key_state(0, 0) & 8u) != 0);
    require(pad(11) == 0 && last_on_velocity == 96);
    release_pad(11);
    // Drumline has no samples on its pads: all 24 drum pads light and play.
    reset_memory();
    engine_id = 4;
    for (u32 i = 0; i < 24; ++i) std::memset(drum_records[i], 0, sizeof drum_records[i]);
    tap_cc(pn::kKeys);
    for (u32 row = 0; row < 4; ++row)
        for (u32 column = 0; column < 6; ++column)
            require((sdk_pattern_notes_key_state(column, row) & 8u) != 0);
    require(pad(11) == 0 && last_on_velocity == 96);
    release_pad(11);

    // Brain with no resolved scale keeps the saved root and lights only the
    // root pitch class; other pads are out of scale and stay dark.
    reset_memory();
    pattern_cc::root = 5;
    pattern_cc::scale_value = opxy::platform::pattern_cc::kScaleMajor;
    pattern_cc::brain_on = true;
    tap_cc(pn::kKeys);
    tap_cc(pn::kKeys);  // expanded view: all 8 columns are notes
    require(sdk_pattern_notes_key_state(0, 0) == 3u);
    require(sdk_pattern_notes_key_state(7, 1) == 3u);
    require(sdk_pattern_notes_key_state(1, 0) ==
            (1u | opxy::pattern_notes::kLedOutOfScale));
    require(sdk_pattern_notes_key_state(0, 1) ==
            (1u | opxy::pattern_notes::kLedOutOfScale));

    // User settings piano keyboard: sharps sit directly above their naturals,
    // and notes outside the chosen key/scale carry kLedOutOfScale (dimmed).
    reset_memory();
    cc(pn::kUser, 127);
    require(sdk_pattern_notes_mode() == opxy::pattern_notes::kModeSettings);
    pattern_cc::root = 0;
    pattern_cc::scale_value = opxy::platform::pattern_cc::kScaleMajor;
    pattern_cc::brain_on = false;
    require(sdk_pattern_notes_key_state(0, 6) ==
            (1u | opxy::pattern_notes::kLedWhiteKey | 2u));  // C root in scale
    require(sdk_pattern_notes_key_state(2, 6) ==
            (1u | opxy::pattern_notes::kLedWhiteKey));  // E in scale
    require(sdk_pattern_notes_key_state(0, 7) ==
            (1u | opxy::pattern_notes::kLedBlackKey |
             opxy::pattern_notes::kLedOutOfScale));  // C# above C, not in C major
    require(sdk_pattern_notes_key_state(1, 7) ==
            (1u | opxy::pattern_notes::kLedBlackKey |
             opxy::pattern_notes::kLedOutOfScale));  // D# above D, not in C major
    require(sdk_pattern_notes_key_state(2, 7) == 0);  // gap between D# and F#
    pattern_cc::root = 2;  // D major: D E F# G A B C#
    require(sdk_pattern_notes_key_state(0, 6) ==
            (1u | opxy::pattern_notes::kLedWhiteKey |
             opxy::pattern_notes::kLedOutOfScale));  // C outside
    require(sdk_pattern_notes_key_state(1, 6) ==
            (1u | opxy::pattern_notes::kLedWhiteKey | 2u));  // D root
    require(sdk_pattern_notes_key_state(0, 7) ==
            (1u | opxy::pattern_notes::kLedBlackKey));  // C# in scale
    require(sdk_pattern_notes_key_state(1, 7) ==
            (1u | opxy::pattern_notes::kLedBlackKey |
             opxy::pattern_notes::kLedOutOfScale));  // D# outside
    require(sdk_pattern_notes_key_state(3, 7) ==
            (1u | opxy::pattern_notes::kLedBlackKey));  // F# in scale
    pattern_cc::scale_value = opxy::platform::pattern_cc::kScaleChromatic;
    require(sdk_pattern_notes_key_state(0, 6) ==
            (1u | opxy::pattern_notes::kLedWhiteKey));  // chromatic: no dim
    require(sdk_pattern_notes_key_state(1, 7) ==
            (1u | opxy::pattern_notes::kLedBlackKey));
    cc(pn::kUser, 0);

    // User settings: launch quantization (row 6 column 1), new pattern length
    // next to it (row 6 column 2), scene launch quantization in row 6 column 4
    // and scene order in row 6 column 5 toggle on single presses. The old
    // default Keys layout pad in row 6 column 7 is dark and inert.
    reset_memory();
    cc(pn::kUser, 127);
    require(sdk_pattern_notes_mode() == opxy::pattern_notes::kModeSettings);
    pattern_cc::quant = 0;
    pattern_cc::scene_quant = 0;
    pattern_cc::order = 0;
    pad(31);  // launch quantization: column 0, row_up 2
    sdk_pattern_notes_settings_poll(0);
    require(pattern_cc::quant == 1);
    pad(31);
    sdk_pattern_notes_settings_poll(0);
    require(pattern_cc::quant == 2);
    pattern_cc::quant = opxy::platform::pattern_cc::kQuantizationChoices - 1;
    pad(31);
    sdk_pattern_notes_settings_poll(0);
    require(pattern_cc::quant == 0);
    pattern_cc::new_bars = 1;
    pad(32);  // new pattern length: column 1, row_up 2, 1 to 8 bars
    for (u32 bars = 2; bars <= 8; ++bars) {
        sdk_pattern_notes_settings_poll(0);
        require(pattern_cc::new_bars == bars);
        pad(32);
    }
    sdk_pattern_notes_settings_poll(0);
    require(pattern_cc::new_bars == 1);
    // Long press time: column 2, row_up 2 cycles long (default), short,
    // medium, long, and shows a popup.
    pattern_cc::long_press_value = opxy::platform::pattern_cc::kLongPressLong;
    require(sdk_pattern_notes_key_state(2, 2) ==
            (1u | opxy::pattern_notes::kLedLongPress | (2u << 1)));
    last_popup[0] = 0;
    pad(33);  // long press: column 2, row_up 2
    sdk_pattern_notes_settings_poll(0);
    require(pattern_cc::long_press() == opxy::platform::pattern_cc::kLongPressShort);
    require(std::strcmp(last_popup, "long press: short") == 0);
    require(sdk_pattern_notes_key_state(2, 2) ==
            (1u | opxy::pattern_notes::kLedLongPress));
    pad(33);
    sdk_pattern_notes_settings_poll(0);
    require(pattern_cc::long_press() == opxy::platform::pattern_cc::kLongPressMedium);
    require(std::strcmp(last_popup, "long press: medium") == 0);
    require(sdk_pattern_notes_key_state(2, 2) ==
            (1u | opxy::pattern_notes::kLedLongPress | (1u << 1)));
    pad(33);
    sdk_pattern_notes_settings_poll(0);
    require(pattern_cc::long_press() == opxy::platform::pattern_cc::kLongPressLong);
    require(std::strcmp(last_popup, "long press: long") == 0);
    // Track 11 mode pad in row 6 column 7 cycles Keys (default) and Drums.
    require(sdk_pattern_notes_key_state(6, 2) ==
            (1u | opxy::pattern_notes::kLedKeyMode | 16u));
    last_popup[0] = 0;
    pad(37);  // column 6, row_up 2
    sdk_pattern_notes_settings_poll(0);
    require(pattern_cc::track11_mode() == opxy::platform::pattern_cc::kTrack11ModeDrums);
    require(std::strcmp(last_popup, "Track 11: Drums") == 0);
    require(sdk_pattern_notes_key_state(6, 2) ==
            (1u | opxy::pattern_notes::kLedKeyMode | 16u | 2u));
    pad(37);
    sdk_pattern_notes_settings_poll(0);
    require(pattern_cc::track11_mode() == opxy::platform::pattern_cc::kTrack11ModeKeys);
    require(std::strcmp(last_popup, "Track 11: Keys") == 0);
    // Keys mode always starts on the hybrid keys page on an instrument track.
    // Pressing Keys a second time shows expanded view, and pressing Keys again
    // returns to the keys page. Leaving and re-entering Keys resets to the
    // keys page.
    cc(pn::kUser, 0);
    tap_cc(pn::kKeys);
    require(sdk_pattern_notes_mode() == opxy::pattern_notes::kModeKeys);
    require((sdk_pattern_notes_key_state(5, 6) &
             opxy::pattern_notes::kLedClear) != 0);
    tap_cc(pn::kKeys);
    require((sdk_pattern_notes_key_state(5, 6) &
             opxy::pattern_notes::kLedClear) == 0);
    tap_cc(pn::kKeys);
    require((sdk_pattern_notes_key_state(5, 6) &
             opxy::pattern_notes::kLedClear) != 0);
    tap_cc(pn::kSession);
    tap_cc(pn::kKeys);
    require((sdk_pattern_notes_key_state(5, 6) &
             opxy::pattern_notes::kLedClear) != 0);
    // Legacy default setter does not make expanded the default on a new Keys
    // entry from another mode.
    pattern_cc::set_default_key_mode(opxy::platform::pattern_cc::kKeyModeExpanded);
    require(pattern_cc::default_key_mode() == opxy::platform::pattern_cc::kKeyModeKeysPage);
    tap_cc(pn::kUser);
    tap_cc(pn::kKeys);
    require(sdk_pattern_notes_mode() == opxy::pattern_notes::kModeKeys);
    require((sdk_pattern_notes_key_state(5, 6) &
             opxy::pattern_notes::kLedClear) != 0);
    // A reconnect reset while expanded in Keys mode returns to the hybrid page.
    sdk_pattern_notes_reset();
    require(sdk_pattern_notes_mode() == opxy::pattern_notes::kModeKeys);
    require((sdk_pattern_notes_key_state(5, 6) &
             opxy::pattern_notes::kLedClear) != 0);
    // Changing to another instrument track returns to the hybrid keys page.
    tap_cc(pn::kKeys);  // expanded view
    require((sdk_pattern_notes_key_state(5, 6) &
             opxy::pattern_notes::kLedClear) == 0);
    selected = 1;  // XY selects track 2
    sdk_pattern_notes_settings_poll(0);
    require(sdk_pattern_notes_keys_track() == 1);
    require((sdk_pattern_notes_key_state(5, 6) &
             opxy::pattern_notes::kLedClear) != 0);
    // A drum track keeps the drum layout.
    reset_memory();
    engine_id = 3;
    tap_cc(pn::kKeys);
    require((sdk_pattern_notes_key_state(0, 0) & 8u) != 0);
    require(sdk_pattern_notes_key_state(6, 3) ==
            (1u | opxy::pattern_notes::kLedPitchBendUp | 4u));
    require(sdk_pattern_notes_key_state(6, 2) ==
            (1u | opxy::pattern_notes::kLedPitchBendUp));
    require(sdk_pattern_notes_key_state(6, 1) ==
            (1u | opxy::pattern_notes::kLedPitchBendUp));
    require(sdk_pattern_notes_key_state(6, 0) ==
            (1u | opxy::pattern_notes::kLedPitchBendUp));
    require(sdk_pattern_notes_key_state(5, 6) ==
            (1u | opxy::pattern_notes::kLedClear));
    require(sdk_pattern_notes_key_state(6, 6) ==
            (1u | opxy::pattern_notes::kLedClear));
    // Return to settings for the remaining setting checks.
    tap_cc(pn::kUser);
    require(sdk_pattern_notes_mode() == opxy::pattern_notes::kModeSettings);
    pad(34);  // scene launch quantization: column 3, row_up 2
    sdk_pattern_notes_settings_poll(0);
    require(pattern_cc::scene_quant == 1);
    pad(34);
    sdk_pattern_notes_settings_poll(0);
    require(pattern_cc::scene_quant == 2);
    pad(35);  // scene order: column 4, row_up 2
    sdk_pattern_notes_settings_poll(0);
    require(pattern_cc::order == 1);
    pad(35);
    sdk_pattern_notes_settings_poll(0);
    require(pattern_cc::order == 0);
    // The old bottom-left Launch XY enable key is gone and does nothing.
    pad(11);  // column 0, row_up 0
    sdk_pattern_notes_settings_poll(0);
    require(pattern_cc::enabled());
    pad(11);
    sdk_pattern_notes_settings_poll(0);
    require(pattern_cc::enabled());
    cc(pn::kUser, 0);

    // Custom scale option below chromatic: selecting custom while Brain is
    // on copies the Brain key and mask. Holding the custom pad lets the
    // 12-note keyboard show the scale; tapping a note toggles it off, the root
    // cannot be turned off, and release ends the edit.
    reset_memory();
    sdk_pattern_notes_set_mode(pn::kModePatterns);
    *reinterpret_cast<u32*>(brain_resolved + 0x74) = 0;  // parent C
    *reinterpret_cast<u32*>(brain_resolved + 0x78) = 2;  // key D -> D dorian
    *reinterpret_cast<u32*>(brain_resolved + 0x7c) = 0;  // major parent
    pattern_cc::root = 5;
    pattern_cc::scale_value = opxy::platform::pattern_cc::kScaleMajor;
    pattern_cc::brain_on = true;
    cc(pn::kUser, 127);
    require(sdk_pattern_notes_mode() == opxy::pattern_notes::kModeSettings);
    require(sdk_pattern_notes_key_state(0, 4) ==
            (1u | opxy::pattern_notes::kLedScale));
    pad(51);  // custom pad below chromatic: press and hold
    sdk_pattern_notes_settings_poll(0);
    require(pattern_cc::scale_value == opxy::platform::pattern_cc::kScaleCustom &&
            pattern_cc::root == 2 && pattern_cc::custom_mask_value == 0x6adu &&
            !pattern_cc::brain_on);
    require(sdk_pattern_notes_key_state(0, 4) ==
            (1u | opxy::pattern_notes::kLedScale | 2u));
    require(sdk_pattern_notes_key_state(1, 6) ==
            (1u | opxy::pattern_notes::kLedWhiteKey |
             opxy::pattern_notes::kLedCustomEdit | 2u));  // root D green
    require(sdk_pattern_notes_key_state(0, 6) ==
            (1u | opxy::pattern_notes::kLedWhiteKey |
             opxy::pattern_notes::kLedCustomEdit));  // C included
    pad(71);  // C white key: turn off
    sdk_pattern_notes_settings_poll(0);
    require(pattern_cc::custom_mask_value == 0x2adu);
    require(sdk_pattern_notes_key_state(0, 6) ==
            (1u | opxy::pattern_notes::kLedWhiteKey |
             opxy::pattern_notes::kLedCustomEdit |
             opxy::pattern_notes::kLedCustomOff));
    pad(72);  // root D cannot be turned off
    sdk_pattern_notes_settings_poll(0);
    require(pattern_cc::custom_mask_value == 0x2adu);
    release_pad(51);  // release custom pad ends edit
    require(sdk_pattern_notes_key_state(0, 6) ==
            (1u | opxy::pattern_notes::kLedWhiteKey |
             opxy::pattern_notes::kLedOutOfScale));  // C off in custom scale: dimmed
    require(sdk_pattern_notes_key_state(1, 6) ==
            (1u | opxy::pattern_notes::kLedWhiteKey | 2u));
    // Keys mode uses the saved custom scale: the root is D and the grid skips
    // off notes.
    cc(pn::kUser, 0);
    tap_cc(pn::kKeys);
    require(sdk_pattern_notes_mode() == opxy::pattern_notes::kModeKeys);
    require((sdk_pattern_notes_key_state(0, 0) & 2u) != 0 &&
            sdk_pattern_notes_key_state(1, 0) == 1u);
    // Selecting custom without Brain keeps the saved root and custom mask.
    sdk_pattern_notes_set_mode(pn::kModePatterns);
    cc(pn::kUser, 127);
    pattern_cc::brain_on = false;
    pattern_cc::scale_value = opxy::platform::pattern_cc::kScaleMajor;
    pattern_cc::root = 5;
    pad(51);
    sdk_pattern_notes_settings_poll(0);
    require(pattern_cc::scale_value == opxy::platform::pattern_cc::kScaleCustom &&
            pattern_cc::root == 5 && pattern_cc::custom_mask_value == 0x2adu);
    release_pad(51);
    // Custom scale save slots: the seven pads right of custom (row_up 4,
    // columns 1 to 7) are slots 0 to 6. Hold 0.4 s to start flashing, press
    // again to save, tap to recall, and any other pad cancels the save.
    require(pattern_cc::custom_scale_slot(0) == 0);
    require(sdk_pattern_notes_key_state(1, 4) ==
            (1u | opxy::pattern_notes::kLedCustomSlot |
             opxy::pattern_notes::kLedCustomOff));
    pad(52);  // slot 0 press
    sdk_pattern_notes_settings_poll(0);
    sdk_pattern_notes_settings_poll(1000);
    sdk_pattern_notes_settings_poll(401000);
    require(sdk_pattern_notes_key_state(1, 4) ==
            (1u | opxy::pattern_notes::kLedCustomSlot | 4u));
    release_pad_note_on(52);  // release after arming keeps the flashing slot
    require(sdk_pattern_notes_key_state(1, 4) ==
            (1u | opxy::pattern_notes::kLedCustomSlot | 4u));
    pad(52);  // second press saves the current custom mask
    sdk_pattern_notes_settings_poll(0);
    require(pattern_cc::custom_scale_slot(0) == 0x2adu);
    require(sdk_pattern_notes_key_state(1, 4) ==
            (1u | opxy::pattern_notes::kLedCustomSlot | 2u));
    // A short tap recalls the saved scale and selects custom.
    pattern_cc::scale_value = opxy::platform::pattern_cc::kScaleMajor;
    pattern_cc::custom_mask_value = 0xfff;
    pattern_cc::brain_on = false;
    pad(52);
    release_pad_note_on(52);
    sdk_pattern_notes_settings_poll(0);
    require(pattern_cc::scale_value == opxy::platform::pattern_cc::kScaleCustom &&
            pattern_cc::custom_mask_value == 0x2adu);
    // Shift + short tap on a saved slot still recalls it.
    pattern_cc::scale_value = opxy::platform::pattern_cc::kScaleMajor;
    pattern_cc::custom_mask_value = 0xfff;
    cc(pn::kPatternShiftPadCc, 127);
    pad(52);
    release_pad_note_on(52);
    sdk_pattern_notes_settings_poll(0);
    require(pattern_cc::scale_value == opxy::platform::pattern_cc::kScaleCustom &&
            pattern_cc::custom_mask_value == 0x2adu &&
            pattern_cc::custom_scale_slot(0) == 0x2adu);
    // Shift + long press on a saved slot flashes it red; a second press
    // deletes it and any other pad cancels the delete.
    pad(52);
    sdk_pattern_notes_settings_poll(0);
    sdk_pattern_notes_settings_poll(1000);
    sdk_pattern_notes_settings_poll(401000);
    require(sdk_pattern_notes_key_state(1, 4) ==
            (1u | opxy::pattern_notes::kLedCustomSlot | 16u));
    release_pad_note_on(52);
    require(sdk_pattern_notes_key_state(1, 4) ==
            (1u | opxy::pattern_notes::kLedCustomSlot | 16u));
    // Another pad cancels the armed delete and does nothing else.
    pad(62);  // scale major pad
    sdk_pattern_notes_settings_poll(0);
    require(pattern_cc::scale_value == opxy::platform::pattern_cc::kScaleCustom);
    require(pattern_cc::custom_scale_slot(0) == 0x2adu);
    require(sdk_pattern_notes_key_state(1, 4) ==
            (1u | opxy::pattern_notes::kLedCustomSlot | 2u));
    // Re-arm and press the same slot again: the saved scale is deleted.
    pad(52);
    sdk_pattern_notes_settings_poll(0);
    sdk_pattern_notes_settings_poll(1000);
    sdk_pattern_notes_settings_poll(401000);
    release_pad_note_on(52);
    require(sdk_pattern_notes_key_state(1, 4) ==
            (1u | opxy::pattern_notes::kLedCustomSlot | 16u));
    last_popup[0] = 0;
    pad(52);  // second press confirms
    sdk_pattern_notes_settings_poll(0);
    require(pattern_cc::custom_scale_slot(0) == 0);
    require(sdk_pattern_notes_key_state(1, 4) ==
            (1u | opxy::pattern_notes::kLedCustomSlot |
             opxy::pattern_notes::kLedCustomOff));
    require(std::strcmp(last_popup, "custom scale: deleted") == 0);
    release_pad_note_on(52);
    cc(pn::kPatternShiftPadCc, 0);
    // An armed slot is cancelled by any other pad, which does nothing else.
    pattern_cc::scale_value = opxy::platform::pattern_cc::kScaleMajor;
    pattern_cc::custom_mask_value = 0xfff;
    pattern_cc::root = 5;
    pad(53);  // slot 1 press
    sdk_pattern_notes_settings_poll(0);
    sdk_pattern_notes_settings_poll(1000);
    sdk_pattern_notes_settings_poll(401000);
    require(sdk_pattern_notes_key_state(2, 4) ==
            (1u | opxy::pattern_notes::kLedCustomSlot | 4u));
    pad(62);  // scale major pad: cancels the armed save and does not change scale
    sdk_pattern_notes_settings_poll(0);
    require(pattern_cc::scale_value == opxy::platform::pattern_cc::kScaleMajor);
    require(sdk_pattern_notes_key_state(2, 4) ==
            (1u | opxy::pattern_notes::kLedCustomSlot |
             opxy::pattern_notes::kLedCustomOff));
    // A short tap on an empty slot does nothing.
    pad(53);
    release_pad_note_on(53);
    sdk_pattern_notes_settings_poll(0);
    require(pattern_cc::scale_value == opxy::platform::pattern_cc::kScaleMajor);
    cc(pn::kUser, 0);

    // USB-MIDI cable 1 duplicates: keep cable 0 events and put a cable 1
    // sentinel after them so stock's parser stops after the kept events.
    {
        u8 data[16] = {0x09, 0x90, 0x18, 0x00, 0x19, 0x90, 0x18, 0x00,
                       0x09, 0x90, 0x1a, 0x00, 0x19, 0x90, 0x1a, 0x00};
        pn::compact_usb_midi_packets(data, sizeof data);
        require(data[0] == 0x09 && data[1] == 0x90 && data[2] == 0x18 && data[3] == 0x00);
        require(data[4] == 0x09 && data[5] == 0x90 && data[6] == 0x1a && data[7] == 0x00);
        require(data[8] == 0x19 && data[9] == 0x00 && data[10] == 0x00 && data[11] == 0x00);
        u8 one[8] = {0x09, 0x90, 0x1a, 0x7f, 0x19, 0x90, 0x1a, 0x7f};
        pn::compact_usb_midi_packets(one, sizeof one);
        require(one[0] == 0x09 && one[1] == 0x90 && one[2] == 0x1a && one[3] == 0x7f);
        require(one[4] == 0x19 && one[5] == 0x00 && one[6] == 0x00 && one[7] == 0x00);
        u8 clean[8] = {0x09, 0x90, 0x18, 0x00, 0x09, 0x90, 0x1a, 0x00};
        pn::compact_usb_midi_packets(clean, sizeof clean);
        require(clean[0] == 0x09 && clean[4] == 0x09 && clean[6] == 0x1a);
        u8 none[8] = {0x19, 0x90, 0x18, 0x00, 0x19, 0x90, 0x1a, 0x00};
        pn::compact_usb_midi_packets(none, sizeof none);
        require(none[0] == 0x19 && none[1] == 0x00 && none[2] == 0x00 && none[3] == 0x00);
    }

    // A track whose engine matches the old loopview machine uses the normal
    // Keys view: Bars top corner, column 8 patterns and normal note pads.
    reset_memory();
    engine_id = 144;
    tap_cc(pn::kKeys);
    require(sdk_pattern_notes_mode() == opxy::pattern_notes::kModeKeys);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerBars);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Blank);
    require((sdk_pattern_notes_key_state(0, 7) & pn::kLedPatternBar) != 0);
    require(pad(11) == 0 && last_on_velocity == 127);
    release_pad(11);
    tap_cc(pn::kScene);
    require(sdk_pattern_notes_mode() == opxy::pattern_notes::kModeScenes);

    // Keys column 8 is blank by default: the grid column shows key states, not
    // track patterns, and the cycle is blank, velocity, volume, send 1, send 2.
    reset_memory();
    tap_cc(pn::kKeys);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Blank);
    require(sdk_pattern_notes_keys_column8_fader() == 0xffffffffu);
    pattern_cc::pattern_count_value = 10;
    pattern_cc::bars_value = 3;
    pattern_cc::playing_bar_value = 2;
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Blank);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerBars);
    require(sdk_pattern_notes_key_state(7, 7) == 0);
    require(sdk_pattern_notes_key_state(5, 6) ==
            (1u | pn::kLedClear));
    require(sdk_pattern_notes_key_state(6, 6) ==
            (1u | pn::kLedClear));
    require(sdk_pattern_notes_key_state(4, 6) ==
            (1u | pn::kLedDouble | 2u));
    require(sdk_pattern_notes_key_state(6, 5) ==
            (1u | opxy::pattern_notes::kLedUndo));
    pattern_cc::launches = 0;
    pattern_cc::create_calls = 0;
    pad(88);  // column 8 row_up 7: blank view, no pattern launch
    pad(18);  // column 8 row_up 0: blank view, no pattern launch
    require(pattern_cc::launches == 0 && pattern_cc::create_calls == 0);
    cc(pn::kPatternShiftPadCc, 127);
    require(sdk_pattern_notes_pattern_create_shift() == 0);
    pad(68);
    require(pattern_cc::launches == 0 && pattern_cc::create_calls == 0);
    cc(pn::kPatternShiftPadCc, 0);
    live_word[0][pn::kPatternVolumeParam] = pn::pattern_volume_level_word(5);
    live_word[0][pn::kPatternSend1Param] = pn::pattern_send_level_word(4);
    live_word[0][pn::kPatternSend2Param] = pn::pattern_send_level_word(7);
    // Velocity is next: the full-height column 8 fader fills all eight rows,
    // so the top row is velocity 127, row_up 5 is 96 and the bottom row is 16.
    tap_arrow_shifted(pn::kArrowRight);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Velocity);
    require(sdk_pattern_notes_keys_column8_fader() == 7);
    pad(88);  // column 7, row_up 7: top row, velocity 127
    require(sdk_pattern_notes_keys_column8_fader() == 7);
    pad(68);  // column 7, row_up 5: velocity 96
    require(sdk_pattern_notes_keys_column8_fader() == 5);
    require(pad(11) == 0 && last_on_velocity == 96);
    release_pad(11);
    pad(18);  // column 7, row_up 0: velocity 16
    require(sdk_pattern_notes_keys_column8_fader() == 0);
    require(pad(11) == 0 && last_on_velocity == 16);
    release_pad(11);
    pad(68);
    require(sdk_pattern_notes_keys_column8_fader() == 5);
    // Volume fader: full-height rows 0..7; row_up 0 is 0 gain (off).
    tap_arrow_shifted(pn::kArrowRight);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Volume);
    require(sdk_pattern_notes_keys_column8_fader() == 5);
    stored_sets = 0;
    pad(48);  // column 7, row_up 3: volume level 3
    require(stored_sets == 1 && last_stored_index == pn::kPatternVolumeParam &&
            stored_word[0][pn::kPatternVolumeParam] == pn::pattern_volume_level_word(3));
    pad(18);  // column 7, row_up 0: volume 0 (off)
    require(stored_sets == 2 && last_stored_index == pn::kPatternVolumeParam &&
            stored_word[0][pn::kPatternVolumeParam] == 0 && mute_sets == 0 &&
            sdk_pattern_notes_keys_column8_fader() == 0);
    tap_arrow_shifted(pn::kArrowRight);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Send1);
    require(sdk_pattern_notes_keys_column8_fader() == 4);
    pad(58);  // column 7, row_up 4: FX I level 4
    require(stored_sets == 3 && last_stored_index == pn::kPatternSend1Param &&
            stored_word[0][pn::kPatternSend1Param] == pn::pattern_send_level_word(4));
    tap_arrow_shifted(pn::kArrowRight);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Send2);
    require(sdk_pattern_notes_keys_column8_fader() == 7);
    pad(68);  // column 7, row_up 5: FX II level 5
    require(stored_sets == 4 && last_stored_index == pn::kPatternSend2Param &&
            stored_word[0][pn::kPatternSend2Param] == pn::pattern_send_level_word(5));
    tap_arrow_shifted(pn::kArrowRight);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Blank);
    require(sdk_pattern_notes_keys_column8_fader() == 0xffffffffu);
    pad(88);
    require(pattern_cc::launches == 0);
    // The View overlay (CC 79) fills column 8 with pattern launch pads; Shift
    // shows the page with the next create slot (patterns 9-16 here) and the
    // next slot creates the next pattern.
    tap_cc(pn::kPatternViewCc);
    require(sdk_pattern_notes_keys_pattern_launch() != 0);
    cc(pn::kPatternShiftPadCc, 127);  // Shift shows the page with the next slot
    require(sdk_pattern_notes_pattern_create_shift() == 1);
    pattern_cc::launches = 0;
    pattern_cc::create_calls = 0;
    pad(68);  // row_up 5 on page 9-16: pattern 11 is the next create slot
    require(pattern_cc::create_calls == 1 &&
            pattern_cc::last_launch_value == 0);
    pad(88);  // row_up 7 on page 9-16: pattern 9 launches
    require(pattern_cc::launches == 1 && pattern_cc::last_launch_number == 108 &&
            pattern_cc::last_launch_value == 9 &&
            sdk_pattern_notes_active_pattern() == 9);
    cc(pn::kPatternShiftPadCc, 0);
    require(sdk_pattern_notes_pattern_create_shift() == 0);
    tap_cc(pn::kPatternViewCc);
    require(sdk_pattern_notes_keys_pattern_launch() == 0);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Blank);

    // Toggling to expanded Keys view hides column 8 and resets it to blank.
    tap_cc(pn::kKeys);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8None);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerNone);
    tap_arrow_shifted(pn::kArrowRight);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8None);
    tap_cc(pn::kPatternSend1Cc);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8None);
    tap_cc(pn::kPatternMixerCc);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8None);
    tap_cc(pn::kKeys);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Blank);
    // Changing the XY active track resets the column 8 view to blank.
    tap_arrow_shifted(pn::kArrowRight);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Velocity);
    selected = 1;  // XY selects track 2
    sdk_pattern_notes_settings_poll(2000);
    require(sdk_pattern_notes_keys_track() == 1);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Blank);
    // The cycle wraps after send 2 back to blank in either direction.
    tap_arrow_shifted(pn::kArrowRight);  // velocity
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Velocity);
    tap_arrow_shifted(pn::kArrowRight);  // volume
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Volume);
    tap_arrow_shifted(pn::kArrowRight);  // send 1
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Send1);
    tap_arrow_shifted(pn::kArrowRight);  // send 2
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Send2);
    tap_arrow_shifted(pn::kArrowRight);  // wrap to blank
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Blank);
    for (u32 i = 0; i < 4; ++i) tap_arrow_shifted(pn::kArrowRight);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Send2);

    // Top-corner pages cycle BAR -> ARP -> SNAPSHOT -> BAR. The SNAPSHOT page
    // has two 2x4 groups across rows 6 and 7: the left group holds 7 parameter
    // snapshots and a yellow modulator at row_up 6 column 3; the right group
    // holds 7 filter snapshots (tracks 1..8 only) and a light blue-green
    // modulator at row_up 6 column 7. Parameter snapshots store parameters
    // 0..7 for all 16 tracks; filter snapshots store on/off, type and four
    // parameters. Long press arms a store (white pulse), second press saves;
    // tap recalls; Shift + long press arms delete (red pulse), second press
    // deletes; holding a modulator and pressing two stored snapshots in its
    // group selects A (green, recalled at once) then B (amber) and starts the
    // timed A->B transition.
    auto snapshot_store = [](u8 note) {
        sdk_pattern_notes_settings_poll(0);
        pad(note);
        sdk_pattern_notes_settings_poll(1000);
        sdk_pattern_notes_settings_poll(401000);
        release_pad_note_on(note);
        pad(note);
        release_pad_note_on(note);
    };
    auto snapshot_recall = [](u8 note) {
        pad(note);
        release_pad_note_on(note);
    };
    auto snapshot_delete = [](u8 note) {
        cc(pn::kPatternShiftPadCc, 127);
        sdk_pattern_notes_settings_poll(0);
        pad(note);
        sdk_pattern_notes_settings_poll(1000);
        sdk_pattern_notes_settings_poll(401000);
        release_pad_note_on(note);
        pad(note);
        release_pad_note_on(note);
        cc(pn::kPatternShiftPadCc, 0);
    };
    const u32 empty_role = pn::kSnapshotRoleEmpty << pn::kSnapshotRoleShift;
    const u32 stored_role = pn::kSnapshotRoleStored << pn::kSnapshotRoleShift;
    const u32 delete_role = pn::kSnapshotRoleDelete << pn::kSnapshotRoleShift;
    reset_memory();
    engine_id = 0;
    tap_cc(pn::kKeys);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerBars);
    tap_cc(pn::kArrowRight);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerArp);
    tap_cc(pn::kArrowRight);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerSnapshot);
    for (u32 row_up = 6; row_up <= 7; ++row_up)
        for (u32 column = 0; column < 8; ++column) {
            if (column == 3 && row_up == 6)
                require(sdk_pattern_notes_key_state(column, row_up) ==
                        (1u | pn::kLedSnapshotTransition | 8u));
            else if (column == 7 && row_up == 6)
                require(sdk_pattern_notes_key_state(column, row_up) ==
                        (1u | pn::kLedSnapshotTransition));
            else {
                const u32 expected = 1u | pn::kLedSnapshotPad | empty_role |
                    (column < 4 ? pn::kLedSnapshotParameter : 0u);
                require(sdk_pattern_notes_key_state(column, row_up) == expected);
            }
        }
    // Filter snapshot store: on, type and four parameters (slot 0 = note 85).
    filter_ons[0] = 1;
    filter_types[0] = 16;
    for (u32 i = 0; i < 4; ++i)
        live_word[0][pn::kFilterFirstParam + i] = 0x21000000 + static_cast<i32>(i) * 0x1000000;
    snapshot_store(85);  // filter slot 0 (row_up 7 column 4)
    require((sdk_pattern_notes_key_state(4, 7) &
             (1u | pn::kLedSnapshotPad | stored_role)) ==
            (1u | pn::kLedSnapshotPad | stored_role));
    // Recall restores type, on and all four parameters.
    filter_ons[0] = 0;
    filter_types[0] = 10;
    stored_sets = 0;
    filter_type_sets = filter_on_sets = filter_publish_calls = 0;
    for (u32 i = 0; i < 4; ++i)
        live_word[0][pn::kFilterFirstParam + i] = 0x70000000;
    snapshot_recall(85);
    require(filter_ons[0] == 1 && filter_types[0] == 16);
    require(filter_type_sets == 1 && filter_on_sets == 1 &&
            filter_publish_calls == 1);
    require(last_filter_publish_type == 16 && last_filter_publish_on == 1);
    for (u32 i = 0; i < 4; ++i)
        require(stored_word[0][pn::kFilterFirstParam + i] ==
                0x21000000 + static_cast<i32>(i) * 0x1000000);
    // Arm a delete with Shift + long press, then confirm on the same pad.
    cc(pn::kPatternShiftPadCc, 127);
    sdk_pattern_notes_settings_poll(0);
    pad(85);
    sdk_pattern_notes_settings_poll(1000);
    sdk_pattern_notes_settings_poll(401000);
    require((sdk_pattern_notes_key_state(4, 7) &
             (1u | pn::kLedSnapshotPad | delete_role)) ==
            (1u | pn::kLedSnapshotPad | delete_role));
    release_pad_note_on(85);
    cc(pn::kPatternShiftPadCc, 0);
    pad(85);
    release_pad_note_on(85);
    require(sdk_pattern_notes_key_state(4, 7) ==
            (1u | pn::kLedSnapshotPad | empty_role));
    // Store filter snapshots A (slot 0, note 85) and B (slot 1, note 86).
    filter_ons[0] = 1;
    filter_types[0] = 16;
    live_word[0][pn::kFilterCutoffParam] = 0x20000000;
    live_word[0][pn::kFilterResonanceParam] = 0x21000000;
    live_word[0][pn::kFilterEnvelopeParam] = 0x22000000;
    live_word[0][pn::kFilterKeyParam] = 0x23000000;
    snapshot_store(85);
    filter_ons[0] = 0;
    filter_types[0] = 9;
    live_word[0][pn::kFilterCutoffParam] = 0x20000005;
    snapshot_store(86);
    // Holding the filter modulator (row_up 6 column 7, note 78) and pressing
    // stored snapshot A starts a timed transition from the live settings to A.
    pattern_cc::remaining_ticks_value = 384;  // 100 ms at 1200 BPM x10
    project_bpm_value = 1200;
    sdk_pattern_notes_settings_poll(6000000);
    live_word[0][pn::kFilterCutoffParam] = 0x20000005;
    filter_ons[0] = 0;
    filter_types[0] = 9;
    require(press_pad_raw(78) == 0);  // hold filter modulator
    require(sdk_pattern_notes_key_state(7, 6) ==
            (1u | pn::kLedSnapshotTransition | 4u));
    pad(85);  // target A
    release_pad_note_on(85);
    require((sdk_pattern_notes_key_state(4, 7) &
             (pn::kLedSnapshotMorphA | pn::kLedSnapshotMorphB)) ==
            pn::kLedSnapshotMorphB);
    require((sdk_pattern_notes_key_state(7, 6) &
             (1u | pn::kLedSnapshotTransition | 4u)) ==
            (1u | pn::kLedSnapshotTransition | 4u));
    release_pad_note_on(78);  // release modulator; transition stays active
    sdk_pattern_notes_settings_poll(6020000);  // 20 ms: step 1 of 5
    require(live_word[0][pn::kFilterCutoffParam] == 0x20000004);
    sdk_pattern_notes_settings_poll(6060000);  // 60 ms: step 3 of 5
    require(live_word[0][pn::kFilterCutoffParam] == 0x20000002);
    require(live_word[0][pn::kFilterFirstParam + 1] == 0x21000000);
    require(filter_ons[0] == 0 && filter_types[0] == 9);
    sdk_pattern_notes_settings_poll(6080000);  // 80 ms: step 4 of 5
    require(live_word[0][pn::kFilterCutoffParam] == 0x20000001);
    sdk_pattern_notes_settings_poll(6100000);  // 100 ms: recall A
    require(live_word[0][pn::kFilterCutoffParam] == 0x20000000);
    require(filter_ons[0] == 1 && filter_types[0] == 16);
    require(sdk_pattern_notes_key_state(7, 6) ==
            (1u | pn::kLedSnapshotTransition));
    require((sdk_pattern_notes_key_state(4, 7) &
             (pn::kLedSnapshotMorphA | pn::kLedSnapshotMorphB)) ==
            pn::kLedSnapshotMorphA);
    require((sdk_pattern_notes_key_state(5, 7) &
             (pn::kLedSnapshotMorphA | pn::kLedSnapshotMorphB)) == 0);
    // A normal tap recalls at once and marks the tapped snapshot active green.
    snapshot_recall(86);
    require(live_word[0][pn::kFilterCutoffParam] == 0x20000005);
    require(filter_ons[0] == 0 && filter_types[0] == 9);
    require((sdk_pattern_notes_key_state(5, 7) &
             (pn::kLedSnapshotMorphA | pn::kLedSnapshotMorphB)) ==
            pn::kLedSnapshotMorphA);
    require((sdk_pattern_notes_key_state(4, 7) &
             (pn::kLedSnapshotMorphA | pn::kLedSnapshotMorphB)) == 0);
    snapshot_recall(85);
    require(live_word[0][pn::kFilterCutoffParam] == 0x20000000);
    require(filter_ons[0] == 1 && filter_types[0] == 16);
    // Auto Capture Settings is off by default: modulating from unsaved live
    // settings does not create a snapshot.
    live_word[0][pn::kFilterCutoffParam] = 0x22000000;
    filter_ons[0] = 1;
    filter_types[0] = 16;
    sdk_pattern_notes_settings_poll(6100000);
    require(press_pad_raw(78) == 0);
    pad(85);
    release_pad_note_on(85);
    require((sdk_pattern_notes_key_state(6, 7) &
             (1u | pn::kLedSnapshotPad | pn::kSnapshotRoleMask)) ==
            (1u | pn::kLedSnapshotPad | empty_role));
    release_pad_note_on(78);
    sdk_pattern_notes_settings_poll(6200000);
    // Enabled, Auto Capture saves the unsaved starting settings to the next
    // empty slot (slot 2, column 6 row 7, note 87) when modulation starts.
    pattern_cc::set_auto_capture(true);
    live_word[0][pn::kFilterCutoffParam] = 0x22000000;
    filter_ons[0] = 1;
    filter_types[0] = 16;
    sdk_pattern_notes_settings_poll(6300000);
    require(press_pad_raw(78) == 0);
    pad(85);
    release_pad_note_on(85);
    require((sdk_pattern_notes_key_state(6, 7) &
             (1u | pn::kLedSnapshotPad | pn::kSnapshotRoleMask)) ==
            (1u | pn::kLedSnapshotPad | stored_role));
    require((sdk_pattern_notes_key_state(4, 7) &
             (pn::kLedSnapshotMorphA | pn::kLedSnapshotMorphB)) ==
            pn::kLedSnapshotMorphB);
    release_pad_note_on(78);
    sdk_pattern_notes_settings_poll(6400000);
    require((sdk_pattern_notes_key_state(4, 7) &
             (pn::kLedSnapshotMorphA | pn::kLedSnapshotMorphB)) ==
            pn::kLedSnapshotMorphA);
    snapshot_recall(87);
    require(filter_ons[0] == 1 && filter_types[0] == 16);
    require(live_word[0][pn::kFilterCutoffParam] == 0x22000000);
    require((sdk_pattern_notes_key_state(6, 7) &
             (pn::kLedSnapshotMorphA | pn::kLedSnapshotMorphB)) ==
            pn::kLedSnapshotMorphA);
    // Live settings matching a saved snapshot are not captured again.
    live_word[0][pn::kFilterCutoffParam] = 0x20000005;
    filter_ons[0] = 0;
    filter_types[0] = 9;
    sdk_pattern_notes_settings_poll(6500000);
    require(press_pad_raw(78) == 0);
    pad(85);
    release_pad_note_on(85);
    require((sdk_pattern_notes_key_state(7, 7) &
             (1u | pn::kLedSnapshotPad | pn::kSnapshotRoleMask)) ==
            (1u | pn::kLedSnapshotPad | empty_role));
    pattern_cc::set_auto_capture(false);
    release_pad_note_on(78);
    sdk_pattern_notes_settings_poll(6600000);
    // Store parameter snapshots A (slot 0, note 81) and B (slot 1, note 82).
    for (u32 i = 0; i < 8; ++i)
        live_word[0][i] = 0x30000000 + static_cast<i32>(i) * 0x01000000;
    snapshot_store(81);
    for (u32 i = 0; i < 8; ++i)
        live_word[0][i] = 0x30000005 + static_cast<i32>(i) * 0x01000000;
    snapshot_store(82);
    // Holding the parameter modulator (note 74) and pressing A transitions
    // from live 0x30000005 to A; release of the modulator keeps it running.
    sdk_pattern_notes_settings_poll(6600000);
    require(press_pad_raw(74) == 0);
    require(sdk_pattern_notes_key_state(3, 6) ==
            (1u | pn::kLedSnapshotTransition | 8u | 4u));
    pad(81);
    release_pad_note_on(81);
    require((sdk_pattern_notes_key_state(0, 7) &
             (pn::kLedSnapshotMorphA | pn::kLedSnapshotMorphB)) ==
            pn::kLedSnapshotMorphB);
    release_pad_note_on(74);
    sdk_pattern_notes_settings_poll(6620000);
    require(live_word[0][0] == 0x30000004);
    sdk_pattern_notes_settings_poll(6660000);
    require(live_word[0][0] == 0x30000002);
    sdk_pattern_notes_settings_poll(6680000);
    require(live_word[0][0] == 0x30000001);
    sdk_pattern_notes_settings_poll(6700000);
    require(live_word[0][0] == 0x30000000);
    require((sdk_pattern_notes_key_state(0, 7) &
             (pn::kLedSnapshotMorphA | pn::kLedSnapshotMorphB)) ==
            pn::kLedSnapshotMorphA);
    require(sdk_pattern_notes_key_state(3, 6) ==
            (1u | pn::kLedSnapshotTransition | 8u));
    snapshot_recall(82);
    require(live_word[0][0] == 0x30000005);
    require((sdk_pattern_notes_key_state(1, 7) &
             (pn::kLedSnapshotMorphA | pn::kLedSnapshotMorphB)) ==
            pn::kLedSnapshotMorphA);
    snapshot_recall(81);
    require(live_word[0][0] == 0x30000000);
    // Changing corner page clears the transient active colours.
    tap_cc(pn::kArrowRight);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerBars);
    tap_cc(pn::kArrowLeft);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerSnapshot);
    for (u32 column = 4; column <= 6; ++column)
        require((sdk_pattern_notes_key_state(column, 7) &
                 (pn::kLedSnapshotMorphA | pn::kLedSnapshotMorphB)) == 0);
    for (u32 column = 0; column <= 1; ++column)
        require((sdk_pattern_notes_key_state(column, 7) &
                 (pn::kLedSnapshotMorphA | pn::kLedSnapshotMorphB)) == 0);
    // Filter snapshots exist only for tracks 1..8 (indices 0..7).
    selected = 7;
    sdk_pattern_notes_settings_poll(6200000);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerSnapshot);
    filter_ons[7] = 1;
    filter_types[7] = 17;
    for (u32 i = 0; i < 4; ++i)
        live_word[7][pn::kFilterFirstParam + i] = 0x31000000 + static_cast<i32>(i);
    snapshot_store(85);
    require((sdk_pattern_notes_key_state(4, 7) &
             (1u | pn::kLedSnapshotPad | stored_role)) ==
            (1u | pn::kLedSnapshotPad | stored_role));
    selected = 8;  // track 9 custom Keys page has no filter snapshot page
    sdk_pattern_notes_settings_poll(6300000);
    require(sdk_pattern_notes_keys_track() == 8);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerBars);
    require(sdk_pattern_notes_key_state(4, 7) == 0);
    require((sdk_pattern_notes_key_state(4, 6) &
             (1u | opxy::pattern_notes::kLedDouble)) ==
            (1u | opxy::pattern_notes::kLedDouble));
    snapshot_store(85);
    require(sdk_pattern_notes_key_state(4, 7) == 0);
    // Track 1 parameter snapshot slot 4 store/recall (row_up 6 column 0).
    selected = 0;
    sdk_pattern_notes_settings_poll(6400000);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerSnapshot);
    for (u32 i = 0; i < 8; ++i)
        live_word[0][i] = 0x15000000 + static_cast<i32>(i) * 0x10000;
    snapshot_store(71);  // row_up 6 column 0, slot 4
    require((sdk_pattern_notes_key_state(0, 6) &
             (1u | pn::kLedSnapshotPad | stored_role)) ==
            (1u | pn::kLedSnapshotPad | stored_role));
    for (u32 i = 0; i < 8; ++i) live_word[0][i] = 0x60000000;
    snapshot_recall(71);
    for (u32 i = 0; i < 8; ++i)
        require(stored_word[0][i] ==
                0x15000000 + static_cast<i32>(i) * 0x10000);
    // Parameter snapshot delete leaves only the addressed slot clear.
    snapshot_store(82);
    snapshot_delete(81);
    require(sdk_pattern_notes_key_state(0, 7) ==
            (1u | pn::kLedSnapshotPad | empty_role |
             pn::kLedSnapshotParameter));
    require((sdk_pattern_notes_key_state(1, 7) &
             (1u | pn::kLedSnapshotPad | stored_role |
              pn::kLedSnapshotParameter)) ==
            (1u | pn::kLedSnapshotPad | stored_role |
             pn::kLedSnapshotParameter));
    // The corner cycle is BAR -> ARP -> SNAPSHOT -> BAR: one Right from
    // SNAPSHOT returns to the bar page, and Left steps back through SNAPSHOT
    // and ARP to BAR.
    tap_cc(pn::kArrowRight);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerBars);
    tap_cc(pn::kArrowLeft);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerSnapshot);
    tap_cc(pn::kArrowLeft);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerArp);
    tap_cc(pn::kArrowLeft);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerBars);

    // Keys view right column keeps its Session-view controls for the active XY
    // track. The top four buttons no longer set pattern length, and Send 1 /
    // Send 2 / Mix switch column 8 to that fader view for the active track. No
    // right-column button selects a track.
    reset_memory();
    project_bytes[0x98 + 2] = 1;  // track 3 current pattern 2 (index 1)
    selected = 2;                 // XY active track 3
    tap_cc(pn::kKeys);            // keys page, column 8 visible
    require(sdk_pattern_notes_keys_track() == 2);
    require(sdk_pattern_notes_selected_track() == 2);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Blank);
    live_word[2][pn::kPatternVolumeParam] = pn::pattern_volume_level_word(5);
    live_word[2][pn::kPatternSend1Param] = pn::pattern_send_level_word(4);
    live_word[2][pn::kPatternSend2Param] = pn::pattern_send_level_word(7);
    // The top four right-column buttons no longer set pattern length; they do
    // nothing in Keys mode. Length is set with a long press on the bar page.
    pattern_cc::length_calls = 0;
    cc(pn::kTrackTopCc - 10, 127);
    sdk_pattern_notes_settings_poll(401000);
    cc(pn::kTrackTopCc - 10, 0);
    require(pattern_cc::length_calls == 0);
    require(sdk_pattern_notes_pattern_length_hold() == 0);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerBars);
    pattern_cc::bars_value = 1;
    sdk_pattern_notes_settings_poll(500000);
    require(pad(83) == 2 && last_on_velocity == 0);  // bar 3, top row column 3
    sdk_pattern_notes_settings_poll(900000);
    require(pattern_cc::length_calls == 1 &&
            pattern_cc::last_length_track == 2 &&
            pattern_cc::last_length_pattern == 1 &&
            pattern_cc::last_length_bars == 3);
    release_pad_note_on(83);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerBars);
    // Tap Send 1 opens FX I on column 8 for the active track; tap closes it.
    tap_cc(pn::kPatternSend1Cc);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Send1);
    require(sdk_pattern_notes_keys_column8_fader() == 4);
    stored_sets = 0;
    pad(68);  // column 7, row_up 5: FX I level 5
    require(stored_sets == 1 && last_stored_index == pn::kPatternSend1Param &&
            stored_word[2][pn::kPatternSend1Param] == pn::pattern_send_level_word(5));
    tap_cc(pn::kPatternSend1Cc);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Blank);
    // Another button switches the view; tapping the same button closes it.
    tap_cc(pn::kPatternSend2Cc);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Send2);
    require(sdk_pattern_notes_keys_column8_fader() == 7);
    tap_cc(pn::kPatternMixerCc);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Volume);
    require(sdk_pattern_notes_keys_column8_fader() == 5);
    stored_sets = 0;
    pad(48);  // column 7, row_up 3: volume level 3
    require(stored_sets == 1 && last_stored_index == pn::kPatternVolumeParam &&
            stored_word[2][pn::kPatternVolumeParam] == pn::pattern_volume_level_word(3));
    pad(68);  // column 7, row_up 5: volume level 5
    require(stored_sets == 2 &&
            stored_word[2][pn::kPatternVolumeParam] == pn::pattern_volume_level_word(5));
    pad(18);  // column 7, row_up 0: volume 0 (off)
    require(mute_sets == 0 && stored_sets == 3 &&
            stored_word[2][pn::kPatternVolumeParam] == 0 &&
            sdk_pattern_notes_keys_column8_fader() == 0);
    pad(68);  // restore volume level 5 for the held preview checks
    require(stored_sets == 4 &&
            sdk_pattern_notes_keys_column8_fader() == 5);
    tap_cc(pn::kPatternMixerCc);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Blank);
    require(sdk_pattern_notes_keys_track() == 2);
    require(sdk_pattern_notes_selected_track() == 2);
    // Hold Send 1 from a latched Send 2 view: column 8 pads preview live only,
    // stored values stay unchanged, and release restores the live value and
    // returns to the previous view.
    tap_cc(pn::kPatternSend2Cc);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Send2);
    const i32 keys_saved_live = live_word[2][pn::kPatternSend1Param];
    const i32 keys_saved_stored = stored_word[2][pn::kPatternSend1Param];
    hold_button(pn::kPatternSend1Cc);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Send1);
    require(sdk_pattern_notes_keys_column8_fader() == 5);
    stored_sets = 0;
    pad(58);  // column 7, row_up 4: FX I level 4 live
    require(sdk_pattern_notes_keys_column8_fader() == 4);
    require(live_word[2][pn::kPatternSend1Param] == pn::pattern_send_level_word(4));
    require(stored_word[2][pn::kPatternSend1Param] == keys_saved_stored &&
            stored_sets == 0);
    live_word[2][pn::kPatternSend1Param] = keys_saved_live;  // stock bar reload
    sdk_pattern_notes_settings_poll(403000);
    require(live_word[2][pn::kPatternSend1Param] == pn::pattern_send_level_word(4));
    cc(pn::kPatternSend1Cc, 0);
    require(live_word[2][pn::kPatternSend1Param] == keys_saved_live);
    require(stored_word[2][pn::kPatternSend1Param] == keys_saved_stored);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Send2);
    require(sdk_pattern_notes_keys_column8_fader() == 7);
    // Hold Mixer from Send 2: live volume preview on the active track; release
    // restores volume and returns to Send 2.
    const i32 keys_saved_volume = live_word[2][pn::kPatternVolumeParam];
    hold_button(pn::kPatternMixerCc);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Volume);
    require(sdk_pattern_notes_keys_column8_fader() == 5);  // stored volume level 5
    stored_sets = 0;
    mute_sets = 0;
    pad(58);  // column 7, row_up 4: volume level 4 live
    require(sdk_pattern_notes_keys_column8_fader() == 4);
    require(live_word[2][pn::kPatternVolumeParam] == pn::pattern_volume_level_word(4));
    require(stored_word[2][pn::kPatternVolumeParam] == keys_saved_volume &&
            stored_sets == 0);
    pad(18);  // row 0: live volume 0 (off)
    require(mute_sets == 0 && stored_sets == 0 &&
            live_word[2][pn::kPatternVolumeParam] == 0 &&
            sdk_pattern_notes_keys_column8_fader() == 0);
    pad(58);  // restore live volume level 4 before release
    require(sdk_pattern_notes_keys_column8_fader() == 4);
    cc(pn::kPatternMixerCc, 0);
    require(live_word[2][pn::kPatternVolumeParam] == keys_saved_volume);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Send2);
    require(sdk_pattern_notes_keys_column8_fader() == 7);
    // A project generation change cancels a held Keys fader without restoring
    // old words into the new project.
    reset_memory();
    tap_cc(pn::kKeys);
    const i32 keys_before_reload = live_word[0][pn::kPatternSend1Param];
    hold_button(pn::kPatternSend1Cc);
    pad(58);  // column 7, row_up 4: FX I level 4 live
    const u32 keys_live_before = live_sets;
    ++generation;
    sdk_pattern_notes_settings_poll(500000);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Blank);
    require(live_sets == keys_live_before);
    require(live_word[0][pn::kPatternSend1Param] == pn::pattern_send_level_word(4) &&
            stored_word[0][pn::kPatternSend1Param] == keys_before_reload);
    cc(pn::kPatternSend1Cc, 0);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Blank);

    // The same column 8 views work on the drum page; blank is the default and
    // no track patterns show without the View overlay. A track change resets
    // the column 8 view to blank.
    reset_memory();
    engine_id = 3;
    pattern_cc::pattern_count_value = 12;
    pattern_cc::pattern_filled[9] = true;
    live_word[0][pn::kPatternVolumeParam] = pn::pattern_volume_level_word(2);
    live_word[0][pn::kPatternSend1Param] = pn::pattern_send_level_word(5);
    live_word[0][pn::kPatternSend2Param] = pn::pattern_send_level_word(1);
    tap_cc(pn::kKeys);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Blank);
    require(sdk_pattern_notes_keys_column8_fader() == 0xffffffffu);
    require(sdk_pattern_notes_pattern_create_shift() == 0);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerBars);
    require((sdk_pattern_notes_key_state(4, 6) & pn::kLedDouble) != 0);
    pattern_cc::launches = 0;
    pattern_cc::create_calls = 0;
    pad(18);
    cc(pn::kPatternShiftPadCc, 127);
    pad(68);
    require(pattern_cc::launches == 0 && pattern_cc::create_calls == 0);
    cc(pn::kPatternShiftPadCc, 0);
    tap_arrow_shifted(pn::kArrowRight);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Velocity);
    require(sdk_pattern_notes_keys_column8_fader() == 5);  // drum default row 5 = 96
    stored_sets = 0;
    pad(58);  // column 7, row_up 4: drum velocity level 2 = 64
    require(sdk_pattern_notes_keys_column8_fader() == 4 && stored_sets == 0);
    engine_id = 4;  // Drumline plays all 24 drum pads
    require(pad(11) == 0 && last_on_note == 53 && last_on_velocity == 64);
    release_pad(11);
    engine_id = 3;
    tap_arrow_shifted(pn::kArrowRight);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Volume);
    require(sdk_pattern_notes_keys_column8_fader() == 2);
    pad(68);  // column 7, row_up 5: volume level 5
    require(stored_sets == 1 && last_stored_index == pn::kPatternVolumeParam &&
            stored_word[0][pn::kPatternVolumeParam] == pn::pattern_volume_level_word(5));
    pad(18);  // bottom right row 0: volume 0 (off)
    require(mute_sets == 0 && stored_sets == 2 &&
            stored_word[0][pn::kPatternVolumeParam] == 0 &&
            sdk_pattern_notes_keys_column8_fader() == 0);
    tap_arrow_shifted(pn::kArrowRight);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Send1);
    require(sdk_pattern_notes_keys_column8_fader() == 5);
    pad(58);  // column 7, row_up 4: FX I level 4
    require(stored_sets == 3 && last_stored_index == pn::kPatternSend1Param &&
            stored_word[0][pn::kPatternSend1Param] == pn::pattern_send_level_word(4));
    tap_arrow_shifted(pn::kArrowRight);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Send2);
    require(sdk_pattern_notes_keys_column8_fader() == 1);
    pad(68);  // column 7, row_up 5: FX II level 5
    require(stored_sets == 4 && last_stored_index == pn::kPatternSend2Param &&
            stored_word[0][pn::kPatternSend2Param] == pn::pattern_send_level_word(5));
    tap_arrow_shifted(pn::kArrowRight);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Blank);
    require(pattern_cc::launches == 0);
    // The View overlay launches from column 8 on the drum page too.
    tap_cc(pn::kPatternViewCc);
    pattern_cc::launches = 0;
    pad(88);  // pattern 1
    require(pattern_cc::launches == 1 && pattern_cc::last_launch_value == 1);
    tap_cc(pn::kPatternViewCc);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Blank);
    require(sdk_pattern_notes_keys_column8_fader() == 0xffffffffu);
    // Changing the XY active track resets the column 8 view to blank.
    tap_arrow_shifted(pn::kArrowRight);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Velocity);
    stored_sets = 0;
    selected = 1;  // XY selects track 2
    sdk_pattern_notes_settings_poll(2000);
    require(sdk_pattern_notes_keys_track() == 1);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Blank);
    pad(68);  // blank view: no volume change on the new track
    require(stored_sets == 0);
    tap_arrow_shifted(pn::kArrowRight);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Velocity);
    tap_cc(pn::kScene);
    tap_cc(pn::kKeys);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Blank);
    require(sdk_pattern_notes_pattern_create_shift() == 0);

    // Arpeggiator hold latch: notes already playing when hold turns on latch
    // when released; turning hold off sends the stock player note-off for
    // latched notes that are not physically held, and clears latches. Notes
    // still physically held when hold turns off keep playing.
    reset_memory();
    tap_cc(pn::kKeys);
    tap_cc(pn::kArrowRight);  // Arp page
    require(pad(81) == 0 && last_on_velocity == 0);  // arp on
    require(arp_on_flags[0] == 1);
    require(pad(11) == 0 && last_on_note == 48 && last_on_velocity == 127);
    require(pad(71) == 0 && last_on_velocity == 0);  // hold on while note plays
    require(arp_params[0][3] == pn::kArpHoldOn);
    arp_note_off_calls = 0;
    release_pad(11);  // release latches the playing note, sends no player off
    require(arp_note_off_calls == 0);
    pad(71);  // hold off: latch release sends one player note-off for note 48
    require(arp_params[0][3] == 0);
    require(arp_note_off_calls == 1 && last_arp_note_off_track == 0 &&
            last_arp_note_off_note == 48);
    pad(71);  // hold on again: latch is clear
    require(arp_params[0][3] == pn::kArpHoldOn);
    pad(71);  // hold off: no second player note-off
    require(arp_note_off_calls == 1);
    // A latched note that is physically held again when hold turns off does
    // not get a player note-off; the latch clears when hold turns off.
    require(pad(11) == 0 && last_on_note == 48);
    pad(71);  // hold on
    release_pad(11);  // latch note 48
    require(pad(11) == 0 && last_on_note == 48);  // physically hold it again
    pad(71);  // hold off while note held: no player note-off
    require(arp_note_off_calls == 1);
    release_pad(11);  // normal release now
    require(arp_note_off_calls == 1);
    // Turning the arpeggiator off clears any latch (player all-notes-off stops
    // the player instead of per-note player note-offs).
    pad(71);  // hold on
    require(pad(11) == 0 && last_on_note == 48);
    release_pad(11);  // latch
    pad(81);  // arp off
    require(arp_on_flags[0] == 0);
    require(arp_note_off_calls == 1);
    const u32 all_off_before = arp_all_off_calls;
    require(arp_all_off_calls == all_off_before);
    // Notes that start after hold turns on latch the same way.
    reset_memory();
    tap_cc(pn::kKeys);
    tap_cc(pn::kArrowRight);  // Arp page
    pad(81);  // arp on
    pad(71);  // hold on
    arp_note_off_calls = 0;
    require(pad(12) == 0 && last_on_note == 49);
    release_pad(12);  // latch note 49
    pad(71);  // hold off: sends player note-off for note 49
    require(arp_note_off_calls == 1 && last_arp_note_off_note == 49);

    // Right-column Performance pad (CC 89): a quick tap opens and keeps
    // Performance; holding opens only while held; a tap in Performance returns
    // to the previous mode. Scene and Settings keep CC 89 as their modifier.
    reset_memory();
    require(sdk_pattern_notes_mode() == pn::kModePatterns);
    cc(pn::kPatternPerformanceCc, 127);
    require(sdk_pattern_notes_mode() == pn::kModePerformance);
    sdk_pattern_notes_settings_poll(1000);
    cc(pn::kPatternPerformanceCc, 0);
    require(sdk_pattern_notes_mode() == pn::kModePerformance);  // tap keeps it
    cc(pn::kPatternPerformanceCc, 127);
    sdk_pattern_notes_settings_poll(2000);
    cc(pn::kPatternPerformanceCc, 0);
    require(sdk_pattern_notes_mode() == pn::kModePatterns);  // tap returns
    cc(pn::kPatternPerformanceCc, 127);
    sdk_pattern_notes_settings_poll(3000);
    sdk_pattern_notes_settings_poll(403000);
    require(sdk_pattern_notes_mode() == pn::kModePerformance);
    cc(pn::kPatternPerformanceCc, 0);
    require(sdk_pattern_notes_mode() == pn::kModePatterns);  // hold is temporary
    // Holding Performance from Keys returns to Keys on release.
    tap_cc(pn::kKeys);
    cc(pn::kPatternPerformanceCc, 127);
    sdk_pattern_notes_settings_poll(404000);
    sdk_pattern_notes_settings_poll(804000);
    require(sdk_pattern_notes_mode() == pn::kModePerformance);
    cc(pn::kPatternPerformanceCc, 0);
    require(sdk_pattern_notes_mode() == pn::kModeKeys);
    // Scene opens Performance on CC 89 and returns to Scene on a second tap;
    // Label is the held modifier on CC 69. Settings ignores CC 89.
    reset_memory();
    tap_cc(pn::kScene);
    require(sdk_pattern_notes_mode() == pn::kModeScenes);
    tap_cc(pn::kPatternPerformanceCc);
    require(sdk_pattern_notes_mode() == pn::kModePerformance);
    tap_cc(pn::kPatternPerformanceCc);
    require(sdk_pattern_notes_mode() == pn::kModeScenes);
    cc(pn::kSceneLabelCc, 127);
    require(sdk_pattern_notes_scene_modifiers() == pn::kSceneModifierLabel);
    cc(pn::kSceneLabelCc, 0);
    require(sdk_pattern_notes_scene_modifiers() == 0);
    reset_memory();
    tap_cc(pn::kUser);
    require(sdk_pattern_notes_mode() == pn::kModeSettings);
    cc(pn::kPatternPerformanceCc, 127);
    require(sdk_pattern_notes_mode() == pn::kModeSettings);
    cc(pn::kPatternPerformanceCc, 0);
    require(sdk_pattern_notes_mode() == pn::kModeSettings);

    // Right-column View pad (CC 79) in Pattern view: hold shows the bottom-row
    // pattern bar length view; tap latches it; tapping a bottom pad queues the
    // length of the active pattern. Closing the view restores pattern pads.
    reset_memory();
    pattern_cc::length_calls = 0;
    pattern_cc::launches = 0;
    cc(pn::kPatternViewCc, 127);
    sdk_pattern_notes_settings_poll(1000);
    sdk_pattern_notes_settings_poll(401000);
    require(sdk_pattern_notes_pattern_bar_view() != 0);
    pad(13);  // bottom row column 2: bar 3
    require(pattern_cc::length_calls == 1 &&
            pattern_cc::last_length_track == 0 &&
            pattern_cc::last_length_pattern == 0 &&
            pattern_cc::last_length_bars == 3);
    cc(pn::kPatternViewCc, 0);
    require(sdk_pattern_notes_pattern_bar_view() == 0);
    pad(11);  // pattern 8 pad again after the view closes
    require(pattern_cc::length_calls == 1 && pattern_cc::launches == 1);
    tap_cc(pn::kPatternViewCc);
    require(sdk_pattern_notes_pattern_bar_view() != 0);
    pad(12);  // bottom row column 1: bar 2
    require(pattern_cc::length_calls == 2 && pattern_cc::last_length_bars == 2);
    tap_cc(pn::kPatternViewCc);
    require(sdk_pattern_notes_pattern_bar_view() == 0);

    // Right-column View pad in Keys mode: the column 8 pattern launch overlay
    // shows all eight rows for the active track. Hold is temporary, tap
    // latches.
    reset_memory();
    tap_cc(pn::kKeys);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Blank);
    pattern_cc::launches = 0;
    cc(pn::kPatternViewCc, 127);
    sdk_pattern_notes_settings_poll(1000);
    sdk_pattern_notes_settings_poll(401000);
    require(sdk_pattern_notes_keys_pattern_launch() != 0);
    pad(88);  // column 8 row 1: pattern 1
    require(pattern_cc::launches == 1);
    require(pattern_cc::last_launch_value == 1);
    require(sdk_pattern_notes_active_pattern() == 1);
    pad(78);  // column 8 row 2: pattern 2
    require(pattern_cc::launches == 2);
    require(pattern_cc::last_launch_value == 2);
    require(sdk_pattern_notes_active_pattern() == 2);
    cc(pn::kPatternViewCc, 0);
    require(sdk_pattern_notes_keys_pattern_launch() == 0);
    pad(78);  // outside the overlay column 8 is blank: no pattern launch
    require(pattern_cc::launches == 2);
    tap_cc(pn::kPatternViewCc);
    require(sdk_pattern_notes_keys_pattern_launch() != 0);
    pad(78);
    require(pattern_cc::launches == 3);
    // Overlay page follows the active pattern cache, including a launch that
    // stock has queued but not yet applied to the live scene byte: launch P10
    // from Pattern view page 2 while the live scene byte stays at P1.
    tap_cc(pn::kSession);
    require(sdk_pattern_notes_mode() == opxy::pattern_notes::kModePatterns);
    tap_cc(pn::kArrowDown);  // Pattern view page 2: patterns 9..16
    pattern_cc::launches = 0;
    pad(71);  // track 1, second row of page 2: pattern 10
    require(pattern_cc::launches == 1 && pattern_cc::last_launch_value == 10);
    require(sdk_pattern_notes_active_pattern() == 10);
    require(project_bytes[0x98] == 0);  // live scene byte is still P1
    tap_cc(pn::kKeys);
    tap_cc(pn::kPatternViewCc);
    require(sdk_pattern_notes_keys_pattern_launch() != 0);
    require(sdk_pattern_notes_keys_pattern_launch_page() == 1);
    pad(88);  // top row, page 9..16: pattern 9
    require(pattern_cc::launches == 2 && pattern_cc::last_launch_value == 9);
    require(sdk_pattern_notes_active_pattern() == 9);
    pad(78);  // second row: pattern 10
    require(pattern_cc::launches == 3 && pattern_cc::last_launch_value == 10);
    // Back on P1 with 8 patterns and Shift held, the overlay shows 9..16 so
    // the next create slot (pattern 9) is visible and creates pattern 9.
    project_bytes[0x98] = 0;
    pattern_cc::pattern_count_value = 8;
    pattern_cc::create_calls = 0;
    cc(pn::kPatternShiftPadCc, 127);
    sdk_pattern_notes_settings_poll(0);
    require(sdk_pattern_notes_keys_pattern_launch_page() == 1);
    pad(88);  // Shift + top row: create pattern 9
    require(pattern_cc::create_calls == 1);
    pattern_cc::pattern_count_value = 9;  // stock adds the created pattern
    require(sdk_pattern_notes_active_pattern() == 9);
    cc(pn::kPatternShiftPadCc, 0);
    // Shift released: the overlay stays on page 2 from the created P9 cache.
    require(sdk_pattern_notes_keys_pattern_launch_page() == 1);
    tap_cc(pn::kPatternViewCc);
    require(sdk_pattern_notes_keys_pattern_launch() == 0);
    pattern_cc::pattern_count_value = 16;
    // Opening a Keys fader view closes a latched or held launch overlay and
    // switches column 8 to that fader.
    reset_memory();
    tap_cc(pn::kKeys);
    tap_cc(pn::kPatternViewCc);
    require(sdk_pattern_notes_keys_pattern_launch() != 0);
    tap_cc(pn::kPatternSend1Cc);
    require(sdk_pattern_notes_keys_pattern_launch() == 0);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Send1);
    tap_cc(pn::kPatternViewCc);
    require(sdk_pattern_notes_keys_pattern_launch() != 0);
    // Closing the overlay returns to the column 8 view underneath (Send 1).
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Send1);
    tap_cc(pn::kPatternViewCc);
    require(sdk_pattern_notes_keys_pattern_launch() == 0);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Send1);
    // Shared remaining-time helper: ticks -> microseconds from the tempo.
    pattern_cc::remaining_ticks_value = 384;  // 100 ms at 1200 BPM x10
    project_bpm_value = 1200;
    require(sdk_pattern_notes_pattern_remaining_ticks(3) == 384);
    require(pattern_cc::remaining_ticks_track == 3);
    require(sdk_pattern_notes_pattern_remaining_us(3) == 100000);
    require(pattern_cc::remaining_ticks_track == 3);
    project_bpm_value = 600;  // 60 BPM: twice as long
    require(sdk_pattern_notes_pattern_remaining_us(3) == 200000);
    project_bpm_value = 0;
    require(sdk_pattern_notes_pattern_remaining_us(3) == 0);
    pattern_cc::remaining_ticks_value = 0;
    project_bpm_value = 1200;
    require(sdk_pattern_notes_pattern_remaining_us(3) == 0);

    // 64-step sequencer page (right-column pad CC 69): Pattern view and Keys
    // mode. Tap latches, hold is temporary. The grid shows bars 1..4, two rows
    // per bar; Up/Down arrows switch bars 5..8. Steps with notes are green,
    // the playing step pulses, and bars past the length are dark and inert.
    reset_memory();
    pattern_cc::bars_value = 4;
    selected = 0;
    u8* const seq_record = project_bytes + 0xd7c;
    notes::Container* seq_pattern =
        reinterpret_cast<notes::Container*>(seq_record + 0x457c);
    auto seq_has = [&](i32 start, u32 pitch, u32 length = 480) {
        bool used[notes::capacity];
        notes::valid(*seq_pattern, used);
        for (u32 i = 0; i < notes::capacity; ++i) {
            if (!used[i]) continue;
            const notes::Note& n = seq_pattern->slots[i].note;
            if (n.position >= start && n.position < start + 480 &&
                n.pitch == pitch && n.length == length)
                return true;
        }
        return false;
    };
    {
        notes::Container list = {};
        list.slots[0].note = notes::Note{0, 480, 60, 90, 0, 0};       // bar 1 step 1
        list.slots[1].note = notes::Note{480, 480, 64, 90, 0, 0};     // bar 1 step 2
        list.slots[2].note = notes::Note{7680 + 960, 480, 62, 90, 0, 0};  // bar 2 step 3
        list.slots[3].note = notes::Note{23040, 480, 67, 90, 0, 0};   // bar 4 step 1
        list.slots[0].previous = -1; list.slots[0].next = 1;
        list.slots[1].previous = 0;  list.slots[1].next = 2;
        list.slots[2].previous = 1;  list.slots[2].next = 3;
        list.slots[3].previous = 2;  list.slots[3].next = -1;
        for (u32 i = 4; i < notes::capacity; ++i) {
            list.slots[i].previous = -1;
            list.slots[i].next = i + 1 < notes::capacity ? static_cast<i16>(i + 1) : -1;
        }
        list.head = 0; list.tail = 3; list.free = 4; list.count = 4;
        std::memcpy(seq_record + 0x457c, &list, sizeof list);
    }
    require(sdk_pattern_notes_seq_page() == 0);
    tap_cc(pn::kPatternSeqCc);
    require(sdk_pattern_notes_seq_page() == 1);
    require(sdk_pattern_notes_seq_page_view() == 0);
    const u32 seq_base = 1u | opxy::pattern_notes::kLedSeqStep;
    require(sdk_pattern_notes_key_state(0, 7) == (seq_base | 2u));  // bar 1 step 1
    require(sdk_pattern_notes_key_state(1, 7) == (seq_base | 2u));  // bar 1 step 2
    require(sdk_pattern_notes_key_state(2, 7) == seq_base);         // bar 1 step 3
    require(sdk_pattern_notes_key_state(2, 5) == (seq_base | 2u)); // bar 2 step 3
    require(sdk_pattern_notes_key_state(0, 3) == seq_base);         // bar 3 step 1
    require(sdk_pattern_notes_key_state(0, 1) == (seq_base | 2u)); // bar 4 step 1
    pattern_cc::playing_bar_value = 1;
    pattern_cc::playing_step_value = 0;
    require((sdk_pattern_notes_key_state(0, 7) &
             opxy::pattern_notes::kLedSeqPlaying) != 0);
    require((sdk_pattern_notes_key_state(1, 7) &
             opxy::pattern_notes::kLedSeqPlaying) == 0);
    pattern_cc::playing_step_value = 0xffffffffu;
    // A bar beyond the pattern length is dark and inert.
    pattern_cc::bars_value = 2;
    require(sdk_pattern_notes_key_state(0, 3) == 0);  // bar 3
    require(sdk_pattern_notes_key_state(2, 5) == (seq_base | 2u));  // bar 2
    pattern_cc::bars_value = 4;
    // Down shows bars 5..8 (all dark with a 4-bar pattern); steps there are
    // inert. Up returns to bars 1..4.
    tap_cc(pn::kArrowDown);
    require(sdk_pattern_notes_seq_page_view() == 1);
    require(sdk_pattern_notes_key_state(0, 7) == 0);
    tap_cc(pn::kArrowUp);
    require(sdk_pattern_notes_seq_page_view() == 0);
    require(sdk_pattern_notes_key_state(0, 7) == (seq_base | 2u));
    // A short tap adds the last live note on the step; with no note played
    // yet the instrument default C4 (60) is used at velocity 100. Tapping a
    // step with notes turns the whole step off and remembers its notes;
    // tapping the empty step again restores them.
    require(pad(83) == 0);  // bar 1 step 3
    release_pad(83);
    require(seq_pattern->count == 5 && seq_has(960, 60));
    require(pad(83) == 0);
    release_pad(83);
    require(seq_pattern->count == 4 && !seq_has(960, 60));
    require(pad(83) == 0);
    release_pad(83);
    require(seq_pattern->count == 5 && seq_has(960, 60));
    require(pad(83) == 0);
    release_pad(83);
    require(seq_pattern->count == 4 && !seq_has(960, 60));
    // Holding a step shows the held pulse, writes stock's held-step word with
    // the step index (and the bar as the record edit page) so the XY
    // highlights its notes, and restores the word and page on release. A
    // later step pressed while a step is held extends the held step's notes
    // only after twice the long-press time; the note length span then shows
    // as kLedSeqLength (dim white).
    refresh_calls = 0;
    sdk_pattern_notes_settings_poll(100000);
    require(pad(81) == 0);  // hold bar 1 step 1
    require(sdk_pattern_notes_key_state(0, 7) == (seq_base | 2u | 4u));
    require(stock_held_step == 0);
    require((seq_record[0x14] & 7u) == 0);
    require(refresh_calls >= 1);
    sdk_pattern_notes_settings_poll(500000);  // 400 ms: normal long press only
    require(sdk_pattern_notes_key_state(0, 7) == (seq_base | 2u | 4u));
    require(pad(83) == 0);  // too early: no length change
    require(seq_has(0, 60, 480) && !seq_has(0, 60, 960));
    release_pad(83);
    sdk_pattern_notes_settings_poll(850000);  // 750 ms: double long press
    require((sdk_pattern_notes_key_state(0, 7) &
             opxy::pattern_notes::kLedSeqLength) != 0);
    require(pad(83) == 0);  // press bar 1 step 3 while step 1 is held
    require(seq_has(0, 60, 960));
    require(sdk_pattern_notes_key_state(1, 7) ==
            (seq_base | 2u | opxy::pattern_notes::kLedSeqLength));
    release_pad(83);
    release_pad(81);
    require(stock_held_step == 0xffffffffu);
    require(sdk_pattern_notes_key_state(0, 7) == (seq_base | 2u));
    require(seq_pattern->count == 4 && seq_has(0, 60, 960));
    // Holding a step in bar 2 switches the edit page to bar 2 and writes the
    // step within that bar (step 9 is index 8).
    require(pad(51) == 0);  // hold bar 2 step 9 (row_up 4 column 0)
    require(stock_held_step == 8);
    require((seq_record[0x14] & 7u) == 1);
    sdk_pattern_notes_settings_poll(1300000);  // past the normal long press
    release_pad(51);
    require(stock_held_step == 0xffffffffu);
    require((seq_record[0x14] & 7u) == 0);
    // Holding a step and pressing a live XY key (source 1 in stock's
    // sounding-note table) toggles that note on the held step after a short
    // poll wait; the table pitch also becomes the last-note memory.
    sdk_pattern_notes_settings_poll(1400000);
    require(pad(84) == 0);  // hold bar 1 step 4
    note_controller[0x2a08 + 0x0c] = 0;   // track 1
    note_controller[0x2a08 + 0x0d] = 65;  // F4 live
    note_controller[0x2a08 + 0x11] = 1;   // live source
    *reinterpret_cast<u32*>(note_controller + 0x3048) = 1;
    sdk_pattern_notes_settings_poll(1450000);
    require(!seq_has(1440, 65));
    sdk_pattern_notes_settings_poll(1500000);
    require(seq_has(1440, 65));
    require(sdk_pattern_notes_key_state(3, 7) == (seq_base | 2u | 4u));
    release_pad(84);
    require(seq_has(1440, 65));
    require(stock_held_step == 0xffffffffu);
    // Holding an XY key and pressing a step toggles that pitch: the second
    // press removes it, and a press with two held keys adds both back.
    require(pad(84) == 0);  // live pitch 65 is on step 4: remove it
    require(!seq_has(1440, 65));
    require(sdk_pattern_notes_key_state(3, 7) == (seq_base | 4u));
    release_pad(84);
    require(!seq_has(1440, 65));
    note_controller[0x2a08 + 32 + 0x0c] = 0;   // track 1, second live entry
    note_controller[0x2a08 + 32 + 0x0d] = 67;  // G4 live
    note_controller[0x2a08 + 32 + 0x11] = 1;   // live source
    *reinterpret_cast<u32*>(note_controller + 0x3048) = 2;
    sdk_pattern_notes_settings_poll(1550000);
    require(pad(84) == 0);  // add 65 and 67 together
    require(seq_has(1440, 65) && seq_has(1440, 67));
    release_pad(84);
    // Tapping the step off saves both notes and tapping again restores both.
    *reinterpret_cast<u32*>(note_controller + 0x3048) = 0;
    require(pad(84) == 0);
    release_pad(84);
    require(!seq_has(1440, 65) && !seq_has(1440, 67));
    require(pad(84) == 0);
    release_pad(84);
    require(seq_has(1440, 65) && seq_has(1440, 67));
    // Leave the step empty again for the Keys mode section below.
    require(pad(84) == 0);
    release_pad(84);
    require(!seq_has(1440, 65) && !seq_has(1440, 67));
    // A step with more than 16 notes (17 pitches here) turns off and restores
    // every note without truncation.
    {
        notes::Container big = {};
        for (u32 i = 0; i < 17u; ++i) {
            big.slots[i].note =
                notes::Note{1440, 480, static_cast<u8>(40u + i), 90, 0, 0};
            big.slots[i].previous = i ? static_cast<i16>(i - 1) : -1;
            big.slots[i].next = i + 1 < 17u ? static_cast<i16>(i + 1) : -1;
        }
        for (u32 i = 17u; i < notes::capacity; ++i) {
            big.slots[i].previous = -1;
            big.slots[i].next = i + 1 < notes::capacity ? static_cast<i16>(i + 1) : -1;
        }
        big.head = 0; big.tail = 16; big.free = 17; big.count = 17;
        std::memcpy(seq_pattern, &big, sizeof big);
    }
    require(pad(84) == 0);
    release_pad(84);
    require(seq_pattern->count == 0);
    require(pad(84) == 0);
    release_pad(84);
    require(seq_pattern->count == 17);
    for (u32 i = 0; i < 17u; ++i)
        require(seq_has(1440, 40u + i));
    // Live-record edge positions: a negative pickup note near pattern zero
    // lights the first step; a note in the last half of a step lights the next
    // step; a note at or past the pattern end lights the last step. Tapping
    // the first step removes and restores the pickup note at its position.
    {
        notes::Container edge = {};
        const i32 positions[3] = {-120, 780, 30700};
        for (u32 i = 0; i < 3; ++i) {
            edge.slots[i].note = notes::Note{positions[i], 480,
                static_cast<u8>(60u + i), 90, 0, 0};
            edge.slots[i].previous = i ? static_cast<i16>(i - 1) : -1;
            edge.slots[i].next = i + 1 < 3u ? static_cast<i16>(i + 1) : -1;
        }
        for (u32 i = 3; i < notes::capacity; ++i) {
            edge.slots[i].previous = -1;
            edge.slots[i].next = i + 1 < notes::capacity ? static_cast<i16>(i + 1) : -1;
        }
        edge.head = 0; edge.tail = 2; edge.free = 3; edge.count = 3;
        std::memcpy(seq_pattern, &edge, sizeof edge);
    }
    require(sdk_pattern_notes_key_state(0, 7) == (seq_base | 2u));  // pickup -> step 1
    require(sdk_pattern_notes_key_state(1, 7) == seq_base);         // step 2 empty
    require(sdk_pattern_notes_key_state(2, 7) == (seq_base | 2u));  // 780 -> step 3
    require(sdk_pattern_notes_key_state(7, 0) == (seq_base | 2u));  // 30700 -> last step
    require(pad(81) == 0);  // tap bar 1 step 1: remove pickup note
    release_pad(81);
    require(seq_pattern->count == 2);
    require(pad(81) == 0);  // tap again: restore it at -120
    release_pad(81);
    require(seq_pattern->count == 3);
    {
        bool used[notes::capacity];
        notes::valid(*seq_pattern, used);
        bool restored = false;
        for (u32 i = 0; i < notes::capacity; ++i)
            if (used[i] && seq_pattern->slots[i].note.position == -120 &&
                seq_pattern->slots[i].note.pitch == 60)
                restored = true;
        require(restored);
    }
    // In Keys mode the page edits the Keys track. A Launchpad key played
    // before opening the page is the remembered last note.
    reset_memory();
    pattern_cc::bars_value = 1;
    seq_pattern = reinterpret_cast<notes::Container*>(
        project_bytes + 0xd7c + 0x457c);
    {
        notes::Container empty = {};
        for (u32 i = 0; i < notes::capacity; ++i) {
            empty.slots[i].previous = -1;
            empty.slots[i].next = i + 1 < notes::capacity
                ? static_cast<i16>(i + 1) : -1;
        }
        empty.head = -1; empty.tail = -1; empty.free = 0; empty.count = 0;
        std::memcpy(seq_pattern, &empty, sizeof empty);
    }
    tap_cc(pn::kKeys);
    require(pad(11) == 0);  // Launchpad key C3, MIDI 48
    release_pad(11);
    tap_cc(pn::kPatternSeqCc);
    require(sdk_pattern_notes_seq_page() == 1);
    require(sdk_pattern_notes_key_state(0, 7) == seq_base);
    require(pad(85) == 0);  // tap bar 1 step 5 (row_up 7 column 4)
    require(stock_held_step == 4);
    release_pad(85);
    require(seq_has(1920, 48) && seq_pattern->count == 1);
    require(pad(85) == 0);
    release_pad(85);
    require(seq_pattern->count == 0);
    // The off step remembers its old note across the page close: another
    // tap restores it; a further tap turns it off again.
    require(pad(85) == 0);
    release_pad(85);
    require(seq_has(1920, 48) && seq_pattern->count == 1);
    require(pad(85) == 0);
    release_pad(85);
    require(seq_pattern->count == 0);
    // Holding the CC 69 pad is temporary: releasing after the long press time
    // closes the page without latching.
    tap_cc(pn::kPatternSeqCc);
    require(sdk_pattern_notes_seq_page() == 0);
    sdk_pattern_notes_settings_poll(2000000);
    cc(pn::kPatternSeqCc, 127);
    require(sdk_pattern_notes_seq_page() == 1);
    sdk_pattern_notes_settings_poll(2400000);
    cc(pn::kPatternSeqCc, 0);
    require(sdk_pattern_notes_seq_page() == 0);
    // An XY live note polled while the page is closed is still remembered:
    // play and release it, then open the page and tap a step.
    sdk_pattern_notes_settings_poll(3000000);
    note_controller[0x2a08 + 0x0c] = 0;   // track 1
    note_controller[0x2a08 + 0x0d] = 67;  // G4 live
    note_controller[0x2a08 + 0x11] = 1;   // live source
    *reinterpret_cast<u32*>(note_controller + 0x3048) = 1;
    sdk_pattern_notes_settings_poll(3050000);
    *reinterpret_cast<u32*>(note_controller + 0x3048) = 0;
    tap_cc(pn::kPatternSeqCc);
    require(sdk_pattern_notes_seq_page() == 1);
    require(pad(86) == 0);  // tap bar 1 step 6 (empty, no saved notes)
    release_pad(86);
    require(seq_has(2400, 67) && seq_pattern->count == 1);
    tap_cc(pn::kPatternSeqCc);
    require(sdk_pattern_notes_seq_page() == 0);

    // Keys track selector: Shift + Left opens it and the right column selects
    // a Keys track (Up/Down pick tracks 1..8 or 9..16) independently of the
    // XY selected track. Right arrow closes it. Selecting another XY active
    // track snaps Keys mode back to that track.
    reset_memory();
    selected = 0;
    tap_cc(pn::kKeys);
    cc(pn::kPatternShiftPadCc, 127);
    tap_cc(pn::kArrowLeft);
    cc(pn::kPatternShiftPadCc, 0);
    require(sdk_pattern_notes_right_mode() == pn::kRightModeTracks);
    require(sdk_pattern_notes_right_track_page() == 0);
    cc(pn::kPatternSeqCc, 127);  // index 2: track 3
    cc(pn::kPatternSeqCc, 0);
    require(sdk_pattern_notes_keys_track() == 2);
    require(sdk_pattern_notes_selected_track() == 0);
    require(sdk_pattern_notes_seq_page() == 0);  // alt mode owns the column
    tap_cc(pn::kArrowDown);
    require(sdk_pattern_notes_right_track_page() == 1);
    cc(pn::kPatternMuteCc, 127);  // index 3 on page 1: track 12 (index 11)
    cc(pn::kPatternMuteCc, 0);
    require(sdk_pattern_notes_keys_track() == 11);
    sdk_pattern_notes_settings_poll(0);
    require(sdk_pattern_notes_keys_track() == 11);  // XY track unchanged
    tap_cc(pn::kArrowUp);
    require(sdk_pattern_notes_right_track_page() == 0);
    cc(pn::kPatternMixerCc, 127);  // index 6: track 7 (index 6)
    cc(pn::kPatternMixerCc, 0);
    require(sdk_pattern_notes_keys_track() == 6);
    // The XY actively selecting another track snaps Keys mode back and closes
    // the track selector; after that Keys mode follows the XY track again.
    selected = 3;
    sdk_pattern_notes_settings_poll(0);
    require(sdk_pattern_notes_keys_track() == 3);
    require(sdk_pattern_notes_right_mode() == pn::kRightModePrimary);
    selected = 4;
    sdk_pattern_notes_settings_poll(0);
    require(sdk_pattern_notes_keys_track() == 4);
    // Right arrow also closes the track selector without changing the track.
    cc(pn::kPatternShiftPadCc, 127);
    tap_cc(pn::kArrowLeft);
    cc(pn::kPatternShiftPadCc, 0);
    require(sdk_pattern_notes_right_mode() == pn::kRightModeTracks);
    tap_cc(pn::kArrowRight);
    require(sdk_pattern_notes_right_mode() == pn::kRightModePrimary);
    require(sdk_pattern_notes_keys_track() == 4);

    // Session row launcher: in Pattern view Shift + Left turns the right
    // column into row launchers. Each pad launches that grid row's pattern on
    // all eight tracks of the current bank and pattern page (tracks without
    // that pattern are skipped). Up/Down change the pattern page, Right
    // closes the row launcher and leaves the track bank unchanged.
    reset_memory();
    pattern_cc::pattern_count_value = 16;
    pattern_cc::launches = 0;
    cc(pn::kPatternShiftPadCc, 127);
    tap_cc(pn::kArrowLeft);
    cc(pn::kPatternShiftPadCc, 0);
    require(sdk_pattern_notes_right_mode() == pn::kRightModeRows);
    require(sdk_pattern_notes_seq_page() == 0);
    cc(pn::kPatternPerformanceCc, 127);  // row 1: pattern 1 on tracks 1..8
    cc(pn::kPatternPerformanceCc, 0);
    require(pattern_cc::launches == 8 && pattern_cc::last_launch_value == 1);
    require(pattern_cc::last_launch_number ==
            pattern_cc::kFirstCc + 7);
    pattern_cc::launches = 0;
    cc(pn::kPatternSeqCc, 127);  // row 3: pattern 3 on tracks 1..8
    cc(pn::kPatternSeqCc, 0);
    require(pattern_cc::launches == 8 && pattern_cc::last_launch_value == 3);
    require(sdk_pattern_notes_seq_page() == 0);
    tap_cc(pn::kArrowDown);  // page 2 (patterns 9..16)
    pattern_cc::launches = 0;
    cc(pn::kPatternPerformanceCc, 127);  // row 1 on page 2: pattern 9
    cc(pn::kPatternPerformanceCc, 0);
    require(pattern_cc::launches == 8 && pattern_cc::last_launch_value == 9);
    tap_cc(pn::kArrowUp);
    pattern_cc::pattern_count_value = 2;
    pattern_cc::launches = 0;
    cc(pn::kPatternMuteCc, 127);  // row 4: no track has pattern 4
    cc(pn::kPatternMuteCc, 0);
    require(pattern_cc::launches == 0);
    pattern_cc::pattern_count_value = 16;
    tap_cc(pn::kArrowRight);
    require(sdk_pattern_notes_right_mode() == pn::kRightModePrimary);
    require(pn::track_bank() == 0);  // Right closed the mode only
    require(sdk_pattern_notes_seq_page() == 0);
    // The column is back to its primary function: CC 69 opens the 64-step page.
    tap_cc(pn::kPatternSeqCc);
    require(sdk_pattern_notes_seq_page() == 1);
    tap_cc(pn::kPatternSeqCc);
    require(sdk_pattern_notes_seq_page() == 0);

    // Filter snapshot 2x4 group: slots 4..6 sit on row_up 6 columns 4..6, and
    // the light blue-green filter modulator sits at row_up 6 column 7.
    reset_memory();
    tap_cc(pn::kKeys);            // Bars
    tap_cc(pn::kArrowRight);      // Arp
    tap_cc(pn::kArrowRight);      // SNAPSHOT
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerSnapshot);
    filter_ons[0] = 1;
    filter_types[0] = 16;
    for (u32 i = 0; i < 4; ++i)
        live_word[0][pn::kFilterFirstParam + i] = 0x10000000 + static_cast<i32>(i);
    snapshot_store(75);  // row_up 6 column 4: filter slot 4
    require((sdk_pattern_notes_key_state(4, 6) &
             (1u | pn::kLedSnapshotPad | stored_role)) ==
            (1u | pn::kLedSnapshotPad | stored_role));
    filter_ons[0] = 1;
    filter_types[0] = 17;
    for (u32 i = 0; i < 4; ++i)
        live_word[0][pn::kFilterFirstParam + i] = 0x12000000 + static_cast<i32>(i);
    snapshot_store(77);  // row_up 6 column 6: filter slot 6
    require((sdk_pattern_notes_key_state(6, 6) &
             (1u | pn::kLedSnapshotPad | stored_role)) ==
            (1u | pn::kLedSnapshotPad | stored_role));
    filter_ons[0] = 0;
    filter_types[0] = 10;
    filter_type_sets = filter_on_sets = 0;
    snapshot_recall(75);
    require(filter_ons[0] == 1 && filter_types[0] == 16 &&
            live_word[0][pn::kFilterFirstParam] == 0x10000000);
    snapshot_recall(77);
    require(filter_ons[0] == 1 && filter_types[0] == 17 &&
            live_word[0][pn::kFilterFirstParam] == 0x12000000);

    // Modulator transition: hold the filter modulator (note 78) and press a
    // stored target. Parameters ramp from the live settings to the target over
    // the remaining time of the playing pattern; the target's discrete filter
    // type/on apply at the end and the target pulses red until it becomes the
    // active green snapshot.
    filter_ons[0] = 1;
    filter_types[0] = 16;
    for (u32 i = 0; i < 4; ++i)
        live_word[0][pn::kFilterFirstParam + i] = 0x20000000 + static_cast<i32>(i) * 0x1000;
    snapshot_store(85);  // filter slot 0
    filter_ons[0] = 0;
    filter_types[0] = 9;
    for (u32 i = 0; i < 4; ++i)
        live_word[0][pn::kFilterFirstParam + i] = 0x20000005 + static_cast<i32>(i) * 0x1000;
    snapshot_store(86);  // filter slot 1
    pattern_cc::remaining_ticks_value = 384;  // with 1200 BPM: 100 ms
    project_bpm_value = 1200;
    filter_type_sets = filter_on_sets = filter_publish_calls = 0;
    sdk_pattern_notes_settings_poll(6000000);
    require(press_pad_raw(78) == 0);  // hold filter modulator
    require(sdk_pattern_notes_key_state(7, 6) ==
            (1u | pn::kLedSnapshotTransition | 4u));
    pattern_cc::remaining_ticks_track = 0xffffffffu;
    pad(85);  // target slot 0
    release_pad_note_on(85);
    require(pattern_cc::remaining_ticks_track == 0);  // active track timing
    require(live_word[0][pn::kFilterFirstParam] == 0x20000005);
    require(filter_types[0] == 9 && filter_ons[0] == 0);
    require((sdk_pattern_notes_key_state(4, 7) &
             (pn::kLedSnapshotMorphA | pn::kLedSnapshotMorphB)) ==
            pn::kLedSnapshotMorphB);
    release_pad_note_on(78);
    sdk_pattern_notes_settings_poll(6020000);  // 20 ms: step 1 of 5
    require(live_word[0][pn::kFilterFirstParam] == 0x20000004);
    sdk_pattern_notes_settings_poll(6060000);  // 60 ms: step 3 of 5
    require(live_word[0][pn::kFilterFirstParam] == 0x20000002);
    require(live_word[0][pn::kFilterFirstParam + 1] == 0x20001002);
    require(filter_types[0] == 9 && filter_ons[0] == 0);
    sdk_pattern_notes_settings_poll(6080000);  // 80 ms: step 4 of 5
    require(live_word[0][pn::kFilterFirstParam] == 0x20000001);
    sdk_pattern_notes_settings_poll(6100000);  // 100 ms: recall target
    require(live_word[0][pn::kFilterFirstParam] == 0x20000000);
    require(live_word[0][pn::kFilterFirstParam + 1] == 0x20001000);
    require(filter_types[0] == 16 && filter_ons[0] == 1);
    require(sdk_pattern_notes_key_state(7, 6) ==
            (1u | pn::kLedSnapshotTransition));
    require((sdk_pattern_notes_key_state(4, 7) &
             (pn::kLedSnapshotMorphA | pn::kLedSnapshotMorphB)) ==
            pn::kLedSnapshotMorphA);
    // With no remaining time (stopped) modulation jumps straight to the target.
    pattern_cc::remaining_ticks_value = 0;
    live_word[0][pn::kFilterFirstParam] = 0x30000000;
    filter_ons[0] = 0;
    filter_types[0] = 9;
    require(press_pad_raw(78) == 0);
    pad(85);
    release_pad_note_on(85);
    require(live_word[0][pn::kFilterFirstParam] == 0x20000000);
    require(filter_types[0] == 16 && filter_ons[0] == 1);
    require((sdk_pattern_notes_key_state(4, 7) &
             (pn::kLedSnapshotMorphA | pn::kLedSnapshotMorphB)) ==
            pn::kLedSnapshotMorphA);
    release_pad_note_on(78);

    // Launchpad Pro MK3: physical buttons translate to the Mini logical CCs,
    // unused Pro controls are consumed, Track Select works in mute view and
    // Keys mode, and live pad velocity drives Keys notes and tape keys while
    // the column 8 Velocity view selects a fixed level.
    require(pn::pro_logical_cc(pn::kProMuteCc, pn::kModePatterns, false) ==
            pn::kPatternMuteCc);
    require(pn::pro_logical_cc(pn::kProPatternCc, pn::kModePatterns, false) ==
            pn::kPatternPerformanceCc);
    require(pn::pro_logical_cc(pn::kProCustomCc, pn::kModePatterns, false) ==
            pn::kPatternPerformanceCc);
    require(pn::pro_logical_cc(pn::kProSetupCc, pn::kModePatterns, false) ==
            pn::kUser);
    require(pn::pro_logical_cc(pn::kProSendsCc, pn::kModePatterns, false) ==
            pn::kPatternSend1Cc);
    require(pn::pro_logical_cc(pn::kProDeviceCc, pn::kModePatterns, false) ==
            pn::kPatternSend2Cc);
    require(pn::pro_logical_cc(pn::kProSend1Cc, pn::kModePatterns, false) ==
            pn::kProCcInert);
    require(pn::pro_logical_cc(pn::kProSend2Cc, pn::kModePatterns, false) ==
            pn::kProCcInert);
    require(pn::pro_logical_cc(pn::kProMixerCc, pn::kModePatterns, false) ==
            pn::kProCcInert);
    require(pn::pro_logical_cc(pn::kProStepsCc, pn::kModePatterns, false) ==
            pn::kPatternSeqCc);
    require(pn::pro_logical_cc(pn::kProStepsCc, pn::kModeScenes, false) ==
            pn::kProCcInert);
    require(pn::pro_logical_cc(pn::kProVelocityCc, pn::kModeScenes, false) ==
            pn::kSceneLabelCc);
    require(pn::pro_logical_cc(pn::kProVelocityCc, pn::kModeKeys, false) ==
            pn::kProVelocityViewLogical);
    require(pn::pro_logical_cc(pn::kProVelocityCc, pn::kModePatterns, false) ==
            pn::kProCcInert);
    require(pn::pro_logical_cc(pn::kProLeftCc, pn::kModePatterns, false) ==
            pn::kArrowLeft);
    require(pn::pro_logical_cc(pn::kProUpCc, pn::kModePatterns, false) ==
            pn::kArrowUp);
    require(pn::pro_logical_cc(pn::kProShiftCc, pn::kModePatterns, false) ==
            pn::kPatternShiftPadCc);
    require(pn::pro_logical_cc(pn::kProViewCc, pn::kModePatterns, true) ==
            pn::kProViewCc);
    require(pn::pro_button_cc(1) && pn::pro_button_cc(8) &&
            pn::pro_button_cc(10) && pn::pro_button_cc(19) &&
            pn::pro_button_cc(89) && pn::pro_button_cc(90) &&
            pn::pro_button_cc(99) && pn::pro_button_cc(101) &&
            pn::pro_button_cc(108));
    require(!pn::pro_button_cc(0) && !pn::pro_button_cc(9) &&
            !pn::pro_button_cc(100) && !pn::pro_button_cc(109) &&
            !pn::pro_button_cc(120));

    reset_memory();
    sdk_pattern_notes_set_launchpad_pro(1);
    tap_cc(pn::kProProjectsCc);  // Projects -> Scene
    require(sdk_pattern_notes_mode() == pn::kModeScenes);
    tap_cc(pn::kProKeysCc);      // Note -> Keys
    require(sdk_pattern_notes_mode() == pn::kModeKeys);
    tap_cc(pn::kProCustomCc);    // Custom -> Performance
    require(sdk_pattern_notes_mode() == pn::kModePerformance);
    tap_cc(pn::kProSetupCc);     // Setup -> User settings
    require(sdk_pattern_notes_mode() == pn::kModeSettings);
    tap_cc(pn::kProSessionCc);   // Session -> Pattern view
    require(sdk_pattern_notes_mode() == pn::kModePatterns);
    // Unused Pro buttons are consumed and never reach stock's CC handler.
    passed_cc = 0;
    tap_cc(pn::kProChordCc);
    tap_cc(pn::kProLogo);
    tap_cc(30);
    tap_cc(5);
    tap_cc(pn::kProPrintCc);
    require(passed_cc == 0 && sdk_pattern_notes_mode() == pn::kModePatterns);
    // Pro Play (CC 20) toggles transport through stock key 51; Record (CC 10)
    // holds stock key 50 while pressed. Both are consumed and sent in
    // settings_poll.
    pro_key_count = 0;
    cc(pn::kProPlayCc, 127);
    cc(pn::kProPlayCc, 0);
    sdk_pattern_notes_settings_poll(1000);
    require(pro_key_count == 2 &&
            pro_key_keys[0] == 51 && pro_key_values[0] == 100 &&
            pro_key_keys[1] == 51 && pro_key_values[1] == 0);
    pro_key_count = 0;
    cc(pn::kProRecordCc, 127);
    sdk_pattern_notes_settings_poll(2000);
    cc(pn::kProRecordCc, 0);
    sdk_pattern_notes_settings_poll(3000);
    require(pro_key_count == 2 &&
            pro_key_keys[0] == 50 && pro_key_values[0] == 100 &&
            pro_key_keys[1] == 50 && pro_key_values[1] == 0);
    require(passed_cc == 0);
    // Pro right column: View, Steps and Sequencer open their views.
    tap_cc(pn::kProViewCc);
    require(sdk_pattern_notes_pattern_bar_view() != 0);
    tap_cc(pn::kProViewCc);
    require(sdk_pattern_notes_pattern_bar_view() == 0);
    tap_cc(pn::kProStepsCc);
    require(sdk_pattern_notes_seq_page() == 1);
    tap_cc(pn::kProStepsCc);
    require(sdk_pattern_notes_seq_page() == 0);
    tap_cc(pn::kProSequencerCc);
    require(sdk_pattern_notes_seq_page() == 1);
    tap_cc(pn::kProSequencerCc);
    require(sdk_pattern_notes_seq_page() == 0);
    // Pro Mute (CC 2) opens mute view; Track Select toggles mutes in the
    // current bank, while CC 108 stays consumed in Pattern view.
    tap_cc(pn::kProMuteCc);
    require(sdk_pattern_notes_pattern_mute_view() != 0);
    mute_sets = 0;
    cc(pn::kProTrackSelectFirstCc, 127);
    cc(pn::kProTrackSelectFirstCc, 0);
    require(mute_sets == 1 && last_mute_track == 0 &&
            last_mute_flags == pn::kMuteFlag);
    passed_cc = 0;
    cc(pn::kProTrackSelectLastCc, 127);
    cc(pn::kProTrackSelectLastCc, 0);
    require(mute_sets == 2 && last_mute_track == 7 && passed_cc == 0);
    tap_cc(pn::kProRightCc);  // bank 1 (tracks 9..16)
    require(pn::track_bank() == 1);
    cc(pn::kProTrackSelectFirstCc, 127);
    cc(pn::kProTrackSelectFirstCc, 0);
    require(mute_sets == 3 && last_mute_track == 8);
    // On the Pro the grid bottom row is not replaced by mute pads; Track
    // Select is the mute row and a grid pad stays a pattern pad in mute view.
    mute_sets = 0;
    passed_cc = 0;
    pad(11);  // column 0, bottom grid row: pattern pad, not a mute
    release_pad(11);
    require(mute_sets == 0 && passed_cc == 0);
    tap_cc(pn::kProMuteCc);
    require(sdk_pattern_notes_pattern_mute_view() == 0);
    // Pro Sends (CC 6) is Send 1 and Device/Tempo (CC 7) is Send 2; each
    // toggles its own Pattern fader page. The right-column Send 1, Send 2 and
    // Mixer pads (CC 49/39/29) are inert and never open a fader.
    reset_memory();
    sdk_pattern_notes_set_launchpad_pro(1);
    tap_cc(pn::kProSendsCc);
    require(sdk_pattern_notes_send_mode() == opxy::pattern_notes::kSendModeFx1);
    tap_cc(pn::kProSendsCc);
    require(sdk_pattern_notes_send_mode() == opxy::pattern_notes::kSendModeOff);
    tap_cc(pn::kProDeviceCc);
    require(sdk_pattern_notes_send_mode() == opxy::pattern_notes::kSendModeFx2);
    tap_cc(pn::kProDeviceCc);
    require(sdk_pattern_notes_send_mode() == opxy::pattern_notes::kSendModeOff);
    passed_cc = 0;
    tap_cc(pn::kProSend1Cc);
    tap_cc(pn::kProSend2Cc);
    tap_cc(pn::kProMixerCc);
    require(sdk_pattern_notes_send_mode() == opxy::pattern_notes::kSendModeOff &&
            passed_cc == 0);
    tap_cc(pn::kProVolumeCc);
    require(sdk_pattern_notes_send_mode() == opxy::pattern_notes::kSendModeVolume);
    tap_cc(pn::kProVolumeCc);
    require(sdk_pattern_notes_send_mode() == opxy::pattern_notes::kSendModeOff);

    // Pro Keys mode: Vel toggles the fixed column 8 velocity view; without it
    // instrument notes use live pad velocity. Volume/Sends select the column 8
    // fader views, and Track Select picks Keys tracks (Shift: 9..16).
    reset_memory();
    sdk_pattern_notes_set_launchpad_pro(1);
    tap_cc(pn::kProKeysCc);
    require(sdk_pattern_notes_mode() == pn::kModeKeys);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Blank);
    tap_cc(pn::kProVelocityCc);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Velocity);
    pad(48);  // column 7, row_up 3: fixed velocity row 3 = 64
    require(sdk_pattern_notes_keys_column8_fader() == 3);
    require(pad_velocity(11, 40) == 0 && last_on_velocity == 64);
    release_pad(11);
    tap_cc(pn::kProVelocityCc);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Blank);
    require(pad_velocity(11, 40) == 0 && last_on_velocity == 40);
    release_pad(11);
    tap_cc(pn::kProVolumeCc);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Volume);
    tap_cc(pn::kProSendsCc);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Send1);
    tap_cc(pn::kProSendsCc);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Blank);
    tap_cc(pn::kProDeviceCc);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Send2);
    tap_cc(pn::kProDeviceCc);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Blank);
    cc(103, 127);
    cc(103, 0);
    require(sdk_pattern_notes_keys_track() == 2);
    require(sdk_pattern_notes_selected_track() == 0);
    pattern_cc::launches = 0;
    cc(pn::kProShiftCc, 127);
    cc(pn::kProTrackSelectLastCc, 127);
    cc(pn::kProTrackSelectLastCc, 0);
    cc(pn::kProShiftCc, 0);
    require(sdk_pattern_notes_keys_track() == 15 && pattern_cc::launches == 0);
    cc(pn::kProShiftCc, 127);
    tap_cc(pn::kProLeftCc);
    cc(pn::kProShiftCc, 0);
    require(sdk_pattern_notes_right_mode() == pn::kRightModeTracks);
    require(sdk_pattern_notes_right_track_page() == 1);
    cc(pn::kProPatternCc, 127);  // index 0 on page 1: track 9 (index 8)
    cc(pn::kProPatternCc, 0);
    require(sdk_pattern_notes_keys_track() == 8);
    cc(pn::kProPrintCc, 127);    // print pad is the 8th selector, not Shift
    cc(pn::kProPrintCc, 0);
    require(sdk_pattern_notes_keys_track() == 15);
    tap_cc(pn::kProRightCc);
    require(sdk_pattern_notes_right_mode() == pn::kRightModePrimary);

    // Pro drum page: hits use the selected absolute five-pad velocity level
    // (default 96) rather than live pad velocity.
    reset_memory();
    sdk_pattern_notes_set_launchpad_pro(1);
    {
        notes::Container list = {};
        list.slots[0].note = notes::Note{0, 480, 53, 100, 0, 0};
        list.slots[0].previous = -1;
        list.slots[0].next = -1;
        for (u32 i = 1; i < notes::capacity; ++i) {
            list.slots[i].previous = -1;
            list.slots[i].next = i + 1 < notes::capacity ? static_cast<i16>(i + 1) : -1;
        }
        list.head = 0;
        list.tail = 0;
        list.free = 1;
        list.count = 1;
        std::memcpy(project_bytes + 0xd7c + 0x457c, &list, sizeof list);
    }
    engine_id = 3;
    tap_cc(pn::kProKeysCc);
    require(pad_velocity(11, 77) == 0 && last_on_velocity == 96);
    release_pad(11);
    pad(57);  // top velocity pad: 127
    require(pad_velocity(11, 77) == 0 && last_on_velocity == 127);
    release_pad(11);
    pad(17);  // bottom velocity pad: 1
    require(pad_velocity(11, 100) == 0 && last_on_velocity == 1);
    release_pad(11);
    pad(47);  // default velocity pad: 96
    require(pad_velocity(11, 55) == 0 && last_on_velocity == 96);
    release_pad(11);
    // Pro drum page with the column 8 Velocity view open: the same row-to-
    // level mapping selects the absolute hit level.
    tap_cc(pn::kProVelocityCc);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Velocity);
    pad(68);  // column 7, row_up 5: fixed velocity row 5 = 96
    require(sdk_pattern_notes_keys_column8_fader() == 5);
    require(pad_velocity(11, 77) == 0 && last_on_velocity == 96);
    release_pad(11);
    pad(88);  // top row: 127
    require(pad_velocity(11, 77) == 0 && last_on_velocity == 127);
    release_pad(11);
    pad(18);  // bottom row: 1
    require(pad_velocity(11, 100) == 0 && last_on_velocity == 1);
    release_pad(11);
    tap_cc(pn::kProVelocityCc);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Blank);

    // Pro Performance tape keys play with live velocity.
    reset_memory();
    sdk_pattern_notes_set_launchpad_pro(1);
    tap_cc(pn::kProPatternCc);
    require(sdk_pattern_notes_mode() == pn::kModePerformance);
    require(pad_velocity(41, 88) == pn::kTapeTrack && last_on_velocity == 88);
    release_pad(41);

    // Mini MK3 keeps fixed-velocity Keys notes after the profile resets.
    reset_memory();
    tap_cc(pn::kKeys);
    require(pad_velocity(11, 40) == 0 && last_on_velocity == 127);
    release_pad(11);

    // Holding a fader button longer than the long-press time and releasing
    // hides the temporary fader page instead of latching it; a short tap
    // still latches. This works in Pattern view and Keys mode.
    reset_memory();
    sdk_pattern_notes_set_launchpad_pro(1);
    sdk_pattern_notes_settings_poll(2000000);
    cc(pn::kProSendsCc, 127);
    require(sdk_pattern_notes_send_mode() == opxy::pattern_notes::kSendModeFx1);
    sdk_pattern_notes_settings_poll(2400000);  // 400 ms hold
    cc(pn::kProSendsCc, 0);
    require(sdk_pattern_notes_send_mode() == opxy::pattern_notes::kSendModeOff);
    tap_cc(pn::kProSendsCc);
    require(sdk_pattern_notes_send_mode() == opxy::pattern_notes::kSendModeFx1);
    tap_cc(pn::kProSendsCc);
    require(sdk_pattern_notes_send_mode() == opxy::pattern_notes::kSendModeOff);
    tap_cc(pn::kProKeysCc);
    require(sdk_pattern_notes_mode() == pn::kModeKeys);
    sdk_pattern_notes_settings_poll(3000000);
    cc(pn::kProDeviceCc, 127);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Send2);
    sdk_pattern_notes_settings_poll(3400000);  // 400 ms hold
    cc(pn::kProDeviceCc, 0);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Blank);
    tap_cc(pn::kProDeviceCc);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Send2);
    tap_cc(pn::kProDeviceCc);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Blank);

    // With Launch XY off, Pro Setup (CC 1) still maps to User settings so the
    // settings page can turn Launch XY back on; other Pro buttons stay inert.
    reset_memory();
    sdk_pattern_notes_set_launchpad_pro(1);
    pattern_cc::set_enabled(false);
    sdk_pattern_notes_set_mode(pn::kModePatterns);
    passed_cc = 0;
    tap_cc(pn::kProSetupCc);
    require(sdk_pattern_notes_mode() == pn::kModeSettings && passed_cc == 0);
    tap_cc(pn::kProCustomCc);
    require(sdk_pattern_notes_mode() == pn::kModeSettings && passed_cc == 0);
    pattern_cc::set_enabled(true);
    reset_memory();

    // Tracks 9..16 custom Keys pages.
    reset_memory();
    engine_id = 0;
    selected = 0;
    tap_cc(pn::kKeys);
    // A second Shift + Left while the track selector is open toggles to the
    // tracks 9..16 page.
    cc(pn::kPatternShiftPadCc, 127);
    tap_cc(pn::kArrowLeft);
    tap_cc(pn::kArrowLeft);
    cc(pn::kPatternShiftPadCc, 0);
    require(sdk_pattern_notes_right_mode() == pn::kRightModeTracks);
    require(sdk_pattern_notes_right_track_page() == 1);
    cc(pn::kPatternSeqCc, 127);  // index 2 on page 1: track 11 (index 10)
    cc(pn::kPatternSeqCc, 0);
    require(sdk_pattern_notes_keys_track() == 10);
    tap_cc(pn::kArrowRight);
    require(sdk_pattern_notes_right_mode() == pn::kRightModePrimary);
    // Track 9: F keyboard, Brain enable row and BAR controls.
    selected = 8;
    sdk_pattern_notes_settings_poll(0);
    require(sdk_pattern_notes_keys_track() == 8);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerBars);
    require(sdk_pattern_notes_key_state(0, 0) ==
            (1u | opxy::pattern_notes::kLedWhiteKey));
    require(sdk_pattern_notes_key_state(1, 1) ==
            (1u | opxy::pattern_notes::kLedBlackKey));
    require(sdk_pattern_notes_key_state(0, 1) == 0);
    require(sdk_pattern_notes_brain_start(0, 60, nullptr) == 61);
    require(sdk_pattern_notes_brain_start(1, 60, nullptr) == 61);
    pad(51);  // row_up 4 column 0: Brain track 1 off
    release_pad(51);
    require(sdk_pattern_notes_key_state(0, 4) ==
            (1u | opxy::pattern_notes::kLedBrainTrack));
    require(sdk_pattern_notes_brain_start(0, 60, nullptr) == 60);
    require(sdk_pattern_notes_brain_start(1, 60, nullptr) == 61);
    pad(51);
    release_pad(51);
    require(sdk_pattern_notes_key_state(0, 4) ==
            (1u | opxy::pattern_notes::kLedBrainTrack | 2u));
    require(sdk_pattern_notes_brain_start(0, 60, nullptr) == 61);
    require(pad(11) == 8 && last_on_note == 53);  // F3
    release_pad(11);
    require(pad(22) == 8 && last_on_note == 54);  // F#3
    release_pad(22);
    // Track 9 keyboard purple pads are columns 2-4, 6 and 7: C# moved from
    // column 5 to column 6 (zero-based 5), so column 5 (zero-based 4) is dark.
    require(sdk_pattern_notes_key_state(4, 1) == 0);
    require(sdk_pattern_notes_key_state(5, 1) ==
            (1u | opxy::pattern_notes::kLedBlackKey));
    require(pad(26) == 8 && last_on_note == 61);  // C#3 at column 6
    release_pad(26);
    require(sdk_pattern_notes_key_state(6, 1) ==
            (1u | opxy::pattern_notes::kLedBlackKey));  // D#
    // Track 9 top row cells are the BAR submenu, not blank controls.
    require((sdk_pattern_notes_key_state(4, 6)&
             opxy::pattern_notes::kLedDouble) != 0);
    require((sdk_pattern_notes_key_state(0, 7)&
             opxy::pattern_notes::kLedPatternBar) != 0);
    // Track 10: bottom three rows copy the Performance punch-in grid.
    selected = 9;
    sdk_pattern_notes_settings_poll(0);
    require(sdk_pattern_notes_keys_track() == 9);
    require(sdk_pattern_notes_key_state(0, 0) ==
            (1u | 16u | opxy::pattern_notes::kLedPerformancePercussion));
    require(sdk_pattern_notes_key_state(0, 3) == 0);
    require(pad(11) == pn::kPunchInTrack && last_on_note == 61);
    release_pad(11);
    // Track 11 uses the regular Keys page in Keys mode (the default).
    selected = 10;
    sdk_pattern_notes_settings_poll(0);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerBars);
    require(sdk_pattern_notes_key_state(0, 0) == 3u);
    require(sdk_pattern_notes_key_state(5, 6) ==
            (1u | opxy::pattern_notes::kLedClear));
    require(pad(11) == 10 && last_on_note == 48 && last_on_velocity == 127);
    release_pad(11);
    // In Drums mode track 11 shows the drum page instead (no Regular grid).
    pattern_cc::set_track11_mode(opxy::platform::pattern_cc::kTrack11ModeDrums);
    require(sdk_pattern_notes_key_state(0, 0) != 3u);
    require(sdk_pattern_notes_key_state(5, 6) ==
            (1u | opxy::pattern_notes::kLedClear));  // drum page still has controls
    pattern_cc::set_track11_mode(opxy::platform::pattern_cc::kTrack11ModeKeys);
    // Track 12 is blank.
    selected = 11;
    sdk_pattern_notes_settings_poll(0);
    require(sdk_pattern_notes_key_state(0, 0) == 0 &&
            sdk_pattern_notes_key_state(3, 4) == 0);
    // Track 13 uses the regular Keys page: 6x6 note grid, top-corner pages
    // and pitch bend.
    selected = 12;
    sdk_pattern_notes_settings_poll(0);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerBars);
    require(sdk_pattern_notes_key_state(0, 0) == 3u);
    require(sdk_pattern_notes_key_state(5, 5) == 1u);
    require(sdk_pattern_notes_key_state(5, 6) ==
            (1u | opxy::pattern_notes::kLedClear));
    require(pad(11) == 12 && last_on_note == 48 && last_on_velocity == 127);
    release_pad(11);
    tap_cc(pn::kArrowRight);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerArp);
    // Track 14: top 2 rows BAR/SNAPSHOT menu, rows 3..5 three-step tape mix
    // faders (100/50/0%, 0% red), bottom three rows tape keys.
    selected = 13;
    sdk_pattern_notes_settings_poll(0);
    require(sdk_pattern_notes_keys_track() == 13);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerBars);
    require((sdk_pattern_notes_key_state(4, 6) &
             opxy::pattern_notes::kLedDouble) != 0);
    require(sdk_pattern_notes_key_state(0, 0) ==
            (1u | opxy::pattern_notes::kLedPerformanceTape));
    require(pad(11) == pn::kTapeTrack && last_on_note == 53);
    release_pad(11);
    require(pad(38) == pn::kTapeTrack && last_on_note == 76);
    release_pad(38);
    for (u32 track = 0; track < 8; ++track)
        live_word[track][pn::kTapeMixParam] = 0;
    require(sdk_pattern_notes_key_state(0, 3) ==
            (1u | pn::kLedTapeMix | 4u | 8u));  // 0% red marker
    require(sdk_pattern_notes_key_state(0, 4) ==
            (1u | pn::kLedTapeMix));
    require(sdk_pattern_notes_key_state(0, 5) ==
            (1u | pn::kLedTapeMix));
    pad(51);  // row_up 4 column 0: 50% = 0x40000000
    release_pad(51);
    require(stored_word[0][pn::kTapeMixParam] == 0x40000000);
    require(sdk_pattern_notes_key_state(0, 3) ==
            (1u | pn::kLedTapeMix | 2u));
    require(sdk_pattern_notes_key_state(0, 4) ==
            (1u | pn::kLedTapeMix | 4u));
    require(sdk_pattern_notes_key_state(0, 5) ==
            (1u | pn::kLedTapeMix));
    pad(61);  // row_up 5 column 0: 100% = 0x7fffffff
    release_pad(61);
    require(stored_word[0][pn::kTapeMixParam] == 0x7fffffff);
    pad(68);  // row_up 5 column 7: track 8 100%
    release_pad(68);
    require(stored_word[7][pn::kTapeMixParam] == 0x7fffffff);
    // SNAPSHOT page: right group maps to the tape mix level bank (bank 2).
    tap_cc(pn::kArrowRight);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerSnapshot);
    require(sdk_pattern_notes_key_state(3, 6) ==
            (1u | pn::kLedSnapshotTransition | 8u));
    require(sdk_pattern_notes_key_state(7, 6) ==
            (1u | pn::kLedSnapshotTransition | opxy::pattern_notes::kLedSnapshotLevel));
    require(sdk_pattern_notes_key_state(4, 7) ==
            (1u | pn::kLedSnapshotPad |
             (pn::kSnapshotRoleEmpty << pn::kSnapshotRoleShift) |
             opxy::pattern_notes::kLedSnapshotLevel));  // empty tape snapshot
    // Tracks 15 and 16: top menu, bottom six rows are FX I / FX II send
    // faders for tracks 1..8 (Up/Down selects tracks 9..16).
    selected = 14;
    sdk_pattern_notes_settings_poll(0);
    tap_cc(pn::kArrowLeft);  // SNAPSHOT -> BAR
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerBars);
    require((sdk_pattern_notes_key_state(4, 6) &
             opxy::pattern_notes::kLedDouble) != 0);
    for (u32 track = 0; track < 16; ++track) {
        live_word[track][pn::kPatternSend1Param] = 0;
        live_word[track][pn::kPatternSend2Param] = 0;
    }
    require(sdk_pattern_notes_key_state(0, 0) ==
            (1u | pn::kLedTapeMix | 4u | 8u));
    pad(61);  // row_up 5 column 0: FX I send 100%
    release_pad(61);
    require(stored_word[0][pn::kPatternSend1Param] == 0x7fffffff);
    pad(41);  // row_up 3 column 0: 60% = 0x4ccccccc
    release_pad(41);
    require(stored_word[0][pn::kPatternSend1Param] == 0x4ccccccc);
    tap_cc(pn::kArrowDown);  // bank 1: tracks 9..16
    require(sdk_pattern_notes_key_state(0, 0) ==
            (1u | pn::kLedTapeMix | 4u | 8u));
    pad(51);  // row_up 4 column 0: track 9 FX I 80%
    release_pad(51);
    require(stored_word[8][pn::kPatternSend1Param] == 0x66666666);
    tap_cc(pn::kArrowUp);
    selected = 15;
    sdk_pattern_notes_settings_poll(0);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerBars);
    pad(51);  // track 1 FX II 80%
    release_pad(51);
    require(stored_word[0][pn::kPatternSend2Param] == 0x66666666);
    tap_cc(pn::kArrowRight);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerSnapshot);
    require(sdk_pattern_notes_key_state(4, 7) ==
            (1u | pn::kLedSnapshotPad |
             (pn::kSnapshotRoleEmpty << pn::kSnapshotRoleShift) |
             opxy::pattern_notes::kLedSnapshotLevel));  // FX II level slot 0 empty
    tap_cc(pn::kArrowLeft);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerBars);
    // Column 8 velocity overlay covers the two snapshot pads in column 8.
    reset_memory();
    engine_id = 0;
    selected = 0;
    tap_cc(pn::kKeys);
    tap_cc(pn::kArrowRight);
    tap_cc(pn::kArrowRight);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerSnapshot);
    const u32 filter_slot3 = sdk_pattern_notes_key_state(7, 7);
    tap_arrow_shifted(pn::kArrowRight);
    require(sdk_pattern_notes_keys_column8() == pn::kKeysColumn8Velocity);
    pad(88);  // row_up 7: velocity fader level 7, not snapshot slot 3
    release_pad(88);
    require(sdk_pattern_notes_keys_column8_fader() == 7);
    require(sdk_pattern_notes_key_state(7, 7) == filter_slot3);
    pad(78);  // row_up 6: velocity level 6, not the filter modulator
    release_pad(78);
    require(sdk_pattern_notes_key_state(7, 6) ==
            (1u | pn::kLedSnapshotTransition));
    // Auto Capture Settings pad in User settings: default off, toggles on/off.
    reset_memory();
    pattern_cc::set_auto_capture(false);
    sdk_pattern_notes_set_mode(pn::kModeSettings);
    require(sdk_pattern_notes_key_state(5, 2) ==
            (1u | opxy::pattern_notes::kLedQuant));
    pad(36);  // row_up 2 column 5
    release_pad(36);
    sdk_pattern_notes_settings_poll(1000);
    require(pattern_cc::auto_capture_value);
    require(std::strcmp(last_popup, "auto capture: on") == 0);
    require(sdk_pattern_notes_key_state(5, 2) ==
            (1u | opxy::pattern_notes::kLedQuant | 2u));
    pad(36);
    release_pad(36);
    sdk_pattern_notes_settings_poll(2000);
    require(!pattern_cc::auto_capture_value);
    require(std::strcmp(last_popup, "auto capture: off") == 0);
    // Level snapshot store/recall for the track 14 tape mix bank.
    reset_memory();
    selected = 13;
    sdk_pattern_notes_settings_poll(0);
    tap_cc(pn::kKeys);
    require(sdk_pattern_notes_mode() == pn::kModeKeys);
    tap_cc(pn::kArrowRight);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerSnapshot);
    for (u32 track = 0; track < 8; ++track)
        live_word[track][pn::kTapeMixParam] = static_cast<i32>(0x11111111u + track * 0x01010101u);
    snapshot_store(85);  // tape mix slot 0: row_up 7 column 5
    require(sdk_pattern_notes_key_state(4, 7) ==
            (1u | pn::kLedSnapshotPad |
             (pn::kSnapshotRoleStored << pn::kSnapshotRoleShift) |
             opxy::pattern_notes::kLedSnapshotLevel));
    for (u32 track = 0; track < 8; ++track)
        live_word[track][pn::kTapeMixParam] = 0;
    snapshot_recall(85);
    for (u32 track = 0; track < 8; ++track)
        require(stored_word[track][pn::kTapeMixParam] ==
                static_cast<i32>(0x11111111u + track * 0x01010101u));
    // Settings and snapshots stream as the version 2 project data blob.
    pattern_cc::root = 2;
    pattern_cc::scale_value = opxy::platform::pattern_cc::kScaleChromatic;
    pattern_cc::brain_on = true;
    pattern_cc::quant = 1;
    pattern_cc::scene_quant = 2;
    pattern_cc::new_bars = 3;
    pattern_cc::order = 1;
    pattern_cc::set_auto_capture(true);
    pattern_cc::custom_mask_value = 0x6adu;
    pattern_cc::custom_slots[0] = 0x2adu;
    pattern_cc::custom_slot_valid = 1;
    pattern_cc::set_track11_mode(opxy::platform::pattern_cc::kTrack11ModeDrums);
    const u32 blob_size = sdk_pattern_notes_project_size();
    require(blob_size == 6018);
    static u8 blob[6018];
    for (u32 i = 0; i < blob_size; ++i) blob[i] = static_cast<u8>(sdk_pattern_notes_project_byte(i));
    // Simulate a fresh power cycle and project load.
    reset_memory();
    require(pattern_cc::track11_mode() == opxy::platform::pattern_cc::kTrack11ModeKeys);
    sdk_pattern_notes_project_begin();
    for (u32 i = 0; i < blob_size; ++i) sdk_pattern_notes_project_byte_in(blob[i]);
    sdk_pattern_notes_project_apply();
    sdk_pattern_notes_settings_poll(0);
    require(pattern_cc::root == 2 &&
            pattern_cc::scale_value == opxy::platform::pattern_cc::kScaleChromatic &&
            pattern_cc::brain_on && pattern_cc::quant == 1 && pattern_cc::scene_quant == 2 &&
            pattern_cc::new_bars == 3 && pattern_cc::order == 1 &&
            pattern_cc::auto_capture_value && pattern_cc::custom_mask_value == 0x6adu &&
            pattern_cc::custom_slots[0] == 0x2adu && pattern_cc::custom_slot_valid == 1 &&
            pattern_cc::track11_mode() == opxy::platform::pattern_cc::kTrack11ModeDrums);
    // The tape mix snapshot came back with the project blob.
    selected = 13;
    sdk_pattern_notes_settings_poll(0);
    tap_cc(pn::kKeys);
    tap_cc(pn::kArrowRight);
    require(sdk_pattern_notes_keys_corner() == pn::kKeysCornerSnapshot);
    for (u32 track = 0; track < 8; ++track)
        live_word[track][pn::kTapeMixParam] = 0;
    snapshot_recall(85);
    for (u32 track = 0; track < 8; ++track)
        require(stored_word[track][pn::kTapeMixParam] ==
                static_cast<i32>(0x11111111u + track * 0x01010101u));
    reset_memory();

    std::puts("ok");
    return 0;
}
