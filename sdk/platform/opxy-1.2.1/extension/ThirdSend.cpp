/// @file
// The third send (docs/abi-1.2.1.md#third-send): a send effect on Aux 5. On the Input
// encoder's top detent the track takes this block's aux bus, runs it through the chosen
// effect, using that effect's stock FX object, and leaves the return in the track's input
// buffer. The effects are stock's send effects and the collection's (ThirdSend.hpp). The
// choice is the track's word 7, which stock saves with the project and which no stock page
// reaches: kTag plus the effect's ID, with kBypass for the bypass and kFull once the control
// words hold that effect's controls. Only tagged values count, so whatever a project already
// holds there means the first effect. kThirdSendWords holds the effect's eight controls and
// word 36 its shift row, as on the sends. The send is always called FX III: the list's title
// and the FX page's badge are the SDK's, not the extension's. On send, M1 shows the effect's
// own page when it has one, whose encoders, presses and Shift row edit those words as on a
// send (SynthControls.cpp); otherwise the stock FX page, as on FX I and II, whose encoders
// edit the first three through stock's editor and whose fourth position is the track's Level,
// which the Input page also edits.
//
// What Aux 5's gestures do on send is the extension's (opxy/extension/ThirdSend.hpp): the SDK
// passes it each one and offers the list, the choice, the bypass and the page.
//
// Stock OS 1.2.1. Main board (GUI): the aux controller's sites (8c08f540 page, 8c08fa14
// turns, 8c08fd30 keys, 8c08f6ec Shift + M1, 8c08f610 Shift + track key, shared with aux
// tracks), encoder 1's press and the Input page's state (8c08f7d2, 8d5299a0), the FX page's
// vector, effect and name (8d53b5ac, 8d53b5c0, 8d53b83e), the track key (8c091fc8) and the
// four FX I / II track tests (8d595280, 8d596ed2, 8c091a02, 8c091c32). The project's words
// are read by 8d5ac910 and edited by 8d5ad5bc on the GUI's project 0x86bd027c. DSP board:
// the stage, before Aux 5's processor (8d51234e), reading the published words (8d518d94)
// and Input (8d4ff264), and the input flag 0x84039579, the audio side's copy of the one
// stock's setter 8d4db4a4 publishes. Read in the firmware; checked on the device with
// stock's effects and the collection's, both page kinds, the keys and the bypass.
#include "ThirdSend.hpp"

#include <opxy/extension/ThirdSend.hpp>
#include <opxy/hardware/Facts.hpp>
#include <opxy/math/Q31.hpp>

#include "../runtime/Stock.hpp"
#include "../sample/StockBrowser.hpp"
#include "../synth/ShiftRow.hpp"

