// The l2_loader capability's device code (l2_loader.cpp, l2_loader.hpp) on the BF707 Functional-Sim, with the
// records tooling/l2_loader.py writes for five synthetic blobs (blobs.s), in the DSP board's role and then the GUI
// board's (tests/test_l2_loader.py). Stock is not loaded: the probe sets the stock words the loader reads (the
// role byte, the block flag, the voice pool, the engine and effect words) and stands in for stock's job queue
// (sdk_l2_post) and for the background worker (drive: steps, flipping the block flag on each wait).
// The functional simulator has no cache: the flush instructions run, but whether they come before the words is
// the host test's (tests/fixtures/l2_loader.cpp: no word names the arena before every written line is flushed).
// Output: 0xf2000001, then the values tests/test_l2_loader.py names, in order.
#include "l2_loader.hpp"

namespace ll = opxy::platform::l2_loader;
typedef unsigned u32;
typedef unsigned char u8;
#define V(a) (*(volatile u32*)(a))
#define VB(a) (*(volatile u8*)(a))

extern "C" {
void sdk_l2_request(u32 track, u32 number, u32 from) __asm__("sdk_l2_request");
u32 sdk_l2_step() __asm__("sdk_l2_step");
void sdk_l2_note() __asm__("sdk_l2_note");
void sdk_l2_tick() __asm__("sdk_l2_tick");
extern ll::State sdk_l2_state __asm__("sdk_l2_state");
extern u32 sdk_l2_post __asm__("sdk_l2_post");
extern u32 sim_bss_start[] __asm__("__sim_bss_start");
extern u32 sim_bss_end[] __asm__("__sim_bss_end");
#define MACHINE(x) int x(int) __asm__(#x); extern volatile u32 x##_word __asm__(#x "_word"); \
    extern u32 x##_table[] __asm__(#x "_table");
MACHINE(blob_a) MACHINE(blob_b) MACHINE(blob_e) MACHINE(blob_c) MACHINE(blob_d)
unsigned sim_probe(unsigned* out) __asm__("sim_probe") __attribute__((section(".text.sim_probe")));
}

namespace {
const u32 kRole = 0x86c05ca4, kFlag = 0x84038a1c, kBenchmarkCall = 0x8d57c87e;
const u32 kVoices = 0x84c69838, kEngines = 0x11b01d48, kRequested = 0x84042700, kCurrent = 0x8404cb38;
const u32 kRecords = 0x08034f3c, kRecordBytes = 0x2c;
u32 posts;
void fake_post(void*, u32, void (*)(void*), u32) { ++posts; }
// The background worker: steps until done; on each wait the audio task runs a block (the flag flips).
u32 drive() {
    sdk_l2_state.pending = 0;
    u32 flips = 0;
    for (u32 guard = 0; guard < 4096; ++guard) {
        const u32 r = sdk_l2_step();
        if (r == ll::kDone) return flips;
        if (r == ll::kWait) { V(kFlag) ^= 0x1000; ++flips; }
    }
    return 0xffffffff;
}
int call(volatile u32& word, int x) { return reinterpret_cast<int (*)(int)>(word)(x); }
// The DDR original made wrong: its code returns at once (RTS; RTS) and its table's first word changes. A call that
// still returns x + the table's value runs the arena copy and reads the copied table.
void poison(int (*f)(int), u32* table) {
    volatile unsigned short* code = reinterpret_cast<volatile unsigned short*>(f);
    code[0] = 0x0010; code[1] = 0x0010;
    *reinterpret_cast<volatile u32*>(table) = 0x5555;
}
u32 record(u32 metric) { return V(kRecords + kRecordBytes * metric + 16); }
}

