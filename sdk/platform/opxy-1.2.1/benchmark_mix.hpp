// The mixed workload (opxy-synth-mix-v1, docs/profiling.md#synths-together): several of
// the build's synths render two held notes each in the same blocks, to show what they
// cost together, beside each one alone in the same harness. Part of benchmark.cpp in a
// profiling build only (tooling/benchmark.py mix_unit defines OPXY_BENCHMARK_MIX and
// the engine records' address); other builds compile benchmark.cpp without it.
//
// Each member renders as stock renders a voice on a track: its parameters are track p's record (stock's audio-side
// copy, which a machine's per-track state and audio context are found from), its first eight words at midpoint for
// the run and restored after, and stock's prepared amplitude at full scale. In a build with the on-chip loader
// (OPXY_BENCHMARK_L2), each group's members are loaded into L2 before it runs, as a project selecting only them on
// tracks 0.. would load them (l2_loader.cpp sdk_l2_mix_load), and every group runs twice: first with the loader's
// first-fit placement, then with its cache-aware placement (l2_loader.hpp spread_place). A report then also carries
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

namespace {
namespace mix {
const u32 kNotes = 2, kParts = 5, kSynths = 24, kMetric = 3, kFirstMetric = 10, kFirstIndex = 192;
const u32 kPassMetric = 0, kPaddingMetric = 1, kFallbackMetric = 2, kPhaseMetric = 4, kWhereMetric = 15;
#ifdef OPXY_BENCHMARK_L2
const u32 kPasses = 2;  // first fit, then cache-aware placement
extern "C" u32 sdk_l2_mix_load(const u32* numbers, u32 count, u32 spread, u32* where, u32* fallbacks)
    __asm__("sdk_l2_mix_load");
#else
const u32 kPasses = 1;  // no loader: members run wherever their code is
#endif
static_assert(kPhaseMetric + kParts <= kFirstMetric && kWhereMetric + kParts <= 20 && kFallbackMetric < kMetric,
              "A report's status records stay clear of its timings");
// Stock's audio-side track records (audio_telemetry.hpp synth_audio_track): eight, 0xe8 bytes apart; a voice's
// render takes its track's as its parameters. Stock's prepared amplitude for the voice it renders: 64 Q31 words.
const Address kTrackRecords = 0x84eab39c, kTrackStride = 0xe8, kAmplitude = 0x11903400;
const u32 kControlWords = 8;
constexpr u32 kSizes[] = {3, 5};
const u32 kSizeCount = sizeof(kSizes) / sizeof(kSizes[0]);
static_assert(kSizes[kSizeCount - 1] <= kParts && kFirstMetric + kParts <= 20 && kFirstIndex + kParts * kNotes <= 256,
              "A group's records and voice indices fit stock's report and the adapter's handles");
// Phase increments, as stock fills them for a voice it renders (stock.hpp kPitchIncrements):
// A4 and E5 at 44.1 kHz.
const u32 kPitch[kNotes] = {42852281u, 64205876u};
// Stock's engine record (registration.hpp, 48 bytes): word 0 is the registered factory
// (a pointer: a word on the device).
const u32 kRecordWords = 12, kEngineLimit = OPXY_ENGINE_LIMIT;
typedef void* (*Factory)(u32);
typedef int (*Method)(void*);
typedef int (*Render)(void*, i32*, const i32*);

// A member: a built-in synth's record, or (no record) a loaded synth's slot.
struct Member {
    const MachineRecord* record;
    u32 slot;
};
// The build's synths with runs, in record order, then the loaded ones in slot order, measurable
// now or not: at most kSynths.
u32 synths(Member (&found)[kSynths]) {
    u32 count = 0;
    for (u32 r = 0; r < sdk_machine_record_count && count < kSynths; ++r)
        if (record(r).kind == machine_kind::kSynth && record(r).run_count) found[count++] = Member{&record(r), 0};
    for (u32 slot = 0; count < kSynths && loaded(slot, nullptr, nullptr, nullptr); ++slot)
        found[count++] = Member{nullptr, slot};
    return count;
}
// The group sizes for `count` synths, ascending and distinct: each of kSizes, or `count`
// when it is fewer.
u32 sizes(u32 count, u32 (&chosen)[kSizeCount]) {
    u32 n = 0;
    for (u32 i = 0; i < kSizeCount; ++i) {
        const u32 size = kSizes[i] < count ? kSizes[i] : count;
        if (!n || chosen[n - 1] != size) chosen[n++] = size;
    }
    return n;
}
// How many reports one pass sends for `count` synths: none below two.
u32 reports(u32 count) {
    if (count < 2) return 0;
    u32 chosen[kSizeCount];
    u32 total = count;
    for (u32 i = 0, n = sizes(count, chosen); i < n; ++i) total += (count + chosen[i] - 1) / chosen[i];
    return total;
}
// Report `index`'s members, as places in record order; returns how many (0 past the last).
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
// A member's engine number (a loaded synth's only while it can be measured).
u32 engine_of(const Member& m) {
    u32 engine = 0;
    if (!m.record) return loaded(m.slot, nullptr, &engine, nullptr) == 1 ? engine : 0;
    return static_cast<u32>(reinterpret_cast<Address>(m.record->runs[0].id));
}
// A synth's factory as stock registered it for its engine number, or null when it is
// not registered and owned now (its readiness, as every run checks). A loaded synth's is its
// slot's, while the runtime says it registered and is resident.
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
// A count at a stock timing record, as the loader writes its status (l2_loader.cpp put): the fewest cycles that
// encode to it, as maximum, minimum and total of one block.
void count_at(u32 metric, u32 value) {
    if (value > 0xffff) value = 0xffff;
    const u32 budget = 580352, cycles = (value * budget + 65534) / 65535;
    volatile u32* record = timing_record(metric);
    record[4] = cycles; record[5] = 0; record[6] = cycles; record[7] = 0;
    record[8] = cycles; record[9] = 0; record[10] = 1;
}
#endif
// A run's figures at a stock timing record, as callback_report writes them.
void publish(u32 metric, const opxy::benchmark::Stats& value) {
    volatile u32* record = timing_record(metric);
    record[4] = value.maximum; record[5] = 0;
    record[6] = value.minimum; record[7] = 0;
    record[8] = value.total_low; record[9] = value.total_high;
    record[10] = value.count;
}
const void* const* methods(void* object) { return *static_cast<const void* const* const*>(object); }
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
            reinterpret_cast<Method>(const_cast<void*>(methods(voice)[4]))(voice);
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
                const u32 start = opxy::benchmark::cycles();
                render(voice, output, parameters);
                share += opxy::benchmark::cycles() - start;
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

// Every group's report, after every machine's runs: exactly kPasses * reports() of them,
// each pass every group in order, each report empty when its group could not run, so the
// host's count always matches.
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
            stock<void()>(0x8c0c7908)();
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
            stock<void(u32)>(0x8c0c796c)(opxy::benchmark::blocks);
        }
}
// How many reports run_all sends.
u32 report_count() {
    Member found[kSynths];
    return kPasses * reports(synths(found));
}
}
}
