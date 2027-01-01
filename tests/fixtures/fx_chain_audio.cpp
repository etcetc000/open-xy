// Host check of FX chain's second slots with stand-in effects (test_fx_chain.py).
#include "FxChainAudio.cpp"
#include <cstdio>
#include <cstdlib>
using namespace opxy;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)

static volatile i32 heard[2][58];
static i32 row_seen, new_choice;
volatile i32* sdkFxChainHeard(u32 send) { return heard[send]; }

// Outputs the previous block's input times its gain; each has its own Dry control, as Ping Pong (word 3) and Halo (word 7) do.
struct Small { const void* const* vtable; i32 gain, started, last; };
static void process(void* o, i32* l, i32* r, const i32*) {
    Small& s = *static_cast<Small*>(o);
    CHECK(s.started);
    row_seen = heard[0][36];
    if (new_choice) heard[0][36] = new_choice;
    const i32 in = l[0];
    for (u32 i = 0; i < block_frames; ++i) l[i] = r[i] = s.last * s.gain;
    s.last = in;
}
template <u32 Word> i32 dry_word(void*, const i32* p) { return p[Word]; }
template <u32 Word> struct Table { static const void* const methods[8]; };
template <u32 Word> const void* const Table<Word>::methods[8] = {
    nullptr, nullptr, nullptr, nullptr, reinterpret_cast<const void*>(&process), nullptr, nullptr,
    reinterpret_cast<const void*>(&dry_word<Word>)};
static int built[2], starts;
static bool loading;
bool sdkLoadEffectWaits(u32 effect) { return loading && effect == 62; }
static void* make(void* storage, const void* const* table, i32 gain) {
    for (u32 i = 0; i < 480; ++i) CHECK(!static_cast<unsigned char*>(storage)[i]);  // cleared, as stock's slot is
    Small* s = static_cast<Small*>(storage);
    s->vtable = table, s->gain = gain;
    return s;
}
static void* small_factory(void* s) { ++built[0]; return make(s, Table<3>::methods, 2); }
static void* other_factory(void* s) { ++built[1]; return make(s, Table<7>::methods, 3); }
using Factory = void* (*)(void*);
void* (*sdkFxChainFactory(u32 effect))(void*) {
    return effect == 0 ? Factory(small_factory) : effect == 62 ? Factory(other_factory) : nullptr;  // 0 is stock's delay
}

static void first_process(void*, i32* l, i32* r, const i32*) { for (u32 i = 0; i < block_frames; ++i) l[i] += 1, r[i] += 1; }
static const void* const first_table[8] = {nullptr, nullptr, nullptr, nullptr, reinterpret_cast<const void*>(&first_process)};
static void other_process(void*, i32* l, i32* r, const i32*) { for (u32 i = 0; i < block_frames; ++i) l[i] += 5, r[i] += 5; }
static const void* const other_table[8] = {nullptr, nullptr, nullptr, nullptr, reinterpret_cast<const void*>(&other_process)};
struct First { const void* const* vtable; } firsts[3] = {{first_table}, {first_table}, {first_table}};
static bool stale[2] = {true, true};
u32 sdkFxChainSend(const void* o) { return o == &firsts[0] ? 0 : o == &firsts[1] ? 1 : 2; }
bool sdkFxChainStale(u32 send) { const bool s = stale[send]; stale[send] = false; return s; }
u32 sdkFxChainStart(u32 send, void* o) { ++starts; static_cast<Small*>(o)->started = 1; return 100 + send; }

static bool fading;
static i32 block(u32 which, i32 in) {
    i32 l[block_frames], r[block_frames];
    for (u32 i = 0; i < block_frames; ++i) l[i] = r[i] = in;
#ifdef OPXY_FX_CHAIN_IDLE
    if (which < 2) sdkFxChainHold(which);  // the SDK asks before every block
#endif
    sdkFxChainProcess(&firsts[which], l, r, nullptr);
    if (!fading) for (u32 i = 1; i < block_frames; ++i) CHECK(l[i] == l[0] && r[i] == l[0]);
    return l[0];
}
/// Gives a send's second slot an effect and lets the change finish, in silence.
static void put(u32 send, const fx_chain::Slot& slot) {
    fx_chain::publish([](u32 id, i32 v) { CHECK(sdkFxChainTake(id, v)); }, send, slot, 9);
    fading = true;
    for (u32 i = 0; i < 20; ++i) block(send, 0);
    fading = false;
}
/// What SendFx.cpp waits for: the first effect's hold with the second's.
static u32 chained(u32 send, u32 first) { return fx_chain::chainedHold(first, sdkFxChainHold(send)); }

