/// @file

// Owned synth/FX controls: generated metadata for alternate selection,
// continuous fine turns, enum steps and synth captions; GUI state lives in
// SynthControls.cpp.
#pragma once
#include <opxy/types.hpp>

namespace opxy { namespace parameters { struct ParameterDescriptor; }}

namespace opxy { namespace platform {
// A synth's Shift row (SDK 1.13, SynthShift.hpp): count entries, entry i under
// page i / 4 at position i % 4. choices[i] is an enum's choice count (2..128),
// synth_shift::kContinuous for a 0..100 amount or kAbsent for an empty entry;
// defaults[i] the field a word without the mark plays; titles name each entry
// (empty when absent). The machine's format captions entry i as slot 8 + i.
/// A synth's Shift row (SynthShift.hpp): count entries, entry i under page i / 4 at position i % 4.
struct SynthShift {
    /// Number of elements accounted for by this operation.
    u8 count;
    /// Fixed storage for choices in the active synth control bank.
    u8 choices[8];
    /// Fixed storage for defaults in the active synth control bank.
    u8 defaults[8];
    /// Reference to titles used by the active synth control bank.
    const char* const* titles;
};
// A synth or effect. Pressing a synth encoder moves its
// position from slot s to next[s]; each position starts on its own slot 0..3,
// and a slot no position reaches maps to itself. A paged synth's press moves
// all four positions, switching between its two pages. steps[s] is an enum
// slot's choice count (2..255; 0 for other slots and larger enums): each
// detent moves one choice. The table holds the selected machines' rows, copied
// from their records at startup (MachineTables.cpp).
/// A synth or effect.
struct SynthControls {
    /// Absolute symbol: the engine or effect ID, supplied at link time.
    const char* id;
    /// The producer has completed its update.
    int (*ready)();
    /// Next candidate to inspect.
    u8 next[parameter_slots];
    /// Continuous controls exempt from discrete stepping.
    u32 continuous;
    /// Number of discrete choices in the control range.
    u8 steps[parameter_slots];
    /// Dispatch format through the registration for the active synth control bank.
    bool (*format)(u32 slot, i32 value, char* text);
    /// Tracks whether effect applies during the active synth control bank.
    bool effect;
    /// Page number assigned by the active layout.
    bool page;
    /// Stock instrument pages the synth hides, by page index (bit 1 envelope, 2 filter).
    u8 hidden_pages;
    /// Bit s: slot s is an empty placeholder, shown blank and never edited.
    u8 absent;
    /// An effect's shift row (ShiftRow.hpp): its control count, each one's choice count, and titles;
    ///     formats caption it as slots 8..11.
    u8 shift;
    /// Ordered options for secondary parameters.
    u8 shift_choices[4];
    /// Titles shown while the alternate bank is active.
    const char* const* shift_titles;
    /// A sample engine's own screen (resources.stockShift): for each encoder, 0 keeps Shift's fine turn of
    ///     the machine's own control, and a stock_shift code below gives the Shift turn to the stock sampler
    ///     page instead.
    u8 stock_shift[4];
    /// A synth's Shift row, or null.
    const SynthShift* synth_shift;
    /// @brief Firmware machine number in the current selection.
    /// @return Engine in the representation used by the active synth control bank.
    u32 engine() const { return static_cast<u32>(reinterpret_cast<__UINTPTR_TYPE__>(id)); }
};
// The stock sampler page's own turns a stockShift entry names: the page's
// encoder e (0..3) unshifted is 1 + e (start, loop start, loop end, end), with
// Shift 5 + e (direction, tune, crossfade, gain). A window moves a pair of
// markers by the same turn: the start and end, or the loop start and end.
namespace stock_shift {
const u8 kNone = 0, /**< No selection or assignment. */
    kShifted = 5, /**< Profile constant for shifted in the active synth control bank. */
    kWindow = 9, /**< Profile constant for window in the active synth control bank. */
    kLoopWindow = 10; /**< Profile constant for loop window in the active synth control bank. */
}
// An owned effect on send track 14 or 15 as its own page shows it:
// each position's shown slot, value, title and caption, every control's
// current value, and its shift row. While Shift is held on an effect with a
// shift row, the titles and captions are the row's. GUI only.
/// An owned effect on send track 14 or 15 as its own page shows it: each position's shown slot,
///     value, title and caption, every control's current value, and its shift row.
struct SendView {
    /// Mapping between visible controls and stored positions.
    u8 shown[page_controls];
    /// Live values in declared slot order.
    i32 values[page_controls];
    /// Fixed storage for slots in the active synth control bank.
    i32 slots[parameter_slots];
    /// Reference to titles used by the active synth control bank.
    const char* titles[page_controls];
    /// Fixed storage for texts in the active synth control bank.
    char texts[page_controls][16];
    /// Alternate bank or modifier state captured by the controller.
    bool shift;
    /// Fixed storage for choices in the active synth control bank.
    u8 choices[4];
};
/// Preserve v1 GUI rounding and delegate stock send captions to the device.
enum class LegacyStyle : u16 {
    Stock, /**< Select stock for the active synth control bank. */
        Choice, /**< Select choice for the active synth control bank. */
        Division, /**< Musical time label selected by the control. */
        Ratio, /**< Select ratio for the active synth control bank. */
        Amount /**< Select amount for the active synth control bank. */
};
/// Stock value formatting used when no descriptor override is available.
struct LegacyCaption {
    /// Appearance chosen for the current control.
    LegacyStyle style;
    /// Number of elements accounted for by this operation.
    u16 count;
    /// Storage for the current payload.
    const void* data;
};
bool legacyCaption(const LegacyCaption& item, i32 word, char* text);
/// @brief Check the format controls condition for the active synth control bank.
/// @param slot Slot within the owning table.
/// @param word 32-bit field in firmware order.
/// @param text Character input for this operation.
/// @return Whether the format controls check succeeded.
template<const auto& Entries> bool formatControls(u32 slot, i32 word, char* text) {
    return slot < sizeof(Entries) / sizeof(*Entries) && legacyCaption(Entries[slot], word, text);
}
// Keep only the table lookup in each record. All descriptor tables share
// the same out-of-line GUI formatter in the platform translation unit.
/// @brief Keep only the table lookup in each record.
/// @param item Read-only parameter descriptor borrowed for this call.
/// @param word 32-bit field in firmware order.
/// @param text Character input for this operation.
/// @return Whether the descriptor caption check succeeded.
bool descriptorCaption(const parameters::ParameterDescriptor& item, i32 word, char* text);
/// @brief Check the format parameters condition for the active synth control bank.
/// @param slot Slot within the owning table.
/// @param word 32-bit field in firmware order.
/// @param text Character input for this operation.
/// @return True when `slot < Table.kCount && descriptorCaption(Table[slot], word, text)`.
template<const auto& Table> bool formatParameters(u32 slot, i32 word, char* text) {
    return slot < Table.kCount && descriptorCaption(Table[slot], word, text);
}
/// @brief Resolve control choice for the active synth control bank.
/// @param value Source value in the caller's representation.
/// @param count Number of valid elements.
/// @return The encoded result `value < 0 ? 0 : ((static_cast<u32>(value) >> 16) * count) >> 15`.
inline u32 control_choice(i32 value, u32 count) {
    return value < 0 ? 0 : ((static_cast<u32>(value) >> 16) * count) >> 15;
}
}}

