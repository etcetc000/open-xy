// A preset whose machine isn't loaded, in stock's worker (LoadEntries.hpp "load wait" and "preset hold"), run by
// tests/test_loadable_preset.py. Stock's memory is an array, and a tick is where the other tasks run.
#include <cstdio>
#include <cstdlib>
#include <initializer_list>

#pragma GCC diagnostic ignored "-Wunused-function"
#include "ModNumbers.hpp"
typedef unsigned u32;
typedef u32 Address;
#define CHECK(x) ((x) ? void() : (std::printf("line %d: %s\n", __LINE__, #x), std::exit(1)))
#define OPXY_STOCK(hex) 0x##hex##u
const u32 kWorkerJob = 0x8403984c;
#define OPXY_STOCK_AT(name, hex) const u32 name = 0x##hex##u

namespace contract { enum { Engines, Players }; }
struct Slot { u32 number, pool, reason, refused; bool active, away, asked; const char* id = ""; };
Slot slots[4] = {{0x10000, contract::Engines, 0, 0, false, false, false}, {0x10001, contract::Engines, 0, 0, false, false, false},
                 {0x10002, contract::Engines, 22, 0, false, false, false}, {0x10003, contract::Players, 0, 0, false, false, false}};
const u32 slot_count = 4, kTicksPerSecond = 3052;
bool frame_noted = true;
u32 why(const Slot& s) { return s.reason ? s.reason : s.refused; }

// Stock's objects: jobs at 0x1000 a piece, the queue, the word that names the running job.
u32 jobs[4][0x400], queue[130], running;
unsigned char* atAddress(u32 address)
{
    if (address == 0x8403984c) return reinterpret_cast<unsigned char*>(&running);
    if (address == 0x08037d78) return reinterpret_cast<unsigned char*>(queue);
    CHECK(address % 0x1000 == 0 && address / 0x1000 < 4);
    return reinterpret_cast<unsigned char*>(jobs[address / 0x1000]);
}
u32 now, loads, refusal, read_result = 1;
void (*tick)();
u32 sdk_voice_ticks() { return now; }
void delay(u32 n) { now += n * 3; if (tick) tick(); }
void destroy(void*) {}
u32 read_preset(u32*, u32 track, const void*) { CHECK(track == 3); return read_result; }
template <class F> F* stock(u32 address)
{
    if (address == 0x8c040188) return reinterpret_cast<F*>(&delay);
    if (address == 0x8c053fc0) return reinterpret_cast<F*>(&destroy);
    CHECK(address == 0x8d4e4074);
    return reinterpret_cast<F*>(&read_preset);
}
u32 asks;
bool stays;  // its old part still has to go, so it is loaded at a later look
void ask(u32 k) {
    ++asks;
    if (slots[k].reason || slots[k].active) return;
    slots[k].refused = 0, slots[k].asked = true;
}
void workGui(u32 k) {
    if (!slots[k].asked || stays) return;
    slots[k].asked = false, ++loads, slots[k].refused = refusal;
}
#include "preset.inc"

const u32 kEngine = 0x84039c44, kMessage = 0x84039c68, kFile = 0x84039c8c;
void job(u32 i, u32 type, u32 track) { jobs[i][0] = type; jobs[i][2] = track; }
void enqueue(u32 i) { queue[queue[129]] = i * 0x1000; queue[129] = (queue[129] + 1) % 128; }
// The running job reads a preset of this engine: how long it was held.
u32 choose(u32 type, u32 engine)
{
    static u32 preset[100];
    preset[74] = engine;
    job(0, type, 3);
    const u32 started = now;
    CHECK(sdkLoaderPreset(preset, 3, nullptr) == read_result);
    return now - started;
}
void reset()
{
    for (Slot& s : slots) s.active = s.away = s.asked = false, s.refused = 0;
    stays = false;
    queue[128] = queue[129] = 126;  // it wraps
    loads = refusal = 0, tick = nullptr;
}

int main()
{
    for (u32 type : {kEngine, kMessage, kFile}) {
        reset();
        tick = [] { static u32 n; if (++n % 10 == 0) slots[1].active = true; };
        CHECK(choose(type, 0x10001) == 30 && loads == 1);
        asks = 0;
        CHECK(choose(type, 0x10001) == 0 && loads == 1 && asks == 1);  // loaded by now, and kept for this choice
        slots[1].away = true;                                      // the audio processor may have let it go
        tick = [] { static u32 n; if (++n % 10 == 0) slots[1].away = false; };
        CHECK(choose(type, 0x10001) == 30 && loads == 1);
        CHECK(choose(type, 18) == 0 && loads == 1);   // stock's own
        CHECK(choose(type, 0x10002) == 0 && loads == 1);  // off
        CHECK(choose(type, 0x10003) == 0 && loads == 1);  // a player's
        refusal = 20;
        CHECK(choose(type, 0x10000) == 0 && loads == 2);  // refused here
        reset();
        stays = true;
        tick = [] { if (loads) slots[0].active = true; else stays = false; };
        CHECK(choose(type, 0x10000) == 6 && loads == 1);  // chosen again just as it left
        reset();
        tick = [] { slots[0].refused = 20; };
        CHECK(choose(type, 0x10000) == 3);                // refused by the audio processor
        reset();
        CHECK(choose(type, 0x10000) >= 5 * kTicksPerSecond && now % 3 == 0);  // no answer
        reset();
        read_result = 0;
        CHECK(choose(type, 0x10000) == 0 && !loads);      // a preset stock can't read
        read_result = 1;
        reset();
        frame_noted = false;
        CHECK(choose(type, 0x10000) == 0 && loads == 1);  // before the first frame
        frame_noted = true;
    }
    unsigned char& applied = reinterpret_cast<unsigned char*>(jobs[0])[0xdcc];
    for (u32 type : {kEngine, kFile}) {
        // Another track's choice, or another kind's, waits its turn.
        reset();
        job(1, type, 2), job(2, type == kFile ? kEngine : kFile, 3), job(3, type, 3);
        enqueue(1), enqueue(2);
        tick = [] { slots[0].active = true; };
        CHECK(choose(type, 0x10000) == 3 && loads == 1);
        applied = 1;
        sdkLoaderPresetEnd(nullptr);
        CHECK(applied == 1);
        // A newer one for this track ends the wait, and its elders load nothing.
        slots[0].active = false;
        tick = [] { if (queue[129] == 0) enqueue(3); };
        CHECK(choose(type, 0x10000) == 3 && loads == 2);
        CHECK(choose(type, 0x10001) == 0 && loads == 2);
        applied = 1;
        sdkLoaderPresetEnd(nullptr);
        CHECK(applied == 0);
    }
    // Stock applies a message's preset whatever follows, so its machine is loaded.
    reset();
    job(1, kMessage, 3), enqueue(1);
    tick = [] { slots[0].active = true; };
    CHECK(choose(kMessage, 0x10000) == 3 && loads == 1);
    std::puts("ok");
}
