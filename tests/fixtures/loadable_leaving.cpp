// A machine leaves memory (LoadLeaving.hpp "leaving" and "work slots", LoadMessages.hpp "unused", LoadFollow.hpp "follow use"), run by
// tests/test_loadable_leaving.py: each condition of its own, against stock's voices and a project that are arrays.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#pragma GCC diagnostic ignored "-Wunused-function"
#include "LoadWanted.hpp"
#include "FxChainUse.hpp"
#include <opxy/detail/abi/SendChain.hpp>

typedef opxy::u32 u32;
typedef __UINTPTR_TYPE__ Address;
namespace contract = opxy::platform::contract;
void check(bool ok, int line, const char* what)
{
    if (ok) return;
    std::printf("line %d: %s\n", line, what);
    std::exit(1);
}
#define CHECK(x) check(x, __LINE__, #x)
/// What a second effect is of slot 0's number, 200 (FxChainAudio.cpp).
opxy::u32 second_use;
opxy::u32 sdkFxChainUses(opxy::u32 effect) { return effect == 200 ? second_use : 0; }
namespace opxy {
typedef int i32;
namespace control { const u32 all_tracks = 16; }
namespace platform {
void barrier() {}
bool masked;
struct InterruptsMasked {
    InterruptsMasked() { masked = true; }
    ~InterruptsMasked() { masked = false; }
};
typedef u32 StockAddress;
}
}
#define OPXY_STOCK_AT(name, hex) const u32 name = 0x##hex##u

struct Extension {};
struct Made {};
const u32 kRest = 9000, kSlots = 4, kOverBudget = 28;
struct Slot {
    const char* id;
    u32 number, pool, reason, refused, l2, l2Entry;
    int* machine;
    const Made* made;
    const void* tape;
    const Extension* extension;
    bool active, running;
    volatile bool placed, asked, leaving, coming;
    bool away, used;
    u32 usedAt, left, leftPass;
    bool wanted, quiet, hidden;
    u32 quietAt, hiddenAt, hiddenPass, hiddenBlock;
    u32 taken;
    void* blocks[6];
    u32 blockBytes[6];
};
Slot slots[kSlots];
u32 slot_count = kSlots;
bool can_leave[kSlots];
bool leaves(const Slot& s) { return s.placed && can_leave[&s - slots]; }
u32 why(const Slot& s) { return s.reason ? s.reason : s.refused; }

// Stock's memory: 27 voices of 0x140 bytes at 80001000, the block flag, and the project's words.
unsigned char voices[27][0x140];
// Each track's effect: its object, the one it is to have, the one it has; and the sends' objects, whose first word is their method table.
u32 effects[3][16], objects[2];
u32 block, worker, open_project, loading_project, sequencer;
std::vector<unsigned char> project(16 * 0x53f44 + 0x1000);
unsigned char* atAddress(u32 at)
{
    if (at == 0x84038a1c) return reinterpret_cast<unsigned char*>(&block);
    if (at == 0x8403984c) return reinterpret_cast<unsigned char*>(&worker);
    if (at == 0x840a0524) return reinterpret_cast<unsigned char*>(&open_project);
    if (at == 0x840a0528) return reinterpret_cast<unsigned char*>(&loading_project);
    if (at == 0x080352d4) return reinterpret_cast<unsigned char*>(&sequencer);
    if (at == 0x81000000) return project.data();
    if (at - 0x11b01d88 < 64) return reinterpret_cast<unsigned char*>(effects[0]) + at - 0x11b01d88;
    if (at - 0x84042700 < 64) return reinterpret_cast<unsigned char*>(effects[1]) + at - 0x84042700;
    if (at - 0x8404cb38 < 64) return reinterpret_cast<unsigned char*>(effects[2]) + at - 0x8404cb38;
    if (at - 0x82000000 < 8) return reinterpret_cast<unsigned char*>(objects) + at - 0x82000000;
    CHECK(at >= 0x80001000 && at < 0x80001000 + sizeof voices);
    return &voices[0][0] + at - 0x80001000;
}
u32 wrappers[27];
const u32* const stock_voice_wrappers = wrappers;
struct Silent { const void* const* vtable; };
Silent silent[256];
const void* const silent_vtable[1] = {};
const void* const silent_kit_vtable[2] = {};
bool kit_slot;
bool isKit(const Slot&) { return kit_slot; }
void* silentObject(bool kit, u32 index) { return silent[index].vtable = kit ? silent_kit_vtable : silent_vtable, &silent[index]; }