extern "C" {
/// @brief Audio stage for Aux 5 before stock's processor (`8d51234e`).
/// @param a Stock audio engine pointer.
/// @param b Track/slot argument passed to stock's processor.
/// @param aux Interleaved stereo aux bus (64 frames).
void sdkThirdSendStage(opxy::u32 a, opxy::u32 b,
                       const opxy::i32* aux) __asm__("sdk_third_send_stage");
/// @brief Aux page for M1 while on send (`8c08f540`), or -1 for stock.
/// @return Page index or -1.
opxy::i32 sdkThirdSendPage() __asm__("sdk_third_send_page");
/// @brief Aux key dispatch before stock (`8c08fd30`).
/// @param controller Aux controller pointer.
/// @param event Key event array.
/// @return Always 0 so stock continues.
opxy::u32 sdkThirdSendKey(opxy::u32 controller,
                          const opxy::u32* event) __asm__("sdk_third_send_key");
/// @brief Shift + aux track key handler (`8c08f610`).
/// @param controller Aux controller pointer.
/// @param track Track index.
/// @return 1 if handled, 0 otherwise.
opxy::u32 sdkThirdSendShiftTrack(opxy::u32 controller,
                                 opxy::u32 track) __asm__("sdk_third_send_shift_track");
/// @brief Shift + M1 handler on aux tracks (`8c08f6ec`).
void sdkThirdSendShiftM1() __asm__("sdk_third_send_shift_m1");
/// @brief Aux encoder turn handler (`8c08fa14`).
/// @param controller Aux controller pointer.
/// @param encoder Encoder index.
/// @param event Raw encoder turn event.
/// @return 1 if handled, 0 otherwise.
opxy::u32 sdkThirdSendTurn(opxy::u32 controller, opxy::u32 encoder,
                           opxy::u32 event) __asm__("sdk_third_send_turn");
/// @brief Parameter vector for the stock FX page on Aux 5 (`8d53b5ac`).
/// @param track Zero-based track index.
/// @return Address of the parameter vector.
opxy::u32 sdkThirdSendVector(opxy::u32 track) __asm__("sdk_third_send_vector");
/// @brief Chosen effect number for the stock FX page on Aux 5 (`8d53b5c0`).
/// @param track Zero-based track index.
/// @return Effect number.
opxy::i32 sdkThirdSendEffect(opxy::u32 track) __asm__("sdk_third_send_effect");
/// @brief Effect name and badge update for the stock FX page (`8d53b83e`).
/// @param track Zero-based track index.
/// @param page Page object address.
/// @return Effect label string.
const char* sdkThirdSendName(opxy::u32 track, opxy::u32 page) __asm__("sdk_third_send_name");
/// @brief Encoder 1 press input-flag check on Aux 5 (`8c08f7d2`).
/// @return Input flag value (inverted on send).
opxy::u32 sdkThirdSendEnabled() __asm__("sdk_third_send_enabled");
/// @brief Input page enabled state on Aux 5 (`8d5299a0`).
/// @return Nonzero when enabled.
opxy::u32 sdkThirdSendShown() __asm__("sdk_third_send_shown");
/// @brief Whether a track plays through to the last instrument track (`8d595280`, etc.).
/// @param track Zero-based track index.
/// @return Nonzero for FX I, FX II, or Aux 5 on send.
opxy::u32 sdkThirdSendPlaysThrough(opxy::u32 track) __asm__("sdk_third_send_plays_through");
/// @brief Track key press notification (`8c091fc8`).
/// @param track Zero-based track index.
/// @param again Nonzero when pressing the already-selected track key.
void sdkThirdSendTrackKey(opxy::u32 track, opxy::u32 again) __asm__("sdk_third_send_track_key");
/// @brief Send page encoder turn shared with an effect's own page (`SynthControls.cpp`).
/// @param project Stock project pointer.
/// @param track Zero-based track index.
/// @param position Encoder position (0..3).
/// @param event Raw encoder turn event.
/// @return 1 when handled.
opxy::u32 sdkEffectTurn(opxy::u32 project, opxy::u32 track, opxy::u32 position,
                        opxy::u32 event) __asm__("sdk_effect_turn");
/// @brief Linked extension's third-send controls (`tooling/extensions.py`).
/// @return Pointer to the extension's `Controls` struct, or null.
const opxy::third_send::Controls* sdkThirdSendControls() __asm__("sdk_third_send_controls");
}

