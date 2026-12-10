// The third send (docs/abi-1.2.1.md#third-send): a send effect on Aux 5. On the Input
// encoder's top detent the track takes this block's aux bus, runs it through the chosen
// effect, using that effect's stock FX object, and leaves the return in the track's input
// buffer. The effects are stock's send effects and the collection's (third_send.hpp). The
// choice is the track's word 7, which stock saves with the project and which no stock page
// reaches: kTag plus the effect's ID, with kBypass for the bypass and kFull once the control
// words hold that effect's controls. Only tagged values count, so whatever a project already
// holds there means the first effect. kThirdSendWords holds the effect's eight controls and
// word 36 its shift row, as on the sends. The send is always called FX III: the list's title
// and the FX page's badge are the SDK's, not the extension's. On send, M1 shows the effect's
// own page when it has one, whose encoders, presses and Shift row edit those words as on a
// send (synth_controls.cpp); otherwise the stock FX page, as on FX I and II, whose encoders
// edit the first three through stock's editor and whose fourth position is the track's Level,
// which the Input page also edits.
//
// What Aux 5's gestures do on send is the extension's (opxy/third_send.hpp): the SDK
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
#include "shift_row.hpp"
#include "stock.hpp"
#include "stock_browser.hpp"
#include "third_send.hpp"
#include <opxy/third_send.hpp>

extern "C" {
void sdk_third_send_stage(opxy::u32 a, opxy::u32 b, const opxy::i32* aux) __asm__("sdk_third_send_stage");
opxy::i32 sdk_third_send_page() __asm__("sdk_third_send_page");
opxy::u32 sdk_third_send_key(opxy::u32, const opxy::u32*) __asm__("sdk_third_send_key");
opxy::u32 sdk_third_send_shift_track(opxy::u32, opxy::u32) __asm__("sdk_third_send_shift_track");
void sdk_third_send_shift_m1() __asm__("sdk_third_send_shift_m1");
opxy::u32 sdk_third_send_turn(opxy::u32, opxy::u32, opxy::u32) __asm__("sdk_third_send_turn");
opxy::u32 sdk_third_send_vector(opxy::u32 track) __asm__("sdk_third_send_vector");
opxy::i32 sdk_third_send_effect(opxy::u32 track) __asm__("sdk_third_send_effect");
const char* sdk_third_send_name(opxy::u32 track, opxy::u32 page) __asm__("sdk_third_send_name");
opxy::u32 sdk_third_send_enabled() __asm__("sdk_third_send_enabled");
opxy::u32 sdk_third_send_shown() __asm__("sdk_third_send_shown");
opxy::u32 sdk_third_send_plays_through(opxy::u32 track) __asm__("sdk_third_send_plays_through");
void sdk_third_send_track_key(opxy::u32 track, opxy::u32 again) __asm__("sdk_third_send_track_key");
// The send page's turn (synth_controls.cpp), which the effect's own page shares.
opxy::u32 sdk_effect_turn(opxy::u32, opxy::u32, opxy::u32, opxy::u32) __asm__("sdk_effect_turn");
// The extension's controls (tooling/extensions.py writes it with the extension).
const opxy::third_send::Controls* sdk_third_send_controls() __asm__("sdk_third_send_controls");
}