u32 now, l2_answer = 1, l2_calls, stops, gone_blocks, forgotten, lines, loads, bypasses, line_at;
bool status_due;
namespace ll { const u32 kGone = 1; struct Blob { u32 cls; }; }
ll::Blob blob;
const ll::Blob* blobOf(const Slot&) { return &blob; }
u32 sdkL2Remove(u32, u32) { ++l2_calls; return l2_answer; }
u32 addL2(Slot& s) { return s.l2Entry = 1; }
u32 sdk_voice_ticks() { return now; }
bool forgot_effect;
void sdkTelemetryForget(u32 number, bool effect) { CHECK(opxy::platform::masked); forgotten = number, forgot_effect = effect; }
void stopMachine(Slot& s) { ++stops; s.running = s.active = false; }
void setMixerBypass() { ++bypasses; }
void giveBack(Slot& s)
{
    // Nothing of stock's may name its blocks by now.
    for (unsigned char (&v)[0x140] : voices)
        for (u32 b = 0; b < s.taken; ++b)
            CHECK(*reinterpret_cast<u32*>(v + 0x94) - static_cast<u32>(reinterpret_cast<Address>(s.blocks[b])) >= s.blockBytes[b]);
    for (u32 object : objects)
        for (u32 b = 0; b < s.taken; ++b) CHECK(object - static_cast<u32>(reinterpret_cast<Address>(s.blocks[b])) >= s.blockBytes[b]);
    CHECK(s.pool == contract::Players ? !forgotten : forgotten == s.number && forgot_effect == (s.pool == contract::Effects));
    CHECK(!s.l2Entry && !s.active);
    gone_blocks += s.taken, s.taken = 0, s.placed = false;
}
namespace loaded { int* byEngine[256]; }
int pool;
void place(Slot& s, u32 at)
{
    s.blocks[0] = reinterpret_cast<void*>(static_cast<Address>(at)), s.blockBytes[0] = 0x100;
    s.blocks[1] = reinterpret_cast<void*>(static_cast<Address>(at + 0x1000)), s.blockBytes[1] = 0x100;
    s.taken = 2, s.l2 = 1, s.machine = &pool, s.placed = true;
}
u32 loadSlot(u32 k) { return ++loads, place(slots[k], 0x8ff00000 + 0x10000 * k), 0; }
void activateMachine(Slot& s) { s.running = true; }
void sdkExtensionsActivate(u32) {}
u32 heapUsed() { return 0; }
template <class T> u32 put(u32 at, T) { return at; }
template <class T, class V> u32 put(u32 at, T, V) { return at; }
void emit(u32) { ++lines; }
#include "leaving.inc"

