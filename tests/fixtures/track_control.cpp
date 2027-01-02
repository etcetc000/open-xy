// Host boundary double for the real track control platform adapter: stock's
// live parameter table, its writer, the GUI tick it wraps and the displayed
// values. The machine is a scripted overlay; no machine behavior is tested.
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
// The device compiler supports GCC's per-function size setting.
#ifdef __clang__
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunknown-attributes"
#endif
#include <TrackControl.cpp>
#ifdef __clang__
#pragma clang diagnostic pop
#endif
#ifdef OPXY_PRESET_STORAGE
// ProjectCompanion.cpp supplies this in the full SDK build.
namespace opxy::detail { u32 controllerDestination; }
#endif
#include "ScreenOrder.hpp"
#include <opxy/track_control/Views.hpp>

extern "C" {
extern void (*sdk_screen_show)(opxy::u32) __asm__("sdk_screen_show");
void sdk_input_monitor_frame(opxy::u32, opxy::u32) __asm__("sdk_input_monitor_frame");
opxy::u32 sdk_screen_sample_page() __asm__("sdk_screen_sample_page");
opxy::u32 sdk_screen_next(opxy::platform::ScreenCursor*, opxy::u32) __asm__("sdk_screen_next");
extern opxy::u32 (*sdk_screen_substitute)(opxy::u32) __asm__("sdk_screen_substitute");
int sdk_screen_owned(opxy::u32) __asm__("sdk_screen_owned");
void sdk_send_refresh() __asm__("sdk_send_refresh");
opxy::u32 sdk_sample_screen(opxy::u32) __asm__("sdk_sample_screen");
}

#ifdef OPXY_INSTRUMENT_MAPPING
// Compositor and owner lifetime test. The actual bank table is covered by instrument_mapping.cpp.
opxy::u32 opxy::platform::instrumentScramble(u32) { return 0; }
static opxy::u32 simulatedStockSampler;
void opxy::platform::instrumentLayout(u32 track, bool toggle, track_control::InstrumentLayout& out) {
    static bool second;
    if (toggle) second = !second;
    out.track = hardware::InstrumentTrack::fromNumber(track + 1).value();
    if (simulatedStockSampler) {
        out.engine = simulatedStockSampler;
        for (u32 i = 0; i < 4; ++i) {
            const auto word = hardware::TrackWord::fromIndex(i);
            out.positions[i] = {word, word, word};
        }
        return;
    }
    out.hasAlternates = true;
    out.secondBank = second;
    for (u32 i = 0; i < 4; ++i) {
        const auto a = hardware::TrackWord::fromIndex(i), b = hardware::TrackWord::fromIndex(i+4);
        out.positions[i] = {a, b, second ? b : a};
    }
}
#endif

namespace {
using opxy::i32;
using opxy::u32;
namespace control = opxy::control;

i32 table[control::all_tracks * control::track_parameters];
// Stock's base values, in each track's data block at +0x3864.
const u32 kBlocks = 0x90000000, kBlockBytes = 0x10000;
u32 bases[control::tracks][control::track_parameters];
u32 second_bases[control::tracks][control::track_parameters], pattern[16];
u32 engines[16], ticks, writes, resets, runs, sets;
// The machine holding each aux track (AuxTracks.cpp), and its ticks.
u32 aux_engines[16], aux_ticks;
i32 seen;  // the value of track 0, parameter 1 the machine was given
u32 seen_elapsed, seen_bpm, seen_ticks, seen_playing, seen_key, seen_muted;
u32 seen_note_count, seen_note_overflow, route_choice;
control::InputNote seen_notes[control::input_note_capacity];
// The project's scene records (g_project + 0x98, 33 bytes a scene: patterns, then
// each track's flags, 0x02 muted) and the current scene (g_project + 6), at a
// stand-in address the word at 840a0524 names.
const u32 kProjectAt = 0xa0000000;
u32 project_word = kProjectAt;
u32 project_loading;  // the word at 840a0528
unsigned char project_bytes[0x98 + 33 * 3];
unsigned char& mute_flags(u32 scene, u32 track) { return project_bytes[0x98 + scene * 33 + 16 + track]; }
// The core clock, the project tempo and the song position.
u32 cycles;
unsigned short tempo = 1200;
u32 ticks96;
unsigned char playing[2];
i32 seen_own;  // and of its own engine control 1
// Each track's LFO amount, which stock's displayed value adds.
i32 lfo[control::all_tracks][control::track_parameters];
// The scripted overlay for the next tick.
control::Entry script[8];
u32 script_count;
// The scripted stored writes for each tick, and what store() answered.
control::Entry stored_script[control::store_capacity + 2];
u32 stored_script_count;
bool check_stored_read;
i32 read_value;
bool (*last_reader)(u32, u32, i32&);
bool stored_ok[control::store_capacity + 2];
// Machine 40's scripted notes and own turns, and what it was given.
control::Note note_script[control::note_capacity];
u32 note_script_count, own_turns, shift, seen_shift, seen_turn_count;
// The page's keyboard: what machine 40 asks (play_keys_on) and the keys it was given; stock's GUI screen and the
// selected track's byte.
u32 play_keys, seen_key_count, screen_word;
int preview_octaves;
bool linked_keyboard;
i32 octave_delta, octaves[8], shown_octave;
u32 octave_writes;
i32 effective_octave(u32 t) { return octaves[t] * (t == 4 ? 2 : 1); }
i32 step_octave(u32 t, i32 step) {
    ++octave_writes;
    const i32 limit = t == 4 ? 2 : 4;
    const i32 next = octaves[t] + step;
    return octaves[t] = next < -limit ? -limit : next > limit ? limit : next;
}
u32 prepare_octave_popup() { return 0; }
void show_octave_popup(i32 value) { shown_octave = value; }
// The track keys machine 40 asks for (own_track_keys, keep_double_press), whether it was told its page shows, and
// stock's millisecond clock (8d5be290).
u32 own_track, keep_double_mask, seen_page_shown, double_ms_ask, leave_ask, return_ask;
__UINT64_TYPE__ milliseconds = 1000;
__UINT64_TYPE__ stock_milliseconds(u32, u32) { return milliseconds; }
// Play: what machine 40 asks (own_play_key, play, own_stop_key), and the events stock's queued-key handler
// (8c0b5d58) was handed, with its clock (8d5be3a0) and Shift as stock saw it then (8d51f184). A Play press stock
// sees unshifted starts the sequencer, unless refused_presses says to ignore it (as stock ignores a shifted one).
u32 own_play, play_request, own_stop, own_octave, handled_count, refused_presses, seen_play_refused;
// M1..M4 (own_page_keys), the instrument controller's page word (080238bc) and its setter
// (8c0b19c4), and the keyboard's previous instrument the machine was told.
u32 own_page, page_word, seen_last, own_encoder, seen_held;
void stock_page_set(u32 page) { page_word = page; }
u32 handled[16][5];
void stock_key_handler(const u32* event) {
    if (handled_count >= 16) std::abort();   // too many keys handed to stock
    for (u32 i = 0; i < 4; ++i) handled[handled_count][i] = event[i];
    handled[handled_count][4] = shift;
    ++handled_count;
    if (event[0] == 51 && event[1] && !shift) {
        if (refused_presses) --refused_presses;
        else playing[1] = 1;
    }
}
void stock_shift_set(u32 held) { shift = held; }
// Stock's track selection without a screen change (8c091d6c).
u32 selections;
void stock_select_track(u32 track, u32 slide);
void stock_clock(__UINT64_TYPE__* time) { *time = (static_cast<__UINT64_TYPE__>(3) << 32) | 77; }
control::Key seen_keys[control::key_capacity];
unsigned char selected_byte;
void stock_select_track(u32 track, u32 slide) {
    if (slide) std::abort();
    ++selections;
    selected_byte = static_cast<unsigned char>(track);
}
control::Turn seen_turns[control::turn_capacity];
// Stock's live notes: those sounding, counts of note-ons and note-offs, and
// the velocity of the last.
struct Sounding { u32 track, pitch; };
Sounding sounding[64];
u32 sounding_count, note_ons, note_offs, last_velocity;
// Stock's table count (controller + 0x3048): the notes above, plus those the
// keyboard and sequencer hold.
u32 others;
unsigned char table_count;

void require(bool condition, const char* message) {
    if (!condition) { std::fprintf(stderr, "%s\n", message); std::exit(1); }
}
i32& value(u32 track, u32 index) { return table[track * control::track_parameters + index]; }

void stock_tick() { ++ticks; }
u32 led_calls;
void stock_led_tick(u32, opxy::u16*) { ++led_calls; }
u32 engine_looks[16];
u32 stock_engine(u32 track) { if (track < 16) ++engine_looks[track]; return track < 16 ? engines[track] : 0; }
u32 telemetry25, lfo_publishes;
unsigned char cv_lfo_on;
void stock_lfo_publish(u32, u32, i32, i32) { ++lfo_publishes; }
u32 stock_telemetry(u32 id, u32 value) {
    require(id == 25, "Own LFO amount published in the wrong telemetry id");
    telemetry25 = value;
    return 1;
}
#if defined(OPXY_GUARDED_EDITS) || defined(OPXY_PRESET_STORAGE)
// Profile geometry with three backed slots per track. The guard checks the allocation count separately.
u32 allocation[16], filters[16][3], generation;
u8 m3Switch[16][3];
u32 third_bases[control::tracks][control::track_parameters];
u32 selectBlock(u32 track, u32 slot) { return kProjectAt + 0xd7c + track * 0x53f44 + slot * 0x53f4; }
#ifdef OPXY_GUARDED_EDITS
void (*editScript)(opxy::track_control::GuardedEdits, opxy::track_control::Overlay&);
#endif
#ifdef OPXY_PRESET_STORAGE
void (*presetScript)(opxy::track_control::PresetStorage);
#endif
#endif
#ifdef OPXY_PERFORMANCE_SOURCES
#if defined(OPXY_GUARDED_EDITS) || defined(OPXY_PRESET_STORAGE)
u32& hostGeneration = generation;
#else
u32 hostGeneration;
#endif
u32 auxTab, stockCCs, stockNumber, stockAmount, stockPads, recorded;
i32 physicalPad, auxSaved[2][8];
u32 auxMasks[2][128];
bool armed;
void (*performanceScript)(opxy::track_control::PerformanceSources);
void stockCC(u32, u32 number, u32 amount) {
    ++stockCCs;
    stockNumber = number;
    stockAmount = amount;
}
void stockContact(u32 source, u32 track, i32 pressure, u32 flags) {
    require(source == 9 && track == 2 && pressure == physicalPad && flags == 17, "Pad forwarding");
    ++stockPads;
}
#endif
bool pattern_unavailable;
u32 stock_track_data(u32 track) {
    if (pattern_unavailable) return 0;
#if defined(OPXY_GUARDED_EDITS) || defined(OPXY_PRESET_STORAGE)
    return selectBlock(track, pattern[track]);
#else
    return kBlocks + (track + pattern[track] * 16) * kBlockBytes;
#endif
}
void stock_param_set(u32 project, u32 track, u32 index, i32 v) {
    require(project == kProject && track < 16 && index < control::track_parameters, "Invalid set");
    ++sets;
#ifdef OPXY_PERFORMANCE_SOURCES
    if (track == 11) {
        require(index < 8 && auxSaved[pattern[11]][index] == v, "AUX storage before setter");
        value(track,index) = v;
        if (armed && playing[0]) {
            ++recorded;
            auxMasks[pattern[11]][0] |= 1u << index;
        }
    }
#endif
    if (track >= control::tracks) return;
    (pattern[track] ? second_bases : bases)[track][index] = static_cast<u32>(v < 0 ? 0 : v);
    value(track, index) = v < 0 ? 0 : v;
}
void stock_live_set(u32 project, u32 track, u32 index, i32 v) {
    require(project == kProject && track < control::tracks && index < control::track_parameters && v >= 0,
            "Invalid live write");
    ++writes;
    value(track, index) = v;
}
// 8d5ac9dc: the live value plus the LFO amount, as a page shows it.
i32 stock_shown(u32 project, u32 track, u32 index, u32 flag) {
    require(project == kProject && track < control::all_tracks && index < control::track_parameters && flag == 1,
            "Invalid displayed value");
    return value(track, index) + lfo[track][index];
}
// 8d5ac910: the base value, which a stopped page shows.
i32 stock_base(u32 project, u32 track, u32 index) {
    require(project == kProject && track < control::tracks && index < control::track_parameters, "Invalid base");
    return static_cast<i32>((pattern[track] ? second_bases : bases)[track][index]);
}
// 8d595738 and 8d595420 with the preview call sites' arguments, and the
// controller's clock 8d59357c, whose 64-bit time note-on receives.
const u32 kNoteController = 0x860c6adc;
const __UINT64_TYPE__ kNoteTime = (static_cast<__UINT64_TYPE__>(5) << 32) | 1234;
void stock_note_on(u32 c, u32 track, u32 pitch, u32 a3, u32 a4, u32 velocity, u32 a6, u32 source, u32 low,
                   u32 high, u32 flags, const void* event) {
    require(c == kNoteController && a3 == 0xf0 && a4 == 0 && a6 == 0 && source == 1 && low == 1234 && high == 5 &&
            flags == 0 && !event, "Note-on arguments not the preview's");
    require(track < control::tracks && pitch < 128 && velocity >= 1 && velocity <= 127, "Invalid note played");
    require(sounding_count < 64, "Too many notes sounding");
    sounding[sounding_count++] = Sounding{track, pitch};
    table_count = static_cast<unsigned char>(sounding_count + others);
    ++note_ons;
    last_velocity = velocity;
}
void stock_note_off(u32 c, u32 track, u32 pitch, u32 source, u32 flags, const void* event) {
    require(c == kNoteController && source == 1 && flags == 0 && !event, "Note-off arguments not the preview's");
    u32 i = 0;
    while (i < sounding_count && !(sounding[i].track == track && sounding[i].pitch == pitch)) ++i;
    require(i < sounding_count, "Note-off for a note not sounding");
    sounding[i] = sounding[--sounding_count];
    table_count = static_cast<unsigned char>(sounding_count + others);
    ++note_offs;
}
__UINT64_TYPE__ stock_note_time(u32 c) {
    require(c == kNoteController, "Clock asked of another controller");
    return kNoteTime;
}
u32 stock_shift_key() { return shift; }
void notes(std::initializer_list<control::Note> list) {
    note_script_count = 0;
    for (const control::Note& n : list) note_script[note_script_count++] = n;
}
// 8d4d6f14: the GUI's selected track.
u32 selected = 0;
u32 stock_selected() { return selected; }
int ready_now = 1, ready_checks;
int ready() { ++ready_checks; return ready_now; }
const u32 hud_page = 219, other_hud = 222;
u32& module = page_word;
u32 foreground = kInstrumentController, held_keys, requests, decisions, decision_track;
u32 player_refreshes, player_page;
bool register_screen, want_screen, hud_ready = true, visible;
#ifdef OPXY_INSTRUMENT_INPUT
using Event = opxy::track_control::PanelEvent;
bool register_input, hide_menu;
#ifdef OPXY_INSTRUMENT_MAPPING
u32 selected_filter = 7, layout_reports;
bool second_bank;
void layout(const opxy::track_control::InstrumentLayout& view) {
    ++layout_reports;
    second_bank = view.secondBank;
    require(view.filter == selected_filter && view.track.number() == selected + 1, "Stale M1 layout");
}
#endif
u32 cancellations, received;
unsigned char input_enabled = 1;
Event batch[opxy::track_control::kPanelCapacity];
bool claim(const Event& event) {
    if (event.kind == Event::Kind::Turn) return event.encoder.value() != opxy::hardware::Encoder::MidGray;
    return event.encoder || (event.shift && event.key == opxy::hardware::Key::M1);
}
void receive(opxy::core::Span<const Event> events) {
    received = events.size();
    for (u32 i = 0; i < received; ++i) batch[i] = events[i];
}
void cancel_panel() { ++cancellations; }
bool hide_track_menu() { return hide_menu; }
#endif
using opxy::hardware::InstrumentTrack;
using opxy::hardware::Module;
opxy::track_control::InstrumentFrame last_frame{InstrumentTrack{opxy::hardware::InstrumentId::Track1},
                                               Module::M1, 0, 0, false, false, false};
const u32* stock_controller() { return &foreground; }
u32 panel_held_key(u32 key) { return key < 32 && (held_keys & (1u << key)); }
bool request_screen(const opxy::track_control::InstrumentFrame& frame) {
    ++requests;
    last_frame = frame;
    return want_screen && frame.heldTracks != 0;
}
void screen_decision(opxy::core::Optional<InstrumentTrack> track, bool shown) {
    ++decisions;
    decision_track = track ? track.value().number() : 0;
    visible = shown;
}
u32 player_refresh(u32) { ++player_refreshes; return player_page; }
u32 page_checks;
void reset(u32) { ++resets; }
void run(u32 copy, const control::Input* input, control::Overlay* overlay) {
    require(copy == 0, "A unique machine's copy is not 0");
    ++runs;
#ifdef OPXY_PRESET_STORAGE
    if (presetScript) {
        opxy::track_control::Overlay out{*overlay, {},nullptr,false,false,nullptr,nullptr,sdk_control_presets};
        presetScript(out.presets());
    }
#endif
    if (check_stored_read) {
        last_reader = input->read_stored;
        require(last_reader(0, 7, read_value), "Current pattern missing");
        i32 untouched = -123;
        require(!last_reader(control::tracks, 0, untouched) &&
                !last_reader(0, control::track_parameters, untouched) && untouched == -123,
                "Invalid stored read changed the output");
        pattern_unavailable = true;
        require(!last_reader(0, 7, untouched) && untouched == -123, "Read from an absent pattern");
        pattern_unavailable = false;
    }
    require(overlay->count == 0, "Overlay not cleared");
    seen = input->values[0][1];
    seen_elapsed = input->elapsed_us;
    seen_bpm = input->transport.bpm_x10;
    seen_ticks = input->transport.ticks96;
    seen_playing = input->transport.playing;
    seen_held = input->page_held;
    seen_key = input->page_key;
    seen_muted = input->muted;
    seen_note_count = input->note_count;
    seen_note_overflow = input->note_overflow;
    for (u32 i = 0; i < seen_note_count; ++i) seen_notes[i] = input->notes[i];
    seen_own = input->values[input->track][1];
    require(overlay->display[0] == 0 && overlay->display[3] == 0, "Display words not cleared");
    require(overlay->stored_count == 0, "Stored writes not cleared");
    overlay->display[1] = 77;
    for (u32 i = 0; i < script_count; ++i) overlay->entries[overlay->count++] = script[i];
    for (u32 i = 0; i < stored_script_count; ++i) {
        const control::Entry& e = stored_script[i];
        stored_ok[i] = control::store(*overlay, e.track, e.index, e.value);
    }
    require(overlay->note_count == 0 && overlay->own_turns == 0, "Notes and own turns not cleared");
    for (u32 i = 0; i < note_script_count; ++i) overlay->notes[overlay->note_count++] = note_script[i];
    overlay->own_turns = own_turns;
    overlay->play_keys_on = play_keys;
    overlay->play_octaves = preview_octaves;
    if (linked_keyboard) {
        overlay->follow_instrument_octave = 1;
        overlay->instrument_octave_step = octave_delta;
        octave_delta = 0;
    }
    overlay->own_track_keys = own_track;
    overlay->keep_double_press = keep_double_mask;
    overlay->double_press_ms = double_ms_ask;
    overlay->leave_by_key = leave_ask;
    require(!overlay->return_on_instrument, "Stale navigation request");
    overlay->return_on_instrument = return_ask;
    overlay->own_steps = overlay->take_record_play = return_ask;
    overlay->step_lights = 0x00f0;
    overlay->step_focus = 0x0040;
    overlay->step_red = 0x0060;
    overlay->own_play_key = own_play;
    overlay->play = play_request;
    overlay->own_stop_key = own_stop;
    overlay->own_octave_keys = own_octave;
    overlay->own_page_keys = own_page;
    overlay->own_encoder_keys = own_encoder;
    seen_last = input->last_instrument;
    seen_play_refused = input->play_refused;
    seen_page_shown = input->page_shown;
    seen_key_count = input->key_count;
    for (u32 i = 0; i < input->key_count; ++i) seen_keys[i] = input->keys[i];
    require(overlay->input_route == 0, "Input route not cleared");
    overlay->input_route = route_choice;
#ifdef OPXY_PERFORMANCE_SOURCES
    if (performanceScript) {
        opxy::track_control::Overlay out{*overlay, {},nullptr,false,false,nullptr,sdk_control_performance};
        performanceScript(out.performance());
    }
#endif
#ifdef OPXY_INSTRUMENT_INPUT
    if (register_input) {
        opxy::track_control::InstrumentInput hooks{claim, receive, cancel_panel, hide_track_menu};
#ifdef OPXY_INSTRUMENT_MAPPING
        opxy::track_control::Overlay writes{*overlay, {}, sdk_control_offer_screen, true, true};
        hooks.layout = layout;
        hooks.bankButton = opxy::core::Optional<opxy::hardware::Encoder>{opxy::hardware::Encoder::DarkGray};
#else
        opxy::track_control::Overlay writes{*overlay, {}, sdk_control_offer_screen, true};
#endif
        require(writes.offerInstrumentScreen(request_screen, screen_decision, hooks), "Input registration rejected");
    } else
#endif
    if (register_screen) {
        opxy::track_control::Overlay legacy{*overlay, {}};
        require(!legacy.offerInstrumentScreen(request_screen, screen_decision), "Missing opt-in accepted");
        opxy::track_control::Overlay writes{*overlay, {}, sdk_control_offer_screen};
        require(!writes.offerInstrumentScreen(nullptr, screen_decision) &&
                !writes.offerInstrumentScreen(request_screen, nullptr), "Incomplete registration accepted");
        require(writes.offerInstrumentScreen(request_screen, screen_decision), "Registration rejected");
    }
#ifdef OPXY_GUARDED_EDITS
    if (editScript) {
        opxy::track_control::Overlay writes{*overlay, {false, false, true}, nullptr, false, false, sdk_control_edits};
        require(!writes.edits().layout(InstrumentTrack::fromNumber(1).value()),
                "Background layout available without mapping opt-in");
        editScript(writes.edits(), writes);
    }
#endif
    seen_shift = input->shift;
    seen_turn_count = input->turn_count;
    for (u32 i = 0; i < input->turn_count; ++i) seen_turns[i] = input->turns[i];
}
// Machine 41, not unique: each copy overlays its scripted entries, with its
// copy's own count of runs.
u32 other_runs[control::tracks], other_resets[control::tracks];
control::Entry other_script[control::tracks][4];
u32 other_count[control::tracks];
void reset_other(u32 copy) { require(copy < control::tracks, "Copy out of range"); ++other_resets[copy]; }
void run_other(u32 copy, const control::Input* input, control::Overlay* overlay) {
    require(copy == input->track, "A copy is not its track");
    ++other_runs[copy];
    overlay->display[0] = static_cast<i32>(100 + copy);
    for (u32 i = 0; i < other_count[copy]; ++i) overlay->entries[overlay->count++] = other_script[copy][i];
}
void plan(std::initializer_list<control::Entry> entries) {
    script_count = 0;
    for (const control::Entry& e : entries) script[script_count++] = e;
}
void plan_stored(std::initializer_list<control::Entry> entries) {
    stored_script_count = 0;
    for (const control::Entry& e : entries) stored_script[stored_script_count++] = e;
}
/// One of stock's updates, a pass over the machines' time after the last at least.
void pass() {
    static u32 last;
    if (cycles - last < 400 * 2900) cycles = last + 400 * 2900;
    last = cycles;
    sdk_gui_tick();
}
void tick(u32 expected_writes, const char* message) {
    writes = 0;
    pass();
    require(writes == expected_writes, message);
}
}

