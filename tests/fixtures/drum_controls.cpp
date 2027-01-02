#include <cstdlib>
#include <cstring>
#include <initializer_list>
static void host_barrier() {}
#ifdef OPXY_INSTRUMENT_INPUT
#include "InstrumentOffer.hpp"
opxy::platform::PanelDispatch sdk_instrument_input{};
#endif
#include <DrumControlsStock.cpp>
#include <SampleSliceEntry.cpp>
#include <KeyboardOctaves.cpp>
#include "Drumline.hpp"
// Built with a drumline_page extension: the generated startup's accessor
// answers a stand-in service that only records presses (Drumline.cpp's switch
// the pages, from sdk_synth_press; the sample page's press hook never does).
static unsigned drumline_presses, drumline_track_pressed, drumline_button;
static void drumline_press(opxy::u32 track, opxy::u32 button) {
    ++drumline_presses; drumline_track_pressed = track; drumline_button = button;
}
static const opxy::platform::Drumline drumline_stand_in = {nullptr, nullptr, drumline_press, nullptr, nullptr};
const void* sdk_drumline_get() { return &drumline_stand_in; }
// This fixture has no synthesis drum kits.
// Engine 41 is an owned drum kit; nothing else is.
const opxy::platform::DrumMachine kit41 = {};
opxy::u8 sdk_drum_possible[256];
const opxy::platform::DrumMachine* sdk_drum_machine(opxy::u32 engine) { return engine == 41 ? &kit41 : nullptr; }
bool sdk_drum_kit_engine(opxy::u32 engine) { return engine == 41; }
// A kit's second Shift row (SynthControls.cpp), as the press hook asks it:
// whether it takes a Shift press, and what it was asked.
static bool shift_press_takes;
static unsigned shift_press_calls, shift_press_track, shift_press_encoder;
bool sdk_drum_shift_press(opxy::u32 track, opxy::u32 encoder) {
    ++shift_press_calls; shift_press_track = track; shift_press_encoder = encoder;
    return shift_press_takes;
}

