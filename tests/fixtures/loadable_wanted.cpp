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

const u32 kSlots = 8, kMany = 3000, kWant = 3, kAnswer = 2;
struct Message {
    unsigned char bytes[contract::kBoardBytes];
    u32 size;
};
typedef std::vector<Message> Link;

// The rooms the slot block has for a set or an answer.
struct Heard : contract::Newest {
    unsigned char say[kMany] = {}, rows[kMany * contract::kWantRowBytes] = {};
    u32 crc[kMany] = {};
    explicit Heard(u32 silence_, u32 slots_ = kSlots) : Newest{}
    {
        says = say, coming = rows, crcs = crc, slots = slots_, silence = silence_, open = true;
        std::memset(say, static_cast<int>(silence_), sizeof say);
    }
    Heard(const Heard&) = delete;
};
struct Wants : contract::Wanted {
    unsigned char now[kMany] = {}, last[kMany] = {};
    explicit Wants(u32 slots_ = kSlots) : Wanted{} { wanted = now, sent = last, slots = slots_; }
    Wants(const Wants&) = delete;
};
u32 crc_of(u32 k) { return 0x89abcd00 + k; }
void send(Link& to, u32 type, const unsigned char* says, u32 slots, u32 silence, u32 number)
{
    contract::sendRows(type, says, slots, silence, number, crc_of, [&](const unsigned char* m, u32 bytes) {
        Message part;
        CHECK(bytes <= sizeof part.bytes);
        std::memcpy(part.bytes, m, bytes), part.size = bytes;
        to.push_back(part);
    });
}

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
void enlist(u32) {}
#include "work_slots.inc"
}

struct Audio {
    Heard set{0};
    unsigned char states[kSlots] = {}, refuses[kSlots] = {};
    bool active[kSlots] = {};
    u32 stays[kSlots] = {};       // how many more times it is asked before it has left
    u32 starts[kSlots] = {}, handled = 0, slow = 0;
    void (*between)(Audio&, u32) = nullptr;  // what happens while a slot is worked on

