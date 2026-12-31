// Exercise the actual instrument turn handler with mapped 1.2.1 calls.
#include <MultiLfoControl.cpp>
#include "multi_lfo_switch.hpp"

namespace {
u32 page = 3, top = 0x8400dff8, shift = 1, passed, forwarded, copy_messages;
unsigned char selected;
u32 current[16], aux_page = 0x1f;
u32 active_page(void*) { return aux_page; }
char popup;
u32 loading, cleared, screen, project = 1, generation, ownsM4;
u32 entrySlot;
void openInstrument(u32 tab) { entrySlot = multi_lfo::visible[selected]; page = tab; }
void openAux(const u32*, u32 tab) { openInstrument(tab); }
extensions::LfoBank last;
u32 calls;
bool wasVisible;
extensions::LfoEdit request;
extensions::LfoInput lastInput;
extensions::LfoEdit control(const extensions::LfoBank& bank, const extensions::LfoInput& input) {
    last = bank;
    wasVisible = bank.visible;
    lastInput = input;
    ++calls;
    return request;
}
u32 frames, draws, lastWord, lastTrack, stamp;
bool gesture;
u32 frame(const extensions::LfoBank& bank, const extensions::LfoInput* input, u32 (*micros)()) {
    ++frames;
    last = bank;
    gesture = input;
    stamp = micros();
    return 0xfabc1234u;
}
void draw(u32 track, u32 word, const extensions::LfoCanvas&) {
    ++draws;
    lastWord = word;
    lastTrack = track;
}
u32 newProject(u32 a, u32 b, u32 c) { return a+b+c; }
u32 randomProject(u32 a, u32 b, u32 c) { return a+b+c+1; }
u32 shifted() { return shift; }
u32 now;
void clockMicros(u32* value) { value[0] = now; value[1] = 0; }
const u32* controller_top() { return &top; }
void notify(const char* message, u32, u32, u32) { popup = message[4]; }
}

Address opxy::platform::host_stock_address(Address id) {
    switch (id) {
    case kScreen: return reinterpret_cast<Address>(&screen);
    case 0x840a0524: return reinterpret_cast<Address>(&project);
    case 0x840a0538: return reinterpret_cast<Address>(&generation);
    case 0x8c0b19c4: return reinterpret_cast<Address>(&openInstrument);
    case 0x8c08f74c: return reinterpret_cast<Address>(&openAux);
    case 0x840a0528: return reinterpret_cast<Address>(&loading);
    case 0x8d588114: return reinterpret_cast<Address>(&newProject);
    case 0x8d588988: return reinterpret_cast<Address>(&randomProject);
    case kSelectedTrack: return reinterpret_cast<Address>(&selected);
    case 0x8c08f53c: return reinterpret_cast<Address>(&active_page);
    case 0x0801eae4:
    case 0x080238bc: return reinterpret_cast<Address>(&page);
    case 0x8c0944b0: return reinterpret_cast<Address>(&controller_top);
    case 0x8d51f184: return reinterpret_cast<Address>(&shifted);
    case 0x8d5be3a0: return reinterpret_cast<Address>(&clockMicros);
    case 0x8d549168: return reinterpret_cast<Address>(&notify);
    default: return 0;
    }
}