namespace {
using opxy::i32;
using opxy::u32;
using opxy::platform::Address;
using opxy::platform::ThirdSendEffect;
using opxy::platform::at;
using opxy::platform::byte;
using opxy::platform::stock;
using opxy::platform::word;
namespace browser = opxy::platform::stock_browser;
namespace api = opxy::third_send;
using Process = void (*)(void*, i32*, i32*, const i32*);
using Init = void (*)(void*, u32);
using Factory = void* (*)(void*);
const u32 kFrames = 64;
const u32 kAudioTrack = opxy::platform::kThirdSendTrack, kChoiceWord = 7, kShiftWord = 36;
const u32 kMainOut = 4;
const u32 kSendFrom = 1932735283;  // 0.9, Q31
const u32 kProject = 0x86bd027c;   // the GUI's project
const u32 kTag = 0x53000000, kTagMask = 0xffffff00, kNumberMask = 0xff;
const u32 kBypass = 0x100;         // in the choice word: the send is off
const u32 kFull = 0x200;           // and every control word and the shift row are stored
const u32 kControls = 3, kLevelWord = 41;
const u32 kAuxPage = 0x0801eae4;   // 0 on M1
const u32 kKeyM1 = 6;
const u32 kFxPage = 21, kBadge = 0x40, kVisible = 0x5c;  // the page's badge group; a node's shown byte
using opxy::platform::shift_row::kAudioWords;  // the audio side's track parameter words
const u32 kInput = 0x11b00d48;       // Aux 5's input buffer: 64 interleaved stereo frames
const u32 kInputFlag = 0x84039579;   // encoder 1's input on/off, global RAM
// Stock's scratch for the sends' effects (0x8d50e048) returns a fixed address per send, the
// start of its 1 MiB region: slot 15's is here, slot 14's in the next word.
const u32 kScratch = 0x84a50b90, kBorrowedSlot = 15;
// The list's title and the FX page's badge, as FX II's read "fx II" and "II".
const char* const kListTitle = "fx III";
const char* const kBadgeText = "III";
// generic_fx2.svg's x for fx2's "II" and "FX", and the shift that keeps the three-character
// badge centred where FX II's two sit, Q10.
const i32 kStockLabelX = 221952, kStockFxX = 192973, kCentre = 3686;
bool labelled;
u32 object[120];  // 480 bytes, the stock FX slot's size
i32 left[kFrames], right[kFrames];
bool input_view;  // GUI: on send, M1 shows the Input page
u32 built;        // the effect number the object holds, plus one; 0 none
bool sending;
unsigned char restore, written;  // the input flag to restore on leaving send, and the stage's last
// Silence gate: once the bus and the effect's return have both stayed below kQuiet
// (about -114 dBFS) for kTail blocks, the effect stops running until the bus carries
// signal again. kTail, about 6 s, outlasts the longest echo gap: a delay holds at
// most one second per side (stock's and Ping Pong's), and a reverb's tail shows in
// its return, which keeps the count at zero.
const i32 kQuiet = 1 << 12;
const u32 kTail = 4096;
u32 quiet;

// The aux bus runs 2^11 above the FX buses stock's effects are written for (measured
// on the device: 2^10.7..2^11.2 with equal sends). Linear effects don't mind, but
// level-dependent ones (dist, lofi) saturate, so every effect gets the FX buses'
// level and its return goes back up, saturating.
const u32 kBusShift = 11;
i32 to_aux(i32 sample) {
    const i32 limit = 0x7fffffff >> kBusShift;
    if (sample > limit) return 0x7fffffff;
    if (sample < -limit - 1) return static_cast<i32>(0x80000000u);
    return static_cast<i32>(static_cast<u32>(sample) << kBusShift);
}

bool silent(const i32* samples, u32 count) {
    for (u32 i = 0; i < count; ++i)
        if (samples[i] > kQuiet || samples[i] < -kQuiet) return false;
    return true;
}

// The table index of the effect a choice word names, or -1: an untagged word, an
// ID out of the records' range, or one the table lacks. The GUI also asks whether
// this build has the effect (ready); the audio side can't, since an effect with its
// own display is ready only once the GUI's pages are, so it checks the effect's
// record for a factory before running it instead.
i32 find(u32 choice, bool gui = true) {
    const u32 value = choice & ~(kBypass | kFull), number = value & kNumberMask;
    if ((value & kTagMask) != kTag || number >= sdk_third_send_record_count) return -1;
    for (u32 i = 0; i < sdk_third_send_effect_count; ++i)
        if (sdk_third_send_effects[i].number() == number && (!gui || sdk_third_send_effects[i].available()))
            return static_cast<i32>(i);
    return -1;
}
bool chosen(u32 choice, bool gui = true) { return find(choice, gui) >= 0; }
// A choice the SDK stored: its effect may still be missing from this build, which keeps it.
bool tagged(u32 choice) { return (choice & kTagMask & ~(kBypass | kFull)) == kTag; }
bool missing(u32 choice) { return tagged(choice) && !chosen(choice); }
bool bypassed(u32 choice) { return tagged(choice) && (choice & kBypass); }
// What runs: the chosen effect, or the first (stock delay, always present).
const ThirdSendEffect& effect_of(u32 choice, bool gui = true) {
    const i32 index = find(choice, gui);
    return sdk_third_send_effects[index < 0 ? 0 : index];
}

u32 stored(u32 index) { return stock<u32(u32, u32, u32)>(0x8d5ac910)(kProject, kAudioTrack, index); }
void store(u32 index, u32 value) {
    opxy::platform::set_parameter(kProject, kAudioTrack, index, static_cast<i32>(value));
}

// Chooses the effect a choice word names. The word goes first without kFull, so the audio
// side plays the effect on its defaults while its controls and shift row are stored, never
// the controls of the effect before; then kFull.
void fill(const ThirdSendEffect& effect, u32 choice) {
    store(kChoiceWord, choice & ~kFull);
    for (u32 i = 0; i < 8; ++i) store(opxy::platform::kThirdSendWords[i], static_cast<u32>(effect.defaults[i]));
    store(kShiftWord, 0);
    store(kChoiceWord, choice | kFull);
}
void apply(u32 index) {
    const u32 choice = stored(kChoiceWord);
    const ThirdSendEffect& effect = sdk_third_send_effects[index];
    fill(effect, (kTag | effect.number()) | (choice & kBypass & (tagged(choice) ? ~0u : 0u)));
}
// The first time the effect's page shows: a word that isn't a choice yet gets the first
// effect, and a choice without kFull its controls. A choice whose effect this build lacks is
// never overwritten: a build that has it plays it again.
void complete() {
    const u32 choice = stored(kChoiceWord);
    if (!tagged(choice)) apply(0);
    else if (chosen(choice) && !(choice & kFull)) fill(effect_of(choice), choice);
}

// The list: the available effects; rows[] maps its rows to the table.
browser::StockSelector<opxy::platform::kThirdSendLimit> selector = {};
const char* labels[opxy::platform::kThirdSendLimit];
u32 rows[opxy::platform::kThirdSendLimit];
u32 listed() {
    u32 count = 0;
    for (u32 i = 0; i < sdk_third_send_effect_count && count < opxy::platform::kThirdSendLimit; ++i) {
        if (!sdk_third_send_effects[i].available()) continue;
        labels[count] = sdk_third_send_effects[i].label;
        rows[count++] = i;
    }
    return count;
}
void picked(void*, u32 row) {
    apply(rows[row]);
    input_view = false;
}

bool on_track() { return byte(opxy::platform::kSelectedTrack) == kAudioTrack; }
bool on_send() { return stored(0) >= kSendFrom; }
bool on_m1() { return on_track() && word(kAuxPage) == 0; }
// GUI: track 5's M1 shows the effect's page, its own or the stock FX page.
bool showing_fx() { return on_m1() && on_send() && !input_view && !missing(stored(kChoiceWord)); }
// The chosen effect's own page: its record's page (word 3), or 0 on the stock FX page.
u32 own_page() {
    const ThirdSendEffect& effect = effect_of(stored(kChoiceWord));
    if (!effect.ready) return 0;  // stock's
    const u32 page = word(sdk_third_send_records + effect.number() * sdk_third_send_record_bytes + 12);
    return page == kFxPage ? 0 : page;
}

// The extension's answer to a gesture on send.
bool gesture(u32 which) {
    const api::Controls* controls = sdk_third_send_controls();
    return controls && controls->gesture && controls->gesture(which);
}
}

