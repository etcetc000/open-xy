// The wanted set between the processors (LoadWanted.hpp) and the loader's own steps of a slot
// (LoadLeaving.hpp "work slots"), run by tests/test_loadable_wanted.py on a link that loses,
// repeats, reorders and delays messages.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#pragma GCC diagnostic ignored "-Wunused-function"
#include "LoadWanted.hpp"

typedef opxy::u32 u32;
namespace contract = opxy::platform::contract;
using contract::kActive;
using contract::kLeaving;
using contract::kResting;

void check(bool ok, int line, const char* what)
{
    if (ok) return;
    std::printf("line %d: %s\n", line, what);
    std::exit(1);
}
#define CHECK(x) check(x, __LINE__, #x)

const u32 kSlots = 8, kWant = 3, kAnswer = 2;
struct Message {
    unsigned char bytes[contract::kBoardBytes];
    u32 size;
};
typedef std::vector<Message> Link;

namespace opxy::platform { void barrier() {} }
// The loader's own code for a slot on the audio role, with what it calls counted.
namespace loader {
struct Extension {};
struct Made {};
struct Slot {
    u32 number, reason, l2, l2Entry;
    const char* id;
    int* machine;
    const Made* made;
    const Extension* extension;
    bool active, running, placed;
    u32 refused;
    bool wanted, quiet, hidden;
    u32 quietAt;
};
Slot slots[kSlots];
namespace loaded { int* byEngine[256]; }
u32 blobs[kSlots], extensions_started, lines, refusal, loads;
bool status_due;
u32 loadSlot(u32 k)
{
    ++loads;
    if (!refusal) slots[k].placed = true;
    return refusal;
}
void activateMachine(Slot& s) { s.running = true; }
void sdkExtensionsActivate(u32) { ++extensions_started; }
u32 addL2(Slot& s) { return ++blobs[&s - slots], s.l2Entry = 1; }
template <class T> u32 put(u32 at, T) { return at; }
template <class T, class V> u32 put(u32 at, T, V) { return at; }
void emit(u32) { ++lines; }
// None of these leaves memory (loadable_leaving.cpp has those that do).
const u32 kRest = 0;
u32 sdk_voice_ticks() { return 0; }
u32 heapUsed() { return 0; }
bool leaves(const Slot&) { return false; }
bool inUse(const Slot&) { return true; }
void hide(Slot&) {}
bool leave(Slot&) { return true; }
#include "work_slots.inc"
}

struct Audio {
    contract::Newest<kSlots> set = {};
    unsigned char states[kSlots] = {}, refuses[kSlots] = {};
    bool active[kSlots] = {};
    u32 stays[kSlots] = {};       // how many more times it is asked before it has left
    u32 starts[kSlots] = {}, handled = 0, slow = 0;
    void (*between)(Audio&, u32) = nullptr;  // what happens while a slot is worked on

    void job(Link& to_gui)
    {
        if (set.heard == handled) return;
        const u32 heard = set.heard;
        const u32 number = contract::work(set, states, kSlots, [this](u32 k, bool wanted) -> u32 {
            u32 state = kResting;
            if (wanted) {
                if (refuses[k]) state = refuses[k];
                else {
                    if (!active[k]) active[k] = true, ++starts[k], stays[k] = slow;
                    state = kActive;
                }
            } else if (active[k]) {
                if (stays[k]) --stays[k], state = kLeaving;
                else active[k] = false;
            }
            if (between) between(*this, k);
            return state;
        });
        Message m;
        m.size = contract::numbered(m.bytes, kAnswer, states, kSlots, number);
        to_gui.push_back(m);
        handled = heard;
    }
};
struct Gui {
    contract::Wanted<kSlots> wants = {};
    contract::Newest<kSlots> answer = {};
    u32 handled = 0, sent = 0;
    unsigned char seen[kSlots] = {};