int main() {
    CHECK(block(0, 10) == 11 && block(1, 10) == 11 && !starts);  // both second slots start empty
    CHECK(chained(0, 50) == 50);
    fx_chain::Slot first = {0, 0, {}, false}, second = {62, 0, {}, false};
    first.values[3] = second.values[7] = q31::maximum;
    put(0, first), put(1, second);
    for (auto& f : firsts) f.vtable = first_table;
    block(0, 0), block(1, 0);
    reinterpret_cast<Small*>(seconds[0].storage)->last = reinterpret_cast<Small*>(seconds[1].storage)->last = 0;
    CHECK(block(0, 10) == 11);                       // first effect at full level, nothing from the second yet
    CHECK(block(0, 0) == 1 + 11 * 2);                // then its result on top
    CHECK(block(1, 20) == 21 && block(1, 0) == 1 + 21 * 3);  // the other send has its own effect and state
    CHECK(block(2, 5) == 6);                         // an effect in neither send is left alone
    CHECK(built[0] == 1 && built[1] == 1 && starts == 2);
    heard[0][36] = 11, heard[0][47] = 22;             // each effect has its own shift row
    block(0, 0); CHECK(row_seen == 22 && heard[0][36] == 11);
    new_choice = 33; block(0, 0); CHECK(heard[0][36] == 33);  // the first effect's changed meanwhile
    new_choice = 0; block(0, 0);
    block(0, 500);
    firsts[0].vtable = other_table;                  // stock put another first effect in the slot
    CHECK(block(0, 0) == 5 + 501 * 2);               // the second one's tail rings on
    CHECK(built[0] == 1);
    firsts[0].vtable = first_table;
    block(0, 500);
    stale[0] = true;                                 // an engine reset
    CHECK(block(0, 0) == 1);                         // no leftover from the block of 500
    CHECK(built[0] == 2 && built[1] == 1);           // the other send is untouched
    CHECK(chained(0, 50) == 150 && chained(1, 50) == 151);
    CHECK(chained(0, fx_chain::endless) == fx_chain::endless);
    // The link: a complete group changes one send, after a fade; anything else changes nothing.
    u32 ids[10], count = 0; i32 words[10];
    const auto record = [&](u32 id, i32 v) { ids[count] = id, words[count++] = v; };
    const auto deliver = [&](u32 skip) { for (u32 i = 0; i < 10; ++i) if (i != skip) CHECK(sdkFxChainTake(ids[i], words[i])); };
    CHECK(!sdkFxChainTake(3, 5) && !sdkFxChainTake(230, 5) && !sdkFxChainTake(250, 5));
    fx_chain::Slot want = {62, 0, {}, false};
    want.values[7] = q31::maximum;                   // the second stand-in's Dry
    fx_chain::publish(record, 0, want, 1);
    CHECK(count == 10);
    const int before = built[1];
    for (u32 skip = 0; skip < 10; ++skip) { deliver(skip); chained(0, 50); }
    CHECK(chained(0, 50) == 150);              // no partial group was taken
    words[5] = -1; deliver(10); CHECK(chained(0, 50) == 150); words[5] = 0;
    block(0, 1 << 24);
    deliver(10);
    CHECK(chained(0, 50) == fx_chain::endless);  // awake until it has changed
    fading = true;
    for (u32 i = 0; i < fx_chain::fade_blocks; ++i) { block(0, 0); CHECK(built[1] == before); }
    for (u32 i = 0; i < fx_chain::fade_blocks; ++i) block(0, 0);
    fading = false;
    CHECK(built[1] == before + 1 && chained(0, 50) == 150 && chained(1, 50) == 151);
    block(0, 0);
    CHECK(block(0, 0) == 1 + 1 * 3);                 // the other effect now, at full level
    want.values[7] = 0, count = 0;                   // a setting alone: no fade, no rebuild
    fx_chain::publish(record, 0, want, 2); deliver(10);
    CHECK(block(0, 0) == 3 && built[1] == before + 1);
    // Parallel: the second effect hears the bus, the first one's output stays whole at any Dry, and nothing is rebuilt.
    want.parallel = true, count = 0;
    fx_chain::publish(record, 0, want, 2); deliver(10);
    fading = true;
    i32 last = block(0, 1 << 20);
    for (u32 i = 0; i < 12; ++i) last = block(0, 1 << 20);
    CHECK(seconds[0].blend == fx_chain::fade_blocks && last > (1 << 22) - 64 && last <= (1 << 22) + 1);
    block(0, 0), block(0, 0);
    fading = false;
    CHECK(block(0, 10) == 11 && block(0, 0) == 1 + 10 * 3);   // 10, not the first effect's 11
    CHECK(block(0, 0) == 1 && built[1] == before + 1 && chained(0, 50) == 150);
    CHECK(block(1, 0) >= 1);                                  // the other send stays in series
    CHECK(!seconds[1].blend);
    want.effect = 0, want.epoch = 7, count = 0;               // another effect takes over in parallel at once
    fx_chain::publish(record, 0, want, 3); deliver(10);
    fading = true; for (u32 i = 0; i < 20; ++i) block(0, 0); fading = false;
    CHECK(seconds[0].blend == fx_chain::fade_blocks && block(0, 10) == 11 && block(0, 0) == 1 + 10 * 2);
    want.effect = 62, want.epoch = 0, count = 0;
    fx_chain::publish(record, 0, want, 4); deliver(10);
    fading = true; for (u32 i = 0; i < 20; ++i) block(0, 0);
    want.parallel = false, count = 0;                         // and back, without a jump
    fx_chain::publish(record, 0, want, 5); deliver(10);
    i32 held_level = 0;
    for (u32 i = 0; i < 20; ++i) held_level = block(0, 0);
    fading = false;
    CHECK(!seconds[0].blend && held_level == 3);
    const int rebuilt = built[1];
    CHECK(fx_chain::firstLevel(0, 0) == 0 && fx_chain::firstLevel(5, 0) == 5 && fx_chain::firstLevel(-5, 0) == 0);
    CHECK(fx_chain::firstLevel(0, 8) == q31::maximum && fx_chain::firstLevel(q31::maximum, 4) == q31::maximum);
    i32 level_in[block_frames], level_out[block_frames];
    for (u32 i = 0; i < block_frames; ++i) level_in[i] = 1 << 30, level_out[i] = 0;
    fx_chain::mixRamp(level_in, level_out, 0, q31::maximum / 8);
    CHECK(level_out[0] == 0 && level_out[block_frames - 1] < 1 << 27);
    for (u32 i = 1; i < block_frames; ++i) CHECK(level_out[i] > level_out[i - 1]);
    // Parallel without a second effect: the first one's output alone, and an effect then starts in parallel.
    want.effect = fx_chain::empty, want.parallel = true, count = 0;
    fx_chain::publish(record, 0, want, 8); deliver(10);
    fading = true; for (u32 i = 0; i < 20; ++i) block(0, 0);
    fading = false; CHECK(block(0, 10) == 11 && block(0, 0) == 1);
    want.parallel = false, count = 0;
    // An effect from a file: until the loader has it the position is empty, and then it is built, once.
    want.effect = 0, count = 0;
    fx_chain::publish(record, 0, want, 6); deliver(10);
    fading = true; for (u32 i = 0; i < 20; ++i) block(0, 0);
    CHECK(sdkFxChainUses(0) == fx_chain::Built && sdkFxChainUses(62) == fx_chain::Built);  // 62 is the other send's
    loading = true, want.effect = 62, count = 0;
    const int before_load = built[1], started = starts;
    fx_chain::publish(record, 0, want, 7); deliver(10);
    for (u32 i = 0; i < 20; ++i) block(0, 0);
    fading = false;
    CHECK(built[1] == before_load && starts == started && !seconds[0].object && block(0, 10) == 11);
    CHECK(chained(0, 50) == 50);                              // the send can idle while it waits
    Second other = seconds[1]; seconds[1].object = nullptr, seconds[1].next.effect = fx_chain::empty;
    CHECK(sdkFxChainUses(62) == fx_chain::Requested && sdkFxChainUses(0) == fx_chain::Unused);
    seconds[1].object = other.object, seconds[1].next = other.next;
    loading = false; CHECK(chained(0, 50) == fx_chain::endless);
    fading = true; for (u32 i = 0; i < 20; ++i) block(0, 0);
    fading = false;
    CHECK(built[1] == before_load + 1 && starts == started + 1 && seconds[0].object && block(0, 0) == 3);
    want.epoch = 1, count = 0;                       // a cleared tail: the same effect afresh
    fx_chain::publish(record, 0, want, 3); deliver(10);
    fading = true; for (u32 i = 0; i < 20; ++i) block(0, 0); fading = false;
    CHECK(built[1] == rebuilt + 2);
    want.effect = fx_chain::empty, count = 0;        // empty: the first effect alone
    fx_chain::publish(record, 0, want, 4); deliver(10);
    fading = true; for (u32 i = 0; i < 20; ++i) block(0, 0); fading = false;
    CHECK(block(0, 7) == 8 && chained(0, 50) == 50);
    i32 ramp_in[block_frames], ramp[block_frames];
    for (u32 i = 0; i < block_frames; ++i) ramp_in[i] = 0, ramp[i] = 1 << 30;
    fx_chain::fade(ramp_in, ramp, 8, 7);
    CHECK(ramp[0] > (1 << 30) - 64);
    for (u32 i = 1; i < block_frames; ++i) CHECK(ramp[i] < ramp[i - 1] && ramp[i - 1] - ramp[i] < 1 << 22);
    i32 in[block_frames], out[block_frames];
    for (u32 i = 0; i < block_frames; ++i) in[i] = 1 << 20, out[i] = 7;
    fx_chain::mix(in, out, 0);
    CHECK(out[9] == 7);
    fx_chain::mix(in, out, 1 << 30);                 // half
    CHECK(out[9] >= 7 + (1 << 19) - 1 && out[9] <= 7 + (1 << 19));
    CHECK(fx_chain::add(q31::maximum, 5) == q31::maximum && fx_chain::add(-q31::maximum, -5) == -q31::maximum - 1);
    std::puts("ok");
}
