# Synth voices

Read [the machine contract](../api.md), [parameters](../parameters.md) and [features](../features.md).
For a custom page, accept `const opxy::SynthScreenInput&` in the drawing callback.
See the [display guide](../display.md) for the generated frame and borrowed inputs.

A voice holds per-note state. `Shared` lives across voices. Use the generated
`params::Values` in `render` and `params::Id` in drawing code. Keep voice
allocation, initialization and reset out of the sample loop. Check
[release behavior](synth-release.md) before implementing a custom tail.

### Project clock

In SDK 2, set `"transport": 1` in `resources` and include
`<opxy/time/Transport.hpp>` in `core.h`. Add `const opxy::Transport& time`
after pitch in `render`, before any audio telemetry context. Omit the
resource to keep the original signature.

Read `time.bpm_x10` in tenths of BPM. Zero means the tempo is unavailable.
Use `time.playing` and `time.ticks96` (96 ticks per quarter note) to follow
the sequencer. The device supplies a snapshot at each voice render. Allow
for jumps at loop boundaries. Browser previews, host CPU tests and built-in synth
benchmarks simulate continuous playback at 120 BPM. Each device run starts
at tick zero, including each sweep setting. All voices in a mixed block
share one timestamp. The project transport stays stopped during profiling.
A standalone XYMod reads the project clock even during a benchmark. Use a
built-in build to measure a synth with simulated playback. Pass an explicit
snapshot in sound tests.

### Saved knob presses

A synth with exactly four active controls can use a knob press to change
saved settings, for example to reset a pair of controls together. Use
`"sdk": "^2.1"` and add `"synthPress"` to `experimental` in `machine.json`.
Set `"press": "action"` in `definition.json`. In the engine namespace, define

```cpp
inline void control_press(opxy::u32 encoder, opxy::i32* words) {
    words[encoder] = 0;
}
```

An unshifted press on the synth page supplies the knob position (0–3) and
a temporary copy of the eight saved parameter words. Edit only words 0–3,
using values from 0 through 0x7fffffff. The SDK discards the entire edit if
any value is negative or words 4–7 change. It writes changed controls one at
a time. Playback can observe intermediate values. The Shift row and step
locks are separate from these saved controls.

