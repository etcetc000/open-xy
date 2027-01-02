#include <cstdlib>
#include <cstring>
#include <Benchmark.cpp>

extern "C" const char unfamiliar_engine_id[];

namespace {
Test stock_tests[9];
unsigned calls, available = 1, lose_after_stock;
void need(bool value) { if (!value) std::abort(); }
u32 records[35][11], resets, exports;
opxy::benchmark::Stats result;
opxy::benchmark::Stats measured_callback() { return result; }
void reset_records() { ++resets; std::memset(records, 0, sizeof(records)); }
void export_records(u32 blocks) { need(blocks == 1500); ++exports; }
void benchmark_one(void* controller, const Test* test, u32 index, u32 total) {
    need(controller == static_cast<void*>(stock_audio_engine));
    need(index == calls && total == 9 + available);
    auto& clock = opxy::benchmark::synth_clock;
    if (calls < 9) {
        need(test == &stock_tests[calls]);
        need(!clock.engine && !clock.voice);
    }
    else {
        need(clock.engine == unfamiliar_engine_id && !clock.voice);
        for (u32 b = 0; b < 1500; ++b) {
            const auto time = clock.read();
            need(time.playing && time.bpm_x10 == 1200 && time.ticks96 == b * 1024u / 3675u);
        }
        need(std::strcmp(test->name, "unfamiliar") == 0);
        need(test->engine == static_cast<u32>(reinterpret_cast<Address>(unfamiliar_engine_id)));
        need(test->setup == 19 && test->parameter == 0x40000000);
    }
    ++calls;
}
}

extern "C" {
unsigned char stock_audio_engine[1] = {};
const char unfamiliar_engine_id[] = "engine";
int unfamiliar_ready() { return available && !(lose_after_stock && calls >= 9); }
}

// One synth's record (MachineRecord.hpp) and its standard run, as the selection lists it.
static const Run unfamiliar_runs[] = {{"unfamiliar", unfamiliar_engine_id, unfamiliar_ready, nullptr, 5, nullptr, 0}};
static const NamedRecord unfamiliar_record = {{
    opxy::platform::machine_kind::kSynth, nullptr, nullptr, unfamiliar_ready, nullptr, nullptr, unfamiliar_engine_id,
    nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
    nullptr,
    unfamiliar_runs, 1}, nullptr, nullptr};
const NamedRecord* const sdk_machine_records[] = {&unfamiliar_record};
const u32 sdk_machine_record_count = 1;

namespace opxy { namespace platform {
Address host_stock_address(Address address) {
    if (address == 0x8c0c7908) return reinterpret_cast<Address>(reset_records);
    if (address == 0x8c0c796c) return reinterpret_cast<Address>(export_records);
    if (address >= 0x08034f3c && address < 0x08034f3c + sizeof(records))
        return reinterpret_cast<Address>(records) + address - 0x08034f3c;
    if (address == 0x8409f3b4) return reinterpret_cast<Address>(stock_tests);
    if (address == 0x8d57c848) return reinterpret_cast<Address>(benchmark_one);
    need(false);
    return 0;
}
}}

int main() {
    sdk_benchmark_run(); need(calls == 10);
    need(!opxy::benchmark::synth_clock.engine);
    calls = 0; sdk_benchmark_run(); need(calls == 10);
    calls = 0; available = 0;
    sdk_benchmark_run(); need(calls == 9);
    calls = 0; available = 1; lose_after_stock = 1;
    sdk_benchmark_run(); need(calls == 9);
    // Publish the callback's exact 64-bit accumulator in the selected record;
    // zero every unrelated record, including those from the preceding synth.
    const Run effect = {"effect", 0, 0, measured_callback, 7, nullptr, 0};
    result = {300, 100, 0xfffffff0u, 2, 1500, 1};
    std::memset(records, 0xff, sizeof(records));
    callback_report(effect);
    need(resets == 1 && exports == 1);
    need(records[7][4] == 300 && records[7][5] == 0 && records[7][6] == 100);
    need(records[7][8] == 0xfffffff0u && records[7][9] == 2 && records[7][10] == 1500);
    need(records[3][8] == 0 && records[5][10] == 0);
    result.audible = 0;
    callback_report(effect);
    need(records[7][10] == 0 && exports == 2);
    result.audible = 1; result.count = 1499;
    callback_report(effect);
    need(records[7][10] == 0 && exports == 3);
}
