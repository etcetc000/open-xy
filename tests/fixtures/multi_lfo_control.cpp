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
extensions::LfoEdit request;
extensions::LfoInput lastInput;
extensions::LfoEdit control(const extensions::LfoBank& bank, const extensions::LfoInput& input) {
    last = bank;
    lastInput = input;
    ++calls;
    return request;
}
u32 captionCalls, flashes;
void draw(const extensions::LfoBank& bank, const extensions::LfoCanvas& canvas) {
    last = bank;
    extensions::lfoParameterCaption(bank, canvas, 437, 45, "lfo");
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

void opxy::platform::multi_lfo::prepareCaption() {}
void opxy::platform::multi_lfo::captionActivity(u32 t, bool press) {
    if (press && t < tracks) {
        if (t != selected) __builtin_trap();
        ++flashes;
    }
}
void opxy::platform::multi_lfo::drawCaption(u32 x, u32 baseline, const char* s) {
    if (x != 437 || baseline != 45 || s[0] != 'l' || s[1] != 'f' || s[2] != 'o' || s[3]) __builtin_trap();
    ++captionCalls;
}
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
    const extensions::LfoPage editor{control, draw};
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
    CHECK(ml::pageKey(down, true) && page == 3 && !last.visible && lastInput.shift);
    CHECK(ml::pageKey(down, true) && calls == 1);
    CHECK(ml::pageKey(up, false) && !ml::pageKey(up, true));
    CHECK(ml::drawPage(0, {}) && last.menu && last.assigned == 1 && last.enabled == 1);
    CHECK(last.shift);
    shift = 0;
    ml::pageTick();
    CHECK(ml::drawPage(0, {}) && last.menu && !last.shift);
    shift = 1;
    ml::pageTick();
    CHECK(ml::drawPage(0, {}) && last.menu && last.shift);
    request = {A::Choose, 2, 6};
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
    request = {A::Choose, 2, 3};
    now = ~0u - 100000;
    ml::stockReads = 0;
    sdkPageTurn(&top, 2, event);
    CHECK(ml::stockReads == 1);
    CHECK(ml::drawPage(0, {}) && last.type[2] == 3 && last.enabled == 1 && last.feedback == 4);
    now += 350000;
    ml::pageTick();
    CHECK(ml::drawPage(0, {}) && lfoFeedbackLevel(last, 2) == 50);
    request = {A::Choose, 2, 6};
    sdkPageTurn(&top, 2, event);
    request = {A::Stay};
    const u32 empty[] = {13, 1}, released[] = {13, 0};
    CHECK(ml::pageKey(empty, true) && ml::pageKey(released, true));
    // An empty click flashes only its own outline, even during another slot's reveal.
    CHECK(ml::drawPage(0, {}) && last.feedback == 12 && last.assigned == 5 && last.enabled == 1);
    CHECK(lfoFeedbackLevel(last, 2) == 100 && lfoFeedbackLevel(last, 3) == 100);
    now += 200000;
    ml::pageTick();
    CHECK(ml::drawPage(0, {}) && last.feedback == 12 && last.type[2] == 6);
    now += 239999;
    ml::pageTick();
    CHECK(ml::drawPage(0, {}) && lfoFeedbackLevel(last, 2) == 33 && lfoFeedbackLevel(last, 3) == 100);
    ++now;
    ml::pageTick();
    CHECK(ml::drawPage(0, {}) && (last.feedback & 15) == 4 && !lfoFeedbackLevel(last, 3));
    now += 59999;
    ml::pageTick();
    CHECK(ml::drawPage(0, {}) && lfoFeedbackLevel(last, 2) == 17 && last.type[2] == 6);
    ++now;
    ml::pageTick();
    CHECK(ml::drawPage(0, {}) && !last.feedback);
    sdkPageTurn(&top, 2, event);
    CHECK(ml::drawPage(0, {}) && last.feedback == 4);
    now += 300000;
    ml::pageTick();
    CHECK(ml::drawPage(0, {}) && lfoFeedbackLevel(last, 2) == 67);
    shift = 1;
    ml::pageTick();
    CHECK(ml::drawPage(0, {}) && !last.feedback);
    CHECK(ml::pageKey(empty, true) && ml::pageKey(released, true));
    CHECK(ml::drawPage(0, {}) && last.feedback == 8 && last.shift);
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
    CHECK(ml::drawPage(0, {}) && !last.menu && last.selected == 2 && last.enabled == 5 && !last.feedback);
    const extensions::LfoCanvas surface{nullptr, [](void*,u32,u32,u32,u32,u8) {}};
    CHECK(!captionCalls && ml::drawPage(0, surface) && captionCalls == 1);
    CHECK(ml::pageKey(release, true) && !ml::pageKey(click, true));
    CHECK(!flashes);
    // Entry stays gray whether stock opens M4 or the extension selects a slot.
    page = 2;
    request = {A::Stock};
    CHECK(!ml::pageKey(down, true) && !flashes);
    CHECK(!ml::pageKey(up, true));
    request = {A::Show, 0};
    CHECK(ml::pageKey(down, true) && ml::pageKey(up, true) && page == 3 && !flashes);
    CHECK(ml::pageKey(down, true) && ml::pageKey(up, true) && !flashes); // Same slot
    request = {A::Show, 3};
    CHECK(ml::pageKey(down, true) && ml::pageKey(up, true) && !flashes); // Empty
    shift = 1;
    request = {A::Menu};
    CHECK(ml::pageKey(down, true) && ml::pageKey(up, true) && !flashes);
    shift = 0;
    request = {A::Show, 2};
    CHECK(ml::pageKey(down, true) && ml::pageKey(up, true) && !flashes); // Menu exit
    // Only a successful cycle in the open editor starts or restarts the highlight.
    request = {A::Show, 0};
    CHECK(ml::pageKey(down, true) && ml::pageKey(down, true) && flashes == 1);
    CHECK(ml::pageKey(up, true) && flashes == 1);
    request = {A::Show, 2};
    CHECK(ml::pageKey(down, true) && ml::pageKey(up, true) && flashes == 2);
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
    CHECK(passed == 10 && ml::controls[0][2].on && flashes == 2);
    shift = 1;
    request = {A::Menu};
    CHECK(ml::pageKey(down, true) && ml::pageKey(up, true));
    request = {A::Clear, 2};
    CHECK(ml::drawPage(0, {}) && last.menu && !last.feedback);
    ml::stockReads = 0;
    sdkPageTurn(&top, 2, event);
    CHECK(ml::stockReads == 1);
    CHECK(ml::drawPage(0, {}) && last.assigned == 1 && last.enabled == 1 && !last.feedback);
    // The dash is a normal list boundary. Browsing cannot arm a warning for a later Shift.
    request = {A::Stay};
    shift = 0;
    for (int i = 0; i < 4; ++i) {
        sdkPageTurn(&top, 2, event);
        CHECK(ml::drawPage(0, {}) && !last.feedback && last.assigned == 1 && last.enabled == 1);
    }
    // A click warns, a turn against the stop cannot extend that warning.
    CHECK(ml::pageKey(click, true) && ml::pageKey(release, true));
    CHECK(ml::drawPage(0, {}) && last.menu && !last.shift && last.feedback == 4);
    now += 300000;
    sdkPageTurn(&top, 2, event);
    now += 140000;
    ml::pageTick();
    CHECK(ml::drawPage(0, {}) && !last.feedback && last.assigned == 1 && last.enabled == 1);
    CHECK(ml::pageKey(click, true) && ml::pageKey(release, true));
    CHECK(ml::drawPage(0, {}) && last.feedback == 4);
    shift = 1;
    ml::pageTick();
    CHECK(ml::drawPage(0, {}) && last.shift && !last.feedback);
    sdkPageTurn(&top, 6, event);
    CHECK(ml::drawPage(0, {}) && last.feedback == 4);
    now += 300000;
    const i32 right[] = {0, 1};
    sdkPageTurn(&top, 6, right);
    now += 439999;
    ml::pageTick();
    CHECK(ml::drawPage(0, {}) && last.feedback == 4 && last.assigned == 1 && last.enabled == 1);
    ++now;
    ml::pageTick();
    CHECK(ml::drawPage(0, {}) && !last.feedback);
    sdkPageTurn(&top, 6, event);
    CHECK(ml::drawPage(0, {}) && last.feedback == 4);
    // Two Shift warnings time out independently. Releasing Shift cancels both.
    now += 100000;
    CHECK(ml::pageKey(empty, true) && ml::pageKey(released, true));
    CHECK(ml::drawPage(0, {}) && last.feedback == 12);
    now += 340000;
    ml::pageTick();
    CHECK(ml::drawPage(0, {}) && last.feedback == 8);
    sdkPageTurn(&top, 6, event);
    CHECK(ml::drawPage(0, {}) && last.feedback == 12);
    shift = 0;
    ml::pageTick();
    CHECK(ml::drawPage(0, {}) && !last.feedback);
    shift = 1;
    ml::pageTick();
    CHECK(ml::drawPage(0, {}) && !last.feedback);
    sdkPageTurn(&top, 6, right);
    CHECK(ml::drawPage(0, {}) && last.feedback == 4);
    shift = 0;
    request = {A::Choose, 2, 0};
    sdkPageTurn(&top, 2, right);
    CHECK(ml::drawPage(0, {}) && !last.feedback && last.assigned == 5 && last.enabled == 5);
    request = {A::Clear, 2};
    sdkPageTurn(&top, 2, event);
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
    screen = 5;
    ml::pageTick();
    CHECK(!ml::pageKey(click, true));
    screen = 1;
    ml::pageTick();
    CHECK(ml::drawPage(11, {}) && !last.menu);
    request = {A::Toggle, 3};
    CHECK(!ml::pageKey(first, true) && !ml::controls[11][3].on);
    // Stock initializes the front slot when entering M4. Only an entirely empty
    // bank should prefer slot one before that call, even if the last editor was four.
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
            request = {A::Menu};
            entrySlot = 99;
            CHECK(ml::pageKey(down, true) && ml::pageKey(up, true));
            CHECK(entrySlot == (pool ? 3u : 0u));
            CHECK(ml::drawPage(t, {}) && last.menu && last.selected == entrySlot);
            CHECK(last.assigned == pool && !last.enabled);
        }
        // On M4 already, opening the menu neither swaps nor initializes a slot.
        ml::assignedZero[t] = 0;
        request = {A::Close};
        CHECK(ml::pageKey(down, true) && ml::pageKey(up, true));
        request = {A::Menu};
        entrySlot = 99;
        CHECK(ml::pageKey(down, true) && ml::pageKey(up, true));
        CHECK(ml::drawPage(t, {}) && last.menu && last.selected == 3 && entrySlot == 99);
    }
    selected = screen = 0;
    // Four staggered turns must share one frame without crossing into adjacent types.
    const extensions::LfoBank bank{3, 15, 0, {0, 1, 3, 6}, false, true, true, false};
    for (u32 i = 0; i < 4; ++i) {
        const extensions::LfoInput turn{i, 1, false};
        ml::page::publish(0, bank, &turn);
        now += 50000;
    }
    now += 250000;
    ml::page::publish(0, bank);
    CHECK(ml::drawPage(0, {}) && last.selected == 3 && last.menu && !last.shift);
    CHECK(last.assigned == 15 && !last.enabled && (last.feedback & 15) == 15);
    constexpr u32 levels[] = {17, 33, 50, 67};
    for (u32 i = 0; i < 4; ++i) {
        CHECK(last.type[i] == bank.type[i] && lfoFeedbackLevel(last, i) == levels[i]);
    }
    now += 50000;
    ml::page::publish(0, bank);
    CHECK(ml::drawPage(0, {}) && (last.feedback & 15) == 14 && !lfoFeedbackLevel(last, 0));
    CHECK(lfoFeedbackLevel(last, 3) == 50);
    return 0;
}
