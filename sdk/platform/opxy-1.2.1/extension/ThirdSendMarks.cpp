/// @file
// FX III on stock's screens (docs/abi-1.2.1.md#third-send), only while Aux 5 is on send: its
// name where stock shows the send, drawn on the SDK's overlay (Overlay.hpp), and its send in
// the mixer, where Shift + encoder 1 sets it as encoder 2 sets FX II's.
//
// Stock OS 1.2.1, main board. At the start of each frame the compositor (8d5213f4)
// snapshots the selected page (0x84039230) and covering page (0x84039234, 81: none) into
// 0x84053434 and 0x84053438, which 8d51fc78 tests for every slot in that frame; reading
// the snapshot keeps the overlay in step with the page drawn in the same frame even when
// the controller switches pages mid-frame. The Input page (63) binds
// aux_track.svg's "inputs" and "inputs_inactive" groups (8d529730, 8d529742) and sets their
// five icons' visibility before 8d529a80. The send popup (0x84eb4868, InputMonitorPopup.hpp)
// slides its rows in by their matrices; row 0 is the aux send, hidden on aux tracks. The mixer
// (page 32, object 0x84eb56ac) turns its encoders through 8c093888, edits the tracks in the
// mask byte 0x8400b60a (or the selected one), and in its frame draws each such column's send
// bars (8d545b3a, called at 8d5464d8 and 8d5464ec) before a loop (8d545eaa) sets every
// column's I and II squares (+0x58 + 4k) visible or not. Its theme palette is 0x84eb3abc.
// Read in the firmware; checked on the device: the three names, the Input page's bypass
// grey, the mixer's bar and squares on every column, and encoder 2 restoring stock's view.
#include <opxy/extension/ThirdSend.hpp>
#include <opxy/hardware/Facts.hpp>

#include "../display/Overlay.hpp"
#include "../runtime/Stock.hpp"
#include "InputMonitorPopup.hpp"
#include "ThirdSend.hpp"

extern "C" {
/// @brief 8d529730: Find the active `inputs` group on Aux 5's Input page.
/// @param root Page display root node.
/// @param name Group node name.
/// @param flags Stock lookup flags.
/// @return Node address.
opxy::u32 sdkThirdSendFindInputs(opxy::u32 root, const char* name,
                                 opxy::u32 flags) __asm__("sdk_third_send_find_inputs");
/// @brief 8d529742: Find the `inputs_inactive` group on Aux 5's Input page.
/// @param root Page display root node.
/// @param name Group node name.
/// @param flags Stock lookup flags.
/// @return Node address.
opxy::u32 sdkThirdSendFindInactive(opxy::u32 root, const char* name,
                                   opxy::u32 flags) __asm__("sdk_third_send_find_inactive");
/// @brief 8d529a80: Hide main out's icon in both groups while Aux 5 is on send.
/// @return Stock icon draw result.
opxy::u32 sdkThirdSendIcons() __asm__("sdk_third_send_icons");
/// @brief 8c093888: Mixer encoder turn handler in builds without a master processor.
/// @param controller Mixer controller object.
/// @param position Encoder position (0..3, +4 with Shift).
/// @param event Raw encoder event.
void sdkThirdSendMixerTurn(void* controller, opxy::u32 position,
                           const opxy::i32* event) __asm__("sdk_third_send_mixer_turn");
/// @brief Continue to stock's mixer turn handler (`third_send_hooks.s`).
/// @param controller Mixer controller object.
/// @param position Encoder position.
/// @param event Raw encoder event.
void sdkThirdSendStockMixerTurn(void* controller, opxy::u32 position,
                                const opxy::i32* event) __asm__("sdk_third_send_stock_mixer_turn");
/// @brief 8d5464d8: Draw FX III's bar for masked mixer columns when FX III's view is up.
/// @param mixer Mixer page object.
/// @param track Zero-based instrument track index.
void sdkThirdSendMaskedBars(void* mixer, opxy::i32 track) __asm__("sdk_third_send_masked_bars");
/// @brief 8d5464ec: Draw FX III's bar for the selected mixer column when FX III's view is up.
/// @param mixer Mixer page object.
/// @param track Zero-based instrument track index.
void sdkThirdSendSelectedBars(void* mixer, opxy::i32 track) __asm__("sdk_third_send_selected_bars");
/// @brief Core clock cycle counter (`benchmark_clock.s`).
/// @return Current 32-bit cycle count.
opxy::u32 sdkBenchmarkCycles() __asm__("sdk_benchmark_cycles");
/// @return Overlay client descriptor for FX III markings.
extern const opxy::platform::overlay::Client sdk_third_send_marks __asm__("sdk_third_send_marks");
}