// ---------------------------------------------------------------- what the extension calls
namespace opxy { namespace third_send {
u32 effect_count() { return listed(); }
const char* effect_label(u32 index) { return index < listed() ? labels[index] : nullptr; }
u32 chosen() {
    const i32 current = find(stored(kChoiceWord));
    const u32 count = listed();
    for (u32 row = 0; row < count; ++row)
        if (static_cast<i32>(rows[row]) == current) return row;
    return 0;
}
bool choose(u32 index) {
    if (index >= listed()) return false;
    apply(rows[index]);
    return true;
}
bool open_list() {
    const u32 count = listed();
    if (!count) return false;
    return selector.open(kListTitle, labels, count, chosen(),
                         browser::Callbacks{nullptr, picked, nullptr, nullptr}, kAudioTrack);
}
bool bypassed() { return ::bypassed(stored(kChoiceWord)); }
void bypass(bool on) {
    if (!tagged(stored(kChoiceWord))) apply(0);
    const u32 choice = stored(kChoiceWord);
    store(kChoiceWord, on ? choice | kBypass : choice & ~kBypass);
}
u32 page() { return input_view || missing(stored(kChoiceWord)) ? input_page : effect_page; }
void show(u32 which) { input_view = which == input_page; }
}}

// ---------------------------------------------------------------- the aux controller's sites
// Reached through the shared handlers (aux_tracks.cpp, aux_menu.cpp) by sdk_third_send, or,
// in a build with no other user of the sites, straight from third_send_hooks.s.

