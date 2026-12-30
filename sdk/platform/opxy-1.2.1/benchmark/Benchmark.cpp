/// @file

// Explicit diagnostic command only; no callbacks added to the audio path. The runs
// come from the selected machines' records (MachineRecord.hpp), in their order; in a
// build with --loadable-preload, each loaded synth's standard run follows in bytewise ID
// order. A profiling build's mixed workload (BenchmarkMix.hpp) comes last.
#include "Stock.hpp"
#include "Benchmark.hpp"
#include "MachineRecord.hpp"
using namespace opxy;
using namespace opxy::platform;

extern "C" {
void sdk_benchmark_run() __asm__("sdk_benchmark_run");
// While set, the synth whose engine ID is sdk_benchmark_engine renders with these
// controls (voice.cpp.in); other machines' voices keep their own. The diagnostic runs
// with playback stopped (docs/profiling.md), so no track of that synth is sounding.
/// @return Linker-supplied address for on-device block measurements.
const i32* volatile sdk_benchmark_parameters __asm__("sdk_benchmark_parameters") = nullptr;
/// @return Linker-supplied address for on-device block measurements.
const char* volatile sdk_benchmark_engine __asm__("sdk_benchmark_engine") = nullptr;
/// @return Where a loaded synth's benchmark slot is looked up, null without one.
int (*volatile sdk_benchmark_loaded)(u32, const char**, u32*, void* (**)(u32)) = nullptr;
}

namespace opxy { namespace benchmark {
SynthClock synth_clock{};
}}

namespace {
/// Benchmark workload with an explicit voice and settings selection.
struct Test {
    u32 engine; /**< Firmware machine number in the current selection. */
    const char* name; /**< Display string borrowed from the registration record. */
    u32 setup; /**< Preparation performed before measurement. */
    u32 parameter; /**< Slot within the saved bank. */
};
using opxy::benchmark::Run;
using opxy::benchmark::Setting;
using opxy::platform::MachineRecord;
// A build with --sweep: after a synth's standard run (its record's first), one run per
// setting, each control in turn through its positions with the others at their defaults
// (tooling/benchmark.py sweep), then one with every control at the position that ran
// heaviest. A record without defaults has no settings.
/// @brief Record the current record for on-device block measurements.
/// @param i Zero-based iteration position.
/// @return Reference into the active on-device block measurements state.
const MachineRecord& record(u32 i) { return *sdk_machine_records[i]; }
// The whole-voice timing record (metric 5) a stock run leaves behind until the next
// one clears it: total cycles (high and low words) over the blocks it timed. Its
// average per block is what the run's report encodes, so the host ranks the same way.
// Stock's timing record for a metric: words 4-10 hold maximum, minimum, total and blocks.
/// @brief The whole-voice timing record (metric 5) a stock run leaves behind until the next one clears it:
///     total cycles (high and low words) over the blocks it timed.
/// @param metric Requested measurement for the readout.
/// @return The encoded result `at<volatile u32>(0x08034f3c + 0x2c * metric)`.
volatile u32* timing_record(u32 metric) { return at<volatile u32>(0x08034f3c + 0x2c * metric); }
/// @brief Resolve whole voice average for on-device block measurements.
/// @return Whole voice average with an explicit zero fallback.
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
/// @brief 0x8d57c848: stock benchmark-one(controller, record, index, total).
/// @param test Read-only test borrowed for this call.
/// @param index Zero-based position in the selected table.
/// @param total Number of elements accounted for by this operation.
/// @param engine Selected custom engine. Stock tests have no synth clock.
void run(const Test* test, u32 index, u32 total, const char* engine = nullptr) {
    benchmark::synth_clock.ticks = benchmark::synth_clock.fraction = 0;
    benchmark::synth_clock.engine = engine;
    stock<void(void*, const Test*, u32, u32)>(OPXY_STOCK(8d57c848))(static_cast<void*>(stock_audio_engine), test, index, total);  // the engine: a data symbol (Stock.hpp)
    benchmark::synth_clock.engine = nullptr;
}
/// @brief A loaded synth's slot, from the runtime (Benchmark.hpp sdk_benchmark_loaded).
/// @param slot The loaded synth's place, in bytewise ID order.
/// @param id Receives its machine ID.
/// @param engine Receives its engine number.
/// @param factory Receives its voice factory.
/// @return 0 past the last one, 1 when it can be measured now, 2 when it cannot, 3 when it is no synth.
int loaded(u32 slot, const char** id, u32* engine, void* (**factory)(u32)) {
    int (*const lookup)(u32, const char**, u32*, void* (**)(u32)) = sdk_benchmark_loaded;
    return lookup ? lookup(slot, id, engine, factory) : 0;
}
}

