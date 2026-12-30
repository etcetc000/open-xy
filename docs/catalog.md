# Catalog

Set `sdk` in `machine.json` per machine. A range such as `^2.0` selects
the new interface. Machines that specify an existing 1.x minor can share
the same collection. Check [feature stability and experimental opt-ins](features.md)
and [migration steps](migration/v1-to-v2.md) before submitting. Local platform
extensions cannot enter a catalog build.

## SDK 2 transition

Use the date of the stable SDK 2.0 release for both deadlines. A beta or
release candidate does not start the clock.

| When | Catalog policy |
| --- | --- |
| Beta through release | SDK 1.x receives fixes only. Test the existing pins and a mixed collection. |
| Three months after release | New or updated submissions must target SDK 2.x. Existing pins still build. |
| Six months after release | End SDK 1.x support after maintainers migrate the remaining published machines. |

Before the cutoff, identify each remaining 1.x machine and contact its
maintainer. Follow the [migration guide](migration/v1-to-v2.md) for each
port. Verify its saved controls, projects, presets, sound, display and CPU
results before changing a pin. If a published machine still needs a port,
keep the compatibility layer and report the blocker before removing support.


Machines published from their own repositories reach the Open-XY builder
through `catalog/machines/` (see [2op FM](../catalog/machines/fm2op.json)). The catalog pins
one tagged commit of each; nothing is copied into this repository. Each
machine's ID is held for good, so no two machines ever share one. Engine,
effect and page numbers are not the catalog's: each firmware's
[layout](rules.md#identity) gives them. Authors follow the
[submission workflow below](#submit-a-machine).

## Entries

Use one file for each ID. For example, put the entry for `mymachine` in
`catalog/machines/mymachine.json`. The file contains one JSON object.
Use the same ID in the filename and the object. Two submissions for different
IDs can merge independently. CI checks all entries together.
Windows reserves the filenames for `con`, `prn`, `aux`, `nul`, `com1` through
`com9` and `lpt1` through `lpt9`. Use a different ID on all platforms.

Leave `catalog/initial-order.json` unchanged. It preserves the build order of
the original entries. New entries follow them in ID order. Keep retired IDs
in their files. When the target branch still uses the combined files, follow
the submission instructions on that branch.


For a new [Aux controller](machines/track-control.md), use the same `controller` kind in both manifests.
Keep the synth CPU sweep for the underlying engine. It does not measure GUI control work.
A published ID keeps its kind with one exception. A published SDK 1.x Aux
synth can move to an SDK 2.x controller. Keep the same repository, maintainer,
ID, Aux assignment, saved byte count and saved controls. The catalog checks
both pinned sources. Test old and new project saves in both directions.
The catalog cannot check the meaning of custom bytes. An SDK 1.x Aux synth
can also keep `synth` in both files.

```json
{"id": "mymachine", "kind": "synth", "maintainer": "your-github-name", "status": "reserved"}
```

| Field | Contract |
| --- | --- |
| `id`, `kind` | As in the machine's `definition.json` and `machine.json` ([identity rules](rules.md#identity)) |
| `maintainer` | The GitHub user who maintains it |
| `status` | `reserved`: the ID is held for a machine being written. `draft`: its release is pinned for review but not built into kits or firmware. `published`: built from its release. `retired`: no longer built; its ID stays held |
| `repository`, `tag`, `commit`, `path` | A draft or published machine's release: `https://github.com/<owner>/<repo>`, the tag, its full commit SHA, and the machine's folder in the repository (`.` at the root). A retired entry may keep them |
| `keywords` | One to five words from the [keyword list](#keywords) that people can filter the builder's machine list by. A new or updated draft or published machine lists at least one; an entry from before keywords keeps none until it changes. Machines only, not extensions |

### Keywords

`keywords` describe a machine for browsing; they are not its release `tag`. They
come from one list, `KEYWORDS` in [`tooling/catalog.py`](../tooling/catalog.py),
which `builder/core.mjs` repeats (a test compares them):

| Keyword | A machine that |
| --- | --- |
| `additive` | builds its sound from summed partials |
| `ambient` | suits slow, atmospheric textures |
| `analog` | sounds like analogue subtractive synthesis: detuned oscillators, filters, drift |
| `bass` | is made for bass lines |
| `bell` | rings with bell, chime or metallic tones |
| `chord` | plays or stacks chords from one key |
| `delay` | repeats the sound in time: echo, ping-pong, tape delay |
| `drone` | sustains or carries notes across others |
| `emulation` | recreates a specific instrument, module or effect, or is openly modelled after one ("after X") |
| `experimental` | follows an unusual model or idea more than a familiar instrument |
| `fm` | uses frequency or phase modulation between oscillators |
| `granular` | plays grains of sound |
| `lofi` | adds deliberate grit: tape wear, low bit depth, noise |
| `modulation` | is chorus, phaser, ring modulation or another modulation effect |
| `noise` | uses noise as a main source |
| `pad` | suits long, evolving pads |
| `percussion` | is struck or made for drums and hits |
| `physical` | models a physical object: strings, plates, resonators |
| `pluck` | plays short, plucked notes |
| `reverb` | adds space: spring, plate, room or diffusion |
| `vocal` | uses formants, vowels or voices |

Keywords are the catalog maintainer's call, as names are: a pull request can
propose them, and review decides. A change to keywords alone is not an update:
`catalog check --base` asks no new `cpu` record for it, and
`catalog test --changed-from` does not test it again, so review is its only check.
That also holds for keywords changed on someone else's entry.

To propose a word the list lacks (such as `filter`, `distortion` or `stereo`),
open a pull request against `staging` that adds it to both lists and to the table
above, and to the entries of the machines it fits. A word is added only when it
describes several machines and no listed word already does.

Note players carry no audio-render CPU record; their note transforms are not
covered by the profiler.

New or changed draft/published instrument/effect entries require a `cpu` record generated
from [hardware profiling](profiling.md), for synths, drum kits, sample engines and effects,
including average cost and the worst observed block peak. A synth's control
sweep reports both, which may occur at different settings. Average or peak results above the recommended
3.5% each of the block budget are accepted with a warning; clipped peaks cannot be
published as exact measurements. That guide owns
the field schema, workloads and contributor commands. Unchanged legacy entries
may remain without a record until their next update; measurements are never
backfilled with host estimates.

The builder labels a machine **CPU-high** when its reported worst case is above
4.5% of an audio block (`HIGH_PERCENT` in
[`tooling/cpu_measurement.py`](../tooling/cpu_measurement.py), which
`builder/core.mjs` repeats as `CPU_HIGH_PERCENT`). The worst case is the record's
`peak_percent`, or its `block_percent` average when it reports no peak, and for a
synth with a [track stage](machines/synth.md#track-stage) that figure plus its stage's
(`stage_peak_percent`, or `stage_percent`): one voice and its track's stage; the
label immediately explains on hover or keyboard focus that higher CPU usage may reduce the number of simultaneous voices. A drum kit is judged by its
worst single sound, never its whole-kit, choke or ceiling runs: its
`voice_peak_percent`, the worst block of its single-voice runs, or, in a record
without one, its `block_percent`, the heaviest single voice's average
([profiling](profiling.md)). Its `peak_percent` includes whole-kit runs at full
polyphony and is not used. `profile report` writes `voice_peak_percent`; a kit
measured before it has none until it is measured again. The label is derived from
the `cpu` record, never written in an entry, and `catalog check` notes it for the
entries it reviews.

IDs are unique across the catalog. Open-XY's own machines are entries like
any other, published from the [core machines](https://github.com/etcetc000/open-xy-core-machines).

[Firmware extensions](extensions.md) have a catalog of their own,
`catalog/extensions/<id>.json`, in the same format: `kind` is
`extension`, and `path` is the extension's folder. The `cpu` field belongs to
the machine catalog. Include hardware timing evidence in the pull request
for an extension that runs on the audio path. Extension IDs are unique among
extensions. Submit an entry with a pull request that changes only this file.
`sdk.py catalog check`, `fetch` and `test` cover both catalogs, and `fetch` writes
both into the collection. When more than one extension supplies `multi_lfo`,
catalog checks build a separate selection for each provider. Every selection
includes the other extensions. Choose one LFO provider for a device build.

The builder's machine details panel links to the catalog's maintainer profile,
repository and source at the pinned release commit. Community machines also
show a short notice about support and possible instability or unexpected audio.

## Encrypted site bundles

A site can list machines it does not publish: the builder shows them in a
section of their own on its machines page, greyed out and not selectable, under
one banner naming the file that unlocks them. Once someone drops that file on
the section (or chooses it there), the machines become ordinary machines of the
site: they can be part of any
selection, and the builder numbers, links and places them exactly as it does
the site's own (on-chip loader plans and hot code included). Nothing is built
per selection in advance.

**This is an ownership check, not DRM.** Anyone holding the unlock file can
unlock the machines. Once unlocked, they exist in that browser's memory and
someone determined can copy them out. Use it to ask for the file, not to
protect secrets. The listing (machine names, kinds and descriptions) is public.

### Make a bundle

A bundle is made against one site kit. Export the site's kit as usual, then a
second kit with the same collection, extensions and settings and the bundle's
machines added after the site's, and seal what the second adds:

```sh
python -m tooling.site_bundle seal --site <site>/kit.json --combined <combined>/kit.json --unlock <unlock-file> --label "your license file" --name extra-machines --out <folder>
```

`seal` refuses unless the site kit with the bundle spliced in is exactly the
combined kit (only the record of which machines each package linked may
differ). The bundle may only add: its machines, and what the SDK builds for
them alone, which a selection links only with one of them selected: service
units (each tagged with its service, for a service only its machines turn on),
arithmetic runtime members, the stock addresses those name and the fallbacks
for their entry points. A runtime member or stock address may not use a name
the site already defines, imports or resolves through a fallback. The SDK's shared
units, hot-code plan, extensions and every site machine's entry, objects and
on-chip loader plan must be the site's own. A selection with bundle machines
therefore links as a native build (`sdk.py build`) of the combined collection
does.

A machine that changes an SDK object the site already has cannot go in a
bundle, and a site change that makes the site build such an object needs every
affected bundle resealed. For example, a note player declaring
[`projectStateBytes`](machines/player.md#more-room) or [`stateExtraBytes`](machines/player.md#extra-state) changes the shared `player_project`
object. A bundle with one seals only against a site without a `projectState`
player, and adding such a player to the site means resealing the bundle.

It writes `<name>.json` and prints the entry for `catalog/bundles.json`, which
lists each bundle for the site releases that take it (at most 16 per release):

```json
{"schema": 1, "features": [], "reserved": [], "bundles": [{"url": "bundles/extra-machines.json", "sha256": "<64 hex digits>", "release": "0.0.8"}]}
```

`sdk.py release --bundles <folder>` publishes each listed file at its `url`
beside the site; the builder fetches it from there and checks its SHA-256. A
missing or changed file, or one whose required site parts this release
changed, is left out. The
list in this repository is empty, and a site that reserves no numbers and lists
no bundles exports the kit it did before.

**A bundle requires only what its machines rely on.** Its listing names those
parts of the site kit, and the builder offers the bundle only while the site
kit holds each of them unchanged:

- the kit format, the profile (the ABI, stock OS, stock addresses and services)
  and the fixed numbers;
- by SHA-256, every SDK object except arithmetic runtime members and the boot
  label, whose text is the release version (any unit may be linked beside a
  bundle machine, and many read every selected machine's records), the runtime members any of these or the bundle's objects call, at
  any depth, and every object a builder setting links in place of one of them
  (each unit capability's values and each switch's units);
- the stock addresses and service fallbacks those names resolve to;
- the numbers the site reserves for its machines.

It also names what the bundle adds, which the site must not hold: its machines'
IDs and prefixes, its objects, its units' services and the kinds or features
that turn them on, the names its runtime members define, its stock addresses,
fallbacks and on-chip loader keys. A runtime member the site holds byte for
byte is the site's. A site kit meeting all of this takes the bundle's splice,
so a bundle the builder offers never fails to splice after unlocking.

A later release that adds machines or SDK objects, rebuilds a runtime member no
bundle machine calls, or changes its version or a setting that rebuilds no SDK
object takes the same bundle: list it again with that release. One that
changes a required part, or comes to hold what the bundle adds, needs the
bundle sealed again. That includes most releases that add or update an
extension, turn on a service no earlier machine used, or start offering hot
code: the extension and master-filter collection units, the startup unit and
(with hot code) every SDK unit are built from the site's roster, so their
objects change. To see which, before listing it:

```sh
python -m tooling.site_bundle check --site <later-site>/kit.json --bundle <name>.json
```

`--title` names the bundle (by default, its machines' names). `--tag` gives it
a short tag, at most 16 characters, which the builder shows on each of its
machines' cards and on the bundle's source filter (by default, the title). A
`catalog/bundles.json` entry may carry its own `"tag"`, which the builder shows
in place of the listing's, without sealing the bundle again. `--salt` takes an
earlier bundle's `unlock.salt` (base64): sealing the next release's bundle with
the same salt, label and file lets every browser that unlocked the earlier one
open it without the file. `--help-step`, repeated in order, lists up to 8
steps (each up to 300 printable characters) on how to get the unlock file. The
builder shows them as plain text under "How do I get this?", open under the
bundle's section heading and folded beside its side-panel drop target, with only
`https://` URLs as links:

```sh
python -m tooling.site_bundle seal ... --help-step "Sign in at https://example.com/account." --help-step "Download your license file from your account page."
```

Without it, the builder shows no help. `seal` reads the unlock file once to take its SHA-256
and never copies the file or its digest. Sealing runs in Python without
packages, at about half a megabyte a second.

**Several builds of the unlock file.** The same unlock file can exist in more
than one build (two devices on the same version holding different files, for
example). Give `--unlock` once for each accepted build, up to 16: any one of
them unlocks the bundle, and nothing in the listing says which files they are.

```sh
python -m tooling.site_bundle seal ... --unlock <first-build> --unlock <second-build> --salt <earlier salt>
```

With the earlier bundle's salt, a browser that kept the unlock of a bundle
sealed to one of those files opens this one without the file.

### Bundles of machine files

A site whose OS loads machines from files (a [loader base](builder.md),
`sdk.py kit --loader-base --packages <folder>`) takes a bundle of those files
instead. Package the bundle's machines as the site's (`index.json` and one
`<id>.xymod` each, `tooling/native/loaded.py` `package_machines`) into a folder
of their own, and seal that folder in place of a combined kit:

```sh
python -m tooling.site_bundle seal --site <site>/kit.json --packages <folder> --unlock <unlock-file> --label "your license file" --name extra-machines --out <folder>
```

The payload holds each machine's package index entry, without its `content`
list and `crc32` (the file gives them), `source` or `origin`, and its file. Once unlocked, the files
are the site's own packages: the builder lists them, selects, sizes and
numbers them, writes them into the ZIP and sends them over USB as it does the
files the site publishes, taking their bytes from the unlocked bundle instead
of fetching `packages/`. **Forget unlock** takes them away again. A bundle
holds machines only, not extensions.

A folder with [preview files](loadable.md#browser-previews) seals them too,
each beside its machine's file, as `opxy-site-bundle/5`: the builder shows
an unlocked machine's screen and plays it from the bundle's copy, checked
against its listing's SHA-256, and never asks the site for it. A folder
without previews seals `opxy-site-bundle/4`; a format-4 entry listing a
preview the bundle does not hold opens without one. A folder with a
[grayscale design's own file](loadable.md#a-grayscale-design-with-its-own-display-code)
seals `opxy-site-bundle/6`: that file and its preview ride with the machine's as
`grayscale`, and the builder installs and shows them from the bundle in
grayscale.

Nothing of a bundle of files is linked into the site's OS, so it does not
depend on the site kit's objects. Its listing requires a site kit whose loader
is for the same device and package format, of the same interface major and a
minor at least the highest its files were built for, offering every capability
a file `needs`; the numbers the site reserves for its machines, unchanged; and
none of its IDs a site machine, extension, package or fixed number. Any later
release that still meets this opens the same bundle: list it again. `check`
says whether one does. `--site` names the release the printed entry is for,
and `seal` refuses a site that does not take the bundle.

Its machines can have [generated content](#generated-content) too, with the
same spec, `--generated` and `--folder`, but `data` and `fields` only, and
`fields` of `artwork` and `presets`. Give `package_machines` `places=True`: it
then writes each machine's `<id>.places.json` beside its file (its parts' data
symbols, where its artwork's fragment sits in its display file and its own
presets' names), which `seal` reads from the folder. `seal` refuses a data
rule that matches no symbol in the record (a table in code or on-chip memory,
or one without a size, is not in it), a record whose presets are not those in
the file, a machine with aux presets, a field with nothing in the file, and
a file that leaves out fewer than 16 bytes in all, which its SHA-256 would give
away. The record names
content, so it stays with you; the files are the same with or without it. What
`seal` leaves out of a file, as zeros:

- each named data symbol's bytes, in any part, unless a fix-up writes into it;
- for `artwork`, the fragment of the machine's display file that is its
  artwork (the generated `artwork` value's UTF-8 bytes);
- for `presets`, each of its own presets' file, its name in that file's path
  and in the manifest's `content` list, and, with its own `default`, the
  manifest's `default_params`. The generated `presets` value is an object of
  presets by name, each as the file holds it; the file's bytes are Python's
  `json.dumps(preset, indent=2)` and a newline, so `seal` refuses a preset
  holding a fraction or an integer key, which a browser writes otherwise;
- the same bytes anywhere else in the file (parts of at least 8 bytes, not all
  zeros);
- the CRC-32 in `SUMS` of each section holding any of these, and the head's;
- in its preview file, the artwork, and each of these parts (at least 8 bytes,
  not all zeros) wherever its bytes are in the preview's module or, as JSON
  writes them, in its text; its grayscale design with `fields` of
  `grayscaleArtwork`; then the module's SHA-256, the artwork's and the
  design's. `seal` refuses a preview whose artwork is not the file's, one
  holding a grayscale design of generated artwork that the folder does not
  make, and one leaving out fewer than 16 bytes. Every data part must be found
  whole in the module: where one is not, the preview is sealed without its
  module (its picture still shows) and `seal` names the machine and parts.

The payload records each place (machine, file offset and size, and what the
generator makes there) and no digest of a part: at unlock the builder runs the
generator, puts every place back (each must still hold zeros), computes the
CRC-32s and digests, and then requires the whole file's SHA-256 (and its
preview's) to be its index entry's;
one wrong file unlocks nothing. The made files, not the folder's, are kept in
this browser's IndexedDB by that SHA-256, as made parts are below. Sizes stay
as they are: each place's size is in the record anyway.

To see what of the generated content a sealed bundle still holds, run
`python -m tooling.site_bundle leftovers --bundle <bundle> --unlock <unlock-file> --packages <folder>`
where you sealed it. It lists every run of 8 or more bytes of each left-out
part found in the sealed files, preview files and preview modules or the rest
of the payload, also as JSON text, and as the
presets' integers in int16, int32 and float32, longest first. Short runs of
JSON keys and SVG attribute names are expected.

### Generated content

A bundle can leave parts of its machines out of its payload and have the builder
make them again at unlock, from files the person already has: they choose a
folder instead of one file, and a generator the payload carries makes the parts
from files in it. The payload then holds the code that makes those parts, not
the parts. Two kinds of part can be left out:

- **data symbols**: the bytes of named data symbols (`OBJECT` symbols of
  read-only or initialized data) in the machines' objects, larger-memory layout
  units and grayscale designs' own units. They are zeroed in the payload; the same bytes found in a machine's
  preview Wasm (symbols of at least 8 bytes) are zeroed there too. A symbol a
  relocation writes into cannot be left out;
- **fields** of the machines' kit entries: `artwork`, `presets` and
  `grayscaleArtwork`.

Nothing else changes: machine code compiles exactly as before, and the objects
the builder links after filling are the sealed ones byte for byte. A machine whose
[grayscale design carries its own display headers](display.md#a-grayscale-design-with-its-own-display-headers)
carries both sets of units in the payload. They keep their bytes there unless the spec's
`grayscaleData` names their symbols too; the generator then makes those as the design's
(each such `wanted.data` entry has `look: "grayscale"`, and the generator returns them under
`grayscale.data`). Its grayscale artwork may be generated like its artwork. Describe
the parts in a spec file and give the folder holding the unlock file and every
file the generator reads:

```json
{"generator": "generator.mjs", "key": "upgrade/license.bin",
 "files": ["content/screens/main.svg", "content/tables.bin"],
 "data": {"<machine>": ["<regular expression matching whole symbol names>"]},
 "grayscaleData": {"<machine>": ["<the same, for its grayscale design's own units>"]},
 "fields": {"<machine>": ["artwork", "presets"]}}
```

```sh
python -m tooling.site_bundle seal ... --unlock <folder>/upgrade/license.bin --generated spec.json --folder <folder>
```

For several builds of the unlock file, give one `--folder` per `--unlock`,
each holding one of those files at `key`; a folder file may differ between
them (each path pins every distinct SHA-256 its folders hold), but the
generator must make the same parts from each, as every part is pinned by its
own SHA-256. `--unlock-version <path>` names a small text file in the folder
whose first line is the unlock file's version: when the chosen folder's file
opens none of the wrapped keys, the builder says "The `<file name>` in this
folder is not one these machines support yet (version `<first line>`). These
machines accept `<label>`. If the device runs another version, update it, copy
the folder over again and choose it here; if not, please report it." (without
the version when that file is missing, over 4 KiB or has no printable text; at
most 80 characters of it are shown). When the accepted builds share one
version, naming it in `--label` lets that message and the unlock target say
which version to update to.

`seal` reads the files at `key` and in `files` from the folder (names matched
without regard to case), refuses a key file that is not the unlock file, and
refuses what the builder would refuse (a file over 64 MiB, over 256 MiB
together, two left-out symbols whose bytes overlap, a field integer beyond
2^53 - 1), and pins each file's SHA-256 in the payload with the generator's source, each
left-out part's place (object, symbol, file offset and size, or preview offset)
and each part's SHA-256 (of the bytes, or of the field as canonical JSON).
The listing names only the key file's path (`unlock.folder`) and, optionally,
the version file's (`unlock.version`), so the builder knows what to look for
before it can decrypt.

**The generator** is one self-contained ES module (no imports, at most 4 MiB)
whose default export the builder calls in a module worker:

```js
export default async function generate({files, wanted}) {
  // files: Map of each path in the spec's "files" to its bytes (Uint8Array).
  // wanted: {data: [{machine, symbol, size}], fields: [{machine, field}]}.
  return {data: {[machine]: {[symbol]: bytes}}, fields: {[machine]: {[field]: value}}};
}
```

It runs in a module worker from a `blob:` URL (the site) or a `data:` URL (the
single-file builder), so the page stays responsive; one that has not answered
in 120 seconds is stopped, and nothing is unlocked. Its input and result pass
by structured clone. It is pinned by the bundle: the site lists the bundle file by its
SHA-256, and the cipher's tag covers the payload. A field's value holds only
strings, integers (within 2^53 - 1), booleans, null, lists and objects.

**At unlock** the builder:

1. finds the listed key path in the chosen folder: in the folder itself, else
   in one of its folders, else one level further down (so a parent of the
   copied tree works), names matched without regard to case. The first level
   that holds it wins and must hold it once; deeper levels are not looked at,
   so a copy with many folders of its own is found at once. At most 4096
   folders are looked through at a level; with more, the builder asks for a
   folder nearer the copy. A dropped folder, one chosen with the file dialog
   and `tools/check_site_bundle_folder.mjs` share this rule and its limits.
   A folder dropped on the
   page is listed only on the way to the files it needs; a folder chosen with
   the file dialog gives the page every file name in it, but only the files the
   payload names are read;
2. derives the key from that file and opens the payload as usual (a file that
   opens none of the wrapped keys is a build the bundle does not accept, which
   the builder says, with the version file's text when the listing names one);
3. reads the payload's files and refuses, naming them, any that are missing or
   whose SHA-256 is none of those pinned (a device on another version);
4. runs the generator and checks every part it makes against its SHA-256: one
   wrong part unlocks nothing;
5. puts the parts back, checking each place still holds zeros (symbols with
   the same bytes that share one place in a preview fill it once), and splices the
   payload; `openKit` then checks every object's own SHA-256 as for any kit.

The made parts, never the folder's files, are kept in this browser's
IndexedDB by SHA-256 (at most 4096 parts and 64 MiB, the oldest dropped
first), so a kept unlock opens the bundle on the next visit without the folder.
If they are gone, the bundle stays locked and the builder asks for the folder
again. Which parts each kept unlock uses is stored beside the keys, per
bundle, before the parts are kept; if the browser cannot store it, the unlock
lasts only until the page reloads, and the builder says so. **Forget unlock**
removes the key at once and again after any unlock already under way, then the
parts no other bundle's list names, whether or not that bundle opened on this
visit. Each visit drops lists whose key is gone (after ten minutes, so an
unlock under way in another tab keeps its own) and the parts no list names. Dropping only the unlock
file opens such a bundle only while the made parts are kept.

### Site features

A few SDK features are built into shared units for a whole collection as soon as
one machine uses them. A site builds those units for its bundles' machines by
declaring the features in `catalog/bundles.json` `"features"`:

| Feature | Shared units |
|---|---|
| `kit_controls` | The drum units' calls into the [drum-kit controls](api.md) (`OPXY_KIT_CONTROLS`) |
| `model_edit` | The shared drum editor's call into a kit's model editor (`OPXY_MODEL_EDIT`) |
| `control_interaction` | `synth_controls` with the last control touched captured (`opxy/ui/ControlInteraction.hpp`) |

Each is a declared opt-in, and a selection without a machine using it behaves
exactly as in a collection with such a machine:

- `kit_controls`: the drum units' calls resolve to the link-time stub
  (`kit_absent`), so they do what stock does.
- `model_edit`: the shared drum editor looks a kit up in the table of model
  editors, which is empty, so it edits as stock does.
- `control_interaction`: `synth_controls` always records the last control
  touched; nothing reads it without such a synth.

The repository's tests compile each feature's units in their "on" form but do
not link them. The site export's link check covers it in part: it links every
subset of the site's official machines, each other machine added to them all,
and the package's own selection. If every official machine uses a feature, no
selection it checks lacks a user of that feature.

With an empty list a site builds as before, byte for byte. With a feature on,
every image the site builds changes once, in GUI paths only (the drum units'
edit and key handling, the GUI tick, a synth's control turn, the played-pad
snapshot of played drum pads, and the step locks' note-start pad payload of
`padMix` kits, which runs on every drum hit); that cost is unmeasured.

**The list applies to every build from this checkout**, not only the site's:
`sdk.py build`, `compile` and personal kits all read `catalog/bundles.json`. That
keeps a native build of a collection identical to the site's links of it. A fork
that declares features changes its own builds in the same GUI paths.

### Reserved machine numbers

Projects store machine numbers, so a bundle's machines need numbers no site
machine will ever take. `catalog/bundles.json` `"reserved"` lists them, each
naming its machine by the first 16 hex digits of the SHA-256 of its ID:

```json
{"machine": "<16 hex digits>", "numbers": {"engine": 250, "page": 250}}
```

Reserved numbers are held like [fixed numbers](rules.md#identity): in every build,
native or in the builder, whether or not it holds the machine. The machine whose
ID they name takes them; every other machine is numbered around them. A layout
comes first, since projects store its numbers: a reservation yields to a layout
that lists its machine, or that gives one of its numbers to another machine
that keeps it there (a layout from before the reservation). That machine keeps the number, and the
reserved machine is numbered in that layout like any other, asking for its
reserved numbers where they are still free. A bundle's machines take their
numbers when the builder links them, so a bundle needs no change for this.
Reserve numbers no layout has given out yet; `reserve` picks the highest free number of each pool, none of
them held by a fixed number, an earlier reservation or the site's collection:

```sh
python -m tooling.site_bundle reserve --collection local/catalog/collection.json --machine <bundle-machine> --machine <another>
```

Whether an earlier site release's layouts gave one out is the site's to check.
The site kit lists the reservations (`kit.reserved`); a bundle requires those of
its own machines.

### Format

A bundle is one JSON document, identified as `opxy-site-bundle/3`, or
`opxy-site-bundle/4` for a [bundle of machine files](#bundles-of-machine-files),
`opxy-site-bundle/5` for one with preview files and `opxy-site-bundle/6` for
one with a grayscale design's own file.
A builder also opens the second format (no wrapped keys: the payload sealed
under the unlock file's key itself) and refuses earlier ones:

| Key | Meaning |
|---|---|
| `requires` | What its payload relies on in the site kit (`tooling.site_bundle.requirements`): `kit` (the kit format), `profile` (the SHA-256 of the kit's `profileSource`), `fixed`, `objects` (SDK object name to SHA-256), `alternatives` (`units/<capability>/<value>/<object>` or `switch/<capability>/<object>` to SHA-256), `definitions` (stock address name to value), `serviceFallbacks` (service to entry point to fallback) and `reserved` (reserved machine name to numbers); `absent` (`ids`, `prefixes`, `objects`, `services`, `traits`, `names`, `fallbacks` and, with plans, `l2`: what the site must not hold) and `runtime` (each runtime member it carries: `sha256` and the `names` it defines). A site kit lacking any required part, holding one changed, or holding what is absent leaves the bundle out. Numbers are integers, written without fraction or exponent |
| `requires` (formats 4 and 5) | `device`, `format` (the package format), `interface` (the highest its files were built for), `needs` (every capability its files need), `reserved` and `ids` (its machines, none of which the site may hold) |
| `title` | The bundle's name, up to 80 characters |
| `machines` | Its machines' `id`, `name`, `kind`, `description` and builder `title` where one has it, which the builder lists before unlocking. At most 64 |
| `unlock` | `kind` `"file-sha256"`, the `label` of the file that unlocks it (up to 160 characters), the key `salt` (base64) and, optionally, `help`: 1 to 8 steps of up to 300 printable characters each on how to get that file, shown as text with `https://` URLs as links, `folder`: for a bundle with [generated content](#generated-content), the unlock file's path in the folder the builder asks for, and, beside it, `version`: the path there of a file naming the unlock file's version. `wraps`: the content key wrapped for each accepted unlock file, 1 to 16 distinct base64 strings of 60 bytes (a 12-byte IV, the 32-byte key sealed with AES-256-GCM, the 16-byte tag), in sorted order. Bundles without `help`, `folder` or `version` load as before |
| `cipher` | `"AES-256-GCM"` |
| `iv` | The 12-byte AES-GCM IV (base64) |
| `payload` (formats 4 and 5) | Encrypted as below: `packages`, each machine's index entry without `content`, `crc32` and `source`, its file's bytes (base64) and in format 5 its `preview` file's where it has one, and, with generated content, `generated`: the generator's source, the folder `files` with their SHA-256 and the left-out `places` |
| `payload` | What the combined kit adds, encrypted, followed by the 16-byte tag (base64): the machines' kit entries, their objects and larger-memory layout units, their grayscale designs' own units, their on-chip loader plans and table verdicts, their notices, the SDK's additions for them (service units and runtime members at their place in the link order, counted from the first SDK object, stock addresses, fallbacks) and, with generated content, `generated`: the generator's source, the folder `files` it reads with their SHA-256, and the left-out `data` symbols, `previews` places and `fields` with theirs |

The payload is sealed under a random 32-byte content key, drawn anew at each
seal. Each unlock file's key is HKDF-SHA-256 with the file's SHA-256 as input
key material, the salt, and `opxy-site-bundle/1` as info (unchanged since the
first format, so kept keys still open a bundle sealed again with the same salt
and one of the same files); it wraps the content key with no additional data.
The listing holds nothing derived from the files but the wrapped keys, which
say neither the files nor their digests. Every key except `iv` and
`payload`, as canonical JSON (sorted keys, no spaces), is the payload's
additional data, so the wrapped keys are covered too. The browser derives the
key, unwraps and decrypts with WebCrypto only.
A wrong file, a changed payload and a changed listing all fail a tag, and the
builder says "This file does not unlock these machines."

### In the browser

On unlock, the builder adds the machines after the site's, their objects
before the SDK's, and their plans, verdicts and notices to the site kit's, as
`tooling.site_bundle.splice` does; nothing of the site's is replaced. It then
checks the whole kit as it checks any site kit.

**An unlock is kept in this browser.** The builder stores the unlock file's 32-byte
key (never the unlock file, its digest or the machines) in local storage, by its
salt, and opens the bundle with it on the next visit; a later release's bundle
sealed with the same salt opens with it too. At most 16 keys are kept. A kept
key the cipher refuses (the bundle was sealed again to another file with the
same salt) is dropped, and the builder says to drop the file again. Any other
failure to open the bundle (a payload this builder cannot read) keeps the key
and shows the error; a bundle file that cannot be fetched is listed as left
out, and its key is kept too. **Forget unlock** removes the
key and locks the machines again. Keys are kept by salt, so it also removes the
kept key of every other bundle sealed with the same salt: such a bundle stays
unlocked until the page reloads, then shows locked until its file is dropped
again. While a key is kept, anyone using this
browser profile can build with the machines. In an incognito window, or where
the browser blocks storage, nothing is kept: drop the file again after each
reload.

## Commands

| Command | Does |
| --- | --- |
| `python sdk.py catalog check [--base <ref>] [--allow-control-changes]` | Validates the catalog. With `--base`, also against an earlier catalog: every entry stays, with its kind, and its status only moves forward, except published back to draft; a published machine whose commit moved is fetched at both commits and its [controls compared](#controls); and each new or moved synth release, and each new or changed sweep record's release, is fetched to check that it has [stage fields](profiling.md#add-the-catalog-field) exactly when the release declares a track stage |
| `python sdk.py catalog fetch [--tags] [--prune] [--repositories <folder>]` | Fetches every published machine at exactly its commit into `local/catalog/`, checks it matches its entry and writes `local/catalog/collection.json`: every published machine, in catalog order. Repositories are read side by side, and a failed network read is tried twice more; each read gives up after 3 minutes without an answer (or 30 s below 1 KB/s) and is not tried again, stopping every process it started (a lock it left is removed once older than any command lives), and every git command of a fetch finishes within 20 minutes of that fetch's start (each `fetch` run, and each machine `catalog check` fetches) (`OPXY_CATALOG_FETCH_DEADLINE`, seconds). `--tags` also confirms each tag still names its commit (one listing per repository); `--prune` then deletes fetched folders the catalog no longer pins; `--repositories` (or `OPXY_CATALOG_REPOSITORIES`) keeps each repository in that folder between fetches, so a pinned commit crosses the network only when that folder lacks it, and every folder is made from it and checked as before (`catalog check` does not use it) |
| `python sdk.py catalog test [--tags] [--repositories <folder>] [--changed-from <revision>] [--jobs <n>] [--no-cpu] [--keep-going] [--report <file>]` | Fetches (as `fetch`), then runs [`sdk.py test`](first-machine.md#what-you-own) on every published machine. `--changed-from` tests only the entries that differ from the catalog at that git revision, as CI does for a pull request that changes only the catalog; `--jobs` checks several folders at once; `--keep-going` checks every entry even after one fails, then fails if any did; `--report` writes each entry's result to a JSON file ([canary](#catalog-canary)) |
| `python sdk.py catalog package --out <folder> [--cache <dir>] [--tags] [--id <id>]` | Builds and verifies a standalone format-4 `<id>.xymod` (with `CONT` artwork and presets) for every published machine of a kind the loader loads that can be a file, naming the others and why (or for each `--id`, where one that can't is an error), without stock files, and writes `<folder>/index.json` ([machine files](loadable.md#standalone-catalog-packages)) |

A fetched folder that changed is refused; delete it to fetch again. Pass the
collection to any build command:

```sh
python sdk.py compile --collection local/catalog/collection.json --out <folder>
```

### Catalog canary

The `Catalog canary` workflow checks every published machine and extension
against `staging` each night and on demand. It runs `catalog test --keep-going
--report` and a firmware compile with all of them, and publishes a pass/fail
matrix in the run summary and as the `catalog-canary-report` artifact. A
release needs a passing canary on the commit it ships.

Owners of [encrypted site bundles](#encrypted-site-bundles) run the same check
on their private machines for each release candidate and report the result on
the release pull request:

```sh
python sdk.py test --machine <folder> [--machine <folder> ...] --keep-going --report canary.json --firmware
```

Check the exit code and the report's overall `status`. The `passed` and
`failed` counts cover individual folders. With `--firmware`, the separate
`firmware` result is `pass`, `fail` or `skipped` (a folder failed first).
The report also records the selected module memory. The default is
`standard`. For a bundle built with the browser's experimental expanded
memory, add `--memory expanded` to the command above. This layout reduces
the stock application heap. For one built with full memory, add `--memory full`.

A failed fetch counts as a failed folder. A partial fetch never writes a
collection.

## Submit a machine

1. **Develop in your own repository.** Use `sdk.py new --repository` as described
   in [Your first machine](first-machine.md); the
   [core machines](https://github.com/etcetc000/open-xy-core-machines) are the worked
   examples. A root-level machine uses catalog `path: "."`; a machine in a
   multi-machine repository uses its folder, such as `machines/myid`.
2. **Reserve the ID when you intend to publish.** Open a catalog-only PR against
   `main` (see step 6) with an unused ID and `reserved` entry as above. Your personal
   builds need no reservation. The ID is saved in presets and held for good; engine,
   effect and page numbers are assigned by each build's layout.
3. **Check and audition.** Run `sdk.py test --machine <folder>` and the native
   compile (`test --firmware` with the pinned tools). Extend the machine's own
   sound tests, keep CI green, and provide a description and redistribution
   licence, including any vendored licences. Keep within the shared memory
   budget printed by the build. Host CPU estimates guide development.
4. **Commit and measure on hardware.** Follow [hardware profiling](profiling.md)
   for the exact machine revision: build with profiling enabled, install when
   authorized, confirm reboot, collect a run ([one is enough](profiling.md#collect-a-run)), and publish the generated
   readout. Keep all firmware outside every checkout. A maintainer can run this
   for authors without an XY. A reserved entry can stay reserved while hardware
   evidence is pending; `draft` and `published` submissions both need it.
5. **Tag the measured commit and submit it.** Push a release tag such as
   `v1.0.0`. Change the catalog entry to `draft` for review or `published` for
   inclusion, adding `repository`, `tag`, the full tagged `commit` and `path`
   from the field table, and one to five `keywords` that describe it. Add the
   complete generated `cpu` member from `catalog-cpu.json`, including both
   `block_percent` (average cost) and `peak_percent` (worst observed block).
   An average-only record fails a new submission. The heaviest setting by mean
   need not be the setting with the largest spike; the report lists both.
   Existing complete captures can be reprocessed with `sdk.py profile report`
   to obtain the peak without another device run, if source and package still match.
   A new CPU record's commit must equal the tagged machine commit. If you link a
   report, keep it in an issue/comment or separate evidence location so adding
   the readout does not change the machine commit after measurement.
6. **Validate the catalog PR.** From a checkout of the SDK, run
   `python sdk.py catalog check --base origin/main`. The PR targets `main`
   and changes only your entry in `catalog/machines/<id>.json`. A machine that needs
   SDK changes not yet released targets `staging` instead (`--base origin/staging`)
   and reaches `main` with the next release. CI fetches the pinned
   source and checks the entry; maintainer review follows below.

Updates follow the same checks: tag a new machine revision, remeasure it and
update `tag`, `commit` and `cpu` together. For a change that cannot affect CPU
cost, a catalog maintainer can approve keeping the previous `cpu` record unchanged
(still naming the commit it measured) by adding the `cpu-carried` label; the
workflow runs again and passes `--allow-carried-cpu`. A release that adds a
[track stage](machines/synth.md#track-stage) can't carry its record: the stage was never
measured, so it is remeasured. Preserve the published
[control contract](#controls). Removal marks an entry `retired`; its ID is never
reused, and retirement needs no new measurement.

## Pull requests

A machine submission from a fork changes only `catalog/machines/<id>.json`; CI
refuses one that changes anything else. Changes the SDK needs for a machine are
a separate pull request. A pull request that changes only the catalog files is
labelled `catalog` automatically, and loses the label if it later changes anything
else ([Catalog label](../.github/workflows/catalog-label.yml)).

The [Catalog workflow](../.github/workflows/catalog.yml) runs on every pull
request that changes `catalog/` or anything published machines build against
(the SDK, tooling, profiles or linker script). It validates the catalog, fetches each
published machine and checks it as its own repository's CI does, compiles
the firmware module with all of them on the pinned Windows tools, and packages
and verifies a standalone `.xymod` for every published machine that can be one (`catalog-xymod-packages`
artifact, with `index.json`). People choose
which machines they install, so the catalog doesn't need to fit the module at
once: when it doesn't, the reference module links Open-XY's own machines and
the catalog's extensions. Each other machine must fit on its own, and each
extension beside the core machines.

Maintainers merge `main` into `staging` after each catalog merge, so both
branches carry every entry. Merged catalog changes reach the site with the next
release ([`sdk.py release`](builder.md#cloudflare-deployment)): production from
`main`, beta from `staging`.

The builder shows catalog machines as **Community**, unselected at first.
Open-XY's own examples, which maintainers list by ID (`OFFICIAL` in
[`tooling/catalog.py`](../tooling/catalog.py)), are shown as Open-XY machines
instead. A catalog entry has no field to claim this, and who hosts its
repository does not decide it.

A maintainer then reviews a new machine once, in full:

- It uses only the public headers: no assembly, raw addresses or platform code.
- Its audio callbacks never allocate, block, log or do I/O.
- Its name is sensible, and its licence allows redistribution.
- A sample engine's [own samples](rules.md#own-samples) are audio its maintainer
  made or may redistribute under the machine's licence, never stock OP-XY content
  or commercial or library sounds, and the samples folder's `README.md` states
  each one's provenance and licence.
- New synths follow the [control and header conventions](ux.md): five to eight
  controls use two fixed rows and whole-page switching, with repeated shared
  controls where the second page has no alternate.
- It sounds right in the browser preview from its CI.

An update moves `tag` and `commit` and is reviewed as a diff. A sample engine's
update keeps each sample an earlier release shipped and gives new audio a new
name, since projects load [its own samples](rules.md#own-samples) by name. The
workflow compares the catalog with the pull request's target branch: a change of `kind`
is refused, and a removed machine becomes `retired`, never deleted.
A new `repository` or `maintainer` is a handover: it fails the check, and a
catalog maintainer approves it in a pull request of its own.

### Controls

Projects save a machine's parameter values by index in its `definition.json`
`parameters`, so an update keeps what each saved value means. Compared with
the previous release, each parameter keeps its index, `id`, `mapping` and, for
an alternate, `control`. A removed, moved or renamed parameter, or a changed
mapping (its kind, range, values or enum labels), fails the check, which names
each by index. Parameters added after the last one and new `label`, `display`
or `default` values are reported and allowed.

A catalog maintainer approves a control change by adding the
`controls-changed` label to the pull request; the workflow runs again and
passes `--allow-control-changes`.