namespace {
using opxy::i32;
using opxy::u32;
using opxy::platform::Address;
using opxy::platform::at;
using opxy::platform::byte;
using opxy::platform::stock;
using opxy::platform::ThirdSendEffect;
using opxy::platform::word;
namespace browser = opxy::platform::stock_browser;
namespace api = opxy::third_send;
/// Effect DSP process entry point (`vtable[0x10 / 4]`).
using Process = void (*)(void*, i32*, i32*, const i32*);
/// Effect DSP init entry point (`vtable[0x14 / 4]`).
using Init = void (*)(void*, u32);
/// Effect object factory function stored in each relocated record.
using Factory = void* (*)(void*);
const u32 kFrames = opxy::hardware::kBlockFrames;        ///< Frames per audio block.
const u32 kAudioTrack = opxy::platform::kThirdSendTrack; ///< Aux 5 track index (12).
const u32 kChoiceWord = 7;         ///< Track word storing the tagged effect choice.
const u32 kShiftWord = 36;         ///< Track word storing the packed shift-row enums.
const u32 kMainOut = 4;            ///< Stock Input bucket index for main out / send.
const u32 kSendFrom = 1932735283;  ///< 0.9 in Q31: threshold above which main out becomes send.
OPXY_STOCK_AT(kProject, 86bd027c); ///< GUI project address.
const u32 kTag = 0x53000000;       ///< Tag prefix identifying a third-send choice word.
const u32 kTagMask = 0xffffff00;   ///< Mask for the choice word tag.
const u32 kNumberMask = 0xff;      ///< Mask for the effect number in the choice word.
const u32 kBypass = 0x100;         ///< Choice-word bit: third send is bypassed.
const u32 kFull = 0x200;           ///< Choice-word bit: control words and shift row are populated.
const u32 kControls = 3;           ///< Number of effect controls on the stock FX page.
const u32 kLevelWord = 41;         ///< Track word for Aux 5's Level (4th knob on stock FX page).
const u32 kAuxPage = 0x0801eae4;   ///< Stock aux page word (0 on M1).
const u32 kKeyM1 = static_cast<u32>(opxy::hardware::Key::M1); ///< Physical key code for M1.
const u32 kFxPage = 21;                                       ///< Stock FX page slot ID.
const u32 kBadge = 0x40;                      ///< Offset of the fx2 badge group on the FX page.
const u32 kVisible = 0x5c;                    ///< Offset of a display node's shown byte.
using opxy::platform::shift_row::kAudioWords; ///< Audio-side track parameter words.
const u32 kInput = 0x11b00d48;       ///< Aux 5's input buffer: 64 interleaved stereo frames.
OPXY_STOCK_AT(kInputFlag, 84039579); ///< Encoder 1's input on/off flag in global RAM.
/// Stock scratch table for send effects (`0x8d50e048`); slot 15 is first.
OPXY_STOCK_AT(kScratch, 84a50b90);
/// Borrowed stock send slot (FX II) for scratch allocation.
const u32 kBorrowedSlot = static_cast<u32>(opxy::hardware::AuxId::FxII);
const char* const kListTitle = "fx III"; ///< Title shown on the effect selector list.
const char* const kBadgeText = "III";    ///< Badge text shown on the stock FX page.
const i32 kStockLabelX = 221952;         ///< Stock X coordinate (Q10) for the "II" badge text.
const i32 kStockFxX = 192973;            ///< Stock X coordinate (Q10) for the "FX" badge text.
const i32 kCentre = 3686;                ///< Q10 X offset to keep "III" centred in the badge box.
bool labelled;                           ///< Whether the stock FX page badge currently shows "III".
u32 object[120];                         ///< 480-byte FX object storage matching a stock FX slot.
i32 left[kFrames];                       ///< Left-channel scratch buffer for effect processing.
i32 right[kFrames];                      ///< Right-channel scratch buffer for effect processing.
bool inputView;        ///< GUI state: true when M1 shows the Input page while on send.
u32 built;             ///< Effect number currently constructed in `object`, plus one (0 = none).
bool sending;          ///< Audio-side flag tracking whether Aux 5 is currently on send.
unsigned char restore; ///< Saved input flag to restore when leaving send.
unsigned char written; ///< Last input flag value written by the audio stage.
const i32 kQuiet = static_cast<i32>(1u << 12u); ///< Silence-gate threshold (~-114 dBFS).
const u32 kTail = 4096; ///< Blocks below `kQuiet` before the silence gate suspends processing.
u32 quiet;              ///< Consecutive quiet blocks observed.

const u32 kBusShift = 11; ///< Bit shift between the aux bus and stock FX bus scale.
/// @brief Scale an effect output sample back to the aux bus with saturation.
/// @param sample Processed sample at FX bus scale.
/// @return Saturated sample at aux bus scale.
i32 toAux(i32 sample)
{
    const i32 limit = static_cast<i32>(0x7fffffffu >> kBusShift);
    if (sample > limit) {
        return 0x7fffffff;
    }
    if (sample < -limit - 1) {
        return static_cast<i32>(0x80000000u);
    }
    return static_cast<i32>(static_cast<u32>(sample) << kBusShift);
}

/// @brief Whether every sample in `samples` is within the silence-gate threshold `kQuiet`.
/// @param samples Interleaved stereo samples.
/// @param count Number of samples to inspect.
/// @return True when all samples are below `kQuiet`.
bool silent(const i32* samples, u32 count)
{
    for (u32 i = 0; i < count; ++i) {
        if (samples[i] > kQuiet || samples[i] < -kQuiet) {
            return false;
        }
    }
    return true;
}

/// @brief Table index of the effect named by a choice word, or -1 if invalid/unavailable.
/// @param choice Tagged choice word.
/// @param gui When true, require the effect to report `available()`.
/// @return Index into `sdk_third_send_effects`, or -1.
i32 find(u32 choice, bool gui = true)
{
    const u32 value = choice & ~(kBypass | kFull);
    const u32 number = value & kNumberMask;
    if ((value & kTagMask) != kTag || number >= sdk_third_send_record_count) {
        return -1;
    }
    for (u32 i = 0; i < sdk_third_send_effect_count; ++i) {
        if (sdk_third_send_effects[i].number() == number &&
            (!gui || sdk_third_send_effects[i].available())) {
            return static_cast<i32>(i);
        }
    }
    return -1;
}
/// @brief Whether `choice` selects a known effect.
/// @param choice Tagged choice word.
/// @param gui When true, require the effect to report `available()`.
/// @return True when `find(choice, gui) >= 0`.
bool chosen(u32 choice, bool gui = true)
{
    return find(choice, gui) >= 0;
}
/// @brief Whether `choice` carries the third-send tag.
/// @param choice Track choice word.
/// @return True when tagged.
bool tagged(u32 choice)
{
    return (choice & kTagMask & ~(kBypass | kFull)) == kTag;
}
/// @brief Whether `choice` is tagged for an effect missing from this build.
/// @param choice Track choice word.
/// @return True when tagged and unavailable.
bool missing(u32 choice)
{
    return tagged(choice) && !chosen(choice);
}
/// @brief Whether `choice` is tagged and bypassed.
/// @param choice Track choice word.
/// @return True when bypassed.
bool bypassed(u32 choice)
{
    return tagged(choice) && (choice & kBypass);
}
/// @brief Effect entry for `choice`, falling back to the first effect (stock delay).
/// @param choice Track choice word.
/// @param gui When true, require the effect to report `available()`.
/// @return Reference to the selected `ThirdSendEffect`.
const ThirdSendEffect& effectOf(u32 choice, bool gui = true)
{
    const i32 index = find(choice, gui);
    return sdk_third_send_effects[index < 0 ? 0 : index];
}

/// @brief Read a stored parameter word for Aux 5 from the GUI project.
/// @param index Parameter word index.
/// @return Stored 32-bit parameter word.
u32 stored(u32 index)
{
    return stock<u32(u32, u32, u32)>(OPXY_STOCK(8d5ac910))(kProject, kAudioTrack, index);
}
/// @brief Store a parameter word for Aux 5 in the GUI project.
/// @param index Parameter word index.
/// @param value 32-bit value to store.
void store(u32 index, u32 value)
{
    opxy::platform::set_parameter(kProject, kAudioTrack, index, static_cast<i32>(value));
}

/// @brief Populate the choice word, default controls, and shift row for `effect`.
/// @param effect Target effect entry.
/// @param choice Tagged choice word without `kFull`.
void fill(const ThirdSendEffect& effect, u32 choice)
{
    store(kChoiceWord, choice & ~kFull);
    for (u32 i = 0; i < 8; ++i) {
        store(opxy::platform::kThirdSendWords[i], static_cast<u32>(effect.defaults[i]));
    }
    store(kShiftWord, 0);
    store(kChoiceWord, choice | kFull);
}
/// @brief Select an effect by table index, preserving the bypass bit if already tagged.
/// @param index Index into `sdk_third_send_effects`.
void apply(u32 index)
{
    const u32 choice = stored(kChoiceWord);
    const ThirdSendEffect& effect = sdk_third_send_effects[index];
    fill(effect, (kTag | effect.number()) | (choice & kBypass & (tagged(choice) ? ~0u : 0u)));
}
/// @brief Ensure Aux 5's choice word and default controls are initialized when its page opens.
void complete()
{
    const u32 choice = stored(kChoiceWord);
    if (!tagged(choice)) {
        apply(0);
    } else if (chosen(choice) && !(choice & kFull)) {
        fill(effectOf(choice), choice);
    }
}

/// Stock selector dialog instance for the FX III effect list.
browser::StockSelector<opxy::platform::kThirdSendLimit> selector = {};
/// List labels populated by `listed()`.
const char* labels[opxy::platform::kThirdSendLimit];
/// Mapping from selector row index to `sdk_third_send_effects` index.
u32 rows[opxy::platform::kThirdSendLimit];
/// @brief Populate `labels` and `rows` with available effects.
/// @return Number of available effects.
u32 listed()
{
    u32 count = 0;
    for (u32 i = 0; i < sdk_third_send_effect_count && count < opxy::platform::kThirdSendLimit;
         ++i) {
        if (!sdk_third_send_effects[i].available()) {
            continue;
        }
        labels[count] = sdk_third_send_effects[i].label;
        rows[count++] = i;
    }
    return count;
}
/// @brief Selector callback when an effect row is picked.
/// @param row Selected row index.
void picked(void*, u32 row)
{
    apply(rows[row]);
    inputView = false;
}

/// @brief Whether Aux 5 is the currently selected track.
/// @return True when Aux 5 is selected.
bool onTrack()
{
    return byte(opxy::platform::kSelectedTrack) == kAudioTrack;
}
/// @brief Whether Aux 5's Input parameter is in the send detent.
/// @return True when on send.
bool onSend()
{
    return stored(0) >= kSendFrom;
}
/// @brief Whether Aux 5 is selected and on M1.
/// @return True when on Aux 5's M1 tab.
bool onM1()
{
    return onTrack() && word(kAuxPage) == 0;
}
/// @brief Whether the GUI should currently display the third-send effect page.
/// @return True when on Aux 5's M1 send page with an available effect.
bool showingFx()
{
    return onM1() && onSend() && !inputView && !missing(stored(kChoiceWord));
}
/// @brief Chosen effect's own page slot, or 0 for the stock FX page.
/// @return Page slot index, or 0.
u32 ownPage()
{
    const ThirdSendEffect& effect = effectOf(stored(kChoiceWord));
    if (!effect.ready) {
        return 0; // stock's
    }
    const u32 page =
        word(sdk_third_send_records + effect.number() * sdk_third_send_record_bytes + 12);
    return page == kFxPage ? 0 : page;
}

/// @brief Forward a third-send gesture to the linked extension.
/// @param which Gesture identifier (`opxy::third_send::kShiftM1`..`kTrackKeyAgain`).
/// @return True when the extension handled the gesture.
bool gesture(u32 which)
{
    const api::Controls* controls = sdkThirdSendControls();
    return controls && controls->gesture && controls->gesture(which);
}
} // namespace