namespace {
using opxy::i32;
using opxy::u32;
using opxy::platform::Address;
using opxy::platform::at;
using opxy::platform::byte;
using opxy::platform::set_shown;
using opxy::platform::stock;
using opxy::platform::word;
OPXY_STOCK_AT(kProject, 86bd027c); ///< GUI project address.
const u32 kVisible = 0x5c;         ///< Node visibility byte offset (`set_shown`).
const u32 kMainOut = 4;            ///< Input page's fifth icon index (main out / send).
/// @brief Whether Aux 5 is currently on send.
/// @return True when Aux 5's Input is on send.
bool onSend()
{
    return opxy::platform::thirdSendOnSend();
}
/// @brief Currently selected track index.
/// @return Selected track index.
u32 selected()
{
    return byte(opxy::platform::kSelectedTrack);
}
/// @brief Whether a display node's visibility byte is nonzero.
/// @param node Display node address.
/// @return True if `node` is non-null and visible.
bool shown(u32 node)
{
    return node && byte(node + kVisible);
}
} // namespace

// ---------------------------------------------------------------- the Input page's icon
// On send main out's icon is hidden in both groups, and the overlay writes FX III in the box.
namespace {
u32 groups[2]; ///< Input page icon groups: `[0]` `inputs`, `[1]` `inputs_inactive`.
/// @brief Return the `index`-th child node of `group`, or 0.
/// @param group Group node address.
/// @param index Zero-based child index.
/// @return Child node address, or 0.
u32 child(u32 group, u32 index)
{
    if (!group) {
        return 0;
    }
    const u32 begin = word(group + 0x48);
    const u32 end = word(group + 0x4c);
    return end - begin > index * 4 ? word(begin + index * 4) : 0;
}
/// @brief Look up an Input page icon group and cache its node address in `groups[slot]`.
/// @param root Page display root node.
/// @param name Group node name.
/// @param flags Stock lookup flags.
/// @param slot Cache slot (`0` or `1`).
/// @return Found node address.
u32 findGroup(u32 root, const char* name, u32 flags, u32 slot)
{
    groups[slot] = stock<u32(u32, const char*, u32)>(OPXY_STOCK(8d520308))(root, name, flags);
    return groups[slot];
}
} // namespace

/// @brief 8d529730: Cache and return the `inputs` group on Aux 5's Input page.
/// @param root Page display root node.
/// @param name Group node name.
/// @param flags Stock lookup flags.
/// @return Node address.
u32 sdkThirdSendFindInputs(u32 root, const char* name, u32 flags)
{
    return findGroup(root, name, flags, 0);
}
/// @brief 8d529742: Cache and return the `inputs_inactive` group on Aux 5's Input page.
/// @param root Page display root node.
/// @param name Group node name.
/// @param flags Stock lookup flags.
/// @return Node address.
u32 sdkThirdSendFindInactive(u32 root, const char* name, u32 flags)
{
    return findGroup(root, name, flags, 1);
}

/// @brief 8d529a80: Hide main out's icon in both groups while Aux 5 is on send.
/// @return Stock icon draw result.
u32 sdkThirdSendIcons()
{
    const u32 result = stock<u32()>(OPXY_STOCK(8d585370))();
    if (onSend()) {
        for (u32 slot = 0; slot < 2; ++slot) {
            if (const u32 icon = child(groups[slot], kMainOut)) {
                set_shown(at<void>(icon), false);
            }
        }
    }
    return result;
}