    void frame(Link& to_audio, u32 now)
    {
        if (answer.heard != handled) {
            handled = answer.heard;
            if (wants.answered(answer))
                for (u32 k = 0; k < kSlots; ++k) seen[k] = answer.rows[k];
        }
        if (!wants.due(now)) return;
        Message m;
        m.size = contract::numbered(m.bytes, kWant, wants.sent, kSlots, wants.number);
        to_audio.push_back(m);
        ++sent;
    }
    void set(u32 mask) { for (u32 k = 0; k < kSlots; ++k) wants.want(k, mask >> k & 1); }
};
template <class To> void deliver(Link& link, To& to)
{
    for (const Message& m : link) CHECK(to.take(m.bytes, m.size));
    link.clear();
}
u32 active_of(const Audio& a)
{
    u32 mask = 0;
    for (u32 k = 0; k < kSlots; ++k) mask |= static_cast<u32>(a.active[k]) << k;
    return mask;
}
// Frames on a link that loses nothing, until both rest. Returns how many.
u32 settle(Gui& g, Audio& a, Link& there, Link& back, u32& now)
{
    for (u32 n = 0;; ++n) {
        CHECK(n < 40);
        g.frame(there, now);
        if (there.empty() && back.empty() && g.wants.settled) return n;
        deliver(there, a.set);
        a.job(back);
        deliver(back, g.answer);
        now += contract::kRepeatTicks / 2;
    }
}
void agrees(const Gui& g, const Audio& a)
{
    for (u32 k = 0; k < kSlots; ++k) {
        const u32 expected = !g.wants.wanted[k] ? kResting : a.refuses[k] ? a.refuses[k] : kActive;
        CHECK(a.active[k] == (expected == kActive));
        CHECK(g.seen[k] == expected);
    }
}

Audio* changed_during;
Gui* changing;
u32 changes[4], change;
// While slot 0 or 1 is worked on, the next set arrives.
void replace(Audio& a, u32)
{
    if (change == 4 || !changes[change]) return;
    Link link;
    changing->set(changes[change++] & 0xff);
    changing->frame(link, 0);
    deliver(link, a.set);
}

