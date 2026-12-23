# Sample engines

Read [the machine contract](../api.md), [parameters](../parameters.md) and [features](../features.md).
For a custom page, accept `const opxy::SampleScreenInput&` in the drawing callback.
See the [display guide](../display.md) for the generated frame and borrowed inputs.

## Sample engines

[sample_engine.hpp](../../sdk/include/opxy/sample_engine/SampleEngine.hpp) defines the sample
interface. A sample machine supplies `sample.cpp` with:

```cpp
struct Voice { ... };
void initialize(Voice&, const opxy::SampleView&);
void start(Voice&);
void render_sample(Voice&, const opxy::SampleBlock&);
```

`initialize` receives the read-only sample stock assigned to the voice, which
the SDK retains until the voice is destroyed; a view with no frames means
silence. `start` runs on each note. Never retain a block or its buffers.

The stock sampler a sample engine forks (`machine.json` `base`) sets how it
plays and which stock screen it uses. With `"base": "sampler"` it plays like
the stock sampler: one sample, played chromatically across the keyboard, its
root key playing it as recorded. With `"base": "drumSampler"` it plays like
the stock drum sampler: 24 pads, each with its own sample.

### Own screen

A sample engine forking the sampler (`"base": "sampler"`) may
draw its own screen over the sampler's page, as a synth draws its page: it declares
`resources.display` in `definition.json` and supplies `display.cpp` and
`panel.svg.fragment` ([Display API](../display.md)), and each build gives the
screen a page as it gives a synth's ([Identity](../rules.md#identity)). The screen covers the
sampler's page whenever a track using the engine is selected and that page is
showing; the stock sample browser and recorder keep their own pages. The
encoders then edit the engine's controls as on a synth's page:
a press switches between the first four controls and the second four, Shift
turns a continuous control in fine steps, an enum steps one choice per detent,
and edits are saved like a synth's. The engine plays the
sample between its outer markers; inner loop markers do not narrow it.
Display code can draw the sample from its
[overview](../display.md#sample-overview).

**What this gives up.** The own screen takes over the sampler page's encoders, so
the stock sampler's own controls are gone from it: a player can't set the sample's
start and end, its loop, its gain or the other things that page's encoders edit, from
there. `SampleBlock.region` still reports what the region holds: the whole sample when
one is newly assigned, or whatever a preset or the same track on the stock sampler
left. An instrument can give itself its own controls for these and read them in
`render_sample`, or hand some of them back to the stock page with `stockShift`.

**Stock controls on Shift (`stockShift`).** `resources.stockShift` lists, for
encoders 1 to 4 in order, which of the stock sampler page's controls Shift and that
encoder edit. Stock then edits, steps and saves the setting with the track, as on its
own page, and the engine reads it from `SampleBlock.region`:

| Name | Edits | On the stock page | Read from |
| --- | --- | --- | --- |
| `start` | Sample start | Encoder 1 | `region.begin` |
| `loopStart` | Loop start | Encoder 2 | `region.loop_begin` |
| `loopEnd` | Loop end | Encoder 3 | `region.loop_end` |
| `end` | Sample end | Encoder 4 | `region.end` |
| `direction` | Forwards or backwards | Shift + encoder 1 | `region.reverse` |
| `tune` | Tuning | Shift + encoder 2 | `region.pitch_cents` |
| `gain` | Sample gain | Shift + encoder 4 | `region.level` |
| `window` | The start and end together | Encoders 1 and 4 | `region.begin`, `region.end` |
| `loopWindow` | The loop start and end together | Encoders 2 and 3 | `region.loop_begin`, `region.loop_end` |
| `""` | The machine's own control, in fine steps, as without `stockShift` | | |

A window moves its two markers by the same turn, keeping its length, and stops at
the sample's ends. Each name may appear once; a list shorter than four leaves the
remaining encoders on fine steps. For example, a granular engine might choose:

```json
"stockShift": ["start", "end", "window", "gain"]
```

and a looping one `["loopStart", "loopEnd", "loopWindow", "tune"]`. Only Shift turns
on the engine's own page change; everything else stays as it was:

- Turns without Shift edit the machine's own controls, and a press still switches
  between its first four and second four.
- An encoder the list leaves empty keeps Shift's fine turn of the machine's control.
- The track's envelope, filter and LFO pages are stock's, with or without Shift.

The engine plays begin..end as before. The loop markers are reported for the engine
to use as it chooses; stock's own loop does not apply to it. Stock's loop crossfade
(Shift + encoder 3) and loop mode (Shift + encoder 3 press) aren't offered:
`SampleBlock` doesn't carry them. `stockShift` needs an own screen.
While Shift is held, the screen's input `shift` is 1, so it can show what Shift
edits; the [overview](../display.md#sample-overview) gives the start, the end and the
gain. The
stock sample browser and recorder are unaffected.

See [the resource table](../parameters.md#services) for optional services.

### Audio block

| `SampleBlock` field | Contract |
| --- | --- |
| `output` | 64 Q31 words, or with `stereoOutput` 64 interleaved left/right frames (128 words). Write every word |
| `parameters` | The track's eight live Q31 parameters; the first are the declared controls |
| `pitch` | 64 phase increments, as for a synth |
| `transport` | Advisory project tempo, 96-PPQN tick and play state |
| `region.begin`, `region.end` | The pad's trim, a half-open frame interval within the sample; empty means silence. With `drumControls`, the outer markers |
| `region.level` | Unsigned Q27 gain; `opxy::sample_unity_level` is unity |
| `region.reverse` | The pad's saved direction |
| `region.pitch_cents` | The pad's saved tuning, in cents |
| `region.loop_begin`, `region.loop_end` | the pad's loop markers, within the sample. No loop when `loop_begin` is at or past `end`; both are `end` where nothing sets a loop, as in a lazy-chop audition |
| `analysis` | This machine's completed analysis of the sample, or null while pending, declined or over budget |
| `settings` | The pad's saved settings, or `sample_defaults()` when it has none; 0 without `padSettings` |
| `output_channels` | 1, or 2 with `stereoOutput` |
| `track_transpose` | The track settings transpose, -36..36 semitones |
| `drum_transpose` | Drum sampler base: semitones from the note's pad to the played note (whole octaves), fixed at note start. 0 with the sampler base |
| `slicing` | A lazy-chop audition: traverse the supplied outer range once, forwards, using frozen settings, parameters and tempo. Ignore live trims, reverse and loop settings |

Source and output channel counts are independent. Stock envelopes, mixing and
project voice settings follow the callback.

### Slice timing

```cpp
void slice_clock(const opxy::SampleSlice&, opxy::SampleSliceRate&);
```

With `sliceTiming`, the GUI calls `slice_clock` with the loaded frame count and
file rate, outer range, pad settings, eight live parameters, track transpose and
project tempo captured when lazy chop starts. Return a nonnegative `numerator`
and positive `denominator` and `tuning`: source frames per 44.1 kHz output frame
are `numerator / denominator * tuning / 4096`. Account for the same timing and
pitch arithmetic as the audio renderer. This callback accesses no PCM or analysis.

The SDK sends the frozen configuration with the audition note. Audio receives
it in `SampleBlock` with `slicing=true`, transport stopped at tick zero, and
drum transpose zero. Subsequent cuts cannot change the audition range; control,
automation and master-tempo edits apply to the next audition. A renderer that
waits for analysis must keep the audition's source clock advancing while silent,
then resume at its elapsed position. Without this service, lazy chop uses one
forward pass of raw PCM at the original file rate. Ordinary notes use normal
machine playback.

### Pad settings

`PadSettings` is an unsigned value from 0 to 262143 (18 bits), stored in a
`u32`. The SDK reads existing 16-bit settings without changing
their values. For values above 65535, firmware built with older SDKs cannot read those extended values.

```cpp
opxy::PadSettings sample_defaults();
opxy::PadSettings sample_assign(const opxy::SampleAssignment&);
```

`sample_defaults` returns the settings of a pad that has none. `sample_assign`
runs when a file or a completed stock recording (`recorded`) is assigned to a
pad and returns the pad's new settings. It receives the file path
(`filename_bytes` long, not NUL-terminated, possibly null; null for a
recording), the loaded frame count (at most 882,000, or 1,048,575 in a build
with the `long_samples` capability) and rate, the project tempo, and in
`previous` the settings of the pad's replaced sample (`replacing`) or the
defaults. The new sample's trim spans its whole length; a replaced pad keeps
its pitch, reverse and volume. Settings survive project save exactly.

### Drum page

```cpp
void drum_control(opxy::PadSettings&, const opxy::DrumControl&);
void drum_panel(opxy::PadSettings, const opxy::SampleRegion& saved, opxy::Parameters live, opxy::DrumPanel&);
```

| Encoder | Main | Shift |
| --- | --- | --- |
| 1 | Pad pitch: ±12 semitones in ten-cent steps; press resets | Stock reverse |
| 2 | Stock start marker | Machine, knob 1 |
| 3 | Stock end marker | Machine, knob 2 |
| 4 | Machine, knob 3 | Stock volume |

`drum_control` receives each turn (signed direction) or press of a machine
encoder, with `shifted` set on the Shift row, and edits the settings. `held`
marks a turn while the encoder is held down; turning suppresses the click on
release. Machines decide how that gesture changes their stepping.
`drum_panel` receives the settings, the pad's saved region and the eight live
parameters audio uses, and reports the pad as the machine plays it: the live
pitch offset in cents (the page adds the pad's saved pitch), loop or play once,
direction, a Q31 scale of the saved volume, and two Shift captions of at most
15 characters, which replace the pan row. The panel arrives with pitch 0, the
saved direction and an unchanged level, so a machine sets what its controls
change. On the drum page `saved.level` is unity: stock keeps the pad's volume
separately, and `level` scales it. The SDK only projects the panel onto the
stock page, so a machine applies its live controls in one place for display
and audio. Callbacks are bounded and allocation-free.

Stock's page reads slots 0 to 3 as pitch, start, end and play mode. The SDK
replaces pitch and play mode with the panel's, so only slots 1 and 2, the start
and end trim overlays, reach stock directly; slot 0 keeps stock's ten-cent pitch
editing, -12..12 semitones. The machine defines the remaining slots in
`definition.json`. See [Timestretch](https://github.com/etcetc000/open-xy-core-machines/blob/main/machines/timestretch/controls.h).

### Sample analysis

```cpp
struct Preparation { ... };
opxy::u32 analysis_words(const opxy::SampleView&);
bool prepare_begin(Preparation&, const opxy::SampleView&, opxy::u32* storage, opxy::u32 words);
opxy::PrepareStatus prepare_step(Preparation&, opxy::u32 frames, opxy::u32& cursor);
bool prepared(const Preparation&, opxy::SampleAnalysis&);
```

[sample_analysis.hpp](../../sdk/include/opxy/sampling/Analysis.hpp) defines the
types. After a file is assigned to a pad, the SDK asks each analysis machine how
many words the sample needs (0 declines), allocates them from the stock heap
within that machine's budget, and runs `prepare_step` in bounded chunks on the
stock file worker until `prepared` publishes the immutable result. Nothing is
prepared while the sample browser is open, and a sample that does not fit stays
unanalyzed. Results are released before stock frees the sample. Whatever their
budgets add up to, the analysis machines in a firmware hold at most 2 MiB
together: a sample that would go over waits, as one over its machine's own
budget does, until a sample is released.

### Sample kernel



```cpp
struct SampleTaps { const i16* origin; u32 shift, last, reverse, channels, level; };
void sample_interpolate(i32* output, const u32* positions, u32 count, const SampleTaps&);
```

[sample_kernel.hpp](../../sdk/include/opxy/sampling/Kernel.hpp) is a sample voice's
second pass as one routine. The machine computes its playhead positions itself
(frames << `shift` plus a fraction, as many as the block plays); the routine
reads the two neighbouring frames at each, interpolates linearly with the
fraction's top 14 bits, applies the pad `level` (Q27, `sample_unity_level` is
unity) and writes `output[0 .. 2 * count - 1]` as interleaved stereo words
(a mono source gives both). Past `last` the next frame is the region's first;
`reverse` reads backwards from `origin`, which may be any `i16` address: a stereo
origin that is not 4-byte aligned is read in 16-bit halves rather than with a
32-bit load, which would fault on the device. Every position must be below
`frames << shift`; nothing checks it. `sample_interpolate_reference` in the
header defines every word; the host build runs it, and golden vectors in
`tests/test_sample_kernel.py` pin it. The device runs hand-written BF707 code
(`sdk/platform/blackfin/sample_kernel.s`), which no test in the SDK runs: the
SDK has no Blackfin simulator. Its words were compared with the reference's on a
BF707 simulator outside the SDK, and a test pins that code by digest, so any
change to it fails until it is compared again (the failure says how). About 15
cycles a frame at unity level, 24 (mono) to 32 (stereo) below 2^28, 51 above,
and about 6 more a frame for an unaligned stereo origin: counts from that
simulator, not from a device. The code, 2,872 bytes (a test checks the size when
the toolchain is present), sits in the module's normal text and is cached
like the machine's own code: the loops are short and run 64 frames at a time,
so they stay in the instruction cache after the first frame, and fast memory
is left alone. Only a build with a machine whose own C++ includes the header links it; other builds are byte-identical. When the machine or any of
its tests includes the header, its host tests (`sdk.py test`) link the host
build, `sdk/host/SampleKernel.cpp`.

```cpp
struct SampleFade { const u32* from; const u32* to; const u16* weights; };
void sample_crossfade(i32* output, const SampleFade&, u32 count, const SampleTaps&);
```

`sample_crossfade` mixes two playheads, as a grain splice does: each frame reads
`from[i]` and `to[i]` exactly as `sample_interpolate` would, mixes them as
`(a * (16384 - w) + b * w) >> 14` with `w = weights[i]` (0 to 16384; 0 gives
`from` exactly), then applies the level. The machine keeps every decision (when a
splice starts, the fade's shape and length) and hands over only the positions
and weights. `sample_crossfade_reference` defines it; about 40 cycles a stereo
frame in that simulator.

## Update part of an analysis

SDK 2 drum machines with `drumControls` and `sampleAnalysis` can set
`sampleRefresh` to 1. Use this for a derived buffer that depends on the
visible pad's controls. The SDK does not allocate a second buffer.

- In `drum_panel`, set `panel.request.values` on each paint. Use four
  words that identify all relevant settings. A zero first word stops new
  work. Show `panel.progress` only when `panel.previous` matches the request.
  Values 0 through 99 indicate work in progress, 100 means complete and
  101 means unavailable. During a step the panel can show the last completed progress value.
- Implement `u32 stable_words(const SampleAnalysis&)`. Return the fixed
  length of the read-only prefix. Use only immutable metadata. The SDK
  calls this function from audio and the file worker.
- Implement `u32 refresh(const SampleAnalysis&, u32* tail, const SampleRefresh&, bool restart)`.
  On restart, discard earlier work and mark the suffix invalid. Process one
  bounded step per call. Write only the words from `tail` to the end of the
  allocation. Return the progress value. Mark the result valid only after
  the last write. Never retain the supplied pointers.
- Check the word count and the stored settings on every audio block.
  While the worker writes, only the prefix is visible. Between steps,
  the suffix can contain an incomplete result. Fall back to live playback
  when the result is incomplete or the controls differ.

The file worker retains the sample for each step. Only the displayed pad
requests work. The GUI continues the last request for up to 3600 frames
between paints. A new paint updates the settings and progress. Leaving
the page stops new steps. A change of sample,
engine or settings can restart the job. A shared file has one analysis per
engine, even when several pads use it.
