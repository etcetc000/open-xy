/// @file

// The mixed workload (opxy-synth-mix-v1, docs/profiling.md#synths-together): several of
// the build's synths render two held notes each in the same blocks, to show what they
// cost together, beside each one alone in the same harness. Part of Benchmark.cpp in a
// profiling build only (tooling/benchmark.py mix_unit defines OPXY_BENCHMARK_MIX and
// the engine records' address); other builds compile Benchmark.cpp without it.
//
// Each member renders as stock renders a voice on a track: its parameters are track p's record (stock's audio-side
// copy, which a machine's per-track state and audio context are found from), its first eight words at midpoint for
// the run and restored after, and stock's prepared amplitude at full scale. In a build with the on-chip loader
// (OPXY_BENCHMARK_L2), each group's members are loaded into L2 before it runs, as a project selecting only them on
// tracks 0.. would load them (L2Loader.cpp sdk_l2_mix_load), and every group runs twice: first with the loader's
// first-fit placement, then with its cache-aware placement (L2Loader.hpp spread_place). A report then also carries
// the pass (record kPassMetric), the bytes the placement left free (kPaddingMetric), its fallbacks to first fit
// (kFallbackMetric), each member's code location (kWhereMetric + its place) and its entry's place modulo 4 KiB plus
// one (kPhaseMetric + its place), each a count, encoded as the loader's own status values are.
//
// Its groups depend only on how many synths the build holds, in record order (by ID), then
// in a build with --loadable-preload each loaded synth in bytewise ID order
// (benchmark.hpp sdk_benchmark_loaded), and tooling/benchmark.py mix_groups lists the same: every synth alone, then groups of
// kSizes[i] (of all the synths when fewer), each the next synths in record order,
// wrapping round to the first, until every synth has been in one. Each group is one
// report: the block's total at record kMetric, each member's share at kFirstMetric + its
// place. Bounded: at most kSynths synths, so at most kPasses * (kSynths + kSynths / 3 + kSynths / 5 + 2)
// reports, each at most kParts * kNotes renders per block for opxy::benchmark::blocks blocks;
// no allocation (each voice is the adapter's own handle).
#pragma once
#ifndef OPXY_ENGINE_RECORDS
#error "The mixed workload needs the engine records' address (OPXY_ENGINE_RECORDS)"
#endif
#include <opxy/audio.hpp>
#include "../runtime/StockSymbol.hpp"