    void job(Link& to_gui)
    {
        if (set.heard == handled) return;
        const u32 heard = set.heard;
        const u32 number = contract::work(set, states, [this](u32 k, bool wanted) -> u32 {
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
        send(to_gui, kAnswer, states, kSlots, kResting, number);
        handled = heard;
    }
};
struct Gui {
    Wants wants;
    Heard answer{kResting};
    u32 handled = 0, sent = 0;
    unsigned char seen[kSlots] = {};

    void frame(Link& to_audio, u32 now)
    {
        if (answer.heard != handled) {
            handled = answer.heard;
            if (wants.answered(answer))
                for (u32 k = 0; k < kSlots; ++k) seen[k] = answer.says[k];
        }
        if (!wants.due(now)) return;
        send(to_audio, kWant, wants.sent, kSlots, 0, wants.number);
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
    {   // Damaged messages are left out, and so is one that comes before the plan is known.
        Heard to{0};
        Link link;
        const unsigned char says[kSlots] = {1, 1};
        send(link, kWant, says, kSlots, 0, 5);
        unsigned char* const m = link[0].bytes;
        const u32 size = link[0].size;
        for (u32 n = 0; n < sizeof link[0].bytes; ++n) CHECK(n == size || !to.take(m, n));
        for (u32 at : {3u, 4u, 5u, 6u}) m[at] ^= 1, CHECK(!to.take(m, size)), m[at] ^= 1;
        to.open = false, CHECK(!to.take(m, size)), to.open = true;
        CHECK(!to.heard && to.take(m, size) && to.number == 5);
    }
}

// Messages of many parts about any of 3,000 slots.
void parts()
{
    static unsigned char says[kMany];
    for (u32 rows : {0u, 1u, 34u, 35u, 304u, kMany}) {
        std::memset(says, 0, sizeof says);
        for (u32 n = 0; n < rows; ++n) says[kMany - 1 - n * (kMany / (rows ? rows : 1))] = static_cast<unsigned char>(1 + n % 255);
        Link link;
        send(link, kWant, says, kMany, 0, 7);
        CHECK(link.size() == (rows ? (rows + contract::kPartRows - 1) / contract::kPartRows : 1));
        const auto is_whole = [&](const Heard& to) {
            for (u32 k = 0; k < kMany; ++k) CHECK(to.says[k] == says[k] && (!says[k] || to.crcs[k] == crc_of(k)));
        };
        // One part lost, or two in the wrong order: nothing is taken until the message comes again whole.
        for (u32 lost = 0; lost < link.size(); ++lost) {
            Heard to{0, kMany};
            for (u32 n = 0; n < link.size(); ++n) CHECK(n == lost || !to.take(link[n].bytes, link[n].size));
            CHECK(!to.heard);
            for (u32 n = 0; n < link.size(); ++n) CHECK(to.take(link[n].bytes, link[n].size) == (n + 1 == link.size()));
            is_whole(to);
        }
        // A newer set begins between two parts: the older one is given up, and what it named is left out.
        if (link.size() > 1) {
            Heard to{0, kMany};
            const unsigned char one[kMany] = {1};
            Link newer;
            send(newer, kWant, one, kMany, 0, 8);
            to.take(link[0].bytes, link[0].size);
            CHECK(to.take(newer[0].bytes, newer[0].size) && to.number == 8);
            for (u32 n = 0; n < link.size(); ++n) CHECK(!to.take(link[n].bytes, link[n].size));
            CHECK(to.heard == 1 && to.says[0] == 1 && !to.says[kMany - 1]);
        }
        if (link.size() > 2) {
            // The rest of another set with as many rows doesn't complete this one, nor does a part that comes again in
            // place of the one after it.
            Heard mixed{0, kMany}, twice{0, kMany};
            Link later;
            send(later, kWant, says, kMany, 0, 8);
            for (u32 n = 0; n < link.size(); ++n) {
                const Message& m = n ? later[n] : link[0];
                CHECK(!mixed.take(m.bytes, m.size));
                const Message& again = link[n == 2 && link.size() > 3 ? 1 : n];
                CHECK(!twice.take(again.bytes, again.size) || link.size() == 3);
            }
        }
        // A processor with fewer slots takes the rows about its own.
        Heard few{0, 10};
        for (const Message& m : link) few.take(m.bytes, m.size);
        CHECK(few.heard == 1);
        for (u32 k = 0; k < 10; ++k) CHECK(few.says[k] == says[k]);
        for (u32 k = 10; k < kMany; ++k) CHECK(!few.say[k]);
    }
    // The GUI processor has more slots, for machines that aren't here: a crash blamed on the last of the others' counts.
    std::memset(says, 0, sizeof says);
    says[9] = contract::kBlamed;
    for (u32 k = 10; k < kMany; ++k) says[k] = contract::kWanted;
    Link link;
    send(link, kWant, says, kMany, 0, 9);
    Heard few{0, 10};
    for (const Message& m : link) few.take(m.bytes, m.size);
    CHECK(few.heard == 1 && few.says[9] == contract::kBlamed && few.crcs[9] == crc_of(9));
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
    loader::slots[0].machine = &pool, loader::slots[0].l2 = 1;
    loader::slots[1].made = &made, loader::slots[1].l2 = 1;
    loader::slots[2].extension = &extension;
    loader::slots[3].reason = 23, loader::slots[3].machine = &pool;
    for (u32 turn = 0; turn < 1000; ++turn) {
        for (u32 twice = 0; twice < 2; ++twice) {
            CHECK(workSlot(0, true) == kActive);
            CHECK(workSlot(1, true) == kActive && loader::slots[1].running);
            CHECK(workSlot(2, true) == kActive);
            CHECK(workSlot(3, true) == 23);
        }
        for (u32 twice = 0; twice < 2; ++twice) {
            CHECK(workSlot(0, false) == kResting && !loader::slots[0].active);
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
    CHECK(workSlot(4, true) == 25 && workSlot(4, true) == 25 && loads == 5);
    CHECK(workSlot(4, false) == kResting);
    refusal = 0;
    CHECK(workSlot(4, true) == kActive && loads == 6);
    CHECK(extensions_started == 1 && blobs[0] == 1 && blobs[1] == 1 && !blobs[3]);
}

int main(int argc, char** argv)
{
    if (argc != 2) return 2;
    if (!std::strcmp(argv[1], "cases")) cases();
    else if (!std::strcmp(argv[1], "parts")) parts();
    else if (!std::strcmp(argv[1], "many")) many();
    else slots();
    std::puts("ok");
}
