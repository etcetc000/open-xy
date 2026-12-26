# Measure CPU cost on your OP-XY

New or changed `draft` and `published` catalog entries must include a hardware
`cpu` measurement for their pinned machine commit, with **both average CPU and
worst observed block CPU (peak/spike)**. Profiling is complete only after the
generated `cpu` member is added to the catalog entry. This applies to synths,
drum kits, sample engines and effects. Unchanged older entries can remain without one
until their next update. A maintainer can run a batch for contributors who do
not have hardware; contributors can also follow this procedure themselves.
The [host estimate](api.md#cpu) is useful during development but cannot fill
this field; it also swings several-fold while other builds or tests run on the
same computer, so time one machine at a time. CI validates the record and revision; it cannot independently
attest that a contributor ran the hardware test.

## Build and install

Use the SDK's `staging` branch and commit your machine changes before building.
Follow [building firmware](build.md) to install the pinned tools and obtain your
own stock OS. Keep firmware and packages outside every checkout. In the commands
below, `<private>` is that external folder and `<machine>` is your machine folder.

```sh
python -m pip install python-rtmidi
python sdk.py build --machine <machine> --profiling on --stock-os <private>/stock-1.2.1/os.ldr --out <private>/cpu-build-001
```

Profiling builds sweep synth controls by default: after each synth's standard
run, the firmware repeats the stock workload once per setting, each control in
turn through nine positions (or each option of a list) with the others at their
defaults, then once with every control at the position that ran heaviest. A
synth's catalog record is that sweep. The standard run is stock's own: controls
0-3 at midpoint, any others as the track holds them; swept runs set all eight.
A sweep build's voices also check, once per block, whether a sweep run is
theirs, a few instructions beside a voice's thousands. `--sweep off` gives a quick
midpoint-only build for development; it cannot publish a synth record.

Repeat `--machine` or use `--collection` to build a batch. Keep the package:
its manifest and compile report identify the firmware and expected test order.
Install its `candidate/` files using [the installation steps](build.md#5-install),
write the OS to the boot partition, and power-cycle. The bootloader is unchanged.
Website builds disable the required per-voice counters; use the SDK build above.

### An already installed resident kernel

A profiling-enabled resident kernel can run a swept RAM collection without
rewriting its boot partition. Keep its verified kernel package, exact SDK source
snapshot and last installed collection. The profiling command runs that explicitly
selected SDK in a child process; it never edits the snapshot or relaxes its source
hashes. It preserves the previous ID ledger and selection by default, requires all
machines to fit, and checks identical resident bytes, exported addresses and ABI.

```sh
python sdk.py profile collection --sdk <kernel-sdk-snapshot> --kernel <private>/kernel-build --previous <private>/installed-collection --toolchain <binutils> --compiler <compiler-root> --out <private>/swept-collection-001
```

Use the resident loader's checked collection installer through regular MTP,
preserving presets. Reboot normally and verify the new generation and active
payload against this exact bundle before capturing. The build command contacts
no device. It packages no OS image and installs no factory presets.

Pass the same trusted SDK snapshot explicitly to both capture and report:

```sh
python sdk.py profile benchmark --package <private>/swept-collection-001 --sdk <kernel-sdk-snapshot> --installed --greet --out <private>/cpu-run-001
python sdk.py profile report --package <private>/swept-collection-001 --sdk <kernel-sdk-snapshot> --machine mymachine --capture <private>/cpu-run-001/capture.json --out <private>/cpu-report-001
```

The capture binds the kernel firmware, loaded collection, compile report and
ordered workloads separately. The catalog record includes `collection_sha256`
alongside `firmware_sha256`, which identifies the resident kernel. A firmware
package describing an embedded collection cannot describe subsequently loaded
code. Plain RAM collections without a swept profiling manifest are refused.

Boot to the normal instrument screen, with USB connected. MTP mode does not
provide the MIDI endpoint. Save your project and stop playback: this is an
active diagnostic that plays its own notes and changes temporary instrument
settings. Close applications holding the XY's MIDI ports and leave USB audio off.
The collector needs exactly one OP-XY MIDI input/output pair. It uses USB MIDI,
not a serial/CDC port. No additional dev-menu toggle is needed after booting
the installed development image normally.

## Collect a run

One capture is enough: each run averages 1,500 blocks of a fixed workload, and
repeated captures of the same build agree to within a few hundredths of a
percent. A machine with randomness (noise, random modulation) may vary more:
collect several, one after another, each to a new directory, and pass every
capture to the report. For averages it publishes their median (two give their
average). For peaks it keeps the largest observed block across every supplied
capture and every measured setting or workload. Never discard a capture because
its spike is higher. One capture meets the submission requirement but cannot
prove an absolute worst-case bound.

Each stock workload renders 1,500 blocks, representing about 2.2 seconds of
audio. The diagnostic can render them faster than real time. Wall-clock duration
depends on the machines and number of settings, especially list controls with
many options. Use the live report count to assess progress. The collector allows
a conservative timeout (by default 3 seconds per expected report plus 15) and
stops once all expected reports and a short trailing-data check have completed.

```sh
python sdk.py profile benchmark --package <private>/cpu-build-001 --installed --greet --out <private>/cpu-run-001
```

Never run two collectors at once: they share the OP-XY's one MIDI port pair.
Restart the OP-XY normally, without saving, before every run after the first:
later runs in the same boot are counted twice, and the report refuses their
capture (`Report count differs from this build`). Waiting between runs
doesn't help.
A swept setting that times nothing (a level at 0) is left out only when two
or more captures agree it is silent, since a failed run reads silent too:
`profile report` names it and asks for a second capture.

`--installed` confirms that this exact package is on the device and your work is
saved. Metadata identifies normal OS 1.2.1 but does not attest the installed image
hash. The collector checks CRCs, endpoint, packet size, and the complete ordered
report count before assigning results to machines. A missing or failed
registration cannot silently shift the reported names. Do not operate the
instrument while a run is active. Each command waits up to 60 seconds for data.

Each run saves `capture.json`, raw `traffic.jsonl`, and a readout. Keep these
private: device metadata can contain a serial number. The command installs no
firmware and never reboots the device. Restart the instrument after testing
before resuming normal work; do not save the diagnostic's temporary settings.

For connection diagnosis, `python sdk.py profile probe --greet --out <fresh-folder>`
requests metadata without running the benchmark. `profile selftest` exercises
the protocol codec without opening a device. An inactive/failed workload, missing
reports, or disabled profiling is a failed measurement, never a zero-cost machine.

## Add the catalog field

The following is offline; `--machine` here takes the machine ID, not its
folder. It verifies that the clean, committed machine source still matches the
measured package. Existing complete captures already contain the peak: rerun
this command with the current SDK and the original package/captures to upgrade
an average-only report. No new build or device run is needed when those inputs
still match. Repeat `--capture` for every independent capture of that build.

```sh
python sdk.py profile report --package <private>/cpu-build-001 --machine mymachine --capture <private>/cpu-run-001/capture.json --out <private>/cpu-report-001
```

Copy the `cpu` member from `catalog-cpu.json` into your machine's entry in
`catalog/machines/<id>.json`. To link evidence as well, publish the generated
`report.md` (an issue, PR comment or file in your repository) and pass its URL
with `--report-url`; if you only learn a comment's permalink after posting,
rerun the offline report command into a new directory with it. No new device
run is needed. The report omits serial numbers and local paths. Share the raw
captures privately with a maintainer if needed; never publish firmware or
firmware-containing packages.

| `cpu` field | Meaning |
| --- | --- |
| `benchmark` | Versioned workload from the table below; must match the machine kind |
| `commit` | Full machine source SHA, equal to the catalog entry's `commit` (or an earlier release's, when a maintainer approves carrying it over) |
| `firmware_sha256` | Exact tested candidate OS image |
| `collection_sha256` | RAM collections only: SHA-256 of the exact loaded executable collection; `firmware_sha256` then identifies its resident kernel |
| `runs` | 1 to 100 independent, complete captures of the same build and collector (one is enough) |
| `block_percent` | The run's mean cost (the median across captures when there are several), as a percentage of the stock 580,352-cycle block budget. For a synth, the largest median across midpoint, swept and combined runs; for a drum kit, the largest single-voice median. This is an average, not a spike |
| `peak_percent` | Required for new measurements: the largest single measured block across **all** settings/workloads and **all** supplied captures, in the same budget units. For drums this includes whole-kit, choke and ceiling runs. Never a median of maxima or the mean of the heaviest setting. The generated report identifies the workload and shows each run's peak |
| `voice_peak_percent` | Drum kits, optional (written by `profile report` since the CPU-high label): the largest single block across the single-voice runs only, every model and level and every capture, leaving out the whole-kit, choke and ceiling runs. At least `block_percent`, at most `peak_percent` |
| `midpoint_percent` | Synths: the midpoint run's median, stock's own workload |
| `combined_percent` | Synths: the median of the run with every control at its heaviest position |
| `worst_setting` | Synths: the heaviest swept setting: `control` (0-7), its `label`, and its Q31 `value` |
| `stage_percent`, `stage_peak_percent` | Synths with a [track stage](machines/synth.md#track-stage), written by `profile report`: the stage run's mean (the median across captures) and its worst block, in the same budget units. Together or not at all; the worst at least the mean |
| `report` | Optional: public HTTPS evidence URL containing the generated readout |

A synth's track stage runs once per block on each track that holds the synth,
however many voices that track plays, so its cost is counted once per track,
never per voice: a track playing the synth costs its voices plus one stage. The
record keeps the two apart (`block_percent` and `peak_percent` stay a voice's),
and everything that judges the record adds them for one voice and its stage:
the recommendation below checks `block_percent + stage_percent` and
`peak_percent + stage_peak_percent`, and the builder's CPU-high label uses the
second (or the first, without a peak). With `--base`, `catalog check` fetches
each new or moved synth release, and the release of each new or changed sweep
record, and requires the stage fields exactly when that release declares a
stage: a record carried onto a release that adds a stage, an older one included,
is refused. Records of synths without a stage, and earlier records, have none.

Keep both `block_percent` (average) and `peak_percent` (worst observed block)
at or below the **recommended 3.5% each**. A higher result is
still accepted, but `profile report`, the collector's readout and `catalog check`
warn for each metric above the recommendation. The report identifies the
workloads: make those paths lighter where you can
([what a voice's block costs](api.md#what-a-voices-block-costs-on-the-device)). This is guidance, not a hard
admission limit. Inspect both metrics; a low mean can
conceal an expensive block.
Both timing fields use `100 * encoded_value / 65535`. A peak encoded as 65535
is clipped at the whole block budget: the collector labels it **at least 100%**,
and `profile report` refuses to publish it as an exact peak. Optimize the named
path and remeasure; do not replace the clipped value with an estimate or omit
that capture. Invalid peaks below their run's mean are also refused.
Stock keeps rendering a voice until its amplitude envelope ends, so a long
release calls `render` well after the machine's own sound has died away, and
the benchmark's 500 release blocks count that work. Once a voice's tail is
below an inaudible floor and nothing more will sound, write silence and skip
the rest.

A drum kit's record has a run per model and level, plus three for the whole kit, so a
kit of 33 models adds about 100 reports and takes about half a minute. `block_percent` is its
heaviest single voice; `kit_percent`, `choke_percent` and `ceiling_percent` are
whole kits against the same budget. `peak_percent` covers all those workloads,
so its warning may refer to a whole-kit run. Use the report's workload labels
when interpreting it; a whole-kit peak is not a per-voice cost.

Those runs play the kit as it starts: the track's M3 off, as a kit's init preset
has it and as a synth's runs have it, so the adapter skips the
[track filter](machines/drum.md#synthesis-drum-kits) as it does on the device. One more run repeats the ceiling with M3 on, stock's ladder
(its costliest type) on every voice: `filter_percent` is its mean and
`filter_peak_percent` its worst block, which `peak_percent` leaves out. Their
difference from `ceiling_percent` is what switching M3 on costs the kit at full
polyphony. Records of the earlier workload, `opxy-drum-callback-v1`, ran the
ladder on every voice of every run and have no filter run; their figures include
the filter, so they stay valid.

Effect, sample and drum blocks are timed with interrupts masked, as stock's synth
runner does, so no handler's time lands in a block. Records timed before that,
with interrupts enabled (`opxy-effect-callback-v1`, `opxy-sample-callback-v1`,
`opxy-drum-callback-v2`), stay valid: a handler could only add to their figures.
They are not the same workload as the current IDs, so compare them only as an
upper bound.

Synth records from before the sweep (`opxy-synth-c8-v1`) stay valid while their
release stays at the commit they measured; a new synth, or one whose release
moves, submits a sweep (unless a maintainer approves carrying the record over).
Average-only records may likewise stay unchanged, including an evidence-link
update or promotion from draft at the same commit. New measurements require
`peak_percent`; a changed machine revision needs new measurements unless a
maintainer explicitly approves carrying the exact previous record over.

Updating a machine's commit requires a new measurement, unless a catalog
maintainer approves keeping the previous one ([catalog updates](catalog.md#submit-a-machine)).
CI rejects stale results, host estimates, non-finite/zero/saturated values and
missing records on changed submissions. Retiring an entry does not require a new run. Validate your submission:

```sh
python sdk.py catalog check --base origin/staging
```

## Synths together

A profiling build ends its diagnostic with the mixed workload,
`opxy-synth-mix-v1`, after every machine's runs: several of the build's synths
play at once, so you can see whether they cost more together than alone, for
instance by evicting each other's code from the 16 KB instruction cache.
`--mix off` leaves it out; a build with profiling off never has it, and its image
is the same as without this workload. Every other report keeps its place and its
figures. The mix is for comparing builds and groups; it is not a catalog record.

Its groups depend only on the build's synths in record order (by ID), the first
24 of them; with fewer than two there is none. Each synth plays alone first, in
the same harness, then in groups of 3 and in groups of 5 (of all the synths when
there are fewer): each group the next synths in that order, wrapping round to
the first, until every synth has been in a group of that size. Fourteen synths
give 14 runs alone, 5 groups of 3 and 3 of 5: 22 reports. Each report lists its
members in its name (`mixed: a+b+c`).

Each member's factory gives two voices (indices 192 and up, which stock leaves
alone while playback is stopped), held for 1,500 blocks at the phase increments
of A4 and E5. Member *p* renders as a voice on track *p* does: its parameters are
that track's record (stock's audio-side copy, from which a synth finds its
per-track state and audio context), whose first eight words, its controls, are
held at midpoint for the run and restored after, and stock's prepared amplitude
is at full scale. (A synth that keeps state per track renders silence for
parameters outside the track records, so before this every such synth measured
nearly nothing.) Every block renders every voice once with
interrupts masked, at most ten renders: five synths, two notes each. Report
record 3 holds the whole block's time, records 10 onwards each member's share (its
own renders), in its order. It includes neither stock's envelope, filter nor
mixing, so it is not a sum of whole-voice runs: compare a member's share in a
group with its run alone. A member that is not registered when the run starts,
one that renders silence (state it needs was not found), or, with the on-chip
loader, one whose code the loader could not load (a job running, or no load
finished; such a group is not rendered at all) leaves its groups' reports empty,
and the readout lists them as not measured.

With the on-chip loader capability (`l2_loader`), each group's members are loaded
into L2 before it runs, as a project selecting only them on tracks 0 onwards
would load them: every loaded blob is first moved back to DDR, then the members
are loaded in order. Every group, alone runs included, then runs twice: first
with the loader's first-fit placement (`mixed (first-fit): ...`), then with its
cache-aware placement (`mixed (cache-aware): ...`). The cache-aware placement
puts the *k*-th of *n* loaded machines' entry (where its render starts) at
*k* × 4096 / *n* bytes modulo 4 KiB, rounded down to a 32-byte line, so the
machines' code starts in different sets of the 4-way, 128-set instruction cache;
it leaves less than 4 KiB free before each blob, and when the padded layout does
not fit it falls back to first fit. Only a profiling build with the mix
compiles it in, and only the mix turns it on, for its own loads; every other
build's loader is unchanged. Such a report also carries counts, each a record's
encoded maximum: the pass (record 0: 1 first fit, 2 cache-aware), the bytes the
placement left free (1), its fallbacks to first fit (2), each member's entry
place modulo 4 KiB plus one (4 onwards; 0: not in L2) and where its code ran
(15 onwards: 1 L2; 2 DDR, no blob; 3 DDR, it did not fit; 4 DDR, the loader was
busy; 5 DDR, not loaded). Without the loader, members run from wherever their
code is, and a report has none of these.

`profile benchmark` writes them to `results.json` as `mixes`, one entry per
report: its `members`, `total` and each member's `shares` (mean and worst block,
in the same budget units), and for a group each member's run `alone` and its
`change_percent` against it; with the loader, each group's `placement`, each
member's `code` (where it ran and its entry's place), the `padding_bytes`, the
`fallbacks`, each member's run alone in the same pass, and for a cache-aware
group `versus_first_fit_percent`, its whole block against the same members
placed first fit. `results.md` adds a section, **Synths together**,
with the same figures. `engines` keeps every other report as before, so a
capture of a build without the mix reads as it did. `tools/cpu_compare.py`
prints a mix report's total and each member's share by name.

Each synth renders two voices for 1,500 blocks alone and once more in each group
size, so the workload costs about six of its stock runs' renders, plus one
report each: with 14 synths of 1.5-3% each, its 22 reports add about ten seconds.

## Loaded machines

A synth built with `--loadable` (a machine file, [loadable.md](loadable.md)) is
measured only in a build with `--loadable-preload`. Stock's diagnostic runs on
the GUI role, which then places every enabled file's audio part in its heap, in
bytewise ID order at its screen initializer, as the audio role does for
playback ([loading](loadable.md#loading)), and, with `l2_loader`, adds its
L2 blob. After every built-in machine's runs, the runtime hands the benchmark each
loaded synth's ID, engine number, factory and activation status in bytewise ID order.
This includes whole synths and synths with separate parts. Loaded effects, kits, sample
engines and players have no run in this diagnostic. It has the stock run (midpoint) only, never a sweep, so its figure is
for comparison, never a catalog record (`profile report` refuses it). A loaded
synth that is not active when the run starts has no report, and the collector
refuses the capture. The mixed workload ([synths together](#synths-together))
plays the loaded synths after the built-in ones, in bytewise ID order, through
their slots' factories, and marks them `loaded`.

For scripted comparisons, select each loaded machine by the engine number in the current
start's `open-xy/logs/status-audio.json`. A base can reassign a number from `layout.json`
when it is reserved or occupied. Check that the slot is active before measuring.

The compile report's `benchmark_placement` says how each measured machine is
placed: built in, with its factory's and render's addresses in the module, or
loaded, with its planned slot and the bytes its part takes. The heap
picks a loaded part's address: the GUI role's `open-xy/logs/gui.log` gives it (`gui slot
... audio-at=`, [logs](loadable.md#logs)). `results.md` lists the placements, and
`tools/cpu_compare.py` prints each side's, with the addresses when given that
side's log (`--a-log`, `--b-log`), then the runs both builds share. To compare
one synth built in against the same synth loaded, build all sides with
`--sweep off` and the same machines.

## What is measured

All workloads run on the Blackfin handling the diagnostic USB-MIDI command.
They are synthetic measurements on real hardware, not passive measurements of
the audio core during normal project playback. Every block is 64 samples.

| Machine kind / benchmark | Scope and fixed workload |
| --- | --- |
| Synths together / `opxy-synth-mix-v1` | After every machine's runs ([synths together](#synths-together)): each of the build's first 24 synths alone, then groups of 3 and of 5, each through its own factory (a loaded synth's through the runtime's proxies), two held notes each at the phase increments of A4 and E5, controls at midpoint, rendered together for 1,500 blocks with interrupts masked. Member *p* renders with track *p*'s record as parameters. Record 3 is the block's total, records 10 onwards each member's share; with the on-chip loader every group runs once with first-fit and once with cache-aware placement, its members loaded into L2, and records 0-2, 4-8 and 15-19 carry the loader's counts. Excludes stock's envelope, filter and mixing. |
| Synth / `opxy-synth-c8-sweep-v1` | Stock whole-voice timer, including oscillator and filter, with the track's M3 off ([firmware](abi-1.2.1.md#what-a-build-changes)). Stock diagnostic plays note 60 at velocity 127 for 1,000 blocks and releases for 500, first with controls 0-3 at midpoint (stock's own run, `opxy-synth-c8-v1`), then once per swept setting: one control at a time through nine positions from 0 to full scale (each option of a list), the others at their defaults, as the SDK's host estimate sweeps them, then once with every control at the position that ran heaviest in that capture (the firmware picks them from stock's timing totals; the readout names them from the same capture's reports). The voice adapter renders with the swept controls while a sweep run is active. Other combinations of controls are not run. |
| Effect / `opxy-effect-callback-v2` | One stereo `process` callback at declared defaults for 1,500 blocks. Deterministic triangle/impulse input, separate initialized state, zeroed private scratch buffer when declared, 120 BPM transport. Includes the wet algorithm, not the stock send/mix path, and not a declared `busShift`'s raise and lower ([bus shift](machines/effect.md#bus-shift)). |
| Drum kit / `opxy-drum-callback-v3` | The kit's voices through the SDK's drum adapter (+20 start and +12 render), with a stored key's unpacking, offsets, amplitude and same-key choke, on 1,500 blocks each, a note's start timed with its block. One voice of every model with all its controls at 64, 0 and 127; the kit's own keys at `voiceCapacity` voices, saved at their defaults, as a project's are, struck every 100 blocks; two voices retriggering one key every 8 blocks with the heaviest of those; and `voiceCapacity` voices of the heaviest, each on a key of its own. Those runs have the track's M3 off. Then the last again with M3 on: stock's ladder on every voice, cutoff, resonance, envelope and key amounts at a resonant middle. Excludes stock's drum renderer, envelope and mixing, so it isn't a whole-voice figure as a synth's is. `opxy-drum-callback-v1` ran the ladder in every run; `opxy-drum-callback-v2` is this workload with interrupts enabled |
| Synth track stage / `opxy-synth-stage-v1` | After a synth's runs, when it declares a [track stage](machines/synth.md#track-stage): its `track_process` alone, timed per block with interrupts masked, for 1,500 blocks on a state of its own (zeroed, then `track_reset`, as a track that takes the synth; never a track's). The track's words at the controls' defaults (a Shift row's at its defaults); the sum a deterministic stereo triangle/impulse, the 16-bit fixture scaled to an eighth of full scale (about one voice, as stock keeps it) with one voice for 1,000 blocks, then silent with none for 500, as a tail. `track_reset` and each `track_process` run with interrupts masked; they get the synth's live `Shared` as track 0, as its voice runs do. Excludes the voices, stock's mixing and the SDK's per-track check. A stage declaring `audio` publishes into scratch words no screen reads, with one reset pending in its first block when the display declares `audioReset`. The stage must sound, or the run is refused as failed |
| Sample / `opxy-sample-callback-v2` | One `render_sample` callback at declared defaults for 1,500 blocks. A generated two-second, mono 44.1 kHz PCM triangle/impulse sample, full region, unity level, forward playback, C4 pitch, 120 BPM, no transpose; note restarts every 500 blocks. Declared sample analysis and assignment run before timing. Output uses the machine's mono/stereo contract. |

Sample and effect tests allocate their own buffers during setup, outside audio
callbacks, and free them afterward. They do not borrow a project's assigned sample,
live voice or send scratch buffer. Failed allocation/preparation or an entirely
silent fixture yields an invalid measurement. Their stopwatch includes counter-call
overhead. Interrupts are masked around each timed block, as the stock synth runner
masks them while rendering, so a block's maximum holds no interrupt time. Do not compare different scopes as though they include the same work.

100% is the stock diagnostic's normalization budget, not total device utilization.
Neither the mean nor the worst observed block is a proven worst-case bound or
a maximum-polyphony prediction. The synth's combined setting is selected by
mean cost, not by peak, and the sweep does not exhaust all control combinations.
Graphics, project scheduling, disk/USB I/O and sample preparation are excluded.
Check demanding settings, control motion, many simultaneous voices, feedback/tails
and normal playback separately. A successful benchmark is not full hardware acceptance.

## Late blocks while you play

The benchmark above times machines in isolation. To see what the CPU icon's
late colour means while your own project plays, a build made with
`sdk.py build --profiling on` also counts, on the audio processor, every block
the stock OS flags as late and what it cost. Install it as above, boot
normally, connect USB, start your project, then:

```sh
python sdk.py profile late --watch 300
```

It subscribes to the audio processor's live stage report (USB reaches the
other processor, which passes the subscription on), prints one line a second
for the given number of seconds, and unsubscribes. Each line starts with the
board the counts come from, always `DSP board`: counts from any other are
refused. It plays nothing and changes no
setting, so you can play while it runs. The counts start over when it begins
(`--no-reset` keeps the device's counts since boot or the last reset; the
lines still count from the start of the watch). `--out <fresh folder>` also
saves every reading as `late.jsonl`. A build without the counter (any
`--profiling off` or `--late off` build, a builder or website build) sends stage reports but
no counts, and the command says so.

| Shown | Meaning |
| --- | --- |
| `late` | Blocks whose run reached a whole block period (580,498 cycles at 400 MHz): the OS's own late flag, the condition that turns the CPU icon to its late colour for about a quarter of a second |
| `absorbed` | Late blocks that still reached the output in time, so they played without a glitch. Only the CPU extension's `output_slack` makes that possible; without it the line says `n/a` |
| `glitches` | Block boundaries at which the output did not get exactly one new block: it replayed the previous block (`repeated`) or a block was replaced before it played (`dropped`). Each is an audible click or stutter. Counted with or without the slack |
| `behind` | Blocks the audio task started late, because the previous one ran past the next boundary |
| `worst block` | The longest block the OS's block timer measured, in percent of a period and in cycles, and when |
| `last late` | How long ago the last late block was |
| `governor` | The OS load governor (or the CPU extension's `load_governor`, which changes its thresholds): blocks its voice budget cut ran and the voices it killed, its heavy-block tail kills, the budget now (with its extra voices) and the voices playing, and the lowest a cut left the budget |
| `overload relief` | Only when it acted ([overload relief](abi-1.2.1.md#overload-relief)): the steps that lowered the budget, the voices they cut, and the block boundaries it let pass |

The glitch count compares when each block reached the output with the block
boundaries, which the counter learns from the audio task's wake-ups; a block
handed over within the interrupt latency after a boundary (a few
microseconds) counts as in time. The earliest wake-ups set the boundaries: one
held up while something had interrupts masked does not move them. (Before, it
did, and the counter showed a repeated and a dropped block that never
happened, mostly at a high load.) These are counts from the device's own
signals, not a recording of the audio. The counter adds a few dozen
instructions per block to the audio task, outside every machine's timing;
`--profiling off` builds do not contain it.

## Agents and maintainers

`sdk.py test`, `check`, `build` and catalog CI never contact a device. Hardware
profiling is an explicit task: confirm the user wants the device test, prepare
and verify a local build, install only when instructed, then wait for the user to
flash/reboot before collecting. Do not infer installed firmware from a package
path or turn host timings into hardware claims. The same batch captures can
produce one offline report per included machine. Before declaring submission
ready, generate the report, explain both mean and peak and their measured scope,
and add the complete `cpu` member to the catalog entry. If hardware or valid
captures are unavailable, leave the entry reserved and report profiling pending;
do not fabricate evidence or weaken the catalog check.

## Fixed-point utility costs

Two sweeps of the same OP-XY 1.2.1 build gave the following estimated
incremental cycles per sample. Both runs agreed to the precision shown.
These are measurements of specific compiled loops. Inlining, code placement,
input range and surrounding work can change them.

| Expression | Cycles per sample |
| --- | ---: |
| `XorShift32::nextU32` | 6.02 |
| `Lcg32::nextU32` | 3.11 |
| `WhiteNoise::nextQ31` | 8.16 |
| `sinQ31` | 31.27 |
| `sinQ15` | 28.50 |
| `sinParabolicQ31` | 16.19 |
| `sinParabolicQ15` | 14.04 |
| `exp2Q16` | 31.27 |

Generate a fresh collection with
`python tests/utility_cycles.py --generate local/utility-probes`.
Include its nine machines in a profiling build with `--sweep on --mix on`.
After an authorized hardware run, use
`python tests/utility_cycles.py --read PACKAGE CAPTURE.json`.
Both commands run offline.

The reader uses each single-machine, two-voice mix. It subtracts the
reference loop's mean cycles per block and divides by 128 voice samples.
The reference adds pitch to the previous result and writes output.
The other loops insert a dependent utility call, including any seed or input
conversion, between the addition and the store. The difference includes
changes to the generated loop and measurement quantization. Use the actual
machine sweep to assess a port.

## Comparing physical CPU captures

For a regression comparison, use the same CPU extension, L2 loader, ordered
collection, profiler options, collector and sweep on both builds. Add
`--drum-probe kit_id:0:64` to both profiling builds to measure model 0 at
level 64 with full polyphony, once with M3 off and again with the ladder
filter. Repeat for other zero-based model numbers at 0, 64 or 127.
The report validates and lists these fixed probes. Only the standard runs
contribute to the catalog CPU figures.

```text
python -m tooling.cpu_compare --baseline BEFORE --candidate AFTER --baseline-capture BEFORE_CAPTURE --candidate-capture AFTER_CAPTURE --mean-limit 0.25 --peak-limit 1 --out comparison.json
```

Each capture argument names a complete hardware `capture.json` and can repeat.
The example limits are percentage points of the block budget. Choose them
before running the comparison. The report uses the median mean and largest
observed peak per workload. A nonzero exit signals a review threshold, deadline
miss or invalid input.

Adaptive drum stress runs choose their model and level from that run's voice
sweep. Combined synth runs pick the costliest setting of each control. Changes
in those choices, or ties after encoding, leave the pair unscored. Review the
selection list and compare fixed workloads. An over-budget candidate still
gets flagged. Placement observations describe synth mixes only. Inspect the
linked audio objects and L2 tables before attributing a difference to the API.

## Accounting for helper costs

| Helper | Cost to include | Measurement |
| --- | --- | --- |
| Parameter caption | Formatting once per visible control | Compare GUI frames separately from the audio workload |
| Fixed-point multiply | A target operation inside the sample loop | Compare the same voice count and patch over the same blocks |
| Audio snapshot | Publication per voice and copy per delivery | Compare transport enabled and disabled with the page visible |
| Shared module | One code allocation plus per-call execution | Check the link map and rerun the same workload with the production loader |

A host duration cannot predict target cycles. Keep compiler options, loader,
voice selection and machine order fixed. If the linked addresses move,
repeat with controlled placement before attributing the change to an API.
