// The diagnostic runner with a built-in synth and a loaded one (a build with
// --loadable-preload): the loaded synth's run takes its ID and engine number from the
// runtime's slot, and the mixed workload (BenchmarkMix.hpp) plays it after the built-in
// one, alone and together, its factory the slot's. A loaded synth that is not resident has
// no run, and every mixed report with it stays empty, so the count stays the host's. A loaded
// machine of another kind, before it here, has no run and no part in the mix.
#include <cstdlib>
#include <cstring>
#define OPXY_BENCHMARK_MIX 1
#define OPXY_ENGINE_RECORDS 0x080394fcu
#define OPXY_ENGINE_LIMIT 256
#include <Benchmark.cpp>

namespace {
Test stock_tests[9];
unsigned calls, resident = 1, hooked, starts, destroys, renders[2];
void need(bool value) { if (!value) std::abort(); }
u32 records[35][11], resets, exports, clock_value, pitch[64];
u32 sent[8][20][11];
i32 track_words[8][58], amplitude[64];
alignas(8) unsigned char engines[256 * 48];
void reset_records() { ++resets; std::memset(records, 0, sizeof(records)); }
void export_records(u32 blocks) {
    need(blocks == 1500 && exports < 8);
    std::memcpy(sent[exports], records, sizeof(sent[0]));
    ++exports;
}
void benchmark_one(void* controller, const Test* test, u32 index, u32 total) {
    need(controller == static_cast<void*>(stock_audio_engine));
    // Stock's nine, the built-in synth, then with the runtime's hook the loaded one and the
    // mix's three reports (each alone, then both together).
    need(index == calls && total == 9 + 1 + (hooked ? resident + 3 : 0));
    if (calls == 9) need(std::strcmp(test->name, "unfamiliar") == 0);
    if (calls == 10) need(std::strcmp(test->name, "filed") == 0 && test->engine == 77 && test->setup == 19);
    ++calls;
}
// A voice of machine 0 (built in) or 1 (loaded): destroy, render and start, as stock calls them.
struct Voice { const void* const* vtable; u32 machine; };
int destroy(void*) { ++destroys; return 0; }
int start(void*, u32, u32) { ++starts; return 0; }
int render(void* self, i32* output, const i32* parameters) {
    const u32 machine = static_cast<Voice*>(self)->machine;
    ++renders[machine];
    need(parameters[0] == 0x40000000 && parameters[7] == 0x40000000);
    need(pitch[0] == 42852281u || pitch[0] == 64205876u);
    clock_value += machine ? 300 : 100;  // the loaded machine is the heavier
    for (u32 i = 0; i < 64; ++i) output[i] = 1;
    return 0;
}
const void* const table[11] = {reinterpret_cast<const void*>(&destroy), reinterpret_cast<const void*>(&destroy),
                               reinterpret_cast<const void*>(&render), nullptr, reinterpret_cast<const void*>(&start)};
Voice voices[2][256];
void* make(u32 machine, u32 index) {
    need(index >= 192 && index < 196);
    voices[machine][index] = Voice{table, machine};
    return &voices[machine][index];
}
void* unfamiliar_factory(u32 index) { return make(0, index); }
// The runtime's two slots (LoadEntries.hpp benchmarkSlot): an effect, then the synth, measurable only while resident.
void* filed_factory(u32 index) { return make(1, index); }
int filed_slot(u32 slot, const char** id, u32* engine, void* (**factory)(u32)) {
    if (slot > 1) return 0;
    if (!slot) return 3;
    if (!resident) return 2;
    if (id) *id = "filed";
    if (engine) *engine = 77;
    if (factory) *factory = filed_factory;
    return 1;
}
const char* engine_number(u32 number) { return reinterpret_cast<const char*>(static_cast<Address>(number)); }
int unfamiliar_ready() { return 1; }
}

extern "C" {
unsigned char stock_audio_engine[1] = {};
u32 sdk_benchmark_cycles() { return clock_value; }
}

// The built-in synth's record (engine 40) and its standard run.
static const Run unfamiliar_runs[] = {{"unfamiliar", engine_number(40), unfamiliar_ready, nullptr, 5, nullptr, 0}};
static MachineRecord unfamiliar_record() {
    MachineRecord m = {};
    m.kind = opxy::platform::machine_kind::kSynth;
    m.number = engine_number(40);
    m.runs = unfamiliar_runs;
    m.run_count = 1;
    return m;
}
static const MachineRecord unfamiliar = unfamiliar_record();
const MachineRecord* const sdk_machine_records[] = {&unfamiliar};
const u32 sdk_machine_record_count = 1;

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
    if (address >= 0x84eab39c && address < 0x84eab39c + 8 * 0xe8 && (address - 0x84eab39c) % 0xe8 == 0)
        return reinterpret_cast<Address>(track_words[(address - 0x84eab39c) / 0xe8]);
    if (address == 0x11903400) return reinterpret_cast<Address>(amplitude);
    need(false);
    return 0;
}
}}

// A report's whole (record 3) or a member's share (10 + its place), per block.
void need_block(const u32* record, u32 cycles) {
    need(record[10] == 1500 && record[4] == cycles && record[6] == cycles && record[8] == 1500u * cycles);
}

int main() {
    void* (*made)(u32) = &unfamiliar_factory;
    std::memcpy(engines + 40 * 48, &made, sizeof(made));
    // Without the runtime's hook (no preloading build): the built-in synth alone, no mix.
    sdk_benchmark_run();
    need(calls == 10 && resets == 0 && exports == 0 && starts == 0);
    calls = 0; hooked = 1;
    sdk_benchmark_loaded = filed_slot;
    sdk_benchmark_run();
    need(calls == 11 && resets == 3 && exports == 3 && starts == 8 && destroys == 8);
    need(renders[0] == 2 * 1500 * 2 && renders[1] == 2 * 1500 * 2);
    // Two notes each: the built-in one alone, the loaded one alone, then both.
    need_block(sent[0][3], 200); need_block(sent[0][10], 200); need(sent[0][11][10] == 0);
    need_block(sent[1][3], 600); need_block(sent[1][10], 600); need(sent[1][11][10] == 0);
    need_block(sent[2][3], 800); need_block(sent[2][10], 200); need_block(sent[2][11], 600);
    // Not resident: no run for it, and the reports with it stay empty, so the count stays three.
    calls = 0; exports = 0; resident = 0;
    sdk_benchmark_run();
    need(calls == 10 && exports == 3);
    need_block(sent[0][3], 200);
    need(sent[1][3][10] == 0 && sent[2][3][10] == 0 && sent[2][10][10] == 0);
}