namespace {
namespace mix {
const u32 kNotes = 2, /**< Profile constant for notes in on-device block measurements. */
    kParts = 5, /**< Profile constant for parts in on-device block measurements. */
    kSynths = 24, /**< Profile constant for synths in on-device block measurements. */
    kMetric = 3, /**< Profile constant for metric in on-device block measurements. */
    kFirstMetric = 10, /**< Profile constant for first metric in on-device block measurements. */
    kFirstIndex = 192; /**< Profile constant for first index in on-device block measurements. */
const u32 kPassMetric = 0, /**< Profile constant for pass metric in on-device block measurements. */
    kPaddingMetric = 1, /**< Profile constant for padding metric in on-device block measurements. */
    kFallbackMetric = 2, /**< Profile constant for fallback metric in on-device block measurements. */
    kPhaseMetric = 4, /**< Profile constant for phase metric in on-device block measurements. */
    kWhereMetric = 15; /**< Profile constant for where metric in on-device block measurements. */
#ifdef OPXY_BENCHMARK_L2
const u32 kPasses = 2;  // first fit, then cache-aware placement
extern "C" u32 sdk_l2_mix_load(const u32* numbers, u32 count, u32 spread, u32* where, u32* fallbacks)
    __asm__("sdk_l2_mix_load");
#else
/// No loader: members run wherever their code is.
const u32 kPasses = 1;
#endif
static_assert(kPhaseMetric + kParts <= kFirstMetric && kWhereMetric + kParts <= 20 && kFallbackMetric < kMetric,
              "A report's status records stay clear of its timings");
// Stock's audio-side track records (AudioTelemetry.hpp synth_audio_track): eight, 0xe8 bytes apart; a voice's
// render takes its track's as its parameters. Stock's prepared amplitude for the voice it renders: 64 Q31 words.
/// Stock address for track records in this firmware profile.
OPXY_STOCK_AT(kTrackRecords, 84eab39c);
const Address kTrackStride = 0xe8, /**< Byte distance between adjacent stock track objects. */
    kAmplitude = 0x11903400; /**< Stock address for amplitude in this firmware profile. */
/// Control words reserved for on-device block measurements.
const u32 kControlWords = 8;
/// Profile constant for sizes in on-device block measurements.
constexpr u32 kSizes[] = {3, 5};
/// Number of size entries in this layout.
const u32 kSizeCount = sizeof(kSizes) / sizeof(kSizes[0]);
static_assert(kSizes[kSizeCount - 1] <= kParts && kFirstMetric + kParts <= 20 && kFirstIndex + kParts * kNotes <= 256,
              "A group's records and voice indices fit stock's report and the adapter's handles");
/// Phase increments, as stock fills them for a voice it renders (Stock.hpp kPitchIncrements): A4 and E5 at
///     44.1 kHz.
const u32 kPitch[kNotes] = {42852281u, 64205876u};
// Stock's engine record (Registration.hpp, 48 bytes): word 0 is the registered factory
// (a pointer: a word on the device).
const u32 kRecordWords = 12, /**< Record words reserved for on-device block measurements. */
    kEngineLimit = OPXY_ENGINE_LIMIT; /**< Profile constant for engine limit in on-device block measurements. */
/// Local name for `void *(*)` in on-device block measurements.
typedef void* (*Factory)(u32);
/// Local name for `int(*)` in on-device block measurements.
typedef int (*Method)(void*);
/// Synth start: handle, key, velocity.
typedef int (*Start)(void*, u32, u32);
/// Local name for `int(*)` in on-device block measurements.
typedef int (*Render)(void*, i32*, const i32*);

/// A member: a built-in synth's record, or (no record) a loaded synth's slot.
struct Member {
    /// The built-in synth's record, or null.
    const MachineRecord* record;
    /// The loaded synth's slot, where there is no record.
    u32 slot;
};
/// @brief The build's synths with runs, in record order, then the loaded ones in slot order, measurable now or
///     not: at most kSynths.
/// @param found Receives the members.
/// @return How many there are.
u32 synths(Member (&found)[kSynths]) {
    u32 count = 0;
    for (u32 r = 0; r < sdk_machine_record_count && count < kSynths; ++r)
        if (record(r).kind == machine_kind::kSynth && record(r).run_count) found[count++] = Member{&record(r), 0};
    for (u32 slot = 0; count < kSynths; ++slot) {
        const int state = loaded(slot, nullptr, nullptr, nullptr);
        if (!state) break;
        if (state != 3) found[count++] = Member{nullptr, slot};
    }
    return count;
}
/// @brief The group sizes for count synths, ascending and distinct: each of kSizes, or count when it is
///     fewer.
/// @param count Number of valid elements.
/// @param chosen Borrowed chosen for this call.
/// @return Sizes in the representation used by on-device block measurements.
u32 sizes(u32 count, u32 (&chosen)[kSizeCount]) {
    u32 n = 0;
    for (u32 i = 0; i < kSizeCount; ++i) {
        const u32 size = kSizes[i] < count ? kSizes[i] : count;
        if (!n || chosen[n - 1] != size) chosen[n++] = size;
    }
    return n;
}
/// @brief How many reports one pass sends for count synths: none below two.
/// @param count Number of valid elements.
/// @return Reports with an explicit zero fallback.
u32 reports(u32 count) {
    if (count < 2) return 0;
    u32 chosen[kSizeCount];
    u32 total = count;
    for (u32 i = 0, n = sizes(count, chosen); i < n; ++i) total += (count + chosen[i] - 1) / chosen[i];
    return total;
}
/// @brief Report index's members, as places in record order; returns how many (0 past the last).
/// @param count Number of valid elements.
/// @param index Zero-based position in the selected table.
/// @param members Borrowed members for this call.
/// @return Group with an explicit zero fallback.
u32 group(u32 count, u32 index, u32 (&members)[kParts]) {
    if (count < 2) return 0;
    if (index < count) {
        members[0] = index;
        return 1;
    }
    index -= count;
    u32 chosen[kSizeCount];
    for (u32 i = 0, n = sizes(count, chosen); i < n; ++i) {
        const u32 size = chosen[i], groups = (count + size - 1) / size;
        if (index < groups) {
            for (u32 k = 0; k < size; ++k) members[k] = (index * size + k) % count;
            return size;
        }
        index -= groups;
    }
    return 0;
}
/// @brief A member's engine number.
/// @param m The member.
/// @return Its number; a loaded synth's only while it can be measured, else 0.
u32 engine_of(const Member& m) {
    u32 engine = 0;
    if (!m.record) return loaded(m.slot, nullptr, &engine, nullptr) == 1 ? engine : 0;
    return static_cast<u32>(reinterpret_cast<Address>(m.record->runs[0].id));
}
/// @brief A synth's factory as stock registered it for its engine number, or null when it is not registered
///     and owned now (its readiness, as every run checks). A loaded synth's is its slot's, while the runtime
///     says it registered and is resident.
/// @param m The member.
/// @return Its voice factory, or null.
Factory factory(const Member& m) {
    if (!m.record) {
        Factory slot_factory = nullptr;
        return loaded(m.slot, nullptr, nullptr, &slot_factory) == 1 ? slot_factory : nullptr;
    }
    const u32 engine = engine_of(m);
    if (m.record->runs[0].ready() != 1 || engine >= kEngineLimit) return nullptr;
    return reinterpret_cast<Factory>(*at<const volatile Address>(OPXY_ENGINE_RECORDS + engine * kRecordWords * 4));
}
#ifdef OPXY_BENCHMARK_L2
// A count at a stock timing record, as the loader writes its status (L2Loader.cpp put): the fewest cycles that
// encode to it, as maximum, minimum and total of one block.
void count_at(u32 metric, u32 value) {
    if (value > 0xffff) value = 0xffff;
    const u32 budget = 580352, cycles = (value * budget + 65534) / 65535;
    volatile u32* record = timing_record(metric);
    record[4] = cycles; record[5] = 0; record[6] = cycles; record[7] = 0;
    record[8] = cycles; record[9] = 0; record[10] = 1;
}
#endif
/// @brief A run's figures at a stock timing record, as callback_report writes them.
/// @param metric Requested measurement for the readout.
/// @param value Read-only stats borrowed for this call.
void publish(u32 metric, const opxy::benchmark::Stats& value) {
    volatile u32* record = timing_record(metric);
    record[4] = value.maximum; record[5] = 0;
    record[6] = value.minimum; record[7] = 0;
    record[8] = value.total_low; record[9] = value.total_high;
    record[10] = value.count;
}
/// @brief Dispatch table associated with this engine.
/// @param object Borrowed object supplied by the current stock callback.
/// @return Pointer into the storage used for on-device block measurements.
const void* const* methods(void* object) { return *static_cast<const void* const* const*>(object); }
/// @brief Release the stock object after the final callback.
/// @param voice Currently assigned voice instance.
void destroy(void* voice) { reinterpret_cast<Method>(const_cast<void*>(methods(voice)[0]))(voice); }

// One group: each member's factory gives kNotes voices (indices from kFirstIndex, which
// stock leaves alone while playback is stopped), each started, then all rendered once per
// block for opxy::benchmark::blocks blocks with its track's record as parameters (controls
// at midpoint, rewritten each block), the prepared amplitude at full scale and the phase
// increments of its note, as stock renders a sounding voice; the notes are held
// throughout, and the records' control words restored afterwards. A block's time is every
// voice's render, interrupts masked; each member's share is its own voices'. Stock's
// envelope, filter and mixing are not included. A member that can't be measured now
// leaves the run empty, which the host flags.
/// @brief Advance on-device block measurements for one service pass.
/// @param members The group's members.
/// @param count Number of valid elements.
/// @param each Receives each member's own share.
/// @return Computed stats for this operation.
opxy::benchmark::Stats run(const Member* members, u32 count, opxy::benchmark::Stats (&each)[kParts]) {
    using opxy::benchmark::Stats;
    Stats total = {};
    Factory factories[kParts] = {};
    for (u32 p = 0; p < count; ++p) {
        each[p] = Stats{};
        factories[p] = factory(members[p]);
        if (!factories[p]) return total;
    }
    void* voices[kParts][kNotes] = {};
    bool made = true;
    for (u32 p = 0; p < count && made; ++p)
        for (u32 n = 0; n < kNotes && made; ++n) {
            void* voice = factories[p](kFirstIndex + p * kNotes + n);
            made = voice != nullptr;
            if (!made) break;
            voices[p][n] = voice;
            reinterpret_cast<Start>(const_cast<void*>(methods(voice)[4]))(voice, n ? 76u : 69u, 127u);
        }
    static i32 output[2 * opxy::block_frames];
    volatile u32* pitch = at<volatile u32>(kPitchIncrements);
    volatile i32* amplitude = at<volatile i32>(kAmplitude);
    volatile i32* tracks[kParts];
    i32 kept[kParts][kControlWords];
    for (u32 p = 0; p < count; ++p) {
        tracks[p] = at<volatile i32>(kTrackRecords + p * kTrackStride);
        for (u32 c = 0; c < kControlWords; ++c) kept[p][c] = tracks[p][c];
    }
    for (u32 block = 0; made && block < opxy::benchmark::blocks; ++block) {
        u32 spent = 0;
        opxy::benchmark::Masked masked;
        opxy::benchmark::synth_clock.ticks = opxy::benchmark::transport(block).ticks96;
        for (u32 p = 0; p < count; ++p)
            for (u32 c = 0; c < kControlWords; ++c) tracks[p][c] = 0x40000000;
        for (u32 p = 0; p < count; ++p) {
            u32 share = 0;
            const i32* parameters = const_cast<const i32*>(tracks[p]);
            for (u32 n = 0; n < kNotes; ++n) {
                for (u32 i = 0; i < opxy::block_frames; ++i) pitch[i] = kPitch[n];
                for (u32 i = 0; i < opxy::block_frames; ++i) amplitude[i] = 0x7fffffff;
                for (u32 i = 0; i < 2 * opxy::block_frames; ++i) output[i] = 0;
                void* voice = voices[p][n];
                const Render render = reinterpret_cast<Render>(const_cast<void*>(methods(voice)[2]));
                opxy::benchmark::synth_clock.voice = voice;
                const u32 start = opxy::benchmark::cycles();
                render(voice, output, parameters);
                share += opxy::benchmark::cycles() - start;
                opxy::benchmark::synth_clock.voice = nullptr;
                total.observe(output, 2 * opxy::block_frames);
                each[p].observe(output, 2 * opxy::block_frames);
            }
            each[p].add(share);
            spent += share;
        }
        total.add(spent);
    }
    for (u32 p = 0; p < count; ++p)
        for (u32 n = 0; n < kNotes; ++n)
            if (voices[p][n]) destroy(voices[p][n]);
    for (u32 p = 0; p < count; ++p)
        for (u32 c = 0; c < kControlWords; ++c) tracks[p][c] = kept[p][c];
    return total;
}

/// @brief Every group's report, after every machine's runs: exactly kPasses * reports() of them, each pass
///     every group in order, each report empty when its group could not run, so the host's count always
///     matches.
void run_all() {
    Member found[kSynths];
    const u32 count = synths(found);
    for (u32 pass = 0; pass < kPasses; ++pass)
        for (u32 g = 0, n = reports(count); g < n; ++g) {
            u32 places[kParts];
            const u32 size = group(count, g, places);
            Member members[kParts];
            for (u32 p = 0; p < size; ++p) members[p] = found[places[p]];
#ifdef OPXY_BENCHMARK_L2
            u32 numbers[kParts], where[2 * kParts] = {}, fallbacks = 0;
            for (u32 p = 0; p < size; ++p)
                numbers[p] = engine_of(members[p]);
            const u32 padded = sdk_l2_mix_load(numbers, size, pass, where, &fallbacks);
            // Fail-safe: a member whose code is not where the loader says (a job was running, or no load finished)
            // is not rendered; the report stays empty.
            bool placed = true;
            for (u32 p = 0; p < size; ++p) placed = placed && where[2 * p] != 4 && where[2 * p] != 5;
#else
            const bool placed = true;
#endif
            static opxy::benchmark::Stats each[kParts];
            const opxy::benchmark::Stats total = placed ? run(members, size, each) : opxy::benchmark::Stats{};
            // Measured only when every member sounded: one that rendered silence (state it needs was not found, as
            // a machine that keeps state per track without its track) would show a share of nothing.
            bool heard = total.audible && total.count == opxy::benchmark::blocks;
            for (u32 p = 0; p < size; ++p) heard = heard && each[p].audible;
            stock<void()>(OPXY_STOCK(8c0c7908))();
            if (heard) {
                publish(kMetric, total);
                for (u32 p = 0; p < size; ++p) publish(kFirstMetric + p, each[p]);
#ifdef OPXY_BENCHMARK_L2
                count_at(kPassMetric, pass + 1);
                count_at(kPaddingMetric, padded);
                count_at(kFallbackMetric, fallbacks);
                for (u32 p = 0; p < size; ++p) {
                    count_at(kWhereMetric + p, where[2 * p]);
                    count_at(kPhaseMetric + p, where[2 * p + 1]);
                }
#endif
            }
            stock<void(u32)>(OPXY_STOCK(8c0c796c))(opxy::benchmark::blocks);
        }
}
/// @brief How many reports run_all sends.
/// @return Extent available to the caller for on-device block measurements.
u32 report_count() {
    Member found[kSynths];
    return kPasses * reports(synths(found));
}
}
}
