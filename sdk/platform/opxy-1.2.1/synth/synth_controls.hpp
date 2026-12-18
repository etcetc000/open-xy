// Owned synth/FX controls: generated metadata for alternate selection,
// continuous fine turns, enum steps and synth captions; GUI state lives in
// synth_controls.cpp.
#pragma once
#include <opxy/types.hpp>

namespace opxy { namespace parameters { struct ParameterDescriptor; }}

namespace opxy { namespace platform {
// A synth's Shift row (SDK 1.13, synth_shift.hpp): count entries, entry i under
// page i / 4 at position i % 4. choices[i] is an enum's choice count (2..128),
// synth_shift::kContinuous for a 0..100 amount or kAbsent for an empty entry;
// defaults[i] the field a word without the mark plays; titles name each entry
// (empty when absent). The machine's format captions entry i as slot 8 + i.
struct SynthShift {
    u8 count;
    u8 choices[8];
    u8 defaults[8];
    const char* const* titles;
};
// A synth or effect. Pressing a synth encoder moves its
// position from slot s to next[s]; each position starts on its own slot 0..3,
// and a slot no position reaches maps to itself. A paged synth's press moves
// all four positions, switching between its two pages. steps[s] is an enum
// slot's choice count (2..255; 0 for other slots and larger enums): each
// detent moves one choice. The table holds the selected machines' rows, copied
// from their records at startup (machine_tables.cpp).
struct SynthControls {
    const char* id;  // absolute symbol: the engine or effect ID, supplied at link time
    int (*ready)();
    u8 next[parameter_slots];
    u32 continuous;
    u8 steps[parameter_slots];
    bool (*format)(u32 slot, i32 value, char* text);
    bool effect;
    bool page;
    u8 hidden_pages;  // stock instrument pages the synth hides, by page index (bit 1 envelope, 2 filter)
    u8 absent;  // bit s: slot s is an empty placeholder, shown blank and never edited
    // An effect's shift row (SDK 1.7, shift_row.hpp): its control count, each
    // one's choice count, and titles; formats caption it as slots 8..11.
    u8 shift;
    u8 shift_choices[4];
    const char* const* shift_titles;
    // A sample engine's own screen (SDK 1.10, resources.stockShift): for each
    // encoder, 0 keeps Shift's fine turn of the machine's own control, and a
    // stock_shift code below gives the Shift turn to the stock sampler page instead.
    u8 stock_shift[4];
    // A synth's Shift row, or null (SDK 1.13).
    const SynthShift* synth_shift;
    u32 engine() const { return static_cast<u32>(reinterpret_cast<__UINTPTR_TYPE__>(id)); }
};
// The stock sampler page's own turns a stockShift entry names: the page's
// encoder e (0..3) unshifted is 1 + e (start, loop start, loop end, end), with
// Shift 5 + e (direction, tune, crossfade, gain). A window moves a pair of
// markers by the same turn: the start and end, or the loop start and end.
namespace stock_shift {
const u8 kNone = 0, kShifted = 5, kWindow = 9, kLoopWindow = 10;
}
// An owned effect on send track 14 or 15 as its own page shows it (SDK 1.7):
// each position's shown slot, value, title and caption, every control's
// current value, and its shift row. While Shift is held on an effect with a
// shift row, the titles and captions are the row's. GUI only.
struct SendView {
    u8 shown[page_controls];
    i32 values[page_controls];
    i32 slots[parameter_slots];
    const char* titles[page_controls];
    char texts[page_controls][16];
    bool shift;
    u8 choices[4];
};
// Preserve v1 GUI rounding and delegate stock send captions to the device.
enum class LegacyStyle : u16 { Stock, Choice, Division, Ratio, Amount };
struct LegacyCaption {
    LegacyStyle style;
    u16 count;
    const void* data;
};
bool legacyCaption(const LegacyCaption& item, i32 word, char* text);
template<const auto& Entries> bool formatControls(u32 slot, i32 word, char* text) {
    return slot < sizeof(Entries) / sizeof(*Entries) && legacyCaption(Entries[slot], word, text);
}
// Keep only the table lookup in each record. All descriptor tables share
// the same out-of-line GUI formatter in the platform translation unit.
bool descriptorCaption(const parameters::ParameterDescriptor& item, i32 word, char* text);
template<const auto& Table> bool formatParameters(u32 slot, i32 word, char* text) {
    return slot < Table.kCount && descriptorCaption(Table[slot], word, text);
}
inline u32 control_choice(i32 value, u32 count) {
    return value < 0 ? 0 : ((static_cast<u32>(value) >> 16) * count) >> 15;
}
}}