// ---------------------------------------------------------------- what the extension calls
namespace opxy {
namespace third_send {
u32 effectCount()
{
    return listed();
}
const char* effectLabel(u32 index)
{
    return index < listed() ? labels[index] : nullptr;
}
u32 chosen()
{
    const i32 current = find(stored(kChoiceWord));
    const u32 count = listed();
    for (u32 row = 0; row < count; ++row) {
        if (static_cast<i32>(rows[row]) == current) {
            return row;
        }
    }
    return 0;
}
bool choose(u32 index)
{
    if (index >= listed()) {
        return false;
    }
    apply(rows[index]);
    return true;
}
bool openList()
{
    const u32 count = listed();
    if (!count) {
        return false;
    }
    return selector.open(kListTitle, labels, count, chosen(),
                         browser::Callbacks{nullptr, picked, nullptr, nullptr}, kAudioTrack);
}
bool bypassed()
{
    return ::bypassed(stored(kChoiceWord));
}
void bypass(bool on)
{
    if (!tagged(stored(kChoiceWord))) {
        apply(0);
    }
    const u32 choice = stored(kChoiceWord);
    store(kChoiceWord, on ? choice | kBypass : choice & ~kBypass);
}
u32 page()
{
    return inputView || missing(stored(kChoiceWord)) ? kInputPage : kEffectPage;
}
void show(u32 which)
{
    inputView = which == kInputPage;
}
} // namespace third_send
} // namespace opxy

