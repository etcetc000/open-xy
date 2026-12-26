// Execute the third send (third_send.cpp) against stock boundary doubles: the effect list
// and its picker, the extension-facing API, the aux controller's sites, the FX page's hooks,
// encoder 1's bypass and the audio path.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ThirdSend.cpp>

namespace {
using opxy::i32;
using opxy::u32;
using opxy::platform::Address;
namespace ts = opxy::third_send;
void require(bool ok, const char* message) {
    if (!ok) { std::fprintf(stderr, "%s\n", message); std::exit(1); }
}

// The project's stored words on the GUI side, and the audio side's copy.
u32 host_words[64], host_audio[64];
u32 host_edits, host_edit_index, host_edit_event;
unsigned char host_selected = 12, host_flag = 1, host_reset = 0;
u32 host_tab;
i32 host_buffer[128];
u32 host_scratch = 0x84a00000, host_scratch_in_init;
u32 host_init_slot;
unsigned char host_page[0x400];  // the FX page, its badge group and the group's three children

// Effects: one record per ID. A record holds its factory first.
struct Record { void* (*factory)(void*); unsigned char rest[48 - sizeof(void*)]; };
static_assert(sizeof(Record) == 48, "Record stride");
Record host_records[63];
u32 built_count[63], processed;
u32 last_effect;
i32 last_left0, last_parameters[8];

// A test effect: process doubles the signal, so saturation shows.
void host_process(void* self, i32* left, i32* right, const i32* parameters) {
    ++processed;
    last_effect = static_cast<u32*>(self)[2];
    last_left0 = left[0];
    for (u32 i = 0; i < 8; ++i) last_parameters[i] = parameters[i];
    for (u32 i = 0; i < 64; ++i) {
        left[i] = left[i] * 2;
        right[i] = right[i] * 2;
    }
}
void host_init(void*, u32 slot) { host_init_slot = slot; host_scratch_in_init = host_scratch; }
void* host_vtable[8] = {nullptr, nullptr, nullptr, nullptr, reinterpret_cast<void*>(&host_process),
                        reinterpret_cast<void*>(&host_init), nullptr, nullptr};
template <u32 N> void* host_factory(void* storage) {
    ++built_count[N];
    void** object = static_cast<void**>(storage);
    object[0] = host_vtable;
    static_cast<u32*>(storage)[2] = N;  // after the vtable pointer on 32- and 64-bit hosts
    return storage;
}

int present() { return 1; }
int absent() { return 0; }

// The stock picker: what the last open listed.
u32 host_opened, host_count, host_initial;
const char* host_labels[32];
opxy::platform::stock_browser::Callbacks host_callbacks;
i32 host_number;

u32 host_stored(u32 project, u32 track, u32 index) {
    require(project == 0x86bd027c && track == 12 && index < 64, "Wrong stored word");
    return host_words[index];
}
u32 host_choice_writes[4], host_choice_count;  // the choice word's stores, in order
u32 host_set(u32 project, u32 track, u32 index, i32 value) {
    require(project == 0x86bd027c && track == 12 && index < 64, "Wrong set");
    host_words[index] = static_cast<u32>(value);
    if (index == 7 && host_choice_count < 4) host_choice_writes[host_choice_count++] = static_cast<u32>(value);
    return 1;
}
u32 host_edit(u32 project, u32 track, u32 index, u32 event) {
    require(project == 0x86bd027c && track == 12, "Wrong edit");
    ++host_edits; host_edit_index = index; host_edit_event = event;
    return 1;
}
const u32* host_audio_words(u32 base, u32 track) {
    require(base == 0x84eab39c && track == 12, "Wrong audio words");
    return host_audio;
}
u32 host_stock_vector(u32) { return 0xabc; }
// A record's page (word 3), which the third send reads to find an effect's own page.
void set_page(u32 number, u32 page) {
    *reinterpret_cast<u32*>(reinterpret_cast<unsigned char*>(&host_records[number]) + 12) = page;
}
i32 host_stock_effect(u32) { return -7; }
const char* host_stock_name(u32) { return "stock"; }

// The badge group's children, found by index: a node each, at 0x90000200 + 0x20 * index.
u32 host_find_node(u32 page, u32 index, u32) {
    require(page == 0x90000000, "Badge node of another page");
    return 0x90000200 + 0x20 * index;
}
const char* host_text[3];  // the last text set on each node
void host_set_text(void* node, const char* text) {
    const unsigned long offset = static_cast<unsigned char*>(node) - host_page;
    require(offset >= 0x220 && offset <= 0x240, "Text set on a node that isn't a badge child");
    host_text[(offset - 0x200) / 0x20] = text;
}
i32 node_x(u32 index) {
    i32 x;
    std::memcpy(&x, host_page + 0x200 + 0x20 * index + 4 + 6 * 4, sizeof x);
    return x;
}

// The extension's controls: every gesture it is passed is logged, and it takes them when told to.
u32 host_gestures, host_last_gesture;
bool host_takes;
bool host_gesture(u32 which) { ++host_gestures; host_last_gesture = which; return host_takes; }
ts::Controls host_controls = {host_gesture};
bool host_has_controls = true;
}

