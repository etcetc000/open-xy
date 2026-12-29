// A machine's own page comes as soon as its part is here (LoadFollow.hpp "start placed"), and a page that has to wait stays empty for a
// third of a second (LoadPages.hpp "page wait"). Run by tests/test_loadable_placed.py.
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#pragma GCC diagnostic ignored "-Wunused-function"
#include "LoadWanted.hpp"

typedef opxy::u32 u32;
namespace contract = opxy::platform::contract;
void check(bool ok, int line, const char* what)
{
    if (ok) return;
    std::printf("line %d: %s\n", line, what);
    std::exit(1);
}
#define CHECK(x) check(x, __LINE__, #x)
namespace opxy { namespace platform { void barrier() {} } }

struct Slot {
    const char* id;
    u32 pool, reason, refused, l2Entry;
    bool placed, active, leaving, away;
};
const u32 kSlots = 8;
Slot slots[kSlots];
u32 slot_count = kSlots;
u32 live[kSlots] = {0, 1, 2, 3, 4, 5, 6, 7}, live_count = kSlots;
struct { const void* record; } displays[kSlots];
u32 why(const Slot& s) { return s.reason ? s.reason : s.refused; }
u32 now = 100000, started, lines;
u32 sdk_voice_ticks() { return now; }
bool status_due;
const char* activateGui(u32 k)
{
    CHECK(slots[k].away && !slots[k].active);  // a job that waits for both roles never sees it as there
    slots[k].active = true, ++started;
    return nullptr;
}
template <class T> u32 put(u32 at, T) { return at; }
template <class T, class V> u32 put(u32 at, T, V) { return at; }
void emit(u32) { ++lines; }
const u32 kTicksPerSecond = 3049;
#include "placed.inc"

int main()
{
    for (Slot& s : slots) s = Slot{"", contract::Engines, 0, 0, 0, true, false, false, false};
    slots[1].pool = contract::Effects;
    slots[2].pool = contract::Extensions, slots[3].pool = contract::Players;
    slots[4].placed = false, slots[5].leaving = true, slots[6].reason = 23, slots[7].refused = 17;
    startPlaced();
    for (u32 k = 0; k < kSlots; ++k) CHECK(slots[k].active == (k < 2) && slots[k].away == (k < 2));
    CHECK(started == 2 && lines == 2 && status_due);
    startPlaced(), CHECK(started == 2);
    slots[0].away = false, startPlaced(), CHECK(!slots[0].away);  // the audio role's answer stands
    slots[4].placed = true, startPlaced(), CHECK(slots[4].active && started == 3);

    // A frame every 50 ticks: empty for a third of a second, then the text stays.
    for (u32 k : {0u, 3u}) {
        u32 empty = 0, text = 0;
        for (u32 frame = 0; frame < 60; ++frame, now += 50) {
            if (page_wait.quiet(k, now)) ++empty, CHECK(!text);
            else ++text;
        }
        CHECK(empty == 21 && text == 39);
    }
    now += 20, CHECK(!page_wait.quiet(3, now) && page_wait.quiet(4, now));  // another page's wait is its own
    now += 5000, CHECK(page_wait.quiet(4, now));                            // so is a later one of the same page
    std::puts("ok");
}