// ---------------------------------------------------------------- the aux controller's sites
// Reached through the shared handlers (AuxTracks.cpp, AuxMenu.cpp) by sdk_third_send, or,
// in a build with no other user of the sites, straight from third_send_hooks.s.

/// @brief 8c08f540: Aux M1 page hook; returns -1 to leave the page to stock.
/// @return Page index, or -1 for stock.
i32 sdkThirdSendPage()
{
    if (!showingFx()) {
        return -1;
    }
    complete();
    if (!chosen(stored(kChoiceWord))) {
        return -1;
    }
    const u32 page = ownPage();
    return static_cast<i32>(page ? page : kFxPage);
}

/// @brief 8c08fa14: Aux encoder turn hook; returns 1 when handled.
/// @param encoder Encoder index.
/// @param event Raw encoder turn event.
/// @return 1 if handled, 0 otherwise.
u32 sdkThirdSendTurn(u32, u32 encoder, u32 event)
{
    const u32 position = encoder & 3u;
    if (!showingFx()) {
        if (onM1() && position == 0) {
            inputView = true;
        }
        return 0;
    }
    if (ownPage()) {
        sdkEffectTurn(kProject, kAudioTrack, position, event);
        return 1;
    }
    stock<u32(u32, u32, u32, u32)>(OPXY_STOCK(8d5ad5bc))(
        kProject, kAudioTrack,
        position < kControls ? opxy::platform::kThirdSendWords[position] : kLevelWord, event);
    return 1;
}

/// @brief 8c08fd30: Aux key hook before stock dispatch.
/// @param event Key event array.
/// @return Always 0 so stock continues.
u32 sdkThirdSendKey(u32, const u32* event)
{
    if (*event != kKeyM1 || !onTrack()) {
        return 0;
    }
    if (onM1() && onSend()) {
        gesture(api::kM1Again);
    } else {
        inputView = false;
    }
    return 0;
}