// The hidden-pages check (SynthControls.cpp) runs once per GUI tick.
void (*sdk_control_activity)(opxy::u32, opxy::u32, opxy::u32, bool) = nullptr;
void sdk_synth_pages() { ++page_checks; }
u32 page_key, page_destination = 2;
void sdk_synth_queue_page_key(u32 track, u32 key) { page_destination = track; page_key = key; }
u32 sdk_synth_page_key(u32 track) {
    if (track != page_destination) return 0;
    const u32 delivered = page_key;
    page_key = 0;
    return delivered;
}
// The turn hooks' pointer (SynthControls.cpp), which the GUI tick fills in.
bool (*sdk_control_turn)(u32, u32, const i32*) = nullptr;
opxy::u32 sdk_benchmark_cycles() { return cycles; }
// The aux service's entry points, which its startup fills in on the device.
opxy::u32 aux_engine(opxy::u32 track) { return track < control::all_tracks ? aux_engines[track] : 0; }
void aux_tick() { ++aux_ticks; }
const volatile unsigned short* stock_project_tempo() { return &tempo; }

// Machine 42 keeps data with projects.
opxy::u32 keep_save(opxy::u8*) { return 0; }
void keep_load(const opxy::u8*, opxy::u32) {}

extern "C" {
static const opxy::platform::ControlMachine sdk_control_machines_rows[] = {
    // 40 and 41 may run on tracks 1-8 here, as no real machine does; 42 is an
    // aux machine as every real one is.
    {reinterpret_cast<const char*>(40), ready, reset, run, nullptr, 0, nullptr, nullptr, true, 0, nullptr, {}, true, false},
    {reinterpret_cast<const char*>(41), ready, reset_other, run_other, nullptr, 0, nullptr, nullptr, false, 0, nullptr, {}, false, false},
    {reinterpret_cast<const char*>(42), ready, reset, run, nullptr, 4, keep_save, keep_load, true, 1u << 11,
#ifdef OPXY_PERFORMANCE_SOURCES
     reinterpret_cast<const char*>(hud_page), {}, true, true},
#else
     reinterpret_cast<const char*>(hud_page), {}, false, true},
#endif
    // A second synthetic AUX slot exercises deterministic arbitration.
    {reinterpret_cast<const char*>(43), ready, reset, run, nullptr, 0, nullptr, nullptr, true, 1u << 10,
     reinterpret_cast<const char*>(other_hud), {}, false, false},
    {nullptr, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, false, 0, nullptr, {}, false, false}};
const opxy::platform::ControlMachine* sdk_control_machines = sdk_control_machines_rows;
opxy::u32 sdk_control_machine_count = 4;
}

#if defined(OPXY_PRESET_STORAGE) || defined(OPXY_PERFORMANCE_SOURCES) || defined(OPXY_GUARDED_EDITS)
// Advance one stock control pass before expecting a new controller callback.
static void serviceTick() {
    cycles += 400 * 2900;
    sdk_gui_tick();
}
#endif
#ifdef OPXY_PRESET_STORAGE
#include "preset_storage.inc"
#endif
#ifdef OPXY_PRESET_STORAGE
static unsigned workspaceRequests, workspaceBusy;
static const char workspaceRoot[] = "/fat32/projects/workspace.xy";
static opxy::u32 requestSaveForTest(const char* root) {
    if (root != workspaceRoot) std::abort();
    ++workspaceRequests;
    return workspaceBusy;
}
#endif
opxy::platform::Address opxy::platform::host_stock_address(opxy::platform::Address address) {
#ifdef OPXY_PRESET_STORAGE
    if (address == 0x8d4df89c) return reinterpret_cast<Address>(&requestSaveForTest);
    if (address == 0x840a7584) return reinterpret_cast<Address>(workspaceRoot);
#endif
#ifdef OPXY_PRESET_STORAGE
    if (const auto file = preset_test::lookup(address)) return file;
#endif
#ifdef OPXY_PERFORMANCE_SOURCES
    if (address == 0x840a0538) return reinterpret_cast<Address>(&hostGeneration);
    if (address == 0x0801eae4) return reinterpret_cast<Address>(&auxTab);
    if (address == 0x840ab680) return reinterpret_cast<Address>(&physicalPad);
    if (address == 0x8d58e5ce) return reinterpret_cast<Address>(&stockCC);
    if (address == 0x8d5974e0) return reinterpret_cast<Address>(&stockContact);
    for (u32 slot=0; slot<2; ++slot) {
        // The combined services use the guarded fixture's project-relative AUX slots.
#if defined(OPXY_GUARDED_EDITS) || defined(OPXY_PRESET_STORAGE)
        const auto offset = address - selectBlock(11,slot);
#else
        const auto offset = address - kBlocks - (11+16*slot)*kBlockBytes;
#endif
        if (offset >= 0x2c58 && offset < 0x3058)
            return reinterpret_cast<Address>(&auxMasks[slot][(offset-0x2c58)/8]);
        if (offset >= 0x3864 && offset < 0x3884)
            return reinterpret_cast<Address>(&auxSaved[slot][(offset-0x3864)/4]);
        if (offset == 0x24) return reinterpret_cast<Address>(&cv_lfo_on);
    }
#endif
    if (address == 0x8c0944b0) return reinterpret_cast<Address>(&stock_controller);
    if (address == 0x8d5b7d7c) return reinterpret_cast<Address>(&panel_held_key);
#ifdef OPXY_INSTRUMENT_INPUT
    if (address == 0x08023c48) return reinterpret_cast<Address>(&input_enabled);
#endif
    if (address >= kLive && address < kLive + sizeof(table))
        return reinterpret_cast<Address>(table) + (address - kLive);
    if (address == 0x8d58f65c) return reinterpret_cast<Address>(&effective_octave);
    if (address == 0x8d58f610) return reinterpret_cast<Address>(&step_octave);
    if (address == 0x8d54991c) return reinterpret_cast<Address>(&prepare_octave_popup);
    if (address == 0x8d5497d0) return reinterpret_cast<Address>(&show_octave_popup);
    if (address == 0x8d58b0e4) return reinterpret_cast<Address>(&stock_led_tick);
    if (address == 0x8d580074) return reinterpret_cast<Address>(&stock_tick);
    if (address == 0x8d4d68b8) return reinterpret_cast<Address>(&stock_lfo_publish);
    if (address == 0x8d4d666a) return reinterpret_cast<Address>(&stock_telemetry);
    if (address == 0x080376e4 + 25 * 4) return reinterpret_cast<Address>(&telemetry25);
    if (address == kBlocks + 11 * kBlockBytes + 0x24) return reinterpret_cast<Address>(&cv_lfo_on);
    if (address == 0x8d58781c) return reinterpret_cast<Address>(&stock_engine);
    if (address == 0x8d5acea8) return reinterpret_cast<Address>(&stock_live_set);
    if (address == 0x8d5acf28) return reinterpret_cast<Address>(&stock_param_set);
    if (address == 0x8d587708) return reinterpret_cast<Address>(&stock_track_data);
    if (address == 0x8d5ac9dc) return reinterpret_cast<Address>(&stock_shown);
    if (address == 0x8d5ac910) return reinterpret_cast<Address>(&stock_base);
    if (address == 0x8d4d6f14) return reinterpret_cast<Address>(&stock_selected);
    if (address == 0x8d584210) return reinterpret_cast<Address>(&stock_project_tempo);
    if (address == 0x8d595738) return reinterpret_cast<Address>(&stock_note_on);
    if (address == 0x8d595420) return reinterpret_cast<Address>(&stock_note_off);
    if (address == 0x8d59357c) return reinterpret_cast<Address>(&stock_note_time);
    if (address == 0x860c6adc + 0x3048) return reinterpret_cast<Address>(&table_count);
    if (address == 0x8d51f184) return reinterpret_cast<Address>(&stock_shift_key);
    if (address == 0x8d51f198) return reinterpret_cast<Address>(&stock_shift_set);
    if (address == 0x86bd0080) return reinterpret_cast<Address>(&ticks96);
    if (address == 0x860c9b39) return reinterpret_cast<Address>(&playing[0]);
    if (address == 0x860c9b3a) return reinterpret_cast<Address>(&playing[1]);
#if defined(OPXY_GUARDED_EDITS) || defined(OPXY_PRESET_STORAGE)
    if (address == 0x840a0538) return reinterpret_cast<Address>(&generation);
    for (u32 t = 0; t < 16; ++t) {
        if (address == selectBlock(t, 16)) return reinterpret_cast<Address>(&allocation[t]);
        for (u32 slot = 0; slot < 3; ++slot) {
            const u32 offset = address - selectBlock(t, slot);
            if (offset == 0x18) return reinterpret_cast<Address>(&engines[t]);
            if (offset == 0x28) return reinterpret_cast<Address>(&filters[t][slot]);
            if (offset == 0x2c) return reinterpret_cast<Address>(&m3Switch[t][slot]);
            if (offset >= 0x3864 && offset - 0x3864 < sizeof(bases[0]) && t < 8)
                return reinterpret_cast<Address>(&(slot == 2 ? third_bases : slot ? second_bases : bases)[t][(offset - 0x3864) / 4]);
        }
    }
#endif
    if (address == 0x840a0524) return reinterpret_cast<Address>(&project_word);
    if (address == 0x840a0528) return reinterpret_cast<Address>(&project_loading);
    if (address == 0x840a0534) return reinterpret_cast<Address>(&selected_byte);
    if (address == 0x8400b9d0) return reinterpret_cast<Address>(&screen_word);
    if (address == 0x8d5be290) return reinterpret_cast<Address>(&stock_milliseconds);
    if (address == 0x8c0b5d58) return reinterpret_cast<Address>(&stock_key_handler);
    if (address == 0x8d5be3a0) return reinterpret_cast<Address>(&stock_clock);
    if (address == 0x8c091d6c) return reinterpret_cast<Address>(&stock_select_track);
    if (address == 0x080238bc) return reinterpret_cast<Address>(&page_word);
    if (address == 0x8c0b19c4) return reinterpret_cast<Address>(&stock_page_set);
    if (address >= kProjectAt && address < kProjectAt + sizeof(project_bytes))
        return reinterpret_cast<Address>(project_bytes) + (address - kProjectAt);
    if (address >= kBlocks && address < kBlocks + 32 * kBlockBytes) {
        const u32 block = (address - kBlocks) / kBlockBytes, track = block % 16;
        const u32 offset = (address - kBlocks) % kBlockBytes;
        if (offset == 0x18) return reinterpret_cast<Address>(&engines[track]);
#ifdef OPXY_INSTRUMENT_MAPPING
        if (offset == 0x28) return reinterpret_cast<Address>(&selected_filter);
#endif
        const u32 at = offset - 0x3864;
        if (track < control::tracks && at < sizeof(bases[0]))
            return reinterpret_cast<Address>(&(block >= 16 ? second_bases : bases)[track][at / 4]);
    }
    std::fprintf(stderr, "Unmapped host fixture address %lx\n", static_cast<unsigned long>(address));
    std::abort();
}