void opxy::platform::multi_lfo::prepareCaption(const extensions::LfoPage&) {}
opxy::platform::ExtensionParts sdk_extension_parts = {};
u32 sdkAuxOwnsM4(u32) { return ownsM4; }
namespace opxy { namespace platform { namespace multi_lfo {
unsigned char visible[tracks], assignedZero[tracks];
PatternView view;
bool synchronize() { return true; }
bool pristine(const Settings& s) { return !s.on && !s.type && !s.words[0]; }
Settings controls[tracks][4];
u32 stockReads;
void readStock(u32 t, Settings& s) { ++stockReads; s = controls[t][visible[t]]; }
void loadStock(u32 t, const Settings& s) { controls[t][visible[t]] = s; }
u32 holder(u32 t, u32 c) { return c < visible[t] ? c : c + 1; }
const Settings& get(u32 t, u32 c) { return controls[t][holder(t,c)]; }
bool set(u32 t, u32 c, const Settings& s) { controls[t][holder(t,c)] = s; return true; }
} } }
void sdkPageStockAuxTurn(void*, u32, const i32*) { ++passed; }
void sdkPageStockTurn(void*, u32, const i32*) { ++passed; }
int kitAbsent() { return 0; }
void masterMessage(u32, u32, i32) { __builtin_trap(); }
void identityMessage(u32, u32 id, i32) { forwarded = id; }
bool multi_lfo::receive(u32 id, i32) {
    if (id < message_begin || id > swap_commit) return false;
    ++copy_messages;
    return true;
}
void multi_lfo::clear() { ++cleared; }
u32 multi_lfo::shown(u32 track) { return current[track]; }
bool multi_lfo::show(u32 track, u32 lfo) {
    current[track] = visible[track] = lfo;
    return true;
}