/// @brief 8c08f6ec: Shift + M1 handler on aux tracks.
void sdkThirdSendShiftM1()
{
    if (onTrack() && onSend()) {
        gesture(api::kShiftM1);
    }
}
namespace {
/// @brief Shared hook adapter for Shift + M1.
/// @return True when handled by the extension.
bool shiftM1Taken()
{
    return onTrack() && onSend() && gesture(api::kShiftM1);
}
} // namespace

/// @brief 8c08f610: Shift + an aux track's key.
/// @param track Target aux track index.
/// @return 1 if handled, 0 otherwise.
u32 sdkThirdSendShiftTrack(u32, u32 track)
{
    return track == kAudioTrack && onSend() && gesture(api::kShiftTrackKey) ? 1 : 0;
}

/// @brief 8c091fc8: Track key press notification.
/// @param track Target track index.
/// @param again Nonzero when pressing the already-selected track key.
void sdkThirdSendTrackKey(u32 track, u32 again)
{
    if (track != kAudioTrack) {
        return;
    }
    if (!again) {
        inputView = false;
    } else if (onM1() && onSend()) {
        gesture(api::kTrackKeyAgain);
    }
}

/// @brief Whether `track` plays through to the last instrument track (FX I, FX II, or Aux 5 on
/// send).
/// @param track Zero-based stock track index.
/// @return Nonzero when `track` plays through.
u32 sdkThirdSendPlaysThrough(u32 track)
{
    return track == static_cast<u32>(opxy::hardware::AuxId::FxI) ||
           track == static_cast<u32>(opxy::hardware::AuxId::FxII) ||
           (track == kAudioTrack && onSend());
}

// ---------------------------------------------------------------- the send pages
namespace {
/// @brief Chosen effect number if its own page is currently shown, or 0.
/// @return Effect number, or 0.
u32 own()
{
    return showingFx() && ownPage() ? effectOf(stored(kChoiceWord)).number() : 0;
}
/// @brief Stock FX page caption at `index` (fourth position is "Level").
/// @param index Control position (0..3).
/// @return Caption string, or null for stock's default.
const char* title(u32 index)
{
    return showingFx() && !ownPage() && index == kControls ? "Level" : nullptr;
}
/// Hook table registered at startup for shared aux/send-page handlers.
const opxy::platform::ThirdSendHooks hooks = {sdkThirdSendPage,
                                              sdkThirdSendKey,
                                              sdkThirdSendShiftTrack,
                                              shiftM1Taken,
                                              sdkThirdSendTurn,
                                              own,
                                              title,
                                              opxy::platform::thirdSendMixerTurn};
} // namespace

bool opxy::platform::thirdSendOnSend()
{
    return onSend();
}

/// @brief Register the third-send hook table at startup.
void sdkThirdSendStartup()
{
    sdk_third_send = &hooks;
}

/// @brief 8c08f7d2: Encoder 1's press input-flag check; inverted on send so stock keeps the flag.
/// @return Input flag value.
u32 sdkThirdSendEnabled()
{
    const u32 flag = byte(kInputFlag);
    if (!onSend()) {
        return flag;
    }
    if (!showingFx()) {
        gesture(api::kEncoder1Press);
    }
    return !flag;
}

/// @brief 8d5299a0: Input page enabled state; on send, follows the saved bypass.
/// @return Nonzero when enabled.
u32 sdkThirdSendShown()
{
    if (!onSend()) {
        return byte(kInputFlag);
    }
    return !bypassed(stored(kChoiceWord));
}

// The stock FX page (21) on Aux 5. It reads three things by selected track: the
// parameter vector, the effect number, whose -1 here would end its draw, and the name.
// Off the third send's page each passes to stock.
namespace {
/// @brief Whether `track` is Aux 5 currently showing its third-send stock FX page.
/// @param track Zero-based stock track index.
/// @return True when on Aux 5's send page.
bool onPage(u32 track)
{
    return track == kAudioTrack && showingFx();
}
} // namespace

/// @brief 8d53b5ac: Parameter vector for the stock FX page on Aux 5.
/// @param track Zero-based stock track index.
/// @return Address of the parameter vector.
u32 sdkThirdSendVector(u32 track)
{
    if (!onPage(track)) {
        return static_cast<u32>(reinterpret_cast<Address>(opxy::platform::track_parameters(track)));
    }
    static u32 words[8];
    static struct {
        u32 allocator;
        u32 begin;
        u32 end;
        u32 capacity;
    } vector;
    for (u32 i = 0; i < kControls; ++i) {
        words[i] = stored(opxy::platform::kThirdSendWords[i]);
    }
    words[kControls] = stored(kLevelWord);
    vector.allocator = 0;
    vector.begin = static_cast<u32>(reinterpret_cast<Address>(words));
    vector.end = vector.begin + (kControls + 1) * 4;
    vector.capacity = vector.begin + sizeof(words);
    return static_cast<u32>(reinterpret_cast<Address>(&vector));
}