using namespace opxy::platform;
static void check(bool value) { if (!value) std::abort(); }
static bool ready = true;
static int owned() { return ready; }
static opxy::PadSettings defaults() { return 77; }
static opxy::PadSettings assign(const opxy::SampleAssignment*) { return 77; }
static void control(opxy::PadSettings*, const opxy::DrumControl*) {}
static void slice_clock(const opxy::SampleSlice*, opxy::SampleSliceRate*) {}
static unsigned pads[24][8], edits[24], last_index, last_note, selected_track_value;
static unsigned stock_turns, region_publications;
static int octave;
static unsigned selected_note = 60, octave_resets;
static bool shifted, held;
static unsigned slice_starts, slice_stops, rate_multiplies, factory_calls;
static unsigned start_track, start_key, stop_track, stop_key;
static int project_transpose = 5;
static bool remap_notes;
static bool preview_seen;
static SamplePreviewRange captured_range;
static unsigned audition_context;
static bool deliver_packets = true;
static unsigned char last_packet[256];
static unsigned packet_size, extended_packets, plain_packets;
static bool lift_newest;
static unsigned lift_pastes;
extern "C" {
opxy::u32 sdk_sample_alias(opxy::u32) __asm__("sdk_sample_alias");
opxy::u32 sdk_sample_neutral_engine(opxy::u32) __asm__("sdk_sample_neutral_engine");
// The tape's lift (tape/TapeHost.cpp): it takes a paste while it is newer than the last pad copied.
opxy::u32 sdk_tape_lift_paste(opxy::u32, opxy::u32) __asm__("sdk_tape_lift_paste");
opxy::u32 sdk_tape_lift_paste(opxy::u32, opxy::u32) { if (!lift_newest) return 0; ++lift_pastes; return 1; }
opxy::u32 sdk_tape_lift_copied() __asm__("sdk_tape_lift_copied");
opxy::u32 sdk_tape_lift_copied() { lift_newest = false; return 0; }
opxy::u32 sdk_screen_sample_page() { return 0; }
static SampleMachine sdk_sample_machines_rows[] = {
    {reinterpret_cast<const char*>(35), 7, owned, defaults, assign, control, nullptr, 0, nullptr, nullptr, nullptr, nullptr, slice_clock, 0, 0},
    {reinterpret_cast<const char*>(36), 2, owned, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, nullptr, 0, 0},
    {reinterpret_cast<const char*>(37), 7, owned, defaults, assign, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, slice_clock, 0, 0},
    {reinterpret_cast<const char*>(38), 2, owned, nullptr, nullptr, nullptr, nullptr, 0, nullptr, nullptr, nullptr, nullptr, nullptr, 0, 0}
};
const SampleMachine* sdk_sample_machines = sdk_sample_machines_rows;
opxy::u32 sdk_sample_machine_count = 4;
// Only engine 38 draws its own screen. Its stockShift map gives Shift + encoder
// 1 to the stock end, 2 to the loop window, 4 to gain; 3 keeps its fine turn.
static const SynthControls sdk_synth_controls_rows[] = {
    {reinterpret_cast<const char*>(38), nullptr, {0, 1, 2, 3, 4, 5, 6, 7}, 0x7, {0, 0, 0, 0, 0, 0, 0, 0}, nullptr, false, false,
     0, 0, 0, {1, 1, 1, 1}, nullptr, {stock_shift::kShifted - 1, stock_shift::kLoopWindow, stock_shift::kNone, stock_shift::kShifted + 3}}};
const SynthControls* sdk_synth_controls = sdk_synth_controls_rows;
opxy::u32 sdk_synth_control_count = 1;
void sdk_synth_shown(opxy::u32, opxy::u8* shown) { for (opxy::u32 i = 0; i < 4; ++i) shown[i] = opxy::u8(i); }
void sdk_sample_slice_config(SamplePreviewRange* range, unsigned id, unsigned track, const void*) {
    check((id == 35 || id == 37) && track == 0);
    range->processed = 1; range->bpm_x10 = 500; range->settings = 0x12345678;
    range->level = 0x08000000; range->pitch_cents = -37; range->track_transpose = -12;
    for (unsigned i = 0; i < 8; ++i) range->parameters[i] = i & 1 ? int(i * 17000) : -int(i * 19000);
}
unsigned sdk_sample_slice_clock_rate(unsigned id, const SamplePreviewRange* range, unsigned rate) {
    check((id == 35 || id == 37) && range->bpm_x10 == 500 && range->processed == 1);
    return rate;
}
opxy::u32 sdk_sample_edit(void* raw, opxy::u32 index, opxy::i32 direction, opxy::u32 engine) {
    check(engine == 35 && (direction == 1 || direction == 0));
    const unsigned pad = (static_cast<unsigned*>(raw) - &pads[0][0]) / 8;
    check(pad < 24);
    ++edits[pad]; last_index = index;
    store_pad_settings(raw, saved_settings(raw).value + 1);
    return 1;
}
}
static unsigned engine = 35, clipboard_type = 5, publishes;
static unsigned source[32], destination[32], clipboard[32];
static bool paste_succeeds = true;
static unsigned get_engine(unsigned track) { check(track < 8); return engine; }
static int get_octave(unsigned track) { check(track == selected_track_value); return octave; }
static unsigned get_shift() { return shifted; }
static unsigned held_mask, enabled = 1, edit_key = ~0u;
static unsigned pad_project = 1, loading;
static bool no_controller;
static unsigned current_pad_project() { return pad_project; }
static const unsigned* top_pad_controller() { static const unsigned controller = kPadController; return no_controller ? nullptr : &controller; }
static unsigned get_held(unsigned key) { check(key >= 10 && key <= 13); return held || (held_mask & (1u << (key - 10))); }
static unsigned inverse_key(unsigned pad, int value) {
    check(pad < 24 && value == octave);
    const int note = 53 + int(pad) + 12 * value;
    return note < 0 ? 0 : note > 127 ? 127 : unsigned(note);
}
static void* get_region(unsigned track, unsigned note, unsigned*, unsigned nearest) {
    check(track == selected_track_value && !nearest);
    last_note = note;
    return pads[sample_drum_key(note, octave) - 53];
}
static unsigned publish_region(unsigned note, unsigned knob, const unsigned* event, unsigned fine) {
    if (knob == 0 && held_mask == 2 && note == 60 && event[1] == 1 && !fine) return 1;
    check(note == last_note && knob == 5 && !event[0] && !event[1] && !event[2] && !fine);
    ++region_publications; return 1;
}
static unsigned stock_multi_turn(unsigned, unsigned, const unsigned*, unsigned) { ++stock_turns; return 123; }
static unsigned queue_packet(unsigned context, unsigned kind, const void* raw, unsigned size,
                             unsigned flags, unsigned destination, unsigned source_role) {
    check(context == 0x841460b4 && size <= 249 && flags == 0 && destination == 255 && source_role == 255);
    std::memset(last_packet, 0, sizeof(last_packet));
    last_packet[2] = kind; last_packet[3] = size;
    std::memcpy(last_packet + 4, raw, size); packet_size = size + 4;
    if (size == kSlicePayload) ++extended_packets; else ++plain_packets;
    if (deliver_packets) sdk_sample_slice_receive(&audition_context, last_packet);
    return 103;
}
static unsigned plain_note(unsigned track, unsigned key, unsigned packed, unsigned manual, unsigned fifth) {
    unsigned char bytes[8] = {static_cast<unsigned char>(track), static_cast<unsigned char>(key)};
    put_word(bytes + 2, packed); bytes[6] = manual; bytes[7] = fifth;
    return queue_packet(0x841460b4, 0x98, bytes, 8, 0, 255, 255);
}
static unsigned slice_start(void* context, unsigned track, unsigned key, unsigned velocity, const void* extra) {
    check(context == &audition_context && track == 0 && key == 60 && velocity == 127 && !extra);
    unsigned char routed_track = track, routed_key = key;
    sdk_sample_slice_note_route(context, &routed_track, &routed_key, 0);
    start_track = routed_track;
    start_key = sdk_sample_slice_note_key(routed_track, routed_key);
    check(sdk_sample_slice_send(start_track, start_key, 0x1020307f, 1, 0) == 103);
    // Even inside the audition, a different note/track keeps stock routing.
    check(sdk_sample_slice_note_key(1, 62) == unsigned(62 + project_transpose));
    ++slice_starts; return 101;
}
static unsigned slice_stop(void* context, unsigned track, unsigned key, unsigned fourth) {
    check(context == &audition_context && track == 0 && key == 60 && !fourth);
    unsigned char routed_track = track, routed_key = key;
    sdk_sample_slice_note_route(context, &routed_track, &routed_key, 0);
    stop_track = routed_track;
    stop_key = sdk_sample_slice_note_key(routed_track, routed_key);
    const unsigned char bytes[3] = {static_cast<unsigned char>(stop_track), static_cast<unsigned char>(stop_key), 1};
    check(queue_packet(0x841460b4, 0x99, bytes, 3, 0, 255, 255) == 103);
    ++slice_stops; return 102;
}
static unsigned note_key(unsigned track, unsigned key) {
    check(track < 8 && key < 128);
    return unsigned(int(key) + project_transpose);
}
static unsigned note_route(void* context, unsigned char* track, unsigned char* key, unsigned flag) {
    check(context == &audition_context && track && key && !flag);
    if (remap_notes) { *track = 1; *key = 61; }
    return 55;
}
static unsigned multiply_rate(unsigned rate, unsigned pitch) {
    check(rate == 0x472c4400u && pitch == 0x40000000u);
    ++rate_multiplies; return 0x47ac4400u;
}
static unsigned create_voice(unsigned id, void** output, unsigned index, unsigned track) {
    check(index == 23);
    ++factory_calls;
    const SamplePreviewRange* range = sdk_sample_slice_preview(id, track);
    preview_seen = range != nullptr;
    if (range) captured_range = *range;
    check(sdk_sample_slice_preview(id + 1, track) == nullptr);
    check(sdk_sample_slice_preview(id, track + 1) == nullptr);
    *output = &audition_context;
    return 1;
}
static unsigned copy_pad(unsigned track, unsigned key) {
    check(track == 0 && key == 60);
    std::memcpy(clipboard, source, sizeof(source));
    clipboard_type = 4;
    return 1;
}
static unsigned paste_pad(unsigned track, unsigned key) {
    check(track == 0 && key == 62);
    if (clipboard_type != 4 || !paste_succeeds) return 0;
    std::memcpy(destination, clipboard, sizeof(clipboard));
    reinterpret_cast<unsigned char*>(destination)[26] = key;
    ++publishes;
    return 1;
}
// The sampler page: stock's handler for its own encoder (low two bits) and
// the Shift its row test answers, moving the GUI region's markers as stock
// would (start 1, loop start 3, loop end 4, end 2), each within 0..frames.
// Gain and the other Shift functions are only recorded.
static unsigned page_word, page_flags, page_calls, page_encoder, page_shift, editor_index;
static unsigned stock_page_flag() { ++page_flags; return 0; }
static unsigned stock_page_turn(unsigned, unsigned encoder, const unsigned* event) {
    ++page_calls; page_encoder = encoder & 3; page_shift = sdk_sample_page_shift();
    check(sdk_sample_page_turn(0, encoder, event) == 0);  // a replay asks stock's flag, never the machine
    if (page_shift) return 1;
    int* region = reinterpret_cast<int*>(pads[sample_drum_key(0, octave) - 53]);
    static const unsigned words[4] = {1, 3, 4, 2};
    int& marker = region[words[page_encoder]];
    const int moved = marker + int(event[0]);
    marker = moved < 0 ? 0 : moved > region[0] ? region[0] : moved;
    return 1;
}
// Stock's parameter editor: the event arrives as a 32-bit word, a truncated
// pointer on a 64-bit host, so only the edited control is recorded.
static unsigned machine_edit(unsigned project, unsigned track, unsigned index, unsigned) {
    check(project == kProject && track == selected_track_value);
    editor_index = index;
    return 1;
}
// Stock's sample predicate after its entry hook: an owned engine through its alias.
static unsigned sample_predicate(unsigned id) { unsigned alias = sdk_sample_alias(id); return alias == 2 || alias == 3 || alias == 30; }
// Stock's selected key on the drum page (8d4d6c98).
static unsigned selected_key(unsigned track) { check(track == selected_track_value); return selected_note; }
static unsigned key_to_pad(unsigned note, int value) {
    return sample_drum_key(note, value) - 53;
}
static void reset_octave(unsigned track, int value) {
    check(track == selected_track_value && value == 0);
    octave = value; ++octave_resets;
}
Address opxy::platform::host_stock_address(Address address) {
    if (address == 0x08023c48) return reinterpret_cast<Address>(&enabled);
    if (address == 0x840a0528) return reinterpret_cast<Address>(&loading);
    if (address == 0x8d584210) return reinterpret_cast<Address>(&current_pad_project);
    if (address == 0x8c0944b0) return reinterpret_cast<Address>(&top_pad_controller);
    if (address == kDrumEditKey) return reinterpret_cast<Address>(&edit_key);
    if (address == 0x8d5b8688) return reinterpret_cast<Address>(&key_to_pad);
    if (address == 0x8d58f5b0) return reinterpret_cast<Address>(&reset_octave);
    if (address == 0x8d4d6c98) return reinterpret_cast<Address>(&selected_key);
    if (address == 0x8d5b79c0) return reinterpret_cast<Address>(&sample_predicate);
    if (address == 0x11a00ec0) return reinterpret_cast<Address>(&queue_packet);
    if (address == 0x8d4dc490) return reinterpret_cast<Address>(&plain_note);
    if (address >= 0x11b01d48 && address < 0x11b01d48 + 8 * 4) return reinterpret_cast<Address>(&engine);
    if (address == 0x8d594278) return reinterpret_cast<Address>(&slice_start);
    if (address == 0x8d5941ac) return reinterpret_cast<Address>(&slice_stop);
    if (address == 0x8d58c418) return reinterpret_cast<Address>(&note_key);
    if (address == 0x8d5940c6) return reinterpret_cast<Address>(&note_route);
    if (address == 0x04021ac0) return reinterpret_cast<Address>(&multiply_rate);
    if (address == 0x8d506e92) return reinterpret_cast<Address>(&create_voice);
    if (address == kSelectedTrack) return reinterpret_cast<Address>(&selected_track_value);
    if (address == 0x8d58f65c) return reinterpret_cast<Address>(&get_octave);
    if (address == 0x8d5b89dc) return reinterpret_cast<Address>(&inverse_key);
    if (address == 0x8d51f184) return reinterpret_cast<Address>(&get_shift);
    if (address == 0x8d5b7d7c) return reinterpret_cast<Address>(&get_held);
    if (address == 0x8d58926c) return reinterpret_cast<Address>(&get_region);
    if (address == 0x8d4dccd8) return reinterpret_cast<Address>(&publish_region);
    if (address == 0x8d4d63b0) return reinterpret_cast<Address>(&stock_multi_turn);
    if (address == 0x8d58781c) return reinterpret_cast<Address>(&get_engine);
    if (address == 0x8d581f34) return reinterpret_cast<Address>(&copy_pad);
    if (address == 0x8d581f90) return reinterpret_cast<Address>(&paste_pad);
    if (address == 0x8409fa2c) return reinterpret_cast<Address>(&clipboard_type);
    if (address == 0x8409fb1c) return reinterpret_cast<Address>(clipboard);
    if (address == 0x080238bc) return reinterpret_cast<Address>(&page_word);
    if (address == 0x8d5b7c28) return reinterpret_cast<Address>(&stock_page_flag);
    if (address == 0x8c0b12e4) return reinterpret_cast<Address>(&stock_page_turn);
    if (address == 0x8d5ad5bc) return reinterpret_cast<Address>(&machine_edit);
    std::abort();
}
static void test_slicer_entry() {
    // M1 validated this one populated pad. The controller resets the octave,
    // reads its source key, then looks for an exact match in the same pattern.
    for (unsigned track : {0u, 7u}) {
        selected_track_value = track;
        for (int before : {-2, -1, 0, 1, 2}) {
            for (unsigned key : {0u, 53u, 64u, 65u, 76u, 127u}) {
                selected_note = key;
                for (unsigned id : {2u, 3u, 4u, 30u, 35u, 36u, 37u, 41u}) {
                    for (bool registered : {false, true}) {
                        ready = registered; engine = id; octave = before; octave_resets = 0;
                        const unsigned source = sample_drum_key(key, before) - 53;
                        sdk_sample_slice_octave(track, 0);
                        const unsigned note = sdk_sample_slice_key(track);
                        check(octave == 0 && octave_resets == 1 && selected_note == key);
                        if (registered && (id == 35 || id == 37)) {
                            const unsigned index = sdk_sample_key(track, note) - 53;
                            const void* region = index == source ? pads[index] : nullptr;
                            check(region == pads[source]);
                        } else {
                            check(note == key);
                        }
                    }
                }
            }
        }
    }
    selected_note = 60; selected_track_value = 0; octave = 0;
}