#ifdef OPXY_L2_DATA
// l2_data: an effect run's buffer is a region of spare L2 placed as a send's would be (L2Loader.cpp
// sdk_l2_data_borrow), else the heap block as without it, and is given back when the run ends. callback_report arms
// the borrow for the run of an effect the loader's table lists (sdk_l2_effects: its number and buffer bytes); the
// run's one allocation of exactly those bytes takes it. Every other allocation is the heap's, as without it.
#include "L2Data.hpp"
extern "C" {
extern const opxy::platform::l2_loader::data::Effects sdk_l2_effects __asm__("sdk_l2_effects");
u32 sdk_l2_data_borrow(u32 bytes, u32* status) __asm__("sdk_l2_data_borrow");
void sdk_l2_data_return(u32 base) __asm__("sdk_l2_data_return");
}
namespace { u32 l2_armed; }
#endif
namespace opxy { namespace benchmark {
/// @brief Allocate the current record for on-device block measurements.
/// @param bytes Extent in bytes.
/// @return Borrowed pointer, null if no matching record is available.
void* allocate(u32 bytes) {
    if (!bytes || bytes > 4u * 1024u * 1024u) return nullptr;
#ifdef OPXY_L2_DATA
    if (l2_armed && bytes == l2_armed) {
        l2_armed = 0;
        u32 status = 0;
        if (const u32 at = sdk_l2_data_borrow(bytes, &status)) return reinterpret_cast<void*>(at);
    }
#endif
    const u32 heap = 0x08036aa4;
    stock<void(u32, i32)>(OPXY_STOCK(8c03e6f4))(word(heap), -1);
    void* block = stock<void*(u32, u32)>(OPXY_STOCK(8c048788))(word(heap + 4), bytes);
    stock<void(u32, u32, u32, u32)>(OPXY_STOCK(8c03e9c8))(word(heap), 0, 0, 0);
    return block;
}
/// @brief Release the current record for on-device block measurements.
/// @param block Storage for this processing interval.
void release(void* block) {
#ifdef OPXY_L2_DATA
    namespace dd = opxy::platform::l2_loader::data;
    const u32 at = static_cast<u32>(reinterpret_cast<Address>(block));
    if (at >= dd::kFloor && at < dd::kTop) { sdk_l2_data_return(at); return; }
#endif
    stock<void(void*)>(OPXY_STOCK(8d4d2910))(block);
}
}}

#ifdef OPXY_L2_DATA
// l2_data: where the last effect run's buffer was (L2Loader.cpp sdk_l2_data_borrow): status, address, bytes.
extern "C" u32 sdk_l2_data_case[3] __asm__("sdk_l2_data_case");
// Records an effect run leaves at zero carry it (tooling/benchmark.py DATA_*): metric 19 the status (1 on-chip L2;
// 3 DDR, it did not fit; 6 DDR, the spare L2 refused on this board; 7 DDR, no free region), 18 the address's KB above
// 0x08040000 plus one, 17 its line phase modulo 8 KB (its data-cache set) plus one. Each value a record's maximum,
// encoded as the loader's own status is (L2Loader.cpp put).
static void data_status() {
    const u32 status = sdk_l2_data_case[0], base = sdk_l2_data_case[1];
    if (!status) return;
    const u32 values[3][2] = {{19, status}, {18, base ? (base - 0x08040000u) / 1024u + 1u : 0u},
                              {17, base ? (base & 8191u) / 32u + 1u : 0u}};
    for (const auto& v : values) {
        volatile u32* r = timing_record(v[0]);
        const u32 cycles = (v[1] * 580352u + 65534u) / 65535u;
        r[4] = cycles; r[5] = 0; r[6] = cycles; r[7] = 0; r[8] = cycles; r[9] = 0; r[10] = 1;
    }
    sdk_l2_data_case[0] = sdk_l2_data_case[1] = sdk_l2_data_case[2] = 0;
}
#endif
// Existing diagnostics own these local timing records during command 0xc8.
// Publish the isolated callback at its declared metric; never label it as a
// whole stock voice. An inactive/failed fixture emits zero and the host refuses it.
/// @brief Existing diagnostics own these local timing records during command 0xc8.
/// @param machine Read-only run borrowed for this call.
static void callback_report(const Run& machine) {
#ifdef OPXY_L2_DATA
    for (u32 k = 0; k < sdk_l2_effects.count; ++k)
        if (sdk_l2_effects.effect[k].id && sdk_l2_effects.effect[k].id == static_cast<const void*>(machine.id))
            l2_armed = sdk_l2_effects.effect[k].bytes;
#endif
    const opxy::benchmark::Stats value = machine.run ? machine.run(machine.argument) : machine.callback();
#ifdef OPXY_L2_DATA
    l2_armed = 0;
#endif
    stock<void()>(OPXY_STOCK(8c0c7908))();
    if (value.audible && value.count == opxy::benchmark::blocks) {
        volatile u32* record = timing_record(machine.metric);
        record[4] = value.maximum; record[5] = 0;
        record[6] = value.minimum; record[7] = 0;
        record[8] = value.total_low; record[9] = value.total_high;
        record[10] = value.count;
    }
#ifdef OPXY_L2_DATA
    data_status();
#endif
    stock<void(u32)>(OPXY_STOCK(8c0c796c))(opxy::benchmark::blocks);
}
#ifdef OPXY_BENCHMARK_MIX
#include "BenchmarkMix.hpp"
#endif

/// @brief Execute the selected benchmark with its declared voice count.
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
    for (u32 slot = 0;; ++slot) {
        const int found = loaded(slot, nullptr, nullptr, nullptr);
        if (!found) break;
        total += found == 1;
    }
#ifdef OPXY_BENCHMARK_MIX
    total += mix::report_count();  // the mixed workload's, after every machine's
#endif
    for (u32 i = 0; i < 9; ++i) run(at<const Test>(OPXY_STOCK(8409f3b4)) + i, i, total);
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
            run(&test, index++, total, machine.id);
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
                run(&test, index++, total, machine.id);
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
            run(&test, index++, total, machine.id);
            sdk_benchmark_parameters = nullptr;
            sdk_benchmark_engine = nullptr;
        }
    }
    // Each loaded synth's standard run: its file has no sweep. The runtime rechecks that
    // its slot registered and its part is resident; never a foreign or failed one.
    for (u32 slot = 0;; ++slot) {
        const char* id = nullptr;
        u32 engine = 0;
        const int found = loaded(slot, &id, &engine, nullptr);
        if (!found) break;
        if (found != 1) continue;
        const Test test = {engine, id, 19, 0x40000000};
        run(&test, index++, total);
    }
#ifdef OPXY_BENCHMARK_MIX
    mix::run_all();
#endif
}
