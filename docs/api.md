# Machine API

Create a machine with [the walkthrough](first-machine.md). Use the
[public C++ reference](https://open-xy.com/docs/api/) for types and signatures
or build it with `python sdk.py docs --strict`. Keep the manifest and definition
at the machine root. Each adapter selects the public contract from `machine.json`.
The [feature guide](features.md) explains v2 ranges, stability and opt-in.
For existing projects, start with [migration](migration/v1-to-v2.md).

| Machine | Implementation |
| --- | --- |
| [Synth](machines/synth.md) | `engine.cpp` and a [display](display.md) |
| [Drum kit](machines/drum.md) | Synth voice with per-key model selection |
| [Sample engine](machines/sample-engine.md) | `sample.cpp` with borrowed sample data |
| [Effect](machines/effect.md) | `fx.cpp` on a stereo send |
| [Player](machines/player.md) | `player.cpp` for note gestures and sequencing |
| [Track control](machines/track-control.md) | `control.cpp` for auxiliary track behavior |

Read the [platform rules](rules.md), [parameters](parameters.md) and
[architecture](architecture.md) before adding resources. Keep machine IDs,
parameter slots and saved choice IDs stable across releases. Use
[host tests](../sdk/include/opxy/testing/README.md) to check behavior and
[hardware profiling](profiling.md) to measure device cost.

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
  [`divide.hpp`](../sdk/include/opxy/math/Divide.hpp)'s `quotient16` is exact and
  inline: 17 single-cycle divide steps on the device.
- **Floating point** has no hardware either. Keep audio in integers, or let a
  machine that needs float, audio included, run it in the chip's
  [boot ROM](#rom-float), whose results it then follows;
  [`q31.hpp`](../sdk/include/opxy/math/Q31.hpp) has the fixed-point helpers: a
  saturating multiply, a saturating add and a saturating
  left shift, `shift_left`, one instruction each on the device. Use it rather
  than `<<`, which wraps. The SDK adds `subtract`, an arithmetic
  `shift_right` and `saturate` (a 64-bit value into Q31), and 1.15 helpers in
  [`q15.hpp`](../sdk/include/opxy/math/Q15.hpp): `saturate`, `add`, `subtract`,
  `normalize` (shift out redundant sign bits), `multiply` (truncating) and
  `multiply_nearest` (rounding). `multiply` is the 1.15 product of two `i16`
  values; `product` stays the integer 16 x 16 product of two words' low halves.
  `q31::saturate` is a short compare and select; the others are one or two
  instructions on the device. All give the same results on the host. None
  reads or sets the rounding mode: `multiply_nearest` rounds an exact tie in
  the processor's current mode (unbiased, to even, after reset; the host
  always rounds to even), so do not depend on which way a tie falls. The processor also
  supplies these operations, one instruction each: `q15::half`,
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
  [`q15.hpp`](../sdk/include/opxy/math/Q15.hpp)'s `product` is always the one
  16-bit multiply.
- **Dispatch per sample** through a chain of sections or modes (`switch` on
  an order, an on/off test) costs branches on every sample. Run each section
  over the whole block in turn instead.
- **A hot loop the compiler schedules poorly** can become a machine's own
  hand-written [native routine](#native-routines), once the C++ is as lean as
  it gets.

### What a voice's block costs on the device

A machine's code and data live in external memory behind the core's caches,
and the work stock does between blocks pushes them out. So in a
[one-voice measurement](profiling.md) a block starts cold, and it pays for every
line of code and data it touches as well as for its instructions. Measured on
OS 1.2.1, against the 580,352-cycle block budget:

| Cost | About |
| --- | --- |
| Stock's own per-voice work and the adapter (a synth whose render writes silence) | 1.2% |
| A load that hits the cache, in any memory a machine owns: tables, voice, stack, output | 1 cycle |
| A 32-byte line of code or data not in the cache | 30 cycles: 1% of the budget is about 190 lines, or 6 KB |

A stock synth measures 1.6% to 2.7%, so its own work costs 0.4% to 1.5% above
that floor, and stock engines are built for it: each runs one parameter routine
of about 40 to 120 instructions a block, then sample loops of 3 to 5
instructions a sample (a mix, an integrator) or about 20 (a computed waveform).
Dissolve's sample code and tables sit in on-chip memory, which machine code
cannot use. A render that runs 10 KB of compiled code once a block spends about
0.7% fetching it, before any arithmetic: make the path every block takes small.

- **Count the bytes a block runs, not only its instructions.** Put rare paths
  (a note's start, a recompute after a knob moves) in functions of their own,
  outside the path every block runs. Reach each piece of per-block work through
  a call (a small table of functions works) rather than inlining it all into
  one large render. Keep the fields every block reads together at the start of
  the voice, and drop per-block passes that guarantee nothing, such as a
  clamp the gains already keep the output under.
- **Work a value out when its inputs change**, not every block: body or filter
  tables, gain weights, coefficients. Keep the result in the voice beside the
  knob values it came from, and compare those first.
- **Spread the rest across blocks.** Give each piece of control work a slot
  and run one slot a block over a period of 8 or 16 blocks: the gains, the
  body, a step of a search, the pitches. Ramp each gain across the period to the
  value its slot worked out, and glide each coefficient. A block then runs the
  sample loops and one small slot, so a knob moving every block (a p-lock
  slide, an LFO) costs about what a held one does. A move reaches the sound up
  to one period later: 8 blocks are 12 ms, 16 blocks 23 ms.
- **Start a note over silent blocks** when its setup is heavy. A note started
  at once does every slot's work in its first block, which becomes the voice's
  worst block; set it up over its first blocks and let it sound from the next
  (four blocks are 5.8 ms).
- **A sine from a recurrence** costs two multiplies a sample and reads no
  table: the magic circle `x -= e * y; y += e * x` with `e = 2 sin(pi f / fs)`
  holds `x² + y² - e x y` constant. Its `y` peaks at `sqrt(K / c)`, with
  `c = 1 - e²/4`, so it swells by up to `1 / cos(pi f / fs)` as the pitch rises,
  and each step of `e` moves `K` a little. Pull `K` back towards `A² c` every
  block (one correction a block, from the circle's own state) to hold the peak
  at `A`. Keep a silent or muted partial's gain ramp moving, or it restarts at
  a stale level.
- **Re-measure on the device.** The host estimate keeps everything in its
  caches: a loop rewritten in fewer instructions can save nothing on the
  device when its cost was the lines it touched, and the gain from touching
  fewer lines doesn't show on the host.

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
[`native.hpp`](../sdk/include/opxy/system/Native.hpp), which picks the routine in a
firmware build and the reference everywhere else, so machine C++ still needs no
`#if`. The two must have the same type, which the macro checks:

```cpp
#pragma once
#include <opxy/system/Native.hpp>
#include <opxy/core/Types.hpp>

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

## Device seed

For repeatable local variation in SDK 2.x, declare `"deviceSeed": 1` in
`resources` and include [DeviceSeed.hpp](../sdk/include/opxy/system/DeviceSeed.hpp).
Call `opxy::deviceSeed(seed)` with an `opxy::u32`. On failure it leaves the
value unchanged. Use a default until it succeeds, then cache the result.
This interface returns a stable 32-bit value without exposing the raw bytes.
It can identify a unit. Keep it local and out of saved projects. Choose
either `deviceSeed` or `deviceIdentity`.

## Device identity

A machine of any kind may read the device identity: 18 bytes that
the OP-XY's boot information holds for the unit, the same on every boot. A
machine can derive per-unit values from them, such as a seed that makes each
unit's instrument sound slightly different, and get the same values on every
boot. It declares `"deviceIdentity": 1` in `resources` and includes
[`opxy/system/DeviceIdentity.hpp`](../sdk/include/opxy/system/DeviceIdentity.hpp):

```cpp
#include <opxy/system/DeviceIdentity.hpp>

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

For repeatable variation, declare the same resource and use `opxy::deviceSeed`.
It applies 32-bit FNV-1a to all 18 bytes. Use a local default until the identity arrives.
Cache the result on success. For example, a sequencer can choose one of eight variations at a pattern boundary.

```cpp
opxy::u32 seed = 0;
if (opxy::deviceSeed(seed)) {
    // Select a variation with seed % 8.
}
```

The seed can identify a unit. Keep it on the device and out of saved projects.
It provides neither secrecy nor proof of identity.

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
`opxy::testing::setDeviceIdentity(bytes)` from `<opxy/testing/DeviceIdentity.hpp>`, or pass `nullptr` to make the
identity unknown, as on the device just after boot; on the device that call
does nothing and returns false.

A machine that includes the header must declare `"deviceIdentity": 1`. Only a
firmware with such a machine, every loader base, or a `--loadable` build whose files declare it links the service that reads, sends and receives
the identity; others are unchanged. The service adds a check to each pass of
stock's main loop (on the audio processor it returns at once) and to each of
stock's global parameter messages the audio processor receives, and sends the
identity 32 times, at most once a second, from when it is read ([firmware
ABI](abi-1.2.1.md#device-identity)).

## ROM float

A machine of any kind may run its own single-precision float
arithmetic in routines of the chip's boot ROM instead of linked software. It
declares `"romFloat": 1` in `resources`. Its add, subtract, multiply, divide
and conversions between `float` and 32-bit integers, which GCC otherwise
calls libgcc's software helpers for, then call the ROM, and it may call four
maths functions that only ROM float provides, declared by
[`opxy/math/RomFloat.hpp`](../sdk/include/opxy/math/RomFloat.hpp) (the SDK has no
`<math.h>`, so a machine's own header of that name is never shadowed):

```cpp
#include <opxy/math/RomFloat.hpp>  // sqrtf, sinf, logf, log10f

const float x = 320.0f + 200.0f * sinf(angle);
```

The key covers all of the machine's own C++, its audio callbacks as much as
its screen: declaring it is the machine's choice that **its audio follows the
ROM routines' results** on the device, with the differences below, in return
for their speed. Only the declaring machine's compiled objects change (its own units and the
adapter code the SDK generates for it): other machines in the same firmware
keep libgcc's helpers, and a firmware without such a machine is unchanged,
except a loader base, which links the ROM entries for the files it may load. A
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
([`FloatMaths.cpp`](../sdk/host/FloatMaths.cpp): `sqrtf` exact,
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
[`opxy/math/RomFloat.hpp`](../sdk/include/opxy/math/RomFloat.hpp) gives each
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
#include <opxy/core/Module.hpp>
#include <opxy/core/Types.hpp>

OPXY_MODULE_NAMESPACE_BEGIN(osc)
opxy::i32 sample(opxy::u32 phase);
OPXY_MODULE_NAMESPACE_END
```

In `wave.cpp`, keep includes outside the namespace and pass any state from
the voice or shared object.

```cpp
#include "wave.hpp"
#include <opxy/math/Oscillator.hpp>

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
compiler settings. SDK v2 applies the same feature permissions to a module
as to its machine. Machines with different SDK compiler settings use separate
copies. For example, a kit must declare `tonePitch` even when a shared
module reads the pitch offset. Module code cannot depend on a machine's
generated parameter header or ROM float substitutions. The native build
rejects writable module storage and exports outside the module namespace.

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
