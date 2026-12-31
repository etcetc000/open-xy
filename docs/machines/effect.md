# Send effects

Read [the machine contract](../api.md), [parameters](../parameters.md) and [features](../features.md).
For a custom page, accept `const opxy::EffectScreenInput&` in the drawing callback.
See the [display guide](../display.md) for the generated frame and borrowed inputs.

## Effects

[effect.hpp](../../sdk/include/opxy/effect/Effect.hpp) defines the effect interface. An
effect supplies `fx.cpp`, which includes its `core.h`, with these callbacks in
its namespace:

```cpp
struct State { ... };
void initialize(State& state);
void process(State& state, opxy::Channel left, opxy::Channel right,
             opxy::Parameters parameters);
```

Stock constructs an effect in place in its send slot on the audio thread and
calls `initialize`, which runs again on an engine reset, so keep it short;
storage starts zeroed. `process` runs once per
64-frame block on the stereo send buffers and replaces them in place: `left`
and `right` are distinct 64-word Q31 buffers. `parameters` holds the stock
eight-word vector of normalized Q31 words; the first are the one to eight
declared controls. Do not depend on the absolute level of the send buffers.

`State` is at most `opxy::effect_state_bytes` (476) with alignment at most 4.
No destructor ever runs, so it holds no resources. The generated adapter
checks both limits at compile time. Effects use the stock FX page, with any controls after the fourth as
[alternates](../parameters.md#alternate-controls) or a [second page](#effect-pages-and-shift-rows). The [workbench](../preview.md#send-effects) previews them beside a synth.

### Idle sends

With the `idle` capability ([deprecated](../cpu-capabilities.md#idle), not in the `cpu`
extension; `sdk.py build` only), a send with nothing to play is not processed.
Once its input, its effect's output and the send's result have all stayed
below the idle floor (64 raw, 2^6, in raw bus units: silence on the send bus) for the effect's **hold**, with its controls, the tempo, the
play state and the send's filter unchanged and no effect change, fade or
engine reset pending, the send skips `process` and outputs silence. The first
block that breaks any of those conditions, such as input at the floor, runs
`process` again on the state as it was. Time an effect counts itself (an LFO
phase, a sample count) pauses while its send is idle.

The hold is the effect's tail plus 64 blocks (93 ms) of margin, in 64-frame
blocks. The tail is `"tailFrames"` in `resources` if the effect declares it:
how many frames it can still sound after its input stops, at most 2^24, or
`"unbounded"`, which never idles the send. Without it, the tail is
the longest a plain line of 16-bit mono samples in the effect's memory holds,
half its [`bufferBytes`](#effect-buffers) in frames (262,144 frames, 5.9 s, for
the largest buffer), but the hold of an effect that declares nothing is never
shorter than 2,112 blocks (3.07 s).

An effect that can sound without send input **must** declare `"unbounded"`:
one that self-oscillates or feeds back at a gain of 1 or more, one that makes
sound of its own (noise, crackle, clicks, an LFO driving a resonant filter, a
transport-driven generator), or one that plays another source (such as the
live input). Idling skips `process`, so such an effect would freeze silent
until send input came back, however long its hold. An effect that keeps audio
longer than the derived figure in its memory, such as 8-bit samples, a line
written at a reduced rate, or a looper or freeze, must declare `tailFrames`
(or `"unbounded"`); an effect that cannot sound on its own after its input
stops may declare `0` to idle sooner. Stock's delay, reverb and chorus get the hold
of a 512 KiB request read the same way: 4,160 blocks (6.0 s).

## Effect pages and shift rows

An effect with five to eight controls may declare `"press": "page"`,
as a synth does: a press of any encoder on its send page switches all four
positions between its first four controls and the rest.

An effect may also declare a **shift row**: one to four enum
controls in `"shift"` in `definition.json`, which Shift and the send page's
four encoders choose, one choice per detent, while the page shows their names
and choices. They suit routing and modes, such as an order or a source. All
their choices together are at most 1,048,576 combinations; the first choice of
each is what a new project starts with. With a shift row, Shift no longer
turns the effect's continuous controls in fine steps.

`process` then receives twelve words: the eight controls, then each shift-row
control's chosen word, read as any enum control:

```json
"shift": [
  {"id": "order", "label": "Order", "default": 0, "caption": "enumLabel",
   "mapping": {"kind": "enum", "labels": [
     {"id": "tpes", "label": "TPES"}, {"id": "teps", "label": "TEPS"},
     {"id": "ptes", "label": "PTES"}]}}
]
```

```cpp
const auto order = params::Values{parameters}.order();
```

Its `State` is then 4 bytes smaller than otherwise (the slot keeps the send's
number). See the [firmware contract](../abi-1.2.1.md#effect-pages-and-shift-rows).

### Effect pages

An effect may draw its own page on the send tracks: it declares
`resources.display` and supplies `display.h`, `display.cpp` and
`panel.svg.fragment`, exactly as a synth does ([display API](../display.md)).
Each build's layout then gives it a page from 82..255 beside its effect
number, as it gives a synth its own. Stock shows the page an effect's
record names on M1 of a send, so the page replaces stock's FX page there; its
header names and captions the effect's controls, or its shift row's while
Shift is held, and the display reads them all, the shift row too
([input](../display.md#effect-pages)). The
[workbench](../preview.md#send-effects) draws it on send track 14. An effect that
comes to draw its own page keeps its effect number and is given a page in its
firmware's layout.

In a build with a [`third_send` extension](../extensions.md#third-send), every
send effect is also listed on the third send, Aux 5, where it runs as on FX II,
its own page and shift row included; its buffer is FX II's slot's scratch,
past what FX II's own effect can use.

### Effect buffers

An effect that needs memory beyond its state, such as a delay line, declares
`"bufferBytes"` in `definition.json` `resources`: whole words, at most 524288
(512 KiB). Its `process` takes
the buffer:

```cpp
void process(State& state, opxy::Buffer buffer, opxy::Channel left,
             opxy::Channel right, opxy::Parameters parameters);
```

`buffer.words` is the send slot's scratch memory, `buffer.count` words long;
stock delay and reverb use the same memory. Its `State` is at most
`opxy::effect_buffered_state_bytes` (472). The buffer:

- **Is never cleared:** it holds whatever the slot's previous effect, or this
  one before an engine reset, left. Read only what the effect has written since
  `initialize`, for example by counting the words written.
- **Is empty outside a send:** `buffer.words` is null and `buffer.count` 0;
  write silence then.
- **Is per send:** an effect on both sends gets two buffers.
- **May live in on-chip L2:** with the [`l2_data`](../cpu-capabilities.md#l2_data)
  capability a send's buffer may be placed in spare on-chip L2 instead of the
  scratch memory. Nothing changes in the API and an effect declares nothing
  new: assume neither its address nor the kind of memory behind it.

### Tempo

An effect declares `"transport": 1` in `resources` to receive the
audio clock's tempo, read once per block, after the buffer if it has one:

```cpp
void process(State& state, opxy::Buffer buffer, const opxy::Transport& transport,
             opxy::Channel left, opxy::Channel right, opxy::Parameters parameters);
```

`transport.bpm_x10` is the tempo in tenths of BPM, or 0 when there is none
(see [`opxy/time/Transport.hpp`](../../sdk/include/opxy/time/Transport.hpp)). Sample
engines get the same transport in their `SampleBlock`, and drum kits through
[`drum_transport`](drum.md#synthesis-drum-kits). A control with
`"caption": "division"` and a linear 0..1 mapping picks one of stock delay's
note lengths, an eighth of its travel each: 1/32, 1/32 dotted, 1/16, 1/16
dotted, 1/8, 1/8 dotted, 1/4 and 1/2. `opxy::music::fromControl(control)` selects a division.
`opxy::music::sixteenths(division)` gives its length in sixteenths of a quarter note, and
the send page shows the length's name in place of the number, as for stock
delay's Size.

An effect whose page shows its own audio ([audio snapshots](../display.md#audio-snapshots)) takes `const opxy::AudioContext&` after `parameters` and publishes
its send's words there.

`process` writes only the wet return. An effect may declare `dryParameter` in
`machine.json`, naming a control with a linear 0..1 mapping. The adapter returns
that control's raw Q31 word to the stock source mixer. Raising it restores dry
source level without reducing the wet return. For one isolated send with effective
send weight `s` and Dry `d`, the source dry factor is `1 - s*(1-d)`. At full send,
Dry zero removes the source dry and Dry one retains it; at zero send, dry stays
unchanged. Do not add clean audio inside `process` to implement this control.
Without `dryParameter`, the adapter returns unity to preserve the source dry.
Instead, an effect may fix its Dry with `dryLevel` in `machine.json`,
a number from 0 to 1. An effect that mixes its own dry, as a box of effects
inline does, declares 0: at full send a track then goes wholly through it.

When a send's effect changes, stock fades the old effect's return out over 4
blocks, builds the new one and fades it in over 5. A declared Dry, control or
fixed, follows that fade: the adapter answers `1 - g*(1-d)` with `g` the send's
fade gain for the block, so the source dry rises as the return falls and falls
as it rises, and a change to or from any other effect leaves no gap or step in
the track's sound. At full gain the answer is `d` itself. An effect without a
declared Dry answers unity throughout, as before.

### Bus shift

An effect written for audio near Q31 full scale, while the send bus it runs on
sits lower, declares `"busShift": N` in `resources`, an integer
from 0 to 12 bits; 0, or leaving it out, changes nothing. Its adapter then
raises both channels' 64 words by N bits, saturating at the Q31 limits, before
`process`, and lowers `process`'s result by N bits, rounded to nearest with
halves rounding up, after it. The shift row's words and the effect's
parameters are not shifted. A word below 2^(31-N) in magnitude comes back
unchanged through an effect that passes it on; louder input clips at that
level, N times 6 dB under full scale. The `idle` capability's floor does not
follow N: it is 64 raw (2^6) in raw bus units for every effect, so only silence idles a
send.
An effect whose output or result rests at 64 raw or more with no input (a DC
offset, a limit cycle in a truncating feedback path) never idles: it costs its
whole call every block while it is loaded. The floor is chosen, not derived from what
the bus can carry: well under the send levels the author read on one OP-XY, and above the
small residue a stock effect was seen to leave at rest in a simulator outside this
repository (both observations this repository cannot reproduce).

**Choosing N.** The level the send bus runs at depends on the project: how many
tracks send, at what send amounts and levels. It is not documented by stock and
the SDK cannot measure it for you. There is one observation, not a
measurement: on a test build, a temporary on-screen readout of the highest set
bit was read by eye with one track's send at maximum and a 9-bit raise. It moved
between bits 23 and 28, counting bits 0 to 31, 6 dB each, with bit 31 full
scale. At the top of that range N = 9 leaves 2 to 3 bits (12 to 18 dB) before
clipping, more at the bottom of it. That is one project on one device, not a
nominal level, and several loud tracks sending at once sum on the bus and need
more headroom. Pick N from the headroom you want to keep, not from the largest
value: an effect that adds gain needs a smaller N, one bit less for each 6 dB it
adds. Nothing checks N at build time, because the bus level is only known
while a project plays; listen for flat-topped peaks on loud sends.

[`SendBus.hpp`](../../sdk/platform/opxy-1.2.1/audio/SendBus.hpp) holds the shifts. On
the device they compile to about 18 instructions a frame, 6 to raise and 12 to
lower both channels, so about 1,150 a block plus memory stalls. That count is
from the compiled code, not a measurement. The SDK's CPU figures for an effect,
both the host estimate and the device benchmark, time `process` alone. They
leave out this shift and feed `process` near full-scale input rather than a
raised bus, so add the shift's cost to them yourself.
