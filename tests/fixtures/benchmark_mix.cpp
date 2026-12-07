// The diagnostic runner with the mixed workload (benchmark_mix.hpp): six synths and an
// effect. After the machines' runs, every synth alone and then the groups the host lists
// (tooling/benchmark.py mix_groups) render together, each report with the whole and each
// member's share; a member that is not registered leaves its groups' reports empty. It
// then prints the groups it would run for 0..30 synths, which the host test compares.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#define OPXY_BENCHMARK_MIX 1
#define OPXY_ENGINE_RECORDS 0x080394fcu
#define OPXY_ENGINE_LIMIT 256
#include <benchmark.cpp>

namespace {
const u32 kSynthCount = 6;
Test stock_tests[9];
unsigned calls, expected_total, ready[kSynthCount] = {1, 1, 1, 1, 1, 1};
void need(bool value) { if (!value) std::abort(); }
u32 records[35][11], resets, exports, clock_value, pitch[64];
// Each report's records, as stock sent them: the whole (3) and five shares (10-14).
u32 sent[64][6][11];
// Engine records, 48 bytes each: the factory a pointer at the start, as stock's word 0.
alignas(8) unsigned char engines[256 * 48];
// What a voice of synth i costs per render, in cycles: every sum is distinct.
const u32 cost[kSynthCount] = {10, 20, 40, 80, 160, 320};
unsigned starts, destroys, renders[kSynthCount], live;
void reset_records() { ++resets; std::memset(records, 0, sizeof(records)); }
void export_records(u32 blocks) {
    need(blocks == 1500 && exports < 64);
    std::memcpy(sent[exports][0], records[3], sizeof(records[3]));
    for (u32 p = 0; p < 5; ++p) std::memcpy(sent[exports][1 + p], records[10 + p], sizeof(records[3]));
    ++exports;
}
void benchmark_one(void* controller, const Test* test, u32 index, u32 total) {
    need(controller == static_cast<void*>(stock_audio_engine));
    need(index == calls && total == expected_total);
    if (calls < 9) need(test == &stock_tests[calls]);
    ++calls;
}
struct Voice { const void* const* vtable; u32 machine, started; };
Voice voices[kSynthCount][256];
int destroy(void* self) { ++destroys; --live; static_cast<Voice*>(self)->started = 0; return 0; }
int start(void* self) { ++starts; ++live; static_cast<Voice*>(self)->started = 1; return 0; }
int render(void* self, i32* output, const i32* parameters) {
    const Voice* voice = static_cast<Voice*>(self);
    need(voice->started && parameters[0] == 0x40000000 && parameters[7] == 0x40000000);
    need(pitch[0] == 42852281u || pitch[0] == 64205876u);
    ++renders[voice->machine];
    clock_value += cost[voice->machine];
    for (u32 i = 0; i < 64; ++i) output[i] = 1;
    return 0;
}
const void* const table[11] = {reinterpret_cast<const void*>(&destroy), reinterpret_cast<const void*>(&destroy),
                               reinterpret_cast<const void*>(&render), nullptr, reinterpret_cast<const void*>(&start)};
template <u32 kMachine> void* factory(u32 index) {
    need(index >= 192 && index < 202);
    voices[kMachine][index] = Voice{table, kMachine, 0};
    return &voices[kMachine][index];
}
template <u32 kMachine> int synth_ready() { return ready[kMachine]; }
const char* engine(u32 number) { return reinterpret_cast<const char*>(static_cast<Address>(number)); }
template <u32 kMachine> void place() {
    void* (*made)(u32) = &factory<kMachine>;
    std::memcpy(engines + (40 + kMachine) * 48, &made, sizeof(made));
}
#define SYNTH(i) {{"synth" #i, engine(40 + i), synth_ready<i>, nullptr, 5, nullptr, 0}}
const Run runs[kSynthCount][1] = {SYNTH(0), SYNTH(1), SYNTH(2), SYNTH(3), SYNTH(4), SYNTH(5)};
MachineRecord synth_record(u32 i) {
    MachineRecord m = {};
    m.kind = opxy::platform::machine_kind::kSynth;
    m.number = engine(40 + i);
    m.runs = runs[i];
    m.run_count = 1;
    return m;
}
MachineRecord machines[kSynthCount + 1] = {synth_record(0), synth_record(1), synth_record(2), synth_record(3),
                                           synth_record(4), synth_record(5), MachineRecord{}};
// The groups the host lists for six synths, by place: each alone, then threes, then fives.
const u32 groups[10][6] = {{1, 0}, {1, 1}, {1, 2}, {1, 3}, {1, 4}, {1, 5},
                           {3, 0, 1, 2}, {3, 3, 4, 5}, {5, 0, 1, 2, 3, 4}, {5, 5, 0, 1, 2, 3}};
}