// 8c08f540: the aux page. -1 leaves it to stock: also when the chosen effect isn't in this
// build, whose Input page then shows, and Shift + M1 can choose another.
i32 sdk_third_send_page() {
    if (!showing_fx()) return -1;
    complete();
    if (!chosen(stored(kChoiceWord))) return -1;
    const u32 page = own_page();
    return static_cast<i32>(page ? page : kFxPage);
}

// 8c08fa14: an encoder turn. 1 when it was this page's. Turning Input keeps the Input
// page up, so arriving on send doesn't take it away mid-turn.
u32 sdk_third_send_turn(u32, u32 encoder, u32 event) {
    const u32 position = encoder & 3;
    if (!showing_fx()) {
        if (on_m1() && position == 0) input_view = true;
        return 0;
    }
    if (own_page()) {
        sdk_effect_turn(kProject, kAudioTrack, position, event);
        return 1;
    }
    stock<u32(u32, u32, u32, u32)>(0x8d5ad5bc)(kProject, kAudioTrack,
        position < kControls ? opxy::platform::kThirdSendWords[position] : kLevelWord, event);
    return 1;
}

// 8c08fd30: a key on the aux controller, before stock's dispatch, which it always goes on
// to. M1 arriving on send shows the effect; M1 while its page is up is the extension's.
u32 sdk_third_send_key(u32, const u32* event) {
    if (*event != kKeyM1 || !on_track()) return 0;
    if (on_m1() && on_send()) gesture(api::m1_again);
    else input_view = false;
    return 0;
}

// 8c08f6ec: Shift + M1, which stock swallows on aux tracks.
void sdk_third_send_shift_m1() {
    if (on_track() && on_send()) gesture(api::shift_m1);
}
namespace {
bool shift_m1_taken() { return on_track() && on_send() && gesture(api::shift_m1); }
}

// 8c08f610: Shift + an aux track's key, whose stock list acts only on the two sends.
u32 sdk_third_send_shift_track(u32, u32 track) {
    return track == kAudioTrack && on_send() && gesture(api::shift_track_key) ? 1 : 0;
}

// 8c091fc8: a track key's press, which stock marks as a press of the selected track's key
// before it selects the track (a no-op for the same track). Arriving on Aux 5 shows the
// effect; pressing Aux 5's key again on M1 on send is the extension's.
void sdk_third_send_track_key(u32 track, u32 again) {
    if (track != kAudioTrack) return;
    if (!again) input_view = false;
    else if (on_m1() && on_send()) gesture(api::track_key_again);
}

// Stock's four tests of a track for FX I and II, under which the keyboard, its notes'
// recording and the octave keys act on the last instrument track (8d5844bc) instead:
// the live notes' forwarding (8d595280), recording's start (8d596ed2) and minus and plus
// (8c091a02, 8c091c32). Aux 5 on send passes the test too, so it plays through as they do.
u32 sdk_third_send_plays_through(u32 track) {
    return track == 14 || track == 15 || (track == kAudioTrack && on_send());
}

