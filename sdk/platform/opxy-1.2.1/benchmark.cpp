// Explicit diagnostic command only; no callbacks added to the audio path. The runs
// come from the selected machines' records (machine_record.hpp), in their order.
#include "stock.hpp"
#include "benchmark.hpp"
#include "machine_record.hpp"
using namespace opxy;
using namespace opxy::platform;

// fast_memory (tooling/data_moves.py) moves the engine object stock's benchmark takes. A build
// with it also links benchmark_moved.cpp, this file compiled again for the moved engine, and the
// benchmark hook enters that copy's sdk_benchmark_run_moved instead (the profile hook's symbols).
#ifdef OPXY_BENCHMARK_MOVED
#define OPXY_BENCHMARK_ENGINE static_cast<void*>(stock_audio_engine)
#define sdk_benchmark_run sdk_benchmark_run_moved
extern "C" {
void sdk_benchmark_run() __asm__("sdk_benchmark_run_moved");
extern const i32* volatile sdk_benchmark_parameters __asm__("sdk_benchmark_parameters");
extern const char* volatile sdk_benchmark_engine __asm__("sdk_benchmark_engine");
}
#else
#define OPXY_BENCHMARK_ENGINE at<void>(0x84c696fc)
extern "C" {
void sdk_benchmark_run() __asm__("sdk_benchmark_run");
// While set, the synth whose engine ID is sdk_benchmark_engine renders with these
// controls (voice.cpp.in); other machines' voices keep their own. The diagnostic runs
// with playback stopped (docs/profiling.md), so no track of that synth is sounding.
const i32* volatile sdk_benchmark_parameters __asm__("sdk_benchmark_parameters") = nullptr;
const char* volatile sdk_benchmark_engine __asm__("sdk_benchmark_engine") = nullptr;
}
#endif

namespace {
struct Test { u32 engine; const char* name; u32 setup; u32 parameter; };
using opxy::benchmark::Run;
using opxy::benchmark::Setting;
using opxy::platform::MachineRecord;
// A build with --sweep: after a synth's standard run (its record's first), one run per
// setting, each control in turn through its positions with the others at their defaults
// (tooling/benchmark.py sweep), then one with every control at the position that ran
// heaviest. A record without defaults has no settings.
const MachineRecord& record(u32 i) { return *sdk_machine_records[i]; }
// The whole-voice timing record (metric 5) a stock run leaves behind until the next
// one clears it: total cycles (high and low words) over the blocks it timed. Its
// average per block is what the run's report encodes, so the host ranks the same way.
// Stock's timing record for a metric: words 4-10 hold maximum, minimum, total and blocks.
volatile u32* timing_record(u32 metric) { return at<volatile u32>(0x08034f3c + 0x2c * metric); }
u32 whole_voice_average() {
    volatile u32* record = timing_record(5);
    const u32 count = record[10];
    if (!count) return 0;
    if (record[9]) return 0xffffffffu;  // beyond 2^32 cycles: heavier than any that fit
    return record[8] / count;
}
// 0x8d57c848: stock benchmark-one(controller, record, index, total).
// It sets knobs 0..3 to midpoint, holds note 60/velocity 127 for 1000
// 64-sample blocks, releases for 500, and emits one 120-byte report.
void run(const Test* test, u32 index, u32 total) {
    stock<void(void*, const Test*, u32, u32)>(0x8d57c848)(OPXY_BENCHMARK_ENGINE, test, index, total);
}
}

#ifndef OPXY_BENCHMARK_MOVED
namespace opxy { namespace benchmark {
void* allocate(u32 bytes) {
    if (!bytes || bytes > 4u * 1024u * 1024u) return nullptr;
    const u32 heap = 0x08036aa4;
    stock<void(u32, i32)>(0x8c03e6f4)(word(heap), -1);
    void* block = stock<void*(u32, u32)>(0x8c048788)(word(heap + 4), bytes);
    stock<void(u32, u32, u32, u32)>(0x8c03e9c8)(word(heap), 0, 0, 0);
    return block;
}
void release(void* block) { stock<void(void*)>(0x8d4d2910)(block); }
}}
#endif

// Existing diagnostics own these local timing records during command 0xc8.
// Publish the isolated callback at its declared metric; never label it as a
// whole stock voice. An inactive/failed fixture emits zero and the host refuses it.
static void callback_report(const Run& machine) {
    const opxy::benchmark::Stats value = machine.run ? machine.run(machine.argument) : machine.callback();
    stock<void()>(0x8c0c7908)();
    if (value.audible && value.count == opxy::benchmark::blocks) {
        volatile u32* record = timing_record(machine.metric);
        record[4] = value.maximum; record[5] = 0;
        record[6] = value.minimum; record[7] = 0;
        record[8] = value.total_low; record[9] = value.total_high;
        record[10] = value.count;
    }
    stock<void(u32)>(0x8c0c796c)(opxy::benchmark::blocks);
}

void sdk_benchmark_run() {
    u32 total = 9;
    for (u32 r = 0; r < sdk_machine_record_count; ++r) {
        const MachineRecord& m = record(r);
        for (u32 i = 0; i < m.run_count; ++i) {
            if (m.runs[i].ready() != 1) continue;
            ++total;
            if (i == 0 && m.defaults) total += m.setting_count + 1;  // and the heaviest positions together
        }
    }
    for (u32 i = 0; i < 9; ++i) run(at<const Test>(0x8409f3b4) + i, i, total);
    u32 index = 9;
    for (u32 r = 0; r < sdk_machine_record_count; ++r) {
        const MachineRecord& m = record(r);
        for (u32 i = 0; i < m.run_count; ++i) {
            const Run& machine = m.runs[i];
            // Recheck actual ownership after stock setup; never benchmark a foreign or
            // failed registration.
            if (machine.ready() != 1) continue;
            if (machine.callback || machine.run) { callback_report(machine); ++index; continue; }
            const Test test = {static_cast<u32>(reinterpret_cast<Address>(machine.id)),
                               machine.name, 19, 0x40000000};
            run(&test, index++, total);
            // Each control's heaviest setting: the first of equal totals, as the host
            // reads the reports (tooling/benchmark.py combined_positions).
            if (i != 0 || !m.defaults) continue;
            const Setting* heaviest[8] = {};
            u32 most[8] = {};
            // Stock's run renders every block before it returns; static storage keeps the
            // controls valid for any voice that reads them, whatever its timing.
            static i32 controls[8];
            sdk_benchmark_engine = machine.id;
            for (u32 s = 0; s < m.setting_count; ++s) {
                const Setting& setting = m.settings[s];
                for (u32 c = 0; c < 8; ++c) controls[c] = m.defaults[c];
                controls[setting.control] = setting.value;
                sdk_benchmark_parameters = controls;
                run(&test, index++, total);
                sdk_benchmark_parameters = nullptr;
                const u32 spent = whole_voice_average();
                if (!heaviest[setting.control] || spent > most[setting.control]) {
                    heaviest[setting.control] = &setting;
                    most[setting.control] = spent;
                }
            }
            // Every swept control at its heaviest position; the others keep their defaults.
            for (u32 c = 0; c < 8; ++c) controls[c] = heaviest[c] ? heaviest[c]->value : m.defaults[c];
            sdk_benchmark_parameters = controls;
            run(&test, index++, total);
            sdk_benchmark_parameters = nullptr;
            sdk_benchmark_engine = nullptr;
        }
    }
}