// The table third_send.hpp declares: two stock effects, one present collection
// effect (20) and one this build lacks (21).
const opxy::platform::ThirdSendEffect sdk_third_send_effects[] = {
    {reinterpret_cast<const char*>(0), nullptr, "delay", {100, 101, 102, 103, 104, 105, 106, 107}},
    {reinterpret_cast<const char*>(5), nullptr, "reverb", {500, 501, 502, 503, 0, 0, 0, 0}},
    {reinterpret_cast<const char*>(20), present, "probefx", {2000, 2001, 2002, 2003, 2004, 0, 0, 0}},
    {reinterpret_cast<const char*>(21), absent, "gone", {2100, 2101, 2102, 2103, 0, 0, 0, 0}},
};
const u32 sdk_third_send_effect_count = 4;
const u32 sdk_third_send_records = 0x8d4cc380;
const u32 sdk_third_send_record_bytes = 48;
const u32 sdk_third_send_record_count = 63;
const u32 sdk_third_send_buffer_limit = 524288;

// The mixer's turn (third_send_marks.cpp), which the hook table names.
u32 opxy::platform::thirdSendMixerTurn(void*, u32, const i32*) { return 0; }
// synth_controls.cpp defines the table pointer in a build; startup fills it in.
const opxy::platform::ThirdSendHooks* sdk_third_send = nullptr;

const opxy::third_send::Controls* sdkThirdSendControls() { return host_has_controls ? &host_controls : nullptr; }

bool opxy::platform::stock_browser::detail::open(Session&, Row*, u32 count, const char* title,
        const char* const* labels, u32 initial, Callbacks callbacks, i32 track) {
    require(std::strcmp(title, "fx III") == 0, "Picker title");
    ++host_opened; host_count = count; host_initial = initial; host_callbacks = callbacks; host_number = track;
    for (u32 i = 0; i < count; ++i) host_labels[i] = labels[i];
    return true;
}

// The send page's turn (synth_controls.cpp), which the third send's own page shares.
u32 host_turns, host_turn_index, host_turn_event;
u32 sdkEffectTurn(u32 project, u32 track, u32 index, u32 event) {
    require(project == 0x86bd027c && track == 12, "Wrong own-page turn");
    ++host_turns; host_turn_index = index; host_turn_event = event;
    return 0;
}

// 8d4ff264: the track's Input, from the arguments Aux 5's stage passes on.
u32 host_input_value, host_input_a, host_input_b;
u32 host_input(u32 a, u32 b) { host_input_a = a; host_input_b = b; return host_input_value; }

Address opxy::platform::host_stock_address(Address address) {
    if (address == 0x8d000001) return reinterpret_cast<Address>(&host_reset);
    if (address == 0x8d4ff264) return reinterpret_cast<Address>(&host_input);
    if (address == 0x840a0534) return reinterpret_cast<Address>(&host_selected);
    if (address == 0x0801eae4) return reinterpret_cast<Address>(&host_tab);
    if (address == 0x84039579) return reinterpret_cast<Address>(&host_flag);
    if (address == 0x84a50b90) return reinterpret_cast<Address>(&host_scratch);
    if (address == 0x11b00d48) return reinterpret_cast<Address>(host_buffer);
    if (address >= 0x8d4cc380 && address < 0x8d4cc380 + sizeof(host_records))
        return reinterpret_cast<Address>(host_records) + address - 0x8d4cc380;
    if (address >= 0x90000000 && address < 0x90000000 + sizeof(host_page))
        return reinterpret_cast<Address>(host_page) + address - 0x90000000;
    if (address == 0x8d5ac910) return reinterpret_cast<Address>(&host_stored);
    if (address == 0x8d5acf28) return reinterpret_cast<Address>(&host_set);
    if (address == 0x8d5ad5bc) return reinterpret_cast<Address>(&host_edit);
    if (address == 0x8d518d94) return reinterpret_cast<Address>(&host_audio_words);
    if (address == 0x8d4d72a8) return reinterpret_cast<Address>(&host_stock_vector);
    if (address == 0x8d53b4f4) return reinterpret_cast<Address>(&host_stock_effect);
    if (address == 0x8d53b53a) return reinterpret_cast<Address>(&host_stock_name);
    if (address == 0x8d520228) return reinterpret_cast<Address>(&host_find_node);
    if (address == 0x8d6011f0) return reinterpret_cast<Address>(&host_set_text);
    std::fprintf(stderr, "Unmapped stock address %#lx\n", static_cast<unsigned long>(address)); std::abort();
}

