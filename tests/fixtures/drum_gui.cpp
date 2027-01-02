#include <cstdio>
#include "Stock.hpp"
#include "DrumMachines.hpp"
#include "DrumStorage.hpp"
#include "SynthControls.hpp"
#include "DrumLocks.hpp"
#include "DrumLockStore.hpp"
#include "LockPool.hpp"
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include "Drumline.hpp"
#if OPXY_KIT_CONTROLS
#include "DrumKitControls.hpp"
#include "DrumValues.hpp"
#endif
#if OPXY_MODEL_EDIT
#include "DrumModelEdit.hpp"
#include <opxy/drum/Drum.hpp>
static_assert(opxy::drum::modelPosition(0, 0) == 0);
static_assert(opxy::drum::modelPosition(63, 127) == 8191);
static_assert(opxy::drum::modelPosition(0, 128) >= 8192);
static_assert(opxy::drum::modelPosition(0xffffffffu, 0) >= 8192);
#endif
// Built without a drumline_page extension: the generated startup's accessor answers null.
const void* sdk_drumline_get() { return nullptr; }

extern "C" {
void sdk_synth_press(opxy::u32) __asm__("sdk_synth_press");
void sdk_synth_shift_press(opxy::u32, opxy::u32, opxy::u32) __asm__("sdk_synth_shift_press");
const char* sdk_synth_title(opxy::u32, opxy::u32) __asm__("sdk_synth_title");
opxy::u32 sdk_synth_turn(opxy::u32, opxy::u32, opxy::u32, opxy::u32) __asm__("sdk_synth_turn");
opxy::u32 sdk_synth_scramble(opxy::u32, opxy::u32, opxy::u32, opxy::i32) __asm__("sdk_synth_scramble");
opxy::u32 sdk_scramble_engine(opxy::u32) __asm__("sdk_scramble_engine");
void sdk_drum_scramble() __asm__("sdk_drum_scramble");
opxy::u32 sdk_drum_held_pad_engine(opxy::u32) __asm__("sdk_drum_held_pad_engine");
opxy::u32 sdk_drum_pad_reset(opxy::u32, opxy::u32) __asm__("sdk_drum_pad_reset");
void sdk_drum_pad_scramble(opxy::u32) __asm__("sdk_drum_pad_scramble");
opxy::u32 sdk_drum_shift_pad(opxy::u32) __asm__("sdk_drum_shift_pad");
}
namespace {
using namespace opxy;
using namespace opxy::platform;
u32 track, key = 53, engine = 34, page, controller = 0x8400dff8;
u32 publications, dirty, clicks, fallback, last_key, turned_slot;
int ownership = 1;
bool shifted, shifted_octave;
i32 regions[24][32];
void require_at(bool ok, int line) { if (!ok) { std::fprintf(stderr, "line %d\n", line); std::abort(); } }
#define require(ok) require_at(ok, __LINE__)
int ready() { return ownership; }
void defaults(u32 note, u8* model, u8* values) {
    *model = static_cast<u8>((note - 53) % 2);
    for (u32 i = 0; i < 8; ++i) values[i] = static_cast<u8>(20 + i);
    values[7] = static_cast<u8>(note);
}
// The full model leaves slots 2 and 7 unnamed: gaps inside its count.
const char* label(u32 model, u32 slot) { return model ? "short" : slot == 2 || slot == 7 ? "" : "full"; }
const char* name(u32 model) { return model ? "short" : "full"; }
u32 count(u32 model) { return model ? 3 : 8; }
u32 edit_calls;
i32 edit_delta;
u32 edit_speed;
bool invalid_edit;
u32 custom_edit(u32 model, u32 slot, u32 value, i32 delta, u32 speed) {
    ++edit_calls; edit_delta = delta; edit_speed = speed;
    if (invalid_edit) return 128;
    if (slot) {
        const i32 next = static_cast<i32>(value) + delta;
        return static_cast<u32>(next < 0 ? 0 : next > 127 ? 127 : next);
    }
    const u32 choices[2][3] = {{16,48,112},{16,112,112}};
    const u32 size = model ? 2 : 3;
    u32 current = 0;
    while (current + 1 < size && value >= (choices[model][current] + choices[model][current + 1]) / 2) ++current;
    i32 next = static_cast<i32>(current) + delta;
    if (next < 0) next = 0;
    if (next >= static_cast<i32>(size)) next = static_cast<i32>(size) - 1;
    return next == static_cast<i32>(current) ? value : choices[model][next];
}
#if OPXY_MODEL_EDIT
// A modelEdit kit's editor: slot 0 one dial over every model of the kit (128 positions in
// each), eight a detent and sixteen on a fast turn, ends held; any other slot one value a
// detent within the key's model. With dial_override it answers dial_answer instead.
u32 dial_calls, dial_model, dial_slot, dial_value, dial_speed, dial_models = 3;
i32 dial_delta;
bool dial_override;
u32 dial_answer;
u32 dial_edit(u32 model, u32 slot, u32 value, i32 delta, u32 speed) {
    ++dial_calls; dial_model = model; dial_slot = slot; dial_value = value; dial_delta = delta; dial_speed = speed;
    if (dial_override) return dial_answer;
    const i32 here = static_cast<i32>(opxy::drum::modelPosition(model, value));
    const i32 low = slot ? static_cast<i32>(opxy::drum::modelPosition(model, 0)) : 0;
    const i32 high = static_cast<i32>(opxy::drum::modelPosition(slot ? model : dial_models - 1, 127));
    const i32 next = here + (slot ? delta : delta * (speed ? 16 : 8));
    return static_cast<u32>(next < low ? low : next > high ? high : next);
}
#endif
bool format(u32, i32, char*) { return false; }
// The send tracks (14, 15) hold no owned effect.
u32 get_engine(u32 selected) { if (selected >= 8) return 0; require(selected == track); return engine; }
// Per-hit locks (DrumLockStore.hpp): whether a step is held, the step-lock
// handles' held-step calls (a double over the real pool: a handle for each step
// it locks), the selected track's stored words (its track object at a
// stand-in address) and its live words as 8d5acea8 sets them.
bool held;
u32 held_step = 5, held_page = 2, written_step, written_index, written_value, writes;
// A turn as stock's controller hands it on (8d5ad2e8): [0] its continuous
// motion, a Q31 step stock adds to a continuous word (8d5ad254), [1] its signed
// detents, [2] its speed. A lock turn steps by detents, never by [0].
i32 turn_event[3];
void turn_by(i32 detents, i32 speed = 0) {
    turn_event[0] = detents * 0x00a3d70a;
    turn_event[1] = detents;
    turn_event[2] = speed;
}
const u32 kObject = 0x10000000;
i32 object[0x3864 / 4 + 58];
i32 live_set[58];
u32 live_sets, sets, loading, steps_asked;
u32 step_held() { return held; }
opxy::platform::step_locks::Pool lock_pool;
u32 step_handle[128], next_handle = 1;
u32 held_at() { return held_step + 16 * held_page; }
u32 track_object(u32 selected) { require(selected == track); return kObject; }
void live(u32 project, u32 selected, u32 index, i32 value) {
    require(project == 0x86bd027c && selected == track && index < 58);
    live_set[index] = value; ++live_sets;
}
u32 set(u32, u32 selected, u32 index, i32 value) { require(selected == track && index < 58); object[0x3864 / 4 + index] = value; ++sets; return 0; }
// Stock's scramble generator (8c0b5230), steady for the synth branch's tests;
// rolling, an LCG on its own state as stock's is, for the drum branch's.
bool rolling;
u32 generated;
i32 scrambled(u32 slot, u32 flag) {
    if (!rolling) return 0x1234;
    require(slot == 0 && flag == 0);
    generated = generated * 1664525u + 1013904223u;
    return static_cast<i32>(generated & 0x7fffffffu);
}
u32 stock_scrambles;
void stock_scramble() { ++stock_scrambles; }
// A pad's key-layer doubles: pads are codes 26..49 (stock's 8d5b8814), each the
// canonical key 53 + code - 26 at octave 0, 12 more an octave; one code may be held
// (M1, code 6, among others); stock's playing bytes; stock Drumline's one-pad scramble.
u32 held_code, stock_pad_scrambles, stock_pad_scrambled;
i32 octave;
unsigned char playing[2];
u32 is_pad(u32 code) { return code - 26 < 24; }
i32 track_octave(u32 selected) { require(selected == track); return octave; }
u32 canonical_pad(u32 code, i32 shift) { return static_cast<u32>(static_cast<i32>(code) + 27 + 12 * shift); }
u32 key_held(u32 code) { return held_code && code == held_code; }
void stock_pad_scramble(u32 pad) { ++stock_pad_scrambles; stock_pad_scrambled = pad; }
// Stock's default kit (8d582048 reads its choke groups at 0x8409fce0) and its reset.
u32 default_groups[24], stock_resets;
u32 stock_reset(u32, u32) { ++stock_resets; return 7; }
// The 33-model kit narrows its first control to 100 and its third to 40..50.
void narrow(u32, u32 slot, u8* low, u8* high) {
    require(*low == 0 && *high == 127);
    if (slot == 0) *low = *high = 100;
    if (slot == 2) { *low = 40; *high = 50; }
}
u32 stock_steps(u32, u32, u32* scale) { ++steps_asked; *scale = 2; return 0xffffffffu; }
// A kit's key (Stock.hpp drum_edit_key): the key stock holds for editing
// (0x8400dfc8, -1 for none), else the track's selected key, `key`. The last
// played key (8d4d6cb0), which stock's turn falls back on and latches, only a
// track without an owned kit reads.
u32 edit_latch = 0xffffffffu, played_key = 70, played_asks;
u32 get_key(u32 selected) { require(selected == track); return key; }
u32 get_played(u32 selected) { require(selected == track); ++played_asks; return played_key; }
}
// The step-lock handles as every build reaches them (startup.cpp's calls into the
// drum_locks service).
extern "C" u32 sdk_project_locks_held_value(u32 selected, u32 note, u32 field, i32* value) {
    require(selected == track && value);
    return held && lock_pool.get(step_handle[held_at()], note, field, *value);
}
u32 frames;
extern "C" void sdk_project_locks_frame() { ++frames; }
extern "C" void sdk_project_notice_frame() __asm__("sdk_project_notice_frame");
void sdk_project_notice_frame() {}
extern "C" u32 sdk_project_locks_held_set(u32 selected, u32 note, u32 field, u32 present, i32 value) {
    require(selected == track && held);
    u32& h = step_handle[held_at()];
    if (!h) h = next_handle++;
    if (present) require(lock_pool.set(h, note, field, value));
    else lock_pool.erase(h, note, field);
    written_step = held_at(); written_index = field; written_value = static_cast<u32>(value); ++writes;
    return true;
}
namespace {
u32 get_track() { return track; }
u32 get_shift() { return shifted; }
u32 canonical(u32 selected, u32 note) { require(selected == track); return shifted_octave && note == 53 ? 65 : note; }
const u32* top() { return &controller; }
void press(u32) { ++clicks; }
// Stock's Shift-press action (8c0b270e), as the shifted key handler calls it.
u32 shift_actions, shift_track, shift_code, shift_last;
void shift_action(u32 selected, u32 code, u32 last) {
    ++shift_actions; shift_track = selected; shift_code = code; shift_last = last;
}
void* region(u32 selected, u32 note, u32* scratch, u32 nearest) {
    note = canonical(selected, note);
    require(selected == track && note >= 53 && note < 77 && !nearest);
    *scratch = note - 53;
    return regions[note - 53];
}
void changed() { ++dirty; }
void publish(u32 note) { ++publications; last_key = note; }
u32 stock_edit(u32, u32, const u32*, u32) { ++fallback; return 1234; }
u32 turn(u32, u32 selected, u32 slot, u32) { require(selected == track); turned_slot = slot; return slot; }
const char* title(u32, u32) { return "stock"; }
u32 text(u32, const char*) { return 0; }
void shown_at(u32 a, u32 b, u32 c, u32 d, int line) {
    u8 slots[4]; sdk_synth_shown(track, slots);
    require_at(slots[0] == a && slots[1] == b && slots[2] == c && slots[3] == d, line);
}
#define shown(a, b, c, d) shown_at(a, b, c, d, __LINE__)
}