void voice(u32 v, u32 note, u32 engine, u32 object)
{
    voices[v][0] = static_cast<unsigned char>(v), voices[v][0x50] = static_cast<unsigned char>(note);
    std::memcpy(voices[v] + 0x114, &engine, 4), std::memcpy(voices[v] + 0x94, &object, 4);
}
u32 object(u32 v) { return *reinterpret_cast<u32*>(voices[v] + 0x94); }
bool is_silent(u32 v) { return object(v) == static_cast<u32>(reinterpret_cast<Address>(&silent[v])) && silent[v].vtable == (kit_slot ? silent_kit_vtable : silent_vtable); }
// The audio role's tick each millisecond, a block passing with each.
void ticks(u32 n, bool blocks = true)
{
    for (; n--; now += 3) block ^= blocks ? 0x1000 : 0, look(now);
}
const u32 kMs = kRest / 3;
void start()
{
    std::memset(static_cast<void*>(slots), 0, sizeof slots), std::memset(can_leave, 1, sizeof can_leave);
    for (u32 v = 0; v < 27; ++v) wrappers[v] = 0x80001000 + 0x140 * v, voice(v, 0xff, 33, 0);
    std::memset(effects, 0, sizeof effects), objects[0] = objects[1] = 0;
    now = 100000, loads = stops = l2_calls = lines = 0, l2_answer = 1, leave_due = false;
    for (u32 k = 0; k < kSlots; ++k) slots[k].number = 200 + k, slots[k].id = "";
    CHECK(workSlot(0, true) == contract::kActive && loads == 1 && slots[0].l2Entry);
}
void audio()
{
    Slot& s = slots[0];
    // Unused and quiet for all of kRest: hidden, then its memory goes. Until then nothing changes.
    start();
    ticks(2 * kMs), CHECK(!leave_due);  // wanted
    voice(5, 60, 200, 0), ticks(30), voice(5, 0xff, 200, 0);
    CHECK(workSlot(0, false) == contract::kLeaving && s.active);
    ticks(kMs - 100), CHECK(!leave_due && workSlot(0, false) == contract::kLeaving && s.active);
    ticks(200), CHECK(leave_due && workSlot(0, false) == contract::kLeaving && !s.active && s.hidden && s.placed && stops == 1);
    CHECK(workSlot(0, false) == contract::kLeaving && s.placed);
    ticks(150), CHECK(workSlot(0, false) == contract::kResting && !s.placed && !s.hidden && l2_calls == 1);
    CHECK(workSlot(0, false) == contract::kResting && gone_blocks == 2);

    // A sounding voice of its engine, or one still on its object, keeps it, whichever track or note.
    for (u32 v : {0u, 13u, 26u})
        for (u32 way = 0; way < 3; ++way) {
            start(), workSlot(0, false);
            voice(v, 0, way ? 33 : 200, way == 0 ? 0 : way == 1 ? 0x8ff00004 : 0x8ff010fc);
            ticks(3 * kMs), CHECK(!leave_due && s.active && workSlot(0, false) == contract::kLeaving && !stops);
            voice(v, 0xff, 33, object(v));  // it ends: the whole time starts now
            ticks(kMs - 100), CHECK(!leave_due);
            ticks(200), CHECK(leave_due);
            // One that starts between the look and the job.
            voice(v, 60, 200, object(v)), CHECK(workSlot(0, false) == contract::kLeaving && s.active);
            voice(v, 0xff, 200, object(v)), CHECK(workSlot(0, false) == contract::kLeaving && !s.active);
            // A note started before its next block is still on the old object.
            ticks(200), voice(v, 60, 33, 0x8ff00004);
            CHECK(workSlot(0, false) == contract::kLeaving && s.placed);
            voice(v, 0xff, 33, 0x8ff00004);
            CHECK(workSlot(0, false) == contract::kResting && is_silent(v));  // a note-off now reaches the silent one
        }
    // The silence counts while it is wanted too: quiet for kRest by then, it goes off at once; for less, once that is full.
    for (u32 quiet : {5 * kMs, kMs + 100, kMs - 100, 100u}) {
        start(), voice(5, 60, 200, 0), ticks(2 * kMs), voice(5, 0xff, 200, 0), ticks(quiet), CHECK(!leave_due && s.active);
        CHECK(workSlot(0, true) == contract::kActive && workSlot(0, true) == contract::kActive);  // other sets don't disturb it
        CHECK(workSlot(0, false) == contract::kLeaving && s.active == (quiet < kMs));
        if (quiet > kMs) continue;
        ticks(kMs - quiet - 30), CHECK(!leave_due && workSlot(0, false) == contract::kLeaving && s.active);
        ticks(100), CHECK(leave_due && workSlot(0, false) == contract::kLeaving && !s.active);
    }
    // One that sounds again just before that, wanted or not, starts from nothing.
    for (bool wanted : {true, false}) {
        start(), workSlot(0, wanted), ticks(kMs - 50), voice(5, 60, 200, 0), ticks(30), voice(5, 0xff, 200, 0), workSlot(0, false);
        ticks(kMs - 50), CHECK(!leave_due && workSlot(0, false) == contract::kLeaving && s.active), ticks(100), CHECK(leave_due);
    }
    // One look tells the slots apart: a sounding one stays, whether by its number or its object, and a silent one goes.
    for (u32 object : {0u, 0x8ff10004u}) {
        start(), workSlot(1, true), voice(26, 60, object ? 33 : 201, object), ticks(kMs + 100);
        workSlot(0, false), workSlot(1, false), CHECK(!s.active && slots[1].active);
        voice(26, 0xff, 33, object), ticks(kMs + 100), workSlot(1, false), CHECK(!slots[1].active);
    }
    // Loaded again, it starts from nothing.
    start(), ticks(2 * kMs), workSlot(0, false), ticks(150), CHECK(workSlot(0, true) == contract::kActive && loads == 2 && !s.quiet);
    // An interrupted silence starts again.
    start(), workSlot(0, false), ticks(kMs - 100), voice(5, 60, 200, 0), ticks(30), voice(5, 0xff, 200, 0);
    ticks(kMs - 100), CHECK(!leave_due), ticks(200), CHECK(leave_due);

    // Wanted again: before it is hidden it was never gone; after, it goes and is loaded again.
    CHECK(workSlot(0, true) == contract::kActive && !stops && loads == 1);
    ticks(2 * kMs), CHECK(workSlot(0, true) == contract::kActive && !stops && !(leave_due = false));
    ticks(100), CHECK(!leave_due), voice(5, 60, 200, 0), ticks(30), voice(5, 0xff, 200, 0);
    CHECK(workSlot(0, false) == contract::kLeaving && !stops);
    ticks(kMs + 100), workSlot(0, false), CHECK(s.hidden);
    CHECK(workSlot(0, true) == contract::kLeaving && loads == 1), ticks(150);
    CHECK(workSlot(0, true) == contract::kActive && loads == 2 && s.active);

    // Its on-chip copy goes first, however long that takes; then the time, the passes and the blocks since.
    start(), workSlot(0, false), ticks(kMs + 100), l2_answer = 2, workSlot(0, false), ticks(1000);
    CHECK(workSlot(0, false) == contract::kLeaving && s.l2Entry && leave_due);
    l2_answer = 1, CHECK(workSlot(0, false) == contract::kResting);
    start(), workSlot(0, false), ticks(kMs + 100), workSlot(0, false), ticks(1000, false);
    CHECK(workSlot(0, false) == contract::kLeaving), ticks(5);  // no block passed
    CHECK(workSlot(0, false) == contract::kResting);
    start(), workSlot(0, false), ticks(kMs + 100), workSlot(0, false), now += 1000, blocks_passed += 9;
    CHECK(workSlot(0, false) == contract::kLeaving), ticks(2);  // no pass of the background loop
    CHECK(workSlot(0, false) == contract::kResting);

    // One that can't leave rests as it is.
    start(), can_leave[0] = false, CHECK(workSlot(0, false) == contract::kResting && s.placed && !stops);
    // Many times over, among others that stay.
    start(), workSlot(1, true);
    for (u32 n = 0; n < 500; ++n) {
        voice(n % 27, 60, 200, 0x8ff00000 + n % 0x100), workSlot(0, false), ticks(20), voice(n % 27, 0xff, 200, object(n % 27));
        ticks(kMs + 100), workSlot(0, false), ticks(150), CHECK(workSlot(0, false) == contract::kResting && slots[1].active);
        CHECK(workSlot(0, true) == contract::kActive);
    }
    CHECK(loads == 502);
}
// A send effect: the sends' words, not the voices.
void effect(u32 track, u32 requested, u32 current, u32 table)
{
    effects[0][track] = 0x82000000 + 4 * (track - 14), effects[1][track] = requested, effects[2][track] = current;
    objects[track - 14] = table;
}
void effect_leaves()
{
    Slot& s = slots[0];
    const u32 stocks = 0x84000000;  // a stock effect's method table
    for (u32 track : {14u, 15u}) {
        start(), s.pool = contract::Effects;
        effect(14, 3, 3, stocks), effect(15, 3, 3, stocks);
        // Chosen and not built yet; built; fading out after another was chosen; the object alone: each keeps it.
        const u32 states[4][3] = {{200, 3, stocks}, {200, 200, 0x8ff00010}, {3, 200, 0x8ff01010}, {3, 3, 0x8ff00010}};
        for (const u32 (&w)[3] : states) {
            effect(track, w[0], w[1], w[2]), workSlot(0, false);
            ticks(3 * kMs), CHECK(!leave_due && s.active && workSlot(0, false) == contract::kLeaving && !stops);
        }
        // The next one was built over it. Another effect's number on a voice doesn't matter.
        effect(track, 3, 3, stocks), voice(4, 60, 200, 0);
        ticks(kMs - 100), CHECK(!leave_due), ticks(200), CHECK(leave_due);
        // Chosen again between the look and the job: it stays on.
        effect(track, 200, 3, stocks), CHECK(workSlot(0, false) == contract::kLeaving && s.active && !stops);
        effect(track, 3, 3, stocks), CHECK(workSlot(0, false) == contract::kLeaving && !s.active && s.hidden);
        // Chosen again once it is off: the send gets the waiting object, which keeps nothing. It goes and is loaded again.
        effect(track, 200, 200, stocks), ticks(150);
        CHECK(workSlot(0, true) == contract::kActive && loads == 2 && l2_calls == 1);
    }
#ifdef OPXY_FX_CHAIN
    namespace fx_chain = opxy::platform::fx_chain;
    // A send's second effect keeps it too, requested or built.
    for (u32 use : {u32(fx_chain::Requested), u32(fx_chain::Built)}) {
        start(), s.pool = contract::Effects, effect(14, 3, 3, stocks), effect(15, 3, 3, stocks);
        second_use = use, workSlot(0, false);
        ticks(3 * kMs), CHECK(!leave_due && s.active && workSlot(0, false) == contract::kLeaving && !stops);
        second_use = 0, ticks(kMs - 100), CHECK(!leave_due), ticks(200), CHECK(leave_due);
        CHECK(workSlot(0, false) == contract::kLeaving && !s.active && s.hidden);
        // Once it is off an object of it still holds the memory; a request waits for it to come again.
        second_use = fx_chain::Built, ticks(600), CHECK(workSlot(0, false) == contract::kLeaving && s.placed);
        second_use = fx_chain::Requested, ticks(600), CHECK(workSlot(0, true) == contract::kActive && loads == 2);
        second_use = 0;
    }
#endif
}
// A kit's free voices get the silent object of a kit, which the drum renderer can call too.
void kit_leaves()
{
    kit_slot = true;
    start(), voice(3, 0xff, 200, 0x8ff00004), workSlot(0, false), ticks(kMs + 100), workSlot(0, false), ticks(150);
    CHECK(workSlot(0, false) == contract::kResting && is_silent(3));
    kit_slot = false;
}