// ---------------------------------------------------------------- the mixer
// 8c093888: the mixer's encoder turn (controller 7: position 0..3, +4 with Shift), shared with
// the master processor, which asks here first. Stock folds Shift's turns onto the plain ones
// (8c0936c4), so Shift + encoder 1 sets FX I's send as encoder 1 does. On send it sets FX
// III's instead: each turned track's aux send, word 20, the send popup's first row. Stock is
// left in its send view for 1.5 s, as after encoder 2, with FX III's bar in place of its I
// and II bars and the overlay's III square in place of their squares.
namespace {
OPXY_STOCK_AT(kSelectedPage, 84053434); ///< Compositor snapshot of the selected page.
/// Compositor snapshot of the covering page (`kNoCover` = none).
OPXY_STOCK_AT(kCoveringPage, 84053438);
const u32 kNoCover = 81;             ///< Sentinel value for no covering page.
const u32 kInputPage = 63;           ///< Stock Input page ID.
const u32 kPopupPage = 22;           ///< Stock send popup page ID.
const u32 kMixerPage = 32;           ///< Stock mixer page ID.
OPXY_STOCK_AT(kMixerMask, 8400b60a); ///< Bitmask of mixer tracks edited together, or 0.
OPXY_STOCK_AT(kMixerMode, 8400b97c); ///< Mixer encoder last turned (0..3).
const u32 kSendTurned = 0x0801ec70; ///< Timestamp stamped by `8d5be3a0` when a mixer encoder turns.
const u32 kAuxSendWord = 20;        ///< Track word for aux send level.
const u32 kMidiEngine = 29;         ///< Stock MIDI engine ID (no audio send).
const u32 kMixerTracks = opxy::hardware::kInstrumentTracks; ///< Number of mixer instrument columns.
const u32 kSendsShown = 600000000; ///< 1.5 s at 400 MHz core clock for FX III mixer view.
bool sendsUp;                      ///< True while FX III's mixer send view is active.
u32 sendsSince;                    ///< Cycle timestamp of the last FX III mixer turn.

/// @brief Whether instrument `track` is targeted by the current mixer turn.
/// @param track Zero-based instrument track index.
/// @return True if in the mixer mask, or the selected track when unmasked.
bool turned(u32 track)
{
    const u32 mask = byte(kMixerMask);
    return mask ? ((mask >> track) & 1u) != 0 : track == selected();
}
/// @brief Whether this mixer encoder turn should be handled as FX III's send.
/// @param controller Mixer controller object.
/// @param position Encoder position (`4` = Shift + encoder 1).
/// @param event Raw encoder event.
/// @return True when FX III takes the turn.
bool takes(void* controller, u32 position, const i32* event)
{
    return controller && event && position == 4 && onSend() && selected() < kMixerTracks &&
           static_cast<const volatile u32*>(controller)[0x88 / 4] == 0; // the mixer's first page
}
/// @brief Handle Shift + encoder 1 on the mixer's first page to adjust FX III send levels.
/// @param controller Mixer controller object.
/// @param position Encoder position.
/// @param event Raw encoder event.
/// @return 1 when handled, 0 otherwise.
u32 mixerTurn(void* controller, u32 position, const i32* event)
{
    // Any other mixer turn is stock's, whose own squares then show: FX III's go at once.
    if (!takes(controller, position, event)) {
        sendsUp = false;
        return 0;
    }
    for (u32 track = 0; track < kMixerTracks; ++track) {
        if (!turned(track) || opxy::platform::track_engine(track) == kMidiEngine) {
            continue;
        }
        stock<u32(u32, u32, u32, u32)>(OPXY_STOCK(8d5ad5bc))(
            kProject, track, kAuxSendWord, static_cast<u32>(reinterpret_cast<Address>(event)));
    }
    // Stock's send view, as after encoder 2: the column's volume level goes.
    *at<volatile u32>(kMixerMode) = 1;
    stock<void(u32)>(OPXY_STOCK(8d5be3a0))(kSendTurned);
    sendsSince = sdkBenchmarkCycles();
    sendsUp = true;
    return 1;
}
/// @brief Whether FX III's mixer send view is currently active (within 1.5 s of last turn).
/// @return True while FX III's mixer view should be shown.
bool sendsWanted()
{
    if (sendsUp && sdkBenchmarkCycles() - sendsSince >= kSendsShown) {
        sendsUp = false;
    }
    return sendsUp && onSend() && word(kSelectedPage) == kMixerPage &&
           word(kCoveringPage) == kNoCover && selected() < kMixerTracks;
}
} // namespace

