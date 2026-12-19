/// @file
// Stock Drumline's second page (docs/extensions/drumline-page.md): one extension per build
// declares the page's parameters in its extension.json ("drumline_page") and
// supplies this processor, which runs on each stock Drumline voice.
#pragma once
#include <opxy/hardware/audio_format.hpp>

namespace opxy {
namespace drumline {
const u32 frames = block_frames,         ///< Frame count, independent of channel count.
    sample_rate = hardware::kSampleRate; ///< Sampling frequency in frames per second.
/// Maximum controls on the Drumline secondary page.
const u32 max_parameters = 4;

// One hit's choices: each declared parameter's enum index, in declaration
// order, as the key held them when the hit started (a step's locks included).
// Entries past the declared parameters are 0.
/// Per-pad choices exposed to the extra Drumline page.
struct Choices {
    /// Discrete indices captured when the hit started.
    u8 choice[max_parameters];
};

// A voice's own state, zeroed before start(); the SDK keeps one per stock voice.
/// 32-bit scratch words reserved per Drumline voice.
const u32 voice_words = 8;
/// Scratch storage owned by one sounding Drumline hit.
struct Voice {
    /// Per-hit scratch storage cleared before start.
    i32 word[voice_words];
};

// Audio role: no allocation, blocking, I/O or drawing; bounded cost.
// Neither runs for a hit whose parameters other than sends are all at their
// defaults: that voice is stock's, bit for bit.
/// Per-hit setup and per-block rendering on the audio processor.
struct Processor {
    // The hit's first block, before process().
    /// Initialize per-hit processing before the first block.
    void (*start)(Voice& voice, const Choices& choices);
    // Each block of the hit: transform the voice's mono output, `frames` Q31
    // samples after stock's level and envelope and before its pan, in place.
    /// Process one audio block in place without allocating or blocking.
    void (*process)(Voice& voice, const Choices& choices, i32* block);
};
} // namespace drumline
} // namespace opxy
