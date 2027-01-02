// Exercise the actual instrument turn handler with mapped 1.2.1 calls.
#include <MultiLfoControl.cpp>
#include "multi_lfo_switch.hpp"

namespace {
u32 page = 3, top = 0x8400dff8, shift = 1, passed, forwarded, copy_messages;
unsigned char selected;
u32 current[16], aux_page = 0x1f;
u32 active_page(void*) { return aux_page; }
char popup;
u32 loading, cleared;
u32 newProject(u32 a, u32 b, u32 c) { return a+b+c; }
u32 randomProject(u32 a, u32 b, u32 c) { return a+b+c+1; }
u32 shifted() { return shift; }
const u32* controller_top() { return &top; }
void notify(const char* message, u32, u32, u32) { popup = message[4]; }
}

Address opxy::platform::host_stock_address(Address id) {
    switch (id) {
    case 0x840a0528: return reinterpret_cast<Address>(&loading);
    case 0x8d588114: return reinterpret_cast<Address>(&newProject);
    case 0x8d588988: return reinterpret_cast<Address>(&randomProject);
    case kSelectedTrack: return reinterpret_cast<Address>(&selected);
    case 0x8c08f53c: return reinterpret_cast<Address>(&active_page);
    case 0x0801eae4:
    case 0x080238bc: return reinterpret_cast<Address>(&page);
    case 0x8c0944b0: return reinterpret_cast<Address>(&controller_top);
    case 0x8d51f184: return reinterpret_cast<Address>(&shifted);
    case 0x8d549168: return reinterpret_cast<Address>(&notify);
    default: return 0;
    }
}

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
    current[track] = lfo;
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
    return 0;
}
