# CPU capabilities

This is a platform internals reference. Machine authors can start with
[profiling](profiling.md). See [architecture](architecture.md) for ownership.

Build capabilities ([settings extensions](extensions.md#settings-extensions),
`"build": true` in [`profiles/extensions.json`](../profiles/extensions.json)) that
cut the stock firmware's audio work, or change how it sheds load. All of them are
**experimental**. Each is a named group of SDK-owned edits, off unless a settings
extension in the collection names it. Off, every one of its sites holds stock's
bytes and its SDK units are not linked. Every edit carries
the stock bytes it replaces (`before`), and the build refuses an image whose site
differs (`tooling/firmware.py` `assemble`). `fast_helpers` is the exception: it
has no site and no unit of its own, and its two units are linked either way, from
the plain sources when it is off ([below](#fast_helpers)). So is `hot_code`, a step
of `sdk.py build` on the built image ([below](#hot_code)). No build capability has a
setting: declared by a selected extension, it is on. An `extension.json` that still
gives one a value (`"settings": {"fast_helpers": 0}`, as `cpu`'s once did) loads with
a warning, and the value is ignored.

The build capabilities are chosen when the firmware is built, by `sdk.py build` or the
builder: `sdk.py settings apply` refuses them. The builder offers every one except the [deprecated idle capability](#idle).
Kits carry both versions of the buffered effect adapter ([builder](builder.md#capabilities)).
`sdk.py settings show --image os.ldr` reports
whether an image was built with each, except `fast_helpers`, which has no site in
the image: a build's `analysis/compile-report.json` names the sources it chose
under `unit_sources` when it is on (the key is absent when it is off).

Firmware coverage: every capability below has addresses for **OP-XY OS 1.2.1 only**
(`profiles/opxy-1.2.1.json`). A build whose profile lacks a selected capability's
service fails with "the <name> capability has no firmware sites for OP-XY OS
<version>".

The SDK's one CPU extension, `extensions/cpu` ("CPU (experimental)"), selects nine:
`block_trims`, `output_slack`, `load_governor`, `pitch_constants`,
`fast_helpers`, `hot_code`, `l2_loader`, `l2_wide`, `l2_data` and `fast_memory`, every one on: it has no settings, so
ticking it is the one switch. It does not select
`idle`, which is [deprecated](#idle), or `release_floor`. The builder offers it: a build of a kit's whole
collection there is byte for byte `sdk.py build` of that collection with `cpu` at the
same profiling. `hot_code` always runs with the SDK's shipped plan for the
firmware ([below](#hot_code)), so `cpu` is always fully on. A collection that wants only some of the
capabilities selects them with a settings extension of its own that names just those,
in place of `cpu` (`sdk.py build` takes a settings extension from any folder the
collection names).

**What has run on a device: nothing from this repository.** No build made from this
repository with any of these capabilities on has run on a device. A capability
off leaves stock's bytes (and, for `fast_helpers`, the plain helpers), which a build
without it has byte for byte ([Off means off](#off-means-off)).

| Capability | Edits | Units linked when on |
| --- | --- | --- |
| `idle` | hooks `sdk_send_fx` at `8d5116a0` and `8d511908`, `sdk_idle_render` at `8d51c7a6` | `send_fx`, `idle_cut` |
| `block_trims` | hooks `sdk_track_mix` at `8d511014` and (without profiling) `8d510f04`, `sdk_lfo_pass` at `11a044e6`, `sdk_tape_play` at `8d503878`, `sdk_tape_tail` at `8d50fac4` | `track_hooks`, `floor_hooks` |
| `output_slack` | hook `sdk_dsp_block_audio` at `8c0c6ffe` (and, once armed, a run-time swap of the audio task's block pointer `11b008cc`) | `dsp_block`, `dsp_block_hooks`, `output_slack`, `output_slack_hooks` |
| `load_governor` (fixed bytes, no code) | limits `8d51c430`, `8d51c48c`, `8d51c492`, `8d51c49a`, `8d51e4f0`, `8d51e4fe` | none |
| `fast_helpers` | none: it chooses the source of two units every build links | on, `divide` from `divide_fast.s` and `memory` from `MemoryFast.cpp`; off, the plain `divide.s` and `memory.cpp` |
| `pitch_constants` (fixed bytes, no code) | limits `8d5c0a1e`, `8d5c0a2c` (12 bytes each) | none |
| `hot_code` (with the collection's plan) | none in the profile: on, a step after the build copies the stock code regions of the collection's plan into L1 code memory, moves stock Drumline's synthesis out of it, and links each machine's audio code first ([below](#hot_code)) | none |
| `l2_loader` | limits at the eight sites that name stock's debug-log ring (`8c0ba0e8`, `8c0ba1b8`, `8c0ba90c`, `8c0ba992`, `8c0ba9a6`, `8c0cdc1a`, `8c0cdc40`, `8d5aed16`; 8 bytes each, the immediate only); hooks `sdk_l2_change_hook` at `8d50e740`, `sdk_l2_note_hook` at `8d57c9ea`; `sdk_l2_tick_hook` at the background service's site `8c0ba4f4`, shared with the audio transport (service `audio_tick`) | `l2_loader`, `l2_loader_hooks`, and the generated records unit |
| `l2_wide` (with `l2_loader`) | four 8-byte entries of stock's page tables (`840af328`, `840af330`, `840af3a8`, `840af3b0`): the boot ROM as one 1 MB page, L2 `08040000`..`08080000` as a 256 KB page ([below](#l2_wide)) | none: the `l2_loader` unit compiled with its second range |
| `l2_data` (with `l2_loader` and `l2_wide`) | six 8-byte entries of the data page table (`840af338`..`840af360`): DDR's four 64 MB pages as one 256 MB page, L2 `08080000` and `080C0000` as two cached 256 KB data pages ([below](#l2_data)) | none: the `l2_loader` unit compiled with its data placement and the build's table of buffered effects; each buffered effect's `init` asks it for its buffer |
| `fast_memory` (data moves) | 193 `move` edits (blocks `mix_buses`, `engine_state`), two loader zero-fill records | none |

## Budgets

A block is 64 frames, 580,352 cycles at the OP-XY's clock (1.45 ms). No figure here was
measured on a device. Each cycle figure comes from the BF707 Functional-Sim (no cache, no
DDR model) run by a test in this repository, with the command that prints it; an
instruction count is read from the built code (the loop and its count are named, so a
disassembly of the build shows it); a figure from a run outside this repository says
so; anything else is said not to be measured here. Code
and data are the bytes the capability adds to the linked module, measured on a build of Open-XY's own catalog
machines (fm2op, macroosc, karplus, timestretch, ringmod, pingpong, chords) with
only that capability on, against the same build with none; RAM is the zeroed memory
(`.bss`) and initialised data (`.data`, already among the module bytes) it adds.

| Capability | Runs in the audio callback | Cycles of a 580,352-cycle block | Module bytes |
| --- | --- | --- | --- |
| `idle` | per send per block: `sdk_send_fx` (a scan of 384 words while the send is quiet, then the effect's call is skipped once idle); per sounding voice per block: `sdk_idle_render` (stock's chooser plus a check) | a quiet send: its scans, one hardware loop of two instructions a word over 384 words (about 770 instructions; counted from the built code, not timed); a sounding send: a scan of its 128-word bus before the effect's call, one hardware loop of two instructions a word (about 260 instructions), and about 90 more of checks (counted from the built code, not timed); with `release_floor`, the drum sampler's tables scan up to 1,024 samples a block in all (not counted); without `release_floor`, an SDK voice whose engine defines `settled()` still takes its block's peak and asks `settled()` every block, though nothing is cut (no catalog engine defines `settled()`, so nothing for the catalog; not counted). Saves an idle send's whole effect call and a cut voice's remaining blocks; not measured in this repository | 3,476; RAM 36,704 zeroed and 8 initialised (33,472 of sample tables, 504 of send state) |
| `block_trims` | per sounding track per block: `sdk_track_mix`; per LFO pass: `sdk_lfo_pass`; per block: `sdk_tape_play`, `sdk_tape_tail` | Functional-Sim, from this repository's tests ([block_trims](#block_trims)): a silent sounding track's mixes 402 against stock's 1,704; an LFO pass check 45 against 58 (up to 72 calls a block); an idle tape about 2,610 a block | 1,268; RAM 4 zeroed |
| `output_slack` | per block: `sdk_dsp_block_audio`; until armed, a quiet check of the newest block (256 words, more with USB multichannel); once armed, each period a copy of one block (1,024 words) out of a 4 KB queue | the copy about 2,050 instructions a period (counted from the built code: a hardware loop of two instructions a word over 1,024 words; not timed) | 436; RAM 4,144 zeroed (the 4 KB queue) |
| `load_governor` | stock's governor, as before, on its edited bytes | 0 (it changes when voices are cut, not the work) | 0 |
| `fast_helpers` | whenever machine code calls `memset`, `memcpy` or an integer divide | less per call; never measured as a share of a block | 248 |
| `l2_loader` | nothing: the audio callback only reads the vtable words the loader stores; a loaded machine's calls then run from on-chip L2 | not measured: the simulator has no cache, so only a device run can show the gain | about 11 KB (code and its records: 2,268 of records for five blobs; re-measured at the next full check); RAM 2,816 zeroed; and the 64 KiB the log ring takes at the top of the reservation, which no module may use |
| `l2_wide` | nothing: the loader's second range | not measured | a 4-byte larger loader state, its check and 8 more bytes of records; 256 KB of L2 above stock's, which stock does not use |
| `fast_memory` | nothing of its own: stock's audio loop reads and writes its buses and engine state in L1 instead of through the data cache | none measured: the Functional-Sim has no cache, so it cannot show the saving; on a device it is not measured either ([fast_memory](#fast_memory)) | 0; RAM none in the module, 8,868 bytes of L1 data bank B |
| `pitch_constants` | per synth voice start: stock's note pitch, with two conversions fewer | Functional-Sim, this repository's test ([pitch_constants](#pitch_constants)): stock's note pitch 834 against 233 a call; in whole-image runs outside this repository, 600 less every voice start, on every synth run (four SDK synths and stock's), so 14,400 (2.5 % of a block) in a block that starts 24 voices | 0 |
| `hot_code` | the plan's stock regions, from L1 code memory instead of through the code cache; stock Drumline's synthesis from DDR | the Functional-Sim has no cache, so it cannot show the gain: a few cycles more a block there (the entry jumps and bridges). On a device: not measured ([hot_code](#hot_code)) | 0; 12,304 bytes of the reservation's free tail for Drumline's code |

## Off means off

A build that selects none of them links the same module, byte for byte, as the same
checkout with the CPU capabilities taken out of it. `tests/test_off_path_code.py`
builds every fixture collection, with profiling off and on, from this checkout and from a
copy of it without the capabilities (`tests/off_path_code.py` `without_capabilities`: their
registry entries, profile services and edits, units, template placeholders and the two
places `tooling/native/` names them), and compares the two modules function by
function. `tests/test_off_unless_asked.py` compares the stock edits and units the same way
without the toolchain. Nothing is stored, so a change elsewhere in the SDK cannot fail them;
a change to a capability that the copy no longer matches fails, naming the step. By hand:
`python tests/off_path_code.py` (needs the pinned Blackfin tools). Each capability's own tests
below show its sites stock and its units absent with it off.

## idle

**Deprecated: not in the shipped `cpu` extension.** Its code stays in the SDK and in
the registry, and `sdk.py build` still takes it from a settings extension of your own
that names it (with `release_floor` for the idle cut); the builder refuses it. What
follows describes it as built that way.

What it changes in stock:
- [Idle sends](abi-1.2.1.md#send-idling): both send effects' calls
  (`8d5116a0`, `8d511908`) go to `sdk_send_fx`, which skips a send whose input,
  output and bus stayed below its floor for its effect's hold (its tail, as the
  effect declares it or as its memory can hold it, plus 64 blocks; for an effect
  that declares no tail, never under 2,112 blocks, 3.07 s) with nothing it reads
  changing.
- [Idle cut](abi-1.2.1.md#idle-cut): the track voice loop's renderer call
  (`8d51c7a6`) goes to `sdk_idle_render`, which kills (stock's one-block fade) a
  voice that can no longer get louder and has fallen below the project's idle
  threshold relative to its own peak. The SDK voice adapters' own idle cut
  (engines with `settled`, kits' choke fade) reads the same threshold through
  `sdk_idle_floor`; the adapters are generated with it only in builds with idle.

Off: the three calls are stock's, `idle_cut` and `send_fx` are not linked, and the
effect and voice adapters are generated without their idle pieces, so nothing
records for the send hook and no voice is ever judged idle.

**The idle cut needs `release_floor`.** Its threshold is the `release_floor` setting's
(`IdleCut.cpp` asks stock's envelope routine once where a release ends; stock alone
gives no threshold). With `idle` on and `release_floor` off, the threshold is 0 and no
voice is ever cut: `sdk_idle_render`
calls stock's chooser and returns, the SDK adapters' cut never fires, and only the idle
sends act. The 33,472 bytes of sample tables are still reserved: `release_floor` is an
image setting that `sdk.py settings apply` can write into the image later, and the cut
reads its threshold from the image at run time, so it is linked whenever `idle` is.

What it saves: an idle send's whole effect call; with `release_floor` set, a voice's
remaining blocks after it falls below the threshold (stock keeps rendering a sampler
voice to the end of its sample, and a released SDK voice until its envelope reaches
-66 dB).

What it costs: about 33 KB of RAM for the idle cut's sample tables (16 samples at
once, two 512-entry tables of 16-bit maxima each), and the send hook's state
(about 500 bytes).

What it risks: a send effect with an internal state that changes while its input
is silent (an LFO, a self-oscillating feedback path) idles anyway once its input,
output and result stay within the floor (|x| < 64 raw, about -150 dBFS of Q31) for
its hold, unless it declares an unbounded tail. The reverse: an effect whose output
or result rests at 64 raw or more with no input (a DC offset, a limit cycle in a
truncating feedback path) never idles, and costs its whole call every block while it
is loaded. The floor is chosen, not derived from what the bus can carry: it is well under
the send levels the author read on one OP-XY, and above the small residue a stock effect
was seen to leave at rest in a simulator outside this repository (both the author's
observations, which this repository cannot reproduce). A voice cut early sounds shorter than stock
(that is the setting).

Catalog effects: none of the fifteen (fourteen published, one draft) declares a tail
(`tailFrames` is new). Each was run
on the host from the catalog's pinned commit by `python tools/idle_send_study.py
<effect folder>...` (its own `process`, compiled for the host, not the Blackfin build;
the script prints the table these figures come from) with its defaults, all controls at 0, at 0.5 and at 1, and each
control at 1 alone; a 2 s noise burst at 2^18 or 2^28 raw then silence, or silence
throughout; transport stopped and playing: 1,008 runs. In 1,004 the send either idles and its
output, had stock kept calling it, stays below the floor to the end of the run (at least
three holds later), or never idles. In four it rises again after idling, to 67 raw
(Chroma, Time at 1) and 88 raw (Diffusion, defaults), about -150 dBFS: what `idle`
cuts there is residue, not sound. Not idling within the run (the output stays at 64 raw or
more after the input stops, so the send keeps its full cost and nothing changes) was seen in
some setting of every effect but Ring Mod (in half the runs or more for Lustre, Vibe,
Halo, Earthshine, Rebound and Oread), and for Gen Tape with its noise up even with no input at all. Not covered: other control values, control movements
(which wake a send at once), the Blackfin build's own arithmetic, and community effects
outside the catalog.

Not judged: voices of SDK sample engines (`sample_voice.cpp.in`). They have their own method
table, so `sdk_idle_render` passes them by and they end as stock's sampler voices do.

Tests: `test_send_fx.py`, `test_idle_cut.py`, `test_voices.py`,
`test_drum_voices.py` (host); this file's tests show the sites stock and the unit
absent with the capability off.

## block_trims

What it changes in stock: per-block work replaced by exact equivalents that skip
what cannot change the result.
- [Track mixing](abi-1.2.1.md#track-mixing) (`8d511014`): a sounding track's five
  bus mixes skip a zero gain or an all-zero track buffer, except the FX and master
  mixes of a track with a key that sends its own amount, which stay stock's; without profiling,
  `8d510f04` also skips the monitor tap's stage timer.
- [LFO pass check](abi-1.2.1.md#lfo-pass-check) (`11a044e6`) without its two DDR
  helper calls.
- [Idle tape](abi-1.2.1.md#idle-tape): tape playback (`8d503878`) and tape track
  mixing (`8d50fac4`) skipped while the tape is silent.

Off: every site keeps stock's bytes and `track_hooks` and `floor_hooks` are not linked.

What it saves (BF707 Functional-Sim, from this repository's tests; no cache, no DDR
model, not a device measurement): a sounding track's mixes 1,704 cycles (stock)
against 402 on a silent buffer; an LFO pass check 58 against 45 (up to 72 calls a block,
so about 940 cycles, 0.16 % of a block, in the simulator; what the check avoids is two
calls into DDR code, whose cache misses the simulator does not model, so the device figure
is unknown and may be larger or no better); a block with the tape idle about 2,610 cycles. To print them (needs CCES's simulator and a stock OS image,
neither in this repository): `python tests/sim_cycles.py`, with `OPXY_TEST_STOCK_OS` and
`OPXY_TEST_CCES` set as for the tests.

What it risks: each hook re-implements a stock loop; a mistake changes audio.

Tests: each hook against stock's own relocated bytes on the Functional-Sim
(`test_track_hooks.py`, `test_floor_hooks.py`; they need a stock OS image, which is
not in this repository, and the simulator, so CI skips them); host tests pin each hook's
stock addresses and its scan's length against the stock bytes it replaces
(`test_cpu_capabilities.py`, `test_track_hooks.py`). Never measured in a whole loop
with voices sounding on a device.

## output_slack

What it changes in stock: the DSP callback's call at `8c0c6ffe` goes to
`sdk_dsp_block_audio`, the per-block hook, which after about 4 s installs a wrapper
through the audio task's block-function pointer (`11b008cc`, a run-time write, not a
profile edit; `OutputSlack.hpp`). The wrapper runs stock unchanged until a block whose
main and USB-record planes (and, in USB multichannel mode, the USB monitor taps) are
quiet, below 2^17 in magnitude; arming waits for that block, however long. Then the
DMA plays that block once more (the one inserted block) and from then on each period
the wrapper delivers the previous block to the transmit half and has stock render the
new block into a 4 KB queue: every output is one block (64 samples, 1.45 ms) later, and
a block that finishes up to about two periods late, or two of 1.3 in a row, no longer
tears the output.

Off: `8c0c6ffe` keeps stock's call, none of its four units is linked, and the
pointer is never written.

What it saves: no CPU; it hides single late blocks.

What it costs: the copy, about 2,050 instructions a period (counted from the built code,
not timed), and while it waits to arm, the quiet check of each block.

What it risks: 1.45 ms more output latency on every output, the USB planes included;
real DMA timing and the copy's cost are not modelled by the simulator, and the queue
sits in cached memory, so stock now renders into cacheable memory that the copy reads
back each block (its cache cost, and whether anything but the core reads the queue,
were never checked). The copy writes the transmit halves with core stores just before
the DMA reads them; stock's own block function writes the same halves the same way, but
their cache attributes were not read from stock's memory protection setup: if they were
write-back cached, the DMA could read a stale half. Nothing disarms it once armed: stock rewrites
the task's pointer only in its audio init, which runs only during boot, and in its
fault handler, which silences the audio as before. That is a reading of the call
sites, not a measurement: if the audio init ever re-ran, the slack would be silently
off and the audio stock again. It hides one late block, not a run of them: sustained
overload still clicks.

A block later than the slack: if a block ends after the second boundary, the DMA
plays the last delivered half again (a clean repeat). If the task's semaphore then
runs the missed iteration at once, that iteration copies into the half the DMA is
playing (a tear), and the block delivered before it is not played. Stock tears in
the same case, one block sooner.

Tests: host test `test_output_slack.py` (quiet check, half index, arming and its
about-4 s wait, delivery); a host test pins the hook's call to the stock address the
replaced instruction called (`test_cpu_capabilities.py`). That its output equals the
build without it one block later, and that it hides late blocks on a device, are not
measured in this repository.

## load_governor

A plain switch: six fixed-byte edits and no code, each marked `"build": true` in
the firmware profile. Off, all six sites hold stock's bytes. On, stock's governor
acts on a short mean of the block load instead of its held peaks, cuts voices only
near continuous saturation and gives them back sooner.

What stock does (OS 1.2.1, read from the code): every audio block ends in
`8d50ec6c`, which makes a load byte from the block's own cycle count: cycles x 256 /
550,000, at most 255, so 255 from 547,852 cycles (94.4 % of the 580,352-cycle period;
100 % of the byte's scale would be 550,000 cycles, 94.8 %). It then calls the
voice manager's governor `8d51e4c4`. With L = the byte x 256 (of 65,536):
- the smoothed load (`pool+0xe0`) rises a quarter of the gap in any block whose L is
  higher, then holds for 256 blocks (0.37 s), then falls 8 a block (`8d51c480`);
- a block whose own L reaches 89.8 % kills one released voice at or below -26 dB that
  is at least 8 blocks old, two from 93 % (`8d51e3fc`, stock's one-block fade);
- a smoothed load of 94.5 % or more drops the voice budget to max(12, active - 2) and
  kills every voice over it (`8d51cf3c`); under 84.8 % the budget comes back one voice
  every 32 blocks, up to 24 + 3;
- at 84.8 % or more the track voice loop starts one stolen note per track per block
  (`8d51c708`: the others wait two blocks).
While USB audio is configured every threshold is lower by 0x26c + 0xa3 per routed USB
stream (`0803ba84`). A few heavy blocks (a chord's note starts) can lift the smoothed
load past 94.5 %, and the 256-block hold keeps it there: the budget stays down through
the hold and the fixed fall after it, and every new note steals.

What it changes, on:
- The load figure becomes a short mean of the block load. `8d51c480` is rewritten
  inside its own bytes: every block the figure moves 1/8 of the way to the block's
  load, whether the block is above or below it (`8d51c492`: `LSHIFT R1 >>= 2` becomes
  `ASHIFT R1 >>>= 3` on the signed gap), with no hold and no fixed fall (`8d51c48c`:
  the rise test and its branch to the hold, decay and floor paths become
  `R2 = R1 >> 1`; those paths stay in the image, unreachable; the hold word
  `pool+0xe4` is no longer read or written). Time constant 8 blocks (about 12 ms).
  The pool is the voice manager, a member of the audio engine object: stock passes the
  engine at `0x84c696fc` to its audio loop (`11a02b32`..`11a02b3a`, a call of
  `8d510760`), whose load step (`8d50ec6c`, called at `8d51231c`) passes the engine plus
  `0x13c` to the governor (`8d50ed1c`..`8d50ed26`); so `pool+0xe0` is `0x84c69918` and
  `pool+0xe4` is `0x84c6991c`. The stock voice routine at `8d51b274` also reads `+0xe0` and
  `+0xe4` of a record (`8d51b330`, `8d51b31c`), but of another object: the per-track
  table at `0x84eab39c`, 0xe8 bytes a track (`8d51b2a2`..`8d51b2ae` through
  `8d518d94`, base + track × 0xe8), 2.3 MB from the pool. It does not read the
  governor's words.
- The routine returns `0x6680 + L / 2` (`8d51c49a`, where it used to reload the hold
  with 256), and the single-block test compares 89.8 % with that return instead of
  the block's own load (`8d51e4f0`: R4 = R0 before the test; this edit marks the
  capability on). So the single-block kill fires only on a block at the load byte's
  ceiling (547,852 cycles or more, 94.4 % of the period): one released voice at or
  below -26 dB, never two (the 93 % test needs `0xee00`, above the routine's largest
  return) unless USB audio's overhead term reaches 0x800: 9 or more routed USB
  entries, and then only on a saturated block.
- The budget cut's line moves from 94.5 % to 99.0 % of the load byte's scale
  (`8d51c430`: `R1 = 0xf200 (Z)` becomes `R1 = 0xfd70 (Z)` in `8d51c420`, whose only
  caller is that test). The byte saturates at 255 (any block of 547,852 cycles or
  more: the figure can never read more than 0xff00, 99.6 %), and the mean settles at
  least 0xfef9 under saturation on every block, so the line is reached: after 27
  saturated blocks from 80 %, and by a constant byte of 254 (99.2 %), never by 253.
- The recovery (one voice per 32 blocks) starts under 93.0 % instead of 84.8 %: its
  threshold routine (`8d51c468`) is shared with the pacing of stolen notes
  (`8d51c778`), so its constant stays and the pacing stays at 84.8 %; instead the
  recovery's own call (`8d51e4fe`) goes to `8d51c438`, which returns 0xee00 (93.0 %)
  less the same USB overhead term. Between 93 % and 99 % neither the cut nor the
  recovery moves the budget: after a cut, a steady 92 % gets every voice back, a
  steady 95 % keeps the budget down.
Everything else is stock's and reads the new figure: the kill routine, the floor of
12, the 84.8 % pacing of stolen notes, the single-block and two-tail thresholds and
the load byte's scale.

Every percentage above is of the governor's scale, on which 100 % is 550,000 cycles,
94.8 % of the real 580,352-cycle block. In both units (scale / real block):

| line | stock | on |
| --- | --- | --- |
| budget cut | 94.5 % / 89.6 % | 99.0 % / 93.8 % |
| recovery | 84.8 % / 80.3 % | 93.0 % / 88.1 % |
| pacing of stolen notes | 84.8 % / 80.3 % | unchanged |
| one quiet tail killed | the block's own load from 89.8 % / 85.1 % | only at the byte's ceiling, 99.6 % / 94.4 % |
| two tails | from 93.0 % / 88.1 % | never (without USB audio) |
| the byte's ceiling | 99.6 % / 94.4 % | unchanged |

So on, a steady load of about 94 % of a real block is cut (stock: 89.6 %), and the
governor is blind to anything above 94.4 % of a block: a block at 95 % and one at
200 % read the same.

Off: the six sites hold stock's bytes.

What it saves: no CPU. It changes when stock takes voices away under load.

What it risks, bluntly: **it never sheds overload that comes in bursts.** It cuts
only near-continuous saturation. It does NOT cut: a constant load up to 98.8 % of the
byte's scale; saturated blocks alternating with 95 % blocks (the figure reads about
97 %, while the saturated blocks may each be far over the period: the byte cannot
show by how much); three saturated blocks in four with the fourth at 90 %; a
saturated block every 2nd, 4th or 8th block on a lighter base; any pattern of very
late blocks between light ones (say every 2nd block at twice the period, the others
at 40 %: the mean stays near 70 %). Each of those can be a real overload that runs
late block after block. Until the load drops, such a project lags or clicks; the
output slack hides one late block, not a run of them, and long runs of late blocks
may also starve the screen board's link (the author saw an assertion in the SPI
bridge's code on one OP-XY when the audio board stopped reading, which this repository
cannot reproduce).
Stock's held peaks cut such patterns.
- The pacing of stolen notes (`8d51c708`: while the figure is over 84.8 % each track
  starts one waiting stolen note per block and the others wait two blocks) follows
  the mean: it is on only while the short mean is over 84.8 %, where stock keeps it
  on for seconds after any peak. So stolen notes are staggered less often than in
  stock (in a host model over the same load sequences, never in a block where
  stock's would not be, without USB audio and with up to 102 routed USB entries; at
  103, 114 and 125 entries a constant load reached from above can keep it on where
  stock's is off; whether that many entries can be routed is not known).
- The single-block kill now needs a saturated block (stock: 89.8 %), so quiet
  released tails (at or below -26 dB) are trimmed less early. With USB audio this
  holds up to 36 routed entries: from 37 the one-tail kill fires on blocks where
  stock's does not, from 49 also the two-tail kill (released voices at or below
  -26 dB only); whether the routing table can hold 37 or more entries is not known.
- The time constant was chosen by the author on synthetic loads in a simulator outside
  this repository, not on a real project's load; what it then does is what the host
  tests check.
- The edits are fixed bytes at stock sites. The SDK writes them only when it builds
  the firmware (`sdk.py build` or the builder), but any tool that writes bytes into an
  image could write them.

Tests: host only. `test_load_governor.py`: the edits and their encodings, the
smoother's bytes run instruction by instruction off and on against models of stock's
and the mean's arithmetic and return value, the cut and recovery lines decoded from
the image's bytes, what it cuts and what it does not (saturation on every block from
80 % cuts on the 27th block), that it has no setting and its refusals outside `sdk.py
build`. Nothing runs stock's governor routine itself on the edited bytes in this
repository.

## fast_helpers

What it changes: no stock byte. Every native build links two SDK units that
compiled machine code calls: `memory` (`memset`, `memcpy`: struct initialization
and copies) and `divide` (`___udivsi3`, `___umodsi3`, `___divsi3`, `___modsi3`:
GCC's names for integer division and modulo). With it on a build
compiles them from `sdk/platform/blackfin/MemoryFast.cpp` (hand-written: whole
words when source and destination agree mod 4, half-words when they agree mod 2,
the byte loop under 16 bytes or when the ranges overlap) and `divide_fast.s`
(a divisor below 32768 uses the chip's divide steps, DIVS then 16 DIVQ: once when
the quotient fits 16 bits, twice when it does not; larger divisors keep the plain
shift/subtract loop). The objects keep their names and their place in the link
order. `divide_fast.s` differs from `divide.s` only in `___udivsi3`; its three
wrappers are `divide.s`'s text, and a test fails if they ever differ.

Off (every build without the capability): the plain `divide.s` and `memory.cpp`, byte for byte, as in a
build that selects no capability. Host and browser-preview builds always compile
`memory.cpp`'s C and never link either fast file.

What it costs: 248 bytes of every image that turns it on (fill and copy 216 bytes
against 140, divide 336 against 164).

What it saves: time per call (word copies instead of byte loops; 17 divide steps
instead of up to 32 shift/subtract steps for a small divisor). Never measured as
a share of an audio block.

What it risks, bluntly: every native machine calls these routines, so a fault in
them is a fault in every machine, at any time. Their results are C's according to
an instruction model (`tests/blackfin_model.py`, `tests/test_runtime_helpers.py`)
written from the instruction-set reference, not according to silicon: a model and
a routine that read DIVS/DIVQ the same wrong way would both pass. No build from this
repository with them has run on a device. The BF70x silicon anomaly list was not
checked for DIVS/DIVQ or for the hardware loops these use. The two-pass divide (a
divisor below 32768 with a quotient wider than 16 bits, such as 0x7fffffff / 10) is
checked only in the model. `memset` and `memcpy` count in LC0 where the plain compiled
C uses LC1, so hand assembly that calls them inside an LC0 hardware loop must save it:
no SDK assembly does, and no catalog machine's hand assembly calls anything (the
catalog's pinned commits when this was written; a machine added later is not
checked). `sdk.py settings show` cannot tell whether an image has them; the build's
compile report can. A builder build has them exactly when an extension it selects declares
`fast_helpers`.

Tests: host only. The instruction model runs both fast files' own text:
quotients, remainders and the signed wrappers against C over edge and random
operands, `memset` and `memcpy` against byte loops at every alignment and overlap
in a window, and a register check that refuses a helper which changes a
callee-saved register. A link test shows a build without it links the plain objects and
one with it the fast ones, with the sizes above.

## fast_memory

What it changes in stock ([Data moves](abi-1.2.1.md#data-moves)): two blocks of stock audio
data move from cached DDR into L1 data bank B, which stock leaves unused above its own tables:
the mix, send and master buses (`mix_buses`, 4,508 bytes) and the engine, tape and track state
(`engine_state`, 4,360 bytes), 8,868 bytes in all. 193 audited stock instructions change only
their address immediate (`tooling/data_moves.py`); the loader gains one zero-fill record per
block after the module, so the new ranges are zero before any code runs, as stock's BSS fill
left the old ones.

SDK code names an address in either block through link-time data symbols
(`sdk/platform/opxy-1.2.1/runtime/Stock.hpp`; the firmware profile's `data_symbols`): every
link defines them, at stock's address, or at the moved one in a link with `fast_memory`. So
the same objects serve both, and the builder places them per selection as `sdk.py build`
does. Only the deprecated `idle` send hook keeps stock's addresses (their stock symbols), so a build refuses
`idle` together with `fast_memory`.

Off: every one of the 193 sites keeps stock's bytes, no fill record is added, the data
symbols hold stock's addresses, and the capability links no code of its own. Proven in two
parts: `tests/off_path_code.py` builds every test collection selecting no CPU capability and
the same checkout with the capabilities taken out, and requires the same bytes; and
`tests/test_cpu_capabilities.py` (`Switches`, `DataLayout`) shows that leaving `fast_memory`
out of a selection applies none of its edits or fills and defines the data symbols at stock's
addresses, as a build without the extension does.

The data symbols are how the SDK reads this stock data in every build, with or without the
capability. Introducing them changed code against the SDK before them, once and for all
builds, in two places. The benchmark passes the engine through `stock_audio_engine`, which
changes its register choice and order slightly; it is a diagnostic only the benchmark command
runs. And a sample engine's render, which inlines `audio_bpm_x10` and now reads the tempo
through `stock_audio_tempo`. Knowing that the symbol is not the voice's stack, the compiler
zeroes the voice's parameter block from one word higher (60 bytes, not 64). The audio is
bit-identical: the skipped word is the tempo the block holds, and on every path both versions
store it before anything reads it (the computed BPM in range, 0 out of range), so every
register and memory word is equal from that store on. Shown by reading the linked code, not
by running it. Every other object links to the same bytes as before.

The space: L1 data bank B from `119059a8` to `11908000` (9,816 bytes) is free in stock OS
1.2.1: no loader record writes it and no stock instruction or data word forms an address in
it (`tests/test_data_moves.py` scans the whole image). The two blocks take 8,868 of it; 948
bytes stay free: 508 below `mix_buses`, 92 between the blocks and 348 above. That is a static reading of the image: an address
stock computes at run time could still reach it, and nothing in this repository has watched
that range on a device.

What it saves: the audio loop's bus and state accesses no longer miss the 16 KB data cache,
and the lines they held are free for other data. **Not measured**: the Functional-Sim has no
cache, so the saving is device-only, and no device benchmark from this repository has run
with it.

What it costs: no cycles and no module bytes of its own; 8,868 bytes of bank B, which nothing else in the SDK uses. A project whose audio data already stays in
the cache gains nothing and pays only that memory.

What it risks, bluntly: any reference to a moved address the audit missed reads or writes
the old, unused range (the scan found none in stock; SDK source is checked for literal
addresses and stock symbols in the blocks, a heuristic for the forms its docstring lists); a later stock patch
site inside a moved instruction conflicts (the profile check refuses overlaps); and the
static proof of free memory above. A mistake shows only on a device: a wrong mix or a halt.

Tests: `test_data_moves.py`: each edit against its audited form and block, the blocks' layout
and place, the data symbols with and without the capability, altered edits, records and
symbols refused, and, with a stock OS image, every constant into the blocks being an audited
site and nothing addressing the free range. `test_cpu_capabilities.py`: the fills follow the
service, the link's data symbols follow the selection, idle is refused beside it.
`test_browser_kit.mjs`: the builder places the symbols, adds the fills and recovers the
selection from such an image.

With `hot_code`: the two work together. The step takes a move inside a region as fixed bytes of
the build (the clone keeps the moved address), adds its record beside the moves' fills, and
leaves every move as it is; `hot_code` off beside it leaves `fast_memory`'s image byte for byte.
`tests/test_hot_code.py` builds each alone and both; its plan has a region
holding six move sites, and `tests/test_browser_kit_export_hot_code_recovery.py` builds that in the builder as
`sdk.py build` does.

With `l2_loader`: no shared stock site and no shared memory (the moves' blocks go to L1 data bank B; the loader's
ring to the module reservation's top, its arena to on-chip L2). The loader reads stock's voice wrappers, which are
in `engine_state`, through the data symbol `stock_voice_wrappers`, so with both it reads them where the move puts
them. `tests/test_hot_code.py` builds each alone and both.

## pitch_constants

What it changes in stock: stock's note-to-pitch routine (`8d5c09d6`), which stock's
note pitch `8d5c0a70` calls (itself called at `8d507596` and `8d51acbe`; a synth voice
start makes one such call, as the whole-image runs below show), loads the float constants
1200.0 and 100.0 and converts each to fixed point by calling `8d5bf5ec` (a floor, two
float-to-integer, an integer-to-float, a subtract, an add of 0.005 and a multiply by 100,
all software floating point). The answers never change. The two load-and-call pairs
(`8d5c0a1e`, `8d5c0a2c`, 12 bytes each) become loads of the words those calls return,
`0x04b00000` and `0x00640000`, and two 16-bit NOPs where each call was. The rest of the
routine is stock's. Two fixed-byte edits, marked `"build"`; no code.

Off: both sites hold stock's bytes. The `cpu` extension turns it on.

The words are stock's own: the simulator test below runs `8d5bf5ec` on both constants
and gets them, twice each, and a host test computes them from the routine's arithmetic
in single precision.

What the replaced calls did besides returning the word: the conversion's work leaves
values in scratch registers (the calling convention's R0-R3, P0-P2, the accumulators
A0 and A1 and the arithmetic flags) that differ with the edits.
Its stores are to its own stack frame. Both are a reading of its code, not checked
instruction by instruction here; that nothing after the routine depends on them is the
calling convention, and the equal results and state below.

What it saves (BF707 Functional-Sim; no cache, no DDR model; not a device measurement):
- the note pitch call: 834 cycles against 233 with the edits (mean of 24,576 calls,
  tracks 0-7, notes 0-127, 24 values of its third argument), 835 against 234 with
  random pitch tables;
- in the whole audio loop of a built image, booted on the Functional-Sim by a harness
  outside this repository (a probe synth and the catalog's fm2op, macroosc and
  karplus, stock's synths on the other tracks): exactly 600 cycles less for every
  voice start, on each of the four and on stock's synths: 4,800 in a block that starts
  8 voices of one machine (a probe synth block of 88,811 becomes 84,011), 14,400 in
  one that starts 24 voices across the four (2.5 % of a block), nothing in a block
  without a voice start. The same runs show the audio buffers, stock's audio data
  regions, the engine block and the first 320 bytes of each of stock's 27 voice slots
  equal, hash for hash, to the build without it in every block (7 scenarios, 482
  blocks, among them a note sweep over every MIDI note on random track words, once
  with the four SDK synths on half the tracks and once with stock's synths alone).
A device's saving may differ: the conversions run from DDR and ROM, whose fetches the
simulator does not model.

What it costs: nothing in the module; 24 bytes of stock code.

What it risks: code in `8d5c09d6` after either site that read a scratch register or
flag the conversion left would see another value (none is known: the compiler's
convention, and equal results on all 24,576 inputs). Stock synths' voice starts change
too, cheaper only.

Tests: `test_pitch_constants.py`: the edits, their stock bytes and offsets, the calls'
target, the words against the routine's arithmetic, that it is off unless an extension
names it and on with `cpu` (host); on the Functional-Sim (needs a stock OS image and
CCES, so CI skips it), `8d5bf5ec`'s own answers and stock's note pitch on 24,576
inputs with booted and with random tables, stock against the edits, equal on every
input. The whole-image runs above are not in this repository. To print the call's
figures: `python tests/sim_cycles.py`.

## hot_code

**Experimental, device-only, never measured on a device.** A step of `sdk.py build` after the link
(`tooling/hot_code.py`), run when a selected extension declares `hot_code`. It has no setting. If the plan or the
SDK's edits do not fit the firmware the build stops with an error; what the collection's machines hold never stops
it: a region something could reach other than through its entry is left out of the build, and a module the Drumline
move cannot be proved safe with leaves the whole step out (below). The `cpu` extension always runs with the
SDK's shipped plan for the firmware (`profiles/<firmware>-hot-code.json`): a `{"hot_code": "<plan.json>"}` the
collection names is ignored (with a warning when it differs from the shipped one; a fetched catalog names the
shipped one). Another extension declaring `hot_code` runs with the collection's plan, else the shipped one (said on
an `INFO:` line). No plan for the firmware, a plan for another firmware, or a region whose stock bytes differ from
the plan's hash stops the build; the builder likewise refuses a kit without the plan its extension needs. A plan
with no extension selecting `hot_code` is unused, and the collection builds as without it.
The SDK ships the plan for OS 1.2.1, `profiles/opxy-1.2.1-hot-code.json` (stock regions only: addresses and the
SHA-256 of their stock bytes), and `sdk.py catalog fetch` names it in `local/catalog/collection.json`, so a
build or kit of the fetched catalog, the release's site kit included, offers `hot_code`.

A collection that names a plan and selects `hot_code` **offers** it: every SDK unit compiles with
`OPXY_HOT_CODE`, every machine C++ unit with `-ffunction-sections` and the SDK's audio snapshot transport one
section per function, so one set of objects serves the builds with and without the step (a browser kit links
both: with the extension and without it). Only the relink that places audio code and the step run with it; a
collection without a plan compiles exactly as without it. A browser kit of an offering collection carries those
objects, and the builder runs the same placement and step (`builder/hot_code.mjs`) whenever a selected extension
declares `hot_code`, so its OS file is `sdk.py build`'s byte for byte ([builder](builder.md#capabilities)).

What it changes in stock: stock fills all 48 KB of L1 code memory (`l1_code` in the profile). The step
- moves stock Drumline's synthesis (12,288 bytes of L1 code, the profile's `hot_code` facts: `slot`) to a new
  loader record in the module reservation's free tail, unchanged but for its three near calls (bridged back into
  L1) and with its method slot and jump table pointed at the copy;
- copies each region of the plan into the freed slot: stock code that runs every block, or for every voice,
  whatever the project. The DDR original stays as it is but for an 8-byte jump to the copy at its entry, so every
  caller, hook return and table works unchanged. In a copy, a PC-relative call or jump that leaves the region goes
  through an 8-byte absolute bridge (or straight to another copy);
- links each machine's audio code first: the module is linked again with the code sections its audio slots reach
  by direct calls (each machine's render, an effect's process, a player's audio calls, and the sections their
  pcrel24 call and jump relocations name, SDK and arithmetic helpers included) ahead of all other code, in link
  order, contiguous, so it shares the code cache with as little else as the link allows. Nothing names a machine or
  a function: the order comes from the objects' own relocations, which a kit carries, so the
  builder computes the same order. Calls through pointers and calls to stock are not followed;
- puts the moved group at the top of the free tail, below any range another active capability keeps there at run
  time (`native.TAIL_CLAIMS`, which a kit carries as `tailClaims`), and above the module.

The plan (format `opxy-hot-code/1`): the firmware (`opxy-1.2.1`), then each region's `entry`, `end`, optional
`subs` (more entries inside it) and the sha256 of **stock's** bytes there, so one plan serves every build of a
firmware version; optional `direct_calls`, stock L1 functions whose absolute calls to a copied entry are pointed at
the copy. Which regions are worth copying is found by tracing stock's audio on a simulator and ranking code by the
cache lines it saves per byte. No plan is in this repository.

Checks (`tooling/hot_code.py`, `tooling/l1_decode.py`). Nothing a check refuses is ever patched; what a refusal does
to the build is said with each:
- the plan's regions hold stock's bytes, but for the build's own edits: a hook (one branch or call of the region,
  to its SDK function), or fixed bytes that are whole instructions (`load_governor`'s edits in the governor
  routines, `fast_memory`'s address immediates), never in an entry's 8 bytes. Else the build stops;
- every instruction reachable in a region decodes, none is PC-dependent (PC-relative indirect jumps, loop-register
  writes, return-address reads, returns from interrupts, exceptions, unknown encodings), no conditional branch or
  hardware loop leaves it, it names no address of its own code, and no branch of the region reaches the 7 bytes
  after an entry. Else the build stops;
- nothing anywhere else in the loaded image can reach the 7 bytes after an entry: no data word, 64-bit immediate,
  half-immediate pair, PC-relative transfer or short branch names them, and no loop set up outside a region names
  its code; a short-branch pattern is accepted only where decoding from a function the plan vouches for shows it is
  an operand. Such a hit depends on the collection (a pattern in a machine's data, or a PC-relative pattern whose
  target moves with the link's layout), so it leaves **that region** out of the build: no entry jump and no copy,
  its DDR original as the linked image holds it, so whatever reaches it runs stock's bytes, as without the step. The
  build says so on a `WARNING:` line naming the object, and the record lists it (`report.left_out`);
- nothing outside the moved group names an address inside it but its method slot and jump table, and the module's
  whole loads of its render (the Drumline page extension's call of stock's render, `Drumline.cpp`): each a 64-bit
  immediate load that decoding its module function reaches, pointed at the render's new place. A value that lies
  inside one of the group's instructions, never at a start (stock's decode of the group from its render and jump
  table, following its branches, calls and named addresses), names nothing that can run, in stock or after the
  move: it is a table entry or constant that merely falls in the group's range, as in a machine's packed data, and
  is not a reference. Any other reference **leaves the step out** (below);
- the module never builds an address in stock's L1 code from halves: no halfword pair of the module reservation
  (code, operands, data, stored records and fills) reads as a high-half load of that page, nor as a 16-bit load
  that a shift makes into an address of the slot. In a collection offering it, every SDK unit compiles with
  `OPXY_HOT_CODE` (`-DOPXY_HOT_CODE=1`, and `--defsym` for assembly), under which SDK code loads every stock L1
  address whole (`Stock.hpp` `stock_whole`, `Pn = imm32` in assembly; `tests/test_stock_l1_loads.py`,
  `tests/test_stock_l1_sources.py`), as stock does, so the scan reads each one exactly. A machine that loads one in
  halves (or holds such a pattern) is refused, named by function and object, and leaves the step out;
- a refused Drumline move (the two checks above) comes from what the collection's module holds, so the step is left
  out of that build: a `WARNING:` line gives the reason, the OS is the image before the step byte for byte, and
  the record (`analysis/hot-code.json`) holds the reason (`left_out`) instead of a
  report. The builder does the same (`builder/hot_code.mjs` `hotCodeStep`);
- `verify` then re-reads the output: every changed byte is accounted for, each copy decodes as its original but for
  the reported fix-ups, the slot holds nothing else, and the moved group, its pointers and the module's loads of its
  render are as reported.

The package keeps the image before the step (`analysis/linked-os.ldr`), the plan as the build read it, byte for
byte (`analysis/hot-code-plan.json`), and the pinned plan, report and verification (`analysis/hot-code.json`);
`sdk.py verify` rebuilds from the package's copy of the plan, so the collection's file may move or change after
the build. `sdk.py settings show` does not read it from an image (as `fast_helpers`).

Off (not selected, or selected for a firmware with no plan at all): no step runs, every unit compiles as without it (no
`OPXY_HOT_CODE`: stock L1 addresses are built as before, in halves), the module links with the reviewed script, and
the image is byte for byte the one without the capability, and the one the SDK built before this capability (`tests/test_hot_code.py`
builds them; `tests/test_stock_l1_loads.py` compiles every fixed SDK unit both ways).

What it saves: code-cache misses of the copied stock code, which then runs from L1 code memory, and of the audio
code linked first. **Not measured**: the simulator has no cache, so it shows only the cost, a few cycles a block for
the entry jumps and bridges (in runs outside this repository the build without it was 0.02 % to 0.06 % of a block
faster). The gain, if any, is on the device only.

What it costs: stock Drumline's synthesis runs from DDR through the cache, so a Drumline track is slower; 12,304
bytes of the module reservation (a collection that leaves less free stops: "no room for Drumline"). Each copied
entry costs one absolute jump, each bridge another.

What it risks, bluntly:
- **A boot halt or a crash, on the device only.** The step patches stock code that runs at boot and every block. Its
  checks read the code statically: an address computed at run time, a data word at an offset that is not a multiple
  of 4, a reference through the core-local view of L1 code (0xFFA0xxxx), data words and 64-bit forms in fill
  records, and hand-written assembly beyond the byte patterns are not seen. Any of these reaching an entry window or
  the old Drumline code would jump into the middle of an instruction. No build with it has run on a device from this
  repository.
- **Guarded pages.** Every reference the module makes to stock's L1 code page must be a whole load. A machine or
  extension whose code builds one in halves stops the build; the SDK's own sources are held to it by tests.
- A collection with the Drumline page extension: its render loads stock's Drumline render whole, and the step points
  that load at the render's new place, so it follows the move.
- The 64-bit immediate load has run in module code only in builds outside this repository.

Tests: `tests/test_hot_code.py` (registry, off unless selected with a plan, the plan, placement, pin, the decoder, the entry-window
checks, and with the Blackfin tools and a stock OS a fixture build with a Drumline page and a master processor, off
and on: without it byte-identical to the branch's base tree, off byte-identical to without it, on placing a
one-region plan made from the stock OS, with `load_governor`'s edits inside it and the Drumline page's render loads
pointed at the move, through `sdk.py build`'s own verification and then `sdk.py verify`'s with the collection's plan
gone), `tests/test_hot_code_place.py` (place and verify on a synthetic firmware, the page scan, the render loads, a region
left out and the step left out, in both builders),
`tests/test_stock_l1_loads.py`, `tests/test_stock_l1_sources.py`, `tests/test_hot_functions.py` (the list, the
compile, the stale-name check, the placement in both builders), and `tests/test_browser_kit_export_hot_code.py` (an
offering site's kit with and without the step, profiling on and off, against `sdk.py build`).

### Hot functions

A machine may list the functions of its own C++ units that run while it plays, in `hot-functions.json` in its
folder: `{"schema": 1, "functions": ["<symbol>", ...]}`, each the function's symbol as the compiler writes it (C++
names mangled), without the leading underscore the C ABI adds. The list takes effect only in a collection that offers
`hot_code`: an extension selecting it and the collection naming its plan (a site kit links the same objects with
and without the step). There, where every machine C++ unit compiles one code section per function, each
listed function's section (of the machine's own units: its sources and its generated adapter units; never the SDK's,
never its native routines) is named `.text.hotlist.<symbol>`. Then:

- with `hot_code` on, the audio code placement also takes every listed section, after or between the reached ones
  in link order (their own calls are not followed), so the machine's start, stop and render path sit together at
  the head of the module's code instead of spread through whole units;
- such a collection also compiles the SDK's audio snapshot transport (`telemetry_protocol`, `telemetry_native`,
  linked with any machine declaring `audioTransport`) one section per function, whether or not a machine lists
  anything, so the placement takes only the transport functions a machine's audio reaches rather than the whole
  units;
- the build stops when a listed name is not a function of the machine's own units in its own code section: renamed,
  cloned by the compiler (`name.isra.0`, `name.part.3`, `name.constprop.1`, which the message names), inlined
  everywhere or removed. A stale list never places nothing silently.

The file is the machine's: a kit carries the objects it shaped, so the builder places the same
sections. A collection without a plan compiles, links and places exactly as if no machine had the file, byte for byte
(`tests/test_hot_functions.py`).


## l2_loader

**In the `cpu` extension, on.** It is a switch (`"switch": true` in the
registry): a kit carries its units beside the build without it (`kit.switches`). It has no
setting: its edits, units and records are the build's exactly when a selected extension
declares it; without it the image is byte for byte the one without the capability. The builder offers it with the same image as `sdk.py build`: a kit carries its
two units, every served machine's plan and the verdicts on its table addresses
(`kit.l2`, from the export's own link), and the builder's linker finalizes each selected
machine's blob from them and its own link exactly as `tooling/l2_loader.py` `finalize`
does (`builder/core.mjs` `l2Finalize`, `l2RecordsData`), then links again with the
records last. A verdict's key names the object it was proven on by name and content hash
(`object@sha256|section|offset`), so it never stands for another build of that name: a
heap synth's units for the larger-memory layout (`kit.layoutObjects`) carry verdicts of their own,
from the export's links of that layout. The kit links the loader's units where
`sdk.py build` does: after every SDK unit, before the linked extensions' objects.

The reservation's top: with it on, the moved log ring owns the reservation's top 64 KiB
(`8d4bc354`..`8d4cc364`), and the module must end below it. The ring is the loader's claim
on the free tail (`tooling/native/package.py` `TAIL_CLAIMS`, carried to the builder as `kit.tailClaims`):
anything another capability places there at run time goes around it, in both builders.

What it does: copies the audio code (and small constant tables) of the machines the
current project uses from DDR into a 63 KiB arena of on-chip L2 while the project plays,
and points their vtable words at the copy. Only selected machines take space: the eight
tracks' engines and the two sends' effects. Every synth, drum, sample and effect machine is
served the same way; nothing names a machine.

What it changes in stock:
- Stock's debug-log ring, 64 KiB of on-chip L2 (`08024cf4`..`08034d04`), moves to the top
  of the module reservation (`8d4bc354`). Every instruction that names it loads its start
  whole (`R0 = imm32` or `R1 = imm32`, the 64-bit form) at the eight sites in the table
  above; each edit changes only that immediate. The reservation's zero fill covers the new
  home, so the ring starts zeroed as it did in L2. A module with the capability on must end
  below the ring's home (`tooling/native/objects.py` `check_module`).
- The arena is `08025000`..`08034c00` (64,512 bytes, guards of 780 and 260 bytes against
  the ring's neighbours). Stock's page tables map it cacheable on both the instruction and
  the data side (checked against a stock image: `tooling/l2_loader.py` `check_pages`).
- Stock's engine-change function (`8d50e740`) first calls `sdk_l2_request` with the track
  and the new machine number, then goes on as stock's. The request records the slot's
  selection and posts at most one job to stock's background job queue (`8d4dd728`), which
  runs in stock's lowest-priority task.
- The background service's tick (`8c0ba4f4`) runs stock's work (or the audio transport's
  handler, when that is in the build) and then `sdk_l2_tick`, which compares each slot's
  selection with stock's own engine and effect words and requests a difference it sees on
  two ticks in a row: a change the hook did not see.
- Benchmark-one's note-on call (`8d57c9ea`) goes through
  `sdk_l2_note_hook`, which writes the loader's state for that case into seven timing
  records a synth case leaves unused (`L2Loader.cpp` `sdk_l2_note`), then continues to
  stock's note-on.

How a switch stays safe (`L2Loader.hpp`): a load copies the segments, writes its patches
and table addresses, flushes every line it wrote (data lines written back and
invalidated, then instruction lines invalidated, then `SSYNC; CSYNC`), clears the
Blackfin+ branch predictor (its table keeps predictions by address, so code loaded where
another machine's code ran would otherwise follow the old code's branches; cleared as the
vendor's run-time library does after changing code, about 200 cycles), and only then
stores the vtable words, one aligned store each. So a call reads either the DDR original
or a complete, flushed copy. An eviction stores the DDR originals first and waits for two
flips of the audio task's block flag before anything writes the freed space, so no block
that read an old word can still be running there. A machine with a voice or an effect
still alive in stock's state (its voice pool, its effect words) is never evicted; its
copy lingers and is taken back if it is selected again. A newly selected machine that only a
live machine's space could take stays in DDR (held) until that machine goes idle; the tick
then posts a job that loads it. The worker records whether a copy lingers or a
selected machine is waiting for space. When both flags are clear the retry check
skips the catalog. It considers the same engines and shared adapter as the worker.
The [shared voice adapter](loadable.md#l2) normally
has priority for split synths. A lone engine that needs the adapter's space gets priority
when the wide range is unavailable.
Only the DSP board loads; on the
GUI board the hooks change nothing, except that the benchmark's own synchronous load runs
there (the USB benchmark runs on the GUI board).

Off: the eight ring sites and the two hook sites hold stock's bytes, the shared tick site
enters the transport's handler alone (or stays stock's), and none of its units or records
is linked.

What the build does: `tooling/native/loader.py` `l2_loader_step` links the module once with an
empty records table, finds each served machine's hot set (`tooling/l2_hot.py`: the
functions reachable from its vtable's audio slots, as whole input sections), lays out its
blob (`tooling/l2_loader.py`: DDR segments keeping their address modulo a cache line, the
relative calls between them patched, calls out of the blob through veneers), copies a
constant table of at most 16 KiB with it only when `tooling/l2_escape.py` proves that
every use of the table's address stays a load base (no address is stored or returned, and
one passed to a direct call is followed into the callee, which must keep it the same way;
a copy the callee leaves in R0 or R1 is followed on in the caller; an address of the
caller's own frame is never followed), writes the records and links again. A table that
does not fit beside its blob's code in the arena stays in DDR.
[Packaged machines](loadable.md#l2) also relocate proven register calls within a blob.

The hot set is found from the code alone: no machine lists its functions, and a machine needs no change to be served.
A call out of the hot set (to a hand-written routine with writable data, say) is a long call through a veneer, also
inside a loop: the callee runs from DDR as without the capability and the rest from the copy (the compile report lists
such calls per blob, `loop_calls_out`). A veneer costs 3 cycles a call more than a direct call on the BF707
Functional-Sim (1,000 calls each way of a leaf and of a 19-instruction callee; a run outside this repository; the
simulator does not model the indirect jump's pipeline cost on the device). Per voice and block that is 3 cycles times
the calls the loop makes: 192 cycles (0.03 % of a block) even at one call a sample; refusing the machine instead keeps all
of its code in DDR. The device A/B of a build with such a blob is the measurement of the whole trade. A call out of a hand-written object, or a short or conditional jump out, has
no veneer: such a machine has no blob. One of the compiler's own arithmetic helpers that calls out (in a machine
file the 64-bit division calls the base's 32-bit one) stays in DDR instead, and is itself a call out. A function holding a switch's jump table (the compiler's `.rodata` table of case
addresses inside its body) is copied, and the table with it as one of its constant tables, located by its relocations;
the proof then follows the dispatch's `JUMP (Pn)` to every case the table names (and refuses the address in R0-R2 at
that jump, which may be an indirect tail call). Copied, the table's words name the copy's cases (two address records a
word). Not proven, the table stays in DDR and the copy's dispatch enters the DDR original at the case: the same code,
from DDR. A function that forms the address of one of its own code labels otherwise (a computed goto) is not copied. The second link must leave code, constant
data and initialised data where the first put them, and the records computed from it must
be the same. A machine whose code the analysis cannot follow, or whose blob is larger than
the arena, has no blob and runs from DDR, as without the capability; the compile report
(`analysis/compile-report.json`, `l2_loader`) names each one and why.

What it saves: **not measured.** The simulator has no cache and no DDR model, so it cannot
show the gain. An earlier version of this loader, without the copied tables, ran in builds
outside this repository; its figures are not reported here. A device A/B (the same roster
with and without it, profiling on) is the measurement.

What it costs, on the build of the catalog machines above with only it on: about 11 KB of module (the loader, its
hooks and 4,008 bytes of records, 32-bit offsets; the module total is re-measured at the next full check), 2,816 bytes
of zeroed RAM, and the top 64 KiB of the module reservation, where the
log ring now lives: a collection within 64 KiB of the limit no longer fits with it on. On that build five machines
get a blob (fm2op 7,616 bytes, timestretch 40,576, ringmod 2,592, karplus 7,040, pingpong 2,240, with 14 tables
copied and none kept in DDR; `sdk.py compile` of the seven with an extension declaring `l2_loader`). macroosc is
planned (its render's dispatch holds a jump table, and a call out sits inside a loop) but its blob, 65,504 bytes, is
larger than the 64,512-byte arena: it gets one with `l2_wide`. chords, a note player, is not
served. In the background task, a switch costs a copy of the new blob.

What it risks: the loader writes into the arena and stores vtable words while the project
plays. A missing flush, or a word stored before its copy is complete, would run stale
code; the order is tested on the host and the code runs on the simulator, but only a
device shows a cache mistake. Stock's debug log lives in DDR instead of L2. A machine
switch during playback costs the background task a copy of its blob (at most the arena's
64,512 bytes).

Tests: `test_l2_loader.py`: the records and the blob layout; the profile's ring moves and
hooks against stock's bytes, and that no other 64-bit immediate in stock names the ring;
the arena's pages; the state machine on the host (`tests/fixtures/l2_loader.cpp`: random
switches with machines alive, evictions, drains, reconcile, re-adoption; after every step
no word names an incomplete or unflushed copy and nothing is written outside the arena or
into a draining copy); and on the BF707 Functional-Sim (needs CCES, so CI skips it) the
device code with five synthetic machines in both board roles: a load runs the copy and its
copied table after the DDR original is made wrong; a switch puts the old word back and
waits two flips; the tick's reconcile; the GUI board ignoring all but the benchmark's
synchronous load, which evicts and completes its drain without flips. `test_l2_escape.py`:
the table proof's accepted and refused patterns. Off means off: `test_off_path_code.py`
removes it with the others.

### l2_wide

**In the `cpu` extension, on; needs `l2_loader`.** A switch like `l2_loader`, with no setting: an extension that
declares it declares `l2_loader` too, and without it the image is byte
for byte the one without it. The builder offers it with the same image as `sdk.py build`: a kit declaring it carries
the loader unit a native build with it on compiles (`kit.switchUnits`, `-DOPXY_L2_WIDE`), which the builder links when
it is on in place of the kit's own, and finalizes and writes the records with the second range as `tooling/l2_loader.py` does
(`tests/test_browser_kit_export_cpu.py`); a kit exported before this SDK refuses it. On, the loader gets a
second range: the 256 KB of on-chip L2 above stock's own 256 KB (`08040000`..`08080000`), which stock neither uses nor
maps. The entire page stays available to code when [`l2_data`](#l2_data) is enabled.
Only parts with 1 MB of L2 (BF706/BF707) have it.

What it changes in stock: its two page tables (data `840af2f0`, instruction `840af370`) have no free entry, and the
chip's page sizes go from 256 KB to 1 MB, so no page above stock's L2 fits beside its own. Each table's two 256 KB
entries for the boot ROM (`04000000`, `04040000`; the ROM is `04000000`..`0407FFFF`) become one 1 MB entry with the
same attributes, and the freed entry maps `08040000` as a 256 KB page, L1-cacheable like stock's own L2 (data
write-back, read and write; instruction as stock's L2). Four 8-byte edits of stock's table data, nothing else
(`tooling/l2_loader.py` `PAGE_EDITS`; checked against a stock image: `check_pages` with the edits, no two entries
overlapping). Both boards install the same tables at start-up, so the range is mapped wherever audio runs; nothing is
copied at boot.

On both processors the startup hook runs before registration. A warm restart through XY Forever can
leave all eight bank initialization flags clear, including stock's two banks. Only in that case, after
checking family, mappings, power and write access, the hook requests initialization of the unused banks.
It never requests the stock banks. The wait ends after 4 ms at 400 MHz or 65,536 polls, whichever comes
first. A missing status or failed probe at first use still leaves the range unused.

The chip of each board is checked where the loader runs, once, before its first load (`L2Loader.cpp` `wide_check`):
the chip's ID code names the BF70x family, both tables hold the entry, and the L2 controller reports banks 2 and 3
powered, writable and initialised by their own bits in its initialisation status (no boot-wide "L2 initialised" flag
or ECC-off bit stands in for them). The family ID does not tell a 1 MB part from a 256 KB one; the bank bits do. Only
then is the range touched: a word written at its start and 8 KB in must leave stock's boot scratch at `08000000`
unchanged (a smaller part would wrap onto it). If any of these fails, the second range stays unused and the loader
works in the first range's 64 KB arena alone, as without `l2_wide`; a part without the banks always does. The benchmark's
loader status adds the outcome to metric 1 (role + 1, plus 4 when the range is in use, 8 when refused).

What else it changes: tables up to `l2_hot.TABLE_LIMIT` (48 KiB) are copied, against 16 KiB without it
(`TABLE_CAP`), and a blob may take up to the second range's 256 KiB (its records' offsets are 32-bit: 12 bytes a
segment, 8 a patch, 12 an address record, 4 more each than 16-bit offsets took, with or without `l2_wide`). Tables the address proof keeps in DDR stay there:
more space does not change that.

When it loads and evicts: as `l2_loader` (above). The machines the project's tracks and sends select are loaded when
the project loads or a track's machine changes; a machine is evicted only to make room for a newly selected one, and
only a machine no track or send selects. With the second range, every machine of a typical project fits, so nothing is
evicted while it plays: the benchmark's eviction count (metric 16) shows it.

What it risks: a page-table entry stock never had. If the boot ROM ever reads past `0407FFFF`, it now reads instead of
faulting. A board whose chip lacks the memory keeps the entry mapped but unused. **Never run on a device from this
repository.**

### l2_data

**Experimental.** The `cpu` extension enables this with `l2_loader` and `l2_wide`.
Send effects' buffers ([`bufferBytes`](machines/effect.md#effect-buffers)) in the on-chip L2 that stock neither uses nor maps,
placed at run time when a send selects the effect, cached. An effect whose buffer does not fit keeps stock's per-send
scratch, as without it. No machine names, lists or annotations: every linked effect that declares `bufferBytes` is a
candidate (the loader unit's generated table, `tooling/native/units.py` `l2_data_unit`), and an effect needs nothing new.
Step 1 of the data loader: synth voices and track states stay in DDR. Without it the image is byte for byte the one
without it (its units, adapters and edits are taken only with it).

The browser kit carries the native data loader, benchmark and buffered effect adapters as a set.
When the switch is off, the kit links the ordinary scratch-buffer adapters and benchmark.
Its wide-only loader remains available for selections without data placement. Each omitted effect
has a zero ID in the loader's table, as in a native link.

What it changes in stock: six 8-byte entries of the data page table (`840af338`..`840af360`). DDR's four 64 MB pages
(`80000000`..`8FFFFFFF`) become one 256 MB page with the same attributes; two freed entries map L2 `08080000` and
`080C0000` as 256 KB write-back L1-cacheable data pages; stock's last two entries move up one place with the end
marker (14 entries; `cplb_init` clears all 16 registers before it installs the table). The instruction table is
untouched: no code runs there (`tooling/l2_loader.py` `DATA_EDITS`, `tests/test_l2_data.py` against a stock image).
Effect buffers keep their contents at boot. The pages must be cached: the same buffers in uncached L2 measured far slower
than DDR through the cache.

The split is fixed. The loader has 319 KiB for instrument and effect code, comprising a 63 KiB arena inside
stock's 256 KiB and the full 256 KiB wide page. The two sends share the upper 512 KiB for buffers. Neither
planner reads the other's records. Changing a buffer cannot reduce code capacity.

In native development builds with [Four LFOs](extensions.md#four-lfos-development-builds)
and fast memory, the audio processor can reserve the first 24 KiB of the data pool at boot.
It does so only after the board checks pass and before any buffer is offered. The reservation
lasts until reboot, even with the extra LFOs off. The sends then share 488 KiB. Two 256 KiB
buffers will put one send on ordinary scratch. Machine code keeps all 319 KiB, the GUI benchmark
keeps its full pool and synth voices stay in DDR.

Without the reservation, a single buffer up to the 512 KiB API limit fits alone. Two 256 KiB buffers fit together with the second on
a line boundary. A 265 KiB buffer and a 256 KiB buffer exceed the space. The later request uses the send's
ordinary scratch in DDR if the first is already in use. For simultaneous offers the larger buffer has priority.

Built-in effects declare their sizes in the firmware. An effect loaded from a machine file supplies its
size at initialization through the existing scratch import. The audio processor checks at most four
region records and claims a free part of the same buffer pool. It never clears or copies the buffer.
The send object's method table identifies the owner during a fade, including while the requested and
current effect numbers differ. The background tick waits for the owner to change and a block boundary
before returning the region to the other send. A replacement on the same send can reuse it immediately
because the previous object has finished processing. The GUI processor uses ordinary scratch for files.

Placement (`L2Loader.hpp` `data_offer`, `L2Data.hpp`): the hook on stock's engine-change function, on the DSP board,
offers the send a region for the selected effect before stock stores the number (so before the audio task builds the
effect), with interrupts masked: bookkeeping only. Offers no init has taken yet are placed again with a new one,
largest first; a taken region never moves. Each region's start goes at the line phase modulo 8 KB (the data cache:
16 KB, 2-way, 32-byte lines, set = address bits 5..12) farthest from the other send's region starts (two buffers: 4 KB
apart), else the highest free line (counted). The effect's `init` (audio task) takes the region offered to its send
for its number, a lookup of four records, else stock's scratch (`sdk_l2_data_buffer`, one call in place of stock's
scratch call). The background tick offers a selection the hook did not see and frees a region whose send selected
something else once stock's words show the effect neither requested nor current on that track (its fade is over) on
two ticks with a block boundary between (`data_release`); selected again before that, it is taken back. Nothing is
allocated, copied or zeroed on the audio task; a buffer's contents are whatever L2 held, as the API allows (an effect
reads only what it has written).

Switching a send: stock keeps one effect object per send and builds the newly selected effect in that slot only once
the old one has faded out, so the new effect's `init` runs after the old object's last `process`. Traced on the 1.2.1
image: the audio mixer (`8d510760`, called only from the L1 audio callback) first walks the tracks and, for a send
whose requested effect (`84042700` + 4t) is set and not the current one (`8404cb38` + 4t), builds it only when the
send's fade gain (`8404caf8` + 4t) is at most `0x346dc` (about -80 dB). The build (`create_send_fx`, `8d506f10`, no
other caller) runs the effect's factory in the track's one 480-byte slot (`84c66b9c` + 480t, over the old object),
stores it in the send's object pointer (`11b01d88` + 4t), calls its `init` and sets current to requested. Only after
that loop does the same mixer call process the sends (`8d50f594`) through that pointer, so the old object never runs
again. The new region may
therefore overlap the send's own leaving region: switching a send from one large buffer to another (271 KB to 271 KB
or to 353 KB, say) gets L2 at once, while the old effect still fades. The leaving region keeps only the other send out
until it is freed. If the records are all in use (each send switched twice within a fade), the new effect keeps
stock's scratch (counted: `full`). Stock's engine reset re-inits every object, including one still fading out whose
region is leaving: that `init` gets scratch, so the region is marked untaken, and if the effect is selected again
before its fade ends, the region taken back is freed as an untaken offer (below) instead of being held until the send
changes. An earlier offer that loses its place when a larger one is placed with it is counted apart (`displaced`).

An offer nothing will take: a selection that is already the send's object (stock's current word is its number: no
`init` follows) is not offered. An offer made after its effect was built (the tick's late offer, when the `init` ran
before it and took scratch) is freed once stock's current word has shown that effect on two ticks with a block
boundary between (counted: `orphaned`), so it does not keep the other send out.

Time with interrupts masked, per selection (`data_offer`): at most two regions are placed (the new one and the other
send's untaken offer). Each placement picks its cache phase from at most three other starts (sorted, the middle of the
widest gap) and tries at most four places, twice, over the four records, so about 100 record checks plus one pass over
the build's table of buffered effects: on the order of a thousand to two thousand cycles (a few microseconds at
400 MHz), counted from the loops, not measured. The first version scanned 256 phases per placement (tens of thousands
of cycles). The one-time board check (`data_check`) runs masked too.

The chip check (`L2Loader.cpp` `data_check`, once per board, masked): the wide range checked usable (`wide_check`),
both data pages present and cached, the L2 controller reporting banks 4-7 powered, writable and initialised, and a
word written at each bank's start and 8 KB in leaving stock's boot scratch at `08000000` unchanged, and the build's
records' code ranges ending at or below `08080000` (`data_split_ok`; the tooling also refuses to write an `l2_data`
build's records past it, `check_split`). Refused: no data placement; every effect keeps stock's scratch.

The benchmark: an effect's run borrows its buffer from the same planner (`sdk_l2_data_borrow`; the heap block only if
none) and gives it back after; its report carries where it was (metric 19: 1 on-chip L2, 3 DDR did not fit, 6 DDR
refused on this board, 7 DDR no free region; 18 its KB above `08040000` + 1; 17 its line phase / 32 + 1), which
`tools/benchmark.py` prints under the table. The diagnostic runs on the GUI board, so it shows that board's check and
placement; the sends' placement on the DSP board is not reported.

Measured on an OP-XY (2026-12-08 local time, 2026-12-09 UTC; a local build with the earlier planner described below, with every `cpu` capability
on as well, against the same build without `l2_data`; a 34-machine collection; every buffered effect's benchmark run
had its buffer in L2). Worst block of each buffered send effect's callback, % of a block:

| Effect | Without | With |
| --- | ---: | ---: |
| a large delay-style effect (271 KB) | 5.93 (mean 4.91) | 4.32 (mean 3.68) |
| an effect with a 406 KB buffer | 3.02 | 2.18 |
| an effect with a 60 KB buffer | 4.54 | 3.75 |
| a 353 KB stereo delay | 3.83 | 3.73 |
| an effect with a 177 KB buffer | 1.70 | 1.59 |
| an effect with an 81 KB buffer | 2.70 | 2.48 |
| an effect with a 262 KB buffer | 3.69 | 3.63 |

The image booted, and a project with two buffered effects on the sends played without audible faults; six earlier
local images with the same page-table edits booted too. Those runs used an earlier planner that let data go below
`08080000` when the data pages were full; the fixed split came after. It changes only where a second buffer may go
(above), not the benchmark's single-effect placements: each buffer above is under 512 KiB, so it lands in the data
pages alone, at the same address, as it did then. The switch and late-offer handling came later too; neither is in
those figures or that listening test.

What it risks: page-table entries stock never had (booted, not otherwise proven), and data in L2 on a board whose
chip lacks it (refused by the check). An effect that kept a buffer pointer across another effect's `init` on its send
would read memory it no longer owns; the API gives it a fresh buffer each block, so none needs to.

### hot_code and l2_loader together

Each works alone, and the two together, from the same profile: neither edits a site the other edits
(`hot_code` has no profile edit; its step reads the build's own edits, `l2_loader`'s among them, as it reads any
other). They share three things, each settled one way:
- The module's link. With both on, `hot_code`'s placement relinks the module with its placed script first; the
  loader's two links (empty records, then the records last) then use that script, so the blobs name the code where
  the placed link put it and the second link still leaves code where the first did (`tooling/native/loader.py`
  `l2_loader_step`, `script`). The builder does the same: `linkKit` orders the objects as the placed script does
  before both of the loader's links.
- The reservation's free tail. The loader's moved log ring is its claim there (`TAIL_CLAIMS`), so `hot_code`'s home
  search puts Drumline below it in both builders (`tooling/hot_code.py` `home_address`, `builder/hot_code.mjs`
  `homeAddress`), and each step's `verify` refuses a home overlapping any claim it was given; a collection needs
  64 KiB more room with both than with `hot_code` alone.
- Stock code. Each ring edit is one whole 8-byte instruction (`R0/R1 = imm32` with the new address), so a plan region
  holding a ring site takes it as any whole-instruction edit: the clone copies the edited instruction and keeps the
  new address. Only an edit inside an entry window is refused. The background service's tick hook, a call to an SDK
  function, is accepted as any hook is.
At 0 each is off exactly as alone: `tests/test_hot_code.py` builds a fixture collection with each alone, both on, and
both off.