/// @brief 8d53b5c0: Chosen effect number for the stock FX page on Aux 5.
/// @param track Zero-based stock track index.
/// @return Effect number.
i32 sdkThirdSendEffect(u32 track)
{
    if (!onPage(track)) {
        return stock<i32(u32)>(OPXY_STOCK(8d53b4f4))(track);
    }
    return static_cast<i32>(effectOf(stored(kChoiceWord)).number());
}

// The page's fx2 badge (a group holding its box, "II" and "FX") reads "II" as its
// second child whichever way the group lists them. Stock's draw has just hidden the
// badge on this track; the real FX II shares this page, so it gets its text back.
// "FX" is the third child; both texts move to keep the wider label centred in the
// box. A leaf's Q10 matrix is a b . c d . tx ty ., after its method table.
namespace {
/// @brief Update a text node's string and X coordinate on the stock FX page.
/// @param page Page object address.
/// @param nodeIndex Node index on the page.
/// @param text New text, or null to keep existing text.
/// @param x Q10 X position.
void placeText(u32 page, u32 nodeIndex, const char* text, i32 x)
{
    const u32 node = stock<u32(u32, u32, u32)>(OPXY_STOCK(8d520228))(page, nodeIndex, 0);
    if (!node) {
        return;
    }
    if (text) {
        opxy::platform::set_text(at<void>(node), text);
    }
    *at<volatile i32>(node + 4 + 6 * 4) = x;
}

/// @brief Update the FX page badge label and X positions.
/// @param page Page object address.
/// @param text Badge label ("II" or "III").
/// @param textX Q10 X coordinate for the badge label.
/// @param fxX Q10 X coordinate for the "FX" label.
void badge(u32 page, const char* text, i32 textX, i32 fxX)
{
    const u32 group = word(page + kBadge);
    if (!group) {
        return;
    }
    const u32 begin = word(group + 0x48);
    const u32 end = word(group + 0x4c);
    if (end - begin < 12) {
        return;
    }
    placeText(page, word(begin + 4), text, textX);
    placeText(page, word(begin + 8), nullptr, fxX);
}

} // namespace

/// @brief 8d53b83e: FX page name and badge update for Aux 5.
/// @param track Zero-based stock track index.
/// @param page Page object address.
/// @return Effect label string.
const char* sdkThirdSendName(u32 track, u32 page)
{
    if (!onPage(track)) {
        if (labelled) {
            badge(page, "II", kStockLabelX, kStockFxX);
        }
        labelled = false;
        return stock<const char*(u32)>(OPXY_STOCK(8d53b53a))(track);
    }
    if (const u32 group = word(page + kBadge)) {
        *at<volatile unsigned char>(group + kVisible) = 1;
    }
    badge(page, kBadgeText, kStockLabelX - kCentre, kStockFxX - kCentre);
    labelled = true;
    return effectOf(stored(kChoiceWord)).label;
}

