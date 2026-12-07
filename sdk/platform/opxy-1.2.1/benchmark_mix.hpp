// The mixed workload (opxy-synth-mix-v1, docs/profiling.md#synths-together): several of
// the build's synths render two held notes each in the same blocks, to show what they
// cost together, beside each one alone in the same harness. Part of benchmark.cpp in a
// profiling build only (tooling/benchmark.py mix_unit defines OPXY_BENCHMARK_MIX and
// the engine records' address); other builds compile benchmark.cpp without it.
//
// Its groups depend only on how many synths the build holds, in record order (by ID),
// and tooling/benchmark.py mix_groups lists the same: every synth alone, then groups of
// kSizes[i] (of all the synths when fewer), each the next synths in record order,
// wrapping round to the first, until every synth has been in one. Each group is one
// report: the block's total at record kMetric, each member's share at kFirstMetric + its
// place. Bounded: at most kSynths synths, so at most kSynths + kSynths / 3 + kSynths / 5 + 2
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

// The build's synths with runs, in record order: at most kSynths.
u32 synths(const MachineRecord* (&found)[kSynths]) {
    u32 count = 0;
    for (u32 r = 0; r < sdk_machine_record_count && count < kSynths; ++r)
        if (record(r).kind == machine_kind::kSynth && record(r).run_count) found[count++] = &record(r);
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
// How many reports the mixed workload sends for `count` synths: none below two.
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
// A synth's factory as stock registered it for its engine number, or null when it is
// not registered and owned now (its readiness, as every run checks).
Factory factory(const MachineRecord& m) {
    const u32 engine = static_cast<u32>(reinterpret_cast<Address>(m.runs[0].id));
    if (m.runs[0].ready() != 1 || engine >= kEngineLimit) return nullptr;
    return reinterpret_cast<Factory>(*at<const volatile Address>(OPXY_ENGINE_RECORDS + engine * kRecordWords * 4));
}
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
// block for opxy::benchmark::blocks blocks with controls at midpoint and the phase
// increments of its note, as stock renders a sounding voice; the notes are held
// throughout. A block's time is every voice's render, interrupts masked; each member's
// share is its own voices'. Stock's envelope, filter and mixing are not included. A
// member that can't be measured now leaves the run empty, which the host flags.
opxy::benchmark::Stats run(const MachineRecord* const* members, u32 count, opxy::benchmark::Stats (&each)[kParts]) {
    using opxy::benchmark::Stats;
    Stats total = {};
    Factory factories[kParts] = {};
    for (u32 p = 0; p < count; ++p) {
        each[p] = Stats{};
        factories[p] = factory(*members[p]);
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
    static const i32 controls[8] = {0x40000000, 0x40000000, 0x40000000, 0x40000000,
                                    0x40000000, 0x40000000, 0x40000000, 0x40000000};
    static i32 output[2 * opxy::block_frames];
    volatile u32* pitch = at<volatile u32>(kPitchIncrements);
    for (u32 block = 0; made && block < opxy::benchmark::blocks; ++block) {
        u32 spent = 0;
        opxy::benchmark::Masked masked;
        for (u32 p = 0; p < count; ++p) {
            u32 share = 0;
            for (u32 n = 0; n < kNotes; ++n) {
                for (u32 i = 0; i < opxy::block_frames; ++i) pitch[i] = kPitch[n];
                for (u32 i = 0; i < 2 * opxy::block_frames; ++i) output[i] = 0;
                void* voice = voices[p][n];
                const Render render = reinterpret_cast<Render>(const_cast<void*>(methods(voice)[2]));
                const u32 start = opxy::benchmark::cycles();
                render(voice, output, controls);
                share += opxy::benchmark::cycles() - start;
                total.observe(output, 2 * opxy::block_frames);
            }
            each[p].add(share);
            spent += share;
        }
        total.add(spent);
    }
    for (u32 p = 0; p < count; ++p)
        for (u32 n = 0; n < kNotes; ++n)
            if (voices[p][n]) destroy(voices[p][n]);
    return total;
}

// Every group's report, after every machine's runs: exactly reports() of them, each
// empty when it could not run, so the host's count always matches.
void run_all() {
    const MachineRecord* found[kSynths];
    const u32 count = synths(found);
    for (u32 g = 0, n = reports(count); g < n; ++g) {
        u32 places[kParts];
        const u32 size = group(count, g, places);
        const MachineRecord* members[kParts];
        for (u32 p = 0; p < size; ++p) members[p] = found[places[p]];
        static opxy::benchmark::Stats each[kParts];
        const opxy::benchmark::Stats total = run(members, size, each);
        stock<void()>(0x8c0c7908)();
        if (total.audible && total.count == opxy::benchmark::blocks) {
            publish(kMetric, total);
            for (u32 p = 0; p < size; ++p) publish(kFirstMetric + p, each[p]);
        }
        stock<void(u32)>(0x8c0c796c)(opxy::benchmark::blocks);
    }
}
// How many reports run_all sends.
u32 report_count() {
    const MachineRecord* found[kSynths];
    return reports(synths(found));
}
}
}