// ---------------------------------------------------------------- the send pages
namespace {
u32 own() { return showing_fx() && own_page() ? effect_of(stored(kChoiceWord)).number() : 0; }
// The stock FX page's fourth position is the send's Level.
const char* title(u32 index) { return showing_fx() && !own_page() && index == kControls ? "Level" : nullptr; }
const opxy::platform::ThirdSendHooks hooks = {
    sdk_third_send_page, sdk_third_send_key, sdk_third_send_shift_track, shift_m1_taken, sdk_third_send_turn,
    own, title, opxy::platform::third_send_mixer_turn};
}
bool opxy::platform::third_send_on_send() { return on_send(); }

void sdk_third_send_startup() { sdk_third_send = &hooks; }

// 8c08f7d2: encoder 1's press, reading the input flag it is about to invert. On send the
// press on the Input page is the extension's, and the flag stays as it is: the inverse
// here, since stock inverts it.
u32 sdk_third_send_enabled() {
    const u32 flag = byte(kInputFlag);
    if (!on_send()) return flag;
    if (!showing_fx()) gesture(api::encoder1_press);
    return !flag;
}

// 8d5299a0: the Input page reading that flag to draw its state. On send the saved bypass
// decides.
u32 sdk_third_send_shown() {
    if (!on_send()) return byte(kInputFlag);
    return !bypassed(stored(kChoiceWord));
}

// The stock FX page (21) on Aux 5. It reads three things by selected track: the
// parameter vector, the effect number, whose -1 here would end its draw, and the name.
// Off the third send's page each passes to stock.
namespace {
bool on_page(u32 track) { return track == kAudioTrack && showing_fx(); }
}

// 8d53b5ac
u32 sdk_third_send_vector(u32 track) {
    if (!on_page(track)) return static_cast<u32>(reinterpret_cast<Address>(opxy::platform::track_parameters(track)));
    static u32 words[8];
    static struct { u32 allocator, begin, end, capacity; } vector;
    for (u32 i = 0; i < kControls; ++i) words[i] = stored(opxy::platform::kThirdSendWords[i]);
    words[kControls] = stored(kLevelWord);
    vector.allocator = 0;
    vector.begin = static_cast<u32>(reinterpret_cast<Address>(words));
    vector.end = vector.begin + (kControls + 1) * 4;
    vector.capacity = vector.begin + sizeof(words);
    return static_cast<u32>(reinterpret_cast<Address>(&vector));
}

// 8d53b5c0
i32 sdk_third_send_effect(u32 track) {
    if (!on_page(track)) return stock<i32(u32)>(0x8d53b4f4)(track);
    return static_cast<i32>(effect_of(stored(kChoiceWord)).number());
}

// The page's fx2 badge (a group holding its box, "II" and "FX") reads "II" as its
// second child whichever way the group lists them. Stock's draw has just hidden the
// badge on this track; the real FX II shares this page, so it gets its text back.
// "FX" is the third child; both texts move to keep the wider label centred in the
// box. A leaf's Q10 matrix is a b . c d . tx ty ., after its method table.
namespace {
void place_text(u32 page, u32 node_index, const char* text, i32 x) {
    const u32 node = stock<u32(u32, u32, u32)>(0x8d520228)(page, node_index, 0);
    if (!node) return;
    if (text) opxy::platform::set_text(at<void>(node), text);
    *at<volatile i32>(node + 4 + 6 * 4) = x;
}

void badge(u32 page, const char* text, i32 text_x, i32 fx_x) {
    const u32 group = word(page + kBadge);
    if (!group) return;
    const u32 begin = word(group + 0x48), end = word(group + 0x4c);
    if (end - begin < 12) return;
    place_text(page, word(begin + 4), text, text_x);
    place_text(page, word(begin + 8), nullptr, fx_x);
}

}

// 8d53b83e (third_send_hooks.s passes the page)
const char* sdk_third_send_name(u32 track, u32 page) {
    if (!on_page(track)) {
        if (labelled) badge(page, "II", kStockLabelX, kStockFxX);
        labelled = false;
        return stock<const char*(u32)>(0x8d53b53a)(track);
    }
    if (const u32 group = word(page + kBadge)) *at<volatile unsigned char>(group + kVisible) = 1;
    badge(page, kBadgeText, kStockLabelX - kCentre, kStockFxX - kCentre);
    labelled = true;
    return effect_of(stored(kChoiceWord)).label;
}