extern "C" {
unsigned char stock_audio_engine[1] = {};
u32 sdk_benchmark_cycles() { return clock_value; }
}
const MachineRecord* const sdk_machine_records[] = {&machines[0], &machines[1], &machines[2], &machines[3],
                                                    &machines[4], &machines[5], &machines[6]};
const u32 sdk_machine_record_count = kSynthCount + 1;

namespace opxy { namespace platform {
Address host_stock_address(Address address) {
    if (address == 0x8c0c7908) return reinterpret_cast<Address>(reset_records);
    if (address == 0x8c0c796c) return reinterpret_cast<Address>(export_records);
    if (address >= 0x08034f3c && address < 0x08034f3c + sizeof(records))
        return reinterpret_cast<Address>(records) + address - 0x08034f3c;
    if (address >= OPXY_ENGINE_RECORDS && address < OPXY_ENGINE_RECORDS + sizeof(engines))
        return reinterpret_cast<Address>(engines) + address - OPXY_ENGINE_RECORDS;
    if (address == 0x8409f3b4) return reinterpret_cast<Address>(stock_tests);
    if (address == 0x8d57c848) return reinterpret_cast<Address>(benchmark_one);
    if (address == kPitchIncrements) return reinterpret_cast<Address>(pitch);
    need(false);
    return 0;
}
}}

int main() {
    place<0>(); place<1>(); place<2>(); place<3>(); place<4>(); place<5>();
    machines[kSynthCount].kind = opxy::platform::machine_kind::kEffect;  // no runs, never in the mix
    // Stock's nine, each synth's standard run, then the ten mixed reports.
    expected_total = 9 + kSynthCount + 10;
    sdk_benchmark_run();
    need(calls == 9 + kSynthCount && resets == 10 && exports == 10 && live == 0 && starts == destroys);
    u32 members = 0;
    for (u32 g = 0; g < 10; ++g) {
        u32 whole = 0;
        for (u32 p = 0; p < groups[g][0]; ++p) {
            const u32 share = 2 * cost[groups[g][1 + p]];  // two notes each
            const u32* record = sent[g][1 + p];
            need(record[10] == 1500 && record[4] == share && record[6] == share && record[8] == 1500 * share);
            whole += share;
        }
        need(sent[g][0][10] == 1500 && sent[g][0][4] == whole && sent[g][0][6] == whole && sent[g][0][8] == 1500 * whole);
        for (u32 p = groups[g][0]; p < 5; ++p) need(sent[g][1 + p][10] == 0);  // no share past the members
        members += groups[g][0];
    }
    need(starts == 2 * members);
    for (u32 i = 0; i < kSynthCount; ++i) {
        u32 times = 0;
        for (u32 g = 0; g < 10; ++g)
            for (u32 p = 0; p < groups[g][0]; ++p) times += groups[g][1 + p] == i;
        need(renders[i] == 1500 * 2 * times);
    }
    // A synth not registered now: no standard run, and every group with it reports nothing,
    // so the count of reports stays the host's.
    calls = 0; exports = 0; resets = 0; starts = destroys = 0;
    ready[2] = 0;
    expected_total = 9 + kSynthCount - 1 + 10;
    sdk_benchmark_run();
    need(calls == 9 + kSynthCount - 1 && exports == 10 && live == 0 && starts == destroys);
    for (u32 g = 0; g < 10; ++g) {
        bool with = false;
        for (u32 p = 0; p < groups[g][0]; ++p) with |= groups[g][1 + p] == 2;
        need((sent[g][0][10] == 0) == with);
    }
    // One synth makes no mix.
    calls = 0; exports = 0; ready[2] = 1;
    for (u32 i = 1; i < kSynthCount; ++i) machines[i].kind = opxy::platform::machine_kind::kEffect;
    expected_total = 9 + kSynthCount;
    sdk_benchmark_run();
    need(calls == 9 + kSynthCount && exports == 0);
    // The groups for 0..30 synths (at most mix::kSynths of them play), for the host to compare.
    for (u32 count = 0; count <= 30; ++count) {
        const u32 playing = count < mix::kSynths ? count : mix::kSynths;
        std::printf("%u:", count);
        for (u32 g = 0, n = mix::reports(playing); g < n; ++g) {
            u32 places[mix::kParts];
            const u32 size = mix::group(playing, g, places);
            need(size >= 1 && size <= mix::kParts);
            for (u32 p = 0; p < size; ++p) std::printf("%s%u", p ? "," : " ", places[p]);
            std::printf(";");
        }
        u32 past[mix::kParts];
        need(mix::group(playing, mix::reports(playing), past) == 0);
        std::printf("\n");
    }
}
