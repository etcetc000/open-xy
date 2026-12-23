/// @file
#pragma once
#include <opxy/hardware/AudioFormat.hpp>
#include <opxy/sampling/Analysis.hpp>
#include <opxy/sampling/SampleView.hpp>
#include <opxy/time/Transport.hpp>

namespace opxy {
// An 18-bit value (0..262143) the machine defines and the SDK saves with each
// pad (padSettings). Its meaning belongs to the machine.
/// Saved sample-machine options packed into one unsigned word.
typedef u32 PadSettings;
// SampleRegion.level is unsigned Q27: this is unity gain.
/// Unity sample gain in unsigned Q27.
const u32 sample_unity_level = 1u << 27;

// The playing voice's pad region, read once per block. Bounds are half-open,
// clamped to the sample; an empty interval means silence.
/// Playback bounds, loop and gain within an assigned sample.
struct SampleRegion {
    /// First included source frame.
    u32 begin;
    /// Exclusive end of the active range.
    u32 end;
    /// Playback gain for the active region.
    u32 level; // unsigned Q27 gain; sample_unity_level is unity
    /// Read toward lower source indices when set.
    bool reverse;
    /// Live transposition in hundredths of a semitone.
    i32 pitch_cents; // the pad's saved tuning, in cents from the sample's root
    // The pad's loop markers, within the sample: the stock sampler
    // page's loop start and end. There is no loop when loop_begin is at or
    // past end, and both are at end where nothing sets a loop.
    /// First source frame replayed on wrap.
    u32 loop_begin;
    /// Exclusive end of the repeated region.
    u32 loop_end;
};

// A sample being assigned to a pad, before stock publishes the new region.
/// Metadata delivered when a sample is assigned or replaced.
struct SampleAssignment {
    /// The file's path, filename_bytes long, not NUL-terminated; may be null.
    const char* filename;
    /// Path length in bytes, independent of termination.
    u32 filename_bytes;
    /// Frame count, independent of channel count.
    u32 frames; // loaded frames
    /// Sampling frequency in frames per second.
    u32 rate; // source sample rate
    /// Tempo in tenths of BPM, zero when unavailable.
    u32 bpm_x10; // project tempo, as Transport::bpm_x10
    /// Whether the pad already held a sample with saved settings, which the machine may keep.
    ///     Otherwise previous is sample_defaults().
    bool replacing;
    /// Saved options to carry over when replacing a sample.
    PadSettings previous;
    // A completed recording from the stock recorder rather than a file
    // (a file's filename may be null too).
    /// Source came from a completed stock recording.
    bool recorded;
};

// Drum page (drumControls). A machine-routed encoder event: zero-based knob,
// turn direction, press, and whether Shift is held.
// held is true for a turn while the encoder is physically held down.
// pressed is a separate click; turning suppresses that click on release.
/// Encoder action delivered to a sample-based drum machine.
struct DrumControl {
    /// Physical encoder, zero through three.
    u32 knob;
    /// Signed encoder movement.
    i32 direction;
    /// True on a down transition, false on release.
    bool pressed;
    /// Shift was down at the gesture.
    bool shifted;
    /// A turn occurred while the encoder was pressed.
    bool held;
};
// What the drum page shows for the selected pad, as the machine plays it with
// the track's live parameters applied. The SDK only projects these values. It
// passes the panel in with pitch 0, the saved direction and an unchanged level,
// so a machine sets what its controls change.
/// Borrowed controls for editing the drum sampler page.
struct DrumPanel {
    /// Live transposition in hundredths of a semitone.
    i32 pitch_cents; // live offset in cents; the SDK adds the pad's saved pitch
    /// Loop the region while active.
    bool repeat; // loop (true) or play once (false)
    /// Read toward lower source indices when set.
    bool reverse; // the direction the pad plays in
    /// Q31 multiplier relative to the saved pad level.
    u32 level; // Q31 scale of the pad's saved volume; 0x7fffffff leaves it unchanged
    /// Two terminated captions, at most 15 visible characters each.
    char shifted[2][16]; // two NUL-terminated Shift captions of at most 15 characters
    /// GUI selection counter. Changes when the displayed pad or sample path changes.
    u32 selection;
    /// Last file-worker request for this source. Compare with the desired settings.
    SampleRefresh previous;
    /// Progress for previous, from 0 to 100. A value of 101 indicates failure.
    u32 progress;
    /// Set this on each paint to request a bounded sampleRefresh step.
    SampleRefresh request;
};

// Frozen controls for a forward, one-pass lazy-chop audition. The source range
// is the waveform's outer range; live trim/reverse/loop controls do not change
// that range while taps divide it. No PCM or analysis is accessed by this
// GUI-side timing callback.
/// Frozen assignment and controls for one forward lazy-chop audition.
struct SampleSlice {
    u32 frames,  ///< Frame count, independent of channel count.
        rate,    ///< Sampling frequency in frames per second.
        bpm_x10; ///< Tempo in tenths of BPM, zero when unavailable.
    /// Source bounds and playback settings captured for this block.
    SampleRegion region;
    /// Packed per-pad options saved with the assignment.
    PadSettings settings;
    /// Normalized control words for the current callback.
    const i32* parameters;
    /// Semitone adjustment supplied by stock at playback.
    i32 track_transpose;
};
// Source frames per 44.1 kHz output frame, multiplied by unsigned Q12 tuning.
// Denominator and tuning must be positive; a zero numerator means no advance.
// The same frozen inputs drive audition audio; the GUI converts this ratio
// into source frames per elapsed second.
/// Rational conversion between playback and source frames.
struct SampleSliceRate {
    u32 numerator,   ///< Ratio converting output time to source frames.
        denominator, ///< Ratio converting output time to source frames.
        tuning;      ///< Fine pitch adjustment supplied by the sample assignment.
};

// One audio block. All pointers are borrowed for this call. Analysis is
// immutable and can be absent while preparation is pending, unsupported or out
// of cache budget; it belongs to the same retained PCM as the voice.
/// One playback block with borrowed region, pitch, parameters and output.
struct SampleBlock {
    /// Writable output for all 64 frames.
    Output output; // 64 words, or 64 interleaved L/R frames when output_channels is 2
    /// Normalized control words for the current callback.
    Parameters parameters; // the track's eight live Q31 parameters
    /// Borrowed per-frame playback increments.
    Pitch pitch;
    /// Borrow the latest sequencer clock and tempo.
    Transport transport;
    /// Source bounds and playback settings captured for this block.
    SampleRegion region;
    /// Read-only prepared data for the assigned sample.
    const SampleAnalysis* analysis;
    /// Packed per-pad options saved with the assignment.
    PadSettings settings; // the pad's saved settings or sample_defaults(); 0 without padSettings
    /// Number of interleaved channels, one or two.
    u32 output_channels; // 1 or 2 (stereoOutput)
    /// Semitone adjustment supplied by stock at playback.
    i32 track_transpose; // track settings transpose, -36..36 semitones
    // Page 7: semitones from the note's canonical pad to the played note (a
    // multiple of 12), captured at note start. 0 on page 2.
    /// Semitone adjustment supplied by stock at playback.
    i32 drum_transpose;
    /// The host is collecting slice boundaries.
    bool slicing; // forward, one-pass audition using frozen outer bounds
};
} // namespace opxy