// ---------------------------------------------------------------- audio
// Aux 5's stage (third_send_hooks.s, at 8d51234e), before the track's processor 8d50fdc0,
// with its first two arguments and the mixer's aux bus. 8d4ff264, with those arguments,
// gives the track's Input. While it reads index 4 (main out), whose input case leaves
// silence in 11b00d48, on send this runs the bus through the effect into that buffer.
// Both hold 64 interleaved stereo frames.
void sdk_third_send_stage(u32 a, u32 b, const i32* aux) {
    const u32 input = stock<u32(u32, u32)>(0x8d4ff264)(a, b);
    // Input steps through ten buckets, two per stock input, storing each centre.
    // Of main out (index 4, 0.8..1), 0.85 stays that and 0.95 is send.
    const u32* words = stock<const u32*(u32, u32)>(0x8d518d94)(kAudioWords, kAudioTrack);
    const bool send = input == kMainOut && words[0] >= kSendFrom;
    // Encoder 1's input flag, not saved with a project, which the GUI publishes here when
    // it changes. On send it follows the saved bypass every block; on leaving it goes back
    // to the GUI's: as it was, or as the GUI last published it during send (a value other
    // than the stage's own), so a physical input never goes live by this route.
    volatile unsigned char& enabled = *at<volatile unsigned char>(kInputFlag);
    if (send != sending) {
        sending = send;
        if (send) restore = written = enabled;
        else enabled = restore;
    }
    if (!send) {
        quiet = 0;
        return;
    }
    const u32 choice = words[kChoiceWord];
    const bool off = bypassed(choice);
    if (enabled != written) restore = enabled;
    enabled = written = !off;
    if (off) {
        quiet = 0;
        return;
    }
    i32* buffer = at<i32>(kInput);
    const bool idle = silent(aux, 2 * kFrames);
    if (idle && quiet >= kTail) {
        for (u32 i = 0; i < 2 * kFrames; ++i) buffer[i] = 0;
        return;
    }
    // A choice whose effect this build lacks leaves the return silent, as its page leaves M1
    // on the Input page; a word that isn't a choice yet plays the first effect.
    if (tagged(choice) && !chosen(choice, false)) {
        for (u32 i = 0; i < 2 * kFrames; ++i) buffer[i] = 0;
        return;
    }
    const ThirdSendEffect& effect = effect_of(choice, false);
    const bool own_words = chosen(choice, false) && (choice & kFull);  // the words hold its controls
    void* self = object;
    if (built != effect.number() + 1) {
        // Records hold each effect's factory first. Its init asks stock's scratch for its
        // slot's memory, which only FX I and II have: FX II's, while init runs, with the
        // region's start moved up by the most any effect may take (512 KiB), so FX II's
        // effect keeps the first half and this one the second. A record without a factory
        // leaves the return silent.
        // Stock's effects are given FX II's slot; the collection's are given Aux 5's, whose
        // adapter asks stock's scratch for FX II's, never the on-chip loader's regions
        // (l2_data), and reads Aux 5's shift row (tooling/adapters.py).
        const Factory factory =
            *at<const Factory>(sdk_third_send_records + effect.number() * sdk_third_send_record_bytes);
        if (!factory) {
            for (u32 i = 0; i < 2 * kFrames; ++i) buffer[i] = 0;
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
        left[i] = aux[2 * i] >> kBusShift;
        right[i] = aux[2 * i + 1] >> kBusShift;
    }
    i32 parameters[8];
    for (u32 i = 0; i < 8; ++i)
        parameters[i] = own_words ? static_cast<i32>(words[opxy::platform::kThirdSendWords[i]]) : effect.defaults[i];
    reinterpret_cast<Process>(methods[0x10 / 4])(self, left, right, parameters);
    for (u32 i = 0; i < kFrames; ++i) {
        buffer[2 * i] = to_aux(left[i]);
        buffer[2 * i + 1] = to_aux(right[i]);
    }
    if (idle && silent(buffer, 2 * kFrames)) {
        if (quiet < kTail) ++quiet;
    } else {
        quiet = 0;
    }
}