extern "C" {
// A drum kit's press pages its whole row, as the generated table marks it, on a
// key that has a second row (SynthControls.cpp second_row).
// Engine 37 groups its five models as two and three; engine 38 has 33, so it
// stores its keys in the prefix code.
static const opxy::u8 group_sizes[] = {2, 3};
static const opxy::u8 pad_bits[] = {5, 4};
static const char* const pad_labels[] = {"FILTER", "SRR"};
static bool pad_text(opxy::u32, opxy::i32, char*) { return false; }
static const char* const group_names[] = {"ONE", "TWO"};
static const opxy::platform::DrumMachine sdk_drum_machines_rows[] = {
    {reinterpret_cast<const char*>(34), ready, 2, defaults, label, name, count},
    {reinterpret_cast<const char*>(37), ready, 5, defaults, label, name, count, 2, group_sizes, group_names},
    {reinterpret_cast<const char*>(38), ready, 33, defaults, label, name, count, 0, nullptr, nullptr, 0,
     0, nullptr, 0, nullptr, nullptr, narrow},
    // padMix: engine 39 with groups, engine 40 without.
    {reinterpret_cast<const char*>(39), ready, 5, defaults, label, name, count, 2, group_sizes, group_names, 1},
    {reinterpret_cast<const char*>(40), ready, 2, defaults, label, name, count, 0, nullptr, nullptr, 1},
    // padMix with groups and two pad controls: FILTER (5 bits, signed) and SRR (4).
    {reinterpret_cast<const char*>(41), ready, 5, defaults, label, name, count, 2, group_sizes, group_names, 1,
     2, pad_bits, 1, pad_labels, pad_text},
    {reinterpret_cast<const char*>(42), ready, 2, defaults, label, name, count, 0, nullptr, nullptr,
     0, 0, nullptr, 0, nullptr, nullptr, nullptr, custom_edit},
#if OPXY_KIT_CONTROLS
    // The drum-kit controls (DrumKitControls.hpp): engine 43 with padVolume,
    // padRandom and trackEnvelope, engine 44 with padVolume, padRandom, ampEnvelope and groups.
    {reinterpret_cast<const char*>(43), ready, 2, defaults, label, name, count},
    {reinterpret_cast<const char*>(44), ready, 5, defaults, label, name, count, 2, group_sizes, group_names},
#endif
#if OPXY_MODEL_EDIT
    // modelEdit (DrumModelEdit.hpp): engine 45, three models, its first control one dial over them.
    {reinterpret_cast<const char*>(45), ready, 3, defaults, label, name, count},
#endif
};
const opxy::platform::DrumMachine* sdk_drum_machines = sdk_drum_machines_rows;
opxy::u32 sdk_drum_machine_count = sizeof(sdk_drum_machines_rows) / sizeof(sdk_drum_machines_rows[0]);
opxy::u8 sdk_drum_possible[256] = {};
opxy::u8* sdk_mod_marks = nullptr;
opxy::u32 sdk_mod_mark_count = 0;
#if OPXY_MODEL_EDIT
static const opxy::platform::DrumModelEdit sdk_drum_model_edits_rows[] = {
    {reinterpret_cast<const char*>(45), dial_edit},
#if OPXY_KIT_CONTROLS
    // An ampEnvelope kit with a dial keeps its keys' amp values across a turn into another model.
    {reinterpret_cast<const char*>(44), dial_edit},
#endif
};
const opxy::platform::DrumModelEdit* sdk_drum_model_edits = sdk_drum_model_edits_rows;
opxy::u32 sdk_drum_model_edit_count = sizeof(sdk_drum_model_edits_rows) / sizeof(sdk_drum_model_edits_rows[0]);
#endif
#if OPXY_KIT_CONTROLS
static const opxy::i32 kit_amp_words[] = {128 << 16, 8192 << 16, 0x7fff0000, 0x7fff0000};
static const opxy::platform::DrumKit sdk_drum_kits_rows[] = {
    {reinterpret_cast<const char*>(43), kKitVolume | kKitRandom | kKitTrack, nullptr},
    {reinterpret_cast<const char*>(44), 7, kit_amp_words},
};
const opxy::platform::DrumKit* sdk_drum_kits = sdk_drum_kits_rows;
opxy::u32 sdk_drum_kit_count = 2;
#endif
// Engine 50: a paged synth with a Shift row of eight amounts (SDK 1.13); engine 51
// the same synth without one.
static const char* const probe_shift_titles[] = {"s0", "s1", "s2", "s3", "s4", "s5", "s6", "s7"};
static const opxy::platform::SynthShift probe_shift = {8, {0, 0, 0, 0, 0, 0, 0, 0}, {10, 11, 12, 13, 14, 15, 16, 17}, probe_shift_titles};
static const opxy::platform::SynthControls sdk_synth_controls_rows[] = {
    {reinterpret_cast<const char*>(34), ready, {4,5,6,7,0,1,2,3}, 0, {}, format, false, true},
    {reinterpret_cast<const char*>(37), ready, {4,5,6,7,0,1,2,3}, 0, {}, format, false, true},
    {reinterpret_cast<const char*>(38), ready, {4,5,6,7,0,1,2,3}, 0, {}, format, false, true},
    {reinterpret_cast<const char*>(39), ready, {4,5,6,7,0,1,2,3}, 0, {}, format, false, true},
    {reinterpret_cast<const char*>(40), ready, {4,5,6,7,0,1,2,3}, 0, {}, format, false, true},
    {reinterpret_cast<const char*>(41), ready, {4,5,6,7,0,1,2,3}, 0, {}, format, false, true},
    {reinterpret_cast<const char*>(42), ready, {4,5,6,7,0,1,2,3}, 0, {}, format, false, true},
    {reinterpret_cast<const char*>(50), ready, {4,5,6,7,0,1,2,3}, 0, {}, format, false, true, 0, 0,
     0, {1, 1, 1, 1}, nullptr, {0, 0, 0, 0}, &probe_shift},
    {reinterpret_cast<const char*>(51), ready, {4,5,6,7,0,1,2,3}, 0, {}, format, false, true},
#if OPXY_KIT_CONTROLS
    {reinterpret_cast<const char*>(43), ready, {4,5,6,7,0,1,2,3}, 0, {}, format, false, true},
    {reinterpret_cast<const char*>(44), ready, {4,5,6,7,0,1,2,3}, 0, {}, format, false, true},
#endif
#if OPXY_MODEL_EDIT
    {reinterpret_cast<const char*>(45), ready, {4,5,6,7,0,1,2,3}, 0, {}, format, false, true},
#endif
};
const opxy::platform::SynthControls* sdk_synth_controls = sdk_synth_controls_rows;
opxy::u32 sdk_synth_control_count = sizeof(sdk_synth_controls_rows) / sizeof(sdk_synth_controls_rows[0]);
}

namespace {
// Stock's preset import (8d4e35a8) into the current pattern (8d587708) of the
// track at the preset's +4: here a pattern block of its own, which the import
// fills as stock does for a Drumline region: params << 16, the model byte, the
// pad word max(random << 16, 0), the level and pan bytes.
alignas(4) unsigned char preset_pattern[0x394c + 24 * 0x80];
alignas(4) u32 preset_object[2];
struct ImportedRegion { u8 model_byte; u32 params[4]; i32 random; signed char gain, pan; bool listed; };
ImportedRegion imported[24];
u32 imports;
unsigned char* preset_pad(u32 k) { return preset_pattern + 0x394c + k * 0x80; }
u32 preset_import(u32 preset, u32) {
    require(preset == 0x9000);
    ++imports;
    std::memset(preset_pattern + 0x394c, 0, 24 * 0x80);
    for (u32 k = 0; k < 24; ++k) {
        if (!imported[k].listed) continue;
        i32* words = reinterpret_cast<i32*>(preset_pad(k));
        for (u32 i = 0; i < 4; ++i) words[1 + i] = static_cast<i32>(imported[k].params[i] << 16);
        const i32 random = static_cast<i32>(static_cast<u32>(imported[k].random) << 16);
        words[5] = random < 0 ? 0 : random;
        preset_pad(k)[24] = imported[k].model_byte;
        preset_pad(k)[26] = static_cast<u8>(53 + k);
        preset_pad(k)[0x1d] = static_cast<u8>(imported[k].gain);
        preset_pad(k)[0x1e] = static_cast<u8>(imported[k].pan);
    }
    return 7;
}
// The current pattern (8d587708): the preset tests' own block while they load,
// else the track object the lock tests use.
bool loading_preset;
Address current_pattern(u32 selected) {
    if (!loading_preset) return static_cast<Address>(track_object(selected));
    require(selected == preset_object[1]);
    return reinterpret_cast<Address>(preset_pattern);
}
}

opxy::platform::Address opxy::platform::host_stock_address(Address address) {
    switch (address) {
    case kSelectedTrack: return reinterpret_cast<Address>(&track);
    case 0x080238bc: return reinterpret_cast<Address>(&page);
    case 0x8d58781c: return reinterpret_cast<Address>(&get_engine);
    case 0x8d4d6c98: return reinterpret_cast<Address>(&get_key);
    case 0x8d4d6cb0: return reinterpret_cast<Address>(&get_played);
    case 0x8400dfc8: return reinterpret_cast<Address>(&edit_latch);
    case 0x8d4d6f14: return reinterpret_cast<Address>(&get_track);
    case 0x8d51f184: return reinterpret_cast<Address>(&get_shift);
    case 0x8c0944b0: return reinterpret_cast<Address>(&top);
    case 0x8d51f1fc: return reinterpret_cast<Address>(&press);
    case 0x8c0b270e: return reinterpret_cast<Address>(&shift_action);
    case 0x8d58926c: return reinterpret_cast<Address>(&region);
    case 0x8d589210: return reinterpret_cast<Address>(&canonical);
    case 0x8d585ee8: return reinterpret_cast<Address>(&changed);
    case 0x8d4d5f18: return reinterpret_cast<Address>(&publish);
    case 0x8d4d5f60: return reinterpret_cast<Address>(&stock_edit);
    case 0x8d5ad5bc: return reinterpret_cast<Address>(&turn);
    case 0x8d4e35a8: return reinterpret_cast<Address>(&preset_import);
    case 0x8d587708: return reinterpret_cast<Address>(&current_pattern);
    case 0x9000: return reinterpret_cast<Address>(preset_object);
    case 0x9004: return reinterpret_cast<Address>(preset_object + 1);
    case 0x8d506c4c: return reinterpret_cast<Address>(&title);
    case 0x8d6011f0: return reinterpret_cast<Address>(&text);
    case 0x8d5b7e34: return reinterpret_cast<Address>(&step_held);
    case 0x8d5acea8: return reinterpret_cast<Address>(&live);
    case 0x8d5acf28: return reinterpret_cast<Address>(&set);
    case 0x8c0b5230: return reinterpret_cast<Address>(&scrambled);
    case 0x8d4d622c: return reinterpret_cast<Address>(&stock_scramble);
    case 0x8d5b8814: return reinterpret_cast<Address>(&is_pad);
    case 0x8d58f65c: return reinterpret_cast<Address>(&track_octave);
    case 0x8d5b89ac: return reinterpret_cast<Address>(&canonical_pad);
    case 0x8d5b7d7c: return reinterpret_cast<Address>(&key_held);
    case 0x8d4d60f4: return reinterpret_cast<Address>(&stock_pad_scramble);
    case 0x8d582048: return reinterpret_cast<Address>(&stock_reset);
    case 0x860c9b39: return reinterpret_cast<Address>(playing);
    case 0x860c9b3a: return reinterpret_cast<Address>(playing + 1);
    case 0x8c0b2468: return reinterpret_cast<Address>(&stock_steps);
    case 0x840a0528: return reinterpret_cast<Address>(&loading);
    case 0x1000: return reinterpret_cast<Address>(turn_event);
    default:
        if (address >= kObject && address < kObject + sizeof(object))
            return reinterpret_cast<Address>(object) + (address - kObject);
        if (address >= 0x8409fce0 && address < 0x8409fce0 + sizeof(default_groups))
            return reinterpret_cast<Address>(default_groups) + (address - 0x8409fce0);
        if (address >= reinterpret_cast<Address>(preset_pattern) &&
            address < reinterpret_cast<Address>(preset_pattern) + sizeof(preset_pattern)) return address;
        std::abort();
    }
}

