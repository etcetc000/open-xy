/// @file
#pragma once
#include <opxy/sampling/SampleView.hpp>

namespace opxy {
/// Parameters for a file-worker update. The SDK compares all four words.
struct SampleRefresh {
    /// Machine-defined settings. Zero in the first word disables the request.
    u32 values[4];
};
// Data a sample machine derives from its retained sample outside the audio
// callback, for machines declaring "sampleAnalysis". The SDK runs preparation
// in bounded chunks on the stock file worker, owns the storage and its memory
// budget, and hands the machine's voices the completed, immutable result. The
// meaning of `words` and `info` belongs to the machine.
/// Incremental preparation workspace belonging to the assigned sample.
struct SampleAnalysis {
    /// Source PCM borrowed from the current assignment.
    SampleView sample; // the retained PCM this was prepared from
    /// Storage owned by the host and borrowed for this callback.
    const u32* words;
    /// Number of 32-bit elements available in the workspace.
    u32 word_count;
    /// Machine-defined metadata for sample preparation.
    u32 info;
};
#if defined(OPXY_SDK_V2)
inline namespace v2 {
#else
inline namespace v1 {
#endif
#if defined(OPXY_SDK_V2)
/// Whether the host should schedule another analysis slice.
enum class PrepareStatus : u32 {
#else
enum PrepareStatus : u32 {
#endif
    prepare_failed = 0,  ///< Stop preparation and discard incomplete analysis.
    prepare_done = 1,    ///< Publish the completed analysis for playback.
    prepare_running = 2, ///< Keep the workspace for the next bounded step.
};
// A machine declaring sampleAnalysis implements, in its namespace:
//   struct Preparation;  // job state, value-initialized before each sample
//   u32 analysis_words(const SampleView&);  // storage the sample needs; 0 declines it
//   bool prepare_begin(Preparation&, const SampleView&, u32* storage, u32 words);
//   PrepareStatus prepare_step(Preparation&, u32 frames, u32& cursor);
//       processes at most `frames` source frames; cursor reports progress.
//   bool prepared(const Preparation&, SampleAnalysis&);  // words is the storage
} // inline namespace
} // namespace opxy