unsigned sim_probe(unsigned* out) {
    for (volatile u32* p = sim_bss_start; p < sim_bss_end; ++p) *p = 0;
    VB(kRole) = 0; V(kFlag) = 0;
    for (u32 v = 0; v < 27; ++v) V(kVoices + 4 * v) = 0;
    for (u32 t = 0; t < 8; ++t) V(kEngines + 4 * t) = 0;
    for (u32 t = 0; t < 16; ++t) { V(kRequested + 4 * t) = 0; V(kCurrent + 4 * t) = 0; }
    sdk_l2_post = reinterpret_cast<u32>(&fake_post);
    u32 w = 0;
    out[w++] = 0xf2000001;
    // The DSP board (role 0).
    out[w++] = call(blob_a_word, 3);                                     // 1: from DDR
    sdk_l2_request(0, 40, 0);
    out[w++] = posts;                                                    // 2: one job posted
    out[w++] = drive();                                                  // 3: flips while loading
    out[w++] = blob_a_word;                                              // 4: in the arena
    poison(blob_a, blob_a_table);
    out[w++] = call(blob_a_word, 3);                                     // 5: the copy, with its copied table
    // Switch track 0 to b. b fits beside a, so a stays loaded (nothing is evicted without need) and still runs.
    sdk_l2_request(0, 41, 0);
    out[w++] = drive();                                                  // 6: flips: none
    out[w++] = blob_a_word;                                              // 7: still a's copy
    out[w++] = call(blob_a_word, 3);                                     // 8: the copy: 3 + a's value
    out[w++] = blob_b_word;                                              // 9: in the arena
    poison(blob_b, blob_b_table);
    out[w++] = call(blob_b_word, 10);                                    // 10
    sdk_l2_request(14, 72, 0);                                           // a send effect
    drive();
    out[w++] = blob_e_word;                                              // 11
    poison(blob_e, blob_e_table);
    out[w++] = call(blob_e_word, 5);                                     // 12
    // A change the hook did not see: track 2's engine word names c; the second tick requests it.
    // Stock's words agree with the requests so far (track 0 b, send 14 e); only track 2 differs.
    V(kEngines) = 41; V(kRequested + 4 * 14) = 72;
    const u32 p0 = posts;
    V(kEngines + 8) = 42;
    sdk_l2_tick();
    out[w++] = sdk_l2_state.wanted[2];                                   // 13: not yet (one tick)
    sdk_l2_tick();
    out[w++] = sdk_l2_state.wanted[2];                                   // 14: 42
    out[w++] = posts - p0;                                               // 15: one job
    drive();
    out[w++] = blob_c_word;                                              // 16: in the arena
    // Track 2 leaves c, track 3 selects d: d does not fit beside c, so c is evicted. Its word goes back to DDR and
    // its space is written only after two block flips.
    sdk_l2_request(2, 41, 0);
    sdk_l2_request(3, 43, 0);
    out[w++] = drive();                                                  // 17: flips: at least 2
    out[w++] = blob_d_word;                                              // 18: in the arena
    out[w++] = blob_c_word;                                              // 19: c's DDR original
    // The GUI board (role 1): no request but the benchmark's, no tick, no job.
    VB(kRole) = 1;
    const u32 p1 = posts;
    sdk_l2_request(4, 40, 0);
    V(kEngines + 20) = 40;
    sdk_l2_tick(); sdk_l2_tick();
    out[w++] = sdk_l2_state.wanted[4];                                   // 20: unchanged
    out[w++] = sdk_l2_state.wanted[5];                                   // 21: unchanged
    // The benchmark selects c on track 1: a synchronous load. c does not fit beside d, so d is evicted, and with no
    // block flips (the probe's audio does not run) its drain completes by the forced path.
    sdk_l2_request(1, 42, kBenchmarkCall);
    out[w++] = posts - p1;                                               // 22: nothing posted
    out[w++] = blob_c_word;                                              // 23: in the arena
    out[w++] = blob_d_word;                                              // 24: d's DDR original
    out[w++] = sdk_l2_state.count.forced;                                // 25: at least 1
    poison(blob_c, blob_c_table);
    out[w++] = call(blob_c_word, 7);                                     // 26
    sdk_l2_note();
    out[w++] = record(19);                                               // 27: state 1 (from the arena), encoded
    out[w++] = record(1);                                                // 28: role + 1 = 2, encoded
    out[w++] = record(0);                                                // 29: the note's calls: 1, encoded
    out[w++] = sdk_l2_state.count.loads;                                 // 30
    out[w++] = sdk_l2_state.count.evictions;                             // 31
    return w;
}