#if OPXY_KIT_CONTROLS
// The drum-kit controls in a build with such a kit: every check in main runs on kits
// without them, unchanged; these run on engines 43 and 44.
namespace {
using namespace opxy;
using namespace opxy::platform;
u8* pad_bytes(u32 note) { return reinterpret_cast<u8*>(regions[note - 53]); }
bool cell(u32 position, u32 choice, const char* title, const char* value) {
    u8 got = 99;
    const char* named = nullptr;
    char text[16] = {};
    return sdk_drum_kit_readout(0, position, &got, &named, text) && got == choice && !std::strcmp(named, title) &&
           !std::strcmp(text, value);
}
bool no_cell(u32 position) {
    u8 got = 99;
    const char* named = nullptr;
    char text[16] = {};
    return !sdk_drum_kit_readout(0, position, &got, &named, text) && got == 99;
}
void turn_shift(u32 note, u32 position, i32 detents) {
    const u32 event[3] = {0, static_cast<u32>(detents), 0};
    sdk_drum_edit(note, 4 + position, event, 0);
}
i32& m2(u32 word) { return object[0x3864 / 4 + word]; }
void kit_controls_checks() {
    const u32 saved_engine = engine, saved_key = key;
    const bool saved_shift = shifted;
    shifted = true;
    // A kit without them: no cell, and M2's words stay stock's.
    engine = 34; key = 53;
    require(no_cell(2) && no_cell(3) && !sdk_drum_kit(34));
    m2(9) = 77;
    sdk_drum_amp_tick();
    require(m2(9) == 77);
    // Engine 43, key 60: unmarked, its level byte and pad word as stock left them. It
    // reads 0 dB and no random, as it plays.
    engine = 43; key = 60;
    pad_bytes(60)[24] = 0x10;   // stock's model byte: not the kit's
    pad_bytes(60)[kDrumLevel] = 5;
    regions[7][5] = 987654;
    require(cell(2, 30, "VOLUME", "0dB") && cell(3, 0, "RANDOM", "0%") && no_cell(0) && no_cell(1));
    u32 before = publications;
    turn_shift(60, 2, 3);   // its first edit sets it up: 0 dB, no random, then +3 dB
    require(publications == before + 1 && drum_marked(pad_bytes(60)[24]) && regions[7][5] == 0);
    require(static_cast<signed char>(pad_bytes(60)[kDrumLevel]) == 3 && cell(2, 33, "VOLUME", "+3dB"));
    turn_shift(60, 2, -40);
    require(cell(2, 0, "VOLUME", "-30dB") && static_cast<signed char>(pad_bytes(60)[kDrumLevel]) == -30);
    before = publications;
    turn_shift(60, 2, -1);   // at its floor: nothing
    require(publications == before);
    turn_shift(60, 2, 60);
    require(cell(2, 50, "VOLUME", "+20dB"));
    turn_shift(60, 3, 5);
    require(regions[7][5] == 5 * kKitRandomStep && cell(3, 5, "RANDOM", "5%"));
    turn_shift(60, 3, -10);
    require(regions[7][5] == 0 && cell(3, 0, "RANDOM", "0%"));
    turn_shift(60, 3, 127);
    turn_shift(60, 3, 1);
    require(regions[7][5] == 0x7fffffff && cell(3, 100, "RANDOM", "100%"));
    // The key's model and controls stay its defaults through those edits.
    u8 model = 99, raw[8];
    require(sdk_drum_values(0, &model, raw) && model == 1 && raw[0] == 20 && raw[7] == 60);
    // Shift's first two encoders stay the model and the choke group.
    turn_shift(60, 1, 2);
    require(drum_choke(pad_bytes(60)[24]) == 2 && static_cast<signed char>(pad_bytes(60)[kDrumLevel]) == 20);
    // A control turn on another unmarked key sets it up as well.
    key = 61;
    pad_bytes(61)[24] = 0x10;
    pad_bytes(61)[kDrumLevel] = 9;
    regions[8][5] = 987654;
    shifted = false;
    const u32 up[3] = {0, 1, 0};
    sdk_drum_edit(61, 0, up, 0);
    require(drum_marked(pad_bytes(61)[24]) && regions[8][5] == 0 && pad_bytes(61)[kDrumLevel] == 0);
    shifted = true;
    // Engine 44 groups its models: Shift's third encoder is its volume, and the key's
    // choke group stays as it is.
    engine = 44; key = 62;
    pad_bytes(62)[24] = 0x47;   // marked, choke group 4 (mute2)
    regions[9][5] = 0;
    pad_bytes(62)[kDrumLevel] = 0;
    {
        const u8 c[8] = {1, 2, 3, 4, 5, 6, 7, 8};
        require(drum_pack(0, c, regions[9] + 1));
    }
    turn_shift(62, 2, -6);
    require(cell(2, 24, "VOLUME", "-6dB") && pad_bytes(62)[24] == 0x47);
    // ampEnvelope: a key's amp values in its words' low halves are read past, and kept
    // across a Shift edit, a control edit and a held pad's scramble.
    const i32 amp[4] = {5 << 16, 1000 << 16, 20000 << 16, 300 << 16};
    for (u32 i = 0; i < 4; ++i) regions[9][1 + i] = kit_amp_store(regions[9][1 + i], amp[i]);
    require(sdk_drum_values(0, &model, raw) && model == 0 && raw[0] == 1 && raw[7] == 8);
    turn_shift(62, 3, 7);
    for (u32 i = 0; i < 4; ++i) require(kit_amp(regions[9][1 + i], -1) == amp[i]);
    shifted = false;
    sdk_drum_edit(62, 1, up, 0);
    require(sdk_drum_values(0, &model, raw) && raw[1] == 3);
    for (u32 i = 0; i < 4; ++i) require(kit_amp(regions[9][1 + i], -1) == amp[i]);
    rolling = true;
    sdk_drum_pad_scramble(62);
    rolling = false;
    for (u32 i = 0; i < 4; ++i) require(kit_amp(regions[9][1 + i], -1) == amp[i]);
    require(regions[9][5] == 7 * kKitRandomStep && sdk_drum_values(0, &model, raw));
    // M2 follows the selected key: its values go to words 8..11 ...
    for (u32 i = 0; i < 4; ++i) m2(8 + i) = 0;
    sdk_drum_amp_tick();
    for (u32 i = 0; i < 4; ++i) require(m2(8 + i) == amp[i]);
    before = publications;
    sdk_drum_amp_tick();
    require(publications == before);
    // ... and an M2 turn goes to the key.
    m2(9) = 2000 << 16;
    sdk_drum_amp_tick();
    require(publications == before + 1 && kit_amp(regions[9][2], -1) == (2000 << 16) && kit_amp(regions[9][1], -1) == amp[0]);
    // A key the kit has not stored shows the kit's defaults, and an M2 turn marks it,
    // set up as an edit sets a key up.
    key = 63;
    pad_bytes(63)[24] = 0x10;
    regions[10][5] = 987654;
    sdk_drum_amp_tick();
    for (u32 i = 0; i < 4; ++i) require(m2(8 + i) == kit_amp_words[i]);
    m2(11) = 100 << 16;
    sdk_drum_amp_tick();
    require(drum_marked(pad_bytes(63)[24]) && kit_amp(regions[10][4], -1) == (100 << 16) && regions[10][5] == 0);
    require(kit_amp(regions[10][2], -1) == kit_amp_words[1]);
    require(sdk_drum_values(0, &model, raw) && model == 0 && raw[7] == 63);
    // Engine 43's trackEnvelope keeps no amp values in its keys: M2's words 8..11 stay
    // the track's, and its keys' words read as plain controls.
    engine = 43; key = 60;
    for (u32 i = 0; i < 4; ++i) m2(8 + i) = 55 + static_cast<i32>(i);
    before = publications;
    sdk_drum_amp_tick();
    sdk_drum_amp_tick();
    for (u32 i = 0; i < 4; ++i) require(m2(8 + i) == 55 + static_cast<i32>(i));
    require(publications == before);
    for (u32 i = 0; i < sdk_drum_machine_count; ++i)
        if (sdk_drum_machines[i].engine() == 43) require(!sdk_drum_kit_unpack(sdk_drum_machines[i], regions[7], &model, raw));
    engine = saved_engine; key = saved_key; shifted = saved_shift;
}
}
#endif

#if OPXY_MODEL_EDIT
// modelEdit in a build with such a kit: every check in main runs on kits without it,
// unchanged; these run on engine 45 (and, with the drum-kit controls, 44).
namespace {
using namespace opxy;
using namespace opxy::platform;
bool values_of(u8& model, u8* raw) { return sdk_drum_values(0, &model, raw); }
void model_edit_checks() {
    const u32 saved_engine = engine, saved_key = key;
    const bool saved_shift = shifted;
    engine = 45; key = 53; shifted = false;
    shown(0,1,2,3);
    // Only the kits the table names have a model editor.
    require(drum_model_edit(*sdk_drum_machine(45)) == &sdk_drum_model_edits[0]);
    require(!drum_model_edit(*sdk_drum_machine(42)) && !drum_model_edit(*sdk_drum_machine(34)));
    const u8 start[8] = {120, 21, 22, 23, 24, 25, 26, 27};
    require(drum_pack(0, start, regions[0] + 1));
    reinterpret_cast<u8*>(regions[0])[24] = drum_mark(0);
    const u32 plus[3] = {0, 1, 0}, minus[3] = {0, static_cast<u32>(-1), 0}, fast[3] = {0, 1, 3};
    u8 model = 99, raw[8];
    u32 before = publications;
    // Within the model: the editor gets the key's model, the slot, its value, the detents
    // and the speed; the shared editor stores and publishes what it answers.
    sdk_drum_edit(53, 0, minus, 0);
    require(dial_model == 0 && dial_slot == 0 && dial_value == 120 && dial_delta == -1 && dial_speed == 0);
    require(values_of(model, raw) && model == 0 && raw[0] == 112 && publications == before + 1);
    // Past 127 into the next model: the model and that control move together and the key's
    // other controls stay.
    sdk_drum_edit(53, 0, plus, 0);
    sdk_drum_edit(53, 0, plus, 0);
    require(dial_model == 0 && dial_value == 120);
    require(values_of(model, raw) && model == 1 && raw[0] == 0 && raw[1] == 21 && raw[2] == 22);
    require(publications == before + 3 && last_key == 53);
    // And back below 0 into the previous one.
    sdk_drum_edit(53, 0, minus, 0);
    require(dial_model == 1 && dial_value == 0);
    require(values_of(model, raw) && model == 0 && raw[0] == 120);
    // The turn's speed reaches the editor, bounded to 0..127, as parameterEdit's does.
    sdk_drum_edit(53, 0, fast, 0);
    require(dial_speed == 3 && values_of(model, raw) && model == 1 && raw[0] == 8);
    const u32 faster[3] = {0, 1, 1000}, slower[3] = {0, 1, static_cast<u32>(-4)};
    sdk_drum_edit(53, 0, faster, 0);
    require(dial_speed == 127 && values_of(model, raw) && model == 1 && raw[0] == 24);
    sdk_drum_edit(53, 0, slower, 0);
    require(dial_speed == 0 && values_of(model, raw) && model == 1 && raw[0] == 32);
    // Delta is bounded to -127..127 before the editor sees it.
    const u32 huge[3] = {0, 0x80000000u, 0};
    sdk_drum_edit(53, 0, huge, 0);
    require(dial_delta == -127 && values_of(model, raw) && model == 0 && raw[0] == 0);
    // At the dial's first position a turn down changes and publishes nothing.
    before = publications;
    sdk_drum_edit(53, 0, minus, 0);
    require(publications == before && values_of(model, raw) && model == 0 && raw[0] == 0);
    // The last model's last position holds too.
    const u8 last[8] = {127, 21, 22, 23, 24, 25, 26, 27};
    require(drum_pack(2, last, regions[0] + 1));
    sdk_drum_edit(53, 0, plus, 0);
    require(publications == before && values_of(model, raw) && model == 2 && raw[0] == 127);
    // Another control moves within the model, as the kit answers it.
    sdk_drum_edit(53, 1, plus, 0);
    require(dial_slot == 1 && values_of(model, raw) && model == 2 && raw[1] == 22 && publications == before + 1);
    // An answer outside the kit's positions is ignored: nothing stored or published.
    dial_override = true;
    before = publications;
    for (u32 answer : {3u * 128, 0xffffffffu, 1000u}) {
        dial_answer = answer;
        sdk_drum_edit(53, 0, plus, 0);
        require(publications == before && values_of(model, raw) && model == 2 && raw[0] == 127);
    }
    // Any position inside is taken as it is, a jump of several models included.
    dial_answer = 5;
    sdk_drum_edit(53, 1, plus, 0);
    require(publications == before + 1 && values_of(model, raw) && model == 0 && raw[1] == 5 && raw[0] == 127);
    // A position in a model that does not use the turned control is ignored too: from the
    // second model's slot 2 into the first, which leaves slot 2 unnamed.
    const u8 second[8] = {10, 11, 12, 23, 24, 25, 26, 27};
    require(drum_pack(1, second, regions[0] + 1));
    before = publications;
    dial_answer = 9;
    sdk_drum_edit(53, 2, plus, 0);
    require(dial_slot == 2 && publications == before && values_of(model, raw) && model == 1 && raw[2] == 12);
    dial_answer = 2 * 128 + 9;   // the third model uses it
    sdk_drum_edit(53, 2, plus, 0);
    require(publications == before + 1 && values_of(model, raw) && model == 2 && raw[2] == 9 && raw[0] == 10);
    dial_answer = 5;
    sdk_drum_edit(53, 1, plus, 0);
    require(values_of(model, raw) && model == 0 && raw[1] == 5);
    dial_override = false;
    // An unnamed slot of the key's model (the first model's slot 2) never asks the editor,
    // and neither does a Shift encoder: Shift's first still turns the model, keeping controls.
    const u32 calls = dial_calls;
    sdk_drum_edit(53, 2, plus, 0);
    shifted = true;
    sdk_drum_edit(53, 4, plus, 0);
    require(dial_calls == calls && values_of(model, raw) && model == 1 && raw[0] == 10 && raw[1] == 5);
    shifted = false;
#if OPXY_KIT_CONTROLS
    // ampEnvelope: a key's amp values stay across a dial turn into another model.
    engine = 44; key = 62;
    reinterpret_cast<u8*>(regions[9])[24] = 0x47;
    const u8 near[8] = {124, 2, 3, 4, 5, 6, 7, 8};
    require(drum_pack(0, near, regions[9] + 1));
    const i32 amp[4] = {5 << 16, 1000 << 16, 20000 << 16, 300 << 16};
    for (u32 i = 0; i < 4; ++i) regions[9][1 + i] = kit_amp_store(regions[9][1 + i], amp[i]);
    dial_models = 5;
    sdk_drum_edit(62, 0, plus, 0);
    require(values_of(model, raw) && model == 1 && raw[0] == 4 && raw[1] == 2);
    for (u32 i = 0; i < 4; ++i) require(kit_amp(regions[9][1 + i], -1) == amp[i]);
    dial_models = 3;
#endif
    engine = saved_engine; key = saved_key; shifted = saved_shift;
}
}
#endif