// 8d5464d8 and 8d5464ec: the mixer's frame drawing a column's send bars (8d545b3a), for the
// tracks edited together or the selected one. While FX III's view is up the column gets FX
// III's bar instead, drawn as stock draws its bars: the full column, from y 215 - 187 * send
// down to 220 (8d545a84, line by line), in the colour stock gives FX I's there, which stands
// out from the column to its left (the palette's entry two columns left, or the seventh on
// the first two). Stock's loop after the bars sets every column's squares visible or not, so
// the column's squares are hidden and, for this frame, the mixer's pointer to them names a
// stand-in that takes the loop's write. The overlay's frame, after stock's page, puts the real
// pointer back, and so does the column's next call. The overlay draws every frame this view
// is up, which is the only time the pointer moves.
namespace {
OPXY_STOCK_AT(kPalette, 84eb3abc); ///< Stock mixer theme palette address.
OPXY_STOCK_AT(kMixer,
              84eb56ac); ///< Stock mixer page object address (`+0x58` squares, `+0x98` headers).
u32 standIn[0x60 / 4];   ///< Stand-in node absorbing stock's square-visibility writes.
u32 moved[kMixerTracks]; ///< Saved real square pointers while `standIn` is installed.
/// @brief Address of mixer column `column`'s squares pointer.
/// @param column Zero-based mixer column index.
/// @return Stock address of the column's squares pointer.
Address square(u32 column)
{
    return kMixer + 0x58 + 4 * static_cast<Address>(column);
}
/// @brief Restore a mixer column's real square pointer if it was swapped to `standIn`.
/// @param column Zero-based mixer column index.
void putBack(u32 column)
{
    if (!moved[column]) {
        return;
    }
    *at<volatile u32>(square(column)) = moved[column];
    moved[column] = 0;
}
/// @brief Restore all mixer columns' real square pointers.
void putBack()
{
    for (u32 column = 0; column < kMixerTracks; ++column) {
        putBack(column);
    }
}
/// @brief Draw FX III's send bar for a mixer column, or delegate to stock.
/// @param mixer Mixer page object.
/// @param track Zero-based instrument track index.
void bars(void* mixer, i32 track)
{
    const bool columnTrack = track >= 0 && track < static_cast<i32>(kMixerTracks);
    const u32 column = columnTrack ? static_cast<u32>(track) : 0;
    if (columnTrack) {
        putBack(column);
    }
    if (!columnTrack || !sendsWanted()) {
        stock<void(void*, i32)>(OPXY_STOCK(8d545b3a))(mixer, track);
        return;
    }
    if (const u32 squares = word(square(column))) {
        set_shown(at<void>(squares), false);
        moved[column] = squares;
        *at<volatile u32>(square(column)) = static_cast<u32>(reinterpret_cast<Address>(standIn));
    }
    const bool midi = opxy::platform::track_engine(column) == kMidiEngine;
    const u32 send = midi ? 0
                          : stock<u32(u32, u32, u32, u32)>(OPXY_STOCK(8d5ac9dc))(kProject, column,
                                                                                 kAuxSendWord, 0) &
                                0x7fffffffu;
    const i32 top = 215 - static_cast<i32>(((send >> 16u) * 187u) >> 15u);
    u32 colour = word(kPalette + 4 * static_cast<Address>(column < 2 ? 6 : column - 2));
    for (u32 x = 60 * column; x < 60 * column + 60; ++x) {
        stock<void(u32, i32, u32, u32*)>(OPXY_STOCK(8d545a84))(x, top, 220, &colour);
    }
}
} // namespace
/// @brief 8d5464d8: Masked mixer columns' send-bar draw hook.
/// @param mixer Mixer page object.
/// @param track Zero-based instrument track index.
void sdkThirdSendMaskedBars(void* mixer, i32 track)
{
    bars(mixer, track);
}
/// @brief 8d5464ec: Selected mixer column's send-bar draw hook.
/// @param mixer Mixer page object.
/// @param track Zero-based instrument track index.
void sdkThirdSendSelectedBars(void* mixer, i32 track)
{
    bars(mixer, track);
}

// Shared mixer turn entry point (documented in ThirdSend.hpp).
u32 opxy::platform::thirdSendMixerTurn(void* controller, u32 position, const i32* event)
{
    return mixerTurn(controller, position, event);
}
/// @brief 8c093888: Standalone mixer turn hook when no master processor is linked.
/// @param controller Mixer controller object.
/// @param position Encoder position.
/// @param event Raw encoder event.
void sdkThirdSendMixerTurn(void* controller, u32 position, const i32* event)
{
    if (!mixerTurn(controller, position, event)) {
        sdkThirdSendStockMixerTurn(controller, position, event);
    }
}