Keep the callback short and self-contained. It runs on the GUI processor.
Do not keep the pointer or access voice state. In the browser preview use
the Press button under a knob. A separately installed synth with this
feature requires a [loader](../loadable.md#a-machines-part) with interface
1.11 or later and the `synth.press` capability.

### A synth's Shift row

A synth may declare a **Shift row**: up to eight more controls,
which Shift and an encoder turn on its engine page, as Shift reaches the second
row of a `padMix` kit's or an effect's controls. With two pages
(`"press": "page"`), that makes sixteen controls: two pages of four, and a
Shift row under each. List them in `"shift"` in `definition.json`, declared as
parameters are; entry `i` sits under page `i / 4`, encoder `i % 4`, so a synth
of four controls may have four entries and a paged synth eight. An entry may be
`absent` to keep the later ones under their encoders:

```json
"press": "page",
"shift": [
  {"id": "noise", "label": "Noise", "default": 0, "caption": "stock00to99",
   "mapping": {"kind": "linear", "minimum": 0, "maximum": 1}},
  {"id": "octave", "label": "Octave", "default": 0.5, "caption": "enumLabel",
   "mapping": {"kind": "enum", "labels": [
     {"id": "downTwo", "label": "-2"}, {"id": "downOne", "label": "-1"},
     {"id": "centre", "label": "0"}, {"id": "upOne", "label": "+1"},
     {"id": "upTwo", "label": "+2"}]}}
]
```

`render` then receives sixteen words: the eight controls, then each entry's
word, in the same Q31 form as the controls, 0 beyond the row:

```cpp
const params::Values controls{parameters};
const opxy::i32 noise = controls.noise().toQ31();
const auto octave = controls.octave();
```

- **Steps.** A continuous entry moves in whole steps from 0 to 100, one a
  detent and up to four when turned fast, and plays step / 100 of full scale;
  an enum (at most 128 choices) moves one choice a detent and plays the middle
  of the choice's range, read as any enum control. Without a Shift row, Shift
  turns a synth's own controls in fine steps; with one, it turns the row.
- **Where it is kept.** In two words of the instrument track that no stock
  page, preset key or engine uses, which stock saves and loads with every
  pattern of the project ([firmware](../abi-1.2.1.md#a-synths-shift-row)).
  A project saved before the machine had its row, a new project and a track
  newly given the machine play the row's defaults.
- **Presets keep it**, as a drum kit's presets keep its keys: a preset saved on
  the OP-XY carries the row in its regions (Drumline's, with no sample), and
  loading it plays the row it was saved with. A preset without them, written without the row, plays the row's defaults. A
  preset in `definition.json` may set any of the row's controls; the rest keep
  their defaults. A preset file written by other tools carries the row as one
  region, `{"model": "fm slap", "params": [...]}`, its four `params` from
  `tooling.definitions.shift_preset_params`; one saved on the device is the
  surest form ([firmware](../abi-1.2.1.md#a-synths-shift-row)).
- **Locks per step**, as a `padMix` kit's Shift fields lock: hold a step, hold
  Shift and turn; the step plays that entry at the value turned to, and turning
  it back to the track's value unlocks it. A lock acts from the step's note
  start on every voice the track is sounding, as a stock lock does, and copies,
  pastes and saves with its step. Recording a Shift turn without a step held
  changes the row, and records nothing. With slide on, the row's locks don't
  slide. Locks on the page's eight controls, and the LFOs that reach them, are
  stock's, unchanged; the LFOs don't reach the row, and the track menu's
  scramble leaves it alone.
- **What it costs.** Presets and locks use the drum kits' preset hooks and
  the `padMix` kits' step-lock service, so a build with a Shift-row synth links them: about 86 KiB
  of module memory, most of it the lock pool, once for the whole build.
- **Showing it.** While Shift is held, the stock header names and captions the
  entries under the page the encoders are on. A machine drawing its own header
  reads the row from [`opxy/synth/Synth.hpp`](../display.md#a-synths-shift-row),
  and the [two-page header](../display.md#two-page-header) shows all of it in both
  rows, as a `padMix` kit's header shows its two Shift rows: page 1's entries on
  top, page 2's under them, the page the encoders are on bright. A press of any encoder switches pages with Shift held too, and the row
  follows, so Shift and a press reach page 2's entries without letting go, as
  on a `padMix` kit.
- **Where it runs.** Instrument tracks 1–8; a synth with track control can't
  have one. Browser previews show each entry as a control of its own: editing
  one shows the row, and their audition plays it. The workbench's **Shift**
  holds the row in the header and **Press** switches pages, with Shift on or
  off, as on the device.

## Audio buffers and ownership

[opxy/hardware/AudioFormat.hpp](../../sdk/include/opxy/hardware/AudioFormat.hpp) defines the callback types.

| Argument | Contract |
| --- | --- |
| Voice state | SDK-owned, correctly aligned storage; the engine initializes all sound fields |
| `Output` | Writable signed Q1.31 buffer: 64 mono words, or 128 interleaved words with `stereoOutput: 1`; write every sample |
| `Parameters` | Read-only normalized Q31 words, eight; the declared controls in order, then zero. Sixteen for a synth with a [Shift row](#a-synths-shift-row): then the row's eight |
| `Pitch` | Read-only 64-word unsigned phase-increment buffer, modulo 2^32 cycles |

Pointers are non-null, aligned and non-overlapping. Do not retain borrowed
buffer pointers beyond the call. `round(normalized * 2147483647)` produces a
control word. Physical units are the engine's mapping, not the buffer format.
Use [Q31 helpers](../../sdk/include/opxy/math/Q31.hpp) for defined multiply/rounding;
phase arithmetic wraps instead of saturating like audio.

Callbacks perform bounded work without allocation, blocking, file access,
logging or graphics. Device amplitude envelopes, filters and mixing follow the
oscillator callback; the browser supplies a simpler audition gate and mixer.

### Output gain

`render`'s samples are where a voice is tightest: a sample past full scale
clips there. After the render stock scales every voice, a synth's, a drum
kit's or a sample engine's, SDK machine or stock engine alike: it scales the
samples by an eighth and by an engine level, 1/32 for stock's
synths and samplers and for SDK machines, together with velocity, the
amplitude envelope, pan and the track's gain. So a full-scale voice reaches
its track's sum about 48 dB below full scale, and eight in phase about 30 dB
below; from there to the main mix every stage saturates at full scale.

A machine that should play louder than its render's full scale allows
declares `"outputGainDb"` in `resources`: a number of dB from 0 to
30.1. Stock asks each voice's method table once a block for its engine level;
the SDK answers with stock's level raised by that gain, so the voice is louder
from there on while its samples keep their own scale. Clipping a hot render
to get the same loudness loses peaks; this does not, and costs nothing per
sample. Keep the render at most half scale, leaving room for its own peaks,
and set the loudness here.

At 30.1 dB the level is unity: a full-scale voice then reaches the track's sum
18 dB below full scale, and eight in phase reach it. Below that, with at most
eight voices on the track (stock's limit) and velocity, pan and the track's
gain at or below unity, nothing after the render can clip on the track. A louder track drives the main mix, the
sends and the master chain harder, as a loud stock track does. The browser's
audition does not apply the gain. A machine without the key, or with 0, keeps
stock's level, and its adapter is the same as before.

## Lifecycle

Every synth implements four callbacks in its declared namespace:

```cpp
struct Voice { ... };   // one voice's state
struct Shared { ... };  // state shared by every voice; empty when nothing is shared

void initialize(Voice& voice, Shared& shared, opxy::u32 owner);
void start(Voice& voice, Shared& shared, opxy::u32 owner);
void destroy(Voice& voice, Shared& shared, opxy::u32 owner);
void render(Voice& voice, Shared& shared, opxy::u32 owner,
            opxy::Output output, opxy::Parameters parameters, opxy::Pitch pitch);
```

A synth declaring [`audioTransport`](../display.md#audio-snapshots)
takes a final `const opxy::AudioContext&` in `render`.

SDK 2.1 adds an experimental strike callback for synths. Set
`"sdk": "^2.1"` and include `"synthVelocity"` in the `experimental` list in
`machine.json`. This enables the callback for built-in synths, [machine
files](../loadable.md#a-machines-part) and [previews](../preview.md#local-automation).
A split synth file requests the `synth.velocity` capability so older bases reject
it. Existing synths with a helper named `note` keep their original behaviour
unless they opt in. Drum kits keep their existing callbacks.

Define this free function in the machine namespace:

```cpp
void note(Voice& voice, Shared& shared, opxy::u32 velocity);
```

The adapter calls `initialize`, `note`, then `start` for a newly assigned
voice. An in-place restart on a held voice calls `note` then `start` **without
another `initialize`**. A note waiting for a voice gets its latest velocity
when it starts. A note cancelled while waiting gets no callback.

Store the strike in each `Voice`. The adapter clamps velocity to 1–127.
The host CPU estimate and starter sound tests supply 127. Use it to shape
the attack or timbre. Stock already applies velocity to gain after `render`.
On OS 1.2.1, a built-in synth that mapped velocity to pitch reproduced
all six tested MIDI velocities on an OP-XY (16, 32, 56, 80, 104 and 127).

Use the exact signature above. Argument-dependent lookup must find `note` in a namespace associated
with the underlying `Voice` or `Shared` type. If you alias both types from
elsewhere, a `note` defined only in the aliasing namespace is invisible.
The compiler rejects near matches such as `const Shared&`, `int` velocity
or a velocity passed by reference, including `const opxy::u32&`. Opting in requires a callback the adapter can find.

### Original note key

To distinguish the played key from the changing pitch buffer, use
`"sdk": "^2.1"` and add `"synthNoteKey"` to the `experimental` list in
`machine.json`. Replace the three-argument start callback with

```cpp
void start(Voice& voice, Shared& shared, opxy::u32 owner, opxy::u32 key);
```

The fourth argument is a MIDI key from 0 to 127, or 128 when unknown.
Check the range before indexing a table. A waiting voice receives the
key from its latest start. Pitch bends and legato changes without a new
start leave that identity alone. Continue to use the pitch buffer for
the sounding frequency. The callback runs on the audio thread.

This option works with or without `synthVelocity`. When both are enabled,
`note` delivers velocity immediately before `start`. Browser previews use
the played key and the host CPU test uses A4 (69). Key-aware synths
package their own voice adapter in a [whole file](../loadable.md#a-machines-part).

Storage begins zeroed; `owner` is a stable nonzero voice ID, the stock voice
index plus one. A large voice may declare `static constexpr unsigned
zeroed_bytes` (a multiple of 4 for word stores) to have only that leading
prefix zeroed when it goes to an owner; the rest keeps earlier contents, so
the machine must write it before reading it. This zeroing runs in the
note-start path once per voice, so a chord pays it in one block. Each of the machine's `voiceCapacity` voices serves one owner at
a time: `initialize` runs when a voice goes to an owner and establishes all
sound state; `start` runs on each note; `destroy` releases anything the voice
holds in `Shared`, once stock has stopped rendering its note (it ended, or
stock took it and restarted the index) or another note has taken the voice.
The adapter notices an ended note within about three blocks while the machine
renders other notes; after the machine's last note it notices at the next note
start. A taken note renders one last block fading to silence, then renders
silence; no voice index ever fails, whatever the capacity.
Callbacks run serially per voice. The browser preview's voice stealing and
panic use the same callbacks, but the preview always keeps 8 voices and takes
the oldest at once: it does not model `voiceCapacity`, stock's renders, the
spare or the fade. The SDK adapter owns the firmware object header,
method table and voice pool; none of that belongs in `Voice`.

[LeasePool](../../sdk/include/opxy/system/LeasePool.hpp) provides fixed typed resources.
`acquire` reuses an owned slot or clears the free/oldest slot; `get` verifies
ownership; `release` cannot free a stolen lease. The engine decides how a
voice behaves after losing a resource. This pool has no locks and requires
serialized access.

### Idle cut

A synth or kit may tell the SDK that a voice can no longer get louder, so the
project's idle threshold (the `release_floor` setting) can end it once it is
quiet, as stock's release floor ends a released synth note:

```cpp
bool settled(const Voice& voice, const Shared& shared);   // optional; in the machine namespace
```

Return true only when nothing can raise the voice's output again: its note is
released (or it is a one-shot), nothing is scheduled (a pending note, a ratchet,
a second stage), and no control or modulation the engine reads per block can
bring energy back. An LFO that can swell a decaying tail means the voice is not
settled. While it returns true, the adapter compares each block's peak against
the note's own peak so far; after 8 blocks in a row at or below the threshold
times that peak, the voice fades out (a synth over one block, through stock's
own kill; a kit over two, through the adapter's choke fade) and is freed. A new note on the
voice starts a new peak. With the setting off, or without `settled`, nothing
changes, and a machine without it links none of the idle cut. Only a build that
selects the `idle` capability ([CPU capabilities](../cpu-capabilities.md#idle); deprecated,
not in the `cpu` extension, `sdk.py build` only) asks
`settled` at all: without it the voice adapters carry none of the idle cut's
state or calls, whatever the engine defines. The browser preview does not model it.

### Track stage

A synth may process its track's voices together, as one stereo
signal: a chorus or widener that belongs to the track rather than to
each voice. It declares `trackStage` in `resources` and defines, in its
namespace:

```cpp
struct TrackState { ... };   // one per instrument track; storage starts zeroed

void track_reset(TrackState& state, Shared& shared, opxy::u32 track);
void track_process(TrackState& state, Shared& shared, opxy::u32 track,
                   opxy::Output sum, opxy::Parameters parameters, opxy::u32 voices);
```

| Argument | Contract |
| --- | --- |
| `sum` | The track's voice sum, 64 interleaved left/right frames (128 Q31 words), read and overwritten in place; a word left alone passes as it is. Always stereo, for mono and `stereoOutput` synths alike, since stock pans each voice into it |
| `parameters` | The track's words as its voices get them in the same block, with parameter locks and the track's LFO modulation as stock leaves them after the voice loop (modulation stock applies to a single voice is not in them): the declared controls in order, then zero; sixteen with a [Shift row](#a-synths-shift-row) |
| `voices` | How many voices stock rendered on the track this block; with 0 the sum is silent |
| `track` | The instrument track, 0..7 |

The sum holds every voice of the track after stock's per-voice filter,
amplitude envelope, pan and gain. Everything else comes after the stage: the
track's volume, scene mute and group level, its meter, and the main mix, tape,
aux output and both sends, which all get the processed sum, as from an insert
before the fader. Stock mixes each voice about 48 dB below the full scale
`render` writes (less by the synth's [output gain](#output-gain)), so the sum
has ample headroom: eight voices at half scale sum to about -36 dBFS. Keep the stage's
nominal gain at unity, saturate (the [Q31 helpers](../../sdk/include/opxy/math/Q31.hpp)),
and do not rely on the absolute level. A synth's [audio
snapshots](../display.md#audio-snapshots) come from its voices' `render`, before the
stage. A stage declaring `audio: 1` (with the display's `audioTransport`)
can also publish: `track_process` then takes a final `const opxy::AudioContext&` for
its track, on the words its voices publish to, after them in the block, so it can
show the track's own sound on the synth's screen.

`track_process` runs once per block on each instrument track that holds the
synth, in the same block as its voices: the SDK adds no latency. `track_reset`
runs before it whenever a track takes this synth, including each track's first
block after startup, after the SDK zeroes that track's state. A project load
that leaves the synth on a track keeps its state. Stock does not mix a MIDI
track at all, so a track switched to MIDI and back to the synth keeps its state
without a reset. The callbacks follow `render`'s rules, run serially on
the audio role and get the same `Shared` as the voices; the voices do not learn
their track. The [CPU diagnostic](../profiling.md#what-is-measured) also calls them, as
track 0 on a state of its own: keep per-track data in `TrackState`, not in
`Shared` indexed by track.

`trackStage` declares the state and how long the stage can still sound once
the track's voices stop:

| Key | Meaning |
| --- | --- |
| `stateBytes`, `stateAlignment` | `TrackState` size (whole words) and alignment (4 or 8), checked against the compiled type |
| `tailFrames` | Frames the stage can sound after its input stops, at most 2^24 (6.3 minutes), or `"unbounded"` |
| `audio` | Optional, 0 or 1 (needs the display's `audioTransport`): `track_process` takes the synth's `const opxy::AudioContext&` after `voices` ([audio snapshots](../display.md#audio-snapshots)) |

While the stage sounds after the track's last voice, stock keeps mixing the
track as if a voice still played. Once the track has had no voice, and the
stage's output has stayed below the idle floor (64 raw, as for [idle
sends](effect.md#idle-sends)), for its tail plus 64 blocks of margin, the stage
**sleeps**: `track_process` is not called and the sum stays silent until the
next block with a voice, which resumes on the state as it was. A stage that
can sound without voices (noise, an LFO driving a resonance, feedback at a gain
of 1 or more) must declare `"unbounded"`, which never sleeps. Sleeping is part
of the stage, not a [CPU capability](../cpu-capabilities.md).

Memory is 8 × `stateBytes` of module memory, counted in the synth's share. The
SDK zeroes a track's whole state in the block the track takes the synth, so a
large state costs that block more. The stage runs once for each track that holds the synth. A build with a stage adds a
check to every instrument track's block (whether the track holds a stage); a
build without one is unchanged. A synth's [CPU record](../profiling.md) times its
stage too, in a run of its own, counted once per track beside a voice. The browser preview does not model the stage.