extern "C" {
// The table startup builds from the selected machines' records (MachineTables.cpp).
/// @return Linker-supplied address for the active synth control bank.
extern const opxy::platform::SynthControls* sdk_synth_controls __asm__("sdk_synth_controls");
/// @return Linker-supplied address for the active synth control bank.
extern opxy::u32 sdk_synth_control_count __asm__("sdk_synth_control_count");
// The parameter slot each of a track's four page positions edits and shows:
// 0..3 unless an owned synth's encoder press selected an alternate. GUI only.
/// @brief The parameter slot each of a track's four page positions edits and shows: 0..3 unless an owned
///     synth's encoder press selected an alternate.
/// @param track Zero-based stock track index.
/// @param shown Mapping between visible controls and stored positions.
void sdk_synth_shown(opxy::u32 track, opxy::u8* shown) __asm__("sdk_synth_shown");
/// @brief Read the word behind the current parameter position.
/// @param track Zero-based stock track index.
/// @param slot Slot within the owning table.
/// @param value Source value in the caller's representation.
/// @param text Character input for this operation.
/// @return Whether the visible control supplied a value.
bool sdk_synth_value(opxy::u32 track, opxy::u32 slot, opxy::i32 value, char* text) __asm__("sdk_synth_value");
// Whether Shift on the track's sample engine's own screen gives any encoder
// to the stock sampler page (resources.stockShift, DrumControlsStock.cpp). GUI only.
/// @brief Whether Shift on the track's sample engine's own screen gives any encoder to the stock sampler
///     page (resources.stockShift, DrumControlsStock.cpp).
/// @param track Zero-based stock track index.
/// @return Whether the sample stock shift check succeeded.
bool sdk_sample_stock_shift(opxy::u32 track) __asm__("sdk_sample_stock_shift");
// The slot shown at page position `index` while engine is the selected track's
// owned synth, as last refreshed; other indices and engines map to themselves.
// For stock control titles.
/// @brief The slot shown at page position index while engine is the selected track's owned synth, as last
///     refreshed; other indices and engines map to themselves.
/// @param engine Firmware engine assigned by this layout.
/// @param index Zero-based position in the selected table.
/// @return Mapped parameter slot or the incoming index for an unmapped control.
opxy::u32 sdk_synth_title_slot(opxy::u32 engine, opxy::u32 index) __asm__("sdk_synth_title_slot");
// Once per GUI tick (SynthPages.cpp, the control service): when the selected
// instrument track's owned synth hides the stock page shown, shows the page shown
// before it instead.
void sdk_synth_pages() __asm__("sdk_synth_pages");
/// @brief The hidden page key (2..4 for M2..M4) last pressed on track while it was selected, once, or 0.
/// @param track Zero-based stock track index.
/// @return Key selected for this operation.
opxy::u32 sdk_synth_page_key(opxy::u32 track) __asm__("sdk_synth_page_key");
/// @brief Retain a module key until the next controller tick.
/// @param track Zero-based stock track index.
/// @param key Key associated with the event.
void sdk_synth_queue_page_key(opxy::u32 track, opxy::u32 key) __asm__("sdk_synth_queue_page_key");
// A synth's Shift row (SDK 1.13, SynthControls.cpp): whether an engine has one; a
// preset export's pattern, its row into the first pad record (returns the engine's
// region class, 4 for such a synth); after a preset import, the row back from it; and
// after a step's lock pass, the row as the step plays it (mask and values by entry).
/// @brief Resolve the instrument whose secondary bank is being edited.
/// @param engine Firmware engine assigned by this layout.
/// @return Layout identifier for this selection.
bool sdk_synth_shift_engine(opxy::u32 engine) __asm__("sdk_synth_shift_engine");
bool sdk_synth_shift_present() __asm__("sdk_synth_shift_present");
/// @brief Resolve the stock-facing machine number during preset access.
/// @param engine Firmware engine assigned by this layout.
/// @return Stock identifier used to persist this engine's preset.
opxy::u32 sdk_preset_alias(opxy::u32 engine) __asm__("sdk_preset_alias");
/// @brief Encode the secondary bank in the outgoing preset.
/// @param engine Firmware engine assigned by this layout.
/// @param pattern Pattern belonging to the selected project.
/// @return Engine identifier written into the exported preset.
opxy::u32 sdk_synth_shift_export(opxy::u32 engine, opxy::u32 pattern) __asm__("sdk_synth_shift_export");
/// @brief Restore the secondary bank from a saved preset.
/// @param track Zero-based stock track index.
/// @return Whether the synth shift import check succeeded.
bool sdk_synth_shift_import(opxy::u32 track) __asm__("sdk_synth_shift_import");
/// @brief Publish secondary parameter words for playback.
/// @param project Current project binding, invalidated on project change.
/// @param track Zero-based stock track index.
/// @param mask Bits to include in the operation.
/// @param values Words in slot order.
void sdk_synth_shift_play(opxy::u32 project, opxy::u32 track, opxy::u32 mask, const opxy::i32* values)
    __asm__("sdk_synth_shift_play");
/// @brief The send page's value text for position index of an owned effect, through the hook in
///     screen_hooks.s; every other caption reaches stock unchanged.
/// @param widget Stock display object bound to this page.
/// @param text Character input for this operation.
/// @param index Zero-based position in the selected table.
/// @param value Source value in the caller's representation.
/// @return Stock stand-in for the value formatter.
opxy::u32 sdk_fx_value_text(opxy::u32 widget, const char* text, opxy::u32 index, opxy::i32 value)
    __asm__("sdk_fx_value_text");
/// @brief Stock's step count for a parameter's encoder edits, through the hook at 8d5ad306; an owned
///     machine's enum slots answer their choice count.
/// @param track Zero-based stock track index.
/// @param index Zero-based position in the selected table.
/// @param scale Scale of the stored value relative to unity.
/// @return Number of encoder steps or the continuous-control sentinel.
opxy::u32 sdk_param_steps(opxy::u32 track, opxy::u32 index, opxy::u32* scale) __asm__("sdk_param_steps");
// Once a frame on the GUI (from the compositor): an owned effect on a send
// gets its controls 5..8 stored and sent to the audio side as stock's current
// values hold them. Stock stores and sends only the first four of an effect's
// defaults when it is put on a send; every later edit it stores and sends itself.
// It also keeps the selected padMix kit's lock words' stored base neutral
// (DrumLocks.hpp).
void sdk_send_refresh() __asm__("sdk_send_refresh");
/// The machine holding an aux track, as its engine, or 0: set by track control's aux tracks (AuxTracks.cpp)
///     in builds that link them, null in others.
extern opxy::u32 (*sdk_aux_engine)(opxy::u32) __asm__("sdk_aux_engine");
/// Dispatch SDK aux owns page through the registration for the active synth control bank.
extern bool (*sdk_aux_owns_page)(opxy::u32) __asm__("sdk_aux_owns_page");
// Offers a turn event of a track's owned synth, at the slot its position shows,
// to the track's control machine; true when it took it. The control service's
// GUI tick fills it in; null without it.
/// Offers a turn event of a track's owned synth, at the slot its position shows, to the track's control
///     machine; true when it took it.
extern bool (*sdk_control_turn)(opxy::u32 track, opxy::u32 slot, const opxy::i32* event) __asm__("sdk_control_turn");
#ifdef OPXY_GUARDED_EDITS
/// @brief Retire a restore right on a manual Shift edit, leaving other fields intact.
/// @param track Zero-based instrument index.
/// @param entry Zero-based Shift field in the registered row.
void sdk_control_shift_edited(opxy::u32 track, opxy::u32 entry);
#endif
// An encoder click on the note-player page, encoder 0..3: set when a player's
// page registers (Players.cpp), null in builds without a player. It switches a
// paged player's page or counts another player's click.
/// An encoder click on the note-player page, encoder 0..3: set when a player's page registers (Players.cpp),
///     null in builds without a player.
extern void (*sdk_player_press)(opxy::u32 encoder) __asm__("sdk_player_press");
/// Optional live-input consumer, installed by the track-control GUI service.
extern void (*sdk_control_activity)(opxy::u32, opxy::u32, opxy::u32, bool) __asm__("sdk_control_activity");
/// @brief The send page's title for position index of the effect on the selected send track: the name of the
///     slot it shows, which a press may have moved to an alternate.
/// @param effect Effect assignment in the selected send.
/// @param index Zero-based position in the selected table.
/// @return Text associated with the selected entry.
const char* sdk_fx_title(opxy::u32 effect, opxy::u32 index) __asm__("sdk_fx_title");
/// @brief The view of the owned effect on send track 14 or 15; false for any other track or effect.
/// @param track Zero-based stock track index.
/// @param view Live send view used by the active synth control bank.
/// @return Whether the send view check succeeded.
bool sdk_send_view(opxy::u32 track, opxy::platform::SendView* view) __asm__("sdk_send_view");
}