// ---------------------------------------------------------------- audio
// Aux 5's stage (third_send_hooks.s, at 8d51234e), before the track's processor 8d50fdc0,
// with its first two arguments and the mixer's aux bus. 8d4ff264, with those arguments,
// gives the track's Input. While it reads index 4 (main out), whose input case leaves
// silence in 11b00d48, on send this runs the bus through the effect into that buffer.
// Both hold 64 interleaved stereo frames.
/// @brief Aux 5 audio stage (`8d51234e`), running the chosen send effect before `8d50fdc0`.
/// @param a Stock audio engine pointer.
/// @param b Track/slot argument passed to stock's processor.
/// @param aux Interleaved stereo aux bus (64 frames).
void sdkThirdSendStage(u32 a, u32 b, const i32* aux)
{
    // Stock's engine reset (8d50f23c, at the end of this block) re-inits the FX slots in
    // 11b01d88 when the engine's first byte (at `a`) is set. FX III's object lives here
    // instead, so it watches that byte too: an active block finishes (8d50f23c fades it to
    // zero), then drops `built` so the next block rebuilds and re-initializes the effect.
    const bool reset = *at<const volatile unsigned char>(a) != 0;
    const u32 input = stock<u32(u32, u32)>(OPXY_STOCK(8d4ff264))(a, b);
    // Input steps through ten buckets, two per stock input, storing each centre.
    // Of main out (index 4, 0.8..1), 0.85 stays that and 0.95 is send.
    const u32* words = stock<const u32*(u32, u32)>(OPXY_STOCK(8d518d94))(kAudioWords, kAudioTrack);
    const bool send = input == kMainOut && words[0] >= kSendFrom;
    // Encoder 1's input flag, not saved with a project, which the GUI publishes here when
    // it changes. On send it follows the saved bypass every block; on leaving it goes back
    // to the GUI's: as it was, or as the GUI last published it during send (a value other
    // than the stage's own), so a physical input never goes live by this route.
    volatile unsigned char& enabled = *at<volatile unsigned char>(kInputFlag);
    if (send != sending) {
        sending = send;
        if (send) {
            restore = written = enabled;
        } else {
            enabled = restore;
        }
    }
    if (!send) {
        if (reset) {
            built = 0;
        }
        quiet = 0;
        return;
    }
    const u32 choice = words[kChoiceWord];
    const bool off = bypassed(choice);
    if (enabled != written) {
        restore = enabled;
    }
    enabled = written = !off;
    if (off) {
        if (reset) {
            built = 0;
        }
        quiet = 0;
        return;
    }
    i32* buffer = at<i32>(kInput);
    const bool idle = silent(aux, 2 * kFrames);
    if (idle && quiet >= kTail) {
        if (reset) {
            built = 0;
            quiet = 0;
        }
        for (u32 i = 0; i < 2 * kFrames; ++i) {
            buffer[i] = 0;
        }
        return;
    }
    // A choice whose effect this build lacks leaves the return silent, as its page leaves M1
    // on the Input page; a word that isn't a choice yet plays the first effect.
    if (tagged(choice) && !chosen(choice, false)) {
        if (reset) {
            built = 0;
            quiet = 0;
        }
        for (u32 i = 0; i < 2 * kFrames; ++i) {
            buffer[i] = 0;
        }
        return;
    }
    const ThirdSendEffect& effect = effectOf(choice, false);
    const bool ownWords = chosen(choice, false) && (choice & kFull); // the words hold its controls
    void* self = object;
    if (built != effect.number() + 1) {
        // Records hold each effect's factory first. Its init asks stock's scratch for its
        // slot's memory, which only FX I and II have: FX II's, while init runs, with the
        // region's start moved up by the most any effect may take (512 KiB), so FX II's
        // effect keeps the first half and this one the second. A record without a factory
        // leaves the return silent.
        // Stock's effects are given FX II's slot; the collection's are given Aux 5's, whose
        // adapter asks stock's scratch for FX II's, never the on-chip loader's regions
        // (l2_data), and reads Aux 5's shift row (tooling/adapters/effect.py).
        const Factory factory = *at<const Factory>(sdk_third_send_records +
                                                   effect.number() * sdk_third_send_record_bytes);
        if (!factory) {
            for (u32 i = 0; i < 2 * kFrames; ++i) {
                buffer[i] = 0;
            }
            return;
        }
        factory(self);
        void** fresh = *static_cast<void***>(self);
        volatile u32& scratch = *at<volatile u32>(kScratch);
        const u32 lower = scratch;
        scratch = lower + sdk_third_send_buffer_limit;
        reinterpret_cast<Init>(fresh[0x14 / 4])(self, effect.ready ? kAudioTrack : kBorrowedSlot);
        scratch = lower;
        built = effect.number() + 1;
        quiet = 0;
    }
    void** methods = *static_cast<void***>(self);
    for (u32 i = 0; i < kFrames; ++i) {
        const __SIZE_TYPE__ pair = static_cast<__SIZE_TYPE__>(i) * 2;
        left[i] = opxy::q31::shift_right(aux[pair], kBusShift);
        right[i] = opxy::q31::shift_right(aux[pair + 1], kBusShift);
    }
    i32 parameters[8];
    for (u32 i = 0; i < 8; ++i) {
        parameters[i] = ownWords ? static_cast<i32>(words[opxy::platform::kThirdSendWords[i]])
                                 : effect.defaults[i];
    }
    reinterpret_cast<Process>(methods[0x10 / 4])(self, left, right, parameters);
    for (u32 i = 0; i < kFrames; ++i) {
        const __SIZE_TYPE__ pair = static_cast<__SIZE_TYPE__>(i) * 2;
        buffer[pair] = toAux(left[i]);
        buffer[pair + 1] = toAux(right[i]);
    }
    if (reset) {
        built = 0;
        quiet = 0;
    } else if (idle && silent(buffer, 2 * kFrames)) {
        if (quiet < kTail) {
            ++quiet;
        }
    } else {
        quiet = 0;
    }
}