void cases()
{
    Link there, back;
    u32 now = 0;
    {   // Lost: nothing changes until the set is sent again; the answer lost: asked again, nothing started twice.
        Gui g; Audio a;
        g.set(0x07);
        g.frame(there, now), CHECK(there.size() == 1), there.clear();
        g.frame(there, now += contract::kRepeatTicks - 1), CHECK(there.empty());
        g.frame(there, now += 1), CHECK(there.size() == 1);
        deliver(there, a.set), a.job(back), CHECK(back.size() == 1), back.clear();
        settle(g, a, there, back, now), agrees(g, a);
        CHECK(a.starts[0] == 1 && a.starts[2] == 1 && g.sent == 3);
        g.frame(there, now += 100 * contract::kRepeatTicks), CHECK(there.empty());  // settled: silence
    }
    {   // Repeated, reordered, late: the newer set stands, and an older answer isn't taken for its own.
        Gui g; Audio a;
        g.set(0x01), g.frame(there, now);
        const Message first = there[0];
        a.set.take(first.bytes, first.size), a.job(back);
        const Message old_answer = back[0];
        there.clear(), back.clear();
        g.set(0x02), g.frame(there, now);
        const Message second = there[0];
        CHECK(a.set.take(second.bytes, second.size) && !a.set.take(first.bytes, first.size));
        CHECK(a.set.take(second.bytes, second.size));
        a.job(back);
        CHECK(active_of(a) == 0x02 && back.size() == 1);
        CHECK(g.answer.take(old_answer.bytes, old_answer.size));
        g.handled = 0, there.clear(), g.frame(there, now);
        CHECK(!g.wants.settled && !g.seen[0]);
        deliver(back, g.answer), CHECK(!g.answer.take(old_answer.bytes, old_answer.size));
        settle(g, a, there, back, now), agrees(g, a);
        CHECK(a.starts[1] == 1);
    }
    {   // Replaced before work began: what only the older set wanted never starts.
        Gui g; Audio a;
        g.set(0xf0), g.frame(there, now), g.set(0x0f), g.frame(there, now);
        settle(g, a, there, back, now), agrees(g, a);
        CHECK(a.starts[0] == 1 && !a.starts[4] && !a.starts[7]);
    }
    {   // Replaced while under way: slot 0 of the first set has started, the others never do.
        Gui g; Audio a;
        g.set(0x07), g.frame(there, now);
        changing = &g, change = 0, std::memset(changes, 0, sizeof changes);
        // Work asks about the slots to rest first (3-7), then slot 0: the new set comes with that one.
        a.between = [](Audio& b, u32 k) { if (k == 0) replace(b, k); };
        changes[0] = 0x100 | 0x10;
        deliver(there, a.set), a.job(back);
        CHECK(active_of(a) == 0x10 && a.starts[0] == 1 && !a.starts[1] && !a.starts[2]);
        CHECK(back.size() == 1);  // one answer, to the newer set
        deliver(back, g.answer), settle(g, a, there, back, now), agrees(g, a);
    }
    {   // And back to what it was, while under way: slot 0 goes on or starts again, and the end is the first set.
        Gui g; Audio a;
        g.set(0x03), g.frame(there, now);
        changing = &g, change = 0;
        changes[0] = 0x100 | 0x04, changes[1] = 0x100 | 0x03, changes[2] = 0;
        a.between = replace;
        deliver(there, a.set), a.job(back);
        CHECK(change == 2 && active_of(a) == 0x03 && g.wants.number == 3 && !a.starts[2]);
        CHECK(a.starts[0] == 1 && a.starts[1] == 1);
        deliver(back, g.answer), settle(g, a, there, back, now), agrees(g, a);
    }
    {   // Back to what it was within a frame: a set of its own, and nothing restarts.
        Gui g; Audio a;
        g.set(0x03), settle(g, a, there, back, now);
        g.set(0x01), g.set(0x03), settle(g, a, there, back, now), agrees(g, a);
        CHECK(g.wants.number == 2 && a.starts[1] == 1);
    }
    {   // Refused by the audio processor: the set stays, the answer has the reason. By the GUI processor: a new set.
        Gui g; Audio a;
        a.refuses[1] = 17;
        g.set(0x07), settle(g, a, there, back, now), agrees(g, a);
        CHECK(g.seen[1] == 17 && g.wants.number == 1);
        g.wants.want(2, false), settle(g, a, there, back, now), agrees(g, a);
        CHECK(g.wants.number == 2 && active_of(a) == 0x01);
        a.refuses[1] = 0, g.set(0x02), settle(g, a, there, back, now), agrees(g, a);  // later it does start
    }
    {   // A slot that takes a while to leave: asked again until it has, and wanted again before that.
        Gui g; Audio a;
        a.slow = 3;
        g.set(0x01), settle(g, a, there, back, now);
        const u32 sent = g.sent;
        g.set(0x00), CHECK(settle(g, a, there, back, now) > 3), agrees(g, a), CHECK(g.sent == sent + 4);
        g.set(0x01), settle(g, a, there, back, now);
        g.set(0x00), g.frame(there, now), deliver(there, a.set), a.job(back), deliver(back, g.answer);
        g.frame(there, now), CHECK(g.seen[0] == kLeaving && !g.wants.settled);
        g.set(0x01), settle(g, a, there, back, now), agrees(g, a);
        CHECK(a.starts[0] == 2);
    }
    {   // On and off through every number, past the end.
        Gui g; Audio a;
        for (u32 n = 0; n < 70000; ++n) {
            g.set(n & 1 ? 0 : 0x81);
            settle(g, a, there, back, now), agrees(g, a);
        }
        CHECK(a.starts[0] == 35000 && a.starts[7] == 35000);
    }
    {   // Including packed sets, every tail length and slots on either side of the byte boundary.
        constexpr u32 slots = contract::kMaxHeld + contract::kExtensionRows;
        unsigned char rows[slots], m[contract::kBoardBytes];
        for (u32 n = 0; n <= slots; ++n) {
            contract::Newest<slots> to = {};
            for (u32 k = 0; k < n; ++k) rows[k] = (k + n) % (kLeaving + 1);
            const u32 size = contract::numbered(m, kAnswer, rows, n, 65535);
            CHECK(size && size <= sizeof m && !to.take(m, size - 1));
            CHECK(to.take(m, size) && to.total == n && to.number == 65535);
            for (u32 k = 0; k < n; ++k) CHECK(to.rows[k] == rows[k]);
            CHECK(to.take(m, contract::numbered(m, kWant, rows, n, 1)));
            CHECK(!to.take(m, contract::numbered(m, kAnswer, rows, n, 65535)));
        }
        CHECK(!contract::numbered(m, kAnswer, rows, 65536, 1));
    }
    {   // Damaged messages are left out.
        contract::Newest<kSlots> to = {};
        unsigned char rows[kSlots] = {1, 1}, m[contract::kBoardBytes];
        const u32 size = contract::numbered(m, kWant, rows, kSlots, 5);
        for (u32 n = 0; n < sizeof m; ++n) CHECK(n == size || !to.take(m, n));
        for (u32 at = 1; at < 4; ++at) m[at] ^= 1, CHECK(!to.take(m, size)), m[at] ^= 1;
        CHECK(!to.heard && to.take(m, size) && to.number == 5);
        m[1] = m[3] = kSlots + 1;
        CHECK(!to.take(m, size + 1));
    }
}