extern "C" {
// The table startup builds from the selected machines' records (machine_tables.cpp).
extern const opxy::platform::SynthControls* sdk_synth_controls __asm__("sdk_synth_controls");
extern opxy::u32 sdk_synth_control_count __asm__("sdk_synth_control_count");
// The parameter slot each of a track's four page positions edits and shows:
// 0..3 unless an owned synth's encoder press selected an alternate. GUI only.
void sdk_synth_shown(opxy::u32 track, opxy::u8* shown) __asm__("sdk_synth_shown");
bool sdk_synth_value(opxy::u32 track, opxy::u32 slot, opxy::i32 value, char* text) __asm__("sdk_synth_value");
// Whether Shift on the track's sample engine's own screen gives any encoder
// to the stock sampler page (resources.stockShift, drum_controls_stock.cpp). GUI only.
bool sdk_sample_stock_shift(opxy::u32 track) __asm__("sdk_sample_stock_shift");
// The slot shown at page position `index` while engine is the selected track's
// owned synth, as last refreshed; other indices and engines map to themselves.
// For stock control titles.
opxy::u32 sdk_synth_title_slot(opxy::u32 engine, opxy::u32 index) __asm__("sdk_synth_title_slot");
// Once per GUI tick (synth_pages.cpp, the control service): when the selected
// instrument track's owned synth hides the stock page shown, shows the page shown
// before it instead.
void sdk_synth_pages() __asm__("sdk_synth_pages");
// The hidden page key (2..4 for M2..M4) last pressed on `track` while it was
// selected, once, or 0.
opxy::u32 sdk_synth_page_key(opxy::u32 track) __asm__("sdk_synth_page_key");
void sdk_synth_queue_page_key(opxy::u32 track, opxy::u32 key) __asm__("sdk_synth_queue_page_key");
// A synth's Shift row (SDK 1.13, synth_controls.cpp): whether an engine has one; a
// preset export's pattern, its row into the first pad record (returns the engine's
// region class, 4 for such a synth); after a preset import, the row back from it; and
// after a step's lock pass, the row as the step plays it (mask and values by entry).
bool sdk_synth_shift_engine(opxy::u32 engine) __asm__("sdk_synth_shift_engine");
bool sdk_synth_shift_present() __asm__("sdk_synth_shift_present");
opxy::u32 sdk_preset_alias(opxy::u32 engine) __asm__("sdk_preset_alias");
opxy::u32 sdk_synth_shift_export(opxy::u32 engine, opxy::u32 pattern) __asm__("sdk_synth_shift_export");
bool sdk_synth_shift_import(opxy::u32 track) __asm__("sdk_synth_shift_import");
void sdk_synth_shift_play(opxy::u32 project, opxy::u32 track, opxy::u32 mask, const opxy::i32* values)
    __asm__("sdk_synth_shift_play");
// The send page's value text for position `index` of an owned effect, through
// the hook in screen_hooks.s; every other caption reaches stock unchanged.
opxy::u32 sdk_fx_value_text(opxy::u32 widget, const char* text, opxy::u32 index, opxy::i32 value)
    __asm__("sdk_fx_value_text");
// Stock's step count for a parameter's encoder edits, through the hook at
// 8d5ad306; an owned machine's enum slots answer their choice count.
opxy::u32 sdk_param_steps(opxy::u32 track, opxy::u32 index, opxy::u32* scale) __asm__("sdk_param_steps");
// Once a frame on the GUI (from the compositor): an owned effect on a send
// gets its controls 5..8 stored and sent to the audio side as stock's current
// values hold them. Stock stores and sends only the first four of an effect's
// defaults when it is put on a send; every later edit it stores and sends itself.
// It also keeps the selected padMix kit's lock words' stored base neutral
// (drum_locks.hpp).
void sdk_send_refresh() __asm__("sdk_send_refresh");
// The machine holding an aux track, as its engine, or 0: set by track control's
// aux tracks (aux_tracks.cpp) in builds that link them, null in others.
extern opxy::u32 (*sdk_aux_engine)(opxy::u32) __asm__("sdk_aux_engine");
extern bool (*sdk_aux_owns_page)(opxy::u32) __asm__("sdk_aux_owns_page");
// Offers a turn event of a track's owned synth, at the slot its position shows,
// to the track's control machine; true when it took it. The control service's
// GUI tick fills it in; null without it.
extern bool (*sdk_control_turn)(opxy::u32 track, opxy::u32 slot, const opxy::i32* event) __asm__("sdk_control_turn");
// An encoder click on the note-player page, encoder 0..3: set when a player's
// page registers (players.cpp), null in builds without a player. It switches a
// paged player's page or counts another player's click.
extern void (*sdk_player_press)(opxy::u32 encoder) __asm__("sdk_player_press");
// Optional live-input consumer, installed by the track-control GUI service.
extern void (*sdk_control_activity)(opxy::u32, opxy::u32, opxy::u32, bool) __asm__("sdk_control_activity");
// The send page's title for position `index` of the effect on the selected send
// track: the name of the slot it shows, which a press may have moved to an alternate.
const char* sdk_fx_title(opxy::u32 effect, opxy::u32 index) __asm__("sdk_fx_title");
// The view of the owned effect on send track 14 or 15; false for any other track or effect.
bool sdk_send_view(opxy::u32 track, opxy::platform::SendView* view) __asm__("sdk_send_view");
}