int main() {
    test_slicer_entry();
    // The preset writer borrows each page's corresponding stock sample
    // classification. Every stock or conflicting ID must keep
    // its original serialization route, including stock drumline (4).
    for (bool registered : {false, true}) {
        ready = registered;
        for (unsigned id = 0; id < 256; ++id) {
            const bool sample = registered && (id == 35 || id == 36 || id == 37 || id == 38);
            check(sdk_sample_alias(id) == (sample ? id == 36 || id == 38 ? 2u : 30u : id));
        }
    }
    ready = true;
    for (unsigned id : {3u, 4u, 18u, 30u, 33u, 35u, 36u, 37u, 62u}) {
        engine = id;
        check(sdk_sample_pad_key_engine(0) == (id == 35 || id == 37 ? 3 : id));
        ready = false;
        check(sdk_sample_pad_key_engine(0) == id);
        ready = true;
    }
    // An owned kit's pads answer as Drumline's (4), so stock keeps its held-pad mode for them.
    engine = 41;
    check(sdk_sample_pad_key_engine(0) == 4);
    // Unique bytes exercise markers, tuning, play mode, reverse, gain and path.
    for (unsigned i = 0; i < 32; ++i) source[i] = 1000 + i;
    source[pad_record::kFade] = sample_store_settings(123456);
    engine = 35;
    check(sdk_sample_pad_copy(0, 60) == 1);
    for (unsigned id : {35u, 3u, 37u, 35u}) {
        engine = id;
        check(sdk_sample_pad_paste(0, 62) == 1);
        unsigned expected[32]; std::memcpy(expected, source, sizeof(source));
        reinterpret_cast<unsigned char*>(expected)[26] = 62;
        expected[pad_record::kFade] = id == 35 ? sample_store_settings(123456) :
            id == 37 ? sample_store_settings(77) : 0;
        check(std::memcmp(destination, expected, sizeof(expected)) == 0);
        check(std::memcmp(clipboard, source, sizeof(source)) == 0);
    }
    check(publishes == 4);
    // A tape lift newer than the pad copied takes the paste, the pad and stock's clipboard untouched; a pad copied
    // after it is what pastes again.
    lift_newest = true;
    unsigned kept[32]; std::memcpy(kept, destination, sizeof(kept));
    check(sdk_sample_pad_paste(0, 62) == 1 && lift_pastes == 1 && publishes == 4);
    check(std::memcmp(destination, kept, sizeof(kept)) == 0 && std::memcmp(clipboard, source, sizeof(source)) == 0);
    check(sdk_sample_pad_copy(0, 60) == 1 && !lift_newest);
    // Failure must restore the original clipboard too.
    engine = 3; paste_succeeds = false;
    check(sdk_sample_pad_paste(0, 62) == 0 && publishes == 4);
    check(std::memcmp(clipboard, source, sizeof(source)) == 0);
    paste_succeeds = true;
    source[pad_record::kFade] = 123;
    check(sdk_sample_pad_copy(0, 60) == 1);
    engine = 35;
    check(sdk_sample_pad_paste(0, 62) == 1);
    check(destination[pad_record::kFade] == sample_store_settings(77));
    check(clipboard[pad_record::kFade] == 123);
    engine = 3;
    check(sdk_sample_pad_paste(0, 62) == 1 && destination[pad_record::kFade] == 123);
    clipboard_type = 5;
    check(sdk_sample_pad_paste(0, 62) == 0 && publishes == 6);
    // Multi-edit must edit precisely the selected canonical pads, even in
    // the other keyboard octave, and publish each change. Stock fade/pan
    // must never consume owned machine settings.
    engine = 35;
    const unsigned event[] = {1000, 1, 0};
    const unsigned selection[] = {0, 0, (1u << 0) | (1u << 7) | (1u << 23)};
    for (octave = -4; octave <= 4; ++octave) {
        for (unsigned knob : {0u, 3u, 5u, 6u}) {
            for (unsigned pad : {0u, 7u, 23u}) {
                const unsigned before = edits[pad];
                store_pad_settings(pads[pad], 150000);
                check(sdk_sample_multi_control(53 + pad, knob, event, 0) == 1);
                check(edits[pad] == before + 1 && saved_settings(pads[pad]).value == 150001);
                check(last_index == knob && sample_drum_key(last_note, octave) == 53 + pad);
            }
        }
        shifted = true; held = true;
        sdk_sample_multi_control(60, 5, event, 0);
        check(last_index == 21);
        held = false;
        for (unsigned button : {11u, 12u}) {
            unsigned before[24]; std::memcpy(before, edits, sizeof(edits));
            check(sdk_sample_multi_press(selection, 0, button) == 35);
            check(last_index == button - 10 + 12);
            for (unsigned pad = 0; pad < 24; ++pad)
                check(edits[pad] == before[pad] + ((selection[2] >> pad) & 1));
        }
        shifted = false;
    }
    check(stock_turns == 0 && region_publications == 171);
    check(edits[1] == 0 && edits[12] == 0 && edits[19] == 0);
    check(sdk_sample_multi_control(52, 5, event, 0) == 0);
    check(sdk_sample_multi_control(77, 5, event, 0) == 0);
    check(sdk_sample_multi_control(53, 5, nullptr, 0) == 0);
    engine = 37; // Pad settings without controls: protect its fade word too.
    check(sdk_sample_multi_control(53, 5, event, 0) == 0);
    check(sdk_sample_multi_control(53, 6, event, 0) == 0);
    check(sdk_sample_multi_press(selection, 0, 12) == 37);
    for (unsigned id : {3u, 18u, 36u, 62u}) {
        engine = id;
        check(sdk_sample_multi_control(53, 6, event, 0) == 123);
        check(sdk_sample_multi_press(selection, 0, 12) == id);
    }
    engine = 35; ready = false;
    check(sdk_sample_multi_control(53, 6, event, 0) == 123);
    check(sdk_sample_multi_press(selection, 0, 12) == 35);
    check(stock_turns == 5);

    // Tap-slicer playback must retain the original source range even when
    // the first cuts have already replaced the source pad before allocation.
    ready = true; engine = 35; octave = 0;
    const unsigned pad = sample_drum_key(60, 0) - 53;
    pads[pad][0] = 441000; pads[pad][1] = 100; pads[pad][2] = 440000;
    unsigned before[8]; std::memcpy(before, pads[pad], sizeof(before));
    deliver_packets = false;
    check(sdk_sample_slice_start(&audition_context, 0, 60, 127, nullptr) == 101);
    check(start_track == 0 && start_key == 60);
    // Scope ends when the GUI call returns, even while the slicer stays open.
    check(sdk_sample_slice_note_key(0, 60) == 65);
    check(std::memcmp(before, pads[pad], sizeof(before)) == 0);
    check(sdk_sample_slice_rate(0x472c4400u, 0x40000000u) == 0x472c4400u);
    pads[pad][1] = 9999; pads[pad][2] = 12345;
    // +0x94 is naturally aligned on the target; offset the host descriptor
    // so its void** is also aligned on a 64-bit fixture host.
    alignas(void*) unsigned char storage[0xb0] = {};
    unsigned char* parent = storage + (sizeof(void*) == 8 ? 4 : 0);
    void** output = reinterpret_cast<void**>(parent + 0x94);
    parent[0x50] = start_key; parent[0x55] = start_track; parent[0x56] = 1;
    // Separate firmware roles do not share the GUI snapshot. Only delivery
    // of the serialized stock message may make the audio audition eligible.
    check(sdk_sample_create_voice(35, output, 23, 0) == 1 && !preview_seen);
    check(packet_size == kSlicePayload + 4 && extended_packets == 1);
    check(last_packet[4] == 0 && last_packet[5] == 60 && get_word(last_packet + 6) == 0x1020307f);
    check(last_packet[10] == 1 && last_packet[11] == 0);
    sdk_sample_slice_receive(&audition_context, last_packet);
    deliver_packets = true;
    check(sdk_sample_create_voice(35, output, 23, 0) == 1 && preview_seen);
    check(*output == &audition_context);
    check(captured_range.begin == 100 && captured_range.end == 440000 && captured_range.frames == 441000);
    check(captured_range.processed == 1 && captured_range.bpm_x10 == 500 && captured_range.settings == 0x12345678);
    check(captured_range.level == 0x08000000 && captured_range.pitch_cents == -37 && captured_range.track_transpose == -12);
    for (unsigned i = 0; i < 8; ++i)
        check(captured_range.parameters[i] == (i & 1 ? int(i * 17000) : -int(i * 19000)));
    check(sdk_sample_slice_preview(35, 0) == nullptr);
    parent[0x56] = 0; // Sequencer note on the same pad keeps authored DSP.
    check(sdk_sample_create_voice(35, output, 23, 0) == 1 && !preview_seen);
    parent[0x56] = 1; parent[0x50] = 61;
    check(sdk_sample_create_voice(35, output, 23, 0) == 1 && !preview_seen);
    parent[0x50] = 60; parent[0x55] = 1;
    check(sdk_sample_create_voice(35, output, 23, 1) == 1 && !preview_seen);
    parent[0x55] = 0;
    check(sdk_sample_create_voice(37, output, 23, 0) == 1 && !preview_seen);
    check(sdk_sample_slice_stop(&audition_context, 0, 60, 0) == 102);
    check(stop_track == start_track && stop_key == start_key);
    check(sdk_sample_create_voice(35, output, 23, 0) == 1 && preview_seen);
    check(sdk_sample_slice_rate(0x472c4400u, 0x40000000u) == 0x47ac4400u);
    // Stock, melodic sample pages and conflicting ownership retain stock
    // audition and timestamp conversion, without any saved-pad mutation.
    for (unsigned id : {3u, 36u, 35u}) {
        engine = id; ready = id != 35;
        check(sdk_sample_slice_start(&audition_context, 0, 60, 127, nullptr) == 101);
        check(start_track == 0 && start_key == 65);
        check(sdk_sample_create_voice(id, output, 23, 0) == 1 && !preview_seen);
        check(sdk_sample_slice_rate(0x472c4400u, 0x40000000u) == 0x47ac4400u);
        check(sdk_sample_slice_stop(&audition_context, 0, 60, 0) == 102);
        check(stop_track == 0 && stop_key == 65);
    }
    check(slice_starts == 4 && slice_stops == 4 && rate_multiplies == 4 && factory_calls == 10);

    // Project transpose and special keyboard routing must never substitute a
    // different sample for the source whose timestamps the slicer records.
    for (int transpose : {-7, 0, 5}) for (bool remap : {false, true}) {
        project_transpose = transpose; remap_notes = remap;
        for (unsigned id : {35u, 37u, 3u, 36u}) {
            engine = id; ready = true;
            const bool owned_page = id == 35 || id == 37;
            check(sdk_sample_slice_start(&audition_context, 0, 60, 127, nullptr) == 101);
            const unsigned expected_track = !owned_page && remap ? 1 : 0;
            const unsigned expected_key = owned_page ? 60 : unsigned((remap ? 61 : 60) + transpose);
            check(start_track == expected_track && start_key == expected_key);
            parent[0x50] = start_key; parent[0x55] = start_track; parent[0x56] = 1;
            check(sdk_sample_create_voice(id, output, 23, start_track) == 1 && preview_seen == owned_page);
            check(sdk_sample_slice_stop(&audition_context, 0, 60, 0) == 102);
            check(stop_track == expected_track && stop_key == expected_key);
            check(sdk_sample_slice_note_key(0, 60) == unsigned(60 + transpose));
            unsigned char route_track = 0, route_key = 60;
            check(sdk_sample_slice_note_route(&audition_context, &route_track, &route_key, 0) == 55);
            check(route_track == (remap ? 1 : 0) && route_key == (remap ? 61 : 60));
        }
    }

    // Stock can still create a pending machine after note-off. Both GUI stop
    // and delivered note-off must preserve that machine's frozen source;
    // the next matching ordinary manual note-on invalidates eligibility.
    engine = 35; ready = true; project_transpose = 0; remap_notes = false;
    check(sdk_sample_slice_start(&audition_context, 0, 60, 127, nullptr) == 101);
    unsigned char valid_packet[256]; std::memcpy(valid_packet, last_packet, sizeof(valid_packet));
    parent[0x50] = 60; parent[0x55] = 0; parent[0x56] = 1;
    deliver_packets = false;
    check(sdk_sample_slice_stop(&audition_context, 0, 60, 0) == 102);
    check(sdk_sample_create_voice(35, output, 23, 0) == 1 && preview_seen);
    sdk_sample_slice_receive(&audition_context, last_packet);
    check(sdk_sample_create_voice(35, output, 23, 0) == 1 && preview_seen);
    check(captured_range.begin == get_word(valid_packet + 28) && captured_range.end == get_word(valid_packet + 32));
    check(captured_range.bpm_x10 == 500 && captured_range.settings == 0x12345678 && captured_range.pitch_cents == -37);
    deliver_packets = true;
    plain_note(0, 60, 127, 0, 0); // Sequencer provenance does not cancel manual audition.
    check(sdk_sample_create_voice(35, output, 23, 0) == 1 && preview_seen);
    plain_note(1, 60, 127, 1, 0); // Another track cannot cancel it.
    check(sdk_sample_create_voice(35, output, 23, 0) == 1 && preview_seen);
    plain_note(0, 60, 127, 1, 0);
    check(sdk_sample_create_voice(35, output, 23, 0) == 1 && !preview_seen);

    // A different source must not replace an earlier stopped source's
    // deferred factory context. Exercise both dimensions of the slot key.
    for (unsigned variant = 0; variant < 3; ++variant) {
        const unsigned second_track = variant == 1 ? 0 : 1;
        const unsigned second_key = variant == 0 ? 60 : 61;
        unsigned char second_packet[256]; std::memcpy(second_packet, valid_packet, sizeof(second_packet));
        second_packet[4] = second_track; second_packet[5] = second_key;
        put_word(second_packet + 20, second_track); put_word(second_packet + 24, second_key);
        put_word(second_packet + 28, 20000); put_word(second_packet + 32, 40000);
        sdk_sample_slice_receive(&audition_context, valid_packet);
        const unsigned char first_off[] = {0, 0, 0x99, 3, 0, 60, 1};
        sdk_sample_slice_receive(&audition_context, first_off);
        sdk_sample_slice_receive(&audition_context, second_packet);
        const unsigned char second_off[] = {0, 0, 0x99, 3,
            static_cast<unsigned char>(second_track), static_cast<unsigned char>(second_key), 1};
        sdk_sample_slice_receive(&audition_context, second_off);
        parent[0x50] = 60; parent[0x55] = 0;
        check(sdk_sample_create_voice(35, output, 23, 0) == 1 && preview_seen);
        check(captured_range.begin == get_word(valid_packet + 28) && captured_range.end == get_word(valid_packet + 32));
        parent[0x50] = second_key; parent[0x55] = second_track;
        check(sdk_sample_create_voice(35, output, 23, second_track) == 1 && preview_seen);
        check(captured_range.begin == 20000 && captured_range.end == 40000);
        plain_note(0, 60, 127, 1, 0);
        check(sdk_sample_create_voice(35, output, 23, second_track) == 1 && preview_seen);
        plain_note(second_track, second_key, 127, 1, 0);
        check(sdk_sample_create_voice(35, output, 23, second_track) == 1 && !preview_seen);
        parent[0x50] = 60; parent[0x55] = 0;
        check(sdk_sample_create_voice(35, output, 23, 0) == 1 && !preview_seen);
    }

    // Reject malformed or unowned extensions without reading an incomplete
    // tail or leaving the preceding matching audition active.
    for (unsigned bad = 0; bad < 10; ++bad) {
        sdk_sample_slice_receive(&audition_context, valid_packet);
        unsigned char broken[256]; std::memcpy(broken, valid_packet, sizeof(broken));
        switch (bad) {
        case 0: broken[3] = 8; break;
        case 1: broken[12] ^= 1; break;
        case 2: put_word(broken + 16, 37); break; // Different actual track engine.
        case 3: put_word(broken + 20, 1); break; // Duplicate track mismatch.
        case 4: put_word(broken + 24, 61); break; // Duplicate key mismatch.
        case 5: put_word(broken + 28, 12345); put_word(broken + 32, 12345); break;
        case 6: put_word(broken + 32, 441001); break;
        case 7: put_word(broken + 40, 2); break;
        case 8: ready = false; break;
        case 9: put_word(broken + 16, 36); break;
        }
        sdk_sample_slice_receive(&audition_context, broken);
        check(sdk_sample_create_voice(35, output, 23, 0) == 1 && !preview_seen);
        ready = true;
    }
    // Where stock sets a sampler's eight words to neutral: stock samplers still say
    // yes, an owned engine, on its own screen or a stock page, no, a synth no.
    check(sdk_sample_neutral_engine(2) == 1 && sdk_sample_neutral_engine(35) == 0 && sdk_sample_neutral_engine(36) == 0);
    check(sdk_sample_neutral_engine(38) == 0 && sdk_sample_neutral_engine(50) == 0);
    check(plain_packets > 0 && extended_packets > 0);

    // A page-2 engine's own screen: what its sampler page's turns edit.
    engine = 38; selected_track_value = 0; octave = 0; shifted = false; page_word = 0;
    int* region = reinterpret_cast<int*>(pads[sample_drum_key(0, octave) - 53]);
    region[0] = 1000; region[1] = 100; region[2] = 900; region[3] = 400; region[4] = 600;
    const unsigned up[3] = {10, 0, 0}, down[3] = {static_cast<unsigned>(-10), 0, 0}, far[3] = {500, 0, 0};
    // The page edits nothing more after a machine's or a replayed turn (1);
    // elsewhere stock's own mode flag answers (0 here).
    auto turn = [](unsigned encoder, const unsigned* event) {
        page_calls = 0; page_flags = 0; editor_index = 99;
        return sdk_sample_page_turn(0, encoder, event);
    };
#ifdef OPXY_INSTRUMENT_INPUT
    sdk_instrument_input.turn = [](unsigned track, unsigned encoder, const opxy::i32* event, bool physical) {
        return physical && !track && encoder == 3 && event[0] == -10 && !event[1];
    };
    check(turn(3, down) == 1 && !page_calls && editor_index == 99);
    check(turn(3, up) == 1 && !page_calls && editor_index == 3);
    sdk_instrument_input.turn = nullptr;
#endif
    // Unshifted, every encoder edits the machine's own control.
    for (unsigned e = 0; e < 4; ++e) {
        check(turn(e, up) == 1 && !page_calls && editor_index == e);
    }
    shifted = true;
    // Shift + encoder 1: the stock end, unshifted stock encoder 4.
    check(turn(0, up) == 1 && page_calls == 1 && page_encoder == 3 && !page_shift && region[2] == 910 && editor_index == 99);
    // Shift + encoder 4: stock's Shift + encoder 4, gain, with its row's Shift answered.
    check(turn(3, up) == 1 && page_calls == 1 && page_encoder == 3 && page_shift == 1 && region[2] == 910);
    // Shift + encoder 3 is not in the map: the machine's own control (in tenths).
    check(turn(2, up) == 1 && !page_calls && editor_index == 2);
    // Shift + encoder 2: the loop window, leading marker first, keeping its length.
    check(turn(1, up) == 1 && page_calls == 2 && region[3] == 410 && region[4] == 610);
    check(turn(1, down) == 1 && page_calls == 2 && region[3] == 400 && region[4] == 600);
    // At the sample's end the leading marker cannot move, so neither does the other.
    check(turn(1, far) == 1 && page_calls == 2 && region[4] == 1000 && region[3] == 900);
    check(turn(1, far) == 1 && page_calls == 1 && region[4] == 1000 && region[3] == 900);
    // The track's envelope, filter and LFO pages stay stock's, Shift or not.
    for (unsigned page = 1; page < 4; ++page) {
        page_word = page;
        for (unsigned e = 0; e < 4; ++e) {
            check(turn(e, up) == 0 && !page_calls && page_flags == 1 && editor_index == 99);
        }
    }
    page_word = 0;
    // Outside a replay the page's Shift test asks stock.
    check(sdk_sample_page_shift() == 1);
    shifted = false;
    check(sdk_sample_page_shift() == 0);
    // Stock Drumline with a drumline_page extension: the sample page's press
    // hook (8c0b2730) leaves its pages alone (a plain press switches them, in
    // sdk_synth_press), with Shift or not; Shift and encoder 1 keep stock's
    // play-mode cycle, and every press returns what stock acts on, as before.
    selected_track_value = 0;
    for (unsigned id : {4u, 3u, 2u, 30u}) {
        engine = id;
        for (bool shift : {false, true}) {
            shifted = shift;
            for (unsigned button = 4; button < 8; ++button) {
                const unsigned presses = drumline_presses;
                check(sdk_sample_press_engine_owned(0, button) == sdk_sample_alias(id));
                check(drumline_presses == presses);
            }
        }
    }
    shifted = false;

    // Encoder presses (8c0b2730, button 4..7): a Shift press that a kit's
    // second Shift row takes ends there; every other press, and a Shift press
    // the row declines (a kit without padMix, any other machine), takes the
    // drum page's own path. Engine 35's drum controls: Shift + 5 and 6, and
    // 4 and 7 unshifted.
    engine = 35; selected_track_value = 0; octave = 0;
    const unsigned key_pad = sample_drum_key(60, 0) - 53;
    for (bool takes : {false, true}) {
        shift_press_takes = takes; shift_press_calls = 0;
        const unsigned before = edits[key_pad];
        shifted = true;
        check(sdk_sample_press_engine_owned(0, 5) == 35);
        check(shift_press_calls == 1 && shift_press_track == 0 && shift_press_encoder == 1);
        check(edits[key_pad] == before + (takes ? 0 : 1) && (takes || last_index == 13));
        // Not encoders 4..7: never offered to the row.
        check(sdk_sample_press_engine_owned(0, 3) == 35 && shift_press_calls == 1);
        // Unshifted: never offered to the row; the machine's own press.
        shifted = false;
        check(sdk_sample_press_engine_owned(0, 4) == 35);
        check(shift_press_calls == 1 && edits[key_pad] == before + (takes ? 1 : 2) && last_index == 8);
        // Other engines keep their answers: stock's own, an owned screen's,
        // a sample engine's alias.
        shifted = true;
        for (unsigned id : {4u, 36u, 38u, 62u}) {
            engine = id;
            check(sdk_sample_press_engine_owned(0, 6) == (takes ? id : id == 36 ? 2u : id));
        }
        engine = 35;
    }
    shift_press_takes = false;
    for (unsigned extra : {0u, 1u}) {
        sdk_sample_machines_rows[0].extra_shift_presses = extra;
        shifted = true;
        for (unsigned button : {10u, 13u}) {
            unsigned before[24];
            std::memcpy(before, edits, sizeof(edits));
            check(sdk_sample_multi_press(selection, 0, button) == 35);
            if (extra) check(last_index == button - 10 + 12);
            for (unsigned pad = 0; pad < 24; ++pad)
                check(edits[pad] == before[pad] + (extra & (selection[2] >> pad)));
        }
        for (bool shift : {false, true}) {
            shifted = shift;
            for (unsigned button = 3; button <= 8; ++button) {
                const unsigned before = edits[key_pad];
                check(sdk_sample_press_engine_owned(0, button) == 35);
                const bool outer = button == 4 || button == 7;
                const bool edit = button >= 4 && button < 8 && (shift ? extra || !outer : outer);
                check(edits[key_pad] == before + edit);
                if (edit) check(last_index == button + (shift ? 8 : 4));
            }
        }
    }
    sdk_sample_machines_rows[0].extra_shift_presses = 0;
    shifted = false;
    check(sdk_sample_press_engine_owned(8, 5) == kNoEngine);
    sdk_sample_machines_rows[0].release_mask = 10;
    page_word = 0;
    sdk_sample_pad_clicks();
    unsigned count = edits[key_pad];
    sdk_sample_machines_rows[0].extra_shift_presses = 1;
    for (bool already_down : {false, true}) {
        held_mask = 8;
        if (already_down) sdk_sample_pad_clicks();
        shifted = true;
        check(sdk_sample_press_engine_owned(0, 7) == 35 && edits[key_pad] == ++count && last_index == 15);
        shifted = false;
        if (!already_down) sdk_sample_pad_clicks();
        held_mask = 0;
        sdk_sample_pad_clicks();
        check(edits[key_pad] == count);
    }
    for (unsigned encoder : {1u, 3u}) {
        held_mask = 1u << encoder;
        sdk_sample_pad_clicks();
        check(sdk_sample_press_engine_owned(0, 4 + encoder) == 35 && edits[key_pad] == count);
        held_mask = 0;
        sdk_sample_pad_clicks();
        sdk_sample_pad_clicks();
        check(edits[key_pad] == ++count && last_index == 8 + encoder);
        for (unsigned cancel = 0; cancel < 6; ++cancel) {
            held_mask = 1u << encoder;
            sdk_sample_pad_clicks();
            shifted = cancel == 0;
            page_word = cancel == 1;
            if (cancel == 3) ++pad_project;
            loading = cancel == 4;
            no_controller = cancel == 5;
            if (cancel == 2) {
                const unsigned event[3] = {0, 1, 0};
                sdk_sample_region_control(60, encoder, event, 0);
                count = edits[key_pad];
            }
            sdk_sample_pad_clicks();
            loading = 0;
            no_controller = false;
            page_word = held_mask = 0;
            shifted = false;
            sdk_sample_pad_clicks();
            check(edits[key_pad] == count);
        }
    }
}
