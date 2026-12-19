# Machine rules and registration

Read the [machine API](api.md) and [parameter schema](parameters.md) first.

## Platform rules

These come from the stock firmware, not from SDK convention. Breaking one
fails the build or, for the artwork rule, halts the device's SVG parser.

| Area | Rule |
| --- | --- |
| Machine folder | C++ source, metadata, artwork, engine-specific generators and sound tests; Blackfin assembly only as [native routines](api.md#native-routines) in `native/` |
| C++ | Freestanding C++17 (GNU dialect on the device), without the standard library: no exceptions, RTTI, static constructors, allocation, OS headers, `#if`, inline assembly or platform macros |
| Callbacks | Bounded work per 64-sample block; no blocking, logging, file access or graphics from audio callbacks |
| Synth controls | Four control positions, plus up to four alternates and a [Shift row](machines/synth.md#a-synths-shift-row) of up to eight; values arrive as Q31 and the stock menu stores Q15 defaults |
| Audio | 64 frames at 44.1 kHz, Q31 output peaking at most at half scale; mono by default, optional stereo for synths and sample engines |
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

A synth whose voice pool is larger than 128 KiB keeps its voices
outside the module, in an arena the SDK reserves from the stock heap the first
time the synth registers on the audio role at boot
([heap voices](abi-1.2.1.md#synth-voices)). Nothing needs declaring: the pool
size decides. The heap is DDR cached like the module, so the voices run
the same, at the cost of a pointer load and an index multiply wherever a voice
is reached. Only the 3 KiB of handles and 16 bytes per voice stay in the module.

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
| Heap voices | Pools over 128 KiB; 1 MiB for a collection; in module memory with the experimental 3.84 MiB option | Stock heap held from boot; its headroom is unmeasured |
| Voices | 1..256 per machine | Stock voice indices |
| Effect state | 476 bytes | The 480-byte stock FX slot minus its object header |
| Synth controls | 4 positions, at most 8 parameters, and a Shift row of at most 8 | The stock four-knob page and eight-word parameter vector; the row takes two spare track words |
| Sample and effect controls | 1..8 | The stock eight-word parameter vector |
| Control labels | 8 characters | The stock parameter page |
| Display shape | ≤ 4 paths of ≤ 64 points, ≤ 512 nodes, ≤ 16 text slots, ≤ 16 palette entries; a synth's or effect's [extended drawing](display.md#extended-drawing) up to 32 paths sharing 256 points | Fixed-size renderer object and frame |

`voiceBytes`, `sharedBytes` and display state have no limit of their own
beyond whole words and module memory. Browser previews run 8 voices in
2 MiB of fixed WebAssembly memory, with growth disabled. This browser allowance
does not change the native collection's module limit or measure its footprint.
A drum preview auditions one parameter set across its voices; the device provides per-key drum settings.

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
| `sdk` | A supported [contract range](features.md), such as `"^2.0"`. Existing major 1 manifests keep their original minor version. |
| `kind` | `synth`, `drum`, `sample`, `effect` or `player` |
| `description` | Plain text of at most 160 characters, shown by the builder and preview |
| `title` | Optional: the machine's name in the builder, 1 to 40 printable characters with no surrounding spaces, where it should differ from the name the OP-XY shows (`definition.json` `name`). The builder lists and searches it, and its details name what the OP-XY shows. Without it the builder shows `name` |
| `base` | Sample engines only, and required for them: the stock sampler it forks, `"sampler"` or `"drumSampler"` ([sample engines](machines/sample-engine.md#sample-engines)) |
| `sources`, `includes` | Optional extra translation units and include folders inside the machine folder; synths only, since the native plan compiles one source for the other kinds |
| `icon` | Optional builder glyph: SVG path data in a 46 × 48 box, drawn as a stroke. The kind's glyph is used otherwise |
| `presetDefaults` | Optional `{"amp": {...}, "volume": n}` overriding generated factory preset values: the envelope's `attack`, `decay`, `release` and `sustain`, and the track `volume` (16384 by default; 32767 is full), each 0..32767. It does not rewrite existing projects or presets. A drum kit declaring `trackEnvelope` must set `amp.release` |
| `presets` | Optional folder inside the machine folder holding the machine's own [presets](#presets); `sdk` 1.3, instruments only |
| `samples` | Optional folder inside the machine folder holding a sample engine's own [samples](#own-samples), which its presets load; `sdk` 1.10, sample engines forking the sampler |
| `graphics` | Optional `{"grayscale": "panel.grayscale.svg.fragment"}` for developer-authored [grayscale artwork](display.md#grayscale-artwork): a synth's (`sdk` 1.5), or an effect's that draws its own page (`sdk` 1.7); any machine's with its own drawn page (`resources.display`), and `{"grayscale": {"artwork": "...", "include": "<folder>"}}` for a design with [its own display headers](display.md#a-grayscale-design-with-its-own-display-headers), at any `sdk` (an older SDK refuses them) |

An effect's optional `dryParameter` field names the control used by the stock
source dry mixer, as described under [effects](machines/effect.md#effects).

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
  [Shift row](machines/synth.md#a-synths-shift-row) keeps it in up to 24 regions that point at
  no sample.

A synthesis drum kit without `padMix` may store exactly 24 sample-free pad records instead of empty
`regions`: `model` is `"fm slap"` (the stored-pad marker), `params` holds four packed
Q15 words, and optional `playmode` selects a stock choke/play mode. Optional `hikey`
is the canonical key 53..76 in pad order. No other fields or sample paths are
accepted. Keep track parameters neutral to edit saved pad controls freely.
A `padMix` kit's shipped presets keep empty `regions`: its keys' records also
carry each key's level and pad word (`gain` and `random`, as
[synthesis drum kits](machines/drum.md#synthesis-drum-kits) describes for presets saved on the OP-XY), and the
SDK does not check those fields in a shipped preset yet. Presets the user saves
and loads on the OP-XY keep them as before.

#### Own samples

A sample engine forking the sampler (`"base": "sampler"`) can ship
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
| `sample` | Engine 63..255 | Its base's: the stock sampler's or drum sampler's. An [own screen](machines/sample-engine.md#own-screen): its own, 82..255 |
| `effect` | Effect 1, 8, 11, 21, 23..28 or 34..62 | The stock FX screen, or its own, 82..255 |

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

Generated adapters check record/name ownership and screen readiness before
catalog admission; the packager authenticates firmware and constrains writes.
See [native builds](build.md). Generated instrument presets use polyphonic
voice mode.

Arbitrary external-engine loading is not implemented: a machine reaches the
firmware through the collection, from the [catalog](catalog.md) or as a folder
passed to a build with `--machine`.
