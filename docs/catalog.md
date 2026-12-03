# Catalog

Machines published from their own repositories reach the Open-XY builder
through [`catalog/machines.json`](../catalog/machines.json). The catalog pins
one tagged commit of each; nothing is copied into this repository. Each
machine's ID is held for good, so no two machines ever share one. Engine,
effect and page numbers are not the catalog's: each firmware's
[layout](api.md#identity) gives them. Authors follow the
[submission workflow below](#submit-a-machine).

## Entries

```json
{"id": "mymachine", "kind": "synth", "maintainer": "your-github-name", "status": "reserved"}
```

| Field | Contract |
| --- | --- |
| `id`, `kind` | As in the machine's `definition.json` and `machine.json` ([identity rules](api.md#identity)) |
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
synth with a [track stage](api.md#track-stage) that figure plus its stage's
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

## Import custom machines

On the builder's **Choose machines** page, choose **Import machines ZIP** beside
**Choose extensions**. An SDK-built pack adds one or more machines marked
**Yours**, initially unselected. The file stays in the browser; importing does
not publish a catalog entry. Import code only from authors you trust: native
machine code is not isolated or reviewed by Open-XY. A pack's code enters a
build only with its machines selected; its browser previews run in the page
when inspected.

A pack carries only its own machines, matched to the site's by ID, so it
extends the site's collection whatever the site's catalog holds: machines the
catalog has added, removed or reordered since the pack was exported do not
matter. It must come from the site's release and SDK revision. It cannot
replace existing machines (a machine whose ID the site already has is refused),
change the SDK runtime or add extensions, and it cannot hold a machine declaring
[`romFloat`](api.md#rom-float) yet (`sdk.py kit --machine-pack` refuses one by
name). It may hold machines of every kind
the SDK builds: synths, drum kits, sample engines, effects, note players and
machines that take over an aux track. Each must use only what the site's own
SDK objects were built with: the profile services its kind and features switch
on (drum kits the samples, drums and octaves services, players the players and
octaves services, an aux machine the control and aux services, a synth or effect
showing its own audio the `telemetry` service, a machine reading the device
identity the `device_identity` and `parameter_receive` services), the SDK defines
a kit with the drum-kit controls or a `modelEdit` kit adds, and header-tied
units such as `opxy/control_interaction.hpp`. A machine's own objects depend
on that machine alone, so a pack machine's link as its author's export built
them. A site's collection decides the rest, so a pack machine extends only a
site whose catalog already uses them, or whose kit carries them built in
(below); otherwise the importer names what is missing. A pack machine's artwork
and its grayscale variant may each hold up to 128 KiB, as in any build.

A site's kit also carries what a pack machine may add: the track instrument's
units (for a player declaring `trackInstrument`), on a site linking the players
service; its SDK objects as built with the `modelEdit` define, and with the
drum-kit controls and their units, the amp envelope's and a 1.21 kit screen's
played pad, on a site linking the drums service; its synth controls as
built for the last control touched (`opxy/control_interaction.hpp`); on any
site that does not link them, the units of the services a machine switches on
by a feature alone: a synth's or effect's audio snapshots (`telemetry`), a
synth's track stage (`track_stage` and `track_call`) and the device identity
(`device_identity` and `parameter_receive`); and every reviewed arithmetic
runtime member (the compiler's soft-float and 64-bit helpers) the site's own
objects do not link, which a build takes only when one of its objects calls
it. When an imported machine needs
any of them, the builder links them for every build while the pack is imported,
as a native build of the site's collection with the pack's machines would: a
service's units are added, and objects built with a define or a header replace
the site's. Builds without such a pack link the site's objects, unchanged. The
carried objects add to the site's download: about 280 KB (90 KB compressed)
for a catalog of a hundred machines, estimated on the public catalog. The
runtime members are carried without their debug information, which no link
places, so images are unchanged.
A machine published to the catalog after the site's release is exported as
a catalog machine, not a custom one, and cannot be imported. A pack that imports
replaces the previous one, so export the desired custom machines together; a
refused one leaves it. **Remove imported machines** restores the site's collection. Both operations
keep saved machine numbers reserved. Reloading clears the imported pack and
drops its machines from the remembered selection; keep its ZIP and your saved
layout to use it again. Import the pack before loading a layout that selects its
machines. An OS is recognized with the collection it was built from: with a pack
imported, an OS built without it (or the reverse) is recovered like an earlier
open-xy OS: its stock OS is kept and its machines are chosen again. After
importing or removing a pack, choose the OS file again to recognize a build made
with those machines.

### Export a machine pack

Build with the SDK the destination site was released from: check out the
SDK revision it was built from, normally the release tag of the version the
builder shows beside its name (`v0.0.7`; the beta site is built from the current
`staging`), with the pinned native tools and your own stock OS, and keep its
`sdk/`, `tooling/` and `profiles/` unchanged: the pack records a digest of the
tracked files under `sdk/include`, `sdk/platform` and `tooling` (Markdown aside),
the firmware profile, the linker script and the extensions profile
(`tooling.native.sdk_sources`), which the site's must match. Catalog updates published since do not matter. Fetch
that revision's catalog, then export the site's collection with the SDK's own
extensions (one `--extension` per folder under `extensions/` at that revision,
in name order, as `sdk.py release` adds them) and your custom machine folders
appended (repeat `--machine` for more): the pack keeps only your machines and
records what the collection built them with (its services and SDK defines),
which the site's must match where your machines depend on it. The export rebuilds every machine's
browser preview, so it also needs Clang++ for wasm32 (`--preview-cxx`, as for
any [kit](builder.md#export-a-kit)):

```sh
git checkout v0.0.7
python sdk.py catalog fetch --tags
python sdk.py kit --personal --machine-pack --collection local/catalog/collection.json --extension extensions/cpu --machine ../mymachine --stock-os <stock-1.2.1>/os.ldr --out <external-builds>/machine-pack-001
```

After native and browser verification passes, share only `machines.zip` from
the output directory. It contains compiled objects, machine metadata, artwork,
your machines' browser previews and license notices, with no firmware or stock
content. The surrounding kit and build directory contain stock inputs and must stay
outside every checkout. The pack limit is 64 MiB. A source repository ZIP or
firmware installation ZIP is not a machine pack, and neither is a pack that was
unzipped and zipped again: share `machines.zip` exactly as the exporter wrote it.

The importer rejects packs from another release or SDK revision (including
earlier pack formats), machines whose ID or prefix the site already has,
duplicate identities, IDs holding Open-XY's fixed numbers, objects that are not
the pack's own machines', machine objects without their record or defining a
symbol the site's SDK objects use, damaged objects, more machines taking over
the aux track than its chooser lists (31), aux presets beyond what the device
lists (64 in 16 folders), heap voices beyond the stock heap a collection may
hold (1 MiB) and machines that cannot link or fit individually. Sample
engines' combined analysis budget is not checked at import. A custom machine that needs SDK objects the site neither links nor
carries built its way (a profile service its kind or features switch on, an SDK define,
an arithmetic runtime member or an SDK header unit such as
`opxy/sample_kernel.hpp`) cannot extend that
site: the importer names the service, define, unit or first missing symbol. The normal memory meter checks the
combined selection. After a site release, its author needs to export a matching
pack. Checks do not certify an author's native code, measure CPU or establish
device recovery. The format is a single stored `machines.json` entry in ZIP,
identified as `opxy-machine-pack/2`; use the exporter rather than assembling it
by hand. A pack with a synth whose voices go to the stock heap also carries
that synth's voice and registration units for the experimental 4 MiB memory
(`layoutObjects`, always both), so the site keeps its voices in module memory
there ([memory and limits](api.md#memory-and-limits)); a pack with only one of
them is refused.

### Sealed machine packs

SDK 1.33. A sealed machine pack is a machine pack whose contents are encrypted
and unlocked in the browser by a file the person already owns. The builder
lists the pack's machines in the normal machine list, greyed out and not selectable,
with the unlock file's label. Once someone drops that file on one of them, the
pack imports exactly as an ordinary machine pack does (same release rule, same
checks), and its machines can be selected.

**This is an ownership check, not DRM.** Anyone holding the unlock file can
unlock the pack. Once unlocked, the machines exist in that browser's memory, as
any imported pack's do, and someone determined can copy them out. Use it to ask
for the file, not to protect secrets.

Export one as a machine pack, adding the unlock file and a label that tells
people which file to drop:

```sh
python sdk.py kit --personal --machine-pack --seal <unlock-file> --seal-label "your license file" --collection local/catalog/collection.json --extension extensions/cpu --machine ../mymachine --stock-os <stock-1.2.1>/os.ldr --out <external-builds>/sealed-pack-001
```

`--seal-title` names the pack (by default, its machines' names) and
`--seal-author` adds an author to its listing. The exporter reads the unlock
file once to take its SHA-256, and never copies the file or its digest into
the output. It writes only `sealed-machines.zip`, not `machines.zip`. Share only
that file: the rest of the output directory, the kit included, holds your
machines unsealed. Sealing runs in Python without packages, at about half a
megabyte a second.

`--seal-salt` takes an earlier sealed pack's `unlock.salt` (base64). Sealing the
next release's pack with the same salt and label lets every browser that
unlocked the earlier one open it without the file (see below). Without it, each
export draws a new random salt, and people drop the file again.

The format is a single stored `sealed.json` entry in ZIP, identified as
`opxy-sealed-pack/1`:

| Key | Meaning |
|---|---|
| `title` | The pack's name, up to 80 characters |
| `machines` | Its machines' `id`, `name`, `author`, `kind` and `description`, and the builder `title` (SDK 1.32, up to 40 characters) of a machine that has one, which the builder lists before unlocking; they must match the pack's machines. At most 64 |
| `unlock` | `kind` `"file-sha256"`, the `label` of the file that unlocks it (up to 160 characters) and the key `salt` (base64) |
| `cipher` | `"AES-256-GCM"` |
| `iv` | The 12-byte AES-GCM IV (base64) |
| `payload` | The pack's `machines.zip` bytes, encrypted, followed by the 16-byte tag (base64) |

The key is HKDF-SHA-256 with the unlock file's SHA-256 as input key material,
the salt, and `opxy-sealed-pack/1` as info. Every key except `iv` and
`payload`, as canonical JSON (sorted keys, no spaces), is the cipher's
additional data. The browser derives the key and decrypts with WebCrypto only. A
wrong file, a changed payload and a changed listing all fail the tag, and the
builder says "This file does not unlock the pack." Text in the listing is
printable: no control characters.

A sealed ZIP can be imported with **Import machines ZIP**, which lists its
machines locked. Packs add up: each unlocked pack joins the ones already
unlocked and an imported machine pack, as long as they come from the same
release and name different machines. **Remove imported machines** removes them
all; a pack whose unlock this browser keeps opens again on the next visit. A
sealed listing holds at most 64 machines, and the exporter refuses a longer one.
The site can also list sealed packs itself, in
`catalog/packs.json`:

```json
{"schema": 1, "packs": [{"url": "packs/example.zip", "sha256": "<64 hex digits>", "release": "0.0.7"}]}
```

Each pack is listed for the one site release it was exported for. A release's
kit carries only its own packs, at most 16. The site publishes each file at its
`url` beside itself (`sdk.py release --packs <folder>`), and the builder fetches
it from there, checks its SHA-256 and lists its machines locked. A pack that is
missing or changed is left out. The list in this repository is empty. A site or
kit whose list has no packs for its release is built exactly as before.

**An unlock is kept in this browser.** After a successful unlock, the builder
stores the pack's 32-byte key (never the unlock file, its digest or the
unlocked machines) in this browser's local storage, for that very pack (by the
SHA-256 of its `sealed.json` content). On the next visit it opens the pack with
that key, without asking for the file. A later pack sealed with the same salt,
label and file opens with an earlier pack's key too, and once it imports, the
key is kept for it as well. Each pack keeps its own key: another pack under the
same salt and label never replaces, drops or forgets it, and unlocking a pack
sealed to another file keeps a second key beside the first. A pack's own key
that no longer opens it is dropped, and the pack shows locked again.
**Forget unlock**, listed for each pack unlocked here under **Import machines
ZIP**, removes that pack's key and locks its machines again; other unlocked
packs stay. Keys kept for packs the page does not list (a pack the site no
longer lists, or a ZIP imported on an earlier visit) are counted there too,
with a button that forgets them. While a key is kept, anyone using this
browser profile can build with the pack, without the unlock file. In an
incognito window, or where the browser blocks storage, nothing is
kept: drop the file again after each reload.

[Firmware extensions](extensions.md) have a catalog of their own,
`catalog/extensions.json`, in the same format under `"extensions"`: `kind` is
`extension`, and `path` is the extension's folder. The `cpu` field belongs to
the machine catalog. Include hardware timing evidence in the pull request
for an extension that runs on the audio path. Extension IDs are unique among
extensions. Submit an entry with a pull request that changes only this file.
`sdk.py catalog check`, `fetch` and `test` cover both catalogs, and `fetch` writes
both into the collection.

The builder's machine details panel links to the catalog's maintainer profile,
repository and source at the pinned release commit. Community machines also
show a short notice about support and possible instability or unexpected audio.

## Commands

| Command | Does |
| --- | --- |
| `python sdk.py catalog check [--base <ref>] [--allow-control-changes]` | Validates the catalog. With `--base`, also against an earlier catalog: every entry stays, with its kind, and its status only moves forward, except published back to draft; a published machine whose commit moved is fetched at both commits and its [controls compared](#controls); and each new or moved synth release, and each new or changed sweep record's release, is fetched to check that it has [stage fields](profiling.md#add-the-catalog-field) exactly when the release declares a track stage |
| `python sdk.py catalog fetch [--tags] [--prune]` | Fetches every published machine at exactly its commit into `local/catalog/`, checks it matches its entry and writes `local/catalog/collection.json`: every published machine, in catalog order. `--tags` also confirms each tag still names its commit; `--prune` then deletes fetched folders the catalog no longer pins |
| `python sdk.py catalog test [--tags] [--changed-from <revision>] [--jobs <n>] [--no-cpu]` | Fetches, then runs [`sdk.py test`](first-machine.md#what-you-own) on every published machine. `--changed-from` tests only the entries that differ from the catalog at that git revision, as CI does for a pull request that changes only the catalog; `--jobs` checks several folders at once |

A fetched folder that changed is refused; delete it to fetch again. Pass the
collection to any build command:

```sh
python sdk.py compile --collection local/catalog/collection.json --out <folder>
```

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
   and changes only your entry in `catalog/machines.json`. A machine that needs
   SDK changes not yet released targets `staging` instead (`--base origin/staging`)
   and reaches `main` with the next release. CI fetches the pinned
   source and checks the entry; maintainer review follows below.

Updates follow the same checks: tag a new machine revision, remeasure it and
update `tag`, `commit` and `cpu` together. For a change that cannot affect CPU
cost, a catalog maintainer can approve keeping the previous `cpu` record unchanged
(still naming the commit it measured) by adding the `cpu-carried` label; the
workflow runs again and passes `--allow-carried-cpu`. A release that adds a
[track stage](api.md#track-stage) can't carry its record: the stage was never
measured, so it is remeasured. Preserve the published
[control contract](#controls). Removal marks an entry `retired`; its ID is never
reused, and retirement needs no new measurement.

## Pull requests

A machine submission from a fork changes only `catalog/machines.json`; CI
refuses one that changes anything else. Changes the SDK needs for a machine are
a separate pull request. A pull request that changes only the catalog files is
labelled `catalog` automatically, and loses the label if it later changes anything
else ([Catalog label](../.github/workflows/catalog-label.yml)).

The [Catalog workflow](../.github/workflows/catalog.yml) runs on every pull
request that changes `catalog/` or anything published machines build against
(the SDK, tooling, profiles or linker script). It validates the catalog, fetches each
published machine and checks it as its own repository's CI does, and compiles
the firmware module with all of them on the pinned Windows tools. People choose
which machines they install, so the catalog doesn't need to fit the module at
once: when it doesn't, the reference module links Open-XY's own machines and
the catalog's extensions. Each other machine must fit beside the core machines
with optional extensions off.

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
- A sample engine's [own samples](api.md#own-samples) are audio its maintainer
  made or may redistribute under the machine's licence, never stock OP-XY content
  or commercial or library sounds, and the samples folder's `README.md` states
  each one's provenance and licence.
- New synths follow the [control and header conventions](ux.md): five to eight
  controls use two fixed rows and whole-page switching, with repeated shared
  controls where the second page has no alternate.
- It sounds right in the browser preview from its CI.

An update moves `tag` and `commit` and is reviewed as a diff. A sample engine's
update keeps each sample an earlier release shipped and gives new audio a new
name, since projects load [its own samples](api.md#own-samples) by name. The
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