#define CHECK(condition) do { if (!(condition)) return __LINE__; } while (false)
int main() {
    i32 event[] = {0, 1};
    // Off, a turn is stock's.
    multi_lfo::testOn = false;
    sdkPageTurn(&top, 0, event);
    CHECK(passed == 1 && !current[0] && !multi_lfo::testTurns);
    // While another task has the state, it is nobody's.
    multi_lfo::testOn = multi_lfo::testTaken = true;
    sdkPageTurn(&top, 0, event);
    CHECK(passed == 1 && !current[0]);
    multi_lfo::testTaken = false;
    passed = 0;
    for (selected = 0; selected < 8; ++selected) {
        event[1] = 1;
        sdkPageTurn(&top, 0, event);
        CHECK(current[selected] == 1 && popup == '2');
        event[1] = -1;
        sdkPageTurn(&top, 4, event);
        sdkPageTurn(&top, 0, event);
        CHECK(current[selected] == 3 && popup == '4');
    }
    CHECK(!passed);
    sdkPageTurn(&top, 0, event); // Aux
    top = 0x0803fb6c;
    for (selected = 8; selected < 16; ++selected) {
        event[1] = 1;
        sdkPageAuxTurn(&top, 4, event);
        CHECK(current[selected] == 1 && popup == '2');
        event[1] = -1;
        sdkPageAuxTurn(&top, 0, event);
        CHECK(!current[selected] && popup == '1');
    }
    sdkPageAuxTurn(&top, 0, event); // invalid track
    selected = 11;
    aux_page = 0x40; // replacement owns M4
    sdkPageAuxTurn(&top, 0, event);
    aux_page = 0x1f;
    page = 0;
    sdkPageAuxTurn(&top, 0, event);
    page = 3;
    CHECK(current[11] == 0 && passed == 4);
    top = 0x8400dff8;
    selected = 0;
    sdkPageTurn(&top, 1, event);
    shift = 0;
    sdkPageTurn(&top, 0, event);
    shift = 1;
    page = 2;
    sdkPageTurn(&top, 0, event);
    page = 3;
    top = 0;
    sdkPageTurn(&top, 0, event);
    CHECK(passed == 8 && current[0] == 3);
    sdkLfoReceive(0, 160, 3);
    sdkLfoReceive(0, multi_lfo::message_begin, 0);
    CHECK(forwarded == 160 && copy_messages == 1);
    loading = 1;
    CHECK(sdkLfoNew(1,2,3) == 6 && sdkLfoRandom(1,2,3) == 7 && !cleared);
    loading = 0;
    CHECK(sdkLfoNew(1,2,3) == 6 && sdkLfoRandom(1,2,3) == 7 && cleared == 2);
    namespace ml = multi_lfo;
    using A = extensions::LfoAction;
    const extensions::LfoPage editor{control, frame, draw};
    const u32 down[] = {9, 1}, up[] = {9, 0}, click[] = {12, 1}, release[] = {12, 0};
    CHECK(!ml::pageKey(down, true) && !ml::drawPage(0, {}));
    sdk_extension_parts.lfoPage = &editor;
    top = 0x8400dff8;
    page = 0;
    ml::view.count[0] = 1;
    ml::visible[0] = 0;
    ml::controls[0][0] = {1, 3, {123}};
    request = {A::Menu};
    CHECK(!ml::pageKey(down, false) && !ml::pageKey(click, true));
    CHECK(ml::pageKey(down, true) && page == 3 && !wasVisible && lastInput.shift);
    CHECK(ml::pageKey(down, true) && calls == 1);
    CHECK(ml::pageKey(up, false) && !ml::pageKey(up, true));
    CHECK(ml::drawPage(0, {}) && last.menu && last.assigned == 1 && last.enabled == 1);
    CHECK(last.shift && gesture && last.visible && last.track == 0 && !last.pattern);
    CHECK(draws == 1 && !lastTrack && lastWord == 0xabc1234);
    CHECK(ml::drawPage(1, {}) && draws == 1);
    now = 77;
    shift = 0;
    ml::pageTick();
    CHECK(ml::drawPage(0, {}) && last.menu && !last.shift);
    shift = 1;
    ml::pageTick();
    CHECK(ml::drawPage(0, {}) && last.menu && last.shift);
    CHECK(!gesture && stamp == now && !last.retained);
    {
        const ml::Turn held(ml::Turn::Never);
        CHECK(held);
        const u32 reads = ml::stockReads;
        ml::pageTick();
        CHECK(last.visible && !last.track && !gesture && last.retained == lastWord);
        CHECK(ml::stockReads == reads);
        selected = 1;
        ml::pageTick();
        CHECK(!last.visible && last.track == 1 && !ml::page::published);
        selected = 0;
    }
    request = {A::Choose, 2, 6, true, {0,22937,16384,16384,32767}};
    ml::stockReads = 0;
    sdkPageTurn(&top, 6, event);
    CHECK(ml::stockReads == 1);
    CHECK(lastInput.position == 2 && lastInput.steps == -1 && passed == 8);
    CHECK(ml::controls[0][2].type == 6 && ml::controls[0][2].words[1] == (22937 << 16));
    CHECK(ml::drawPage(0, {}) && last.type[2] == 6 && last.enabled == 5 && last.assigned == 5);
    request = {A::Toggle, 2};
    CHECK(ml::pageKey(click, true) && ml::pageKey(release, true) && !ml::controls[0][2].on);
    CHECK(ml::drawPage(0, {}) && last.enabled == 1 && last.assigned == 5 && last.type[2] == 6);
    shift = 0;
    // Power and defaults are chosen by the extension, validated by the host.
    request = {A::Choose, 2, 3, false, {22, 18, 42}};
    sdkPageTurn(&top, 2, event);
    CHECK(!ml::controls[0][2].on && ml::controls[0][2].words[2] == (42 << 16));
    request = {A::Choose, 2, 1, true, {32768}};
    sdkPageTurn(&top, 2, event);
    CHECK(ml::controls[0][2].type == 3 && !ml::controls[0][2].on);
    request = {A::Choose, 2, 6, false, {0,22937,16384,16384,32767}};
    sdkPageTurn(&top, 2, event);
    CHECK(last.enabled == 1 && last.assigned == 5 && last.type[2] == 6);
    shift = 1;
    request = {A::Toggle, 2};
    CHECK(ml::pageKey(click, true) && ml::pageKey(release, true) && ml::controls[0][2].on);
    CHECK(ml::controls[0][2].words[1] == (22937 << 16));
    request = {A::Choose, 2, 5}; // invalid stock type
    sdkPageTurn(&top, 2, event);
    CHECK(ml::controls[0][2].type == 6);
    CHECK(ml::drawPage(0, {}) && last.type[2] == 6 && last.enabled == 5 && last.assigned == 5);
    shift = 0;
    request = {A::Show, 2};
    CHECK(ml::pageKey(click, true) && ml::visible[0] == 2);
    CHECK(ml::drawPage(0, {}) && !last.menu && last.selected == 2 && last.enabled == 5);
    CHECK(ml::pageKey(release, true) && !ml::pageKey(click, true));
    // Only a successful request publishes a gesture. Refused changes cannot arm a new frame.
    const u32 before = frames;
    request = {A::Show, 3};
    CHECK(ml::pageKey(down, true) && ml::pageKey(up, true) && frames == before);
    request = {A::Show, 0};
    CHECK(ml::pageKey(down, true) && ml::pageKey(down, true) && frames == before + 1);
    CHECK(ml::pageKey(up, true) && gesture && last.selected == 0);
    request = {A::Show, 2};
    CHECK(ml::pageKey(down, true) && ml::pageKey(up, true) && last.selected == 2);
    const u32 first[] = {10, 1}, firstUp[] = {10, 0};
    CHECK(!ml::pageKey(first, true));
    shift = 1;
    request = {A::Toggle, 2};
    CHECK(!ml::pageKey(first, false) && !ml::pageKey(click, true));
    page = 2;
    CHECK(!ml::pageKey(first, true));
    page = 3;
    CHECK(ml::pageKey(first, true) && ml::pageKey(first, true));
    CHECK(lastInput.shift && !lastInput.position && !lastInput.steps);
    CHECK(ml::drawPage(0, {}) && !last.menu && last.selected == 2 && last.enabled == 1 && last.assigned == 5);
    CHECK(ml::controls[0][2].type == 6 && ml::controls[0][2].words[1] == (22937 << 16));
    shift = 0;
    CHECK(ml::pageKey(firstUp, false) && !ml::pageKey(firstUp, true));
    shift = 1;
    request = {A::Toggle, 0};
    CHECK(!ml::pageKey(first, true) && ml::controls[0][0].on);
    request = {A::Clear, 2};
    CHECK(!ml::pageKey(first, true) && ml::controls[0][2].type == 6);
    request = {A::Toggle, 2};
    CHECK(ml::pageKey(first, true) && ml::pageKey(firstUp, true));
    CHECK(ml::drawPage(0, {}) && !last.menu && last.selected == 2 && last.enabled == 5);
    sdkPageTurn(&top, 0, event);
    CHECK(passed == 8 && ml::visible[0] == 2 && !ml::controls[0][2].on);
    request = {A::Stay};
    sdkPageTurn(&top, 4, event);
    CHECK(passed == 8 && !ml::controls[0][2].on);
    request = {A::Toggle, 2};
    const i32 clockwise[] = {0, 3};
    sdkPageTurn(&top, 4, clockwise);
    CHECK(passed == 8 && ml::controls[0][2].on && lastInput.steps == 3);
    sdkPageTurn(&top, 5, event);
    shift = 0;
    sdkPageTurn(&top, 0, event);
    CHECK(passed == 10 && ml::controls[0][2].on);
    shift = 1;
    request = {A::Menu};
    CHECK(ml::pageKey(down, true) && ml::pageKey(up, true));
    request = {A::Clear, 2};
    CHECK(ml::drawPage(0, {}) && last.menu);
    ml::stockReads = 0;
    sdkPageTurn(&top, 2, event);
    CHECK(ml::stockReads == 1);
    CHECK(ml::drawPage(0, {}) && last.assigned == 1 && last.enabled == 1);
    shift = 1;
    ++generation;
    ml::pageTick();
    CHECK(ml::drawPage(0, {}) && !last.menu);
    screen = 1;
    selected = 11;
    top = 0x0803fb6c;
    page = 1;
    ml::view.count[11] = 1;
    request = {A::Menu};
    ownsM4 = 1;
    CHECK(!ml::pageKey(down, true) && page == 1);
    ownsM4 = 0;
    CHECK(ml::pageKey(down, true) && ml::pageKey(up, true) && page == 3);
    request = {A::Choose, 3, 1};
    sdkPageAuxTurn(&top, 3, event);
    CHECK(!ml::controls[11][3].on);
    request = {A::Choose, 3, 0};
    sdkPageAuxTurn(&top, 3, event);
    CHECK(ml::drawPage(11, {}) && last.aux && last.menu && last.enabled == 8);
    request = {A::Toggle, 3};
    sdkPageAuxTurn(&top, 7, event);
    CHECK(ml::drawPage(11, {}) && !last.enabled && last.assigned == 8 && last.shift);
    // A bypassed slot can become all zero while its stock editor stays open.
    ml::assignedZero[11] = 0; // An older project has no explicit mask.
    ml::controls[11][3].words[0] = 123;
    request = {A::Show, 3};
    CHECK(ml::pageKey(click, true) && ml::pageKey(release, true));
    ml::controls[11][3].words[0] = 0;
    ml::pageTick();
    CHECK(ml::drawPage(11, {}) && !last.enabled && last.assigned == 8 && !last.menu);
    request = {A::Toggle, 3};
    ownsM4 = 1;
    CHECK(!ml::pageKey(first, true));
    sdkPageAuxTurn(&top, 4, clockwise);
    CHECK(passed == 11 && !ml::controls[11][3].on);
    ownsM4 = 0;
    sdkPageAuxTurn(&top, 4, clockwise);
    CHECK(passed == 11 && ml::controls[11][3].on);
    sdkPageAuxTurn(&top, 0, event);
    CHECK(passed == 11 && !ml::controls[11][3].on);
    CHECK(ml::pageKey(first, true) && ml::pageKey(firstUp, true));
    CHECK(ml::drawPage(11, {}) && last.enabled == 8 && last.selected == 3 && !last.menu);
    CHECK(ml::pageKey(first, true) && ml::pageKey(firstUp, true));
    CHECK(ml::drawPage(11, {}) && last.assigned == 8 && !last.enabled && !last.menu);
    request = {A::Menu};
    CHECK(ml::pageKey(down, true) && ml::pageKey(up, true));
    request = {A::Clear, 3};
    sdkPageAuxTurn(&top, 7, event);
    CHECK(ml::drawPage(11, {}) && !last.enabled && !last.assigned);
    CHECK(last.track == 11 && last.aux && lastTrack == 11);
    screen = 5;
    ml::pageTick();
    CHECK(!last.visible && !gesture);
    const u32 previous = draws;
    CHECK(ml::drawPage(11, {}) && draws == previous);
    CHECK(!ml::pageKey(click, true));
    screen = 1;
    ml::pageTick();
    CHECK(ml::drawPage(11, {}) && !last.menu);
    request = {A::Toggle, 3};
    CHECK(!ml::pageKey(first, true) && !ml::controls[11][3].on);
    // Only on empty entry may the extension choose a front before initialization.
    constexpr u32 entryTracks[] = {0, 11};
    for (u32 t : entryTracks) {
        selected = t;
        screen = t >= 8;
        top = screen ? 0x0803fb6c : 0x8400dff8;
        for (u32 i = 0; i < 4; ++i) ml::controls[t][i] = {};
        for (u32 pool = 0; pool < 16; ++pool) {
            page = 2;
            ml::visible[t] = 3;
            ml::assignedZero[t] = pool;
            ml::pageTick();
            request = {A::Menu, 1};
            entrySlot = 99;
            CHECK(ml::pageKey(down, true) && ml::pageKey(up, true));
            CHECK(entrySlot == (pool ? 3u : 1u));
            CHECK(ml::drawPage(t, {}) && last.menu && last.selected == entrySlot);
            CHECK(last.assigned == pool && !last.enabled);
        }
        // On M4 already, opening the menu neither swaps nor initializes a slot.
        ml::assignedZero[t] = 0;
        request = {A::Close};
        CHECK(ml::pageKey(down, true) && ml::pageKey(up, true));
        request = {A::Menu, 1};
        entrySlot = 99;
        CHECK(ml::pageKey(down, true) && ml::pageKey(up, true));
        CHECK(ml::drawPage(t, {}) && last.menu && last.selected == 3 && entrySlot == 99);
    }
    return 0;
}