int sdk_screen_owned(u32 page) {
    return page == hud_page ? hud_ready : page == opxy::platform::kFirstModPage + 700 || page == 218 || page == 220 || page == other_hud;
}
u32 send_refreshes, monitor_starts, monitor_pages;
u32 artwork_calls, artwork_page;
void show_artwork(u32 page) {
    ++artwork_calls;
    artwork_page = page;
}
void sdk_send_refresh() { ++send_refreshes; }
u32 sdk_sample_screen(u32 page) { return page == 2 ? 221 : 0; }
void sdk_input_monitor_frame(u32 slot, u32 page) {
    if (slot == 0) ++monitor_starts;
    if (slot == 63 && page == 63) ++monitor_pages;
}

// Use stock's traversal order and post-incremented slot pointer. A substitute
// must appear exactly at the source layer and disappear from its usual slot.
static void check_frame(u32 source, u32 replacement, u32 position, bool hidden = false) {
    opxy::platform::ScreenCursor cursor{};
    bool visited[256] = {};
    u32 count = 0;
    const u32 send_before = send_refreshes, starts_before = monitor_starts, pages_before = monitor_pages;
    const u32 before = player_refreshes, artwork_before = artwork_calls;
    do {
        const u32 slot = cursor.slot / 4;
        require(slot < 256 && !visited[slot], "Screen slot visited twice");
        visited[slot] = true;
        const bool drawing = (replacement == hud_page || replacement == other_hud) && cursor.page == source;
        require(control::from_control(1) == (drawing ? 77 : 0),
                "AUX display words unavailable or leaked to another layer");
        require(!control::from_control(control::display_words), "Display word outside the ABI");
        if (cursor.page == source && (slot != (replacement ? replacement : source) || count != position)) {
            std::fprintf(stderr, "Source %u expected slot %u at %u, got %u at %u\n",
                         source, replacement ? replacement : source, position, slot, count);
            require(false, "Wrong instrument layer");
        }
        ++count;
        cursor.slot += 4;
    } while (sdk_screen_next(&cursor, source));
    require(visited[74] == (!hidden && !(source == 74 && replacement)), "Menu visibility");
    require(count == (replacement && source < 255 ? 254u : 255u) - hidden, "Wrong slot count");
    require(!visited[255], "The loader slot must remain unused by resident pages");
    if (source < 255) require(visited[source] == !replacement, "Missing screen slot");
    const u32 expected_page = replacement ? replacement : source == 2 ? 221 : source;
    require(artwork_calls == artwork_before + 1 && artwork_page == expected_page,
            "Loader did not receive exactly one artwork request for the winning page");
    require(player_refreshes == before + 1, "Player did not refresh once per frame");
    require(send_refreshes == send_before + 1 && monitor_starts == starts_before + 1,
            "Missing or repeated first-slot refresh");
    require(monitor_pages == pages_before + (source == 63), "Live input frame dispatch changed");
    require(!sdk_drawing_instrument, "Display scope leaked past the final slot");
}

static void check_instrument_screen() {
    requests = decisions = 0;
    sdk_screen_substitute = player_refresh;
    sdk_screen_show = show_artwork;
    selected_byte = selected = 2;
    aux_engines[11] = 42;
    register_screen = want_screen = true;
    tick(0, "Offering a screen wrote a parameter");
    require(sdk_instrument_screen, "Active AUX screen not registered");
    held_keys = (1u << 16) | (1u << 1);
    shift = 1;
    page_word = 2;
    check_frame(1, hud_page, 1);
    require(visible && decision_track == 3 && decisions == 1 && requests == 1, "Missing page-one decision");
    require(last_frame.track.number() == 3 && last_frame.page == 1 && last_frame.module == Module::M3 && last_frame.shift &&
            last_frame.tempo && !last_frame.instrument && last_frame.heldTracks == 4, "Wrong frame gesture state");
    check_frame(218, hud_page, 1);
    check_frame(220, hud_page, 1);
    require(visible && requests == 3 && decisions == 3, "Callbacks ran at slot frequency");
    want_screen = false;
    check_frame(220, 0, 1);
    require(!visible, "Loaded instrument did not recover its page");
    want_screen = true;
    hud_ready = false;
    check_frame(1, 0, 1);
    require(!visible, "Unregistered page kept the screen");
    hud_ready = true;
    player_page = 83;
    check_frame(46, player_page, 46);
    require(!visible, "Controller displaced an active player");
    player_page = 0;
    foreground = 0;
    const u32 before = requests;
    check_frame(1, 0, 1);
    require(!visible && requests == before, "Non-instrument controller offered page one");
    foreground = kInstrumentController;
    page_word = 3;
    check_frame(1, 0, 1);
    require(!visible && requests == before, "Instrument HUD appeared over the LFO");
    page_word = 0;
    want_screen = false;
    check_frame(1, 0, 1);
    require(!visible && decisions == 9, "Declined frame kept a previous selection");
    want_screen = true;
    check_frame(1, hud_page, 1);
    require(last_frame.module == Module::M1, "M1 mapping");
    page_word = 1;
    check_frame(46, hud_page, 46);
    require(last_frame.module == Module::M2, "M2 mapping");
    // A player wins while the gesture is held. Release before it exits.
    player_page = 83;
    check_frame(46, player_page, 46);
    held_keys = 0;
    check_frame(46, player_page, 46);
    player_page = 0;
    check_frame(46, 0, 46);
    require(!visible && !last_frame.heldTracks, "Released screen resumed after player exit");
    held_keys = (1u << 14) | (1u << 21) | (1u << 2);
    check_frame(46, hud_page, 46);
    require(last_frame.heldTracks == 129 && last_frame.instrument, "Wrong outer track bits");
    // Only the registered virtual page can lend its foreground position.
    check_frame(opxy::platform::kFirstModPage + 700, hud_page, 1);
    require(visible, "Loaded instrument declined its HUD");
    check_frame(opxy::platform::kFirstModPage + 701, 0, 0);
    require(!visible, "Unregistered page offered a HUD");
    check_frame(256, 0, 0);
    require(!visible, "Invalid source page substituted");
    check_frame(2, hud_page, 2);
    require(!sdk_screen_sample_page(), "Sample overlay covered an active controller");
    want_screen = false;
    check_frame(2, 0, 2);
    require(sdk_screen_sample_page() == 221, "Declined frame lost the sample overlay");
    want_screen = true;
    selected = 12;
    check_frame(63, 0, 63);
    require(!visible && !decision_track, "Aux input page inherited an instrument selection");
    selected = 2;
    check_frame(1, hud_page, 1);
    aux_engines[10] = 43;
    tick(0, "Competing registrations wrote a parameter");
    require(!visible && !decision_track, "Losing controller retained its display");
    check_frame(1, other_hud, 1);
    aux_engines[10] = 0;
    tick(0, "Returning to the remaining provider wrote a parameter");
    check_frame(1, hud_page, 1);
    aux_engines[10] = 42;
    check_frame(1, 0, 1);
    require(!visible && !sdk_instrument_screen, "Duplicate controller kept the screen");
    aux_engines[10] = 0;
    tick(0, "Restoring provider after duplicate wrote a parameter");
    check_frame(1, hud_page, 1);
    project_loading = 1;
    check_frame(1, 0, 1);
    require(!visible && !sdk_instrument_screen, "Loading project kept the offer");
    project_loading = 0;
    tick(0, "Restoring provider after load wrote a parameter");
    check_frame(1, hud_page, 1);
    aux_engines[11] = 40;  // replaced between the GUI tick and the next frame
    check_frame(1, 0, 1);
    require(!visible && decision_track == 0 && !sdk_instrument_screen,
            "Departed provider retained its callback");
    tick(0, "Foreign controller wrote a parameter");
    require(!sdk_instrument_screen, "Controller without its own AUX screen registered");
    aux_engines[11] = 42;
    tick(0, "Restoring provider wrote a parameter");
    check_frame(1, hud_page, 1);
    mute_flags(project_bytes[6], 11) |= 2;
    check_frame(1, 0, 1);
    require(!visible && !sdk_instrument_screen, "Muted AUX screen persisted until another tick");
    mute_flags(project_bytes[6], 11) &= ~2u;
    tick(0, "Unmuting provider wrote a parameter");
    check_frame(1, hud_page, 1);
    project_word = 0;
    check_frame(1, 0, 1);
    require(!visible && !sdk_instrument_screen, "Missing project retained its display");
    project_word = kProjectAt;
    tick(0, "Restoring provider after project change wrote a parameter");
    check_frame(1, hud_page, 1);
    register_screen = false;
    tick(0, "Withdrawing a screen wrote a parameter");
    require(!visible && !sdk_instrument_screen, "Withdrawn subscription retained its screen");
    register_screen = true;
    tick(0, "Renewing a screen wrote a parameter");
    check_frame(1, hud_page, 1);
    sdk_control_forget();
    require(!visible && decision_track == 0 && !sdk_instrument_screen,
            "Project reset kept the old screen");
}

#ifdef OPXY_INSTRUMENT_INPUT
// Run the two phases of the real key dispatcher around the stock held-key update.
static bool edge(u32 code, bool pressed) {
    auto dispatch = sdk_instrument_input.key;
    if (dispatch(code, pressed, true) || dispatch(code, pressed, false)) return true;
    if (pressed) held_keys |= 1u << code;
    else held_keys &= ~(1u << code);
    return false;
}

static void check_panel() {
    register_screen = want_screen = register_input = true;
    selected = 2;
    shift = held_keys = module = 0;
    tick(0, "Panel registration edited stock");
    const i32 small[] = {-37, 0, 0};
    const i32 large[] = {1040, 2, 1};
    const i32 still[] = {0, 0, 0};
    const auto turn = sdk_instrument_input.turn;
    require(turn && sdk_instrument_input.key && !turn(2, 3, small, false), "Input before selection");
    // Shift first remains stock, including after Shift comes up while Track stays down.
    shift = 1;
    require(!edge(16, true), "Claimed the stock track key");
    check_frame(1, 0, 1);
    shift = 0;
    check_frame(1, 0, 1);
    require(!edge(10, true) && !edge(10, false) && !edge(16, false), "Shift-first leaked to the HUD");
    // A held track opens the stock menu before the controller's hold timer expires.
    require(!edge(16, true), "Track did not reach stock");
    foreground = 123;
    check_frame(74, 0, 74);
    hide_menu = true;
    foreground = kPlayerController;
    check_frame(74, 0, 74);
    foreground = kAuxControllerVtable;
    check_frame(74, 0, 74);
    foreground = 123;
    shift = 1;
    check_frame(74, hud_page, 74);
    require(visible && !edge(7, true) && !edge(7, false), "Unclaimed menu action intercepted");
    require(edge(6, true) && edge(6, true) && edge(6, false), "Shift+M1 was not paired");
    tick(0, "Scope gesture edited stock");
    require(received == 2 && batch[0].key == opxy::hardware::Key::M1 && !batch[0].encoder &&
            batch[1].kind == Event::Kind::Release, "M1 repeat or release duplicated");
    foreground = kInstrumentController;
    // A held stock key keeps both repeats and the release after Shift changes.
    shift = 0;
    require(!edge(6, true), "Unshifted module key taken");
    shift = 1;
    require(!edge(6, true) && !edge(6, false), "Repeat stole an existing stock press");
    check_frame(1, hud_page, 1, true);
    // Shift can be released before K1 or after it. Use the original press decision.
    for (bool shiftFirst : {true, false}) {
        shift = 1;
        require(edge(10, true), "No Shift+K1");
        if (shiftFirst) shift = 0;
        require(edge(10, false), "K1 release leaked to stock");
        shift = 0;
        tick(0, "K1 wrote an underlying parameter");
        require(received == 2 && batch[0].shift && batch[0].heldEncoders == 1 &&
                batch[1].shift == !shiftFirst && !batch[1].heldEncoders, "Late modifier sampling");
    }
#ifdef OPXY_INSTRUMENT_MAPPING
    require(layout_reports && !second_bank, "No primary layout on selection");
    require(edge(10, true) && !edge(1, true) && !edge(1, false) && edge(10, false) &&
            !second_bank, "Tempo inside K1 became a bank click");
    tick(0, "Modifier changed a stored value");
    require(turn(2, 0, large, false) && edge(10, true) && edge(10, false) && second_bank &&
            turn(2, 0, large, false), "No M1 bank change");
    tick(0, "Bank switch edited stock");
    require(received == 4 && batch[0].target.word && batch[0].target.word.value().index() == 0 &&
            batch[3].target.word && batch[3].target.word.value().index() == 4,
            "K1 turns crossed a bank boundary");
    received = 0;
    require(turn(2, 0, large, false), "No turn before a filter change");
    ++selected_filter;
    tick(0, "Filter change edited stock");
    require(!received, "Old filter kept a queued edit");
    check_frame(1, hud_page, 1, true);
#endif
    // K4 sweep. Opposite signed movement, zero-detent motion and two steps stay distinct.
    require(edge(13, true) && turn(2, 3, small, false), "K4 sweep start");
    shift = 1;
    require(turn(2, 7, large, false) && edge(13, false), "K4 sweep end");
    shift = 0;
    require(!turn(2, 4, still, false) && !turn(2, 20, large, false) && !turn(1, 0, small, false) &&
            !turn(2, 1, large, false) && !turn(2, 0, nullptr, false), "Unexpected movement reached HUD");
    tick(0, "Sweep edited stock");
    require(received == 4 && batch[0].kind == Event::Kind::Press && batch[1].kind == Event::Kind::Turn &&
            batch[1].track.number() == 3 && batch[1].heldTracks == 4 && batch[1].heldEncoders == 8 &&
            batch[1].movement == -37 && batch[1].detents == 0 && !batch[1].shift &&
            batch[2].shift && batch[2].encoder.value() == opxy::hardware::Encoder::White &&
            batch[2].movement == 1040 && batch[2].detents == 2 && batch[3].kind == Event::Kind::Release,
            "Sweep reordered, rounded or resampled");
    received = 0;
    tick(0, "Idle HUD edited stock");
    require(!received, "Batch replayed");
    require(turn(2, 0, small, true), "Sample-page encoder not routed");
    const auto before = cancellations;
    player_page = 220;
    check_frame(46, player_page, 46);
    require(!turn(2, 0, small, true) && cancellations == before + 1, "Player did not take priority");
    player_page = 0;
    tick(0, "Player handoff edited stock");
    require(!received && !edge(16, false), "Player inherited movement");
    check_frame(1, 0, 1);
    for (u32 m : {1u, 2u}) {
        module = m;
        require(!edge(16, true), "Track press intercepted");
        check_frame(1, hud_page, 1, true);
        require(turn(2, m == 1 ? 35 : 23, small, false) && !turn(2, 35, small, true), "Wrong module mapping");
        tick(0, "Page turn changed stock");
        require(batch[0].target.kind == opxy::track_control::EngineTarget::Kind::Unmapped, "M1 target on M2 or M3");
        require(received == 1 && batch[0].encoder.value() == opxy::hardware::Encoder::White &&
                static_cast<u32>(batch[0].module) == m+1, "M2 or M3 mapping");
        require(!edge(16, false), "Track release intercepted");
    }
    module = 0;
    hide_menu = false;
    require(!edge(16, true), "Track press intercepted");
    check_frame(1, hud_page, 1);
    // One batch at capacity succeeds. The next batch over capacity is cancelled as a whole.
    for (u32 i = 0; i < opxy::track_control::kPanelCapacity; ++i)
        require(turn(2, 0, small, false), "Premature overflow");
    tick(0, "Full queue edited stock");
    require(received == opxy::track_control::kPanelCapacity, "Full batch truncated");
    received = 0;
    auto resetsBefore = cancellations;
    require(edge(13, true), "Missing K4 down");
    for (u32 i = 0; i < opxy::track_control::kPanelCapacity; ++i)
        require(turn(2, 0, large, false), "Overflowing turn leaked to stock");
    tick(0, "Overflow edited stock");
    require(!received && cancellations == resetsBefore + 1, "Partial gesture survived overflow");
    check_frame(1, hud_page, 1);
    require(edge(13, false), "Cancelled release reached stock");
    require(turn(2, 0, small, false) && edge(13, true), "Missing handoff input");
    aux_engines[10] = 43;
    tick(0, "Takeover edited stock");
    require(!received && !visible, "New AUX owner inherited pending edits");
    check_frame(1, 0, 1);
    require(edge(13, false) && !edge(16, false), "Replacement inherited a release");
    require(!edge(16, true), "Missing new track hold");
    check_frame(1, other_hud, 1);
    require(turn(2, 0, small, false), "New provider failed to start clean");
    tick(0, "New AUX owner changed stock");
    require(received == 1 && batch[0].kind == Event::Kind::Turn, "New owner received old input");
    received = 0;
    for (u32 change : {0u, 1u, 2u, 3u, 4u, 5u, 6u}) {
        check_frame(1, other_hud, 1);
        require(edge(13, true) && turn(2, 0, large, false), "Context change precondition");
        if (change == 0) ++pattern[2];
        if (change == 1) ++project_bytes[6];
        if (change == 2) ++module;
        if (change == 3) ++selected;
        if (change == 4) ++engines[2];
        if (change == 5) input_enabled = 0;
        if (change == 6) foreground = 100;
        require(!turn(2, 3, small, false) && edge(13, false), "Stale view still claimed controls");
        if (change == 0) --pattern[2];
        if (change == 1) --project_bytes[6];
        if (change == 2) --module;
        if (change == 3) --selected;
        if (change == 4) --engines[2];
        if (change == 5) input_enabled = 1;
        if (change == 6) foreground = kInstrumentController;
        tick(0, "Stale context edited stock");
        require(!received, "Context change replayed an old edit");
    }
    check_frame(1, other_hud, 1);
    require(edge(13, true) && !edge(16, false) && edge(13, false), "Track-first release leaked");
    require(!edge(16, true), "Track key captured");
    check_frame(1, other_hud, 1);
    require(edge(13, true) && turn(2, 2, small, false), "Reset precondition");
    sdk_control_forget();
    require(edge(13, false) && !edge(16, false) && !received && !visible, "Project reset kept a gesture");
}
#endif

