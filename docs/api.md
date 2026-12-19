# Engine API

A machine is a folder under `machines/` named after the machine. Every kind has
`machine.json` and `definition.json`; the C++ it supplies depends on its kind:

| Kind | C++ the machine supplies | Example |
| --- | --- | --- |
| `synth` | `engine.cpp` with `Voice`/`Shared` state, `display.cpp` and `panel.svg.fragment`; `control.cpp` with [track control](#track-control) (SDK 1.9) | [2op FM](https://github.com/etcetc000/open-xy-core-machines/blob/main/machines/fm2op/engine.cpp), [Macro Osc](https://github.com/etcetc000/open-xy-core-machines/blob/main/machines/macroosc/engine.cpp) |
| `drum` | The synth callbacks and drawing display, plus per-key model/control callbacks ([synthesis drum kits](#synthesis-drum-kits)), from SDK 1.8 | Independent model selection on 24 keys |
| `sample` | `sample.cpp` with `Voice` state; the stock sampler it forks provides its screen, or from SDK 1.8, forking the sampler, optionally its own (`display.cpp` and `panel.svg.fragment`) | [Timestretch](https://github.com/etcetc000/open-xy-core-machines/blob/main/machines/timestretch/sample.cpp) |
| `effect` | `fx.cpp` with `State`; the stock FX page is its screen, or its own (SDK 1.7) | [Ring Mod](https://github.com/etcetc000/open-xy-core-machines/blob/main/machines/ringmod/fx.cpp) |

The [first-machine walkthrough](first-machine.md) creates a standalone synth
and previews it without native integration. SDK adapters own allocation,
C linkage and stock registration.

## Choosing an SDK contract

The machine manifest selects the C++ contract independently of the definition schema.
A version such as `1.47` keeps the original headers, callback signatures and optional
player fields. The beta accepts `"sdk": "^2.0"` or `"sdk": ">=2.0 <3"` for the
v2 contract. Both kinds of unit can link in one image. Use the ordinary public include
paths. The SDK supplies the right defines for each compilation.

In v2 the display callback receives a borrowed `opxy::SynthScreenInput`,
`KitScreenInput`, `SampleScreenInput`, `EffectScreenInput` or `PlayerScreenInput`.
The shared `ScreenInput` exposes `track()`, `noteStarted()`, `normalized(id)`,
`ampEnvelope()`, `isShiftHeld()` and the `audio`, `encoders` and `levels` members.
The first frame after reset or a track change establishes a baseline. Use the typed
`track_control::Input` and `track_control::Overlay` for control callbacks. Use
scoped paint, path, preparation, instrument, note source and update enumerators.
The old segments and master filter headers remain available to v1 only.

Features move from experimental through stable and deprecated to removed.
Opt in by listing only the names you use in the manifest, for example
`"experimental": ["romFloat"]`. Experimental APIs may change without a major
version bump. The v2 machine names are `romFloat`, `hidePages`, `step`,
`globalState`, `ampEnvelope` (the kit resource) and `settled`. Extensions use
`usbHost`. For kit editing use `modelEdit` in place of `parameterEdit`.
See [player lifecycle](player-lifecycle.md) and [local prototypes](extensions.md#local-platform-extensions).

## Platform rules

These come from the stock firmware, not from SDK convention. Breaking one
fails the build or, for the artwork rule, halts the device's SVG parser.

| Area | Rule |
| --- | --- |
| Machine folder | C++ source, metadata, artwork, engine-specific generators and sound tests; Blackfin assembly only as [native routines](#native-routines) in `native/` |
| C++ | Freestanding C++17 (GNU dialect on the device), without the standard library: no exceptions, RTTI, static constructors, allocation, OS headers, `#if`, inline assembly or platform macros |
| Callbacks | Bounded work per 64-sample block; no blocking, logging, file access or graphics from audio callbacks |
| Synth controls | Four control positions, plus up to four alternates and a [Shift row](#a-synths-shift-row) of up to eight (SDK 1.13); values arrive as Q31 and the stock menu stores Q15 defaults |
| Audio | 64 frames at 44.1 kHz, Q31 output peaking at most at half scale; mono by default, optional stereo for synths (SDK 1.12) and sample engines |
| Identity | The name follows the [identity rules](#identity) and never changes once published; a firmware's [layout](#identity) gives the numbers |
| Sample engines | The sample is read-only and borrowed for the voice's lifetime |
| Effects | State fits in 476 bytes and holds no resources (no destructor ever runs) |
| Artwork | At most four decimal places and no exponent notation in any number; explicit paint on every leaf; no `style`, events or external references |

The [firmware contract](abi-1.2.1.md) explains where each rule comes from.

## Memory and limits

Every selected machine and the SDK share **one 2032 KiB module region**: code,
constant data and zero-initialized state together. It is the 2 MiB the
firmware reserves from its heap, minus 16 KiB of relocated stock tables (3920 KiB
with the builder's [experimental 3.84 MiB option](builder.md#capacity-and-machine-numbers), which
`sdk.py build --memory expanded` offers too). There
is no per-machine allowance: a build that does not fit names each machine's
share (the builder draws the shares in its memory bar and says only how far over), and `sdk.py compile` and the builder's memory meter report the same
figures for standard memory. State usually dominates, since a synth's voice pool is
`voiceBytes × (min(voiceCapacity, 27) + 1)`: stock never sounds more than 27
notes, and one spare voice serves a note that ended as another starts. The SDK
adds 12 bytes per stock voice index (3 KiB) and 16 per voice.

From SDK 1.19, a synth whose voice pool is larger than 128 KiB keeps its voices
outside the module, in an arena the SDK reserves from the stock heap the first
time the synth registers on the audio role at boot
([heap voices](abi-1.2.1.md#synth-voices)). Nothing needs declaring: the pool
size decides. Raising a large synth's `sdk` to 1.19 or later therefore moves its
voices to the heap. The heap is DDR cached like the module, so the voices run
the same, at the cost of a pointer load and an index multiply wherever a voice
is reached. Only the 3 KiB of handles and 16 bytes per voice stay in the module.
A machine declaring an older SDK keeps every voice in the module, as before.

Heap voices are held from boot until the OP-XY is switched off, unlike sample
analysis memory, which comes and goes with samples. How much of the stock heap
stays free under a heavy project has not been measured, so a collection's heap
voices may take at most 1 MiB, apart from the analysis budgets. `sdk.py compile`
lists each heap synth's arena; the builder's memory meter shows only module
memory. The 1 MiB is checked over the whole collection a build or browser kit
is made from, not each selection. Should the heap refuse at boot, that synth
plays silence.

The builder's experimental 3.84 MiB option shrinks the stock heap to make room in
module memory, so with it a large pool stays in module memory like any other:
the memory meter counts the voices, and a selection they do not fit is refused,
saying the voices are in module memory with this option. The browser kit
carries the synth's units built for this ([heap voices](abi-1.2.1.md#synth-voices));
a heap synth without them is refused with the option. `sdk.py build --memory expanded`
builds those units the same way, so its module and OS equal the builder's.
Nothing changes with standard memory.

The limit applies to what someone installs, not to the whole catalog. When a
collection doesn't fit at once, `sdk.py compile` links Open-XY's own machines
and requires each other machine to fit on its own; the builder refuses a
selection that doesn't fit.

| Limit | Value | Why |
| --- | --- | --- |
| Module memory | 2032 KiB for the selected machines | Firmware heap reservation minus the relocated tables |
| Heap voices | Pools over 128 KiB (SDK 1.19); 1 MiB for a collection; in module memory with the experimental 3.84 MiB option | Stock heap held from boot; its headroom is unmeasured |
| Voices | 1..256 per machine | Stock voice indices |
| Effect state | 476 bytes | The 480-byte stock FX slot minus its object header |
| Synth controls | 4 positions, at most 8 parameters, and a Shift row of at most 8 (SDK 1.13) | The stock four-knob page and eight-word parameter vector; the row takes two spare track words |
| Sample and effect controls | 1..8 | The stock eight-word parameter vector |
| Control labels | 8 characters | The stock parameter page |
| Display shape | ≤ 4 paths of ≤ 64 points, ≤ 512 nodes (more than 256 need `"sdk": "1.8"`), ≤ 16 text slots (more than 4 need `"sdk": "1.3"`), ≤ 16 palette entries; a synth's or effect's [extended drawing](display.md#extended-drawing) (`"sdk": "1.20"`; a drum kit's or a note player's page `"1.28"`) up to 32 paths sharing 256 points | Fixed-size renderer object and frame |

`voiceBytes`, `sharedBytes` and display state have no limit of their own
beyond whole words and module memory. Browser previews run 8 voices in
2 MiB of fixed WebAssembly memory, with growth disabled. This browser allowance
does not change the native collection's module limit or measure its footprint.
A drum preview auditions one parameter set across its voices; the device provides per-key drum settings.

## CPU

The OP-XY renders every voice and effect in 64-sample blocks, 1.45 ms each, on
one Blackfin core that also runs its own engines, sequencer and effects. A
machine's cost adds up per sounding voice and per track that uses it. The SDK
reports a host estimate during development; catalog submissions require the
separate [hardware measurement](profiling.md) of average and peak CPU.

`python sdk.py test` prints an estimate for synths and effects in **Blackfin
instructions per 64-sample block**, at the machine's heaviest control setting.
It times the machine's render (or `process`) on your computer against a
reference loop in the same run, a table oscillator through a one-pole filter
of known Blackfin instruction count (about 590 per block), so the figure is
about the same on any computer:

```text
CPU estimate (host-timed; not measured on the device): Karplus about 7,700 Blackfin instructions per voice block at its heaviest setting. Aim for at most 15,000; for scale, 2op FM about 14,000, Macro Osc (Braids) about 9,000
```

| Per 64-sample block | Aim for at most | Likely to drop audio above | Core machines |
| --- | --- | --- | --- |
| A synth voice | 15,000 | 24,000 | 2op FM about 14,000, Macro Osc (Braids) about 9,000 |
| An effect, once per track | 30,000 | 48,000 | Ring Mod about 10,500 |

Above the aim, make the machine lighter where you can; above the second limit,
measure it on a device with many notes held across tracks. Instructions are
not cycles: pipeline stalls add some. And the estimate understates what the
host does fast and the Blackfin does not:

- **Division** has no hardware instruction and costs tens of cycles on the
  device. Divide once per block, or use a table or a reciprocal. For a 16-bit
  quotient by a divisor below 32768, such as a sub-sample edge position,
  [`divide.hpp`](../sdk/include/opxy/divide.hpp)'s `quotient16` is exact and
  inline: 17 single-cycle divide steps on the device.
- **Floating point** has no hardware either. Keep audio in integers, or let a
  machine that needs float, audio included, run it in the chip's
  [boot ROM](#rom-float), whose results it then follows;
  [`q31.hpp`](../sdk/include/opxy/q31.hpp) has the fixed-point helpers: a
  saturating multiply, (SDK 1.7) a saturating add and (SDK 1.16) a saturating
  left shift, `shift_left`, one instruction each on the device. Use it rather
  than `<<`, which wraps. SDK 1.18 adds `subtract`, an arithmetic
  `shift_right` and `saturate` (a 64-bit value into Q31), and 1.15 helpers in
  [`q15.hpp`](../sdk/include/opxy/q15.hpp): `saturate`, `add`, `subtract`,
  `normalize` (shift out redundant sign bits), `multiply` (truncating) and
  `multiply_nearest` (rounding). `multiply` is the 1.15 product of two `i16`
  values; `product` stays the integer 16 x 16 product of two words' low halves.
  `q31::saturate` is a short compare and select; the others are one or two
  instructions on the device. All give the same results on the host. None
  reads or sets the rounding mode: `multiply_nearest` rounds an exact tie in
  the processor's current mode (unbiased, to even, after reset; the host
  always rounds to even), so do not depend on which way a tie falls. SDK 1.29
  adds more of the processor's own operations, one instruction each: `q15::half`,
  `q15::subtract_wrapped` (wraps instead of saturating), `q31::shift` (an
  arithmetic shift by a signed count, -31..31: right when negative, wrapping
  left when positive), and pairs, two 1.15 values in one word such as a stereo
  frame: `q15::pack`, `low`, `high`, `multiply_pair` (both halves times one
  value, truncating as `multiply` does) and `add_pair` (saturating per half);
  `low` and `high` are plain C. Call these instead of writing inline assembly:
  every assembly statement in the two headers declares the arithmetic flags
  (ASTAT and CC) changed, except `q31::add` (ASTAT only) and `product` (none),
  so code that moves from the same instruction written out with the same
  declarations keeps its object code. The two namespaces share names, so call
  these qualified (`q15::saturate`, `q31::saturate`).
- **64-bit arithmetic** and floating point may need software helpers. The
  build links only the required authenticated [arithmetic runtime](toolchain.md)
  members; their code counts toward module memory.
- **Per-sample work that changes only per block**, such as coefficients and
  increments, belongs outside the sample loop.
- **Loops inside a large render** often aren't compiled as hardware loops: GCC
  then tests and branches on every sample. Give each hot sample loop a small
  function of its own (`__attribute__((noinline))`), with the state it needs
  copied into locals and written back after.
- **Rare branches** in a sample loop, such as a wrap or a discontinuity, can
  cost several cycles on every sample if GCC makes the common path the taken
  one. Mark them `__builtin_expect(condition, 0)` so the common path falls
  through, or make them branch-free.
- **16 x 16 products** that GCC widens into 32-bit multiplies cost more:
  [`q15.hpp`](../sdk/include/opxy/q15.hpp)'s `product` is always the one
  16-bit multiply.
- **Dispatch per sample** through a chain of sections or modes (`switch` on
  an order, an on/off test) costs branches on every sample. Run each section
  over the whole block in turn instead.
- **A hot loop the compiler schedules poorly** can become a machine's own
  hand-written [native routine](#native-routines), once the C++ is as lean as
  it gets.

Measure and publish the required [hardware CPU readout](profiling.md) before
submitting a catalog entry: add both average cost (`block_percent`) and worst
observed block (`peak_percent`) from the generated report. A low average can
hide a short spike; host estimates do not satisfy either measurement requirement.

## Native routines

A machine can carry its own Blackfin assembly for a few hot loops. Each routine
lives in `native/<name>.s` beside a C++ header holding its declaration and a
portable C reference, and `native/<name>.json` describes it. A firmware build
assembles the routine and links it into that machine alone, counted in its
memory; host tests, CPU estimates and browser previews run the reference.
Write the reference first: **the C reference defines the behaviour.** The
routine must compute exactly what it does, sample for sample, for every input
the manifest's `range` admits. Check that on a simulator or the device before
publishing; the SDK checks only the routine's shape. Macro Osc's `native/` in
the [core machines](https://github.com/etcetc000/open-xy-core-machines) holds
six routines and its tests of their references.

```text
mymachine/
  native/gain.s      the device routine
  native/gain.json   its manifest
  native/gain.hpp    its declaration and C reference, included by the machine's C++
```

The header names both with `OPXY_NATIVE` from
[`native.hpp`](../sdk/include/opxy/native.hpp), which picks the routine in a
firmware build and the reference everywhere else, so machine C++ still needs no
`#if`. The two must have the same type, which the macro checks:

```cpp
#pragma once
#include <opxy/native.hpp>
#include <opxy/types.hpp>

extern "C" void mymachine_native_gain(opxy::i32* samples, unsigned count, opxy::i32 gain);

namespace mymachine {
// The definition: each sample's high half times gain (0..32767), doubled.
inline void gain_reference(opxy::i32* samples, unsigned count, opxy::i32 gain) {
    for (unsigned i = 0; i < count; ++i) samples[i] = (samples[i] >> 16) * gain * 2;
}
inline void apply_gain(opxy::i32* samples, unsigned count, opxy::i32 gain) {
    OPXY_NATIVE(mymachine_native_gain, gain_reference)(samples, count, gain);
}
}
```

```asm
/* mymachine_native_gain: native/gain.hpp's gain_reference on the device. */
.section .text
.align 4
.global _mymachine_native_gain
.type _mymachine_native_gain, STT_FUNC
_mymachine_native_gain:
    CC = R1 == 0;
    IF CC JUMP .Ldone;                /* a loop count of 0 would still run once */
    P0 = R0;
    P1 = R1;
    LSETUP (.Lstart, .Lend) LC0 = P1;
.Lstart:
    R0 = [P0];
    R0 = R0.H * R2.L (IS);
    R0 <<= 1;
.Lend:
    [P0++] = R0;
.Ldone:
    RTS;
.size _mymachine_native_gain, .-_mymachine_native_gain
```

```json
{
  "symbol": "mymachine_native_gain",
  "stackBytes": 0,
  "range": "gain 0..32767, any count",
  "reference": "mymachine::gain_reference (native/gain.hpp)"
}
```

| Manifest field | Meaning |
| --- | --- |
| `symbol` | The routine's C name, `<id>_native_<name>`: the machine's own prefix, so routines of different machines never collide. The unit exports this one symbol |
| `stackBytes` | The most stack the routine takes below its caller's SP, pushed registers and `LINK` frame included, the functions it calls aside; a multiple of 4, at most 2048. The build's audio stack bound counts it, and the build fails if the routine's measured frame is larger |
| `range` | The inputs the routine supports, for its readers. The header sends calls outside it to the reference |
| `reference` | Optional: the C reference that defines it |
| `stateBytes` | Optional: writable `.data` and `.bss` bytes the routine keeps between calls, such as a cache; 0 (none) by default |

A routine follows the compiler's calling convention, which the C++ calling it
relies on:

- **Arguments** arrive in R0, R1 and R2. The caller reserves 12 bytes for them
  at the top of its frame, so a fourth argument is at `[SP + 12]` on entry and a
  fifth at `[SP + 16]`. A result returns in R0.
- **R4 to R7 and P3 to P5 are preserved**: push the ones the routine uses
  (`[--SP] = (R7:4, P5:3);`) and pop them before `RTS`. FP and SP are preserved
  too, and RETS when the routine calls anything. R0 to R3, P0 to P2, I0 to I3,
  M0 to M3, B0 to B3, A0, A1 and ASTAT are free to use, except ASTAT's
  rounding mode (`RND_MOD`): code built by the SDK never changes it, so a
  routine that sets biased rounding saves ASTAT, calls nothing while it is set
  and restores it before it returns.
- **L0 to L3 are zero on entry and must be zero on return**: compiled code
  addresses through I0 to I3 assuming no circular buffer. A routine that sets an
  L register for a circular buffer clears it again before it returns.
- **Hardware loops** (LC0/LT0/LB0 and LC1/LT1/LB1) are free to use: compiled
  code never keeps a loop running across a call. Leave each loop through its
  bottom, or clear its LC before jumping out early, so no loop stays armed. The
  usual Blackfin rules apply: a loop count of 0 still runs the body once, and a
  loop body does not end in a jump, call or return.
- **The stack** moves only by push, pop, `LINK`/`UNLINK` and `SP += constant`,
  the forms the build's stack analysis measures.

Before compiling, `sdk.py test` and the firmware build refuse:

- assembly anywhere but `native/<name>.s` (vendored code, never built, aside),
  a unit without its manifest, or a manifest without its unit;
- sections other than `.text` and `.rodata` (and `.data` and `.bss` with
  `stateBytes`), section flags, directives that pull in or generate text
  (`.include`, `.incbin`, `.irp`, macros with arguments; a macro without
  arguments only repeats statements the checks see) or change linkage (`.weak`,
  `.comm`), and exports other than the manifest's symbol;
- supervisor and system instructions (`RAISE`, `EXCPT`, `IDLE`, `CLI`, `STI`,
  returns other than `RTS`, `TESTSET`, cache flushes), the system registers
  (`SYSCFG`, `SEQSTAT`, `RETI` and the other return registers, `USP`), writes to
  the cycle counters, which profiling owns, and a memory-mapped register's
  address set as a constant high half of a pointer or index register;
- an indirect `CALL`, whose callee the stack analysis cannot follow (an indirect
  `JUMP` stays inside the routine), any other way of moving SP, and an L
  register set and never cleared.

The firmware build checks the assembled object again: its sections, and one
global function in `.text`, the manifest's symbol. These are cheap checks of a
routine's shape, not proof of what it computes: that is the reference's, and
the machine's tests'.

## Definition

Every machine kind keeps its controls in `definition.json` (for example
[2op FM's](https://github.com/etcetc000/open-xy-core-machines/blob/main/machines/fm2op/definition.json)); the
[validator](../tooling/definitions.py) rejects missing or unknown fields.

| Field | Contract |
| --- | --- |
| `schema` | 1 |
| `id` | The machine's name; also its C++ namespace |
| `name` | Display name |
| `parameters` | Ordered controls, each with `id`, `label`, `default`, `mapping`, `display`: four to eight for a synth (see [alternate controls](#alternate-controls)), exactly eight for a drum kit, one to eight for a sample engine or effect, four for a note player or five to eight for one whose press switches the page (SDK 1.16); an effect's after the fourth are alternates on its send page, a paged player's its second page. Labels are at most eight letters, digits or spaces |
| `shift` | Optional: an effect's [shift row](#effect-pages-and-shift-rows) (SDK 1.7), a synth's [Shift row](#a-synths-shift-row) (SDK 1.13) or a player's [Shift layer](#a-players-shift-layer-sdk-116) (SDK 1.16) |
| `presets` | Named maps containing exactly the declared controls (a Shift row's aside); may be empty |
| `resources` | What the kind declares about its storage (below) |

Controls are finite numbers in [0, 1]. Mappings support `linear`
(`minimum + (maximum - minimum) * value`), three or more increasing `anchors`
interpolated evenly, `power` (`maximum * value^exponent`, exponent other than 1),
`exponential` (`minimum * (maximum/minimum)^value`) and `enum`. Display formats
are `ratio`, `percent` (the normalized value scaled to 0.0–100.0, without a suffix), `bipolar` (a -1..1 value as a signed
percentage), `duration`, `semitones`, `enum` and `division` (SDK 1.2: one of
stock delay's eight note lengths, below). Mappings describe
the control for previews and the builder; the C++ applies its own mapping. Enum quantization matches the native Q31-to-Q15 path.
On the device, a synth's or send effect's enum of up to 255 choices moves one
choice per encoder detent (two when turned fast), in plain and locked edits
alike, and stores the middle of the choice's range; a larger enum keeps stock's
0..99 stepping. Its value text on the engine or send page is the selected
choice's label.
Parameter order and mapping changes affect saved sounds; the
[UX conventions](ux.md) cover direction, defaults and adding parameters. The stock parameter
page shows labels in lower case.

### Alternate controls

A synth's first four parameters belong to the four encoder positions of its
page. Up to four more are alternates: each also names its position with
`"control": 0..3`. Pressing that encoder cycles the position through its own
parameter, then its alternates in parameter order; turning it edits the one
shown, whose title and stock percentage the page shows. Every parameter keeps
its own slot in the eight-word vector, so `render` receives all of them and
presets, projects and the catalog's defaults store each one. The selection is
per track, starts on the position's own parameter and is not saved. The track
menu's scramble randomizes alternates along with the first four; an empty
placeholder among the alternates keeps its value. Display
inputs carry each position's shown value, its parameter index (`shown`) and
every parameter's value (`slots`), so a [header value](display.md#frame)
can format whichever is shown while dials follow their own parameters.
Browser previews show the parameter last edited at each position.

A send effect's parameters after the first four are alternates on its send
page in the same way. Each may name its position with `"control": 0..3`;
without one, parameter `i` alternates on position `i - 4`. A press cycles the
position, its turns edit the parameter shown, and the page shows that
parameter's title and value. When an effect is put on a send, the SDK stores
its fifth to eighth defaults as stock stores its first four, so `process`
receives them before they are first edited. A send effect's LFOs keep stock's
four destinations, its first four parameters.

A synth with five to eight parameters may declare `"press": "page"` at the
top of `definition.json`: pressing any encoder switches the whole page. Each
position may have at most one alternate. Positions without an alternate show
and edit their original parameter on both pages, with one saved value, not a
duplicate parameter. Eight-parameter pages require SDK 1.3; partial second
pages require SDK 1.4. The four `shown` entries identify the selection: look
for any alternate, since the first column may be shared.

Browser previews select a page when editing one of its distinct parameters;
editing a shared control keeps the current page. Use the SDK's
[two-page header](display.md#two-page-header) for fixed rows, active-row
emphasis and motion. `sdk.py new` supplies it by default. Macro Osc is the
[worked reference](https://github.com/etcetc000/open-xy-core-machines/blob/main/machines/macroosc/definition.json).

A synth or drum kit for which a stock instrument page means nothing (one that makes no
sound of its own, say) may declare `"hidePages"` at the top of
`definition.json` (SDK 1.9), listing `"envelope"` (M2), `"filter"` (M3) or both. A
drum kit's M3 is its [track filter](#synthesis-drum-kits), shown unless hidden. On its
track, those keys then leave the page shown as it was, and selecting the track
while another track shows a hidden page shows the engine page. The SDK
corrects the page once per GUI tick, so the hidden page may flash for a frame.
The LFO page (M4) always stays on instrument tracks. Aux replacements own their
pages and receive their page keys directly; see [aux tracks](#aux-tracks).

A synth may leave a slot empty yet keep later parameters at their indices
(projects save by index): declare it
`{"id": ..., "label": "", "default": 0, "mapping": {"kind": "linear", "minimum": 0, "maximum": 1}, "display": "percent", "absent": true}`,
with no preset entry. It belongs to no position, so no press selects it; an
empty own slot still starts its position's cycle, so the press reaches the
position's alternates. Its title is empty and a turn on it changes nothing; a
machine's display can blank its value with header text `" "`. A paged synth
may give an absent slot after the first four a `control`: that position's
second page is then the empty slot, blank and inert, rather than its
first-page parameter again.

On instrument tracks, the Value, Random and Element LFOs can target every
declared parameter of a custom synth or sample engine, including all eight
when present. Destination names follow parameter order regardless of which
alternate the engine page shows. Synth destination icons follow each
parameter's assigned encoder, including alternates that share an encoder.
Sample-engine icons repeat for the second row of four controls. Turning
stops at the first and last declared destination; pressing cycles through
the declared destinations and wraps to the first. Extended machines use
eight selector positions, bounded to their declared count. A retained
destination beyond the machine's count resolves to its last parameter in
audio, labels and icons. Stock engines and
machines with at most four parameters retain stock selection. When opening
projects saved with older firmware, reselect LFO engine destinations on
machines with more than four parameters: their saved selector values now
address eight slots instead of four.

On custom synth engine pages, Shift + turn edits the same visible parameter
at one tenth of the normal rate, unless the synth has a [Shift row](#a-synths-shift-row). Enum choices keep their one-choice stepping.
Synth amounts and bounded positive anchor-ratio captions show one decimal
place; amounts omit the percent suffix. A machine's display can replace them with
its own [header text](display.md#frame). Custom send effects also
use the slower Shift rate for continuous controls, with stock FX captions
except for `enum` and `division` controls.

A sample engine declares `voiceCapacity`, 27 to 256 (below 256: SDK 1.17): stock's voice manager
has 27 voice wrappers and passes each one's number, 0..26, as the voice index,
and the adapter binds a voice to its sample when created, so it keeps one per
index. Each voice costs the machine's voice size plus the adapter's own state, so
27 is the smallest image. Below 256, an index at or above the capacity (which
stock is not known to pass; indirect calls were not traced) gets a shared silent
object and adds one to `<prefix>_voice_refusals`, an exported per-engine word
that nothing in the SDK reads: a debugger, a simulator or a build's own code may. It also declares the
optional [sample services](#sample-engines) it uses. An effect requires no resources (`{}`). Any kind may
also declare `deviceIdentity` (SDK 1.30) to read the [device identity](#device-identity), and
`romFloat` (SDK 1.34) to run its float maths in the chip's [boot ROM](#rom-float).
A synth declares:

| Field | Required value or meaning |
| --- | --- |
| `voiceBytes`, `voiceAlignment` | `Voice` size (whole words) and alignment, checked against the compiled type |
| `voiceCapacity` | Notes that sound at once, 1..256. Stock plays at most 8 notes per track and fades a note it takes, so 8 keeps a machine on one track within its own voices; allow 8 for each track it plays on at once. Values above 27, stock's voice slots, keep 27 voices plus the spare (28). Every voice index the adapter answers, 0 to 255, shares these voices and one spare ([synth voices](abi-1.2.1.md#synth-voices)) |
| `sharedBytes` | `Shared` size, or 0 when `Shared` is empty |
| `outputPeakQ31` | Positive declared oscillator peak; the preview uses it for audition gain |
| `stereoOutput` | Optional integer 0/1 (SDK 1.12): write 64 interleaved left/right frames, 128 words |
| `releaseCallback` | Optional integer 0/1 (SDK 1.12): receive the [voice release event](synth-release.md) |
| `display` | The screen's frame budget; see the [display API](display.md) |
| `trackControl` | Optional: the [track control](#track-control) state's `stateBytes` and `stateAlignment`, and optionally `unique`, `savedBytes`, `aux` and `sharedLfo` |
| `trackStage` | Optional (SDK 1.24): the [track stage](#track-stage)'s `stateBytes`, `stateAlignment` and `tailFrames`, and from SDK 1.27 an optional `audio` |
| `deviceIdentity` | Optional integer 0/1 (SDK 1.30, the key itself, even as 0): read the [device identity](#device-identity); any kind may declare it |
| `romFloat` | Optional integer 0/1 (SDK 1.34, the key itself, even as 0): the machine's own single-precision float add, subtract, multiply, divide and integer conversions, and four maths functions, run in the chip's [boot ROM](#rom-float); any kind may declare it |
| `outputGainDb` | Optional number of dB, 0 to 30.1 (SDK 1.47, the key itself, even as 0): raise the level stock gives each voice after `render` ([output gain](#output-gain)); drum kits and sample engines may declare it too |

The SDK never runs constructors or destructors for `Voice`, `Shared` or
`DisplayState`: their storage starts zeroed and the callbacks set it up.
Exceptions and allocation are not supported.

### A synth's Shift row

A synth may declare a **Shift row** (SDK 1.13): up to eight more controls,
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
  {"id": "noise", "label": "Noise", "default": 0, "display": "percent",
   "mapping": {"kind": "linear", "minimum": 0, "maximum": 1}},
  {"id": "octave", "label": "Octave", "default": 0.5, "display": "enum",
   "mapping": {"kind": "enum", "labels": ["-2", "-1", "0", "+1", "+2"]}}
]
```

`render` then receives sixteen words: the eight controls, then each entry's
word, in the same Q31 form as the controls, 0 beyond the row:

```cpp
const opxy::i32 noise = parameters[8];
const opxy::u32 octave = ((static_cast<opxy::u32>(parameters[9]) >> 16) * 5) >> 15;
```

- **Steps.** A continuous entry moves in whole steps from 0 to 100, one a
  detent and up to four when turned fast, and plays step / 100 of full scale;
  an enum (at most 128 choices) moves one choice a detent and plays the middle
  of the choice's range, read as any enum control. Without a Shift row, Shift
  turns a synth's own controls in fine steps; with one, it turns the row.
- **Where it is kept.** In two words of the instrument track that no stock
  page, preset key or engine uses, which stock saves and loads with every
  pattern of the project ([firmware](abi-1.2.1.md#a-synths-shift-row)).
  A project saved before the machine had its row, a new project and a track
  newly given the machine play the row's defaults.
- **Presets keep it**, as a drum kit's presets keep its keys: a preset saved on
  the OP-XY carries the row in its regions (Drumline's, with no sample), and
  loading it plays the row it was saved with. A preset without them, saved
  before SDK 1.13 or written without the row, plays the row's defaults. A
  preset in `definition.json` may set any of the row's controls; the rest keep
  their defaults. A preset file written by other tools carries the row as one
  region, `{"model": "fm slap", "params": [...]}`, its four `params` from
  `tooling.definitions.shift_preset_params`; one saved on the device is the
  surest form ([firmware](abi-1.2.1.md#a-synths-shift-row)).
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
  reads the row from [`opxy/synth_shift.hpp`](display.md#a-synths-shift-row),
  and the [two-page header](display.md#two-page-header) shows all of it in both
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

[opxy/audio.hpp](../sdk/include/opxy/audio.hpp) defines the callback types.

| Argument | Contract |
| --- | --- |
| Voice state | SDK-owned, correctly aligned storage; the engine initializes all sound fields |
| `Output` | Writable signed Q1.31 buffer: 64 mono words, or 128 interleaved words with `stereoOutput: 1`; write every sample |
| `Parameters` | Read-only normalized Q31 words, eight; the declared controls in order, then zero. Sixteen for a synth with a [Shift row](#a-synths-shift-row): then the row's eight |
| `Pitch` | Read-only 64-word unsigned phase-increment buffer, modulo 2^32 cycles |

Pointers are non-null, aligned and non-overlapping. Do not retain borrowed
buffer pointers beyond the call. `round(normalized * 2147483647)` produces a
control word. Physical units are the engine's mapping, not the buffer format.
Use [Q31 helpers](../sdk/include/opxy/q31.hpp) for defined multiply/rounding;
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
declares `"outputGainDb"` in `resources` (SDK 1.47): a number of dB from 0 to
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

A synth declaring [`audioTransport`](display.md#audio-snapshots) (SDK 1.27)
takes a final `const opxy::AudioContext&` in `render`.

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

[LeasePool](../sdk/include/opxy/lease_pool.hpp) provides fixed typed resources.
`acquire` reuses an owned slot or clears the free/oldest slot; `get` verifies
ownership; `release` cannot free a stolen lease. The engine decides how a
voice behaves after losing a resource. This pool has no locks and requires
serialized access.

### Idle cut

SDK 1.22. A synth or kit may tell the SDK that a voice can no longer get louder, so the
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
selects the `idle` capability ([CPU capabilities](cpu-capabilities.md#idle); deprecated,
not in the `cpu` extension, `sdk.py build` only) asks
`settled` at all: without it the voice adapters carry none of the idle cut's
state or calls, whatever the engine defines. A machine declaring an SDK before 1.22
is never asked, even if its namespace defines a `settled`. The browser preview does
not model it.

### Track stage

SDK 1.24. A synth may process its track's voices together, as one stereo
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
nominal gain at unity, saturate (the [Q31 helpers](../sdk/include/opxy/q31.hpp)),
and do not rely on the absolute level. A synth's [audio
snapshots](display.md#audio-snapshots) come from its voices' `render`, before the
stage. A stage declaring `audio: 1` (SDK 1.27, with the display's `audioTransport`)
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
their track. The [CPU diagnostic](profiling.md#what-is-measured) also calls them, as
track 0 on a state of its own: keep per-track data in `TrackState`, not in
`Shared` indexed by track.

`trackStage` declares the state and how long the stage can still sound once
the track's voices stop:

| Key | Meaning |
| --- | --- |
| `stateBytes`, `stateAlignment` | `TrackState` size (whole words) and alignment (4 or 8), checked against the compiled type |
| `tailFrames` | Frames the stage can sound after its input stops, at most 2^24 (6.3 minutes), or `"unbounded"` |
| `audio` | Optional, 0 or 1 (SDK 1.27, needs the display's `audioTransport`): `track_process` takes the synth's `const opxy::AudioContext&` after `voices` ([audio snapshots](display.md#audio-snapshots)) |

While the stage sounds after the track's last voice, stock keeps mixing the
track as if a voice still played. Once the track has had no voice, and the
stage's output has stayed below the idle floor (64 raw, as for [idle
sends](#idle-sends)), for its tail plus 64 blocks of margin, the stage
**sleeps**: `track_process` is not called and the sum stays silent until the
next block with a voice, which resumes on the state as it was. A stage that
can sound without voices (noise, an LFO driving a resonance, feedback at a gain
of 1 or more) must declare `"unbounded"`, which never sleeps. Sleeping is part
of the stage, not a [CPU capability](cpu-capabilities.md).

Memory is 8 × `stateBytes` of module memory, counted in the synth's share. The
SDK zeroes a track's whole state in the block the track takes the synth, so a
large state costs that block more. The stage runs once for each track that holds the synth. A build with a stage adds a
check to every instrument track's block (whether the track holds a stage); a
build without one is unchanged. A synth's [CPU record](profiling.md) times its
stage too, in a run of its own, counted once per track beside a voice. The browser preview does not model the stage.

## Device identity

SDK 1.30. A machine of any kind may read the device identity: 18 bytes that
the OP-XY's boot information holds for the unit, the same on every boot. A
machine can derive per-unit values from them, such as a seed that makes each
unit's instrument sound slightly different, and get the same values on every
boot. It declares `"deviceIdentity": 1` in `resources` and includes
[`opxy/device_identity.hpp`](../sdk/include/opxy/device_identity.hpp):

```cpp
#include <opxy/device_identity.hpp>

opxy::u8 identity[opxy::device_identity_bytes];  // 18
if (opxy::device_identity(identity, opxy::device_identity_bytes)) {
    // identity holds the unit's bytes
}
```

`device_identity(output, size)` copies the first `size` bytes (at most 18)
and returns true, or returns false and writes nothing while the identity is not
known yet. On the device that is the case for a moment after boot: the GUI
processor reads the identity and then sends it to the audio processor, normally
within a second. Code on the GUI processor (display code, a track control's
`control`, `control_save` and `control_load`) reads its copy; sound code on the
audio processor (`init`, note starts, `render`, `process`) reads that one's, so
the screen can show the identity while the sound still gets false, briefly or, if
every message is lost, for good. Don't assume the two agree. From the first
true it returns the same bytes until the device restarts. Any callback may call it, `render`, `process` and display code
included; it does not block. It copies up to 18 bytes each time, so a machine that
reads it often can keep its own copy after the first true. Code that needs the
identity in `init` or at a note's start must handle false: keep a default and switch once it is known,
or stay silent until then. It can also stay false for good: the GUI stops
looking after 600 looks, at least 100 ms apart (a minute or more), and sends the identity only 32 times, so a unit whose
boot information is not in place, or an audio processor that misses every
message, never has it. A machine must still work then.

The identity is not secret, but it identifies the unit, like a serial number.
A machine that declares `deviceIdentity` reads data that can tell one OP-XY
from another, and its users have only the machine's word for what it does
with it. Use the bytes on the device, for the machine's own behaviour: don't
save them in a project, preset or file or send them anywhere, and say in the
machine's description what it uses them for. An extension cannot include the
header.

The audio processor's copy arrives in a message that is checked against loss,
not forgery: don't treat the bytes as a secret or as proof of which unit the
machine runs on.

The browser preview and host tests give `opxy::preview_device_identity`: the
bytes `0xa0, 0xa1, ..., 0xb1`. A host test can change it with
`opxy::configure_preview_device_identity(bytes)`, or pass `nullptr` to make the
identity unknown, as on the device just after boot; on the device that call
does nothing and returns false.

A machine that includes the header must declare `"deviceIdentity": 1`. Only a
firmware with such a machine links the service that reads, sends and receives
the identity; others are unchanged. The service adds a check to each pass of
stock's main loop (on the audio processor it returns at once) and to each of
stock's global parameter messages the audio processor receives, and sends the
identity 32 times, at most once a second, from when it is read ([firmware
ABI](abi-1.2.1.md#device-identity)).

## ROM float

SDK 1.34. A machine of any kind may run its own single-precision float
arithmetic in routines of the chip's boot ROM instead of linked software. It
declares `"romFloat": 1` in `resources`. Its add, subtract, multiply, divide
and conversions between `float` and 32-bit integers, which GCC otherwise
calls libgcc's software helpers for, then call the ROM, and it may call four
maths functions that only ROM float provides, declared by
[`opxy/rom_float.hpp`](../sdk/include/opxy/rom_float.hpp) (the SDK has no
`<math.h>`, so a machine's own header of that name is never shadowed):

```cpp
#include <opxy/rom_float.hpp>  // sqrtf, sinf, logf, log10f

const float x = 320.0f + 200.0f * sinf(angle);
```

The key covers all of the machine's own C++, its audio callbacks as much as
its screen: declaring it is the machine's choice that **its audio follows the
ROM routines' results** on the device, with the differences below, in return
for their speed. Only the declaring machine's compiled objects change (its own units and the
adapter code the SDK generates for it): other machines in the same firmware
keep libgcc's helpers, and a firmware without such a machine is unchanged. A
call to one of the four functions without the key fails the native link with
a message that says so (the browser preview's link names only the missing
function); a machine that defines one of them itself while
declaring the key is refused. Its [native routines](#native-routines) keep
libgcc's helpers and cannot call the four functions (call them from C++: the
ROM's `sinf`, `logf` and `log10f` write the caller's 12-byte argument area,
which compiled code always leaves). A C++ declaration of your own without `extern "C"`
names a different function: include the header.
Everything else, such as comparisons (`<`,
`==`), `double`, 64-bit arithmetic and conversions between `float` and 64-bit
integers, still uses libgcc. The ROM is part of the processor, not of the
OS ([firmware ABI](abi-1.2.1.md#boot-rom-float-routines)).

On the host, tests use the host's own float and `<math.h>` (which the header
includes there); the browser preview
uses wasm's float and the SDK's own maths functions
([`float_maths.cpp`](../sdk/host/float_maths.cpp): `sqrtf` exact,
the others within one unit in the last place). **Results can differ** between
the three, and the ROM's differ from libgcc's. The table was measured only in
the vendor's BF707 simulator, not on a device, over 18,000 to 24,000 operands per routine (a separate run from
the register and stack checks in the [firmware ABI](abi-1.2.1.md#boot-rom-float-routines)), including subnormals, infinities, NaNs and rounding ties, against
libgcc for the operations and correctly rounded results for the functions:

| Routine | ROM against libgcc or the correctly rounded result (simulator-measured) |
| --- | --- |
| add, subtract, multiply | Identical, except NaN payloads (multiply returns `0xffffffff` for every invalid product); the ROM multiply is right in 4 subnormal cases where libgcc is not |
| divide | Subnormal dividends are treated as 0 and subnormal quotients flushed to 0 (970 of 20,000 cases); a subnormal divisor gives the largest finite value, not infinity; NaN payloads differ |
| `int`/`unsigned` to `float` | Identical |
| `float` to `int`/`unsigned` | Identical wherever C defines the result (in range); out of range and NaN differ |
| `sqrtf` | Within 1 unit in the last place (17 % of operands are 1 off); subnormals give 0; a negative subnormal gives -0, not NaN |
| `sinf` | Within 2 units for \|x\| below 100,000; above that, do not rely on it: from about 120,000 up, and for infinity and NaN, it returns 0 |
| `logf`, `log10f` | Within 2 (`logf`) and 3 (`log10f`) units; a negative operand gives -infinity, not NaN; subnormal operands are inexact; `logf(inf)` is finite |

`fmodf` is not served: the ROM's is slower than software and wrong once the
quotient passes 4096.

**Host tests of a declaring machine.** The host does not emulate the ROM: its
tests run the host's float and `<math.h>`. For ordinary operands (normal
numbers, results in range, `sinf` below 100,000) the ROM's add, subtract,
multiply, divide and conversions give libgcc's correctly rounded results,
which a host's float also gives unless its compiler fuses a multiply and an
add (as compilers may on an Arm host), and the four functions are within the units
above. Beyond those operands the device differs, by more than the last bit:

- **Subnormals flush.** A divide treats a subnormal dividend as 0 and flushes a
  subnormal quotient to 0, and a subnormal divisor gives the largest finite
  value; `sqrtf` of a subnormal gives 0. A filter or envelope decaying through
  the subnormal range reaches 0 sooner on the device.
- **NaN differs.** NaN payloads differ; a negative `logf` or `log10f` operand
  gives -infinity, not NaN; a negative subnormal `sqrtf` gives -0; `float` to
  integer of NaN or out of range differs.
- **Large `sinf` arguments.** From about 120,000 up, and for infinity and NaN,
  `sinf` returns 0: keep a phase wrapped.

So a host test of a declaring machine either compares exactly over ordinary
operands only, or compares within a tolerance it states.
[`opxy/rom_float.hpp`](../sdk/include/opxy/rom_float.hpp) gives each
function's bound in units in the last place against the correctly rounded
result (`opxy::rom_float::sinf_ulps` and so on) and `ulps_apart(a, b)`, the
distance between two floats: allow the ROM's bound plus the host library's own
(commonly 1) for one call, and more where later arithmetic carries the
difference on. A machine whose audio must be bit-exact between host and device
keeps its audio in integers, as the [CPU](#cpu) notes advise, and does not
declare the key.

Cycles per call in the same simulator, ROM against the software a build
would otherwise link (libgcc for the operations, musl 1.2.5 compiled with the
SDK's flags for the functions), over typical screen operands:

| Routine | Software | ROM |
| --- | --- | --- |
| add, subtract | 233 | 67 |
| multiply | 228 | 55 |
| divide | 333 | 235 |
| `int` to `float`, `unsigned` to `float` | 109, 107 | 31, 33 |
| `float` to `int`, `float` to `unsigned` | 64, 217 | 25, 22 |
| `sqrtf` | 433 | 61 |
| `sinf` | 5236 | 420 |
| `logf`, `log10f` | 5223, 7213 | 1377, 1427 |

Both include the call; the ROM figures include the entry's load and jump,
which cost 3 cycles more than a call that reached the ROM routine directly
(measured with its address already in a register).

The ROM routines take no module memory (their 12 entries take about 120 bytes
of code), and the libgcc members a machine no longer
calls leave the build. A screen spends most of its float time in these calls:
the SDK's test fixture's screen (probefloat) took 22,435 cycles a frame with
software float and 4,790 (79 % less) with the key, drawing the same frames (no catalog machine's screen uses float yet). Each call counts its routine's
measured stack in the [audio stack bound](abi-1.2.1.md#boot-rom-float-routines).
## Track control

A synth can steer other tracks (SDK 1.9). A build without such a machine (or
one with [hidden pages](#alternate-controls)) applies none of track control's
firmware edits and links none of its code. Such a synth runs on an
[aux track](#aux-tracks), never in an instrument track's place. It declares
`"trackControl": {"stateBytes": n, "stateAlignment": a, "unique": true, "aux": [12]}`
in `resources`, with `"sdk": "1.9"` in `machine.json`, and supplies
`control.cpp` with:

```cpp
struct ControlState { ... };  // trivial, standard-layout; starts zeroed
void control_reset(ControlState& state);
void control(ControlState& state, const opxy::control::Input& input, opxy::control::Overlay& overlay);
```

[track_control.hpp](../sdk/include/opxy/track_control.hpp) defines the types.
`control` runs on the GUI side once per stock GUI tick while its machine holds
an aux track ([aux tracks](#aux-tracks)). Currently only track 12 is supported,
so one controller runs in each pattern. `unique: true` is required: it has one
`ControlState`. `opxy::control::copies(track)` reports the number of tracks
holding that machine (browser previews answer 1). `control_reset` runs before
its first call and whenever it arrives on a track.

| `Input` field | Contract |
| --- | --- |
| `track` | The aux track the machine holds, zero-based |
| `values[track][index]` | Every track's 58 live parameter words (`all_tracks`, 16; aux tracks are 8..15), as stock sets them (edits, parameter locks, sequencing), without any machine's overlay. Indices 0..7 are the engine's controls; the rest are stock's own track parameters, in stock's units. The machine's own engine controls are the values its page shows, including its LFO |
| `elapsed_us` | Microseconds since the previous tick, from the core clock: 0 on the first tick after a reset, at most one second |
| `transport` | The project's tempo in tenths of BPM (0 when unknown), the song position in 96ths of a quarter note, which advances only while playing, and whether the sequencer plays |
| `page_key` | Last directly handled page key since the last tick: 1..4 for M1..M4, or 0. M1 returns to the machine page; M2/M3 leave the current page alone. With `sharedLfo: true`, M4 belongs to the shared LFO and is not delivered |
| `muted` | 1 while the machine's track is muted in the current scene (aux + track key, or the mixer). As with stock's brain, a muted machine has no effect: none of its overlays apply. It still runs, so its page can say so |
| `shift` | 1 while Shift is held |
| `turn_count`, `turns` | While the copy takes its own turns (below): up to 16 turns of its track's encoders since the last tick, oldest first, each the parameter slot its position shows (0..7, after presses) and a direction: the detents it covers, signed, ±1 for a slow detent and up to ±8 when turned fast (SDK 1.11) |
| `note_count`, `note_overflow`, `notes` | With `"inputNotes": true` in `trackControl` (SDK 1.37), up to 32 live note presses and releases received on this selected aux track since the previous GUI tick, oldest first. Each gives an integer note ID, velocity and `pressed`; release velocity is zero. `note_overflow` is 1 when more arrived. Input is observed before stock handles it, including while stopped; sequencer notes are not included |

The integer note ID comes from stock's live-input call, not a pitch-wheel
value or measured sounding frequency. Earlier stock input processing may have
transformed the note. A machine receives no events for other tracks, after it
is no longer selected, or after a project change; a bounded queue can drop
events on overflow. The events alone do not sound notes. To forward them, set
`overlay.input_route` each tick to an instrument track number 1..8; 0 disables
routing. The SDK forwards presses and releases through stock's live note
service, without recording them. It releases routed notes when the selection,
route, machine, project or mute changes, or if input overflows. Routed notes
share the existing output capacity and may be dropped when it is full. This
routing is available only to machines that declare `inputNotes`.

`overlay` arrives empty; `opxy::control::add` appends up to 64 entries, each a
track, parameter index and value for this tick. Entries for the machine's own
track or outside the table are ignored, the last entry for a parameter wins and
negative values count as 0. When two machines overlay one parameter, the one on
the later track wins. A parameter no machine overlays any more returns to
stock's value. Overlays are live values only: saved projects keep stock's
values, and an edit or parameter lock under an overlay reaches `values` on the
next tick. Pages show an overlaid parameter's overlay, whether or not the
sequencer plays; for a moment after the parameter's encoder is turned, they
show the track's own value, which the turn changes.

A step's parameter lock plays as written: while a lock holds a parameter, no
overlay is written over it. The lock ends when stock sets the parameter to
something else, a step (24 ticks) after it was written if the track then plays
its own value, or when the sequencer stops; the next tick overlays it again. Loading or creating a project discards outstanding overlays.
Like the display, `control` is bounded
and allocation-free; it is not an audio callback. Browser previews do not run
it.

A machine can play notes on instrument tracks (SDK 1.11): `opxy::control::play(overlay,
track, pitch, velocity, length_us)` appends up to 32 a tick, for tracks 0..7,
pitches 0..127, velocities 1..127 and lengths above 0; others are dropped. The
SDK starts each at once through stock's live note-on, as the track's keyboard
would play it, so the track's own machine sounds it, but stock never records
it. The SDK ends each note after its length (at most eight seconds), when the
sequencer stops, when a project loads, or when the copy leaves its track, and
a note on a track and pitch the copy already holds ends that one first. At
most 32 notes from every machine sound at once, and none starts while stock's
table of sounding notes (50, shared with the keyboard and the sequencer)
holds 32 or more, so the keyboard and sequencer always keep 18; notes over
either limit are dropped. Stock tells the SDK's notes from the keyboard's only
by track and pitch: a key held on the same track and pitch can end the
machine's note, or the machine's note-off can end the key's. A muted machine
plays no notes, and its sounding notes end. Notes start on GUI ticks, so a
machine that follows `transport` plays each when the first tick after its
time arrives.

Setting `overlay.own_turns` to 1 (SDK 1.11) asks for the machine's own encoders
for the next tick: while it does, a turn of its track's encoders on its page
edits nothing and arrives in `turns` instead, so the machine can give its pages
controls of its own (with `hidePages`, the pages it hides can be its own).
Presses still switch alternates, and Shift does not change the slot. Turns
wait for the next tick for one track only: turning a second track's encoders
first drops the first track's. A project load or a change of controller hands
the encoders back to stock until the active controller asks for its own turns.

A unique machine can keep data with each project, such as Morphose's states.
It adds `"savedBytes": n` (1..8192) to `trackControl` and supplies:

```cpp
u32 control_save(const ControlState& state, u8* data, u32 capacity);  // bytes written, at most capacity (n)
void control_load(ControlState& state, const u8* data, u32 bytes);
```

When stock saves a project, the workspace included, `control_save` writes what
to keep; the SDK stores it in the project's [companion](projects.md). After
stock loads a project, `control_load` gets those bytes back, or `bytes` 0 when
the project has none (saved before, on stock, or without the machine) or is a
new one, so the machine can start empty. Both run on the GUI side. Such a
machine's `control_reset` runs just before each `control_load`, and when it
arrives on a track only if no load has run since startup: its state is the
project's, through every pattern change.

A machine's control and display are compiled separately, so they share no
variables. The control can pass sixteen words (four before SDK 1.11) to its display each tick in
`overlay.display`, which the display reads with
`opxy::control::from_control(index)`: the words of the copy on the selected
track, 0 when it did not run, and always 0 in browser previews.

A machine draws only on its own page: track control paints nothing over other
tracks' pages.

### Reading and setting other tracks

A track control machine reaches instrument tracks 1-8 (indices 0..7) through these operations:

| To | Use | Lasts |
| --- | --- | --- |
| Get a value | `input.values[track][index]`: the live word, as stock sets it, without any overlay | Read each tick |
| Read it stored (SDK 1.43) | `input.read_stored(track, index, value)`: read a saved parameter of the current instrument pattern into an `i32` | During `control()`, before this callback’s queued writes apply |
| Set it live | `opxy::control::add(overlay, track, index, value)` | This tick only: stock's value comes back when the machine stops adding it, and the project never saves it |
| Set it stored | `opxy::control::store(overlay, track, index, value)` | Until something else sets it: the track's current pattern keeps it, the project saves it and the page shows it, as an encoder edit would |

Machines using `read_stored` declare `"sdk": "1.43"` or later. Each call reads
the current pattern directly, including while a lock or an overlay sounds.
An invalid instrument track or parameter, a loading project, or a missing
pattern block returns false and leaves the output untouched. Use the callback
only during `control()`.

`store` returns false, and writes nothing, for a track outside 0..7, an index
outside 0..57 or once this tick holds `store_capacity` (16) stored writes. The
SDK applies them in order after `control` returns: it sets the stored value,
then calls stock's setter that an encoder edit ends in, which publishes it, so
`values` holds it from the next tick. It ignores a write to the machine's own
track, and every write while the machine's track is muted; negative values count
as 0. Beneath an overlay of the same parameter, the overlay still plays, and its
release restores the stored value. A step's parameter lock on it plays on as
written; stock's next step plays the stored value. Use `store` for changes the user should
keep (recalling a state), and overlays for movement (a morph or modulation):
each stored write changes the project, as an edit does.

Indices 0..7 are the engine's eight controls, the rest stock's own track
parameters. The SDK does not tell a machine a parameter's label, range or type:
the engine's controls are 0..32767 for whatever the engine on that track names
them, and stock's own words are in stock's units.

### Aux tracks

A track control machine, unique and with its own display, runs on an aux
track (SDK 1.9): it lists it in `"aux"` (`[12]`, CV) in `trackControl`. That track is the
only one for now, the one whose stock role the SDK keeps silent. Such a machine
is not in tracks 1-8's engine list: it is chosen on its aux track only.

- **Choosing:** Shift + M1 on track 12 opens a list, "engine", with the
  track's stock role (`cv`) first, then each machine that may take it over.
  As tracks 1-8 hold an engine, each pattern holds its own choice: it applies
  to the current pattern, is copied with it and saved with the project, and
  chained patterns switch between CV and the machine. While a machine holds the
  playing pattern, CV and gate stay silent. A new project starts with `cv`.
- **Its interface:** M1 shows the machine's display. Its encoders, clicks,
  fine turns and parameter locks use the machine's controls directly; CV's
  page dispatch does not run. M2/M3 are delivered as `page_key` actions and
  do not open stock pages. `hidePages` is unnecessary for an aux replacement.
- **Optional shared LFO:** `"sharedLfo": true` in `trackControl` gives M4 to the
  shared LFO page, naming destinations after the machine's first four
  parameters. By default M4 is another machine action, no stock page is
  exposed, and stock LFO modulation is excluded from the machine's controls.
  The shared LFO uses the track's existing LFO settings.
- **Its controls:** words 0..7 of track 12, so they are sequenced, locked and
  saved like any track parameter, and `values[11]` holds them. Taking a
  pattern over sets the machine's defaults; giving it back restores the role's
  values (a pattern copied from one the machine held takes another pattern's). A project opened with a build that lacks the machine gets the role's
  values back too. Opened on stock firmware, CV plays the machine's values.
- **Presets:** Shift + track key on track 12 lists presets in two columns, as
  stock's preset browser does: folders, then the presets in them that can run
  on the track. Choosing one gives the track to its machine (or role) and sets
  its controls. The builders install a machine's definition presets as
  `content/aux_presets/<id>/<name>.json` (names lowercased, at most 15
  characters), and `content/aux_presets/cv/init.json` so CV is listed too;
  users add their own as `aux_presets/<folder>/<name>.json` over MTP. Each is
  `{"params": [eight values 0..32767], "platform": "OP-XY", "type": "<machine
  id or cv>", "version": 1}`. Without `params`, a preset only gives the track
  to its machine or role, leaving the controls as they were, as CV's `init`
  does.

It runs on the GUI side like any track control machine; nothing changes on the
audio side but the silenced CV output.

## Synthesis drum kits

SDK 1.8 adds `"kind": "drum"`: one registered instrument with independent
model selection and sound controls on 24 keys. It supplies the synth
lifecycle, a drawing display (from SDK 1.28 an [extended](display.md#extended-drawing)
one, which may [take the whole screen](display.md#a-whole-screen-drum-kit)), and the
same resources plus `modelCount` (2..64). Each key holds a model and eight 7-bit
controls. A kit of more than 16 models stores them in a prefix code, which
holds at most 15 models that use all eight controls (`parameter_count` 8); `sdk.py test --machine` counts them
and fails a kit with more; on the device such a kit's keys play their defaults
and turn nothing. The definition declares
the eight controls: slots 0..3 on the four encoders and slots 4..7 their
second row, one per encoder. As a synth's two pages (`"press": "page"`), a
press switches the whole row between slots 0..3 and 4..7 when the selected
key's model uses any of slots 4..7 (one below its count and named), and a
slot the model leaves unnamed shows blank; otherwise the row stays on, or
returns to, 0..3. On a `padMix` kit (below) a press always pages. A drum kit
declares no `press`. On a kit without groups or `padMix` (below), as on stock Drumline,
with no step held, Shift and the first encoder choose the selected key's model, and Shift and
the second encoder its choke group, NONE or 1..3; keys sharing a group cut
each other off. While Shift is held the first encoder's cell shows MACHINE and
the model, the second's CHOKE and the group, and the third and fourth are
blank and turn nothing (a `padVolume` kit's third and a `padRandom` kit's
fourth: [the drum-kit controls](#the-drum-kit-controls)). For a held step, see the step locks below.

A kit may name groups of consecutive models in `resources.modelGroups`, such
as `[{"label": "TRX", "count": 13}, {"label": "EFM", "count": 8}]`: 2..16
groups, each with a label of at most eight letters, digits, spaces or hyphens
and at least one model, whose counts add up
to `modelCount`. With no step held, Shift's first encoder then chooses the group (KIT), keeping
the model's place in it, so a kit's first model stays first; the second the
model within the group (MACHINE); the third the choke group (CHOKE), or a
`padVolume` kit's volume in its place; and the fourth turns nothing, or sets a
`padRandom` kit's random. A kit with `padMix` (below) may name groups too, but its
Shift row has no KIT: MACHINE scrolls every model through the groups, and a
group only titles its models.

With `"padMix": 1` in `resources` (SDK 1.10; 0 or 1, omitted means 0), Shift
gives each key the settings of a mixer channel. On the encoders' first row it
chooses the model (MACHINE: every model in turn; in a kit with groups the
cell's title is the model's group, `TRX` over `BD`), the choke group (CHOKE), and the key's own pan (PAN)
and level (LEVEL), as on stock Drumline: pan -100..100 with 0 centred, moving
faster on a fast turn as stock's does, and level in whole dB, -30..0, one a
detent, shown as `-6dB`. Pan and level are stock's own pad fields. Stock pans
every voice of a kit already; the SDK applies the level, as a cut, so a voice
stays within its declared `outputPeakQ31`. A boost stock saved (up to +20 dB)
plays and shows as 0 dB and stays stored until the level itself is turned down. On the encoders' second row Shift
edits the key's pad fields: the kit's own pad controls on the first two
encoders, then its FX I and FX II sends. Every key of such a kit has the
second row, a model with four or fewer controls too, whose encoders there are
blank. Shift always edits the row the encoders are on; the display's `line`
says which. A press of any encoder switches the row with Shift held too, so
Shift and a press reach the second row without letting go.

Each key of a `padMix` kit has its own FX I and FX II sends, as a Machinedrum
track has its own delay and reverb sends: a kick can stay dry while the snare
is wet, even with the track's send knobs at 0. A send at `TRK` follows the
track's send exactly; below it, 0..100 send the key's own amount, whatever the
track's send knob says: a key at N sends what the track's knob at N would,
through the same curve stock gives that send's knob. A turn moves it a percent
a detent, more when turned fast (SDK 1.15). A key set before SDK 1.15 keeps one
of seven steps (0, 17, 33, 50, 67, 83, 100), which plays exactly as it did; its
first turn continues in percents from the step it shows.
An amount scales the voice after stock's pan, level and envelope, and the
track's level and mute still apply to it. The track's own mix is unchanged,
and so is the source dry reduction of a send effect with a Dry control. The
kit's DSP never sees the sends ([firmware](abi-1.2.1.md#per-key-sends)).

A key plays its level, pad controls and sends once the kit has set it up: the
kit's first edit of a key does that, with its level at 0 dB and every pad field
at 0, so the key sounds as it did. Until then a key plays at 0 dB with every
pad field neutral, whatever stock or an earlier SDK build left in its pad
record, so projects saved before SDK 1.10, and keys a stock kit filled, play as
before. Projects keep a key's settings, and copying a pad copies them. A
preset keeps all of a key's settings too: loading one on a `padMix` kit sets
up every key the preset stores (its regions marked `fm slap`), with the level,
pad controls and sends the preset holds (a region's `gain`, and its `random`,
the pad word's top half: pad controls from bit 0, FX I's step at bits 9..11 and
FX II's at 12..14, and from SDK 1.15 FX I's amount + 1 at bits 16..22 and FX II's
at 23..29, 0 for none) ([firmware](abi-1.2.1.md#synthesis-drum-kits)). The
OP-XY ignores `random` from bit 16, so older firmware plays each amount's
nearest step. A region
without `random` loads every pad field at 0; the OP-XY's own preset writer
names it on every key the kit has set up, and a kit preset written by other
tools for loading on the OP-XY should name it on every region, `"random": 0`
included. A `padMix` kit's own [presets](#presets), which the SDK installs,
keep empty regions.

A `padMix` kit may declare up to two small settings of each key's own in
`resources.padControls` (SDK 1.10), such as a filter and a sample-rate
reduction: a list of `{"label": "FILTER", "bits": 5, "signed": true}`, each with
a label of at most eight letters, digits, spaces or hyphens, and 1..7 bits, or
2..8 when `signed` (two's complement, so the field runs -16..15 in five bits),
together at most 9 bits. A value always fits the display's signed byte. They
step one a detent. 0 is neutral in every field, and a key the kit has not set
up reads 0. The pad fields are kept in a stock pad word that stock saves with
the project and copies with a pad. Before every render the adapter passes the
played key's pad controls to

```cpp
void drum_pad(Voice&, Shared&, opxy::u32 owner, const opxy::i32* values);   // optional; one per declared field
bool pad_control_text(opxy::u32 field, opxy::i32 value, char* text);        // optional; at most 15 characters
```

in the machine namespace; `pad_control_text` captions a value for the stock
header (without it, or when it returns false, the number shows). The display's
`pad` holds the selected key's pad fields: `pad[0]` and `pad[1]` its pad
controls, `pad[2]` and `pad[3]` its FX I and FX II. For a kit declaring SDK 1.15
or later a send is 0 for `TRK` and its percent + 1 (1..101); for an older kit
it is 0 for `TRK` and 1..7 for the seven steps, an amount as its nearest step. A
kit's own header captions them itself.

Every kit's track runs stock's own track filter on its voices, as a synth
track does (SDK 1.10). M3 is the filter, with stock's types (svf, ladder, z
lowpass, z hipass and the rest), cutoff, resonance, envelope amount and key
tracking, and its second row the track's level terms and FX I and FX II. Each
voice gets its own filter and its own filter envelope (M2 with Shift: attack,
decay, sustain, release), from the moment it starts, after the engine and
before the track's amplitude envelope and pan, so a key's own tone (a FILTER pad
control, say) and the track's filter act in series. M3's controls lock per step
through stock's editor, as on a synth, and act on every voice the track is
sounding during the step. With M3 switched off, as a kit's init preset has it
(stock's `fx`, `active: false`), the kit sounds exactly as without the filter
and costs one test a voice; switched on it costs about 1,300 to 2,600
instructions a voice a block depending on the type (the ladder and svf most).
A kit's profiling workload plays it with M3 off, as it starts, then once more
at full polyphony with the ladder on every voice, so its catalog record gives
both ([profiling](profiling.md),
[firmware](abi-1.2.1.md#the-track-filter-on-kit-voices)).
A resonant peak more than 6 dB above a kit's half-scale ceiling clips.

A `padMix` kit's steps lock its keys' PAN, LEVEL, pad controls, FX I and FX II
per hit and **per key**, as stock's steps lock a track's parameters. Hold a step
and Shift and turn one of them: the step gets a lock of that field for the key
the Shift row shows (the key the encoders edit: one held or selected with
Shift, else the selected key), one unit a detent (PAN faster when turned fast,
as without a step held). PAN (-100..100),
LEVEL (-30..30 dB) and a pad control (as far as its whole span, at most 127)
lock an offset to the key's own value, clamped to the field (LEVEL stays a cut,
-30..0); FX I and FX II lock the send itself, TRK or 0..100 a percent a detent
(more when turned fast), starting from what the key sends. Any other field
turned back to 0 is unlocked. Each note the step plays
gets its own key's locks from the moment it starts: it keeps them for as long as
it sounds, and voices still sounding from earlier hits keep theirs. Other keys
on the same step play their own locks, or none: select each key to lock it.
While a step is held, the Shift row (and the display's `pan`, `level` and `pad`)
shows what that step plays for the selected key; released, the key's own values.
MACHINE and CHOKE turn nothing while a step is held: the model and the choke
group belong to the key. Without a held step Shift edits the key's own values as
above. A note played live gets no step's locks, only the key's own values.

The locks behave as stock's: copying and pasting a step or a pattern, page
duplication, nudge, clearing a step or its locks and the take's undo all carry
them, and they are saved with the project. A step keeps a handle to them in a
lock word of its own (37); the values live in an SDK pool kept in the project's
companion, `open-xy.locks` ([projects](projects.md#open-xylocks)), behind a
storage interface (`drum_lock_store.hpp`). A pasted copy is a copy: editing it
leaves the original. Limits and what is not kept:

- A project holds 2,457 locked steps with one field for one key (24 KiB of
  values; a step with four fields takes 16 bytes). Once the pool is full a turn
  locks nothing more; unlocking makes room again.
- The values are saved in the companion, before track control's state, which
  gets the room the locks leave.
- Saved on firmware without these locks (stock, or a build without a `padMix`
  kit), a project keeps its steps' handles but not their values, which play
  nothing from then on. Opened there and not saved, it keeps both.
- Turning these fields while recording records nothing; lock them by hand.
- With slide on, these locks don't slide: each hit plays its step's own.
- Synths have no such locks.

The engine's eight controls lock as before
([firmware](abi-1.2.1.md#step-locks-of-a-kits-shift-fields)). On a kit without
`padMix`, with a step held, Shift and each encoder turn the control the encoder
shows without Shift (slots 0..3, or 4..7 on the second row), so they lock it as
that encoder does, but with the fine turn of a synth's page; enum choices keep
their one-choice stepping. The cells keep their Shift titles. On a `padMix` kit
they lock its Shift fields, as above.

In the machine namespace, declare these callbacks in `core.h` and implement
them alongside the engine:

```cpp
void drum_defaults(opxy::u32 key, opxy::u8* model, opxy::u8* controls); // a model and eight values
void drum_select(Voice&, Shared&, opxy::u32 owner, opxy::u32 model);     // before every render
const char* model_name(opxy::u32 model);
const char* parameter_name(opxy::u32 model, opxy::u32 slot);
opxy::u32 parameter_count(opxy::u32 model); // 0..8: slots 0 to count - 1 are used
```

From SDK 1.21 a kit can declare `resources.parameterEdit: 1` and add this callback in
`core.h` and its engine:

```cpp
opxy::u32 edit_parameter(opxy::u32 model, opxy::u32 slot,
                        opxy::u32 value, opxy::i32 delta, opxy::u32 speed);
```

It edits an available control on the GUI role, before stock's existing pad publication.
`value` is the stored 0..127 value and `delta` the signed detent count, bounded
to -127..127. `speed` is how fast the encoder turns, 0 for a slow turn and more
for a faster one, bounded to 0..127: stock's own editor moves pan `speed + 1` a
detent, and a kit may accelerate the same way or ignore it. Return a new 0..127 value, or the input value for no change; an
out-of-range result is ignored. It is called only for a turn of an available
control (below the model's count and named), without Shift and with no step
held: a Shift turn never calls it, and with a step held a turn locks the
control instead, as the step locks above describe, so a control the kit steps
through discrete values plays whatever 0..127 value the lock gives it. Without this flag, controls keep their existing unit
steps. A kit with a per-model discrete selector can use this callback to jump
directly to the next available option while other controls keep unit steps.
It does not run during audio rendering or alter saved-value encoding.

From SDK 1.25 a kit can instead declare `resources.modelEdit: 1` and add, in place of
`edit_parameter`, a callback that may move the key to another model:

```cpp
opxy::u32 edit_model_parameter(opxy::u32 model, opxy::u32 slot,
                               opxy::u32 value, opxy::i32 delta, opxy::u32 speed);
```

It is called for the same turns, with the same arguments, as `edit_parameter`, and
returns the key's position after the turn, `model * 128 + value`: the key's model
and this control's new value. Return `model * 128 + value` of the input for no
change; a position at or past `modelCount * 128`, or in a model that does not use
this control (below its count and named), is ignored. A new model keeps the
key's other controls, as Shift's MACHINE does (in a kit of more than 16 models, those
the new model stores), and the key is stored and published as any edit is. So one
encoder can run through every model of the kit: past 127 into the next model and
below 0 into the previous, with that control's 128 values inside each, at whatever
step and speed the kit chooses. A kit declares `modelEdit` or `parameterEdit`, not
both; any other option goes with it. Shift's MACHINE and KIT keep choosing the model
as before, a held step still locks the control instead, and an `ampEnvelope` key
keeps its amp values across a change of model.

Keys passed to `drum_defaults` are canonical keys 53..76. Controls are
integers 0..127; the model must be below `modelCount`. In a kit of more than 16
models, a key on a model of seven or fewer controls stores its first seven, so
changing a key's model keeps every control the new model stores and its eighth
reads the key's default. Keys are read in their kit's current layout: a kit that
grows past 16 models does not carry over the keys it saved before. Names are static
strings; parameter labels fit eight characters. Return an empty label for
unused slots. The screen shows the selected key's controls and labels with
the track's offsets applied, so a held step shows the values its locks play;
the display's `Input::model` is the selected key's model. A slot is available
when it is below the count and named: an unnamed slot shows blank and ignores
turns. Integer edits already have one-unit precision, unless the kit declares
`parameterEdit` (above).

The adapter stores the model and the eight controls losslessly in four
existing per-key preset words (eight 7 bits, the model 4), and marks the pad
with Drumline type 7 in its model byte, keeping its choke group unless one is
chosen. Unmarked
pads, including those stored by earlier 1.3 builds' eight-value layout, use
`drum_defaults`. The track's eight parameters are offsets to the eight
controls, neutral at Q15 16384, so step locks edit controls; the model is not
lockable. The adapter decodes the key's values, adds the offsets and clamps,
calls `drum_select` with the model, then `render` with each control as
`raw << 24`, 127 mapped to `0x7fffffff`. Packed words never reach machine
DSP. Presets and projects retain per-key settings using stock region storage.

With `"chokeSameKey": 1` in `resources` (0 or 1; omitted means 0), a kit
plays one voice per pad and track, as a Machinedrum track does: a note cuts the
kit's other voices still sounding the same track's same key, at any octave
(the same pad). Each cut voice keeps rendering while it fades out linearly over
128 frames (2.9 ms), then is destroyed and its note retired; its own handle
retriggered keeps its voice and does not fade. When a note needs a voice and
none is free, a voice already fading goes before the oldest note's. Without the
flag, notes on one key layer, up to `voiceCapacity`. This is separate from the
choke groups Shift chooses, which stock applies to keys sharing a group. A
synth or an effect cannot declare it; sample engines have their own
`chokeSameKey` (see [Services](#services)). With `ampEnvelope` (below) a cut
voice fades over one block (64 frames, 1.45 ms) instead, and the note that cut
it waits that block out: it renders silence for that block and starts with the
next, so a retrigger sounds 64 frames late, and a note cut again while it waits
never sounds. A note on a pad with nothing sounding starts at once.

### The drum-kit controls

From SDK 1.23 a kit without `padMix` may ask for each of three controls of a
key's own, each `0` or `1` in `resources` (omitted means 0), and from SDK 1.44
for a fourth, the track's own `trackEnvelope` (below). A kit declaring
none of them builds and plays exactly as before, and a build without such a
kit compiles the SDK's code as before. The three per-key controls play on keys
the kit has marked as its own (any edit, scramble, reset or kit preset marks a key): a key never
marked plays at 0 dB, with no random and the kit's default amp envelope,
whatever stock left in its record. The first time the kit marks a key it sets
the key's volume to 0 dB and its random to none, so it sounds as it did. A key
an older version of the kit marked keeps what stock left there: when an existing
kit adds `padVolume` or `padRandom`, such keys in saved projects can play a level
or random of stock's (its default kit gives the last key about 30% random) until
they are set on Shift.

- **`padVolume`**: Shift and the third encoder set the selected key's volume:
  stock's own per-pad level, in whole dB from -30 to +20, one a detent, 0 dB by
  default. While Shift is held its cell shows VOLUME and the level, such as
  `-6dB` or `+3dB`. In a kit with groups it takes the choke group's place:
  such a kit's keys keep the choke groups their presets give them, but Shift
  does not change them. The adapter multiplies each note's output by the
  volume after the amp envelope, saturating above full scale (a boost can take
  a voice past its `outputPeakQ31`), and ramps a change over one block while the
  note sounds. It is saved with the pad, follows pad copy and paste, and presets
  carry it as the region's `gain`.
- **`padRandom`**: Shift and the fourth encoder set the selected key's random,
  0..100% in 1% steps, none by default; its cell shows RANDOM and the percentage.
  Each note on the key moves each of its eight controls by a random amount of up
  to ±(random × 32) steps, drawn once when the note first renders and held for
  the note, after the track's offsets, clamped to 0..127. It is stock Drumline's
  per-pad random: saved with the pad and carried by presets as the region's
  `random`. The generator is the SDK's own and runs on the audio side only.
- **`ampEnvelope`** (not with `trackEnvelope`): M2 shows the drum sampler's amp
  page for the kit (start, attack, hold, decay), and each key keeps its own four
  values: selecting a key puts its values on the page, and turning M2 stores
  them to that key alone.
  The adapter shapes each note with them after stock's gain, as stock's drum
  sampler shapes a sample: the attack is a linear fade-in by stock's own step
  table (0 starts at full); the hold is when the fade-out begins, hold × 2 s
  after the attack is over (full holds to the end); the decay is the fade-out's length (about 4 ms at 0
  to 0.97 s at full); the start has no use without a sample. A note-off starts
  the fade-out at the decay's rate, and a note faded to silence is freed. A key
  keeps its values in its pad record, so they are saved with the project and
  follow pad and track copy and paste, but presets do not carry them: a key
  without its own (one never edited on M2, a key of a loaded preset, or every
  key of a project saved before the kit declared `ampEnvelope`) plays and shows
  the kit's defaults, its init preset's amp `attack`, `decay`, `sustain` and
  `release` (`presetDefaults`), which land on start, attack, hold and decay.
  The shared template's give a short fade-in (its amp `decay` is M2's attack);
  set `presetDefaults.amp.decay` to 0 for an instant attack. A
  note takes its key's values when it first renders; step locks and modulation
  of the amp words do not reach it.
- **`trackEnvelope`** (SDK 1.44, not with `ampEnvelope`): M2 shows the synth
  ADSR page for the kit instead of the drum sampler's, with a synth's tabs, and its four
  values (attack, decay, sustain, release; track words 8..11) shape every note
  of the track after stock's gain, on stock's synth curves: the attack rises by
  stock's attack step table, the decay falls toward the sustain level, and a
  note-off releases from any stage; a note released to silence, or held at a
  sustain at or near 0 once it gets there, is freed. Nothing is kept per key;
  the values are the track's and saved with the project. Presets should carry
  them and steps lock them as a synth's; neither is checked on the device yet.
  As on a synth, a larger release is a shorter one, except that at its lowest
  setting (the page's longest; stored values 0 to 255) a note-off does nothing and the hit plays out;
  the note-off stays pending, so a release raised later (by hand, a step lock
  or the LFO) releases the note then. Envelope copy and paste on the page may
  still treat the kit's envelope as a drum's (not yet checked). At an attack of 0, a
  full sustain and a release of 0 (`presetDefaults.amp`: `attack` 0, `sustain`
  32767, `release` 0) every note plays exactly as without the envelope. Such a
  kit names its init preset's release in `presetDefaults.amp.release` (the
  shared template's 32767 is the page's shortest and would cut every hit at
  note-off); 0 lets each hit play out, and the SDK warns about a kit preset of
  its own at 32767. Shift + M2 stays the filter envelope. A kit that adds
  `trackEnvelope` reads the amp words its projects and presets already hold as
  attack, decay, sustain and release: a project saved from the shared template
  holds 32767 in the fourth word, which now cuts every hit at note-off until
  M2's release is turned fully down.

The display's `Input::choices` holds the third and fourth Shift choices at
all times: a `padVolume` kit's volume as dB + 30 (0..50, 30 is 0 dB) and a
`padRandom` kit's random in percent ([display](display.md#shift-and-a-drum-kits-machine-sdk-18)).
For a kit with `padRandom` or `ampEnvelope`, `finished` is not asked for a voice
that has not rendered its note yet. The profiling workload plays such a kit's
keys with a 6 dB boost (`padVolume`), no random and the kit's amp defaults; a
`trackEnvelope` kit's with a half sustain and release 0, so every note holds on
the envelope's shaped path.
The browser preview shows the Shift choices of a key it has not set up (0 dB,
no random) and plays neither the volume, the random nor the envelope.

Holding the track key and choosing scramble re-rolls every key of a kit, as on
Drumline: its model, from all the kit's models, and each control that model
uses. The key's choke group, pan, level and pad fields (sends included) stay;
a `padMix` key never edited is set up as an edit would set it up, at 0 dB with
its fields neutral. A sounding voice plays the new values from
its next block. A kit may keep scramble musical by narrowing the range a
control is drawn from:

```cpp
void scramble_range(opxy::u32 model, opxy::u32 slot, opxy::u8* low, opxy::u8* high);   // optional; in the machine namespace
```

`low` and `high` arrive as 0 and 127; narrow either, inclusive. A kit without
it draws every control from 0..127.

As on Drumline, holding a pad and pressing M1, M2, M3 or M4 scrambles, copies,
pastes or resets that key: scramble re-rolls its controls alone, keeping its model, copy and paste
carry all of its settings (its sends included), and reset gives it the kit's
defaults with every pad field neutral and its sends `TRK`. While the pad is
held, stock's strip naming the four slides up over the bottom of the kit's screen,
as on Drumline and as on a held track key ([display](display.md#shift-and-a-drum-kits-machine-sdk-18)).
Holding Shift and pressing a pad moves the Shift row and the encoders to that pad ([firmware](abi-1.2.1.md#step-locks-of-a-kits-shift-fields)).

A kit's engine may also report that a voice's sound has ended, so stock
retires its note and the voice is free for the next one before stock's
amplitude envelope ends:

```cpp
bool finished(const Voice& voice, const Shared& shared);   // optional; in the machine namespace
```

The adapter asks after each rendered block. Once it returns true, the adapter
calls `destroy` and frees the voice, and stock retires the note after mixing
the block just rendered, so return true only once the voice renders silence.
The function must be in the namespace that defines `Voice`, where
argument-dependent lookup finds it, and take the voice and the shared state;
one elsewhere or with other arguments is never called. A kit without it behaves exactly as
before. The browser preview models neither the choke nor `finished`.

A kit declaring `"sdk": "1.10"` or later may also take the tempo:

```cpp
void drum_transport(Voice&, Shared&, opxy::u32 owner, const opxy::Transport&);   // optional; in the machine namespace
```

The adapter calls it before every `render`, after `drum_select` and
`drum_pad`, with the audio clock's advisory tempo, 96-PPQN ticks and play
state, the same [`opxy::Transport`](../sdk/include/opxy/transport.hpp) sample
engines get. `bpm_x10` is 0 when there is no tempo. As with `finished`,
argument-dependent lookup finds it in the namespace that defines `Voice`; include
`<opxy/transport.hpp>` in the kit's source. It needs no resource: an SDK
without it builds the same source and never calls it, nor does this SDK for a
kit declaring an older version. Keep a fallback for when it is not called or
`bpm_x10` is 0, such as a tempo of the kit's own. The profiling workload passes
120 BPM, playing. The browser preview has no tempo and never calls it.

Kits use the same fixed shared-state and voice-pool rules as synths. Their
code and state are linked once per machine, shared across tracks; voices
still require independent state. Machine code and model data need no file loading when notes or patterns change.

### Stock Drumline's second page

A [`drumline_page` extension](drumline-page.md) gives stock's own Drumline
(engine 4) a second page of per-key settings on every Drumline track: a press
of any encoder on the engine page switches to it. The extension declares one to
four parameters and processes each hit's voice; the SDK keeps the page, the
per-key storage, the per-hit latch, FX I and FX II as a `padMix` key's sends,
and step locks. Without one, Drumline is stock's.

## Sample engines

[sample_engine.hpp](../sdk/include/opxy/sample_engine.hpp) defines the sample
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

From SDK 1.8, a sample engine forking the sampler (`"base": "sampler"`) may
draw its own screen over the sampler's page, as a synth draws its page: it declares
`resources.display` in `definition.json` and supplies `display.cpp` and
`panel.svg.fragment` ([Display API](display.md)), and each build gives the
screen a page as it gives a synth's ([Identity](#identity)). The screen covers the
sampler's page whenever a track using the engine is selected and that page is
showing; the stock sample browser and recorder keep their own pages. The
encoders then edit the engine's controls as on a synth's page:
a press switches between the first four controls and the second four, Shift
turns a continuous control in fine steps, an enum steps one choice per detent,
and edits are saved like a synth's. The engine plays the
sample between its outer markers; inner loop markers do not narrow it.
Display code can draw the sample from its
[overview](display.md#sample-overview).

**What this gives up.** The own screen takes over the sampler page's encoders, so
the stock sampler's own controls are gone from it: a player can't set the sample's
start and end, its loop, its gain or the other things that page's encoders edit, from
there. `SampleBlock.region` still reports what the region holds: the whole sample when
one is newly assigned, or whatever a preset or the same track on the stock sampler
left. An instrument can give itself its own controls for these and read them in
`render_sample`, or hand some of them back to the stock page with `stockShift`.

**Stock controls on Shift (`stockShift`, SDK 1.10).** `resources.stockShift` lists, for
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
`SampleBlock` doesn't carry them. `stockShift` needs an own screen and SDK 1.10.
While Shift is held, the screen's input `shift` is 1, so it can show what Shift
edits; the [overview](display.md#sample-overview) gives the start, the end and the
gain. The
stock sample browser and recorder are unaffected.

### Services

Each service is an optional entry in `definition.json` `resources`; omitted
means 0. Callbacks are functions in the machine's namespace.

| Resource | Value | Effect | Callbacks |
| --- | --- | --- | --- |
| `stereoOutput` | 0 or 1 | Output is 64 interleaved left/right frames | |
| `chokeSameKey` | 0 or 1 | A note silences earlier voices on the same track and key (drum sampler base: the same pad, at any octave) | |
| `padControls` | Up to two `{label, bits, signed}` fields, 1..7 bits each (2..8 signed), 9 in all; needs `padMix` | Each key's own small settings on Shift's second row ([drum kits](#synthesis-drum-kits)) | `drum_pad`, `pad_control_text` |
| `padMix` | 0 or 1; drum kits, SDK 1.10 | Shift: the model, choke group and each key's stock pan and level; on the second row the key's pad controls and its own FX I and FX II sends; a held step locks pan, level, pad controls and sends per hit ([drum kits](#synthesis-drum-kits)) | |
| `padVolume` | 0 or 1; drum kits without `padMix`, SDK 1.23 | Shift's third encoder sets each key's volume, -30..+20 dB, which its notes play at ([drum-kit controls](#the-drum-kit-controls)) | |
| `padRandom` | 0 or 1; drum kits without `padMix`, SDK 1.23 | Shift's fourth encoder sets each key's random, which moves each hit's controls by up to ±32 steps ([drum-kit controls](#the-drum-kit-controls)) | |
| `ampEnvelope` | 0 or 1; drum kits without `padMix`, SDK 1.23; not with `trackEnvelope` | M2's start, attack, hold and decay kept per key and shaping each note, fading on note-off ([drum-kit controls](#the-drum-kit-controls)) | |
| `trackEnvelope` | 0 or 1; drum kits without `padMix`, SDK 1.44; not with `ampEnvelope`; needs `presetDefaults.amp.release` | M2 is the synth ADSR page, the track's amp envelope on every note ([drum-kit controls](#the-drum-kit-controls)) | |
| `parameterEdit` | 0 or 1; drum kits, SDK 1.21 | A turn of an available control (below the model's count and named), without Shift and with no step held, asks the kit for the control's next stored value instead of moving it one unit a detent ([drum kits](#synthesis-drum-kits)) | `edit_parameter` |
| `modelEdit` | 0 or 1; drum kits, SDK 1.25; not with `parameterEdit` | The same turns ask the kit for the key's next model and value, so one encoder can run through every model ([drum kits](#synthesis-drum-kits)) | `edit_model_parameter` |
| `trackInstrument` | 0 or 1; note players, SDK 1.31 | `Controls.instrument`: the kind of instrument the player's track holds ([track instrument](#a-players-track-instrument-sdk-131)) | |
| `controlUpdates` | 0 or 1; note players, SDK 1.38 | `update` reads a control change at the next sequencer tick, and the controls once after the player is built, with nothing held ([lifecycle](#a-players-lifecycle-sdk-138)) | `update` |
| `lifecycle` | 0 or 1; note players, SDK 1.38 | All-notes-off also clears the chord records; building the player on its track again (from the player menu, or for a pattern) restores what its reset keeps; an optional `running` keeps it stepping ([lifecycle](#a-players-lifecycle-sdk-138)) | `running` |
| `saveShift` | 0 or 1; note players with a shift row and one page, SDK 1.38 | The shift row is parameter words 4..7, saved with the pattern ([lifecycle](#a-players-lifecycle-sdk-138)) | |
| `shiftButtons` | A list of `"minus"` and `"plus"`, each once; note players, SDK 1.39 | Shift + those buttons on the player's page count in `Controls.shift_presses` and never reach stock ([Shift buttons](#a-players-shift-buttons-sdk-139)) | |
| `projectState` | 0 or 1; note players declaring `lifecycle`, SDK 1.41 | The player on each instrument track keeps up to 1024 bytes of its own with the project ([project state](#a-players-project-state-sdk-141)) | `save`, `load` |
| `projectStateBytes` | 1 to 4096; note players declaring `projectState`, SDK 1.44 | The most the player's `save` may write, in place of 1024 ([project state](#more-room)) | |
| `stateExtraBytes` | 1 to 4096; note players declaring `projectState`, SDK 1.44 | The SDK keeps that many more bytes for the player on each instrument track, beside `State` ([extra state](#extra-state)) | `opxy::player::state_extra` |
| `patternLoop` | 0 or 1; note players declaring `lifecycle`, SDK 1.44 | The player hears of each new pass through its track's pattern and each transport start ([pattern loop](#a-players-pattern-loop-sdk-144)) | `loop` |
| `runAfterReset` | 0 or 1; note players declaring `lifecycle` and defining `running`, SDK 1.44 | Stock's reset and all-notes-off do not stop the player stepping: `running` alone decides while the player stays on in the track's pattern ([lifecycle](#a-players-lifecycle-sdk-138)) | `running` |
| `encoderTurns` | 0 or 1; note players, SDK 1.44 | `Controls.turns` and `Controls.turned`: wrapping detent counts of the page's turns without Shift (with Shift too on a player without a shift row), which never stop at a control's ends; `turns_only` keeps chosen encoders from editing their controls ([encoder turns](#a-players-encoder-turns-sdk-144)) | `turns_only` |
| `globalState` | 0 or 1; note players declaring `projectState`, SDK 1.44 | The player keeps up to 2048 device-wide bytes in user storage, the same on every track and in every project ([global state](#a-players-global-state-sdk-144)) | `save_global`, `load_global` |
| `noteSource` | 0 or 1; note players, SDK 1.46 | `Controls.note_source` in `press`: whether the note came from the track's pattern, the OP-XY's own keys, MIDI in or elsewhere ([note source](#a-players-note-source-sdk-146)) | |
| `tonePitch` | 0 or 1; note players and drum kits, SDK 1.46 | A player: `Plan.offset`, each tone's sound moved by up to ±48 semitones while the instrument still chooses the sound by the tone's pitch ([tone pitch](#a-players-tone-pitch-sdk-146)). A drum kit: `opxy::tone_offset(owner)`, the offset its voice's note took ([kit's tone offsets](#a-kits-tone-offsets-sdk-146)) | |
| `outputGainDb` | A number of dB, 0 to 30.1; synths, drum kits and sample engines, SDK 1.47 | Stock gives each of the machine's voices that much more level after `render` ([output gain](#output-gain)) | |
| `padSettings` | 0 or 1; drum sampler base | The SDK saves 18 machine-defined bits with each pad | `sample_defaults`, `sample_assign` |
| `drumControls` | 0 or 1; needs `padSettings` | The drum page's machine encoders and panel | `drum_control`, `drum_panel` |
| `sliceTiming` | 0 or 1; needs `drumControls` and SDK 1.7 | Lazy-chop audition through the machine, with a matching source-frame tap clock | `slice_clock` |
| `stockShift` | Up to four names, one per encoder; needs an [own screen](#own-screen) and SDK 1.10 | Shift and those encoders edit the stock sampler page's controls ([own screen](#own-screen)) | |
| `sampleAnalysis` | Budget in bytes, 4096..2 MiB, whole words | Prepared per-sample data | `analysis_words`, `prepare_begin`, `prepare_step`, `prepared` |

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
| `region.loop_begin`, `region.loop_end` | SDK 1.10: the pad's loop markers, within the sample. No loop when `loop_begin` is at or past `end`; both are `end` where nothing sets a loop, as in a lazy-chop audition |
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
`u32` since SDK 1.6. The SDK reads existing 16-bit settings without changing
their values. Machines using values above 65535 must target SDK 1.6 or later;
firmware built with older SDKs cannot read those extended values.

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

[sample_analysis.hpp](../sdk/include/opxy/sample_analysis.hpp) defines the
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

SDK 1.17.

```cpp
struct SampleTaps { const i16* origin; u32 shift, last, reverse, channels, level; };
void sample_interpolate(i32* output, const u32* positions, u32 count, const SampleTaps&);
```

[sample_kernel.hpp](../sdk/include/opxy/sample_kernel.hpp) is a sample voice's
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
is left alone. Only a build with a machine whose own C++ includes the header
(SDK 1.17) links it; other builds are byte-identical. When the machine or any of
its tests includes the header, its host tests (`sdk.py test`) link the host
build, `sdk/host/sample_kernel.cpp`.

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

## Effects

[effect.hpp](../sdk/include/opxy/effect.hpp) defines the effect interface. An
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
[alternates](#alternate-controls) or a [second page](#effect-pages-and-shift-rows). The [workbench](preview.md#send-effects) previews them beside a synth.

### Idle sends

With the `idle` capability ([deprecated](cpu-capabilities.md#idle), not in the `cpu`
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
`"unbounded"`, which never idles the send (SDK 1.22). Without it, the tail is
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

#### A player's project state (SDK 1.41)

A player declaring `"resources": {"lifecycle": 1, "projectState": 1}` (`"sdk":
"1.41"` or later; `projectState` needs `lifecycle`) keeps its own bytes with the
project. It defines two more functions beside `press` and `release`:

```cpp
// Writes at most `capacity` bytes and answers how many; 0 saves nothing.
// An answer above `capacity` says the state does not fit: write nothing then.
u32 save(const State& state, u8* out, u32 capacity);
// The bytes save gave, on a zeroed State; false leaves State zeroed.
bool load(State& state, const u8* in, u32 size);
```

- **Saving.** Whenever stock saves the project, the SDK calls `save` for the
  player on each instrument track (0..7) that declares the option, on a copy
  of its `State` taken just before. `capacity` is
  `opxy::player::project_state_bytes`, 1024. The bytes go into the project's
  [companion](projects.md#open-xyplayers). A track whose `save` answers 0, or
  more than the capacity, is saved without state: its bytes are never cut
  short. The copies `lifecycle` keeps of other declaring players
  the menu switched away from on the track are saved too (their `save` on the
  kept `State`, and their eight words), in the room the companion has left
  ([kept copies](projects.md#open-xyplayers)), and a load makes them the
  project's kept copies again: switching back after a reopen or a project
  change restores them as a switch within the session does.
- **Loading.** When a project whose companion matches it becomes active, the
  first build of each track's player (the SDK rebuilds every SDK player for the
  new project, [lifecycle](#a-players-lifecycle-sdk-138)) calls `load` with the
  bytes that track saved, if the player there has the saved player's ID. A
  project saved without them (before the player declared the option, by stock,
  or with a companion that no longer matches) opens with a zeroed `State`, as
  every player did before.
- **Format.** The bytes are the player's own: put a version byte first if the
  layout may change, and have `load` refuse what it cannot read. Keep only what
  must survive (a sequence, a drawing, settings), packed, within 1024 bytes
  (or the room declared below); `State` itself may be larger.
- **Threads.** `save` runs where stock saves, on the GUI, while the player keeps
  running on the sequencer, on a copy of `State` that no change overlapped:
  every SDK entry that may change a declaring player's `State` (press, release,
  a step, a drain, reset, all-notes-off), and every build on the track, runs
  inside an odd count, and the copy is kept only when the count was even before
  it and the same after, with the same player still on the track. When no such
  copy comes in eight tries (the save began inside a change the GUI then holds
  up) or another player took the track, the track keeps the bytes last saved or
  loaded for that player there, or is left out when there are none; never a
  half-changed copy. `load` runs on the sequencer, in the build.

##### More room

A player declares the most its packed bytes can need,
`"projectStateBytes": n` (1 to 4096, with `projectState`; `"sdk": "1.44"` or
later), when that is more than 1024, or less, to leave room for other players. Its `save` then gets `capacity` n, and the SDK keeps and gives back up to
n bytes for it, in `tracks` and in kept copies; every other player in the build
is still given, and read back, 1024. Size the declaration from the player's
proven worst case, so `save` never has to leave anything out. A player declaring
more than 1024 brings the service's buffers for it in its own object: each track's
bytes, its save's output, the kept copy being read and each track's staged kept
copy, about 18 times its room (67 KiB at 3728). That memory counts as the player's
own, in the builder's and the site's figures for it, and only a build with the
player has it; the service itself keeps its 1024-byte buffers. In the project's
companion each track takes the bytes its player saved, not its room. When the
players and their kept copies do not fit beside the step locks, they all go to
the project's [players' part](projects.md#players-part) (`song@players.oxy`), never cut
short; a build refuses a collection whose players could outgrow that part, or
whose machines would leave the step locks less than their most. A player cannot
declare `stateExtraBytes` with `globalState`: `save_global` runs on a `State`
outside any track, whose extra bytes would be another `State`'s.

A project load stages each track's kept copies before installing them, in 5,024
bytes of the track's slot. Each copy takes 44 bytes plus its bytes rounded up to 4;
a copy that did not fit would be left out whole, and that player's state on the
track lost. So a build refuses a collection whose `projectState` players at rooms
up to 1024, each counted at its room (1024 unless declared), need more than 5,024
bytes together; a player with more stages its own in its own buffers. For example,
four players at 1024 and two declaring 3 and 4 bytes need 4,368, which fits; five
at 1024 and the two small ones need 5,436, which is refused. A player whose bytes
are always few declares that, so the others keep their room. A
project saved with more than 1024 bytes for a player opens with that player
zeroed in a build that does not declare the room. Without such a player the
service is compiled as before, byte for byte.

The `player_project` object is shared: a collection has one. A sized player, or a
player with [extra state](#extra-state), changes it for the whole collection: it
lists each such player's ID and room, and finds a listed player's buffers and banks
through that player's calls, so a selection without the player links as well. Its
size is the default's, give or take that list. An [encrypted site bundle](catalog.md#encrypted-site-bundles)
with a sized player seals only against a site without a `projectState` player,
where the object is the bundle's to add. Against a site with one, `seal` refuses
it, because the site's object would change. Adding a public `projectState`
player to a site later means resealing every such bundle against the new site kit.

##### Extra state

`State` has at most 2048 bytes. A player that must keep more on a track, for
example the edits of patterns it cannot fit in `State`, declares
`"stateExtraBytes": n` (1 to 4096, with `projectState`; `"sdk": "1.44"` or later).
The SDK then keeps n more bytes for it on each instrument track, and
`opxy::player::state_extra(&state)` gives the ones that go with a `State`:

```cpp
// The track's: for the live State, a kept copy of it, and the State a project load fills.
// For the State save runs on (the SDK's copy), the copy of the track's bytes taken with it.
u8* more = opxy::player::state_extra(&state);
```

They follow `State` wherever the SDK copies it: a project save copies the track's
bytes beside its copy of `State`, inside the same unchanged writing count, so
`save` sees both as they were together; a kept copy keeps its track's. They are
not zeroed with `State`: a zeroed `State` (a new build, a failed `load`) must
mean they hold nothing, so keep in `State` whether they hold anything, for
example an ID written in both (a `State` copied to another track then finds
bytes that are not its own). On a host (the player's tests and page preview)
each `State` address has its own bytes, zeroed at first use, and
`opxy::player::state_extra_copy(&to, &from)` gives a copy the original's. Size
the project room so `save` can write all of `State` and the extra bytes that matter.
The player's units compile with `OPXY_PLAYER_STATE_EXTRA`; its own object keeps
nine banks of n bytes (one a track and the save's copy), counted as its memory, and
the shared `player_project` object lists the player, so the same sharing applies as
for [more room](#more-room). Every other player, and its units, is unchanged.

The SDK links the `player_project` service only with a declaring player
([firmware](abi-1.2.1.md#players-project-state)); every other player, and
every build without one, keeps its code as without the option: the shared
startup object is the same either way, its calls into the service resolving to
a no-op at link time, so a build without a declaring player pays no RAM and no
companion bytes. The companion takes at most about 11.4 KiB for eight such
tracks; the service keeps about 11 KiB of RAM (the loaded bytes of eight
tracks, one `State` copy and one output buffer).

#### A player's pattern loop (SDK 1.44)

A player declaring `"resources": {"lifecycle": 1, "patternLoop": 1}` (`"sdk":
"1.44"` or later) may define

```cpp
void loop(State& state, bool start);  // or void loop(State& state);
```

The SDK calls it on the sequencer, as it calls `press`, right before the first
sequenced note of each new pass through the track's pattern and of each
transport start, so a player can return to a known state (reset a generator,
empty what earlier passes added) before that note arrives. A note begins a new
pass when the track's previous sequenced note was at a later step of the pattern,
or at the same step earlier in the song; the notes of one step (a chord) count once.
It begins a transport start when the song position went back since that note,
or it is the track's first sequenced note since boot; `start` tells the two apart. A pass or a start with no
sequenced note on the track is not seen. Notes played by hand, from the keyboard
or MIDI, never call it, and neither does recording them.

The check runs at the sequencer's lock pass for each step note, a site the
step-lock handles share ([firmware](abi-1.2.1.md#players-pattern-loop)): a few
compares a note, and a call of `loop` only on a new pass.

#### A player's global state (SDK 1.44)

A player declaring `"resources": {"lifecycle": 1, "projectState": 1,
"globalState": 1}` (`"sdk": "1.44"` or later) keeps up to
`opxy::player::global_state_bytes` (2048) device-wide bytes: one set for every
track and every project, kept in user storage across restarts. It defines

```cpp
// The device-wide part of State, at most `capacity` bytes; a larger answer keeps nothing.
u32 save_global(const State& state, u8* out, u32 capacity);
// Replaces the device-wide part of State with `in`, leaving the rest; size 0: none stored yet.
void load_global(State& state, const u8* in, u32 size);
```

- **Taking.** On the sequencer, before each press and each drain, the player is
  given the stored bytes whenever they changed since its `State` last took them:
  after each build, at the first GUI frame after boot (when the SDK reads them),
  and after another track's edit. Size 0 means none are stored yet (a first boot,
  or files that can't be read): the player's own defaults.
- **Noticing.** Every 30 GUI frames the SDK runs `save_global` on a copy of each
  declaring player's `State` (taken as the project save takes it). Bytes that
  differ from the stored ones, from a player that took the latest, become the
  stored ones, and every other track's player takes them next.
- **Writing.** 60 GUI frames after the last change the GUI writes them to
  `user/<id>.g0` or `user/<id>.g1`, whichever the last write did not use, with a
  header (format 1, a sequence number, the count and a checksum). A boot reads the
  valid file with the later sequence number; a write cut short leaves the other.
  Nothing is written from the audio side.
- **Format.** The bytes are the player's own: put a version byte first and have
  `load_global` fall back to its defaults for what it can't read.

The service keeps about 10.5 KiB of RAM for one declaring player (two copies of
the bytes, a `State` copy and an output buffer), 4 KiB more for a second; a
build holds at most two.

#### A player's encoder turns (SDK 1.44)

A control word stops at its ends: an enum's at its first and last choice,
any other mapping at 0 and 1. A player that reads turns as movement (a jog, a
crank, a cursor, a pen) from the change in a word therefore stops seeing turns
in one direction once the word reaches that end, however far the thing it moves
still has to go. A player declaring `"resources": {"encoderTurns": 1}` (`"sdk":
"1.44"` or later) gets `Controls.turns[row + k]` instead: the signed detents of
every turn of encoder k without Shift on its page (every turn, on a player
without a shift row), summed and wrapping, where
`row` is 0 on the first page and 4 on the second (as `shift_turns` for Shift +
turns). The encoder still edits its control as before; the count moves with
every detent whatever the control does, including an absent slot's encoder.

`Controls.turned[row + k]` is what most players want: the detents since the
counts the player was last handed in a `press` or an `update` (`update` only
where the player defines one; the first `update` of a drain, after which the
rest of that drain see 0, so each detent arrives once): the 16-bit difference of the
counts, right for up to 32767 detents either way between two takes (more wraps). Act on
it in each of them and keep nothing in `State`:

```cpp
if (const i32 detents = controls.turned[0]) jog(state, detents);
```

The SDK keeps that mark beside `State`, outside it, so nothing that changes
`State` changes it: a Stop or all-notes-off (the player's `reset`, or the SDK
zeroing a `State` without one), a lifecycle restore, a project's saved bytes.
Every build of the player (chosen, a project loading, and with
[`lifecycle`](#a-players-lifecycle-sdk-138) a build that restores `State`)
starts the counts and the mark from zero, so a build is never a turn, and a
turn after a Stop always arrives. `display` gets the turns not yet taken in
`turned` and takes none, so a page can show them ahead of the sequencer. A
player that ignores `turned` in a `press` (or an `update`) loses those detents:
the next one counts from there. The counts and the mark are not saved; a player
that keeps its own copy of `turns` must not save it either (the next build
starts from zero), and should clamp a difference, since a count can move far
while the player does not read it.

An encoder that should only count for a while (a jog that must not drag the
control it shares with a setting) is kept from editing its control by an
optional `u32 turns_only(const State&, const Controls&)` (or
`u32 turns_only(const State&)`) in the player's namespace: bit `row + k` set, a
turn of encoder k without Shift (or with it, on a player without a shift row) is
counted and edits nothing; the word, and the
pattern that stores it, stay as they were. The GUI asks it on every such turn,
before the next tick has run, reading `State` as the sequencer may be changing
it, so answer from a single field. The `Controls` it is handed are the ones that
tick will read: a Shift-row turn made since the last tick is already in
`shift_value` (and this turn's detents in `turns`), so a mode the player enters
from its Shift row on that tick can answer from the control rather than from
`State`, which has not seen it yet. A turn of such an encoder edits nothing
whether or not it carries detents (a continuous control's editor moves its word
on motion alone). The SDK calls whatever `turns_only(state, controls)` finds
through `State`'s namespace, else whatever `turns_only(state)` finds, returning a
value convertible to `u32`; one it cannot call either way (another namespace,
other parameters) is never asked, as if there were none, and every turn edits
its control.
They arrive like the other controls; with [`controlUpdates`](#a-players-lifecycle-sdk-138) a turn drains `update` at the
next tick even when its word did not move.

`turns` follows `shift_presses` where the player declares
[`shiftButtons`](#a-players-shift-buttons-sdk-139), else `clicks` or
`instrument`, followed by `turned`, the last member of `Controls`. They exist only for a player
declaring `encoderTurns`: the SDK compiles that player's own code (and its
preview and page check) with it. The SDK's turn entry counts the turns for
every player (beside `State`, after the input,
[firmware](abi-1.2.1.md#note-players)), so the declaration links nothing; every
other player keeps its `Controls` and its code exactly as without it.

Not verified on a device: none of it has run on an OP-XY.

#### A player's note source (SDK 1.46)

A player porting a hardware sequencer may treat a note differently by where it
came from: take a key of the OP-XY's own keyboard as a command while it plays
the notes MIDI in sends, for example. A player declaring
`"resources": {"noteSource": 1}` (`"sdk": "1.46"` or later) reads, in
`press` only, `Controls.note_source`:

```cpp
enum NoteSource : u32 { SequencedNote = 0, KeyboardNote = 1, MidiNote = 2, OtherNote = 3 };
struct Controls {
    // ... every member before, as the player's other declarations give them
#if OPXY_PLAYER_NOTE_SOURCE
    u32 note_source;
#endif
};
```

- `SequencedNote`: a step of the track's pattern, played back.
- `KeyboardNote`: a key of the OP-XY's own keyboard (a held key replayed when the
  octave or the selected track changes reads the same).
- `MidiNote`: a note-on from MIDI in, on the selected track or on the track its
  channel names.
- `OtherNote`: anything else that reaches the player. Stock hands a player no
  other kind of note on OS 1.2.1, so a player sees it only outside `press`.

Stock tells the player only whether a note is played live (`flag`): a key and a
MIDI note look the same to it. The SDK reads where the note came from out of
stock's own note start, right before stock calls the player
([firmware](abi-1.2.1.md#players-note-source)), so the kinds above are stock's
own and do not depend on the track's instrument: a drum track's pads, a synth's
keys and a sample engine's read alike. In `update`, `display` and every other
callback `note_source` is `OtherNote`.

`note_source` is the last member of `Controls`, after any other member the
player declares (at offset 112 when it declares nothing else: `Controls` is
then 116 bytes). It exists only for a player declaring `noteSource`: the SDK
compiles that player's own code with it and links the note source's service,
one hook and one byte. Every other player keeps its `Controls` and its code
exactly as without it, and a build without a declaring player links nothing of
it. The cost is about a dozen instructions on each note stock hands any player,
in a build with the service.

Not verified on a device: none of it has run on an OP-XY.

#### A player's tone pitch (SDK 1.46)

A player declaring `"resources": {"tonePitch": 1}` (`"sdk": "1.46"` or later)
can move the sound of each tone of a `Plan` (from `press`, or an `Update`'s
plan) by a number of semitones while the instrument still takes the tone's
`pitch` to choose what plays:

```cpp
const i32 tone_offset_most = 48;
struct Plan {
    u32 count;
    Tone tones[max_tones];
#if OPXY_PLAYER_TONE_PITCH
    i8 offset[max_tones];   // offset[i] moves tones[i]; -48..48, 0 leaves it as it is
#endif
};
```

The SDK sets every `offset` to 0 before calling `press` or `update`. A drum
track's pad keeps its sample (or its kit key its model and controls) and plays
it higher or lower; a synth plays the transposed note. The tone's `pitch` stays
the key stock starts, holds and releases, so its release ends exactly the voice
it started, and two tones of one chord need different pitches as before.

The offset scales the pitch stock computes for the voice (its phase increment)
by 2^(offset/12), on every kind of instrument, wherever stock computes it: at the
voice's start, and at a legato retune, where the voice takes the offset of the
key it glides to. By instrument, as read from stock 1.2.1
([firmware](abi-1.2.1.md#players-tone-pitch)):

| Track's instrument | What moves | Verified |
| --- | --- | --- |
| Drum sampler | The pad's sample playback rate (its tuning and the track's transpose kept) | By reading; host test of the scaling |
| Drumline | The rate stock gives the drum synth's voice; whether every Drumline engine follows that rate was not traced | By reading the rate only |
| SDK drum kit | `pitch` in the kit's `render`, which stock's drum voice derives from the same rate; a kit that computes its rates from its key reads the offset itself ([kit's tone offsets](#a-kits-tone-offsets-sdk-146)) | By reading; host tests of two fixture kits' phase |
| Synth (stock or SDK) | The note's pitch | By reading |
| Keyboard sampler and SDK sample engines | The pitch increments the engine receives | By reading |

A kit or sample engine that ignores `pitch` does not move. Nothing else changes:
the key, its velocity, timing and release are the tone's.

Limits:
- A voice keeps the offset it started with (or took at a legato retune) while it
  sounds; a new note-on of the same key by anything else (a step of the
  pattern, a key, a tone without an offset) plays unmoved.
- A tone's offset reaches only the note-on that follows its message; if the end
  message sent after the tone's note start were lost, the track's next note-on
  would take the offset instead.
- Tones of an `Update` with `Add` keep the offsets their pitches already had in
  the chord; new pitches take the plan's.
- Offsets past ±48 are held at ±48. An offset can move a voice above any rate
  stock's own keys reach (a drum sampler pad at +48 plays its sample 16 times
  faster); only the largest increment stock can represent caps it.

`offset` follows `tones` (`Plan` is then 44 bytes). It exists only for a player
declaring `tonePitch`: the SDK compiles that player's own code with it and links
the tone pitch services: eight hooks, 1.3 KB of audio-side state and two messages
around each tone that has an offset. Every other player keeps its `Plan` and its
code exactly as without it, and a build without a declaring player links nothing
of it. In a build with the service, on the audio processor each note-on costs
about 25 more instructions and each computation of a voice's pitch about 60, or
about 120 for a key with an offset. Stock computes it at a voice's start, at a
legato retune, and in each block for every sounding voice of a track whose pitch
it recomputes. On the GUI each tone a declaring player starts costs about 10,
and one with an offset two more messages to the audio processor.

Not verified on a device: none of it has run on an OP-XY. Not established from
the firmware either: whether a key or MIDI note started on another GUI task
between a tone's offset message and its note-on could take the offset, and how
stock's message queue behaves when a dense chord of moved tones fills it.

#### A kit's tone offsets (SDK 1.46)

Stock's drum voice scales `pitch`, `render`'s last argument, by a tone's offset
([tone pitch](#a-players-tone-pitch-sdk-146)), so a kit that plays at `pitch`
moves with it. A kit that computes its rates from its key instead (a
synthesized kit, a kit of fixed-rate samples) declares
`"resources": {"tonePitch": 1}` (`"sdk": "1.46"` or later) and reads the offset
its voice's note took:

```cpp
#include <opxy/tone.hpp>
// in render(Voice& voice, Shared& shared, u32 owner, Output, Parameters, Pitch):
const opxy::u32 ratio = opxy::tone_ratio_q16(opxy::tone_offset(owner));  // 65536 is 1.0
// multiply each oscillator's or sample's rate by ratio / 65536
```

- `opxy::tone_offset(owner)`: the semitones, -48..48, of the note the voice
  `owner` is playing, as it started (or took at a legato retune); 0 for a note
  started without one, in a build without a declaring player, on the host and
  in the browser preview (a test may supply its own with
  `opxy::configure_preview_tone_offset`). It is fixed for the note, so a kit may
  read it once per block, or at the note's first block.
- `opxy::tone_ratio_q16(semitones)`: 2^(semitones/12) in Q16, 4096 at -48 and
  1048576 at +48, within one Q16 unit plus 1 part in 100,000 (about 1 part in
  4,000 at -48).

A kit that uses `pitch` must not apply the offset again. The tone pitch services
(eight hooks and the 1.3 KB) link only with a player declaring `tonePitch`; in a
build without one, a declaring kit's `tone_offset` resolves at link time to a stub
that answers 0, and the kit costs no hooks or memory. On the audio processor
`tone_offset` is one call and a table read, about 10 instructions. A kit that doesn't declare it keeps its code and
build exactly as without it. Declare it before calling `tone_offset`: without the
declaration a device build links the call only when another machine of the
build declares `tonePitch`.

Not verified on a device.

## Effect pages and shift rows

An effect with five to eight controls may declare `"press": "page"` (SDK 1.7),
as a synth does: a press of any encoder on its send page switches all four
positions between its first four controls and the rest.

An effect may also declare a **shift row** (SDK 1.7): one to four enum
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
  {"id": "order", "label": "Order", "default": 0, "display": "enum",
   "mapping": {"kind": "enum", "labels": ["TPES", "TEPS", "PTES"]}}
]
```

```cpp
const opxy::u32 order = ((static_cast<opxy::u32>(parameters[8]) >> 16) * 3) >> 15;
```

Its `State` is then 4 bytes smaller than otherwise (the slot keeps the send's
number). See the [firmware contract](abi-1.2.1.md#effect-pages-and-shift-rows).

### Effect pages

An effect may draw its own page on the send tracks (SDK 1.7): it declares
`resources.display` and supplies `display.h`, `display.cpp` and
`panel.svg.fragment`, exactly as a synth does ([display API](display.md)).
Each build's layout then gives it a page from 82..255 beside its effect
number, as it gives a synth its own. Stock shows the page an effect's
record names on M1 of a send, so the page replaces stock's FX page there; its
header names and captions the effect's controls, or its shift row's while
Shift is held, and the display reads them all, the shift row too
([input](display.md#effect-pages-sdk-17)). The
[workbench](preview.md#send-effects) draws it on send track 14. An effect that
comes to draw its own page keeps its effect number and is given a page in its
firmware's layout.

### Effect buffers

An effect that needs memory beyond its state, such as a delay line, declares
`"bufferBytes"` in `definition.json` `resources`: whole words, at most 524288
(512 KiB). It needs `"sdk": "1.2"` in `machine.json`, and its `process` takes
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
- **May live in on-chip L2:** with the [`l2_data`](cpu-capabilities.md#l2_data)
  capability a send's buffer may be placed in spare on-chip L2 instead of the
  scratch memory. Nothing changes in the API and an effect declares nothing
  new: assume neither its address nor the kind of memory behind it.

### Tempo

An effect declares `"transport": 1` in `resources` (SDK 1.2) to receive the
audio clock's tempo, read once per block, after the buffer if it has one:

```cpp
void process(State& state, opxy::Buffer buffer, const opxy::Transport& transport,
             opxy::Channel left, opxy::Channel right, opxy::Parameters parameters);
```

`transport.bpm_x10` is the tempo in tenths of BPM, or 0 when there is none
(see [`opxy/transport.hpp`](../sdk/include/opxy/transport.hpp)). Sample
engines get the same transport in their `SampleBlock`, and drum kits through
[`drum_transport`](#synthesis-drum-kits). A control with
`"display": "division"` and a linear 0..1 mapping picks one of stock delay's
note lengths, an eighth of its travel each: 1/32, 1/32 dotted, 1/16, 1/16
dotted, 1/8, 1/8 dotted, 1/4 and 1/2. `opxy::division(control)` gives the index
and `opxy::division_sixteenths` the length in sixteenths of a quarter note, and
the send page shows the length's name in place of the number, as for stock
delay's Size.

An effect whose page shows its own audio ([audio snapshots](display.md#audio-snapshots),
SDK 1.27) takes `const opxy::AudioContext&` after `parameters` and publishes
its send's words there.

`process` writes only the wet return. An effect may declare `dryParameter` in
`machine.json`, naming a control with a linear 0..1 mapping. The adapter returns
that control's raw Q31 word to the stock source mixer. Raising it restores dry
source level without reducing the wet return. For one isolated send with effective
send weight `s` and Dry `d`, the source dry factor is `1 - s*(1-d)`. At full send,
Dry zero removes the source dry and Dry one retains it; at zero send, dry stays
unchanged. Do not add clean audio inside `process` to implement this control.
Without `dryParameter`, the adapter returns unity to preserve the source dry.
Instead, an effect may fix its Dry with `dryLevel` in `machine.json` (SDK 1.7),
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
sits lower, declares `"busShift": N` in `resources` (SDK 1.16), an integer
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

[`send_bus.hpp`](../sdk/platform/opxy-1.2.1/audio/send_bus.hpp) holds the shifts. On
the device they compile to about 18 instructions a frame, 6 to raise and 12 to
lower both channels, so about 1,150 a block plus memory stalls. That count is
from the compiled code, not a measurement. The SDK's CPU figures for an effect,
both the host estimate and the device benchmark, time `process` alone. They
leave out this shift and feed `process` near full-scale input rather than a
raised bus, so add the shift's cost to them yourself.

## Registration boundary

A machine's ID (`definition.json`'s `id`) is its stock name: the engine type the device lists, its catalog and
preset entries, its screen file, its symbol prefix and its C++ namespace. It is a lowercase letter followed by letters, digits or `_`, at most
15 characters. It may not be a stock engine or effect type, a C++ keyword,
`opxy` or `std`, or start with a reserved prefix (`extensions`, `sdk`, `kit`,
`stock`, `local`).

Nor may it name the OP-XY's own content. The ID becomes `content/display/<id>.svg`,
`content/presets/<id>/`, `content/samples/<id>/` and `content/aux_presets/<id>/` on the
device, beside stock's files, so an ID that names a stock screen (`mixer`, `monitor`,
`tape`, `filter`, ...), a stock preset folder (`keys`, `pad`, `pluck`, ...) or a stock
sample folder (`kick`, `snare`, ...) is refused, whatever the machine's kind. A machine
named after a stock screen would overwrite that file, and stock then halts at boot
looking up an element the replacement lacks. The names are the firmware profile's
`stock_content` (`profiles/opxy-1.2.1.json`), listed per content folder. The comparison
ignores letter case, as `sdk.py device push` assumes the device's FAT storage does
(`tooling/device.py`); that is the tooling's assumption, not a measurement on the device,
and the check holds whichever way the device behaves.
Loading a definition, `sdk.py new`, `sdk.py catalog check` (for a machine that is not
retired), `build`, `compile`, `verify`, `kit` and `release`, and the browser builder
(when it opens a kit and when it packages files) all refuse such a name; the message
names the stock file and asks for a rename. An extension's artwork file in
`content/display/` is checked the same way.

`machine.json` declares how the SDK builds the machine:

| Field | Contract |
| --- | --- |
| `schema` | 1 |
| `sdk` | The SDK version the machine targets, `"<major>.<minor>"`. This SDK is 1.45 and builds 1.0 to 1.45 machines (1.40 is unused: the numbering skips it). From 1.19, a synth whose voice pool exceeds 128 KiB keeps its voices on the [heap](#memory-and-limits) |
| `kind` | `synth`, `drum`, `sample`, `effect` or `player` |
| `description` | Plain text of at most 160 characters, shown by the builder and preview |
| `title` | Optional (SDK 1.32): the machine's name in the builder, 1 to 40 printable characters with no surrounding spaces, where it should differ from the name the OP-XY shows (`definition.json` `name`). The builder lists and searches it, and its details name what the OP-XY shows. Without it the builder shows `name` |
| `base` | Sample engines only, and required for them: the stock sampler it forks, `"sampler"` or `"drumSampler"` ([sample engines](#sample-engines)) |
| `sources`, `includes` | Optional extra translation units and include folders inside the machine folder; synths only, since the native plan compiles one source for the other kinds |
| `icon` | Optional builder glyph: SVG path data in a 46 × 48 box, drawn as a stroke. The kind's glyph is used otherwise |
| `presetDefaults` | Optional `{"amp": {...}, "volume": n}` overriding generated factory preset values: the envelope's `attack`, `decay`, `release` and `sustain`, and the track `volume` (16384 by default; 32767 is full), each 0..32767. It does not rewrite existing projects or presets. A drum kit declaring `trackEnvelope` must set `amp.release` |
| `presets` | Optional folder inside the machine folder holding the machine's own [presets](#presets); `sdk` 1.3, instruments only |
| `samples` | Optional folder inside the machine folder holding a sample engine's own [samples](#own-samples), which its presets load; `sdk` 1.10, sample engines forking the sampler |
| `graphics` | Optional `{"grayscale": "panel.grayscale.svg.fragment"}` for developer-authored [grayscale artwork](display.md#grayscale-artwork): a synth's (`sdk` 1.5), or an effect's that draws its own page (`sdk` 1.7); from SDK 1.45 any machine's with its own drawn page (`resources.display`), and `{"grayscale": {"artwork": "...", "include": "<folder>"}}` for a design with [its own display headers](display.md#a-grayscale-design-with-its-own-display-headers), at any `sdk` (an older SDK refuses them) |

An effect's optional `dryParameter` field names the control used by the stock
source dry mixer, as described under [effects](#effects).

### Presets

The [builder](builder.md) installs an init preset for each instrument,
`content/presets/<id>/default.json`, from its control defaults and
`presetDefaults`. A machine can ship its own: save them on an OP-XY running
firmware with the machine, copy the preset files into the folder `presets`
names, and the builder installs each `<name>.json` as
`content/presets/<id>/<name>.json`. A `default.json` there replaces the
generated init preset. Presets store the machine's ID, so they work in any
firmware that holds it.

- A name is lowercase letters, digits, `-` and `_`, at most 24. Other files in
  the folder, except `.md` and hidden files, are refused.
- At most 64 presets, each at most 16 KiB. Stock's preset browser lists a folder of any
  length (its own factory folders hold up to 28); the limit only bounds a kit's size.
- Each is a version 4 OP-XY preset whose `type` is the machine's ID, with
  eight engine `params` from 0 to 32767 and no sample `regions`, since a
  preset never points into a user's sample library. A sample engine shipping
  its [own samples](#own-samples) may point at those instead. Other fields stay
  as the device saved them, except that a synth with a
  [Shift row](#a-synths-shift-row) keeps it in up to 24 regions that point at
  no sample.

From SDK 1.21 a synthesis drum kit without `padMix` may store exactly 24 sample-free pad records instead of empty
`regions`: `model` is `"fm slap"` (the stored-pad marker), `params` holds four packed
Q15 words, and optional `playmode` selects a stock choke/play mode. Optional `hikey`
is the canonical key 53..76 in pad order. No other fields or sample paths are
accepted. Keep track parameters neutral to edit saved pad controls freely.
A `padMix` kit's shipped presets keep empty `regions`: its keys' records also
carry each key's level and pad word (`gain` and `random`, as
[synthesis drum kits](#synthesis-drum-kits) describes for presets saved on the OP-XY), and the
SDK does not check those fields in a shipped preset yet. Presets the user saves
and loads on the OP-XY keep them as before.

#### Own samples

From SDK 1.10 a sample engine forking the sampler (`"base": "sampler"`) can ship
samples of its own, so its init preset and its other presets open with a sound
loaded instead of an empty track. `machine.json` `samples` names a folder of
`<name>.wav` files, and `sdk.py build` installs each as
`content/samples/<id>/<name>.wav`. They live in the OP-XY's content storage, not
in the module memory: stock loads one into its sample memory when a preset
pointing at it is loaded, as it loads any other sample, and the player can still
load another sample over it.

Ship only audio you made yourself or may redistribute under the machine's
licence: never the OP-XY's own content, and no commercial, library or other
third-party sounds you can't relicense. Say in a `README.md` in the samples
folder where each sample comes from, how it was made and under which licence it
ships. Catalog review checks it.

- A name is lowercase letters, digits, `-` and `_`, at most 24. Other files in
  the folder, except `.md` and hidden files, are refused.
- At most 4 samples, each at most 2 MiB: a WAV file of plain 16-bit PCM
  (format 1, not `WAVE_FORMAT_EXTENSIBLE`) at 44.1 kHz, mono or stereo.
- Every sample is loaded by at least one of the machine's [presets](#presets), so
  `samples` needs `presets`.
- A preset points at one in its single sampler region, as stock saves a sample
  engine's preset. Its `sample` is the installed path,
  `content/samples/<id>/<name>.wav`; its `framecount` is the sample's frame
  count; `sample.start` (0 if absent) and `sample.end` lie inside it, and the
  loop markers inside them. `pitch.keycenter` and `hikey` are 0..127, `gain`
  is -30..20 dB, and `reverse` and the loop flags are true or false. `tune`,
  `pan`, `fade.in`, `fade.out` and `loop.crossfade` stay 0: the SDK doesn't
  record their saved ranges yet.
- Presets name the file, so it is installed once however many presets use it.
  A machine without `samples` keeps empty `regions`.
- Projects and presets name a sample by its path. Treat a shipped sample as
  fixed: replacing or removing it under the same name changes or silences every
  project and preset that loads it, and builds never delete files an earlier
  build installed. Give new or changed audio a new name.
- The files share `content/samples/` with whatever else is on the OP-XY. An ID
  naming one of stock's own sample folders is refused (see
  [Registration boundary](#registration-boundary)), but the SDK can't know
  folders you added to the device yourself: check the device's
  `/content/samples/` before choosing a sample engine's ID.
- The browser builder doesn't install samples yet. Its kit still offers the
  machine and its presets, but not the samples: there each preset opens with no
  sample loaded, as a sample engine's presets did before. `sdk.py build`
  installs the samples and the presets as they are.

```json
"regions": [{"sample": "content/samples/mysampler/pad.wav", "framecount": 264600,
  "sample.start": 0, "sample.end": 264600, "pitch.keycenter": 48, "hikey": 127,
  "gain": 0, "tune": 0, "reverse": false, "loop.start": 0, "loop.end": 264600,
  "loop.crossfade": 0, "loop.onrelease": false}]
```

### Identity

A machine is identified by its `definition.json` `id`. Presets save that name,
so it never changes once published. `machine.json` holds no numbers: each
build gives every machine the stock numbers projects save, an engine number
(an effect number for an effect) and a screen number, and keeps them.

| Kind | Engine or effect number | Screen |
| --- | --- | --- |
| `synth` | Engine 63..255 | Its own, 82..255 |
| `sample` | Engine 63..255 | Its base's: the stock sampler's or drum sampler's. An [own screen](#own-screen): its own, 82..255 |
| `effect` | Effect 1, 8, 11, 21, 23..28 or 34..62 | The stock FX screen, or its own, 82..255 (SDK 1.7) |

These numbers exist only in the relocated stock tables, so no machine shares
one with stock. Stock reads a send's effect number as an engine number, so an
engine holding one would take it from every effect: engines are never given
effect numbers (34..62 among them), which effects have to themselves apart
from three fixed machines' numbers. Four core machines, which the
first Open-XY firmware shipped, have fixed numbers held in every firmware
whether it includes them or not
(`FIXED_NUMBERS` in [`tooling/machines/layout.py`](../tooling/machines/layout.py)); three of
them are the only engines on effect numbers (26, 34 and 35), apart from an
engine an existing layout holds on an effect number below 34, outside the engine pool, which keeps it.
Every other machine is numbered by the firmware's **layout**: its record of
every number it has given out, including to machines since dropped, which stay
held so an old project never opens another machine. The builder and
`sdk.py build` write the layout after each build to `layout.json`; give it to
the next build so every machine keeps its numbers. A machine new to the layout
gets numbers from its own place in each pool above, worked out from its ID
(FNV-1a, 32-bit, of the ID's UTF-8 bytes, modulo the pool's size), or the next
free number above it, wrapping around. A machine's own place is worked out over
the whole engine pool, 34..255, so every place stays where it was, but an engine
passes over the effect numbers and is given only 63..255 (the table above).
Earlier SDKs gave engines effect numbers: a layout that holds one lets it go,
and that machine, built now or not, keeps its screen and is given an engine
number from its own place, in ID order, before any machine new to the layout.
Machines are numbered in ID order, never
collection or selection order, so even a build without a layout gives a machine
the same numbers whatever else it includes, unless another machine's place
collides with its own: then the first by ID keeps it. Only a layout guarantees
numbers.
A sample engine's own screen takes a page as a synth's does, and one that
gains a screen keeps its engine number and is given a page.
A [project companion](projects.md) records what a project's numbers meant by
machine ID, so Open-XY firmware with another layout opens the project with the
same machines.

Machines targeting SDK 1.4 or earlier instead list the numbers they ask for in
`identity`, `{"engine": n, "page": p}` or `{"effect": n, "page": 21}`, and
name no `base`. A layout gives them when free, after the machines it moves off
effect numbers and before any new machine's own place, but never an engine an effect number; otherwise it numbers them as any other machine;
a sample engine's `page` 2 forks the sampler and 7 the drum sampler. Such a
machine keeps working unchanged. To move it to `"sdk": "1.5"`, delete
`identity` and, for a sample engine, add its `base`; a 1.5 machine with
`identity` is refused. Its numbers in an existing `layout.json` stay its own
(an engine number among the effect numbers is let go, as above), so build with
the previous layout.

Generated adapters check record/name ownership and screen readiness before
catalog admission; the packager authenticates firmware and constrains writes.
See [native builds](build.md). Generated instrument presets use polyphonic
voice mode.

Arbitrary external-engine loading is not implemented: a machine reaches the
firmware through the collection, from the [catalog](catalog.md) or as a folder
passed to a build with `--machine`.

## Note players

SDK 1.8 adds `"kind": "player"`. A player transforms live and sequenced notes
before the track's instrument receives them. Its `machine.json` declares no
identity or base; the layout assigns an unused player type and its own page.
Use four parameters (or five to eight, below), `"resources": {}` (or the
[track instrument](#a-players-track-instrument-sdk-131), the [lifecycle options](#a-players-lifecycle-sdk-138) and the [Shift buttons](#a-players-shift-buttons-sdk-139)), `player.cpp`
and `panel.svg.fragment` (or, drawing its [own page](#a-players-own-drawn-page-sdk-126),
a display in `resources`, `display.h` and `display.cpp`).
A parameter an encoder doesn't need may be left empty, declared `"absent": true`
as for a synth's empty slot: its title and value stay empty and its encoder turns nothing.
A player with five to eight parameters declares `"press": "page"` (SDK 1.16):
its last four are a second page, parameter `i` on encoder `i - 4`, and a press
of any encoder switches between the two. A slot the second page leaves out
stays empty. The page is per track, starts on the first four and is not saved.
Should stock not place the player's own page, its Maestro page shows the first
four and the player keeps that one page.
Stock keeps all eight parameter words in the project and sets them to the
declared defaults only when the player is chosen, so a project saved while a
player had four parameters opens a later version with five to eight with the 0
its words 4..7 held then, not the new parameters' defaults.
Its header shows [both pages in place](ux.md#more-than-four-controls) (on the dot page; a
[drawn page](#a-players-own-drawn-page-sdk-126) draws it itself).
Players have no instrument presets, audio-render CPU estimate or browser audio preview.

Include `<opxy/player.hpp>` and implement, in the machine's namespace:

```cpp
struct State { /* zero-initialized, at most 2048 bytes, alignment at most 4 */ };
bool press(State&, const opxy::player::Controls&, opxy::u32 note,
           opxy::u32 velocity, opxy::player::Plan&);
bool release(State&, opxy::u32 note);
void display(const State&, const opxy::player::Controls&, opxy::player::Display&);
```

(`display` is the dot page's; a player [drawing its own page](#a-players-own-drawn-page-sdk-126) supplies its
`display.cpp` instead.)

`press` returns false to pass a note through, or true with a plan of zero to
eight tones. Each tone has a MIDI pitch and velocity, and a delay in stock
player steps. Zero sounds on the next step. A plan's tones release together
with its root; at most eight roots can be held. A ninth plan is dropped.

`release` returns true for a silent control key, false to let stock release
its chord. Note callbacks do not allocate, block, log, perform I/O or draw.
State holds no resources. Display reads are advisory while sequencing runs.

A player step is 8 of the sequencer's 1920 ticks per quarter note:
`opxy::player::steps_per_quarter` is 240 (60 steps per sixteenth), and steps
follow the project tempo. That is read from stock's code (Maestro's step
interval of 8 ticks; Arpeggio's rates are its 96-per-quarter table times 20)
and has not been timed on a device. `clock_ticks(phase, ticks_per_quarter)`
runs a clock of another resolution on steps, e.g. a 96-per-quarter clock
ticks twice every five steps. `Controls.bpm_x10` is the audio clock's tempo
word in tenths of a BPM (0 outside 20..300 BPM), for players with time in
seconds. Whether it follows external MIDI sync, and how soon it follows a
tempo edit, has not been checked.

For live changes to held chords, optionally implement
`bool update(State&, const Controls&, Update&)`. After a taken press or any
release, and before every stock player step, the SDK drains at most eight
updates, stopping when it returns false. Calls run on the sequencer role,
so held chords can follow control changes without GUI-side note operations.
An update names an existing `root`, a `plan`, and mode `Replace` or `Add`.
`Replace` releases the old tones and schedules the new plan; an empty plan
silences that root. `Add` keeps sounding and queued tones and appends only
new pitches, up to eight total. A change never starts a root with no current
record. Invalid MIDI values or counts discard the update without changing
the chord. Cleared records are immediately reusable, including at capacity.

On a track muted in the current scene, the SDK drops every tone that comes due,
as stock drops a muted track's sequenced notes and its arpeggiator's notes (stock's
arpeggiator still plays the keys pressed live; a player's tones are dropped either way): the player
still gets its presses, releases, updates and steps (a free-running or held
player keeps its time), tones already sounding end at their own release, and a
dropped tone is never started or ended. From the unmute the player sounds again
from its next tone due, in time. An `Add` of a pitch dropped this way asks for it
again. This applies to every player and needs no declaration.

Optional `void reset(State&)` clears held inputs after stock reset or
all-notes-off; it can preserve machine settings. Without it, the SDK zeroes
State. Keep machine root tracking bounded to eight and clear it on root
release and reset. These callbacks share the same restrictions as `press`.

`Controls.value` contains the Q31 parameter words in definition order: four,
or all eight for a player with a second page. Declared enums with
2..255 choices move one choice per encoder detent, storing the choice's centre.
Other mappings retain the Maestro controller's editing: 64 steps, four choices,
continuous, and off/on, respectively. On the second page they edit continuously.
`lowest_key` is the track keyboard's lowest F at its current octave. Stock's
octave setter publishes this independently of sample-engine selection.

The header uses the definition labels and `Display.values`, one entry per
parameter. A one-page player keeps the stock header. For a paged player the
SDK adds the [two-page header](display.md#two-page-header) as the first nodes
of the artwork's root `<g>` and draws it: keep the player's own artwork below
y=38. `lit` shows the 24 `<id>_dot_0..23`
circles or filled paths; `text` replaces the centered `<id>_text` text leaf.
`display` receives a zeroed `Display` every frame, so a string it leaves
alone (a value it does not write, such as `values[4..7]` of a one-page
player) is empty; every string it writes must terminate within its fixed
array. The SDK then fills `played[4]` from emitted, still-held stock chord records, ignoring queued
strum tones, and supplies `lowest_key` for the output keyboard.

The output keyboard is optional: omit all its key and activity nodes for an
input-only page. When present, it binds `<id>_key_0..127` paths and
`<id>_played_0..127` circles or filled paths. Author white keys as 10 by 44
paths and black keys as 6 by 27 paths at the origin, white keys before black
keys in SVG order, then activity dots. Use explicit fill and stroke and a
`matrix(1 0 0 1 x y)` transform on every binding. The SDK lays out these
keys in the lower 444-pixel-wide row at y=174, fitting whole F-to-E octaves
around the input keyboard and every emitted note. This preserves octaves
under voicing, spread and simultaneous chords. MIDI endpoints use partial
octaves. Hidden nodes move beyond the display.

### A player's own drawn page (SDK 1.26)

A player may instead draw its page as a synth draws its screen: declare
`"resources": {"display": {...}}` with the [display fields](display.md#declaration)
(from SDK 1.28 also the [extended](display.md#extended-drawing) keys), `"sdk": "1.26"`
(`"1.28"` for an extended display), and supply `display.h` (the `DisplayState` and
`Frame` types, as a synth's) and `display.cpp`:

```cpp
void display_reset(DisplayState&);
void display(DisplayState&, const State&, const opxy::player::Controls&,
             const opxy::draw::Input&, Frame&);
```

The SDK compiles `display.cpp` in the player's one unit, after `player.cpp`, so
it reads `State` directly: the same advisory GUI read as `display(const State&, ...)`
above, while the sequencer may be changing it. The frame, its validation and its
artwork bindings are a synth's ([display](display.md#frame)); the dot page's
`<id>_dot_*`, `<id>_text`, keyboard and output-keyboard nodes are not used, and
the SDK fills no `played` notes. `draw::Input` carries the player's eight controls
in `slots`, the page shown in `shown` and `parameters` (slots 4..7 on a paged
player's second page, `line` 1 there), `elapsed`, `track`, the track's
`note_serial` and [note activity](display.md#note-activity-sdk-11), its
[amp envelope](display.md#amp-envelope-sdk-110), and `shift` as `Controls.shift`;
the shift row's values and turns are in `Controls`. `reduced_motion` is 0, the
drum fields 0. The display resets when its page is shown again or the track
changes, as a synth's does. With `encoderActivity` the input is
`draw::EncoderInput`, which `display` takes in place of `draw::Input`.

A one-page player keeps the stock header: its labels, and each value the frame's
`header` caption or else the amount 0..100. A paged player draws the
[two-page header](display.md#two-page-header) itself, in its own frame and
artwork, as a paged synth does; the SDK adds none. No fragment is generated for a player: copy the
header block, with its cover over the stock header, from the `panel.svg.fragment` of an eight-control
synth (`sdk.py new --controls 8`), or the stock header's values show beneath its own. A `fullCanvas`
page has no header. `sdk.py test` checks the artwork against the declared display and runs
the display on the host with `player.cpp` over a held key's frames, refusing
invalid ones; it also builds the page's browser preview, which the builder shows (with
Clang's wasm32 target and Node.js, as a synth's preview needs).

Not yet run on a device: the renderer is the dot page's registration and
compositor path with the synth renderer's frame application, compiled into the
player's unit.

Player types remain stable when a subsequent build uses the saved layout.
Stock firmware replaces an unknown saved player with Arpeggio. Project
companions currently describe engine/effect identities only: preserve the
firmware's `layout.json` for player identities.

### A player's Shift layer (SDK 1.16)

A player may declare a shift row: `"shift"` in `definition.json`, enum
controls of 2..255 choices (declared as an effect's, no packing limit), one to
four, or one to eight for a player whose press switches the page, and declare
`"sdk": "1.16"`. The row's ids and labels are for the author only: the player
receives each control's word, not its label, so a page that shows the row
names its choices itself.

As in a [synth's Shift row](#a-synths-shift-row), entry `i` sits under page
`i / 4`, encoder `i % 4`. With Shift held, encoder k of the page shown steps
entry `row + k` one choice per detent, where `row` is 0 on the first page and
4 on the second; a player of one page always has row 0. On a player that
declares a shift row, every Shift + turn adds its signed detents to
`Controls.shift_turns[row + k]` (wrapping), declared entry or not. A player
without a shift row ignores Shift: Shift + turn edits its controls as a turn
does, and its `shift_turns` stay 0. `Controls.shift_value[i]` holds entry i's choice
centre word, 0 beyond the row; read it with
`opxy::player::choice(value, choices)`. So on a paged player:

| Page shown | Encoder k without Shift | Encoder k with Shift |
| --- | --- | --- |
| First | `value[k]` | `shift_value[k]`, `shift_turns[k]` |
| Second | `value[4 + k]` | `shift_value[4 + k]`, `shift_turns[4 + k]` |

A press with Shift held does not reach a player, so Shift and a press do not
switch pages (on a synth they do): let go of Shift, press, and hold it again.

Every player also receives `Controls.shift` (1 while Shift is held, published
once per GUI frame) and `Controls.clicks[k]` (a wrapping count of encoder k's
clicks, a press released without a turn and without Shift, while the player's
page is shown). `clicks` counts only the presses the SDK does not take: a
paged player's press switches its page, so a paged player's `clicks` stay 0
(unless stock did not place its page: it then has one page and counts them).
On a player of one page stock still receives the click; on encoder 4 that is
stock's toggle of the fourth control (its hold switch: it sets that control to
its first or last value) and Maestro's hold-mode callback, which the SDK's turns
otherwise bypass, as without the SDK: a player that counts `clicks[3]` gets both
with every click. A player that acts on encoder 4's click itself declares
`"press": "click"` at the top of `definition.json` (SDK 1.16, one page of up to
four parameters): its presses are then only clicks, and encoder 4's click no
longer runs the toggle or the callback, which would otherwise flip whatever the
click did (a latch the click turns on, the toggle turns off).
Keep the last counts in `State` to see new ones.

The SDK builds `Controls` (112 bytes since SDK 1.16, 36 before) for every
press, release and stock step of each SDK player, and for its page each GUI
frame. That takes 93 instructions more than before 1.16 on the usual path
(fewer when the tempo is out of range): the shift words, turns and clicks are
two loops of exactly eight words and four bytes, and the tempo a fixed
decoding, so the cost does not vary with the player. At roughly one cycle per
instruction that is about 100 cycles a call, 0.02 % of the 580,352-cycle
audio block, plus up to three cache-line fills when the 72-byte input area (68 bytes before SDK 1.39) is
not in cache. A player declaring [`shiftButtons`](#a-players-shift-buttons-sdk-139)
(SDK 1.39) pays about 50 instructions more a call: one more call, the 112 bytes
copied once more (28 words) into its 116- or 120-byte `Controls`, and four bytes
appended; the same for every such player, and nothing for any other. Counted from the
compiler's listing, not timed on a device.

Shift values and counters live beside `State` in the player object: they
start at the row's defaults and zero when the player is built (chosen, or a
project loads) and are **not saved with the project**, unlike the controls
(a one-page player can keep its row with the pattern: [`saveShift`](#a-players-lifecycle-sdk-138)).
Not verified on a device: that stock's Maestro controller reaches the SDK's
turn hook while Shift is held (if it does not, Shift turns do nothing), and
that stock delivers keyboard notes to the player while Shift is held. Shift +
encoder clicks and key events other than notes are not available to players,
except Shift + minus and Shift + plus, which a player can take
([Shift buttons](#a-players-shift-buttons-sdk-139)); the -/+ keys alone stay
stock's octave change, which `lowest_key` follows.

### A player's track instrument (SDK 1.31)

A player declaring `"resources": {"trackInstrument": 1}` (SDK 1.31 or
later) also receives `Controls.instrument`, the kind of instrument its track
holds, as stock classifies it:
`opxy::player::DrumInstrument` for stock's drum sampler, its drum synth or an
SDK drum kit, `OtherInstrument` for anything else (a synth, the keyboard
sampler, a sample engine, an empty track) and on a track outside the eight
instrument tracks. A player can then behave differently on a drum track, for
example playing fixed pads (keys 53..76) instead of notes of a scale. Like
`shift`, the GUI publishes it once per frame for every instrument track and
a callback reads the latest, so after the track's instrument changes, `press`,
`update` and `display` see the new kind within a frame. A sample engine that
forks the drum sampler reads `OtherInstrument`: stock does not classify it as
a drum.

`instrument` follows `clicks` (offset 112; `Controls` is 116 bytes). It exists
only for a player declaring `trackInstrument`: the SDK compiles that player's
own code with it and links the track instrument's unit, which publishes the
kinds and gives the player its `Controls`. Every other player, in any build,
keeps the 112-byte `Controls` and its code exactly as without the
declaration, and a build without a declaring player links nothing of it: its
firmware is the same as without the feature. `trackInstrument` is 0 or 1, for
a note player only, and the key itself, even as 0, needs `"sdk": "1.31"` or
later. A player declaring SDK 1.25 to 1.30 has `instrument` without declaring
anything, as those SDKs gave it, and its build links the track instrument's unit
the same way. From 1.31, without the declaration, a
player's own code reading `instrument` on its `Controls` does not compile, and
one naming `DrumInstrument` or `OtherInstrument` outside comments is refused
(its tests and tools aside).
In a build with a declaring player, its `Controls` go through one more call,
which copies them and reads a published byte per track, and each GUI frame asks
stock for eight tracks' engines; neither is timed on a device ([firmware](abi-1.2.1.md#players-track-instrument)).

### A player's lifecycle (SDK 1.38)

For the v2 contract see [Player lifecycle](player-lifecycle.md).

Three options in `resources`, each 0 or 1, for a note player only; the keys
themselves, even as 0, need `"sdk": "1.38"` or later. A player declaring one
compiles its own code with it, and its build links the `player_lifecycle`
service ([firmware](abi-1.2.1.md#players-lifecycle)). Every other player, in
any build, keeps its code exactly as without them, and a build without a
declaring player links nothing of it: its firmware is the same as without the
feature.

**`controlUpdates`.** Stock steps a player only while it holds a chord record,
so without this option `update` reads a turn, a Shift + turn or a click made
with nothing sounding only at the next key. Stock asks every track's player
once per sequencer tick whether it holds one, playing or stopped. With
`controlUpdates`, while stock will not step the player (no chord record held,
and with `lifecycle` not running), the SDK drains `update` before answering
whenever the controls it reads (`value`, `shift_value`, `shift_turns`,
`clicks` and, with [Shift buttons](#a-players-shift-buttons-sdk-139),
`shift_presses`, with [encoder turns](#a-players-encoder-turns-sdk-144), any
turn) differ from those the last drain read, and once after the player is
built, before any turn. With no record held an update can release nothing, so
such a drain only reads; a player stock steps keeps draining right before each
step, as without the option. No step is added and no tone moves: stock's clock,
and when every tone sounds and ends, are as without the option. Drains run on
stock's sequencer thread, as every other drain does; on the OP-XY that thread
runs on the GUI processor. `update` may be called with no root held;
an update naming a root that is not held changes nothing, as before. A control
that changes and changes back before the next tick is not seen, and one that
does not move (a turn at the end of its range) is not a change.

**`lifecycle`.**
- All-notes-off (the transport stopping, switching the player off) also clears
  the chord records, as stock reset does. `reset` (or the SDK's zeroing) has
  forgotten every root then, so a record whose key is already up could never
  be updated or released: its tones would hold, and its record slot be lost.
- Reset and all-notes-off keep a copy of `State`, and of the shift row and click
  counts beside it, as they left them, one per track and player. Whenever the
  player is built on that track again, the SDK restores that copy, so it keeps what its
  `reset` keeps (its settings, a sequence, a drawing): choosing it from the
  track's player menu after another player, or switching to a pattern whose
  track has it after one with another player. A pattern switch that keeps the
  same player on the track builds nothing, and `State` stays as reset left it.
  So a track's copy is shared by its patterns. The copies are not saved with
  the project (a player declaring [`projectState`](#a-players-project-state-sdk-141)
  saves its own bytes) and last until another project becomes active or the device
  restarts; before the first copy a player starts from a zeroed `State`.
- Choosing the player again from the menu also brings back its four
  parameters (and with `saveShift` the shift row) as they were when the menu
  switched it away, in place of the defaults stock stores; the first time it is
  chosen on a track, or after it left only through a pattern switch (whose
  pattern keeps its words), it gets the defaults as before.
- When another project becomes active (loaded, the workspace at startup
  included; a new project too, as read from stock's code), every SDK player
  is built again from a zeroed `State` for it and every copy is forgotten, so nothing carries from one project into another. Without
  `lifecycle` in the build, a player keeps its `State` through a project load
  when the new project has the same player on the track, as stock keeps the
  object.
- An optional `bool running(const State&)` keeps the player stepping without
  a chord record, for an engine that moves on its own (physics, a free-running
  clock): `update` runs before every step, as with a held chord. It is not
  asked from a reset or an all-notes-off until the next press, so stopping
  the transport or switching the player off stops it. A taken press with no
  chord record held, even one that sounds nothing, restarts stock's clock, as
  stock's own press does (its steps from the press with the transport stopped,
  the song's while playing), so a press's tones sound when they would without
  `running`. Starting the transport zeroes every player clock's start
  (`8d57ee34`) and the tick counter, so steps follow the song, as for a stock
  player.
  A player defining `running` must declare `lifecycle`: without it the SDK
  would never ask, and such a player is refused.
  From SDK 1.44, `"runAfterReset": 1` (with `lifecycle` and `running`) keeps
  asking `running` after a reset or an all-notes-off, so an engine that moves on
  its own keeps moving through a transport stop, a mute or the player switched
  off and on; it stops once the player is off in the track's pattern (stock's own
  test before it routes a note to the player, `8d586150`), as any other player.
  From SDK 1.42, a lifecycle player can define `void step(State&)`. It runs
  once per sequencer step, before control updates and stock playback. Use
  `running` to keep that clock active until the last delayed event has finished.
  A key press, release or control-only update does not advance this callback,
  and it is not called from a reset or an all-notes-off until the next press.
  The adapter calls any `void step(State&)` in the player's namespace, so a
  helper of that name and form written before 1.42 runs every step once the
  player targets 1.42. From 1.42 a player names nothing else `step` at
  namespace scope: a `step` of another form (`const State&`, another return
  type, more parameters, a template) or in another namespace (an unnamed one
  inside the player's included) would never be called, and is refused, as is
  a `step` in a player that does not declare `lifecycle`.

**`saveShift`.** A player's shift row starts at its defaults whenever the player
is built (chosen, or a project loads) and is not saved. With `saveShift`, a
player with a shift row and one page keeps it in its parameter words 4..7,
which stock saves with the pattern as it saves the four controls:
`Controls.shift_value[k]` is word `4 + k` (and `value[4 + k]` holds the same
word), Shift + encoder `k` edits it through stock's parameter setter one
choice a detent, and choosing the player stores the row's defaults there with
the four controls' (its catalog defaults). It is per pattern, as the controls
are. `shift_turns` and `clicks` are counters and are not saved. A project saved
before the player declared `saveShift` opens with what its words 4..7 held
(0, the first choice), not the row's defaults. A paged player's words 4..7 are
its second page, so stock has no room for its shift row: `saveShift` is refused
there, and with no shift row.

Not verified on a device: none of the three options has run on an OP-XY. That
stock asks every player once per tick while the transport is stopped is read
from stock's code (the per-track player clock `8d57e9fc`, called for all
sixteen tracks from the sequencer's tick); with stock's flag at `86bd0094`
set it skips the steps, but not the question, while the transport is stopped.

### A player's Shift buttons (SDK 1.39)

A player declaring `"resources": {"shiftButtons": ["minus", "plus"]}` (either
or both, each once; `"sdk": "1.39"` or later) takes those buttons pressed while
Shift is held on its own page: each such press adds one to
`Controls.shift_presses[b]` (a wrapping byte count; `b` is
`opxy::player::minus_button` or `plus_button`), and stock receives neither the
press nor its repeats nor its release, so it does nothing of its own with them.
Keep the last counts in `State` to see new ones, as for `clicks`:

```cpp
const u8 minus = controls.shift_presses[opxy::player::minus_button];
if (minus != state.last_minus) { /* act once per press */ state.last_minus = minus; }
```

A press counts only while all of these hold when it arrives: Shift is held,
stock takes key input, no menu or overlay is open over the player page, the last
GUI frame showed the player page (the page a
player's own page replaces), and the selected track's player is this one and
declares that button. Any other press is stock's, as is a press of a button
the player does not declare: the -/+ keys alone keep changing the track's
octave (`lowest_key` follows it), and Shift + a button stays stock's on every
other page and track. A press stock received keeps its repeats and release with
stock even if Shift is pressed meanwhile; a taken press keeps its release from
stock even if Shift or the page changes before it is let go. Other players see
nothing of another track's presses.

The counts live beside `State`, start at zero when the player is built (chosen,
or a project loads), are not saved, and with [`lifecycle`](#a-players-lifecycle-sdk-138)
are kept and restored with it. They arrive like the other controls: at the
next `press`, `release` or step, or, with
[`controlUpdates`](#a-players-lifecycle-sdk-138), at the next sequencer tick
with nothing held; a player that should act at once on a press with nothing
sounding declares both.

`shift_presses` follows `clicks`, or `instrument` where the player declares
[`trackInstrument`](#a-players-track-instrument-sdk-131) (offset 112 or 116;
`Controls` is then 116 or 120 bytes). It exists only for a player declaring
`shiftButtons`: the SDK compiles that player's own code (and its preview and
page check) with it, and links the `player_buttons` service
([firmware](abi-1.2.1.md#players-shift-buttons)). Every other player keeps its
`Controls` and its code exactly as without the declaration; a build without a
declaring player links nothing of it. The service enters at stock's queued key
dispatch, before the extensions' key router, which then sees every event the
service does not take, as before.

Not verified on a device: none of it has run on an OP-XY. What stock itself does
with Shift + minus or plus on the player page is not known from its code (its
top controller's shifted key handler, then a global one); a declaring player
gives that up on its own page.

## Sharing a machine module

A family can distribute the same C++ library with each machine. Each machine
remains independently buildable. Put the library in `modules/osc/` under the
machine folder and add this member to `machine.json`.

```json
"modules": [{
  "name": "osc",
  "repository": "example/synths",
  "license": "MIT",
  "upstream": "https://github.com/example/osc",
  "sources": ["wave.cpp"],
  "headers": ["wave.hpp"]
}]
```

Use the declaring repository's canonical name and the actual upstream and
license. Keep copyright notices and check redistribution rights. Both file
lists are relative to the module folder. Do not repeat files in the machine's
own `sources`. This example uses the following public header in `wave.hpp`.

```cpp
#pragma once
#include <opxy/module.hpp>
#include <opxy/core/Types.hpp>

OPXY_MODULE_NAMESPACE_BEGIN(osc)
opxy::i32 sample(opxy::u32 phase);
OPXY_MODULE_NAMESPACE_END
```

In `wave.cpp`, keep includes outside the namespace and pass any state from
the voice or shared object.

```cpp
#include "wave.hpp"
#include <opxy/math/oscillator.hpp>

OPXY_MODULE_NAMESPACE_BEGIN(osc)
opxy::i32 sample(opxy::u32 phase)
{
    return opxy::math::sinQ15(phase);
}
OPXY_MODULE_NAMESPACE_END
```

Include `"modules/osc/wave.hpp"` in the machine and call `osc::sample(phase)`.
Use literal quoted includes for private headers below the including folder
and angle brackets for public SDK headers. Native compilation gives each
module its own namespace based on its declaration, transitive inputs and
compiler settings. Two revisions coexist. A machine-local parameter header,
ROM float substitution or machine-specific define cannot configure a shared
unit. Module objects with writable storage or exports outside their namespace
fail the native build.

The native linker and browser keep one copy for the selected users. The
builder's **Shared** allocation includes this code, referenced SDK tables and
alignment. A module disappears when its last user is deselected. Standalone
previews and machine tests compile the declared sources automatically.

The [music helpers](../sdk/include/opxy/music/README.md),
[fixed-point math](../sdk/include/opxy/math/README.md),
[noise generators](../sdk/include/opxy/dsp/README.md) and
[display helpers](../sdk/include/opxy/ui/README.md) are opt-in. Before replacing
sound code, compare renders at the same seeds, notes, control positions and
event times. Preserve the original implementation if the results differ unless
the author listens and explicitly chooses the change.