// A player: the audio role runs none, so a voice with its number is an engine's.
void player_leaves()
{
    start(), slots[0].pool = contract::Players, forgotten = 0;
    voice(3, 60, 200, 0x84000000), workSlot(0, false), ticks(kMs + 100), CHECK(leave_due);
    CHECK(workSlot(0, false) == contract::kLeaving && slots[0].hidden), ticks(150);
    CHECK(workSlot(0, false) == contract::kResting && object(3) == 0x84000000);
}

// The GUI role: what it wants, and when a slot goes off.
contract::Wanted<kSlots> wants;
contract::Newest<kSlots> newest;
unsigned char audio_has[kSlots];  // what the audio role answers to every set
#include "unused.inc"
u32 poolOf(u32 track) { return track < 14 ? contract::Engines : contract::Effects; }
bool holdsNumber(u32 track) { return track < 8 || track == 11 || track >= 14; }
u32 asked[kSlots];
void ask(u32 k) { ++asked[k]; slots[k].coming = true; }
void stopGui(u32 k) { ++stops; slots[k].active = false; }
u32 hidden_rows;
void hideRows(Slot&) { ++hidden_rows; }
bool held_by_track;
bool playerHeld(const Slot& s) { CHECK(s.active && s.pool == contract::Players); return held_by_track; }
#include "follow_use.inc"
u32& word(u32 at) { return *reinterpret_cast<u32*>(project.data() + at); }
u32& engine(u32 track, u32 pattern) { return word(0xd7c + track * 0x53f44 + pattern * 0x53f4 + 24); }
void run(u32 ms)
{
    for (u32 t = 0; t < ms; t += 16, now += 49) {
        followUse(), sendWants(), wants.due(now);
        newest.number = wants.number, newest.total = kSlots, newest.heard = newest.heard + 1;
        for (u32 k = 0; k < kSlots; ++k) newest.rows[k] = audio_has[k];
    }
}
void gui()
{
    std::memset(static_cast<void*>(slots), 0, sizeof slots), std::memset(can_leave, 1, sizeof can_leave);
    for (u32 t = 0; t < 16; ++t) word(0xd7c + t * 0x53f44 + 0x53f40) = 1;
    open_project = 0x81000000, now = 100000, stops = 0;
    for (u32 k = 0; k < kSlots; ++k) slots[k].number = 200 + k, slots[k].id = "", slots[k].placed = slots[k].active = true, slots[k].usedAt = now, audio_has[k] = contract::kActive;
    Slot& s = slots[0];
    const auto forget = [&] { std::memset(asked, 0, sizeof asked), s.away = false; };
    // Any pattern of any track keeps it, but not one past a track's count.
    for (u32 at : {0u, 7u, 11u, 14u, 15u})
        for (u32 pattern : {0u, 5u, 15u}) {
            s.pool = at < 14 ? contract::Engines : contract::Effects;
            const u32 other = at < 14 ? 15 : 0;  // the same number there is another kind's
            engine(other, 0) = 200;
            word(0xd7c + at * 0x53f44 + 0x53f40) = pattern + 1, engine(at, pattern) = 200;
            forget(), run(3 * kMs), CHECK(wants.wanted[0] && !s.away && !asked[0]);
            word(0xd7c + at * 0x53f44 + 0x53f40) = 1;
            if (!pattern) engine(at, 0) = 0;
            run(kMs - 80), CHECK(wants.wanted[0]);  // all of it, although the last scan that saw the use was earlier
            run(480), CHECK(!wants.wanted[0] && s.away && s.active && !stops);
            engine(at, pattern) = 0;
            engine(at, 0) = 200, run(400), CHECK(wants.wanted[0] && s.active);  // used again: wanted again, nothing else happened
            engine(at, 0) = engine(other, 0) = 0;
        }
#ifdef OPXY_FX_CHAIN
    // A send's pattern keeps its second effect, an emptied one too. Without the mark, and on another track, it is no name.
    s.pool = contract::Effects;
    for (u32 at : {14u, 15u})
        for (u32 pattern : {0u, 5u}) {
            u32& name = word(0xd7c + at * 0x53f44 + pattern * 0x53f4 + 0x3864 + 4 * 42);
            word(0xd7c + at * 0x53f44 + 0x53f40) = pattern + 1;
            for (u32 value : {0x46580000u + 200 - 192, 0x46580308u}) {
                s.number = 8, name = value, run(400), forget(), run(3 * kMs), CHECK(wants.wanted[0] && !s.away);
                name = 8, run(kMs + 400), CHECK(!wants.wanted[0]);
            }
            name = 0, word(0xd7c + at * 0x53f44 + 0x53f40) = 1;
        }
    u32& elsewhere = word(0xd7c + 7 * 0x53f44 + 0x3864 + 4 * 42);
    elsewhere = 0x46580008u, forget(), run(3 * kMs), CHECK(!wants.wanted[0]), elsewhere = 0;
    s.number = 200;
#endif
    s.pool = contract::Engines;
    // The other aux tracks hold no machine number: one there by chance keeps nothing.
    for (u32 at : {8u, 9u, 10u, 12u, 13u}) engine(at, 0) = 200;
    forget(), run(3 * kMs), CHECK(!wants.wanted[0]);
    for (u32 at : {8u, 9u, 10u, 12u, 13u}) engine(at, 0) = 0;
    // A tape machine stays, although no track uses it: its disk task runs in its part.
    engine(0, 0) = 200, run(400), forget(), s.tape = &s;
    engine(0, 0) = 0, run(3 * kMs), CHECK(wants.wanted[0] && !s.away && !stops);
    s.tape = nullptr, run(3 * kMs), CHECK(!wants.wanted[0]);
    // On its way: held while stock's worker or the project's load goes on, and kRest after.
    forget(), s.coming = true, worker = 1, run(5 * kMs), CHECK(wants.wanted[0]);
    worker = 0, loading_project = 1, run(5 * kMs), CHECK(wants.wanted[0]);
    loading_project = 0, run(kMs - 400), CHECK(wants.wanted[0]), run(800), CHECK(!wants.wanted[0]);
    // Off once the audio role has let it go and stock's worker rests.
    CHECK(s.active && !stops), audio_has[0] = contract::kLeaving, run(200), CHECK(s.active);
    audio_has[0] = contract::kResting, worker = 1, run(200), CHECK(s.active);
    worker = 0, run(16), CHECK(!s.active && s.leaving && stops == 1);
    // Named again: asked for, also while it goes. One without room is asked for again once something went, others aren't.
    std::memset(asked, 0, sizeof asked), engine(3, 0) = 200, run(400), CHECK(asked[0]);
    s.placed = s.leaving = s.coming = false;
    for (u32 reason : {17u, 28u, 20u}) {
        s.refused = reason, room_again = false, asked[0] = 0, run(1000), CHECK(!asked[0]);
        room_again = true, run(1000), CHECK(asked[0] == (reason == 20 ? 0 : 1));
    }
    // A player: word 13 of an instrument track's pattern keeps it, or a track that still has it; not an engine of its number.
    Slot& p = slots[3];
    p.pool = contract::Players;
    u32& player = word(0xd7c + 5 * 0x53f44 + 52);
    engine(2, 0) = player = 203, run(3 * kMs), CHECK(wants.wanted[3]);
    player = 0, held_by_track = true, run(3 * kMs), CHECK(wants.wanted[3]);
    word(0xd7c + 9 * 0x53f44 + 52) = 203;  // an aux track has no player
    held_by_track = false, run(kMs - 400), CHECK(wants.wanted[3]), run(800), CHECK(!wants.wanted[3] && p.active);
    // Gone on the audio role, but a track took it up between two scans: it goes on, and is wanted again.
    stops = 0, scanned_at = now, held_by_track = true, audio_has[3] = contract::kResting, run(32), CHECK(p.active && !stops);
    run(400), CHECK(wants.wanted[3] && p.active && !stops);
    held_by_track = false, audio_has[3] = contract::kActive, run(kMs + 400), audio_has[3] = contract::kResting, sequencer = 70, run(32);
    CHECK(!p.active && !p.running && p.leaving && stops == 1 && p.leftPass == 70);
    // Placed here but never active: the wish went before the audio role began to load it, or was never sent. It leaves too.
    for (bool sent : {true, false}) {
        Slot& n = slots[2];
        n.placed = true, n.active = n.leaving = false, stops = hidden_rows = 0, audio_has[2] = contract::kResting;
        n.usedAt = sent ? now : now - kRest;
        run(100), CHECK(n.leaving == !sent && wants.sent[2] == sent), run(kMs + 100);
        CHECK(n.leaving && !stops && hidden_rows == 1);
    }
    // One that can't leave is wanted for good.
    can_leave[1] = false, run(5 * kMs), CHECK(wants.wanted[1] && !wants.wanted[2]);
}
int main(int argc, char** argv)
{
    if (argc != 2) return 2;
    std::strcmp(argv[1], "gui") ? audio(), effect_leaves(), kit_leaves(), player_leaves() : gui();
    std::puts("ok");
}