namespace {
const u32 kSend = 0x7a000000;      // Input's top detent (0.95)
const u32 kMain = 0x6ccccccc;      // main out's own detent (0.85)
u32 tag(u32 number) { return 0x53000000 | number; }
u32 full(u32 number) { return tag(number) | 0x200; }  // all eight controls stored
i32 aux_bus[128];

void fill_bus(i32 value) { for (u32 i = 0; i < 128; ++i) aux_bus[i] = value; }
void block(u32 input = 4) {
    host_input_value = input;
    sdkThirdSendStage(0x8d000001u, 0x8d000002u, aux_bus);
    require(host_input_a == 0x8d000001u && host_input_b == 0x8d000002u, "The stage's arguments reach the Input query");
}
// The GUI's store reaches the audio side as stock's set does.
void publish() { for (u32 i = 0; i < 64; ++i) host_audio[i] = host_words[i]; }
// Runs a gesture-causing call and answers which gesture it passed, or -1 for none.
i32 gestured(u32 before) { return host_gestures == before ? -1 : static_cast<i32>(host_last_gesture); }
}

int main() {
    host_records[0].factory = host_factory<0>;
    host_records[5].factory = host_factory<5>;
    host_records[20].factory = host_factory<20>;
    // The page's badge group, at page + 0x40, with the three children box, "II", "FX".
    *reinterpret_cast<u32*>(host_page + 0x40) = 0x90000100;
    *reinterpret_cast<u32*>(host_page + 0x100 + 0x48) = 0x90000300;
    *reinterpret_cast<u32*>(host_page + 0x100 + 0x4c) = 0x90000300 + 12;
    for (u32 i = 0; i < 3; ++i) *reinterpret_cast<u32*>(host_page + 0x300 + 4 * i) = i;

    // Hooks: null until startup fills them in.
    require(sdk_third_send == nullptr, "Hooks set before startup");
    sdkThirdSendStartup();
    require(sdk_third_send != nullptr, "Startup didn't set the hooks");
    const opxy::platform::ThirdSendHooks& hook = *sdk_third_send;
    const u32 m1 = 6, m2 = 7;
    u32 before;

    // Off send nothing changes: stock's page, encoder 1 is stock's, and no gesture is passed
    // even to an extension that would take it.
    host_takes = true;
    host_words[0] = kMain;
    require(sdkThirdSendPage() == -1 && hook.page() == -1, "The third send took the page off send");
    require(sdkThirdSendEnabled() == host_flag && sdkThirdSendShown() == host_flag, "Encoder 1 changed off send");
    require(sdkThirdSendVector(12) == 0xabc && sdkThirdSendEffect(12) == -7 &&
            std::strcmp(sdkThirdSendName(12, 0x90000000), "stock") == 0, "FX page left stock off send");
    require(sdkThirdSendShiftTrack(0, 12) == 0 && hook.shiftTrack(0, 12) == 0, "Shift + track key taken off send");
    require(!hook.shiftM1(), "Shift + M1 taken off send");
    sdkThirdSendShiftM1();
    sdkThirdSendKey(0, &m1);
    require(sdkThirdSendTurn(0, 0, 1) == 0, "A turn was taken off send");
    require(host_gestures == 0, "A gesture reached the extension off send");

    // On send, Shift + the track key is the extension's, on track 12 only, taken or not.
    host_words[0] = kSend;
    host_words[7] = 0x12345678;  // whatever an old project holds: the first effect
    host_takes = false;
    before = host_gestures;
    require(sdkThirdSendShiftTrack(0, 11) == 0 && gestured(before) == -1,
            "Shift + another track's key reached the extension");
    require(sdkThirdSendShiftTrack(0, 12) == 0 && gestured(before) == ts::kShiftTrackKey,
            "A declined Shift + track key was reported taken");
    host_takes = true;
    before = host_gestures;
    require(sdkThirdSendShiftTrack(0, 12) == 1 && gestured(before) == ts::kShiftTrackKey,
            "A taken Shift + track key");
    require(hook.shiftTrack(0, 12) == 1, "The hook table's Shift + track key");
    // Shift + M1 on send is the extension's; the table says whether it took it.
    before = host_gestures;
    sdkThirdSendShiftM1();
    require(gestured(before) == ts::kShiftM1, "Shift + M1 not passed on send");
    host_takes = false;
    require(!hook.shiftM1() && host_last_gesture == ts::kShiftM1, "The hook table's Shift + M1 declined");
    host_takes = true;
    require(hook.shiftM1(), "The hook table's Shift + M1 taken");
    host_selected = 11;
    before = host_gestures;
    sdkThirdSendShiftM1();
    require(!hook.shiftM1() && gestured(before) == -1, "Shift + M1 reached the extension on another track");
    host_selected = 12;
    // An extension with no gesture callback, or none at all, takes nothing.
    host_controls.gesture = nullptr;
    require(sdkThirdSendShiftTrack(0, 12) == 0 && !hook.shiftM1(), "A missing gesture callback took a gesture");
    host_controls.gesture = host_gesture;
    host_has_controls = false;
    require(sdkThirdSendShiftTrack(0, 12) == 0 && !hook.shiftM1(), "A build without controls took a gesture");
    host_has_controls = true;

    // The extension's view of the list: the available effects only, titled by its controls.
    host_takes = false;
    require(ts::effectCount() == 3 && ts::chosen() == 0, "Effect count or first choice");
    require(std::strcmp(ts::effectLabel(0), "delay") == 0 && std::strcmp(ts::effectLabel(1), "reverb") == 0 &&
            std::strcmp(ts::effectLabel(2), "probefx") == 0 && ts::effectLabel(3) == nullptr, "Effect labels");
    require(ts::openList() && host_opened == 1 && host_count == 3 && host_initial == 0 && host_number == 12,
            "Picker rows");
    require(std::strcmp(host_labels[0], "delay") == 0 && std::strcmp(host_labels[1], "reverb") == 0 &&
            std::strcmp(host_labels[2], "probefx") == 0, "Picker skipped or misnamed an effect");
    // Choosing stores the tagged ID, marked full, the effect's eight defaults in
    // their words and the shift row's first choices, and switches to the effect page
    // (opening the list without picking leaves the Input page up).
    require(ts::page() == ts::kInputPage, "Opening the list without picking changed the page");
    host_words[36] = 99;
    host_callbacks.confirm(host_callbacks.context, 2);
    require(ts::page() == ts::kEffectPage, "Picking an effect didn't switch to the effect page");
    require(host_words[7] == full(20) && host_words[4] == 2000 && host_words[5] == 2001 && host_words[6] == 2002,
            "Choice not stored");
    require(host_words[37] == 2003 && host_words[49] == 2004 && host_words[54] == 0 && host_words[36] == 0,
            "Controls 4..8 or the shift row not stored");
    require(ts::chosen() == 2, "The chosen effect isn't its row");
    require(ts::openList() && host_initial == 2, "Picker didn't start on the current effect");
    // choose() does what a pick stores; a row past the list changes nothing.
    require(ts::choose(1) && host_words[7] == full(5) && host_words[4] == 500 && ts::chosen() == 1, "choose(1)");
    require(!ts::choose(3) && host_words[7] == full(5), "choose() past the list");
    require(ts::choose(2) && host_words[7] == full(20) && host_words[4] == 2000, "choose(2)");

    // The page: the FX page on M1 on send, or the Input page when the extension shows it.
    host_selected = 12; host_tab = 0;
    require(ts::page() == ts::kEffectPage, "M1 doesn't start on the effect page");
    require(sdkThirdSendPage() == 21 && hook.page() == 21, "FX page not shown");
    require(sdkThirdSendEffect(12) == 20 && std::strcmp(sdkThirdSendName(12, 0x90000000), "probefx") == 0,
            "FX page names the wrong effect");
    // Its parameter vector holds the three controls and the level, read from the track's
    // words. The device's addresses are 32 bits; on the host the module's statics share
    // the binary's high half, so the fixture puts it back before reading them.
    host_words[5] = 11; host_words[6] = 12; host_words[41] = 13;
    {
        const Address high = reinterpret_cast<Address>(&host_words) & ~Address(0xffffffffu);
        const u32* vector = reinterpret_cast<const u32*>(high | sdkThirdSendVector(12));
        const u32* words = reinterpret_cast<const u32*>(high | vector[1]);
        require(vector[0] == 0 && vector[2] - vector[1] == 16 && vector[3] - vector[1] == 32 &&
                words[0] == 2000 && words[1] == 11 && words[2] == 12 && words[3] == 13,
                "FX page's parameter vector");
    }
    require(std::strcmp(hook.title(3), "Level") == 0 && hook.title(0) == nullptr && hook.title(2) == nullptr, "Titles");
    require(hook.own() == 0, "Own page without a record page");
    require(sdkThirdSendTurn(0, 1, 77) == 1 && host_edit_index == 5 && host_edit_event == 77, "Encoder 2 edit");
    require(sdkThirdSendTurn(0, 3, 78) == 1 && host_edit_index == 41, "Encoder 4 is Level");
    require(sdkThirdSendTurn(0, 4 + 2, 79) == 1 && host_edit_index == 6, "Second-row encoders map by position");
    require(hook.turn(0, 0, 80) == 1 && host_edit_index == 4, "The hook table's turn");
    // On another track or tab, stock's.
    host_selected = 11;
    require(sdkThirdSendPage() == -1 && sdkThirdSendTurn(0, 0, 1) == 0, "The page was taken on another track");
    host_selected = 12; host_tab = 1;
    require(sdkThirdSendPage() == -1 && hook.title(3) == nullptr, "The page was taken on another tab");
    host_tab = 0;
    // The extension shows the Input page, and M1 brings the effect back.
    ts::show(ts::kInputPage);
    require(ts::page() == ts::kInputPage && sdkThirdSendPage() == -1 && hook.title(3) == nullptr,
            "Input page not shown");
    const u32 edits = host_edits;
    require(sdkThirdSendTurn(0, 0, 1) == 0 && host_edits == edits, "Input page turn was taken");
    ts::show(ts::kEffectPage);
    require(ts::page() == ts::kEffectPage && sdkThirdSendPage() == 21, "Effect page not shown again");

    // M1 (key 6): while M1's page is up on send it is the extension's; arriving on M1 from
    // another page shows the effect. Other keys, and other tracks, change nothing. Stock goes on (0).
    ts::show(ts::kInputPage);
    before = host_gestures;
    require(sdkThirdSendKey(0, &m2) == 0 && gestured(before) == -1 && ts::page() == ts::kInputPage,
            "Another key changed the page");
    host_tab = 1;
    require(sdkThirdSendKey(0, &m1) == 0 && gestured(before) == -1 && ts::page() == ts::kEffectPage,
            "M1 from another page didn't show the effect");
    ts::show(ts::kInputPage);
    host_tab = 0;
    host_takes = false;
    require(sdkThirdSendKey(0, &m1) == 0 && gestured(before) == ts::kM1Again && ts::page() == ts::kInputPage,
            "M1 again wasn't the extension's, or changed the page itself");
    require(hook.key(0, &m1) == 0 && host_gestures == before + 2, "The hook table's key");
    host_selected = 11;
    before = host_gestures;
    require(sdkThirdSendKey(0, &m1) == 0 && gestured(before) == -1 && ts::page() == ts::kInputPage,
            "M1 on another track");
    host_selected = 12;
    host_words[0] = kMain;
    require(sdkThirdSendKey(0, &m1) == 0 && gestured(before) == -1, "M1 again off send reached the extension");
    host_words[0] = kSend;
    ts::show(ts::kEffectPage);

    // Aux 5's key: arriving from another track shows the effect without gesturing; pressing
    // it again is the extension's on send with M1's page up; another track's key, another
    // tab or main out leave it to stock.
    ts::show(ts::kInputPage);
    before = host_gestures;
    sdkThirdSendTrackKey(11, 0);
    require(gestured(before) == -1 && ts::page() == ts::kInputPage, "Another track's key changed the page");
    sdkThirdSendTrackKey(12, 0);
    require(gestured(before) == -1 && ts::page() == ts::kEffectPage, "Arriving on Aux 5 didn't show the effect");
    before = host_gestures;
    sdkThirdSendTrackKey(12, 1);
    require(gestured(before) == ts::kTrackKeyAgain, "Aux 5's key again wasn't the extension's");
    before = host_gestures;
    sdkThirdSendTrackKey(11, 1);
    host_tab = 1;
    sdkThirdSendTrackKey(12, 1);
    host_tab = 0;
    host_words[0] = kMain;
    sdkThirdSendTrackKey(12, 1);
    host_words[0] = kSend;
    require(gestured(before) == -1, "Aux 5's key again reached the extension off M1 or off send");

    // The keyboard plays through FX I and II always, and Aux 5 on send.
    require(sdkThirdSendPlaysThrough(14) && sdkThirdSendPlaysThrough(15) && sdkThirdSendPlaysThrough(12),
            "Doesn't play through on send");
    require(!sdkThirdSendPlaysThrough(3) && !sdkThirdSendPlaysThrough(11), "Plays through another track");
    host_words[0] = kMain;
    require(!sdkThirdSendPlaysThrough(12) && sdkThirdSendPlaysThrough(14), "Plays through Aux 5 on main out");
    host_words[0] = kSend;

    // Encoder 1's press: off send it is stock's flag untouched; on send the flag is inverted
    // here, which cancels stock's inversion, and on the Input page it is also the extension's.
    host_takes = false;
    const unsigned char flag = host_flag;
    before = host_gestures;
    require(sdkThirdSendEnabled() == static_cast<u32>(!flag) && gestured(before) == -1, "Encoder 1 on the FX page");
    ts::show(ts::kInputPage);
    require(sdkThirdSendEnabled() == static_cast<u32>(!flag) && gestured(before) == ts::kEncoder1Press,
            "Encoder 1 on the Input page wasn't passed");
    host_takes = true;
    require(sdkThirdSendEnabled() == static_cast<u32>(!flag) && host_last_gesture == ts::kEncoder1Press,
            "A taken press changed the flag");
    host_words[0] = kMain;
    before = host_gestures;
    require(sdkThirdSendEnabled() == flag && gestured(before) == -1, "Encoder 1 reached the extension off send");
    host_words[0] = kSend;
    ts::show(ts::kEffectPage);

    // The saved bypass is the extension's too: it shows on the Input page and leaves the flag.
    host_words[7] = full(20);
    require(!ts::bypassed() && sdkThirdSendShown() == 1, "Send reads off");
    ts::bypass(true);
    require(ts::bypassed() && host_words[7] == (full(20) | 0x100) && sdkThirdSendShown() == 0, "Bypass on");
    ts::bypass(false);
    require(!ts::bypassed() && host_words[7] == full(20) && sdkThirdSendShown() == 1, "Bypass off");
    // Choosing again keeps the bypass.
    host_words[7] = full(20) | 0x100;
    host_choice_count = 0;
    host_callbacks.confirm(host_callbacks.context, 1);
    require(host_words[7] == (full(5) | 0x100) && host_words[4] == 500, "Rechoosing lost the bypass");
    // The choice goes first without 0x200, so the audio side plays the new effect on its
    // defaults while its controls are stored, then with it.
    require(host_choice_count == 2 && host_choice_writes[0] == (tag(5) | 0x100) &&
            host_choice_writes[1] == (full(5) | 0x100), "Choice not stored before the controls");
    host_callbacks.confirm(host_callbacks.context, 2);
    // Bypassing with nothing chosen first chooses the first effect, with its defaults,
    // without leaving the Input page.
    ts::show(ts::kInputPage);
    host_words[7] = 0x12345678; host_words[4] = 1; host_words[36] = 5;
    ts::bypass(true);
    require(host_words[7] == (full(0) | 0x100) && host_words[4] == 100 && host_words[36] == 0 && ts::bypassed() &&
            ts::page() == ts::kInputPage,
            "Bypass without a choice");
    ts::bypass(false);
    require(host_words[7] == full(0) && !ts::bypassed() && ts::page() == ts::kInputPage,
            "Bypass off after the first effect");
    ts::show(ts::kEffectPage);
    host_words[7] = full(20);

    // A choice without 0x200, whose controls aren't stored: showing the page stores them
    // at their defaults, keeps the bypass and marks it full.
    host_words[7] = tag(20) | 0x100;
    host_words[4] = 7; host_words[37] = host_words[49] = 0; host_words[36] = 5;
    require(sdkThirdSendPage() == 21 && host_words[7] == (full(20) | 0x100) && host_words[4] == 2000 &&
            host_words[37] == 2003 && host_words[49] == 2004 && host_words[36] == 0, "Choice not completed");
    // A choice whose effect this build doesn't list is kept: M1 shows the Input page,
    // turns stay stock's (without touching the saved controls), and encoder 1's press
    // still toggles bypass on it.
    host_words[7] = full(21) | 0x100; host_words[4] = 7;
    const u32 missing_edits = host_edits;
    before = host_gestures;
    require(ts::page() == ts::kInputPage && sdkThirdSendPage() == -1 && hook.own() == 0 &&
            hook.title(3) == nullptr && host_words[7] == (full(21) | 0x100) && host_words[4] == 7,
            "A choice missing from the build was overwritten");
    require(sdkThirdSendTurn(0, 1, 77) == 0 && host_edits == missing_edits && host_words[4] == 7,
            "A turn on a missing effect's Input page was taken");
    require(sdkThirdSendEnabled() == static_cast<u32>(!flag) && gestured(before) == ts::kEncoder1Press,
            "Encoder 1 on a missing effect's Input page wasn't passed");
    require(ts::bypassed(), "A missing effect's bypass not read");
    ts::bypass(false);
    require(host_words[7] == full(21), "A missing effect's bypass not toggled");
    // Out-of-range tagged IDs are missing too; an untagged word falls back to the first effect.
    host_words[7] = tag(70);
    require(ts::page() == ts::kInputPage && sdkThirdSendPage() == -1 && sdkThirdSendEffect(12) == -7,
            "An out-of-range ID wasn't treated as missing");
    host_words[7] = 0x12345678;
    require(ts::page() == ts::kEffectPage && sdkThirdSendEffect(12) == 0 &&
            std::strcmp(sdkThirdSendName(12, 0x90000000), "delay") == 0,
            "An untagged word didn't fall back to the first effect");
    host_words[7] = full(20); host_words[4] = 2000;

    // An effect with its own page: M1 shows it, its turns go to the send page's
    // handler with the position, and the Input page is still the extension's to show.
    set_page(20, 90);
    require(sdkThirdSendPage() == 90 && hook.own() == 20 && hook.title(3) == nullptr, "Own page not shown");
    const u32 edits_before = host_edits;
    require(sdkThirdSendTurn(0, 4 + 3, 81) == 1 && host_turns == 1 && host_turn_index == 3 &&
            host_turn_event == 81 && host_edits == edits_before, "Own page turn not the send page's");
    ts::show(ts::kInputPage);
    require(sdkThirdSendPage() == -1 && hook.own() == 0, "The Input page didn't replace the own page");
    ts::show(ts::kEffectPage);
    host_words[7] = full(5);  // stock's effects have no page of their own
    require(sdkThirdSendPage() == 21 && hook.own() == 0, "A stock effect shows another page");
    set_page(20, 21);  // nor does a collection effect on stock's FX page
    host_words[7] = full(20);
    require(sdkThirdSendPage() == 21 && hook.own() == 0, "FX page record read as an own page");
    set_page(20, 0);

    // The FX page's badge reads III, centred, also without the extension's controls, and
    // stock's "II" comes back off the page.
    require(std::strcmp(sdkThirdSendName(12, 0x90000000), "probefx") == 0, "Badge: effect name");
    require(host_page[0x15c] == 1, "Badge group not made visible");
    require(std::strcmp(host_text[1], "III") == 0 && node_x(1) == 221952 - 3686 && node_x(2) == 192973 - 3686,
            "Badge text or position");
    host_has_controls = false;
    sdkThirdSendName(12, 0x90000000);
    require(std::strcmp(host_text[1], "III") == 0, "Badge without controls");
    host_has_controls = true;
    require(std::strcmp(sdkThirdSendName(11, 0x90000000), "stock") == 0 && std::strcmp(host_text[1], "II") == 0 &&
            node_x(1) == 221952 && node_x(2) == 192973, "FX II's badge not restored off the page");

    // Turning Input off send keeps the Input page up, so arriving on send doesn't take it away,
    // and picking an effect from the list then switches straight to the FX page.
    host_words[0] = kMain;
    ts::show(ts::kEffectPage);
    require(sdkThirdSendTurn(0, 0, 1) == 0 && ts::page() == ts::kInputPage,
            "Turning Input didn't keep the Input page");
    host_words[0] = kSend;
    require(sdkThirdSendPage() == -1, "Arriving on send took the Input page away");
    require(ts::openList() && ts::page() == ts::kInputPage && sdkThirdSendPage() == -1,
            "Opening the list took the Input page away");
    host_callbacks.confirm(host_callbacks.context, 2);
    require(ts::page() == ts::kEffectPage && sdkThirdSendPage() == 21,
            "Picking an effect after arriving on send didn't switch to the FX page");

    // A missing effect (21) or out-of-range ID leaves the FX page hooks to stock.
    host_words[7] = tag(21);
    require(sdkThirdSendEffect(12) == -7 && std::strcmp(sdkThirdSendName(12, 0x90000000), "stock") == 0,
            "A missing effect took the FX page hooks");
    host_words[7] = tag(70);
    require(sdkThirdSendEffect(12) == -7, "An out-of-range ID took the FX page hooks");
    require(ts::choose(2), "choose(2) before the audio checks");  // the words hold its defaults again
    host_words[7] = tag(20);

    // Audio: off send, the buffer is stock's and nothing runs.
    publish();
    for (u32 i = 0; i < 128; ++i) host_buffer[i] = 9;
    fill_bus(1 << 20);
    block(3);
    require(processed == 0 && host_buffer[0] == 9, "The third send ran on another input");
    host_audio[0] = kMain;
    block(4);
    require(processed == 0 && host_buffer[0] == 9, "The third send ran on main out");

    // On send the effect is built once, as FX II's slot with the allocator moved
    // above FX II's memory and put back, and runs at the FX buses' level.
    publish();
    host_flag = 0;
    block();
    require(built_count[20] == 1 && host_init_slot == 12,
            "Collection effect not built as Aux 5's");
    require(host_scratch_in_init == 0x84a00000 + 524288 && host_scratch == 0x84a00000,
            "Scratch not borrowed and restored");
    require(host_flag == 1, "Input flag doesn't follow the send");
    require(processed == 1 && last_effect == 20 && last_left0 == (1 << 9), "Effect didn't get the FX bus level");
    require(last_parameters[0] == 2000 && last_parameters[2] == 2002 && last_parameters[3] == 2003 &&
            last_parameters[4] == 2004, "Parameters: the eight control words");
    // While a choice is being stored (no 0x200), the effect's defaults, not the words.
    host_audio[4] = 1; host_audio[37] = 1; host_audio[7] = tag(20);
    block();
    require(last_parameters[0] == 2000 && last_parameters[3] == 2003, "A choice being stored read the words");
    host_audio[4] = 2000;
    host_audio[37] = 2003; host_audio[7] = full(20);
    block();
    require(last_parameters[3] == 2003 && last_parameters[4] == 2004, "Stored controls not read");
    require(host_buffer[0] == (1 << 21) && host_buffer[127] == (1 << 21), "Return not back at the aux level");
    block();
    require(built_count[20] == 1 && processed == 4, "Effect rebuilt without a change");

    // A stock effect is given FX II's slot, not Aux 5's.
    host_audio[7] = full(5);
    block();
    require(built_count[5] == 1 && host_init_slot == 15 && last_effect == 5, "Stock effect not built in FX II's slot");
    host_audio[7] = full(20);
    block();
    require(built_count[20] == 2 && host_init_slot == 12, "Switching back didn't rebuild the collection effect");

    // The return saturates instead of wrapping.
    fill_bus(0x60000000);
    block();
    require(host_buffer[0] == 0x7fffffff, "Positive return wrapped");
    fill_bus(-0x60000000);
    block();
    require(host_buffer[0] == static_cast<i32>(0x80000000u), "Negative return wrapped");

    // Bypass: nothing runs, the flag shows off.
    host_audio[7] = tag(20) | 0x100;
    const u32 ran = processed;
    block();
    require(processed == ran && host_flag == 0, "Bypass ran the effect");
    host_audio[7] = tag(20);

    // An untagged word runs the first effect with its defaults, not the stored words.
    host_audio[7] = 0x12345678;
    fill_bus(1 << 20);
    block();
    require(built_count[0] == 1 && last_effect == 0 && last_parameters[0] == 100, "Untagged word misread");
    // The audio side can't ask ready(), so an effect the GUI wouldn't list still
    // runs if its record has a factory; one without leaves the return silent.
    host_audio[7] = tag(21);
    for (u32 i = 0; i < 128; ++i) host_buffer[i] = 9;
    const u32 runs = processed;
    block();
    require(processed == runs && host_buffer[0] == 0, "A missing factory wasn't silenced");

    // A choice whose effect this build lacks leaves the return silent.
    host_audio[7] = full(40);
    for (u32 i = 0; i < 128; ++i) host_buffer[i] = 9;
    block();
    require(processed == runs && host_buffer[0] == 0 && host_buffer[127] == 0, "A missing effect wasn't silenced");

    // Silence gate: after kTail silent blocks in and out, the effect stops, and
    // signal starts it again.
    host_audio[7] = tag(20);
    fill_bus(0);
    for (u32 i = 0; i < 4096 + 2; ++i) block();
    const u32 gated = processed;
    block();
    require(processed == gated && host_buffer[0] == 0, "Silence gate didn't stop the effect");
    fill_bus(1 << 20);
    block();
    require(processed == gated + 1, "Signal didn't restart the effect");

    // Engine reset (Stop x2): the active block finishes (so 8d50f23c fades it to zero),
    // then the next block rebuilds and re-initializes the effect.
    host_audio[0] = kSend; host_audio[7] = full(20);
    fill_bus(1 << 20);
    block();
    const u32 before_reset = built_count[20], ran_before_reset = processed;
    host_reset = 1;
    block();
    require(processed == ran_before_reset + 1 && built_count[20] == before_reset,
            "Engine reset didn't let the active block finish");
    host_reset = 0;
    fill_bus(0);
    block();
    require(built_count[20] == before_reset + 1 && host_init_slot == 12 &&
            host_scratch_in_init == 0x84a00000 + 524288 && host_scratch == 0x84a00000,
            "Engine reset didn't rebuild and re-initialize the effect on the next block");
    // Reset while bypassed clears the built effect so un-bypassing starts fresh.
    host_audio[7] = full(20) | 0x100;
    host_reset = 1;
    block();
    host_reset = 0;
    host_audio[7] = full(20);
    block();
    require(built_count[20] == before_reset + 2, "Engine reset while bypassed didn't clear the effect");

    // Leaving send restores encoder 1's flag as it was before.
    host_audio[0] = kMain;
    block();
    require(host_flag == 0, "Input flag not restored on leaving send");
    // Or as the GUI last published it during send: here on, while bypass held it off.
    host_audio[0] = kSend; host_audio[7] = full(20) | 0x100;
    block();
    require(host_flag == 0, "Bypass didn't hold the flag off");
    host_flag = 1;  // the GUI publishes its flag
    block();
    require(host_flag == 0, "The flag left the bypass during send");
    host_audio[0] = kMain;
    block();
    require(host_flag == 1, "Leaving send lost the flag the GUI published");
    return 0;
}