// ---------------------------------------------------------------- FX III's names
// On the overlay, each while stock shows what it names: "FX III" in the Input page's box
// (grey while bypassed), a boxed FX III over the send popup's aux row and over the mixer's
// Aux 5 header, and while FX III's mixer view is up a III square on each turned column.
namespace {
namespace popup = opxy::platform::input_monitor_popup;
#if __SIZEOF_POINTER__ == 4
static_assert(__builtin_offsetof(popup::Popup, rows) == 0x28, "The popup's rows");
#endif
OPXY_STOCK_AT(kPopup, 84eb4868); ///< Stock send popup object (`+0x28` is `rows[0]`, aux send row).
/// Overlay node slots for FX III's page markings.
enum Mark {
    InputMark, ///< "FX III" on the Input page (enabled).
    InputOff,  ///< "FX III" on the Input page (bypassed).
    PopupMark, ///< "FX III" badge on the send popup's aux row.
    MixerMark, ///< "FX III" badge on the mixer's Aux 5 header.
    Marks,     ///< Number of mark slots (also sentinel for none).
};
/// Overlay SVG node IDs indexed by `Mark`.
const char* const kMarkIds[Marks] = {"fx3_input", "fx3_input_off", "fx3_send", "fx3_mixer"};
/// Overlay SVG node IDs for the per-column "III" squares in mixer send view.
const char* const kColumnIds[kMixerTracks] = {"fx3_mix0", "fx3_mix1", "fx3_mix2", "fx3_mix3",
                                              "fx3_mix4", "fx3_mix5", "fx3_mix6", "fx3_mix7"};
void* marks[Marks];          ///< Bound overlay nodes for `kMarkIds`.
void* columns[kMixerTracks]; ///< Bound overlay nodes for `kColumnIds`.

/// @brief Overlay mark wanted this frame, or `Marks` if none.
/// @return `Mark` index, or `Marks`.
u32 mark()
{
    if (!onSend()) {
        return Marks;
    }
    const u32 page = word(kSelectedPage);
    const u32 cover = word(kCoveringPage);
    if (cover == kPopupPage) {
        return shown(word(kPopup + 0x28)) ? PopupMark : Marks;
    }
    if (cover != kNoCover) {
        return Marks;
    }
    if (page == kInputPage) {
        return opxy::third_send::bypassed() ? InputOff : InputMark;
    }
    if (page == kMixerPage && shown(word(kMixer + 0x98 + 16))) {
        return MixerMark;
    }
    return Marks;
}

/// @brief Bind FX III's overlay SVG nodes once the overlay artwork loads.
/// @param overlay Overlay screen base pointer.
void bindMarks(void* overlay)
{
    for (u32 i = 0; i < Marks; ++i) {
        marks[i] = opxy::platform::find_node(overlay, kMarkIds[i]);
    }
    for (u32 i = 0; i < kMixerTracks; ++i) {
        columns[i] = opxy::platform::find_node(overlay, kColumnIds[i]);
    }
}
/// @brief Overlay paint predicate for FX III's markings and mixer send view.
/// @return True when any FX III overlay element should draw.
bool marksWanted()
{
    const bool sends = sendsWanted(); // every frame: it also ends the view after 1.5 s
    return sends || mark() != Marks;
}
/// @brief Update FX III overlay node visibility and popup row transform for this frame.
/// @param wanted Result from `marksWanted()`.
void frameMarks(bool wanted)
{
    const u32 which = wanted ? mark() : Marks;
    for (u32 i = 0; i < Marks; ++i) {
        set_shown(marks[i], i == which);
    }
    if (which == PopupMark && marks[PopupMark]) {
        // Follow the row's slide: its matrix's y translation (Q10), after stock's frame.
        const i32 y = *at<const i32>(word(kPopup + 0x28) + 4 + 7 * 4);
        const i32 matrix[9] = {1024, 0, 0, 0, 1024, 0, 0, y, 1024};
        opxy::platform::set_matrix(marks[PopupMark], matrix);
    }
    const bool sends = wanted && sendsWanted();
    for (u32 track = 0; track < kMixerTracks; ++track) {
        set_shown(columns[track], sends && turned(track));
    }
    putBack(); // stock's frame is drawn: its squares' pointers are its own again
}
} // namespace

/// @return Overlay client descriptor for FX III markings.
const opxy::platform::overlay::Client sdk_third_send_marks = {bindMarks, marksWanted, frameMarks};
