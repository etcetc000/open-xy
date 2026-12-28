/// @file

// Diagnostic workloads. Only clock-enabled synths check for a diagnostic clock during playback.
#pragma once
#include <opxy/transport.hpp>
#include <opxy/sample.hpp>
/// @brief Sample the processor clock around the measured workload.
/// @return Wrapping core cycle count.
extern "C" opxy::u32 sdk_benchmark_cycles() __asm__("sdk_benchmark_cycles");
/// @brief A loaded synth's slot for the benchmark (Benchmark.cpp).
///
/// The runtime sets it in a build with --loadable-preload (LoadEntries.hpp benchmarkSlot), else it is null. It
/// answers 0 past the last slot, 1 when the slot's machine can be measured now (its ID, engine number and factory
/// written), 2 when it can't and 3 when it is no synth.
extern "C" int (*volatile sdk_benchmark_loaded)(opxy::u32 slot, const char** id, opxy::u32* engine,
                                                void* (**factory)(opxy::u32)) __asm__("sdk_benchmark_loaded");

namespace opxy { namespace benchmark {
/// During a stock single-note run, each render advances one block. In a
/// mixed run, all voices see the same tick for the entire block.
struct SynthClock {
    const char* volatile engine; ///< Single-note run ID, null outside that run.
    const void* volatile voice; ///< Mixed voice for this render only.
    u32 ticks; ///< Elapsed 96ths of a beat.
    u32 fraction; ///< Remaining fraction of a tick in units of 1/44100.

    /// @brief Return the current time and advance only a single-note workload.
    /// @return Playing transport at 120 BPM. Call once per measured voice block.
    Transport read() {
        const Transport time{1200u, ticks, true};
        if (!voice) {
            fraction += 64u * 192u;
            if (fraction >= 44100u) {
                fraction -= 44100u;
                ++ticks;
            }
        }
        return time;
    }
};
/// Clock shared by the benchmark runner and opt-in synth adapters.
extern SynthClock synth_clock;

/// Cumulative diagnostic observations. Read deltas between runs.
struct Stats {
    u32 maximum, /**< Observed bound for the current measurement window. */
        minimum, /**< Observed bound for the current measurement window. */
        total_low, /**< Cumulative total low since the last statistics reset. */
        total_high, /**< Cumulative total high since the last statistics reset. */
        count, /**< Number of elements accounted for by this operation. */
        audible; /**< Cumulative audible since the last statistics reset. */
    /// @brief Add the current record for on-device block measurements.
    /// @param elapsed Time since the previous update.
    void add(u32 elapsed) {
        if (!count || elapsed < minimum) minimum = elapsed;
        if (elapsed > maximum) maximum = elapsed;
        const u32 before = total_low;
        total_low += elapsed;
        total_high += total_low < before;
        ++count;
    }
    /// @brief Observe the current record for on-device block measurements.
    /// @param output Caller-owned destination.
    /// @param words Contiguous words in firmware order.
    void observe(const i32* output, u32 words) {
        for (u32 i = 0; i < words; ++i) audible |= static_cast<u32>(output[i]);
    }
};
/// @brief Read the wrapping core cycle counter for elapsed-time comparisons.
/// @return Wrapping core-cycle reading.
inline u32 cycles() { return sdk_benchmark_cycles(); }
/// One diagnostic run in a machine's record (MachineRecord.hpp): a machine's isolated callback, one of a
///     drum kit's runs (run, with its argument) or, with neither, a synth through stock's runner; reported
///     at metric.
struct Run {
    /// Display string borrowed from the registration record.
    const char* name;
    /// Absolute symbol: the engine or effect ID.
    const char* id;
    /// The producer has completed its update.
    int (*ready)();
    /// Dispatch callback through the registration for on-device block measurements.
    Stats (*callback)();
    /// Measurement selected for this run.
    u32 metric;
    /// Dispatch run through the registration for on-device block measurements.
    Stats (*run)(u32);
    /// Workload parameter supplied by the benchmark runner.
    u32 argument;
};
/// A swept synth control's setting in a sweep build (tooling/benchmark.py sweep_settings).
struct Setting {
    /// Control values captured for this callback.
    u32 control;
    /// Word associated with the selected slot.
    i32 value;
};
// Masks interrupts while it lives, around each timed block, as stock's synth runner
// masks them around its render loop (8d57c9ee CLI .. 8d57ca88 STI): no handler's time
// lands in a block's maximum. Anything pending runs between blocks, untimed. The
// callbacks inside never wait on an interrupt.
/// Masks interrupts while it lives, around each timed block, as stock's synth runner masks them around its
///     render loop (8d57c9ee CLI .. 8d57ca88 STI): no handler's time lands in a block's maximum.
struct Masked {
    /// Bits selected for the current update.
    u32 mask;
#if defined(__bfin__)
    Masked() { __asm__ __volatile__("CLI %0;" : "=d"(mask) : : "memory"); }
    ~Masked() { __asm__ __volatile__("STI %0;" : : "d"(mask) : "memory"); }
#else
    /// @brief Fields selected for update while preserving the other bits.
    Masked() : mask(0) {}
#endif
    /// @brief Fields selected for update while preserving the other bits.
    Masked(const Masked&) = delete;
    /// @brief Transfer or compare the active masked state.
    /// @return Reference into the active on-device block measurements state.
    Masked& operator=(const Masked&) = delete;
};
// Same bounded stock heap calls used by SampleCacheStock.cpp; setup/cleanup
// run with interrupts enabled, outside the measured callbacks.
void* allocate(u32 bytes);
void release(void* block);
/// Caller-supplied scratch storage for the current pass.
struct Memory {
    /// Storage for the current payload.
    void* data;
    /// @brief Caller-supplied scratch storage for the current pass.
    /// @param bytes Extent in bytes.
    explicit Memory(u32 bytes) : data(bytes ? allocate(bytes) : nullptr) {}
    /// @brief Release the scoped resources acquired on entry to on-device block measurements.
    ~Memory() { if (data) release(data); }
    /// @brief Caller-supplied scratch storage for the current pass.
    Memory(const Memory&) = delete;
    /// @brief Transfer or compare the active memory state.
    /// @return Reference into the active on-device block measurements state.
    Memory& operator=(const Memory&) = delete;
};
const u32 blocks = 1500, /**< Elapsed audio quanta since the start of this operation. */
    sample_frames = 88200; /**< Audio frames used to normalize the measured work. */
/// @brief Deterministic non-silent fixture: half-scale triangle with periodic impulses.
/// @param frame Display or processing frame owned by the caller.
/// @return Computed i16 for this operation.
inline i16 pcm(u32 frame) {
    const u32 phase = (frame * 97u) & 65535u;
    const i32 triangle = phase < 32768u ? static_cast<i32>(phase) : 65535 - static_cast<i32>(phase);
    return static_cast<i16>(frame % 11025u == 0 ? 24576 : triangle - 16384);
}
/// @brief Resolve transport for on-device block measurements.
/// @param block Storage for this processing interval.
/// @return The encoded result `Transport{1200, block * 64u * 192u / 44100u, true}`.
inline Transport transport(u32 block) { return Transport{1200, block * 64u * 192u / 44100u, true}; }
}}