#ifdef OPXY_GUARDED_EDITS
#include "guarded_edits.inc"
#endif
#ifdef OPXY_PERFORMANCE_SOURCES
#include "performance_sources.inc"
#endif
#ifdef OPXY_TEST_PRESET_RECALL
#include "preset_recall.inc"
#endif
int main() {
#ifdef OPXY_TEST_PRESET_RECALL
    preset_test::projectRecall();
    preset_test::workspaceRecall();
    return 0;
#endif
#ifdef OPXY_PRESET_STORAGE
    return preset_test::test();
#endif
#ifdef OPXY_PERFORMANCE_SOURCES
    return checkSources();
#endif
#ifdef OPXY_GUARDED_EDITS
    return checkGuardedEdits();
#endif
    value(0, 1) = 100;
    value(3, 9) = 7;
    plan({{0, 1, 0, 500}});
    tick(0, "Overlay written without a machine");
    require(ticks == 1 && runs == 0 && value(0, 1) == 100 && page_checks == 1, "Stock tick not delegated alone");

    engines[2] = 40;
    // Own track and out-of-range entries are ignored; the later duplicate wins.
    plan({{0, 1, 0, 300}, {2, 0, 0, 9}, {9, 1, 0, 9}, {0, 58, 0, 9}, {0, 1, 0, 500}});
    tick(1, "Overlay not written once per parameter");
    require(runs == 1 && resets == 1 && seen == 100 && value(0, 1) == 500 && value(2, 0) == 0, "Overlay not applied");
    tick(0, "Unchanged overlay rewritten");
    require(seen == 100 && resets == 1, "Machine given the overlay instead of stock's value");

    // Muting the machine's track in the current scene releases its overlays; it
    // still runs and is told. Another scene's mute, or another flag, changes nothing.
    mute_flags(1, 2) = 0x02;
    mute_flags(0, 2) = 0x01;
    tick(0, "Another scene's mute or flag applied");
    require(seen_muted == 0 && value(0, 1) == 500, "Unmuted machine's overlay lost");
    mute_flags(0, 2) = 0x03;
    const u32 muted_runs = runs;
    tick(1, "Muted machine's overlay not released");
    require(seen_muted == 1 && runs == muted_runs + 1 && value(0, 1) == 100, "Muted machine not run or not released");
    project_bytes[6] = 1;
    tick(0, "Overlay written in another scene that mutes the track");
    require(seen_muted == 1 && value(0, 1) == 100, "Scene 2's mute not applied");
    project_bytes[6] = 0;
    mute_flags(0, 2) = 0x01;
    mute_flags(1, 2) = 0;
    tick(1, "Unmuted machine's overlay not written again");
    require(seen_muted == 0 && value(0, 1) == 500, "Unmuted machine's overlay not back");

    // A stock edit under the overlay becomes the value beneath it.
    value(0, 1) = 120;
    tick(1, "Overlay not restored over a stock edit");
    require(seen == 120 && value(0, 1) == 500, "Stock edit not seen");

    // Dropping a parameter restores stock's value; negatives clamp to 0.
    plan({{3, 9, 0, -5}});
    tick(2, "Release and new overlay not written");
    require(value(0, 1) == 120 && value(3, 9) == 0, "Release not restored");

    // A stock write in the same tick as the release is kept.
    value(3, 9) = 11;
    plan({});
    tick(0, "Stock's own write overwritten on release");
    require(value(3, 9) == 11, "Stock write lost");

    // Moving the machine resets it; removing it restores everything.
    plan({{0, 1, 0, 600}});
    tick(1, "Overlay not written");
    engines[2] = 0;
    engines[5] = 40;
    tick(0, "Same overlay rewritten after a move");
    require(resets == 2, "Moved machine not reset");
    engines[5] = 0;
    tick(1, "Overlay not restored when the machine left");
    require(value(0, 1) == 120 && ticks == 13, "Removal not restored");

    // Edits pass through untouched.
    bases[0][5] = 50;
    sdk_param_edit_set(kProject, 0, 5, 70);
    require(sets == 1 && bases[0][5] == 70, "Edit not delegated");
    bases[0][5] = 50;

    engines[2] = 40;
    plan({});
    tick(0, "A returning machine wrote an overlay");

    // The machine's own engine controls arrive as its page shows them.
    value(2, 1) = 50;
    lfo[2][1] = 1000;
    tick(0, "Own LFO wrote an overlay");
    require(seen_own == 1050, "Own LFO not included");

    // Pages show an overlay playing or stopped; other parameters as stock does.
    plan({{0, 1, 0, 500}});
    tick(1, "Overlay not written");
    bases[0][2] = 30;
    value(0, 2) = 40;
    require(sdk_param_shown(kProject, 0, 1, 0) == 500 && sdk_param_shown(kProject, 0, 1, 1) == 500,
            "Overlay not shown");
    require(sdk_param_shown(kProject, 0, 2, 0) == 30 && sdk_param_shown(kProject, 0, 2, 1) == 40,
            "Stock value not shown");
    // Turning an overlaid parameter shows its base value for a while.
    sdk_param_edit_set(kProject, 0, 1, 80);
    for (u32 i = 0; i < kTurnTicks; ++i) {
        require(sdk_param_shown(kProject, 0, 1, 1) == 80, "Turned base not shown");
        tick(i == 0 ? 1 : 0, "Overlay not restored once over the turn");
    }
    require(sdk_param_shown(kProject, 0, 1, 1) == 500, "Overlay not shown after the turn");
    plan({});
    tick(1, "Release not written");

    // Two copies of the machine: neither runs, and its overlay ends as if it
    // had left, until one copy is removed.
    const i32 own = value(0, 1);
    plan({{0, 1, 0, 700}});
    tick(1, "Overlay not written");
    engines[6] = 40;
    require(sdk_control_copies(2) == 2 && sdk_control_copies(6) == 2 && sdk_control_copies(16) == 0,
            "Copies not counted");
    const u32 ran = runs;
    tick(1, "Overlay not released with two copies");
    require(runs == ran && value(0, 1) == own, "Two copies ran");
    engines[6] = 0;
    tick(1, "Overlay not written once one copy is left");
    require(runs == ran + 1 && value(0, 1) == 700 && sdk_control_copies(2) == 1, "Single copy not run again");

    // Each tick carries the time since the last, from the 400 MHz core clock
    // (0 after a reset, at most a second), and the tempo and song position.
    cycles += 400 * 2900;
    ticks96 = 480;
    playing[1] = 1;
    tick(0, "Timing rewrote the overlay");
    require(seen_elapsed == 2900 && seen_bpm == 1200 && seen_ticks == 480 && seen_playing == 1, "Time not given");
    cycles += 400u * 5000000u;
    playing[1] = 0;
    tick(0, "Timing rewrote the overlay");
    require(seen_elapsed == 1000000 && seen_playing == 0, "Elapsed time not capped");
    // A hidden page key pressed on the host's track reaches the machine.
    sdk_synth_queue_page_key(2, 4);
    tick(0, "Page key rewrote the overlay");
    require(seen_key == 4, "Page key not given");
    page_key = 0;

    // What the control passes to its display, for the selected track.
    selected = 2;
    require(sdk_control_display(1) == 77 && sdk_control_display(0) == 0 && sdk_control_display(9) == 0,
            "Display words not kept");

    // Several machines: machine 40 on track 2 and two copies of machine 41,
    // which is not unique, on tracks 4 and 6. Every one runs, each copy with
    // its own state, and each display reads its own track's words.
    plan({{0, 1, 0, 500}});
    tick(1, "Overlay not written");
    const i32 before = value(0, 2);
    engines[4] = 41;
    engines[6] = 41;
    other_count[4] = 1;
    other_script[4][0] = control::Entry{0, 2, 0, 222};
    tick(1, "Second machine's overlay not written");
    require(other_runs[4] == 1 && other_runs[6] == 1 && other_resets[4] == 1 && other_resets[6] == 1 &&
            value(0, 1) == 500 && value(0, 2) == 222, "Machines not run together");
    selected = 6;
    require(sdk_control_display(0) == 106, "Display words not the selected track's");
    selected = 2;
    require(sdk_control_display(1) == 77 && sdk_control_display(0) == 0, "First machine's words lost");
    // Two machines on one parameter: the later track's wins.
    other_count[6] = 1;
    other_script[6][0] = control::Entry{0, 1, 0, 666};
    tick(1, "Contested parameter not written once");
    require(value(0, 1) == 666 && sdk_param_shown(kProject, 0, 1, 1) == 666, "Later track did not win");
    // The later machine gives the parameter up: the earlier one's comes back.
    other_count[6] = 0;
    tick(1, "Earlier overlay not written back");
    require(value(0, 1) == 500, "Earlier machine's overlay not restored");
    // A copy leaving ends its overlay; the others carry on.
    engines[4] = 0;
    tick(1, "Departed copy's overlay not released");
    require(value(0, 2) == before && value(0, 1) == 500, "Departed copy not released alone");
    engines[6] = 0;

    // Without the aux service, aux tracks hold nothing; with it, its entry points answer.
    aux_engines[11] = 40;
    require(opxy::platform::control_engine(11) == 0 && sdk_control_copies(11) == 0, "Aux track held without the service");
    aux_engines[11] = 0;
    sdk_aux.engine = aux_engine;
    sdk_aux.tick = aux_tick;

    // A machine holding an aux track runs there after the instrument tracks,
    // reads its own controls from that track, and counts as a copy as it would
    // on an instrument track.
    engines[2] = 0;
    tick(1, "Overlay not released when the machine left");
    const i32 stock_value = value(0, 1);
    aux_engines[11] = 40;
    value(11, 1) = 33;
    lfo[11][1] = 0;
    plan({{0, 1, 0, 400}, {11, 2, 0, 9}});
    const u32 aux_resets = resets, aux_before = aux_ticks;
    tick(1, "Aux host's overlay not written");
    require(resets == aux_resets + 1 && seen_own == 33 && value(0, 1) == 400 && value(11, 2) == 0 &&
            sdk_control_copies(11) == 1 && aux_ticks == aux_before + 1, "Aux host not run");
    selected = 11;
    require(sdk_control_display(1) == 77, "Aux host's display words not kept");

    // The CV track's own LFO: published in id 25, and shown in place of the shared
    // pair while its LFO is on, for the slot it targets.
    require(sdk_lfo_held_amount(11, 1, 5) == 5, "Nothing published yet, but stock's amount replaced");
    require(sdk_lfo_held_amount(3, 1, 5) == 5, "Another track's amount replaced");
    // The aux service publishes this word; its publisher has its own fixture.
    telemetry25 = 0xab012000;
    require(sdk_lfo_held_amount(11, 1, 5) == 0, "LFO off, but an amount shown");
    cv_lfo_on = 1;
    require(sdk_lfo_held_amount(11, 1, 5) == 0x20000000, "Own amount not shown");
    require(sdk_lfo_held_amount(11, 2, 5) == 0, "Own amount shown on another slot");
    telemetry25 = 0xab02e000;
    require(sdk_lfo_held_amount(11, 2, 5) == -0x20000000, "Negative amount not kept");
    cv_lfo_on = 0;
    engines[2] = 40;
    require(sdk_control_copies(11) == 2 && sdk_control_copies(2) == 2, "Aux and instrument copies not counted");
    tick(1, "Overlay not released with two copies");
    require(value(0, 1) == stock_value, "Two copies ran");
    engines[2] = 0;
    aux_engines[11] = 0;
    tick(0, "Nothing to release");
    require(sdk_control_copies(11) == 0, "Released aux track still counted");

    // A new/load project can reuse the same buffer: discard without touching it.
    aux_engines[11] = 40;
    for (u32 s = 0; s < 3; ++s) mute_flags(s, 11) = 0;
    plan({{0, 1, 0, 1000}}); pass();
    require(value(0, 1) == 1000, "Overlay before the replacement not written");
    sdk_control_forget();
    bases[0][1] = 1234; value(0, 1) = 1234;
    plan({}); pass();
    require(bases[0][1] == 1234 && value(0, 1) == 1234 && applied_count == 0,
            "Old overlay leaked into a replacement project");

    // Locks win: a step's lock on an overlaid parameter plays as written, and the
    // overlay stands aside until stock sets the parameter to something else.
    playing[1] = 1;
    plan({{0, 2, 0, 600}});
    tick(1, "Overlay before the lock not written");
    require(value(0, 2) == 600, "Overlay before the lock not applied");
    sdk_param_step_set(kProject, 0, 2, 250);
    require(value(0, 2) == 250, "Lock not written");
    tick(0, "Overlay written over a lock");
    tick(0, "Overlay written over a held lock");
    require(value(0, 2) == 250, "Lock not heard");
    // A sliding lock writes again: still the lock's.
    sdk_param_step_set(kProject, 0, 2, 260);
    tick(0, "Overlay written over a sliding lock");
    require(value(0, 2) == 260, "Sliding lock not heard");
    // Stock's next step sets the parameter back: the overlay returns.
    value(0, 2) = 40;
    tick(1, "Overlay not back after the lock");
    require(value(0, 2) == 600, "Overlay not restored after the lock");
    // A lock of the overlay's own value is still the lock: released, it stays.
    sdk_param_step_set(kProject, 0, 2, 600);
    tick(0, "Overlay rewritten over a lock of its own value");
    plan({});
    tick(0, "A lock of the overlay's own value rewritten");
    require(value(0, 2) == 600, "Lock of the overlay's value undone");
    // A lock of the track's own value ends a step later; stopping ends any lock.
    bases[0][4] = 90;
    value(0, 4) = 90;
    plan({{0, 4, 0, 700}});
    tick(1, "Overlay not written");
    sdk_param_step_set(kProject, 0, 4, 90);
    tick(0, "Overlay written over a lock of the track's own value");
    require(value(0, 4) == 90, "Lock of the track's own value not heard");
    ticks96 += 24;
    tick(1, "Overlay not back a step after a lock of the track's own value");
    require(value(0, 4) == 700, "Lock of the track's own value held on");
    sdk_param_step_set(kProject, 0, 4, 95);
    tick(0, "Overlay written over a lock");
    playing[1] = 0;
    tick(1, "Overlay not back after stop");
    require(value(0, 4) == 700, "Lock held after stop");
    playing[1] = 1;
    // A lock where no machine overlays plays.
    sdk_param_step_set(kProject, 0, 3, 77);
    require(value(0, 3) == 77, "Lock without an overlay not written");
    plan({});
    tick(1, "Overlay not released after the locks");
    // A value stock set beneath an overlay is what the overlay's release restores,
    // even at the overlay's own value.
    plan({{0, 5, 0, 321}});
    tick(1, "Overlay not written");
    bases[0][5] = 321;
    opxy::platform::control_stock_set(0, 5, 321);
    plan({});
    tick(0, "Release rewrote the loaded value");
    require(value(0, 5) == 321, "Loaded value lost when the overlay was released");

    // Stored writes, from the machine on aux track 12: applied after control()
    // returns, through stock's setter, into the stored value; negatives count as 0.
    // Beneath an overlay of the same parameter, the overlay still plays this tick.
    plan({{0, 5, 0, 700}});
    tick(1, "Overlay not written");
    plan_stored({{0, 5, 0, 444}, {1, 3, 0, -7}});
    sets = 0;
    tick(1, "Overlay not written back over the stored write");
    require(stored_ok[0] && stored_ok[1] && sets == 2, "Stored writes not applied once each");
    require(bases[0][5] == 444 && bases[1][3] == 0 && value(1, 3) == 0, "Stored values not set");
    require(value(0, 5) == 700, "Overlay lost under its own parameter's stored write");
    // It persists: the overlay's release restores the stored write, not what was beneath.
    plan_stored({});
    plan({});
    tick(1, "Release not written");
    require(value(0, 5) == 444 && bases[0][5] == 444, "Stored write lost when the overlay was released");
    sets = 0;
    tick(0, "Stored write written again");
    require(sets == 0 && value(0, 5) == 444, "Stored write repeated");
    // Under a step's lock, only the stored value: the lock plays on, and stays the
    // value beneath an overlay of it.
    playing[1] = 1;
    plan({{0, 7, 0, 640}});
    tick(1, "Overlay not written");
    bases[0][7] = 123;
    check_stored_read = true;
    sdk_param_step_set(kProject, 0, 7, 250);
    plan_stored({{0, 7, 0, 555}});
    sets = 0;
    tick(0, "Overlay written over a lock");
    require(read_value == 123, "Stored read returned the playing lock or queued write");
    require(!last_reader(0, 7, read_value) && read_value == 123, "Read succeeded outside control()");
    require(sets == 0 && bases[0][7] == 555 && value(0, 7) == 250 && lock_holds(0, 7),
            "Stored write played over a lock");
    plan_stored({});
    plan({});
    tick(0, "Release wrote over the lock");
    require(read_value == 555, "Stored read missed the committed value");
    check_stored_read = false;
    require(value(0, 7) == 250, "Lock lost when the overlay was released");
    sdk_control_forget();
    tick(0, "Nothing to write");
    // Out of the table: refused, nothing written.
    plan_stored({{8, 0, 0, 5}, {11, 1, 0, 5}, {0, 58, 0, 5}});
    tick(0, "Refused stored writes wrote");
    require(!stored_ok[0] && !stored_ok[1] && !stored_ok[2] && sets == 0, "Out-of-range stored write accepted");
    // At most store_capacity a tick: the rest are refused.
    stored_script_count = 0;
    for (u32 i = 0; i < control::store_capacity + 1; ++i)
        stored_script[stored_script_count++] = control::Entry{static_cast<opxy::u8>(i % 8),
                                                              static_cast<opxy::u8>(20 + i / 8), 0,
                                                              static_cast<i32>(1000 + i)};
    tick(0, "Stored writes wrote live overlays");
    require(stored_ok[control::store_capacity - 1] && !stored_ok[control::store_capacity] &&
            sets == control::store_capacity && bases[7][21] == 1015 && bases[0][22] == 0,
            "Stored writes not capped");
    // While the machine's track is muted it writes nothing.
    sets = 0;
    plan_stored({{0, 6, 0, 99}});
    mute_flags(0, 11) = 0x02;
    tick(0, "Muted machine wrote");
    require(sets == 0 && bases[0][6] != 99, "Muted machine's stored write applied");
    mute_flags(0, 11) = 0;
    tick(0, "Stored write wrote an overlay");
    require(sets == 1 && bases[0][6] == 99, "Unmuted machine's stored write not applied");
    // Never to its own track: the machine on track 3 writes nothing there.
    plan_stored({});
    tick(0, "Nothing to write");
    aux_engines[11] = 0;
    engines[2] = 40;
    tick(0, "Nothing to write");
    sets = 0;
    const u32 own_before = bases[2][1];
    plan_stored({{2, 1, 0, static_cast<i32>(own_before + 5)}});
    tick(0, "Own-track stored write wrote");
    require(stored_ok[0] && sets == 0 && bases[2][1] == own_before, "Stored write to the machine's own track applied");
    plan_stored({});
    engines[2] = 0;
    aux_engines[11] = 40;
    tick(0, "Nothing to write");
    // While a project loads, no machine runs and nothing is written; the aux
    // service still ticks, for its marks.
    plan({{0, 1, 0, 1500}});
    project_loading = 1;
    const u32 loading_runs = runs, loading_aux = aux_ticks;
    tick(0, "Overlay written while a project loads");
    require(runs == loading_runs && aux_ticks == loading_aux + 1, "Machines ran, or no marks, while a project loads");
    project_loading = 0;
    tick(1, "Overlay not written after the load");
    require(runs == loading_runs + 1 && aux_ticks == loading_aux + 2, "Machines not back after the load");
    plan({});
    tick(1, "Overlay not released");

    // One pass checks a machine's registration a few times at most, however many tracks ask; outside a pass every
    // question is a check; and a machine whose registration went runs no more, from the next pass on.
    ready_checks = 0;
    tick(0, "Nothing to write");
    require(ready_checks >= 1 && ready_checks <= 3, "Registration checked over and over in one pass");
    // Nor does it look up a track's engine more than that; outside a pass every question is a look, so that a track
    // whose engine changed is seen at once.
    for (u32& looks : engine_looks) looks = 0;
    tick(0, "Nothing to write");
    for (u32 track = 0; track < 8; ++track)
        require(engine_looks[track] >= 1 && engine_looks[track] <= 2, "A track's engine looked up over and over in one pass");
    const u32 engine_was = engines[3];
    require(opxy::platform::instrument_engine(3) == engine_was, "Wrong engine");
    engines[3] = 77;
    require(opxy::platform::instrument_engine(3) == 77, "A look kept outside the pass");
    engines[3] = engine_was;
    ready_checks = 0;
    require(opxy::platform::control_ready(sdk_control_machines[0]) && opxy::platform::control_ready(sdk_control_machines[0]) &&
                ready_checks == 2, "A check kept outside the pass");
    const u32 ready_runs = runs;
    ready_now = 0;
    tick(0, "A machine out of place wrote");
    require(runs == ready_runs && !opxy::platform::control_ready(sdk_control_machines[0]), "A machine out of place ran");
    ready_now = 1;
    tick(0, "Nothing to write");
    require(runs == ready_runs + 1, "Machine not back in place");

    // Between two passes, 2.9 ms apart, a tick with nothing waiting runs no machine; one with another track selected or
    // a value stock has set under an overlay runs them at once, and so does the next tick once the time is up.
    plan({{0, 1, 0, 1000}});
    tick(1, "Overlay not written");
    const u32 gated_runs = runs;
    cycles += 400 * 1000;
    sdk_gui_tick();
    require(runs == gated_runs && value(0, 1) == 1000, "Machines ran again within a block");
    value(0, 1) = 1200;
    sdk_gui_tick();
    require(runs > gated_runs && value(0, 1) == 1000, "Stock's value left under an overlay");
    const u32 edited_runs = runs, selected_was = selected_byte;
    sdk_gui_tick();
    require(runs == edited_runs, "Machines ran again within a block");
    selected_byte = selected_was ? 0 : 1;
    sdk_gui_tick();
    require(runs > edited_runs, "Another track's selection waited");
    selected_byte = static_cast<unsigned char>(selected_was);
    sdk_gui_tick();
    const u32 timed_runs = runs;
    cycles += 400 * 2900;
    sdk_gui_tick();
    require(runs > timed_runs, "Machines didn't run once the time was up");
    plan({});
    cycles += 400 * 2900;
    tick(1, "Overlay not released");

    // Passes keep their pace whatever stock's is: as many as the time holds, though stock's ticks never meet it.
    for (u32 period : {700u, 1000u, 1900u, 2400u}) {
        pass();
        const u32 before = runs, count = 5800000 / period;
        for (u32 n = 0; n < count; ++n) { cycles += 400 * period; sdk_gui_tick(); }
        require(runs - before >= 1980 && runs - before <= 2020, "Passes fell behind their time");
    }

    // The selected track's values are never a pass old, with a machine there or not.
    selected_byte = 3;
    pass();
    for (i32 n = 0; n < 8; ++n) {
        value(3, 6) = 2000 + n;
        pass();
        require(input.values[3][6] == 2000 + n, "The selected track's value came late");
    }
    selected_byte = static_cast<unsigned char>(selected_was);

    // Every track's values reach the machines within four passes, however many of stock's ticks lie between two.
    for (u32 between = 0; between < 8; ++between) {
        for (u32 track = 0; track < control::all_tracks; ++track) value(track, 5) = static_cast<i32>(3000 + between * 100 + track);
        for (u32 n = 0; n < 4; ++n) {
            for (u32 idle = 0; idle < between; ++idle) sdk_gui_tick();
            pass();
        }
        for (u32 track = 0; track < control::all_tracks; ++track)
            require(input.values[track][5] == static_cast<i32>(3000 + between * 100 + track), "A track's values never reached the machines");
    }

    // An aux machine's engine on tracks 1-8 runs nothing there and is no copy.
    aux_engines[11] = 0;
    engines[1] = 42;
    const u32 stray_runs = runs;
    tick(0, "Aux machine wrote from an instrument track");
    require(runs == stray_runs && sdk_control_copies(1) == 0 && opxy::platform::control_engine(1) == 0,
            "Aux machine ran on an instrument track");
    const u32 first_resets = resets;
    aux_engines[11] = 42;
    tick(0, "Nothing to write");
    require(runs == stray_runs + 1 && sdk_control_copies(11) == 1, "Aux machine stopped by its engine on track 2");
    // Its first arrival with no load since startup resets it, though it keeps data.
    require(resets == first_resets + 1, "Machine keeping data not reset on its first arrival without a load");
    engines[1] = 0;
    aux_engines[11] = 40;
    tick(0, "Nothing to write");

    // A machine that keeps data with projects is reset before its load, and on
    // arrival only before any load: leaving the track and coming back keeps its
    // state. Others reset on arrival.
    aux_engines[11] = 0;
    tick(0, "Nothing to write");
    sdk_control_forget();
    const u32 load_resets = resets;
    opxy::platform::control_loaded(sdk_control_machines[2]);
    require(resets == load_resets + 1, "Loaded machine not reset before its load");
    aux_engines[11] = 42;
    tick(0, "Nothing to write");
    aux_engines[11] = 0;
    tick(0, "Nothing to write");
    aux_engines[11] = 42;
    tick(0, "Nothing to write");
    require(resets == load_resets + 1 && hosts[11], "Machine keeping data reset on arrival, losing its state");
    aux_engines[11] = 40;
    tick(0, "Nothing to write");
    require(resets == load_resets + 2, "Arriving machine not reset");

    // A track moved to another pattern while stock left the overlay playing gets
    // the new pattern's own value.
    plan({{0, 1, 0, 1700}});
    tick(1, "Overlay not written");
    second_bases[0][1] = 456;
    pattern[0] = 1;
    plan({});
    tick(1, "Stale overlay not replaced on a pattern change");
    require(value(0, 1) == 456, "New pattern's value not played");
    pattern[0] = 0;

    // Loading a project ends every lock.
    sdk_param_step_set(kProject, 0, 4, 95);
    sdk_control_forget();
    require(!lock_holds(0, 4), "Lock kept into another project");

    // Notes: only those in range play, through stock's live note-on.
    aux_engines[11] = 0;
    plan({});
    engines[2] = 40;
    tick(0, "Arrival wrote an overlay");
    notes({{0, 60, 100, 0, 10000}, {8, 60, 100, 0, 10000}, {1, 128, 100, 0, 10000}, {1, 61, 0, 0, 10000},
           {1, 62, 128, 0, 10000}, {1, 63, 100, 0, 0}});
    tick(0, "Notes wrote an overlay");
    require(note_ons == 1 && sounding_count == 1 && sounding[0].track == 0 && sounding[0].pitch == 60 &&
            last_velocity == 100, "Notes out of range played");
    // Each ends after its length, from the core clock.
    notes({});
    cycles += 400 * 4000;
    tick(0, "Held note wrote an overlay");
    require(sounding_count == 1, "Note ended early");
    cycles += 400 * 7000;
    tick(0, "Ending note wrote an overlay");
    require(sounding_count == 0 && note_offs == 1, "Note not ended after its length");
    // Playing a pitch the copy holds ends it first.
    notes({{3, 50, 90, 0, 1000000}});
    tick(0, "Note wrote an overlay");
    tick(0, "Retrigger wrote an overlay");
    require(note_ons == 3 && note_offs == 2 && sounding_count == 1, "Held pitch not ended before playing again");
    // Stopping the sequencer ends every note.
    notes({});
    playing[1] = 1;
    tick(0, "Start wrote an overlay");
    require(sounding_count == 1, "Starting ended a note");
    playing[1] = 0;
    tick(0, "Stop wrote an overlay");
    require(sounding_count == 0, "Stopping did not end the notes");
    // A muted machine plays nothing and ends what it holds.
    notes({{4, 70, 90, 0, 1000000}});
    tick(0, "Note wrote an overlay");
    const u32 ons = note_ons;
    require(sounding_count == 1, "Note before muting not held");
    mute_flags(project_bytes[6], 2) = 0x02;
    notes({{4, 71, 90, 0, 1000000}});
    tick(0, "Muted machine wrote an overlay");
    require(note_ons == ons && sounding_count == 0, "Muted machine played or kept its notes");
    mute_flags(project_bytes[6], 2) = 0;
    // A copy leaving its track ends its notes.
    notes({{4, 70, 90, 0, 1000000}});
    tick(0, "Note wrote an overlay");
    notes({});
    engines[2] = 0;
    tick(0, "Departure wrote an overlay");
    require(sounding_count == 0, "Departed copy's notes kept sounding");
    // No note outlasts the longest length; at most held_capacity sound at once.
    engines[2] = 40;
    notes({{5, 40, 90, 0, 0xffffffffu}});
    tick(0, "Note wrote an overlay");
    notes({});
    cycles += 400u * (control::longest_note_us - 1);
    tick(0, "Long note wrote an overlay");
    require(sounding_count == 1, "Long note ended early");
    cycles += 400u * 2;
    tick(0, "Long note wrote an overlay");
    require(sounding_count == 0, "Note outlasted the longest length");
    for (u32 round = 0; round < 2; ++round) {
        note_script_count = control::note_capacity;
        for (u32 i = 0; i < control::note_capacity; ++i)
            note_script[i] = control::Note{static_cast<opxy::u8>(i % 8), static_cast<opxy::u8>(round * 32 + i), 90, 0,
                                           1000000};
        tick(0, "Notes wrote an overlay");
    }
    require(sounding_count == control::held_capacity, "Held notes not bounded");
    notes({});
    playing[1] = 1;
    tick(0, "Start wrote an overlay");
    playing[1] = 0;
    tick(0, "Stop wrote an overlay");
    require(sounding_count == 0, "Bounded notes not ended");
    // The keyboard and sequencer keep 18 of stock's 50 entries.
    others = 20;
    table_count = 20;
    note_script_count = control::note_capacity;
    for (u32 i = 0; i < control::note_capacity; ++i)
        note_script[i] = control::Note{static_cast<opxy::u8>(i % 8), static_cast<opxy::u8>(i), 90, 0, 1000000};
    tick(0, "Notes wrote an overlay");
    require(sounding_count == 12, "Notes took the keyboard's and sequencer's entries");
    notes({});
    playing[1] = 1;
    tick(0, "Start wrote an overlay");
    playing[1] = 0;
    tick(0, "Stop wrote an overlay");
    require(sounding_count == 0, "Table-bounded notes not ended");
    others = 0;
    table_count = 0;
    // A project load ends the old project's notes on the first tick after it,
    // even where the new project has no machine.
    notes({{6, 64, 90, 0, 1000000}});
    tick(0, "Note wrote an overlay");
    notes({});
    require(sounding_count == 1, "Note before the load not held");
    project_loading = 1;
    sdk_control_forget();
    require(sounding_count == 1, "Notes ended while the project loads");
    engines[2] = 0;
    tick(0, "Loading wrote an overlay");
    require(sounding_count == 1, "Notes ended while the project loads");
    project_loading = 0;
    tick(0, "Load wrote an overlay");
    require(sounding_count == 0, "The old project's notes kept sounding");
    engines[2] = 40;
    tick(0, "Arrival wrote an overlay");

    // Own turns: while the copy asks, its track's detents edit nothing and
    // reach it next tick, one direction each; other tracks' pass to stock.
    const i32 up[3] = {3, 1, 0}, down[3] = {-2, 1, 0}, still[3] = {0, 0, 0}, fast[3] = {30, 3, 1},
              wild[3] = {-90, -40, 1};
    require(!sdk_control_turn_offer(2, 5, up), "Turn taken before the copy asked");
    own_turns = 1;
    shift = 1;
    tick(0, "Own turns wrote an overlay");
    require(seen_shift == 1, "Shift not given");
    require(sdk_control_turn == sdk_control_turn_offer, "Turn hooks not given the control service's offer");
    require(sdk_control_turn_offer(2, 5, up) && sdk_control_turn_offer(2, 1, down) &&
            sdk_control_turn_offer(2, 1, still) && sdk_control_turn_offer(2, 3, fast) &&
            sdk_control_turn_offer(2, 3, wild), "Own turn not taken");
    require(!sdk_control_turn_offer(3, 5, up) && !sdk_control_turn_offer(2, 8, up), "Another track's turn taken");
    tick(0, "Own turns wrote an overlay");
    require(seen_turn_count == 4 && seen_turns[0].slot == 5 && seen_turns[0].direction == 1 &&
            seen_turns[1].slot == 1 && seen_turns[1].direction == -1 && seen_turns[2].slot == 3 &&
            seen_turns[2].direction == 3 && seen_turns[3].direction == -8, "Own turns not given");
    tick(0, "Own turns wrote an overlay");
    require(seen_turn_count == 0, "Own turns given twice");
    // A project load hands the encoders back to stock until the copy asks again.
    sdk_control_forget();
    require(!sdk_control_turn_offer(2, 5, up), "Turn taken during a load");
    tick(0, "Own turns wrote an overlay");
    require(sdk_control_turn_offer(2, 5, up), "Own turn not taken after the load");
    tick(0, "Own turns wrote an overlay");
    require(seen_turn_count == 1, "Own turn after the load not given");
    own_turns = 0;
    shift = 0;
    tick(0, "End of own turns wrote an overlay");
    require(!sdk_control_turn_offer(2, 5, up) && seen_shift == 0, "Turn taken after the copy stopped asking");
    engines[2] = 0;
    tick(0, "Nothing to release");
    // A different AUX machine on CV stores both packed Shift words through stock.
    aux_engines[11] = 42;
    value(0, 36) = 10;
    value(0, 37) = 20;
    plan_stored({{0, 36, 0, 101}, {0, 37, 0, 202}});
    const u32 before_shift_sets = sets;
    tick(0, "A foreign AUX store used the live-only writer");
    require(sets == before_shift_sets + 2, "A foreign AUX machine bypassed the stock Shift setter");
    require(base(0, 36) == 101 && value(0, 36) == 101 &&
            base(0, 37) == 202 && value(0, 37) == 202, "Stored and live Shift words disagree");
    playing[1] = 1;
    sdk_param_step_set(kProject, 0, 36, 555);
    plan_stored({{0, 36, 0, 333}});
    const u32 before_locked_set = sets;
    tick(0, "A foreign AUX store overwrote a playing Shift lock");
    require(sets == before_locked_set && base(0, 36) == 333 && value(0, 36) == 555,
            "A locked Shift store must change only the saved word");
    plan_stored({});
    aux_engines[11] = 0;
    tick(0, "Ending stored Shift checks wrote an overlay");
    // Input events reach only the selected subscribed aux machine, in order;
    // rapid presses are preserved between GUI ticks and overflow is explicit.
    plan({});
    aux_engines[11] = 42;
    selected = 11;
    tick(0, "Preparing live input wrote an overlay");
    require(sdk_control_activity != nullptr, "Input receiver not installed");
    sdk_control_activity(11, 53, 91, true);
    sdk_control_activity(11, 53, 0, false);
    sdk_control_activity(11, 54, 76, true);
    sdk_control_activity(0, 55, 80, true);
    sdk_control_activity(11, 128, 80, true);
    tick(0, "Live input wrote an overlay");
    require(seen_note_count == 3 && !seen_note_overflow, "Live input count wrong");
    require(seen_notes[0].pitch == 53 && seen_notes[0].velocity == 91 && seen_notes[0].pressed &&
            seen_notes[1].pitch == 53 && !seen_notes[1].pressed &&
            seen_notes[2].pitch == 54 && seen_notes[2].pressed, "Live input order wrong");
    tick(0, "Empty input wrote an overlay");
    require(!seen_note_count && !seen_note_overflow, "Events repeated on next tick");
    for (u32 i = 0; i < control::input_note_capacity + 1; ++i) sdk_control_activity(11, i, 99, true);
    tick(0, "Full input wrote an overlay");
    require(seen_note_count == control::input_note_capacity && seen_note_overflow, "Overflow not reported");
    sdk_control_activity(11, 60, 99, true);
    sdk_control_forget();
    tick(0, "Project reset wrote an overlay");
    require(!seen_note_count, "Project reset kept old input");
    sdk_control_activity(11, 60, 99, true);
    selected = 2;
    tick(0, "Switching selection wrote an overlay");
    require(!seen_note_count, "Unselected aux machine received input");
    selected = 11;
    route_choice = 3;
    register_screen = true;
    tick(0, "Starting route wrote an overlay");
    require(sdk_instrument_screen, "Live note routing prevented AUX display registration");
    sdk_control_activity(11, 60, 90, true);
    tick(0, "Routing press wrote an overlay");
    require(sounding_count == 1 && sounding[0].track == 2 && sounding[0].pitch == 60, "Press not routed");
    cycles += 400000000;
    tick(0, "Holding routed note wrote an overlay");
    require(sounding_count == 1, "Routed note expired");
    sdk_control_activity(11, 60, 0, false);
    register_screen = false;
    tick(0, "Routing release wrote an overlay");
    require(!sdk_instrument_screen && decisions == 1 && decision_track == 0,
            "Routed release kept a withdrawn AUX display");
    require(sounding_count == 0, "Release not routed");
    sdk_control_activity(11, 61, 90, true);
    tick(0, "Routing second press wrote an overlay");
    route_choice = 4;
    tick(0, "Changing route wrote an overlay");
    require(sounding_count == 0, "Route change left note sounding");
    sdk_control_activity(11, 62, 90, true);
    tick(0, "Routing third press wrote an overlay");
    selected = 2;
    tick(0, "Changing selection wrote an overlay");
    require(sounding_count == 0, "Selection change left note sounding");
    selected = 11;
    sdk_control_activity(11, 63, 90, true);
    tick(0, "Routing fourth press wrote an overlay");
    for (u32 i = 0; i <= control::input_note_capacity; ++i) sdk_control_activity(11, i, 90, true);
    tick(0, "Overflow wrote an overlay");
    require(sounding_count == 0, "Overflow left note sounding");
    route_choice = 0;

    // Replace the controller between a GUI tick and the next Shift turn on CV.
    aux_engines[11] = 40;
    own_turns = shift = 1;
    tick(0, "Claiming the AUX encoders wrote an overlay");
    require(sdk_control_turn_offer(11, 0, up), "AUX owner missed its own turn");
    aux_engines[11] = 42;
    require(!sdk_control_turn_offer(11, 1, down), "Old owner swallowed the replacement's Shift turn");
    tick(0, "Replacing the AUX controller wrote an overlay");
    require(seen_shift && seen_turn_count == 0, "A turn leaked into the replacement's first tick");
    require(sdk_control_turn_offer(11, 1, down), "Replacement could not claim its own encoders");
    tick(0, "Turning the replacement's encoder wrote an overlay");
    require(seen_turn_count == 1 && seen_turns[0].slot == 1 && seen_turns[0].direction == -1,
            "Replacement did not receive its own turn");
    // A unique controller loses its claim if a second copy appears. Even if
    // that copy departs before the tick, the old queue and claim have expired.
    aux_engines[11] = 0;
    engines[2] = 40;
    tick(0, "Claiming the instrument encoders wrote an overlay");
    require(sdk_control_turn_offer(2, 0, up), "Instrument owner missed its own turn");
    engines[3] = 40;
    require(!sdk_control_turn_offer(2, 0, up), "Duplicate unique controller took a turn");
    engines[3] = 0;
    require(!sdk_control_turn_offer(2, 0, up), "Expired claim resumed before the controller ran");
    tick(0, "Renewing the claim wrote an overlay");
    require(seen_turn_count == 0 && sdk_control_turn_offer(2, 2, up), "Controller failed to renew a clean claim");
    project_loading = 1;
    require(!sdk_control_turn_offer(2, 0, up), "Controller took a turn during project load");
    project_loading = 0;

    // A page whose keyboard plays an instrument track (play_keys_on): the key plays there and the page sees its
    // press and release too.
    engines[2] = 0;
    aux_engines[11] = 40;
    selected = 11;
    selected_byte = 11;
    play_keys = 1 + 3;
    tick(0, "Keyboard page wrote an overlay");
    require(sdk_control_key_offer(11, 60, 1, nullptr) == (0x100u | 3), "The key isn't played on the asked track");
    tick(0, "Keyboard page wrote an overlay");
    require(seen_key_count == 1 && seen_keys[0].pitch == 60 && seen_keys[0].pressed == 1 && seen_keys[0].position == 7,
            "The page didn't see the press");
    require(sdk_control_key_offer(11, 60, 0, nullptr) == (0x100u | 3), "The release isn't played on the asked track");
    tick(0, "Keyboard page wrote an overlay");
    require(seen_key_count == 1 && seen_keys[0].pitch == 60 && seen_keys[0].pressed == 0, "The page didn't see the release");
    tick(0, "Keyboard page wrote an overlay");
    require(seen_key_count == 0, "A key seen twice");
    linked_keyboard = true;
    own_octave = 1;
    play_keys = 3;
    octaves[2] = -2;
    tick(0, "Read track 3 octave");
    const u32 held = 0x102u | (37u << 16);
    require(!octave_writes && sdk_control_key_offer(11, 60, 1, nullptr) == held, "Inherit track 3 without writing");
    octave_delta = 1;
    tick(0, "Step instrument octave");
    tick(0, "No repeated edit");
    require(octave_writes == 1 && octaves[2] == -1 && shown_octave == -1, "Shared octave and popup");
    require(sdk_control_key_offer(11, 61, 1, nullptr) == (0x102u | (50u << 16)), "Next key follows octave edit");
    octaves[2] = 1;
    tick(0, "Instrument changed octave");
    require(sdk_control_key_offer(11, 62, 1, nullptr) == (0x102u | (75u << 16)), "Follow instrument changes");
    play_keys = 5;
    octave_delta = -1;
    tick(0, "New source with two-octave steps");
    require(sdk_control_key_offer(11, 63, 1, nullptr) == (0x104u | (40u << 16)), "Read effective two-octave pitch");
    require(shown_octave == -1 && octaves[2] == 1 && octave_writes == 2, "No edits on previous source");
    require(sdk_control_key_offer(11, 60, 0, nullptr) == held &&
            sdk_control_key_offer(11, 61, 0, nullptr) == (0x102u | (50u << 16)) &&
            sdk_control_key_offer(11, 62, 0, nullptr) == (0x102u | (75u << 16)) &&
            sdk_control_key_offer(11, 63, 0, nullptr) == (0x104u | (40u << 16)), "Held pitches follow original press");
    linked_keyboard = false;
    own_octave = 0;
    play_keys = 4;
    preview_octaves = 1;
    tick(0, "Transpose wrote an overlay");
    const u32 high = 0x103u | (73u << 16);
    require(sdk_control_key_offer(11, 60, 1, nullptr) == high, "C4 should sound as C5");
    preview_octaves = -1;
    play_keys = 1 + 2;
    tick(0, "Transpose wrote an overlay");
    const u32 low = 0x102u | (50u << 16);
    require(sdk_control_key_offer(11, 61, 1, nullptr) == low, "C#4 should sound as C#3");
    play_keys = 0;
    preview_octaves = 0;
    tick(0, "Keyboard page wrote an overlay");
    require(sdk_control_key_offer(11, 60, 0, nullptr) == high && sdk_control_key_offer(11, 61, 0, nullptr) == low,
            "Releases must follow the original pitch and track after page changes");
    tick(0, "Keyboard page wrote an overlay");
    require(sdk_control_key_offer(11, 61, 1, nullptr) == 0, "A plain page took the key");
    tick(0, "Keyboard page wrote an overlay");
    require(seen_key_count == 0, "A plain page saw the key");

    // MIDI-in (an event) for another track stays with stock, and ends only its own source's notes.
    const unsigned char midi_3[8] = {0x92, 60, 90}, midi_12[8] = {0x9b, 60, 90};
    play_keys = 1 + 3;
    tick(0, "Keyboard page wrote an overlay");
    require(sdk_control_key_offer(2, 60, 1, midi_3 + 4) == 0, "The page took another track's MIDI note");
    require(sdk_control_key_offer(11, 60, 1, nullptr) == (0x100u | 3), "The key isn't played on the asked track");
    require(sdk_control_key_offer(2, 60, 0, midi_3 + 4) == 0, "The key's press swallowed another track's MIDI release");
    require(sdk_control_key_offer(11, 60, 0, nullptr) == (0x100u | 3), "A MIDI release ended the key");
    require(sdk_control_key_offer(11, 60, 1, midi_12 + 4) == (0x100u | 3), "MIDI on the page's own track isn't its keyboard");
    require(sdk_control_key_offer(11, 60, 0, nullptr) == 0, "A key's release ended a MIDI note");
    require(sdk_control_key_offer(3, 60, 0, midi_12 + 4) == (0x100u | 3), "A MIDI release lost its press on a track change");
    play_keys = 0;
    tick(0, "Keyboard page wrote an overlay");
    tick(0, "Keyboard page wrote an overlay");

    // Input::page_shown: the page's track selected on the instrument/aux screen; another track or screen is not.
    require(seen_page_shown == 1, "The shown page wasn't told");
    selected_byte = 3;
    tick(0, "Hidden page wrote an overlay");
    require(seen_page_shown == 0, "A page told it shows while another track is selected");
    selected_byte = 11;
    screen_word = 5;
    tick(0, "Hidden page wrote an overlay");
    require(seen_page_shown == 0, "A page told it shows under another screen");
    screen_word = 0;
    tick(0, "Shown page wrote an overlay");
    require(seen_page_shown == 1, "The page shown again wasn't told");

    // Aux 4 owns the same step strip as an instrument. A change of screen
    // must not send the release of an owned step to the stock sequencer.
    {
        screen_word = 1;
        return_ask = 1;
        tick(0, "Aux 4 step claim wrote an overlay");
        opxy::u16 strip[72] = {};
        sdk_step_lights(0, strip);
        require(strip[60] == 152 && strip[61] == 0x4c00 && strip[62] == 0x7f00, "Aux 4 step colors");
        const u32 down[] = {62, 127, 0, 0}, up[] = {62, 0, 0, 0};
        require(sdk_control_record_key(down), "Aux 4 lost step press");
        screen_word = 5;
        strip[62] = 73;
        sdk_step_lights(0, strip);
        require(strip[62] == 73, "Hidden Aux 4 changed lights");
        require(sdk_control_record_key(up), "Aux 4 leaked step release");
        tick(0, "Leaving Aux 4 wrote an overlay");
        require(seen_key_count == 2 && seen_keys[0].position == control::step_key_position + 6 &&
                seen_keys[0].pressed && !seen_keys[1].pressed, "Aux 4 step delivery");
        require(!sdk_control_record_key(down), "Hidden Aux 4 took a stock step");
        screen_word = 1;
        require(!sdk_control_record_key(up), "Aux 4 took a stock release");
        return_ask = 0;
        tick(0, "Aux 4 step release wrote an overlay");
        require(!sdk_control_record_key(down) && !sdk_control_record_key(up), "Aux 4 kept unclaimed steps");
        screen_word = 0;
        led_calls = 0;
        const u32 m1[] = {6, 127, 0, 0}, release[] = {6, 0, 0, 0};
        own_page = 3;
        screen_word = 1;
        tick(0, "Aux 4 page claim wrote an overlay");
        shift = 1;
        require(sdk_control_record_key(m1) && sdk_control_record_key(release), "Aux 4 missed mixer key");
        shift = 0;
        own_page = 1;
        tick(0, "Aux 4 mixer wrote an overlay");
        require(seen_key == 1 && seen_shift, "Aux 4 lost a short Shift + M1");
        shift = 1;
        require(!sdk_control_record_key(m1) && !sdk_control_record_key(release), "Aux 4 blocked the chooser");
        shift = 0;
        require(sdk_control_record_key(m1), "Aux 4 missed M1");
        tick(0, "Aux 4 held M1");
        require(seen_held == 1 && seen_key == 1, "M1 hold missing");
        tick(0, "Aux 4 sustained M1");
        require(seen_held == 1 && !seen_key, "M1 repeated");
        require(sdk_control_record_key(release), "Aux 4 missed M1 release");
        own_page = screen_word = 0;
        tick(0, "Aux 4 released page keys");
        require(!seen_held, "M1 stayed held");
    }

    // Track keys (own_track_keys): a plain double press of a key goes to stock (the page is left); with Shift held,
    // or on a key the page keeps (keep_double_press), both presses stay with the page.
    own_track = 1;
    shift = 0;
    keep_double_mask = 1u << 6;
    tick(0, "Track key page wrote an overlay");
    const u32 key3_down[2] = {16, 1}, key3_up[2] = {16, 0}, key7_down[2] = {20, 1}, key7_up[2] = {20, 0};
    require(sdk_control_track_key(key3_down) == 1 && sdk_control_track_key(key3_up) == 1, "Track key 3 not taken");
    milliseconds += 100;
    require(sdk_control_track_key(key3_down) == 0 && sdk_control_track_key(key3_up) == 0,
            "A plain double press stayed with the page");
    milliseconds += 1000;
    tick(0, "Track key page wrote an overlay");
    require(seen_key_count == 2 && seen_keys[0].position == control::track_key_position + 2 && seen_keys[0].pressed == 1 &&
            seen_keys[1].pressed == 0, "The page didn't get the first press of a double press");
    shift = 1;
    for (u32 n = 0; n < 3; ++n) {
        require(sdk_control_track_key(key3_down) == 1 && sdk_control_track_key(key3_up) == 1,
                "A Shift + track key double press left the page");
        milliseconds += 100;
    }
    shift = 0;
    // A plain press right after Shift presses is a first press, not the second of a double press.
    require(sdk_control_track_key(key3_down) == 1 && sdk_control_track_key(key3_up) == 1,
            "A plain press after Shift presses left the page");
    milliseconds += 1000;
    for (u32 n = 0; n < 3; ++n) {
        require(sdk_control_track_key(key7_down) == 1 && sdk_control_track_key(key7_up) == 1,
                "A kept key's double press left the page");
        milliseconds += 100;
    }
    tick(0, "Track key page wrote an overlay");
    require(seen_key_count == 14 && seen_keys[2].shift == 1 && seen_keys[6].shift == 0 &&
            seen_keys[8].position == control::track_key_position + 6, "The page missed kept presses");
    // a shorter double press window (double_press_ms): a second press after it stays with the
    // page, one within it goes to stock.
    double_ms_ask = 200;
    tick(0, "Track key page wrote an overlay");
    milliseconds += 1000;
    require(sdk_control_track_key(key3_down) == 1 && sdk_control_track_key(key3_up) == 1, "Track key 3 not taken");
    milliseconds += 250;
    require(sdk_control_track_key(key3_down) == 1 && sdk_control_track_key(key3_up) == 1,
            "A second press after the page's window left the page");
    milliseconds += 150;
    require(sdk_control_track_key(key3_down) == 0 && sdk_control_track_key(key3_up) == 0,
            "A second press within the page's window stayed with the page");
    double_ms_ask = 0;
    milliseconds += 1000;
    tick(0, "Track key page wrote an overlay");
    // leave_by_key: stock's press of that track key after control(), its release next tick.
    handled_count = 0;
    leave_ask = 1 + 1;
    tick(0, "Track key page wrote an overlay");
    leave_ask = 0;
    require(handled_count == 1 && handled[0][0] == 15 && handled[0][1] == 0x7f, "A leave's press not handed to stock");
    tick(0, "Track key page wrote an overlay");
    require(handled_count == 2 && handled[1][0] == 15 && handled[1][1] == 0, "A leave's release not handed to stock");
    tick(0, "Track key page wrote an overlay");
    require(handled_count == 2, "A leave handed on twice");
    handled_count = 0;
    // A Tape mixer exit has an instrument destination even on the aux bank.
    return_ask = 1;
    leave_ask = 2;
    screen_word = 1;
    tick(0, "Aux return");
    leave_ask = 0;
    require(handled_count == 1 && handled[0][0] == 2 && handled[0][1], "Missing instrument bank press");
    selected_byte = 3;
    screen_word = 0;
    tick(0, "Aux bank release");
    tick(0, "Instrument key release");
    require(handled_count == 4 && handled[1][0] == 2 && !handled[1][1] &&
            handled[2][0] == 15 && handled[2][1] && handled[3][0] == 15 && !handled[3][1],
            "Aux return missed the instrument key");
    return_ask = handled_count = 0;
    // Hidden, the page takes no track key.
    selected_byte = 3;
    tick(0, "Hidden page wrote an overlay");
    require(sdk_control_track_key(key7_down) == 0 && sdk_control_track_key(key7_up) == 0, "A hidden page took a track key");
    selected_byte = 11;
    own_track = keep_double_mask = 0;

    // The aux key on an aux page that takes the track keys: back to the last aux track that leaves them to stock.
    const u32 aux_down[4] = {3, 0x7f, 0, 0}, aux_up[4] = {3, 0, 0, 0};
    screen_word = 1;
    selected_byte = 11;
    tick(0, "Aux page without the track keys");
    require(!sdk_control_record_key(aux_down) && !sdk_control_record_key(aux_up), "The aux key is stock's by default");
    last_aux = previous_aux = control::tracks;
    own_track = 1;
    for (u32 i = 0; i < 3; ++i) tick(0, "Aux page with the track keys");
    shift = 1;
    require(!sdk_control_record_key(aux_down) && !sdk_control_record_key(aux_up), "Shift + the aux key is stock's");
    shift = 0;
    for (u32 screen : {0u, 5u, 7u, 8u, 9u}) {
        screen_word = screen;
        require(!sdk_control_record_key(aux_down) && !sdk_control_record_key(aux_up), "Aux key taken on another screen");
    }
    screen_word = 1;
    // No other aux track selected yet: Brain, pressed and released once each.
    handled_count = 0;
    require(sdk_control_record_key(aux_down) && sdk_control_record_key(aux_down), "Aux key press and repeat");
    tick(0, "Leave for Brain");
    require(handled_count == 1 && handled[0][0] == 14 && handled[0][1] == 0x7f, "The first aux track without a history");
    selected_byte = 8;
    require(sdk_control_record_key(aux_up), "Its release must not reach the destination");
    tick(0, "Release Brain's key");
    require(handled_count == 2 && handled[1][0] == 14 && !handled[1][1], "Released once");
    tick(0, "On Brain");
    require(!sdk_control_record_key(aux_down) && !sdk_control_record_key(aux_up), "The aux key is stock's elsewhere");
    // With one selected before: that one. An instrument in between changes nothing.
    selected_byte = 15;
    tick(0, "Aux 8");
    screen_word = 0;
    selected_byte = 5;
    tick(0, "An instrument");
    screen_word = 1;
    selected_byte = 11;
    tick(0, "Back on the page");
    handled_count = 0;
    require(sdk_control_record_key(aux_down) && sdk_control_record_key(aux_up), "Aux key tap");
    tick(0, "Leave for aux 8");
    selected_byte = 15;
    tick(0, "Release it");
    require(handled_count == 2 && handled[0][0] == 21 && handled[1][0] == 21 && !handled[1][1], "The last aux track");
    // Another screen, or a project load, before the tick cancels it; a new project forgets the history.
    selected_byte = 11;
    tick(0, "Back on the page");
    handled_count = 0;
    require(sdk_control_record_key(aux_down) && sdk_control_record_key(aux_up), "Aux key tap");
    screen_word = 7;
    tick(0, "Another screen");
    screen_word = 1;
    tick(0, "Back on the page");
    require(!handled_count, "No track key into another screen");
    sdk_control_forget();
    for (u32 i = 0; i < 3; ++i) tick(0, "Back on the page");
    require(sdk_control_record_key(aux_down) && sdk_control_record_key(aux_up), "Aux key tap");
    tick(0, "Leave for Brain");
    selected_byte = 8;
    tick(0, "Release it");
    require(handled_count == 2 && handled[0][0] == 14, "A new project starts from Brain");
    // Back and forth, the page's own first tick (before it asks for the track keys) included.
    for (u32 round = 0; round < 3; ++round) for (u32 from : {9u, 14u}) {
        selected_byte = from;
        tick(0, "Another aux track");
        own_track = 0;
        selected_byte = 11;
        tick(0, "The page before its first overlay");
        own_track = 1;
        tick(0, "The page");
        handled_count = 0;
        require(sdk_control_record_key(aux_down) && sdk_control_record_key(aux_up), "Aux key tap");
        tick(0, "Go back");
        selected_byte = from;
        tick(0, "Release it");
        require(handled_count == 2 && handled[0][0] == 14 + from - 8, "Back to the aux track before");
    }
    // The player key on an aux page: stock's, and for the instrument track the page's keyboard plays.
    const u32 player_down[4] = {22, 0x7f, 0, 0}, player_up[4] = {22, 0, 0, 0};
    selected_byte = 11;
    play_keys = own_track = 0;
    tick(0, "A page with its own keyboard");
    handled_count = selections = 0;
    require(!sdk_control_record_key(player_down) && !sdk_control_record_key(player_up) && !selections && selected_byte == 11,
            "Without play_keys_on the aux track keeps the player key");
    play_keys = 1 + 4;
    tick(0, "A page playing track 5");
    require(!sdk_control_record_key(player_up) && !selections, "A release selects nothing");
    for (u32 screen : {5u, 7u, 8u, 9u}) {
        screen_word = screen;
        require(!sdk_control_record_key(player_down) && !selections, "The player key moved another screen's track");
    }
    screen_word = 1;
    require(!sdk_control_record_key(player_down) && selections == 1 && selected_byte == 4 && !handled_count,
            "The player key didn't go to stock with the played track selected");
    screen_word = 8;
    require(!sdk_control_record_key(player_down) && !sdk_control_record_key(player_up) && selections == 1,
            "A second press on the player page is stock's");
    // With Shift its page opens first, unshifted, under stock's list.
    screen_word = 1;
    selected_byte = 11;
    tick(0, "Back on the page");
    shift = 1;
    handled_count = 0;
    require(!sdk_control_record_key(player_down) && selections == 2 && selected_byte == 4 && shift == 1, "Shift + player");
    require(handled_count == 2 && handled[0][0] == 22 && handled[0][1] == 0x7f && !handled[0][4] &&
            handled[1][0] == 22 && !handled[1][1], "The player page under the list");
    shift = play_keys = 0;
    selected_byte = 11;
    handled_count = own_track = screen_word = 0;
    tick(0, "Reset navigation");

    // Play (own_play_key): taken while asked for, press and release, and stock never sees it; not asked, stock's.
    const u32 play_down[4] = {51, 0x7f, 0, 0}, play_up[4] = {51, 0, 0, 0};
    tick(0, "Play page wrote an overlay");
    require(sdk_control_record_key(play_down) == 0 && sdk_control_record_key(play_up) == 0, "Play taken unasked");
    own_play = 1;
    tick(0, "Play page wrote an overlay");
    require(sdk_control_record_key(play_down) == 1, "Play's press not taken");
    own_play = 0;
    tick(0, "Play page wrote an overlay");
    require(seen_key_count == 1 && seen_keys[0].position == control::play_key_position && seen_keys[0].pressed == 1,
            "The page didn't get Play's press");
    require(sdk_control_record_key(play_up) == 1, "Play's release went to stock after its press was taken");
    tick(0, "Play page wrote an overlay");
    require(seen_key_count == 1 && seen_keys[0].pressed == 0, "The page didn't get Play's release");
    require(handled_count == 0, "A taken Play reached stock");
    // own_play_key 2 only watches: the page gets the press and release (Shift held too) and stock still gets both.
    own_play = 2;
    tick(0, "Play page wrote an overlay");
    shift = 1;
    require(sdk_control_record_key(play_down) == 0 && sdk_control_record_key(play_down) == 0,
            "A watched Play's press (or its repeat) kept from stock");
    own_play = 0;   // the release still reaches the page that watched the press
    tick(0, "Play page wrote an overlay");
    require(seen_key_count == 1 && seen_keys[0].position == control::play_key_position && seen_keys[0].pressed == 1 &&
            seen_keys[0].shift == 1, "The page didn't see a watched Play with Shift held");
    require(sdk_control_record_key(play_up) == 0, "A watched Play's release kept from stock");
    tick(0, "Play page wrote an overlay");
    require(seen_key_count == 1 && seen_keys[0].pressed == 0, "The page didn't see a watched Play's release");
    shift = 0;
    require(sdk_control_record_key(play_down) == 0 && sdk_control_record_key(play_up) == 0, "Play watched unasked");
    tick(0, "Play page wrote an overlay");
    require(seen_key_count == 0, "An unwatched Play reached the page");
    // Overlay::play: stock's key handler gets a Play press after the tick, its release the next tick.
    play_request = 1;
    tick(0, "Play request wrote an overlay");
    play_request = 0;
    require(handled_count == 1 && handled[0][0] == 51 && handled[0][1] == 0x7f && handled[0][2] == 3 &&
            handled[0][3] == 77, "Play's press not handed to stock");
    tick(0, "Play request wrote an overlay");
    require(handled_count == 2 && handled[1][0] == 51 && handled[1][1] == 0, "Play's release not handed to stock");
    tick(0, "Play request wrote an overlay");
    require(handled_count == 2 && playing[1] == 1, "Play handed to stock twice, or the sequencer didn't start");
    milliseconds += 1000;
    tick(0, "Play request wrote an overlay");
    require(handled_count == 2 && seen_play_refused == 0, "Play pressed again once the sequencer played");

    // Overlay::play with Shift held: stock is handed an unshifted Play (stock ignores a shifted one), and Shift is
    // held again after it.
    playing[1] = 0;
    handled_count = 0;
    shift = 1;
    play_request = 1;
    tick(0, "Play request wrote an overlay");
    play_request = 0;
    require(handled_count == 1 && handled[0][0] == 51 && handled[0][1] == 0x7f && handled[0][4] == 0 && shift == 1,
            "Play not handed to stock unshifted while Shift is held");
    require(playing[1] == 1, "The sequencer didn't start with Shift held");
    tick(0, "Play request wrote an overlay");
    require(handled_count == 2 && handled[1][1] == 0 && handled[1][4] == 0 && shift == 1, "Play's release not unshifted");
    shift = 0;

    // A Play stock ignores is pressed again play_retry_ms later, while the sequencer isn't playing.
    playing[1] = 0;
    handled_count = 0;
    refused_presses = 1;
    play_request = 1;
    tick(0, "Play request wrote an overlay");
    play_request = 0;
    tick(0, "Play request wrote an overlay");
    require(handled_count == 2 && playing[1] == 0, "Play's first press and release not handed to stock");
    milliseconds += control::play_retry_ms - 1;
    tick(0, "Play request wrote an overlay");
    require(handled_count == 2, "Play pressed again too soon");
    milliseconds += 1;
    tick(0, "Play request wrote an overlay");
    require(handled_count == 3 && handled[2][0] == 51 && handled[2][1] == 0x7f && playing[1] == 1,
            "An ignored Play not pressed again");
    tick(0, "Play request wrote an overlay");
    require(handled_count == 4 && handled[3][1] == 0, "The second Play's release not handed to stock");
    milliseconds += 1000;
    tick(0, "Play request wrote an overlay");
    require(handled_count == 4 && seen_play_refused == 0, "Play pressed again after the sequencer started");

    // Bounded: after play_tries ignored presses the page is told, once, and nothing more is pressed.
    playing[1] = 0;
    handled_count = 0;
    refused_presses = 100;
    play_request = 1;
    tick(0, "Play request wrote an overlay");
    play_request = 0;
    for (u32 n = 0; n < 20; ++n) {
        tick(0, "Play request wrote an overlay");
        require(seen_play_refused == 0 || handled_count == 2 * control::play_tries, "Play refused early");
        if (seen_play_refused) break;
        milliseconds += control::play_retry_ms;
    }
    require(handled_count == 2 * control::play_tries, "Play not pressed exactly play_tries times");
    tick(0, "Play request wrote an overlay");
    require(seen_play_refused == 0 || handled_count == 2 * control::play_tries, "Play's refusal not reported once");
    milliseconds += 10 * control::play_retry_ms;
    tick(0, "Play request wrote an overlay");
    require(handled_count == 2 * control::play_tries && seen_play_refused == 0, "Play pressed after it was refused");

    // The user's Stop while the SDK waits ends the retries.
    handled_count = 0;
    refused_presses = 100;
    play_request = 1;
    tick(0, "Play request wrote an overlay");
    play_request = 0;
    tick(0, "Play request wrote an overlay");
    const u32 stop_down[4] = {52, 0x7f, 0, 0}, stop_up[4] = {52, 0, 0, 0};
    require(sdk_control_record_key(stop_down) == 0 && sdk_control_record_key(stop_up) == 0, "Stop taken unasked");
    milliseconds += 10 * control::play_retry_ms;
    tick(0, "Play request wrote an overlay");
    require(handled_count == 2 && seen_play_refused == 0, "Play pressed again after the user's Stop");

    // A project loaded meanwhile: the press already made is released, and the new project gets no other.
    handled_count = 0;
    play_request = 1;
    tick(0, "Play request wrote an overlay");
    play_request = 0;
    require(handled_count == 1 && handled[0][1] == 0x7f, "Play's press not handed to stock");
    sdk_control_forget();
    for (u32 n = 0; n < 8; ++n) {
        tick(0, "Play request wrote an overlay");
        require(seen_play_refused == 0, "The new project's page was told of the last one's Play");
        milliseconds += control::play_retry_ms;
    }
    require(handled_count == 2 && handled[1][1] == 0, "Play pressed in the project loaded after it was asked for");
    refused_presses = 0;

    // Stop (own_stop_key): taken while asked for and the sequencer is stopped, press and release; while it plays,
    // stock's.
    own_stop = 1;
    tick(0, "Stop page wrote an overlay");
    require(sdk_control_record_key(stop_down) == 1, "Stop's press not taken");
    own_stop = 0;
    tick(0, "Stop page wrote an overlay");
    require(seen_key_count == 1 && seen_keys[0].position == control::stop_key_position && seen_keys[0].pressed == 1,
            "The page didn't get Stop's press");
    require(sdk_control_record_key(stop_up) == 1, "Stop's release went to stock after its press was taken");
    tick(0, "Stop page wrote an overlay");
    require(seen_key_count == 1 && seen_keys[0].position == control::stop_key_position && seen_keys[0].pressed == 0,
            "The page didn't get Stop's release");
    own_stop = 1;
    playing[1] = 1;
    tick(0, "Stop page wrote an overlay");
    require(sdk_control_record_key(stop_down) == 0 && sdk_control_record_key(stop_up) == 0,
            "Stop taken while the sequencer plays");
    playing[1] = 0;
    selected_byte = 3;
    tick(0, "Hidden page wrote an overlay");
    require(sdk_control_record_key(stop_down) == 0 && sdk_control_record_key(stop_up) == 0, "A hidden page took Stop");
    selected_byte = 11;
    own_stop = 0;

    // Minus and plus (own_octave_keys: taken while asked for, press and release, Shift held or not,
    // the sequencer playing or not; stock's otherwise; a hidden page takes neither.
    const u32 minus_down[4] = {53, 0x7f, 0, 0}, minus_up[4] = {53, 0, 0, 0};
    const u32 plus_down[4] = {54, 0x7f, 0, 0}, plus_up[4] = {54, 0, 0, 0};
    tick(0, "Octave page wrote an overlay");
    require(sdk_control_record_key(minus_down) == 0 && sdk_control_record_key(minus_up) == 0, "Minus taken unasked");
    own_octave = 1;
    tick(0, "Octave page wrote an overlay");
    require(sdk_control_record_key(minus_down) == 1, "Minus's press not taken");
    require(sdk_control_record_key(minus_down) == 1, "Minus's repeat went to stock");
    tick(0, "Octave page wrote an overlay");
    require(seen_key_count == 1 && seen_keys[0].position == control::minus_key_position && seen_keys[0].pressed == 1 &&
            seen_keys[0].shift == 0, "The page didn't get minus's press");
    own_octave = 0;   // asked no more: a press taken keeps its release with the page
    tick(0, "Octave page wrote an overlay");
    require(sdk_control_record_key(minus_up) == 1, "Minus's release went to stock after its press was taken");
    tick(0, "Octave page wrote an overlay");
    require(seen_key_count == 1 && seen_keys[0].position == control::minus_key_position && seen_keys[0].pressed == 0,
            "The page didn't get minus's release");
    require(sdk_control_record_key(plus_down) == 0 && sdk_control_record_key(plus_up) == 0, "Plus taken unasked");
    own_octave = 1;
    shift = 1;
    playing[1] = 1;
    tick(0, "Octave page wrote an overlay");
    require(sdk_control_record_key(plus_down) == 1 && sdk_control_record_key(plus_up) == 1, "Shift + plus not taken");
    tick(0, "Octave page wrote an overlay");
    require(seen_key_count == 2 && seen_keys[0].position == control::plus_key_position && seen_keys[0].pressed == 1 &&
            seen_keys[0].shift == 1 && seen_keys[1].pressed == 0, "The page didn't get Shift + plus");
    shift = 0;
    playing[1] = 0;
    selected_byte = 3;
    tick(0, "Hidden page wrote an overlay");
    require(sdk_control_record_key(plus_down) == 0 && sdk_control_record_key(plus_up) == 0, "A hidden page took plus");
    selected_byte = 11;
    own_octave = 0;
    aux_engines[11] = 0;

    // a page on an instrument track (machine 40 on track 3) takes M1..M4 (queued keys 6..9)
    // while it asks (own_page_keys): the press arrives as its page key, stock sees neither press nor release;
    // Shift + M1 stays stock's (the engine list); another page of the track gives way to the engine page; the
    // keyboard's previous instrument is the last selected track no control machine runs on.
    engines[2] = 40;
    selected_byte = 2;
    screen_word = 0;
    page_key = 0;
    const u32 m2_down[4] = {7, 0x7f, 0, 0}, m2_up[4] = {7, 0, 0, 0};
    const u32 m1_down[4] = {6, 0x7f, 0, 0}, m1_up[4] = {6, 0, 0, 0};
    const u32 m4_down[4] = {9, 0x7f, 0, 0}, m4_up[4] = {9, 0, 0, 0};
    tick(0, "Page keys page wrote an overlay");
    require(sdk_control_record_key(m2_down) == 0 && sdk_control_record_key(m2_up) == 0, "M2 taken unasked");
    own_page = 1;
    tick(0, "Page keys page wrote an overlay");
    require(sdk_control_record_key(m2_down) == 1 && sdk_control_record_key(m2_up) == 1 && page_key == 2,
            "M2 not taken as the page's key 2");
    tick(0, "Page keys page wrote an overlay");
    require(seen_key == 2, "The page didn't get M2");
    require(sdk_control_record_key(m4_down) == 1 && sdk_control_record_key(m4_up) == 1 && page_key == 4,
            "M4 went to stock (the LFO page)");
    shift = 1;
    page_key = 0;
    require(sdk_control_record_key(m1_down) == 0 && sdk_control_record_key(m1_up) == 0 && page_key == 0,
            "Shift + M1 (the engine list) taken");
    shift = 0;
    require(sdk_control_record_key(m1_down) == 1 && sdk_control_record_key(m1_up) == 1 && page_key == 1, "M1 not taken");
    own_page = 3;
    return_ask = 1;
    tick(0, "Tape key ownership");
    shift = 1;
    require(sdk_control_record_key(m1_down) && sdk_control_record_key(m1_up), "Tape lost Shift + M1");
    shift = 0;
    tick(0, "Tape mixer");
    require(seen_key == 1 && seen_shift, "a short Shift + M1 turned into a plain track selection");
    own_page = 7;
    tick(0, "Filter request");
    require(page_word == 2, "stock filter did not open");
    own_page = 0;
    tick(0, "Filter held");
    screen_word = 7;
    tick(0, "Stock picker over the filter");
    screen_word = 0;
    tick(0, "Confirm the filter type");
    require(page_word == 2 && !seen_page_shown, "Closing the picker must keep Filter open");
    require(page_word == 2 && !seen_page_shown && !sdk_control_record_key(m1_down) &&
            !sdk_control_record_key(m1_up), "stock filter lost the page or its return key");
    page_word = 0;
    own_page = 1;
    return_ask = 0;
    tick(0, "Filter returned");
    page_word = 2;   // the filter page, kept from the track selected before
    tick(0, "Page keys page wrote an overlay");
    require(page_word == 0, "The engine page didn't come back");
    selected_byte = 5;
    tick(0, "Page keys page wrote an overlay");
    require(seen_last == 5, "The selected track isn't the previous instrument");
    selected_byte = 2;
    tick(0, "Page keys page wrote an overlay");
    require(seen_last == 5, "The machine's own track became the previous instrument");
    const u32 bank_down[4] = {2, 0x7f, 0, 0}, bank_up[4] = {2, 0, 0, 0};
    require(!sdk_control_record_key(bank_down) && !sdk_control_record_key(bank_up), "1-8 belongs to stock by default");
    return_ask = own_track = 1;
    tick(0, "Request the previous instrument shortcut");
    opxy::u16 levels[72] = {};
    levels[55] = 123;
    sdk_step_lights(0, levels);
    require(led_calls == 1 && levels[55] == 123, "Preserve stock lights and tick");
    for (u32 i = 0; i < 16; ++i) {
        const u32 down[] = {56 + i, 127, 0, 0}, up[] = {56 + i, 0, 0, 0};
        require(levels[56+i] == (i == 6 ? 0x7f00 : i == 5 ? 0x2600 : i >= 4 && i < 8 ? 152 : 0), "Wrong step light");
        shift = i & 1;
        require(sdk_control_record_key(down), "Step press reached stock");
        screen_word = 7;
        require(sdk_control_record_key(down) && sdk_control_record_key(up), "Step release followed page change");
        tick(0, "Read step events");
        require(seen_key_count == 2 && seen_keys[0].position == opxy::control::step_key_position + i &&
                seen_keys[0].pressed && !seen_keys[1].pressed && seen_keys[0].position == seen_keys[1].position,
                "Give the owner one step press and release");
        require(!sdk_control_record_key(down), "Hidden page took a step");
        levels[56+i] = 42;
        sdk_step_lights(0, levels);
        require(levels[56+i] == 42, "Hidden page took LEDs");
        screen_word = 0;
        require(!sdk_control_record_key(down) && !sdk_control_record_key(up), "Stock step stolen by page");
        tick(0, "Show step owner");
    }
    shift = 0;
    const u32 arm[] = {50, 127, 0, 0}, unarm[] = {50, 0, 0, 0};
    const u32 start[] = {51, 127, 0, 0}, end[] = {51, 0, 0, 0};
    owning_record_key[2] = true;
    owning_play_key[2] = 2;
    require(sdk_control_record_key(arm) && sdk_control_record_key(unarm) &&
            sdk_control_record_key(start) && sdk_control_record_key(end), "Same-tick arm + Play escaped");
    tick(0, "Consume arm and Play");
    shift = 1;
    require(!sdk_control_record_key(bank_down) && !sdk_control_record_key(bank_up), "Shift + 1-8 belongs to stock");
    shift = 0;
    for (u32 screen : {1u, 5u, 7u, 8u, 9u}) {
        screen_word = screen;
        tick(0, "A stock page is in front of the instrument");
        require(!seen_page_shown && !sdk_control_track_key(key3_down) && !sdk_control_track_key(key3_up) &&
                !sdk_control_record_key(bank_down) && !sdk_control_record_key(bank_up), "Hidden page took a key");
    }
    screen_word = 0;
    tick(0, "Back on the instrument");
    handled_count = 0;
    require(sdk_control_record_key(bank_down) && sdk_control_record_key(bank_up), "1-8 tap");
    screen_word = 7;
    tick(0, "A screen change cancels the pending return");
    require(!handled_count, "Do not forward the return into another screen");
    screen_word = 0;
    tick(0, "Back on the instrument");
    require(sdk_control_record_key(bank_down) && sdk_control_record_key(bank_down), "1-8 press and repeat");
    tick(0, "Return to track 6");
    require(handled_count == 1 && handled[0][0] == 19 && handled[0][1] == 0x7f, "Return selects the previous track");
    selected_byte = 5;
    require(sdk_control_record_key(bank_up), "A captured release must not reach the destination");
    tick(0, "Release the previous track");
    require(handled_count == 2 && handled[1][0] == 19 && !handled[1][1], "Return releases exactly once");
    selected_byte = 2;
    tick(0, "Reopen directly on the control page");
    previous_instrument = kNoTrack;
    play_on[2] = 6;
    require(sdk_control_record_key(bank_down) && sdk_control_record_key(bank_up), "No exit after project load");
    tick(0, "Return to keyboard target");
    require(handled_count == 3 && handled[2][0] == 19, "Wrong fallback track");
    selected_byte = 5;
    tick(0, "Release fallback");
    handled_count = return_ask = own_track = 0;
    selected_byte = 2;
    tick(0, "Reset navigation");
    selected_byte = 12;
    tick(0, "Page keys page wrote an overlay");
    require(seen_last == 5, "An aux track became the previous instrument");
    own_page = 0;

    // E1..E4's presses (queued keys 10..13) on a page that asks (own_encoder_keys): press and
    // release to the page (encoder_key_position + 0..3, Shift held or not), never to stock; unasked, stock's.
    selected_byte = 2;
    const u32 e3_down[4] = {12, 0x7f, 0, 0}, e3_up[4] = {12, 0, 0, 0};
    const u32 handled_before = handled_count;
    tick(0, "Encoder page wrote an overlay");
    require(sdk_control_record_key(e3_down) == 0 && sdk_control_record_key(e3_up) == 0, "E3's press taken unasked");
    own_encoder = 1;
    tick(0, "Encoder page wrote an overlay");
    shift = 1;
    require(sdk_control_record_key(e3_down) == 1 && sdk_control_record_key(e3_down) == 1, "E3's press (and repeat) not taken");
    tick(0, "Encoder page wrote an overlay");
    require(seen_key_count == 1 && seen_keys[0].position == control::encoder_key_position + 2 && seen_keys[0].pressed == 1 &&
            seen_keys[0].shift == 1, "The page didn't get Shift + E3's press");
    own_encoder = 0;   // a press taken keeps its release with the page
    tick(0, "Encoder page wrote an overlay");
    require(sdk_control_record_key(e3_up) == 1, "E3's release went to stock after its press was taken");
    tick(0, "Encoder page wrote an overlay");
    require(seen_key_count == 1 && seen_keys[0].position == control::encoder_key_position + 2 && seen_keys[0].pressed == 0,
            "The page didn't get E3's release");
    require(handled_count == handled_before, "Stock saw an encoder press the page took");
    shift = 0;
    engines[2] = 0;
    own_turns = shift = 0;
    check_instrument_screen();
#ifdef OPXY_INSTRUMENT_INPUT
    check_panel();
#endif
    return 0;
}