int main() {
    using namespace opxy;
    using namespace opxy::platform;
    for (u32 pad = 0; pad < 24; ++pad) {
        regions[pad][0] = 123456;
        regions[pad][5] = 987654;
        reinterpret_cast<u8*>(regions[pad])[26] = static_cast<u8>(53 + pad);
    }
    u32 presses = 0;
    shown(0,1,2,3);
    sdk_synth_press(1); ++presses; shown(4,5,6,7);   // a press pages the whole row
    const u32 event[3] = {1000, 3, 2};
    sdk_drum_edit(53, 1, event, 0);   // the second encoder's second row, slot 5
    u8 model = 99, raw[8];
    const u8* record = reinterpret_cast<const u8*>(regions[0]);
    require(drum_marked(record[24]) && drum_unpack(regions[0] + 1, &model, raw));
    require(model == 0 && raw[5] == 28 && raw[1] == 21 && raw[0] == 20 && raw[7] == 53);
    require(publications == 1 && dirty == 1 && last_key == 53);
    shifted = true;
    // Shift and the second encoder choose the choke group: none, then 1..3.
    // The edit above kept stock's play mode 0, gate, which reads as none.
    require(drum_choke(record[24]) == 0 && !std::strcmp(sdk_drum_choke(0), "NONE"));
    sdk_drum_edit(53, 5, event, 0);
    require(publications == 2 && (record[24] >> 4) == 5 && !std::strcmp(sdk_drum_choke(0), "3"));
    require(sdk_drum_choke_choice(0) == 3);
    sdk_drum_edit(53, 5, event, 0);   // mute3 is the limit
    require(publications == 2);
    const u32 none[3] = {0, static_cast<u32>(-5), 0};
    sdk_drum_edit(53, 5, none, 0);
    require(publications == 3 && drum_marked(record[24]) && (record[24] >> 4) == 1);
    require(!std::strcmp(sdk_drum_choke(0), "NONE"));
    // Shift and the third and fourth encoders turn nothing.
    sdk_drum_edit(53, 6, event, 0);
    sdk_drum_edit(53, 7, event, 0);
    require(publications == 3);
    require(drum_unpack(regions[0] + 1, &model, raw) && raw[5] == 28 && raw[1] == 21 && model == 0);
    require(regions[0][0] == 123456 && regions[0][5] == 987654 && record[26] == 53);
    sdk_synth_turn(0, 0, 5, 0);
    require(turned_slot == 5);
    // A gap: the third encoder's slot 2 is blank and inert; the second row
    // pages in whole, its gap (slot 7) included.
    shifted = false;
    sdk_synth_press(3); ++presses; shown(0,1,2,3);
    sdk_drum_edit(53, 2, event, 0);
    require(publications == 3 && drum_unpack(regions[0] + 1, &model, raw) && raw[2] == 22);
    sdk_synth_press(2); ++presses; shown(4,5,6,7);
    sdk_drum_edit(53, 3, event, 0);   // slot 7, the gap: inert
    require(publications == 3);
    sdk_synth_press(0); ++presses; shown(0,1,2,3);

    // Shift and the first encoder choose the model, as on Drumline; the
    // controls stay.
    const u32 one[3] = {0, 1, 0};
    sdk_drum_edit(53, 4, one, 0);
    require(sdk_drum_values(0, &model, raw) && model == 1 && raw[5] == 28 && publications == 4);
    shown(0,1,2,3);
    sdk_drum_edit(53, 4, event, 0);   // the last model is the limit
    require(publications == 4);
    shifted = false;

    key = 54; shown(0,1,2,3);
    sdk_synth_press(1); ++presses; shown(0,1,2,3);   // the shorter model has no second row: a press stays
    sdk_drum_edit(54, 3, event, 0);   // nor a slot 3: inert
    require(publications == 4);
    require(!std::strcmp(sdk_drum_title(34, 1), "short"));
    key = 53;
    const u32 back[3] = {0, static_cast<u32>(-1), 0};
    shifted = true;
    sdk_drum_edit(53, 4, back, 0);
    shifted = false;
    require(sdk_drum_values(0, &model, raw) && model == 0 && publications == 5);
    sdk_synth_press(1); ++presses; shown(4,5,6,7);
    key = 54; shown(0,1,2,3);   // a key without a second row returns to the first
    key = 53;
    sdk_synth_press(1); ++presses; shown(4,5,6,7);
    sdk_synth_press(1); ++presses; shown(0,1,2,3);

    const u32 negative[3] = {0, static_cast<u32>(-100000), 0};
    sdk_drum_edit(53, 0, negative, 0);   // the first encoder edits slot 0 now
    require(sdk_drum_values(0, &model, raw) && raw[0] == 0 && model == 0);
    const u32 zero[3] = {};
    sdk_drum_edit(53, 1, zero, 0);
    require(publications == 6 && dirty == 6);

    // Parent note 53 can select canonical pad 65 in the other octave. GUI
    // defaults use the selected record's key, matching the audio mapper.
    shifted_octave = true;
    u8 expected_model, expected[8];
    defaults(65, &expected_model, expected);
    require(sdk_drum_values(0, &model, raw) && model == expected_model && !std::memcmp(raw, expected, 8));
    // A missing record key uses the same stock mapping as playback.
    reinterpret_cast<u8*>(regions[12])[26] = 0;
    require(sdk_drum_values(0, &model, raw) && !std::memcmp(raw, expected, 8));
    // A pad stored by the earlier eight-value layout (tag 10, unmarked) and a
    // marked pad with a model the kit lacks both keep the key's defaults.
    regions[12][1] = 0x2a000000; regions[12][2] = 0x15550000; regions[12][3] = 0x0aaa0000; regions[12][4] = 0x50550000;
    reinterpret_cast<u8*>(regions[12])[24] = 0x22;
    require(sdk_drum_values(0, &model, raw) && model == expected_model && !std::memcmp(raw, expected, 8));
    const u8 seven[8] = {7, 7, 7, 7, 7, 7, 7, 7};
    require(drum_pack(9, seven, regions[12] + 1));
    reinterpret_cast<u8*>(regions[12])[24] = drum_mark(0x22);
    require(sdk_drum_values(0, &model, raw) && model == expected_model && !std::memcmp(raw, expected, 8));
    require(drum_pack(1, seven, regions[12] + 1));
    require(sdk_drum_values(0, &model, raw) && model == 1 && !std::memcmp(raw, seven, 8));
    require((reinterpret_cast<u8*>(regions[12])[24] >> 4) == 2);   // stock's choke group kept
    require(sdk_drum_selected_pad(0) == 65);   // the screen's pad is the audio's
    require(sdk_drum_pad(0, 53) == 65 && sdk_drum_pad(0, 54) == 54);   // a played note's, the same way
    require(!sdk_drum_pad(0, 30) && !sdk_drum_pad(0, 128) && !sdk_drum_pad(8, 53));
    shifted_octave = false;
    require(sdk_drum_selected_pad(0) == 53);

    {
        // Model groups: Shift's first encoder chooses the group, keeping the
        // model's place in it; the second the model in the group; the third
        // the choke group; the fourth nothing.
        engine = 37; key = 54; shifted = true;
        const u32 up[3] = {0, 1, 0}, many[3] = {0, 3, 0}, back5[3] = {0, static_cast<u32>(-5), 0};
        u8 m = 99, v[8];
        require(sdk_drum_values(0, &m, v) && m == 1);   // group ONE, its second
        sdk_drum_edit(54, 4, up, 0);
        require(sdk_drum_values(0, &m, v) && m == 3);   // group TWO, its second
        const u32 before = publications;
        sdk_drum_edit(54, 4, up, 0);   // TWO is the last group
        require(publications == before && sdk_drum_values(0, &m, v) && m == 3);
        sdk_drum_edit(54, 5, many, 0);
        require(sdk_drum_values(0, &m, v) && m == 4);   // the group's last model is the limit
        sdk_drum_edit(54, 5, back5, 0);
        require(sdk_drum_values(0, &m, v) && m == 2);   // and its first
        sdk_drum_edit(54, 4, back5, 0);
        require(sdk_drum_values(0, &m, v) && m == 0);   // ONE, its first
        const u8* pad = reinterpret_cast<const u8*>(regions[1]);
        require(drum_choke(pad[24]) == 0);
        sdk_drum_edit(54, 6, up, 0);
        require(drum_choke(pad[24]) == 1 && !std::strcmp(sdk_drum_choke(0), "1"));
        const u32 still = publications;
        sdk_drum_edit(54, 7, up, 0);
        require(publications == still);

        // A paged kit: a press moves the whole row, slot 7 too though this
        // model leaves it unnamed. A 33-model kit keeps every control at 7
        // bits: a detent is one unit, to 127, and slot 7 keeps its value.
        engine = 38; key = 55; shifted = false;
        shown(0,1,2,3);
        sdk_synth_press(2); ++presses; shown(4,5,6,7);
        sdk_drum_edit(55, 2, up, 0);
        require(sdk_drum_values(0, &m, v) && m == 0 && v[6] == 27 && v[7] == 55 && v[5] == 25);
        const u32 far[3] = {0, 100, 0};
        sdk_drum_edit(55, 2, far, 0);
        require(sdk_drum_values(0, &m, v) && v[6] == 127);
        sdk_drum_edit(55, 2, back5, 0);
        require(sdk_drum_values(0, &m, v) && v[6] == 122);
        sdk_synth_press(0); ++presses; shown(0,1,2,3);
        engine = 34; key = 53;
    }

    {
        // padMix: Shift's first row is the model (every model, through the
        // groups), the choke group, the key's stock pan and its level; its
        // second, every key's, the pad fields: the kit's own pad controls on
        // positions 0 and 1, then FX I and FX II. Pan moves as stock's editor
        // does, (event[2] + 1) * event[1] a turn, within -100..100; level one
        // dB a detent, a cut within -30..0. Once a key is set up neither
        // changes the stored words or the mark.
        engine = 39; key = 56; shifted = true;
        u8* pad = reinterpret_cast<u8*>(regions[3]);
        const DrumMachine* kit = sdk_drum_machine(39);
        require(kit && kit->second_shift_row() && !sdk_drum_machine(37)->second_shift_row());
        for (u32 id = 39; id <= 41; ++id) {
            const DrumMachine* m = sdk_drum_machine(id);
            require(m->shift(0, false) == DrumMachine::kShiftModel && m->shift(1, false) == DrumMachine::kShiftChoke &&
                    m->shift(2, false) == DrumMachine::kShiftPan && m->shift(3, false) == DrumMachine::kShiftLevel);
            require(m->shift(2, true) == DrumMachine::kShiftPad2 && m->shift(3, true) == DrumMachine::kShiftPad3);
            require(!std::strcmp(m->pad_label(2), "FX I") && !std::strcmp(m->pad_label(3), "FX II"));
        }
        require(kit->shift(0, true) == DrumMachine::kShiftNone && kit->shift(1, true) == DrumMachine::kShiftNone);
        // Without padMix nothing moves: the third choke (groups) or nothing, the fourth nothing.
        require(sdk_drum_machine(37)->shift(2, true) == DrumMachine::kShiftChoke && sdk_drum_machine(37)->shift(0, false) == DrumMachine::kShiftGroup);
        require(sdk_drum_machine(34)->shift(2, false) == DrumMachine::kShiftNone);
        // A key as an SDK 1.9 kit or stock left it: a cut of 6 dB in its level
        // byte, as stock's default kit has, and stock's value in the pad word.
        // It plays and shows 0 dB with every field neutral, until the kit's
        // first edit sets it up: neutral fields, 0 dB and the mark, the
        // model and controls kept.
        pad[0x1d] = static_cast<u8>(-6);
        require(!drum_marked(pad[24]) && regions[3][5] == 987654);
        u8 old_model, old_values[8], new_model, new_values[8];
        require(sdk_drum_values(0, &old_model, old_values));
        require(sdk_drum_pan(0) == 0 && sdk_drum_level(0) == 0);
        u32 before = publications;
        const u32 fast[3] = {0, 3, 2}, slow[3] = {0, 1, 0}, down[3] = {0, static_cast<u32>(-1), 0};
        sdk_drum_edit(56, 6, fast, 0);
        require(static_cast<signed char>(pad[0x1e]) == 9 && sdk_drum_pan(0) == 9 && publications == before + 1);
        require(drum_ready(pad) && regions[3][5] == static_cast<i32>(kDrumPadReady) && pad[0x1d] == 0 &&
                sdk_drum_level(0) == 0);
        require(sdk_drum_values(0, &new_model, new_values) && new_model == old_model &&
                !std::memcmp(old_values, new_values, 8));
        i32 words[5];
        std::memcpy(words, regions[3], sizeof(words));
        const u8 mark = pad[24];
        const u32 left[3] = {0, static_cast<u32>(-100), 3};
        sdk_drum_edit(56, 6, left, 0);
        require(sdk_drum_pan(0) == -100 && publications == before + 2);
        sdk_drum_edit(56, 6, left, 0);   // the left end is the limit
        require(publications == before + 2);
        const u32 far[3] = {0, 127, 99};
        sdk_drum_edit(56, 6, far, 0);
        require(sdk_drum_pan(0) == 100);
        const u32 back[3] = {0, static_cast<u32>(-100), 0};
        sdk_drum_edit(56, 6, back, 0);
        require(sdk_drum_pan(0) == 0 && pad[0x1e] == 0);   // 0 is the centre
        before = publications;
        sdk_drum_edit(56, 7, slow, 0);   // 0 dB is the top: no boost
        require(publications == before && pad[0x1d] == 0);
        sdk_drum_edit(56, 7, down, 0);
        require(static_cast<signed char>(pad[0x1d]) == -1 && sdk_drum_level(0) == -1 && publications == before + 1);
        const u32 many[3] = {0, static_cast<u32>(-50), 7};   // one dB a detent, whatever the speed
        sdk_drum_edit(56, 7, many, 0);
        require(sdk_drum_level(0) == -30 && static_cast<signed char>(pad[0x1d]) == -30);
        // A boost stock stored (up to +20 dB) shows and plays as 0 dB; turning
        // up keeps it, turning down cuts from 0 dB.
        pad[0x1d] = 12;
        require(sdk_drum_level(0) == 0);
        before = publications;
        sdk_drum_edit(56, 7, slow, 0);
        require(pad[0x1d] == 12 && publications == before);
        // Every other edit of the key keeps it: its pan, and a control.
        sdk_drum_edit(56, 6, slow, 0);
        require(sdk_drum_pan(0) == 1 && pad[0x1d] == 12 && publications == before + 1);
        sdk_drum_edit(56, 6, down, 0);
        require(sdk_drum_pan(0) == 0 && pad[0x1d] == 12 && publications == before + 2);
        shifted = false;
        sdk_drum_edit(56, 0, slow, 0);
        sdk_drum_edit(56, 0, down, 0);
        require(pad[0x1d] == 12 && publications == before + 4);
        shifted = true;
        sdk_drum_edit(56, 7, down, 0);
        require(static_cast<signed char>(pad[0x1d]) == -1);
        require(!std::memcmp(words, regions[3], sizeof(words)) && pad[24] == mark);
        // The model scrolls every model, through the groups (5 models, groups
        // of 2 and 3); the choke group is on the second encoder.
        key = 53;
        const u32 up[3] = {0, 1, 0}, ten[3] = {0, 10, 0}, all_back[3] = {0, static_cast<u32>(-10), 0};
        sdk_drum_edit(53, 4, all_back, 0);
        u8 m, v[8];
        require(sdk_drum_values(0, &m, v) && m == 0);
        sdk_drum_edit(53, 4, up, 0); sdk_drum_edit(53, 4, up, 0);
        require(sdk_drum_values(0, &m, v) && m == 2);   // into the second group
        sdk_drum_edit(53, 4, ten, 0);
        require(sdk_drum_values(0, &m, v) && m == 4);   // the last model is the limit
        u8* first = reinterpret_cast<u8*>(regions[0]);
        const u32 choke_before = drum_choke(first[24]);
        sdk_drum_edit(53, 5, choke_before < 3 ? up : down, 0);
        require(drum_choke(first[24]) != choke_before);
        // The second row: every key has one, a short model's too (key 54).
        shifted = false;
        key = 54;
        sdk_synth_press(0); ++presses; shown(4,5,6,7);
        shifted = true;
        u8* other = reinterpret_cast<u8*>(regions[1]);
        i32* other_word = regions[1] + 5;
        before = publications;
        sdk_drum_edit(54, 4, up, 0);   // no pad controls here: positions 0 and 1 turn nothing
        sdk_drum_edit(54, 5, up, 0);
        require(publications == before);
        sdk_drum_edit(54, 6, up, 0);   // FX I: TRK to 0
        sdk_drum_edit(54, 7, ten, 0);  // FX II: TRK to 9, a percent a detent
        require(publications == before + 2 && drum_marked(other[24]));
        // Each amount in its byte (FX I +0x19, FX II +0x1b), its code the nearest
        // old step (0: 1, 9: 2), which older firmware plays.
        require(other[0x19] == drum_send_index_of_amount(0) && other[0x1b] == drum_send_index_of_amount(9));
        require(((static_cast<u32>(*other_word) >> 25) & 7) == 1 && ((static_cast<u32>(*other_word) >> 28) & 7) == 2);
        i32 values[4];
        sdk_drum_pad_values(0, values);
        require(!values[0] && !values[1] && values[2] == 1 && values[3] == 10);
        sdk_drum_edit(54, 6, back, 0);   // back to 0: TRK, the track's send
        sdk_drum_pad_values(0, values);
        require(!values[2] && other[0x1e] == 0 && other[0x1d] == 0);
        shifted = false;
        sdk_synth_press(0); ++presses; shown(0,1,2,3);
        // padMix without groups: the same first row.
        engine = 40; key = 53; shifted = true;
        sdk_drum_edit(53, 6, up, 0);
        sdk_drum_edit(53, 7, down, 0);
        require(sdk_drum_pan(0) == 1 && sdk_drum_level(0) == -1);
        first[0x1e] = first[0x1d] = 0;
        engine = 34; key = 53; shifted = false;
        require(sdk_drum_pan(8) == 0 && sdk_drum_level(8) == 0);   // no instrument track
    }

    {
        // Pad controls: positions 0 and 1 of the second Shift row, packed from
        // bit 16 of the pad word +0x14 (FILTER 16..20, SRR 21..24), then the
        // sends (FX I 25..27, FX II 28..30). A key the kit has not set up reads
        // neutral whatever stock left there, marked or not; its first edit sets
        // it up, the word the set-up value alone with that edit applied.
        engine = 41; key = 57; shifted = true;
        const DrumMachine* kit = sdk_drum_machine(41);
        require(kit->shift(0, true) == DrumMachine::kShiftPad && kit->shift(1, true) == DrumMachine::kShiftPad1);
        require(!std::strcmp(kit->pad_label(0), "FILTER") && !std::strcmp(kit->pad_label(1), "SRR"));
        i32* word = regions[4] + 5;
        u8* pad = reinterpret_cast<u8*>(regions[4]);
        require(!drum_marked(pad[24]));
        *word = 0x7a5a1234;   // a value stock left: bit 31 clear, its fields nonzero
        pad[0x1d] = static_cast<u8>(-2);
        i32 values[4] = {9, 9, 9, 9};
        sdk_drum_pad_values(0, values);
        require(!values[0] && !values[1] && !values[2] && !values[3] && sdk_drum_level(0) == 0);
        // Marked by an SDK 1.9 kit: still not set up, still neutral. Stock's
        // default kit's last key and every value its Drumline editor writes.
        pad[24] = drum_mark(pad[24]);
        for (u32 b = 0; b <= 200; ++b) {
            *word = b == 200 ? 0x26660000 : static_cast<i32>(b * 10737418u + 5368709u);
            require(!drum_ready(pad));
            values[0] = values[1] = values[2] = values[3] = 9;
            sdk_drum_pad_values(0, values);
            require(!values[0] && !values[1] && !values[2] && !values[3] && sdk_drum_level(0) == 0);
        }
        *word = 0x7a5a1234;
        shifted = false;
        sdk_synth_press(0); ++presses; shown(4,5,6,7);
        shifted = true;
        const u32 left[3] = {0, static_cast<u32>(-3), 0}, up[3] = {0, 1, 0}, far[3] = {0, 100, 0}, back[3] = {0, static_cast<u32>(-100), 0};
        u32 before = publications;
        sdk_drum_edit(57, 4, left, 0);   // FILTER three steps low-pass
        require(drum_marked(pad[24]) && publications == before + 1);
        require(static_cast<u32>(*word) == (((32u - 3u) << 16) | kDrumPadReady) && pad[0x1d] == 0);
        sdk_drum_pad_values(0, values);
        require(values[0] == -3 && !values[1] && !values[2] && !values[3]);
        sdk_drum_edit(57, 4, back, 0);
        sdk_drum_pad_values(0, values);
        require(values[0] == -16);
        sdk_drum_edit(57, 4, far, 0);
        sdk_drum_edit(57, 5, far, 0);
        sdk_drum_edit(57, 6, far, 0);    // FX I from TRK: 99
        sdk_drum_edit(57, 7, up, 0);
        sdk_drum_pad_values(0, values);
        require(values[0] == 15 && values[1] == 15 && values[2] == static_cast<i32>(drum_send_index_of_amount(99)) &&
                values[3] == static_cast<i32>(drum_send_index_of_amount(0)));
        // A fast turn: (speed + 1) a detent, so 0..100 takes a few detents.
        const u32 fast[3] = {0, 1, 4};
        sdk_drum_edit(57, 7, fast, 0);
        sdk_drum_pad_values(0, values);
        require(values[3] == static_cast<i32>(drum_send_index_of_amount(5)) && pad[0x1b] == drum_send_index_of_amount(5));
        sdk_drum_edit(57, 7, back, 0);
        sdk_drum_edit(57, 7, up, 0);
        require((static_cast<u32>(*word) >> 16 & 31) == 15 && (static_cast<u32>(*word) >> 21 & 15) == 15 &&
                (static_cast<u32>(*word) >> 25 & 7) == 7 && (static_cast<u32>(*word) >> 28 & 7) == 1);
        before = publications;
        sdk_drum_edit(57, 5, up, 0);     // the last step is the limit
        require(publications == before);
        // A project keeps the whole record. A preset keeps the word's top half
        // (`random`, restored shifted up 16), not the set-up value: the key it
        // restores plays every field neutral until the kit edits it again.
        const i32 saved = *word;
        *word = static_cast<i32>((static_cast<u32>(saved) >> 16) << 16);
        sdk_drum_pad_values(0, values);
        require(!drum_ready(pad) && !values[0] && !values[1] && !values[2] && !values[3]);
        *word = saved;
        // Another kit's edits leave the word alone.
        engine = 37; key = 57;
        const i32 kept = *word;
        sdk_drum_edit(57, 6, up, 0);
        require(*word == kept);   // another engine's track starts on its first row again
        shifted = false;
        engine = 34; key = 53;
    }

    {
        // A Shift press (stock's Shift-press action, through the hook at
        // 8c0b2730) switches a padMix kit's row, both ways, a short model's
        // key too; it never reaches stock's press recorder. Other kits, other
        // pages and other controllers keep stock's.
        engine = 39; key = 54; shifted = true;
        const u32 clicks_before = clicks;
        shown(0,1,2,3);
        require(sdk_drum_shift_press(0, 2)); shown(4,5,6,7);
        require(sdk_drum_shift_press(0, 0)); shown(0,1,2,3);
        require(!sdk_drum_shift_press(1, 0) && !sdk_drum_shift_press(0, 4));   // another track; no such encoder
        page = 1;
        require(!sdk_drum_shift_press(0, 0));
        page = 0;
        controller = 0x1234;
        require(!sdk_drum_shift_press(0, 0));
        controller = 0x8400dff8;
        shown(0,1,2,3);
        engine = 37;   // groups, no padMix: no second Shift row
        require(!sdk_drum_shift_press(0, 0));
        shown(0,1,2,3);
        require(clicks == clicks_before);
        engine = 34; key = 53; shifted = false;
    }

    {
        // Per-hit locks of a padMix kit's Shift fields (DrumLocks.hpp). Stock
        // routes Shift's turns to sdk_drum_edit unless a step is held; then
        // here, where they lock the held step's hits for the selected key in
        // the step-lock handles' pool (DrumLockStore.hpp), PAN included.
        engine = 41; key = 57; shifted = true;
        u32 project = 0x86bd027c;
        const u32 event = 0x1000;
        turn_by(1);
        turned_slot = 99;
        // No step held: a Shift turn that reaches here is stock's fine turn of
        // the engine control the position shows, as before.
        sdk_synth_turn(project, 0, 6, event);
        require(turned_slot == 2);
        held = true;
        // First row: MACHINE and CHOKE lock nothing; PAN and LEVEL lock the held
        // step (5 + 16 x page 2) for key 57, none through stock's editor.
        for (u32 position = 0; position < 2; ++position) {
            turned_slot = 99;
            require(sdk_synth_turn(project, 0, 4 + position, event) == 0 && turned_slot == 99 && !writes);
        }
        turn_by(15);
        require(sdk_synth_turn(project, 0, 6, event) == 1 && turned_slot == 99 && writes == 1);
        require(written_step == 37 && written_index == kHitPan && written_value == 15);
        turn_by(-3);
        sdk_synth_turn(project, 0, 7, event);
        require(turned_slot == 99 && writes == 2 && written_index == kHitLevel);
        DrumHitLocks shown;
        drum_lock_store_held(*sdk_drum_machine(41), 0, shown);
        require(shown.offset[kHitPan] == 15 && shown.offset[kHitLevel] == -3 && !shown.offset[kHitSend1]);
        require(sdk_drum_level(0) == -3);
        turn_by(-40);   // clamped at -30
        sdk_synth_turn(project, 0, 7, event);
        drum_lock_store_held(*sdk_drum_machine(41), 0, shown);
        require(shown.offset[kHitLevel] == -30 && writes == 3);
        sdk_synth_turn(project, 0, 7, event);
        require(writes == 3);   // no change, no write
        // Second row: FILTER and SRR, then FX I and FX II.
        shifted = false;
        sdk_synth_press(0); ++presses; shown(4,5,6,7);
        shifted = true;
        turn_by(2);
        sdk_synth_turn(project, 0, 4, event);
        require(writes == 4 && written_index == kHitPad1);
        turn_by(-1);
        sdk_synth_turn(project, 0, 5, event);
        require(writes == 5 && written_index == kHitPad2);
        drum_lock_store_held(*sdk_drum_machine(41), 0, shown);
        require(shown.offset[kHitPad1] == 2 && shown.offset[kHitPad2] == -1 && shown.offset[kHitLevel] == -30);
        // A send lock starts from what the key plays: key 57, set up, plays FX I
        // at its old code 3 (33), so a detent up locks 34; FX II from TRK, 0. A send
        // lock is kDrumSendLockBase + its index (DrumLocks.hpp).
        u8* pad = reinterpret_cast<u8*>(regions[4]);
        pad[24] = drum_mark(0x20);
        regions[4][5] = static_cast<i32>((3u << 25) | kDrumPadReady);
        turn_by(1);
        sdk_synth_turn(project, 0, 6, event);
        require(writes == 6 && written_index == kHitSend1);
        sdk_synth_turn(project, 0, 7, event);
        drum_lock_store_held(*sdk_drum_machine(41), 0, shown);
        require(shown.offset[kHitSend1] == drum_send_lock_of(drum_send_index_of_amount(34)) &&
                shown.offset[kHitSend2] == drum_send_lock_of(drum_send_index_of_amount(0)) && shown.offset[kHitLevel] == -30);
        turn_by(20, 9);    // fast: 10 a detent, at most 100
        sdk_synth_turn(project, 0, 7, event);
        drum_lock_store_held(*sdk_drum_machine(41), 0, shown);
        require(shown.offset[kHitSend2] == drum_send_lock_of(drum_send_index_of_amount(100)));
        turn_by(-30);
        sdk_synth_turn(project, 0, 7, event);
        drum_lock_store_held(*sdk_drum_machine(41), 0, shown);
        require(shown.offset[kHitSend2] == drum_send_lock_of(drum_send_index_of_amount(70)));
        // The Shift row shows what the step plays: the pad controls with their
        // offsets, a send with its override.
        i32 values[4];
        sdk_drum_pad_values(0, values);
        require(values[0] == 2 && values[1] == 0 && values[2] == static_cast<i32>(drum_send_index_of_amount(34)) &&
                values[3] == static_cast<i32>(drum_send_index_of_amount(70)));   // SRR clamps at its 0
        // Turned back to 0, a field is unlocked: FILTER from 2 by -2.
        turn_by(-2);
        sdk_synth_turn(project, 0, 4, event);
        drum_lock_store_held(*sdk_drum_machine(41), 0, shown);
        require(writes == 10 && !shown.offset[kHitPad1] && shown.offset[kHitPad2] == -1);
        i32 stored_value;
        require(!lock_pool.own(step_handle[37], 57, kHitPad1, stored_value));
        // Per key: another selected key shows and locks its own.
        key = 58;
        drum_lock_store_held(*sdk_drum_machine(41), 0, shown);
        require(!shown.any());
        turn_by(4);
        sdk_synth_turn(project, 0, 4, event);
        drum_lock_store_held(*sdk_drum_machine(41), 0, shown);
        require(shown.offset[kHitPad1] == 4 && !shown.offset[kHitLevel]);
        key = 57;
        drum_lock_store_held(*sdk_drum_machine(41), 0, shown);
        require(!shown.offset[kHitPad1] && shown.offset[kHitLevel] == -30);
        // Another held step has locks of its own.
        held_step = 6;
        drum_lock_store_held(*sdk_drum_machine(41), 0, shown);
        require(!shown.any());
        held_step = 5;
        // A lock walks its whole range a detent at a time, as the unlocked
        // field does (overnight-001 read the event's continuous word as the
        // step, so every turn landed on one end or the other). On step 7:
        // FILTER (signed 5 bits, -31..31 as a lock) one a detent, both ways,
        // to its ends; LEVEL one dB; PAN (speed + 1) a detent.
        held_step = 7;
        {
            const u32 ahead = writes;
            for (i32 n = 1; n <= 31; ++n) {
                turn_by(1);
                sdk_synth_turn(project, 0, 4, event);
                drum_lock_store_held(*sdk_drum_machine(41), 0, shown);
                require(shown.offset[kHitPad1] == n);
            }
            turn_by(1);
            sdk_synth_turn(project, 0, 4, event);   // at its end: no write
            require(writes == ahead + 31);
            for (i32 n = 30; n >= -31; --n) {
                turn_by(-1);
                sdk_synth_turn(project, 0, 4, event);
                drum_lock_store_held(*sdk_drum_machine(41), 0, shown);
                require(shown.offset[kHitPad1] == n || (n == 0 && !shown.offset[kHitPad1]));
            }
            turn_by(-1);
            sdk_synth_turn(project, 0, 5, event);   // SRR one step
            drum_lock_store_held(*sdk_drum_machine(41), 0, shown);
            require(shown.offset[kHitPad2] == -1);
        }
        // Back on the first row: LEVEL -1 dB, PAN 3 x (2 + 1) at speed 2.
        shifted = false;
        sdk_synth_press(0); ++presses; shown(0,1,2,3);
        shifted = true;
        turn_by(-1);
        sdk_synth_turn(project, 0, 7, event);
        turn_by(3, 2);
        sdk_synth_turn(project, 0, 6, event);
        drum_lock_store_held(*sdk_drum_machine(41), 0, shown);
        require(shown.offset[kHitLevel] == -1 && shown.offset[kHitPan] == 9);
        // A turn with no detents (motion only) locks nothing.
        {
            const u32 ahead = writes;
            turn_event[0] = 0x7fffffff; turn_event[1] = 0; turn_event[2] = 0;
            sdk_synth_turn(project, 0, 6, event);
            require(writes == ahead);
        }
        // The key stock edits: with a pad held for editing (0x8400dfc8) the Shift
        // row shows and locks it; without one, the selected key.
        edit_latch = 60;
        drum_lock_store_held(*sdk_drum_machine(41), 0, shown);
        require(!shown.any());
        turn_by(5);
        sdk_synth_turn(project, 0, 6, event);
        require(written_index == kHitPan);
        i32 latched;
        require(lock_pool.own(step_handle[held_at()], 60, kHitPan, latched) && latched == 5);
        require(sdk_drum_pan(0) == 5);
        edit_latch = 0xffffffffu;
        drum_lock_store_held(*sdk_drum_machine(41), 0, shown);
        require(shown.offset[kHitPan] == 9);
        // With none held, stock's turn falls back on the last played key
        // (8c0b14b4) and latches it (8c0b167a). On a kit's track the fallback is
        // the selected key and the latch keeps -1, so a turn edits the key the
        // screen shows, even in the frame a page or track change set -1, and it
        // follows the selected key; the SDK never writes the held key.
        require(sdk_drum_unheld_key(0) == 57 && sdk_drum_latch_key(0) == 0xffffffffu && !played_asks);
        edit_latch = sdk_drum_latch_key(0);   // the latch's store
        key = 58;
        require(sdk_drum_unheld_key(0) == 58 && drum_edit_key(0) == 58);
        const u32 frames_before = frames;
        sdk_send_refresh();
        require(edit_latch == 0xffffffffu && frames == frames_before + 1);   // and a frame for the handles
        // A pad held or chosen with Shift is stock's, whatever its key: one the
        // same as the selected key stays when the selected key moves.
        edit_latch = 58;
        key = 59;
        sdk_send_refresh();
        require(edit_latch == 58 && drum_edit_key(0) == 58);
        drum_lock_store_held(*sdk_drum_machine(41), 0, shown);
        require(!shown.any());                // key 58's locks, not 59's
        edit_latch = 0xffffffffu;             // a page change
        require(drum_edit_key(0) == 59);
        engine = 99;                          // not a kit: stock's own
        require(sdk_drum_unheld_key(0) == 70 && sdk_drum_latch_key(0) == 70 && played_asks == 2);
        engine = 41;
        key = 57;
        edit_latch = 0xffffffffu;
        shifted = false;
        sdk_synth_press(0); ++presses; shown(4,5,6,7);
        shifted = true;
        held_step = 5;
        // Unshifted, a held step locks the engine control shown, as before.
        shifted = false;
        sdk_synth_turn(project, 0, 1, event);
        require(turned_slot == 5);
        // A padMix kit without pad controls: FILTER and SRR's positions lock
        // nothing; FX I and FX II still lock.
        engine = 39;   // another engine: its encoders start on the first row
        sdk_synth_press(0); ++presses; shown(4,5,6,7);
        shifted = true;
        const u32 before = writes;
        turn_by(1);
        for (u32 position = 0; position < 2; ++position) {
            turned_slot = 99;
            require(sdk_synth_turn(project, 0, 4 + position, event) == 0 && turned_slot == 99);
        }
        require(writes == before);
        sdk_synth_turn(project, 0, 6, event);
        require(writes == before + 1);
        shifted = false;
        sdk_synth_press(0); ++presses; shown(0,1,2,3);
        // A kit without padMix keeps stock's fine-turn lock of the control shown.
        engine = 34; key = 53; shifted = true;
        sdk_synth_turn(project, 0, 6, event);
        require(turned_slot == 2);

        // No word is left to stock's editor: every lock word gets stock's own
        // step answer, M3's (16..19) included.
        engine = 41;
        u32 scale = 9, asked = steps_asked;
        const u32 words[] = {16, 17, 18, 19, 36, 37, 38};
        for (u32 index : words) {
            scale = 9;
            require(sdk_param_steps(0, index, &scale) == 0xffffffffu && steps_asked == ++asked);
        }

        const DrumMachine& kit = *sdk_drum_machine(41);
        i32 low, high;
        drum_lock_range(kit, kHitPad1, low, high);
        require(low == -31 && high == 31);
        drum_lock_range(kit, kHitPad2, low, high);
        require(low == -15 && high == 15);
        drum_lock_range(*sdk_drum_machine(39), kHitPad1, low, high);
        require(low == 0 && high == 0);
        // A stored value outside the field's range (a pool from elsewhere) shows as none.
        require(lock_pool.set(step_handle[37], 57, kHitPad2, 40));
        drum_lock_store_held(kit, 0, shown);
        require(!shown.offset[kHitPad2]);

        // PAN with a step held: the key's pan plus the step's offset, clamped.
        engine = 41; key = 57;
        pad[0x1e] = 90; pad[0x1d] = static_cast<u8>(-12);
        require(sdk_drum_pan(0) == 100 && sdk_drum_level(0) == -30);
        pad[0x1e] = static_cast<u8>(-20);
        require(sdk_drum_pan(0) == -5);
        held = false;
        require(sdk_drum_pan(0) == -20 && sdk_drum_level(0) == -12);
        sdk_drum_pad_values(0, values);
        require(values[0] == 0 && values[2] == static_cast<i32>(drum_send_index_of_code(3)) && values[3] == 0);
        pad[0x1e] = pad[0x1d] = 0;
        pad[24] = 0; regions[4][5] = 0;

        // Saved values: after scramble the per-hit words have no lock, stored
        // and live (stock's scramble leaves 36..41; whatever put one there).
        // Other kits keep stock's scramble.
        object[0x3864 / 4 + 36] = 0x10000; object[0x3864 / 4 + 37] = 0x20000; object[0x3864 / 4 + 38] = 0;
        object[0x3864 / 4 + 16] = 0x1111;
        live_sets = 0;
        sdk_synth_scramble(project, 0, 13, 77);
        require(!object[0x3864 / 4 + 36] && !object[0x3864 / 4 + 37] && object[0x3864 / 4 + 38] == kDrumPanTermNeutral);
        require(!live_set[36] && !live_set[37] && live_set[38] == kDrumPanTermNeutral && live_sets == 3);
        require(object[0x3864 / 4 + 13] == 77 && object[0x3864 / 4 + 16] == 0x1111);   // M3's are the scramble's
        engine = 34;
        object[0x3864 / 4 + 36] = 5;
        sdk_synth_scramble(project, 0, 13, 78);
        require(object[0x3864 / 4 + 36] == 5 && live_sets == 3);
        // Once a frame the selected kit's base is set back if it is not, never
        // while a project loads.
        engine = 41;
        loading = 1;
        sdk_send_refresh();
        require(object[0x3864 / 4 + 36] == 5 && live_sets == 3);
        loading = 0;
        sdk_send_refresh();
        require(!object[0x3864 / 4 + 36] && !live_set[36] && live_sets == 4);
        sdk_send_refresh();
        require(live_sets == 4);   // already neutral: nothing written
        // Project load's check of each pattern's track object: a padMix kit's
        // per-hit words with no lock, M3's words untouched, the alias as before.
        object[0x3864 / 4 + 36] = 9; object[0x3864 / 4 + 37] = 9; object[0x3864 / 4 + 38] = 0;
        object[0x3864 / 4 + 16] = 3;
        require(sdk_drum_load_engine(34, kObject) == 4 && object[0x3864 / 4 + 36] == 9);
        require(sdk_drum_load_engine(99, kObject) == 99 && object[0x3864 / 4 + 36] == 9);
        require(sdk_drum_load_engine(41, kObject) == 4);
        require(!object[0x3864 / 4 + 36] && !object[0x3864 / 4 + 37] && object[0x3864 / 4 + 38] == kDrumPanTermNeutral);
        require(object[0x3864 / 4 + 16] == 3 && object[0x3864 / 4 + 35] == 0 && object[0x3864 / 4 + 39] == 0);
        shifted = false; held = false;
        engine = 34; key = 53;
    }

    {
        // A padMix kit's preset: stock's import leaves each listed key's pad
        // fields in bits 16..30 (`random` << 16), its level and pan, and no
        // mark. Before, every such key played and showed neutral at 0 dB; now
        // the load sets up each key the preset marked, as loaded. Regions as
        // THUNDER's presets write them (brushes key 63, foundry key 60,
        // gamelan-shed key 55): FX II 33 (code 3); DRIVE 9; TUNE 2.
        const ImportedRegion kit_regions[3] = {
            {drum_mark(0x00), {7770, 18334, 24578, 10243}, 12288, -9, 30, true},
            {drum_mark(0x10), {11554, 19004, 1282, 12288}, 288, -13, 25, true},
            {drum_mark(0x00), {3919, 29741, 1439, 8192}, 2, -6, 10, true}};
        for (u32 k = 0; k < 24; ++k) imported[k] = ImportedRegion{};
        imported[10] = kit_regions[0];
        imported[7] = kit_regions[1];
        imported[2] = kit_regions[2];
        imported[4] = ImportedRegion{0x43, {0x0abc, 0, 0, 0}, 0x7a5a, -6, 0, true};   // a stock Drumline pad
        // A kit region naming no `random`: stock's import leaves the word the
        // preset reader gave it, 0 (DrumStorage.hpp).
        imported[5] = ImportedRegion{drum_mark(0x00), {7770, 18334, 24578, 10243}, 0, -3, 0, true};
        // A key the preset has no region for: stock's default kit's whole
        // entry, here its last key's (8403a7b4: 0x26660000), with a stock model
        // byte, never type 7.
        imported[23] = ImportedRegion{0x06, {0x2000, 0x4000, 0x4000, 0x4000}, 0x2666, -5, 0, true};
        preset_object[1] = 0;
        loading_preset = true;
        // Stock's import alone (what a preset load did before): nothing set up.
        preset_import(0x9000, 0);
        for (u32 k : {10u, 7u, 2u}) require(drum_marked(preset_pad(k)[24]) && !drum_ready(preset_pad(k)));
        // Through the hooked calls: engine 41 (padMix, FILTER 5 signed, SRR 4).
        *reinterpret_cast<u32*>(preset_pattern + 0x18) = 41;
        require(sdk_drum_preset_load(0x9000, 0) == 7 && imports == 2);
        for (u32 k : {10u, 7u, 2u, 5u}) require(drum_ready(preset_pad(k)));
        // Without `random`, every pad field 0: the sends follow the track.
        require(reinterpret_cast<const i32*>(preset_pad(5))[5] == static_cast<i32>(kDrumPadReady));
        require(!drum_ready(preset_pad(23)) && reinterpret_cast<const i32*>(preset_pad(23))[5] == 0x26660000);
        const i32* fx2 = reinterpret_cast<const i32*>(preset_pad(10));
        require(fx2[5] == static_cast<i32>((12288u << 16) | kDrumPadReady));
        require((static_cast<u32>(fx2[5]) >> 28 & 7) == 3 && static_cast<signed char>(preset_pad(10)[0x1d]) == -9 &&
                static_cast<signed char>(preset_pad(10)[0x1e]) == 30);
        require((static_cast<u32>(reinterpret_cast<const i32*>(preset_pad(7))[5]) >> 21 & 15) == 9);
        require((static_cast<u32>(reinterpret_cast<const i32*>(preset_pad(2))[5]) >> 16 & 31) == 2);
        // The stock pad, and every key the preset left out, stay as stock left them.
        require(!drum_ready(preset_pad(4)) && reinterpret_cast<const i32*>(preset_pad(4))[5] == 0x7a5a0000);
        require(!drum_ready(preset_pad(0)) && !reinterpret_cast<const i32*>(preset_pad(0))[5]);
        // A kit without padMix, a synth and an aux track's preset set nothing up.
        for (u32 engine : {34u, 99u}) {
            *reinterpret_cast<u32*>(preset_pattern + 0x18) = engine;
            sdk_drum_preset_load(0x9000, 0);
            for (u32 k : {10u, 7u, 2u}) require(!drum_ready(preset_pad(k)));
        }
        *reinterpret_cast<u32*>(preset_pattern + 0x18) = 41;
        preset_object[1] = 9;
        const u32 before = imports;
        sdk_drum_preset_load(0x9000, 0);
        require(imports == before + 1 && !drum_ready(preset_pad(10)));
        preset_object[1] = 0;
        loading_preset = false;
    }

    // A callback maps one detent straight to the next model-specific choice,
    // while the existing editor still owns storage, paging and publication.
    engine = 42; key = 53; shifted = false; shown(0,1,2,3);
    const u32 plus[3] = {0,1,0}, minus[3] = {0,static_cast<u32>(-1),0};
    const u8 initial[8] = {16,21,22,23,24,25,26,27};
    require(drum_pack(0, initial, regions[0] + 1));
    reinterpret_cast<u8*>(regions[0])[24] = drum_mark(0);
    sdk_drum_edit(53,0,plus,0);
    require(sdk_drum_values(0,&model,raw) && raw[0] == 48 && edit_speed == 0);
    // The turn's speed (event word two) reaches the callback, bounded to 0..127.
    const u32 fast[3] = {0,1,5};
    sdk_drum_edit(53,0,fast,0);
    require(sdk_drum_values(0,&model,raw) && raw[0] == 112 && edit_speed == 5);
    const u32 slower[3] = {0,static_cast<u32>(-1),static_cast<u32>(-3)}, faster[3] = {0,1,1000};
    sdk_drum_edit(53,0,slower,0);
    require(edit_speed == 0 && sdk_drum_values(0,&model,raw) && raw[0] == 48);
    sdk_drum_edit(53,0,faster,0);
    require(edit_speed == 127 && sdk_drum_values(0,&model,raw) && raw[0] == 112);
    const u32 boundary = publications;
    sdk_drum_edit(53,0,plus,0);
    require(publications == boundary);
    sdk_drum_edit(53,0,minus,0);
    require(sdk_drum_values(0,&model,raw) && raw[0] == 48);
    sdk_drum_edit(53,1,plus,0);
    require(sdk_drum_values(0,&model,raw) && raw[1] == 22);
    const u32 calls = edit_calls;
    sdk_drum_edit(53,2,plus,0);  // unnamed gap
    sdk_drum_edit(53,4,plus,0);  // Shift model, not an editable value
    require(edit_calls == calls);
    require(sdk_drum_values(0,&model,raw) && model == 1);
    sdk_drum_edit(53,0,plus,0);  // the short model skips its missing middle option
    require(sdk_drum_values(0,&model,raw) && raw[0] == 112);
    sdk_drum_edit(53,4,minus,0);
    sdk_synth_press(0); ++presses; shown(4,5,6,7);
    sdk_drum_edit(53,0,plus,0);
    require(sdk_drum_values(0,&model,raw) && raw[4] == 25);
    invalid_edit = true;
    const u32 rejected = publications;
    sdk_drum_edit(53,0,plus,0);
    require(publications == rejected && sdk_drum_values(0,&model,raw) && raw[4] == 25);
    invalid_edit = false;
    const u32 huge[3] = {0,0x80000000u,0};
    sdk_drum_edit(53,0,huge,0);
    require(edit_delta == -127 && sdk_drum_values(0,&model,raw) && raw[4] == 0);
    sdk_synth_press(0); ++presses; shown(0,1,2,3);
    engine = 34;
    {
        // The track menu's scramble (#324). Its drum check reads an owned kit
        // as Drumline (4), so the kit takes the drum branch, which re-rolls
        // every key's model and each control the model uses, keeps the rest
        // and each choke group, marks and publishes every key, then the change.
        // Every other track keeps stock's: its engine, and Drumline's branch.
        i32 saved[24][32];
        std::memcpy(saved, regions, sizeof(regions));
        const u32 saved_engine = engine, saved_key = key, saved_publications = publications, saved_dirty = dirty,
                  saved_last = last_key;
        rolling = true;
        engine = 34; key = 53;
        require(sdk_scramble_engine(0) == 4);
        for (u32 pad = 0; pad < 24; ++pad) {
            u8* record = reinterpret_cast<u8*>(regions[pad]);
            record[24] = static_cast<u8>(pad % 4 == 0 ? (2 << 4) | 3 : 0);   // a choke group on every fourth, unmarked
        }
        const u32 before = publications, changes = dirty;
        u32 seen[2] = {};
        for (u32 round = 0; round < 8; ++round) {
            u8 was[24][8];
            for (u32 pad = 0; pad < 24; ++pad) { u8 m; key = 53 + pad; require(sdk_drum_values(0, &m, was[pad])); }
            key = 53;
            sdk_drum_scramble();
            require(publications == before + 24 * (round + 1) && dirty == changes + round + 1 && !stock_scrambles);
            require(last_key == 76);
            for (u32 pad = 0; pad < 24; ++pad) {
                const u8* record = reinterpret_cast<const u8*>(regions[pad]);
                require(drum_marked(record[24]) && (record[24] >> 4) == (pad % 4 == 0 ? 2u : 0u));
                u8 m = 99, v[8];
                require(drum_unpack(regions[pad] + 1, &m, v) && m < 2);
                ++seen[m];
                for (u32 slot = 0; slot < 8; ++slot) require(v[slot] <= 127);
                if (m == 0) require(v[2] == was[pad][2] && v[7] == was[pad][7]);   // unnamed in the full model: kept
                if (m == 1) for (u32 slot = 3; slot < 8; ++slot) require(v[slot] == was[pad][slot]);   // beyond the short model's count
                // Not a padMix kit: the pad word stays as it was.
                require(regions[pad][0] == saved[pad][0] && regions[pad][kDrumPadWord / 4] == saved[pad][kDrumPadWord / 4]);
            }
        }
        require(seen[0] > 20 && seen[1] > 20);   // both models come up
        u8 first[8], again[8], m;
        key = 53;
        require(sdk_drum_values(0, &m, first));
        sdk_drum_scramble();
        require(sdk_drum_values(0, &m, again) && std::memcmp(first, again, 8));   // each scramble differs
        // A kit's own range: the 33-model kit's first control is always 100,
        // its third 40..50; models past the 4-bit layout come up too.
        engine = 38; key = 55;
        require(sdk_scramble_engine(0) == 4);
        sdk_drum_scramble();
        bool wide = false;
        for (u32 pad = 0; pad < 24; ++pad) {
            u8 v[8];
            key = 53 + pad;
            require(sdk_drum_values(0, &m, v) && m < 33 && v[0] == 100);
            if (m != 0) require(v[2] >= 40 && v[2] <= 50);   // the full model leaves slot 2 unnamed
            wide = wide || m > 15;
        }
        require(wide);
        // padMix: a key the kit never set up is set up as its first edit would
        // be, at 0 dB with neutral fields; a set-up key keeps its level, pad
        // controls and sends. Pan and the choke group stay on both.
        engine = 41; key = 53;
        u8* fresh = reinterpret_cast<u8*>(regions[0]);
        u8* tuned = reinterpret_cast<u8*>(regions[1]);
        fresh[24] = 0x20; regions[0][kDrumPadWord / 4] = 0x26660000; fresh[kDrumLevel] = 7; fresh[kDrumPan] = 30;
        const i32 fields = static_cast<i32>((0x0bu << 16) | (5u << 25) | kDrumPadReady);
        tuned[24] = drum_mark_choke(2); regions[1][kDrumPadWord / 4] = fields;
        tuned[kDrumLevel] = static_cast<u8>(-6); tuned[kDrumPan] = static_cast<u8>(-40);
        require(!drum_ready(fresh) && drum_ready(tuned));
        sdk_drum_scramble();
        require(drum_ready(fresh) && regions[0][kDrumPadWord / 4] == static_cast<i32>(kDrumPadReady) &&
                fresh[kDrumLevel] == 0 && fresh[kDrumPan] == 30 && (fresh[24] >> 4) == 2);
        require(drum_ready(tuned) && regions[1][kDrumPadWord / 4] == fields &&
                static_cast<signed char>(tuned[kDrumLevel]) == -6 && static_cast<signed char>(tuned[kDrumPan]) == -40 &&
                drum_choke(tuned[24]) == 2);
        for (u32 pad = 0; pad < 24; ++pad) {
            key = 53 + pad;
            require(sdk_drum_values(0, &m, first) && m < 5 && drum_ready(regions[pad]));
        }
        engine = 40;
        require(sdk_scramble_engine(0) == 4);
        sdk_drum_scramble();
        require(!stock_scrambles);
        // Stock's Drumline keeps its own branch; anything else keeps its engine.
        engine = 4;
        require(sdk_scramble_engine(0) == 4);
        sdk_drum_scramble();
        require(stock_scrambles == 1);
        engine = 77;
        require(sdk_scramble_engine(0) == 77);
        // A kit that isn't loaded: stock's editor and scramble would store Drumline's sounds in its pads.
        engine = 78;
        drum_mark_engine(78, kDrumKnown);
        i32 kept[sizeof(regions) / sizeof(i32)];
        std::memcpy(kept, regions, sizeof(regions));
        const u32 turned[3] = {0, 5, 0}, edits = fallback;
        require(sdk_scramble_engine(0) == 4);
        sdk_drum_scramble();
        require(sdk_drum_edit(53, 0, turned, 0) == 0 && fallback == edits && stock_scrambles == 1 &&
                !std::memcmp(kept, regions, sizeof(regions)));
        rolling = false;
        std::memcpy(regions, saved, sizeof(regions));
        engine = saved_engine; key = saved_key; publications = saved_publications; dirty = saved_dirty;
        last_key = saved_last;
    }

    {
        // Shift and a pad (the shifted key handler's pad check, 8c0b2978): on an owned
        // kit the pad is held for per-key editing, its canonical key at the track's
        // octave, as stock holds a Drumline pad; not while playing, not for a key that
        // is no pad, and never on another engine (stock holds Drumline's itself).
        const u32 saved_engine = engine, saved_latch = edit_latch;
        engine = 41; edit_latch = 60;
        require(sdk_drum_shift_pad(30) == 1 && edit_latch == 57 && drum_edit_key(0) == 57);
        octave = 1;
        require(sdk_drum_shift_pad(27) == 1 && edit_latch == 66);
        octave = 0;
        for (u32 other_key : {12u, 25u, 50u, 53u, 55u, 57u})   // no pad: past 26..49
            require(sdk_drum_shift_pad(other_key) == 0 && edit_latch == 66);
        playing[1] = 1;
        require(sdk_drum_shift_pad(31) == 1 && edit_latch == 66);
        playing[1] = 0;
        for (u32 other : {4u, 3u, 34u + 43u}) {
            engine = other;
            require(sdk_drum_shift_pad(32) == 1 && edit_latch == 66);
        }

        // A pad held and key code 6 (the key-down handler's held-pad action, 8c0b309c):
        // an owned kit's held key alone is re-rolled, as its track scramble rolls each
        // key; Drumline and every other engine keep stock's own test and scramble.
        i32 saved[24][32];
        std::memcpy(saved, regions, sizeof(regions));
        const u32 saved_publications = publications, saved_dirty = dirty, saved_last = last_key;
        rolling = true;
        engine = 41;
        // 8c0b2068 shows an owned kit's held pad on Drumline's page (4), never the drum
        // sampler's; every other engine keeps its own.
        require(sdk_drum_held_pad_engine(0) == 4);
        for (u32 other : {3u, 4u, 34u + 43u}) {
            engine = other;
            require(sdk_drum_held_pad_engine(0) == other);
        }
        engine = 41;
        const u32 before = publications, changes = dirty;
        bool moved = false;
        for (u32 round = 0; round < 6; ++round) {
            i32 was[24][32];
            std::memcpy(was, regions, sizeof(regions));
            sdk_drum_pad_scramble(58);
            require(publications == before + round + 1 && dirty == changes + round + 1 && last_key == 58);
            // The key keeps its model: a held pad's scramble re-rolls only its controls, as
            // stock's does.
            u8 kept = 99, now = 98, values[8];
            if (round) require(drum_unpack(was[5] + 1, &kept, values));
            require(drum_unpack(regions[5] + 1, &now, values) && (!round || now == kept));
            for (u32 pad = 0; pad < 24; ++pad)
                if (pad != 5) require(!std::memcmp(regions[pad], was[pad], sizeof(was[pad])));
            moved = moved || std::memcmp(regions[5], was[5], sizeof(was[5]));
            require(drum_marked(reinterpret_cast<const u8*>(regions[5])[24]) && drum_ready(regions[5]));
        }
        require(moved && !stock_pad_scrambles);
        // M4's reset: the key back to the kit's defaults (defaults(): model 1 for key 58,
        // controls 20 + slot, the last the key), marked with stock's default choke group, every pad field
        // neutral, its sends TRK, 0 dB and centred; the pads beside it untouched.
        u8* pad = reinterpret_cast<u8*>(regions[5]);
        regions[5][kDrumPadWord / 4] = static_cast<i32>((7u << 16) | (5u << 25) | kDrumPadReady);
        pad[0x19] = 40; pad[0x1b] = 9; pad[kDrumLevel] = static_cast<u8>(-12); pad[kDrumPan] = 33;
        default_groups[5] = 2;
        i32 beside[32];
        std::memcpy(beside, regions[6], sizeof(beside));
        const u32 resets_before = publications;
        require(sdk_drum_pad_reset(0, 58) == 1 && publications == resets_before + 1 && last_key == 58);
        u8 reset_model = 99, reset_controls[8];
        require(drum_unpack(regions[5] + 1, &reset_model, reset_controls) && reset_model == 1);
        for (u32 slot = 0; slot < 8; ++slot) require(reset_controls[slot] == (slot == 7 ? 58u : 20u + slot));
        require(drum_marked(pad[24]) && drum_choke(pad[24]) == 1 && (pad[24] >> 4) == 2);
        require(regions[5][kDrumPadWord / 4] == static_cast<i32>(kDrumPadReady) && !pad[0x19] && !pad[0x1b]);
        require(!pad[kDrumLevel] && !pad[kDrumPan] && !std::memcmp(beside, regions[6], sizeof(beside)));
        engine = 4;
        require(sdk_drum_pad_reset(0, 60) == 7 && stock_resets == 1);
        sdk_drum_pad_scramble(60);
        require(stock_pad_scrambles == 1 && stock_pad_scrambled == 60);
        held_code = 0;
        rolling = false;
        std::memcpy(regions, saved, sizeof(regions));
        engine = saved_engine; edit_latch = saved_latch;
        publications = saved_publications; dirty = saved_dirty; last_key = saved_last;
    }

    {
        // A synth with a Shift row (engine 50): with Shift held, a press (stock's
        // shifted key handler, through the hook at 8c0b2a5e) switches its pages as a
        // press without Shift does, and the row the header names follows (the
        // display's line is the same page, shift_page). Stock's Shift-press action
        // still runs first, with its arguments, and the press recorder never sees it.
        // Another track, encoder, page or controller, a synth without a row and a kit
        // keep stock's alone. (The row's values read the track's words directly, which
        // this double doesn't map, so the titles stand for the row shown.)
        const u32 saved_engine = engine, saved_key = key;
        auto titled = [](u32 machine, u32 position, const char* expected) {
            return std::strcmp(sdk_synth_title(machine, position), expected) == 0;
        };
        engine = 50; shifted = true;
        const u32 clicks_before = clicks;
        u32 actions = shift_actions;
        shown(0,1,2,3);
        require(titled(50, 1, "s1") && titled(50, 3, "s3"));
        sdk_synth_shift_press(0, 12, 0x2000); shown(4,5,6,7);
        require(shift_actions == ++actions && shift_track == 0 && shift_code == 12 && shift_last == 0x2000);
        require(titled(50, 0, "s4") && titled(50, 1, "s5"));
        sdk_synth_shift_press(0, 10, 0x2000); shown(0,1,2,3);
        require(shift_actions == ++actions && titled(50, 1, "s1"));
        sdk_synth_shift_press(1, 10, 0x2000);                   // another track
        sdk_synth_shift_press(0, 14, 0x2000);                   // no such encoder
        sdk_synth_shift_press(0, 9, 0x2000);
        page = 1;
        sdk_synth_shift_press(0, 10, 0x2000);
        page = 0;
        controller = 0x1234;
        sdk_synth_shift_press(0, 10, 0x2000);
        controller = 0x8400dff8;
        shown(0,1,2,3);
        require(shift_actions == actions + 5 && clicks == clicks_before);
        actions = shift_actions;
        // Without Shift, a press pages it as before and the header is stock's; the
        // row keeps the page, so Shift then names page 2's entries.
        shifted = false;
        sdk_synth_press(1); ++presses; shown(4,5,6,7);
        require(titled(50, 1, "stock"));
        shifted = true;
        require(titled(50, 1, "s5"));
        shifted = false;
        sdk_synth_press(2); ++presses; shown(0,1,2,3);
        require(shift_actions == actions);
        // A synth without a row, and a kit: a Shift press reaches stock's action only.
        shifted = true;
        engine = 51;
        shown(0,1,2,3);
        sdk_synth_shift_press(0, 11, 0x2000); shown(0,1,2,3);
        require(titled(51, 1, "stock"));
        engine = 39; key = 54;
        shown(0,1,2,3);
        sdk_synth_shift_press(0, 11, 0x2000); shown(0,1,2,3);
        require(shift_actions == actions + 2 && clicks == clicks_before + 2);
        engine = saved_engine; key = saved_key; shifted = false;
    }

#if OPXY_KIT_CONTROLS
    kit_controls_checks();
#endif
#if OPXY_MODEL_EDIT
    model_edit_checks();
#endif
    ownership = 0;
    require(sdk_drum_edit(53, 0, one, 0) == 1234 && fallback == 1);
    require(!sdk_drum_values(0, &model, raw));
    require(!sdk_drum_selected_pad(0));
    shown(0,1,2,3);
    sdk_synth_press(0); ++presses; shown(0,1,2,3);
    require(clicks == presses);
    return 0;
}