// Sets that change at random over a link that loses, repeats, reorders and delays. Then the link works.
u32 seed;
u32 random(u32 below)
{
    seed = seed * 1664525 + 1013904223;
    return (seed >> 8) % below;
}
Link* arriving;
void random_change(Audio& a, u32)
{
    if (!arriving->empty() && !random(4)) {
        const u32 at = random(static_cast<u32>(arriving->size()));
        a.set.take((*arriving)[at].bytes, (*arriving)[at].size);
        if (random(3)) arriving->erase(arriving->begin() + at);
    }
}
template <class To> void lossy(Link& link, To& to)
{
    for (u32 n = random(4); n && !link.empty(); --n) {
        const u32 at = random(static_cast<u32>(link.size())), fate = random(4);
        if (fate) to.take(link[at].bytes, link[at].size);  // 0: lost
        if (fate != 1) link.erase(link.begin() + at);      // 1: comes again
    }
}
void many()
{
    for (u32 run = 0; run < 4000; ++run) {
        seed = run;
        Gui g; Audio a;
        Link there, back;
        u32 now = random(~0u), last = 0;
        a.between = random_change, arriving = &there, a.slow = random(3);
        for (u32 k = 0; k < kSlots; ++k) a.refuses[k] = random(5) ? 0 : 17;
        u32 mask = random(256), before = mask;
        g.set(mask);
        for (u32 n = 0; n < 60; ++n) {
            if (!random(3)) {
                const u32 next = random(3) ? random(256) : before;  // often what it was
                before = mask, mask = next;
                g.set(mask);
            }
            g.frame(there, now);
            lossy(there, a.set);
            if (random(2)) a.job(back);
            CHECK(!((a.set.number - last) & 0x8000));  // never back to an older set
            last = a.set.number;
            lossy(back, g.answer);
            now += random(contract::kRepeatTicks);
        }
        // What is still on its way arrives late.
        for (const Message& m : there) a.set.take(m.bytes, m.size);
        for (const Message& m : back) g.answer.take(m.bytes, m.size);
        there.clear(), back.clear(), a.between = nullptr;
        now += contract::kRepeatTicks;
        settle(g, a, there, back, now), agrees(g, a);
    }
}

// The loader's own steps: a synth, a whole machine, an extension and a refused slot, on and off again.
void slots()
{
    using namespace loader;
    static int pool;
    static const Made made = {};
    static const Extension extension = {};
    for (u32 k = 0; k < kSlots; ++k) loader::slots[k].number = k;
    loader::slots[0].number = 255;
    loader::slots[0].machine = &pool, loader::slots[0].l2 = 1;
    loader::slots[1].made = &made, loader::slots[1].l2 = 1;
    loader::slots[2].extension = &extension;
    loader::slots[3].reason = 23, loader::slots[3].machine = &pool;
    for (u32 turn = 0; turn < 1000; ++turn) {
        for (u32 twice = 0; twice < 2; ++twice) {
            CHECK(workSlot(0, true) == kActive && loaded::byEngine[255] == &pool);
            CHECK(workSlot(1, true) == kActive && loader::slots[1].running);
            CHECK(workSlot(2, true) == kActive);
            CHECK(workSlot(3, true) == 23 && !loaded::byEngine[3]);
        }
        for (u32 twice = 0; twice < 2; ++twice) {
            CHECK(workSlot(0, false) == kResting && !loader::slots[0].active);
            CHECK(loaded::byEngine[255] == &pool);  // its sounding voices still go through it
            CHECK(workSlot(1, false) == kResting && !loader::slots[1].running);
            CHECK(workSlot(2, false) == kActive);  // an extension stays
            CHECK(workSlot(3, false) == 23);
        }
    }
    CHECK(loads == 3);  // each on demand, once
    // One refused for now is tried again whenever it is asked for, and what it was asked for last is what it does.
    loader::slots[4].machine = &pool;
    refusal = 25;
    CHECK(workSlot(4, false) == kResting && loads == 3);
    CHECK(workSlot(4, true) == 25 && workSlot(4, true) == 25 && loads == 5 && !loaded::byEngine[4]);
    CHECK(workSlot(4, false) == kResting);
    refusal = 0;
    CHECK(workSlot(4, true) == kActive && loads == 6 && loaded::byEngine[4] == &pool);
    CHECK(extensions_started == 1 && blobs[0] == 1 && blobs[1] == 1 && !blobs[3]);
}

int main(int argc, char** argv)
{
    if (argc != 2) return 2;
    if (!std::strcmp(argv[1], "cases")) cases();
    else if (!std::strcmp(argv[1], "many")) many();
    else slots();
    std::puts("ok");
}
