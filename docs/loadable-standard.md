# Open-XY runtime contract

A base with the startup loader reads machine packages from its device files. Open-XY
owns the file formats. Managers write the installed packages and enabled settings
while the OS is stopped. The loader prepares each enabled machine on both processors
before activating it, and a machine that the open project no longer uses [leaves memory](loadable.md#leaving). See the
[loader implementation](loadable.md) for startup, placement and what the processors tell each other.

## Device files

| Path under `/yaffs2/open-xy/` | Owner and purpose |
| --- | --- |
| `modules/<id>.xymod` | A manager or the user installs a package. |
| `settings.json` | A manager or the user selects modules and stores options. |
| `next-start.json` | A manager or the user requests one start with modules off. The loader consumes it once the processors have compared their results. |
| `state.json` | The audio processor holds each mod's number and page and crash skips. A manager can seed numbers while the OS is stopped. |
| `state.previous.json`, `settings.previous.json` | A manager that can't replace a file in one step keeps the old one here until the new one is verified, then deletes it. |
| `settings.newer.json` | A manager that installs an older Open-XY keeps the newer settings here. |
| `state.damaged.json` | The loader keeps a damaged state file here when it can move it aside. |
| `crash.json` | The loader records a retained crash on its next start. |
| `logs/status-audio.json`, `logs/status-gui.json` | Each processor reports its result. The audio processor also lists installed packages. |
| `logs/audio.log`, `logs/gui.log` | Each processor's trace, capped at 128 KiB. |
| `logs/starting.json`, `logs/starting-gui.json` | Each processor tracks its unfinished starts with modules enabled. |

A module ID is a lowercase ASCII letter followed by at most 14 lowercase ASCII
letters, digits or underscores. The package's ID and file stem must agree.
All JSON records have a `schema` and a `schema_version` of `1`. The loader
reads settings, one-shot requests and state up to 32 KiB, 2,048 JSON values
including keys, and 16 levels deep. Objects must have unique keys. Readers ignore
unknown fields. Managers preserve a newer version of an existing record, except
settings: a manager that installs an older Open-XY over newer settings copies them
whole to `settings.newer.json`, then writes version 1 settings in which each module
keeps its plain on or off and what it installs is on; the options start empty.
Installing a newer Open-XY again doesn't read `settings.newer.json` back, so those
options aren't restored.

**`settings.json`**

```json
{
  "schema": "open-xy.settings",
  "schema_version": 1,
  "modules": {"karplus": {"enabled": true}},
  "options": {}
}
```

A package copied by hand stays off until its ID has `enabled: true`. A manager
enables what it installs and preserves the device's other module entries and options.
Settings can enable up to 256 IDs. Missing, invalid or newer settings enable nothing.
Changes apply on the next start.

**`next-start.json`**

```json
{"schema": "open-xy.next-start", "schema_version": 1, "no_modules": true}
```

The audio processor consumes the request after it receives the GUI processor's
result. Missing or invalid requests leave the normal plan in effect. A newer
version requests a start with modules off and stays on disk.

**`state.json`**

```json
{
  "schema": "open-xy.state",
  "schema_version": 1,
  "numbers": {"karplus": {"engine": 191, "page": 251}},
  "skipped": {"weave": {"crc32": "9f3a12bc", "reason": "crashed"}}
}
```

A number is named after the pool it comes from, which the package's kind
decides: `engine`, `effect` or `player`. An engine and an effect never share a
number, because the OS reads a send track's effect number as its engine;
players are numbered apart. Every mod holds a page.

Held numbers remain held when a module is turned off or removed. A mod whose
installed package takes its number from another pool gets a new one. The loader
assigns enabled IDs in bytewise order from the base's pools.
For each pool it starts at the ID's FNV-1a hash modulo pool size and walks to
the next free number, skipping reservations, built-in IDs' numbers and held
numbers. The machines with [fixed numbers](rules.md#identity) get those, whatever
the file says, and no other mod does, whether or not they are installed, except
when its pool has no free number left: then a mod keeps the one it holds, and the
machine whose number it is gets a free one. A number
the site [reserves](catalog.md#reserved-machine-numbers) is given only when no other
is free, and a mod that holds one keeps it. A mod that finds no free page gets its number all the same: its entry has no
`page`, until one is free. Only an Open-XY before 0.9.5 needs the page, and leaves such a mod off with reason 26. A manager can seed unused numbers from its build layout and preserves
numbers the device already holds. It seeds a machine on a stock page, which has no
page of its own in a layout, with its number and a free page. When `state.json` is missing on a fresh
device, the loader assigns numbers from the pools and writes the initial
`state.json`. When it is missing or cut short and an interrupted replacement left a `state.previous.json`, it restores that instead. A held number that a new base takes for itself moves to a free one: the
log names the module and the status counts it (`numbers_moved`), as projects that name the
old number no longer find it. A damaged state file hands out no numbers and is moved aside as
`state.damaged.json`, which continues to hold off new number assignment until a
manager repairs or removes it. Until then the modules whose numbers can still be read from it
stay registered with them and silent, the enabled ones with reason 26. A file with a newer `schema_version` can contribute readable holds,
and the loader leaves it as-is. The start plans enabled IDs first, then disabled machines with saved numbers.
There is room for all 256 saved machines and 16 extension rows. Built-in extensions count toward
the 16 rows. An extension without a free row stays off with reason 19.

A later version may add to this file without raising `schema_version`. A loader that doesn't know an addition works
with the rest and keeps the addition as it stands when it rewrites the file:

| A later version may add | What an older loader does with it |
| --- | --- |
| A field of the file, or of an entry it otherwise knows | Uses the entry as before. The field goes when its entry does. |
| An entry of another form in `numbers`: without one of `engine`, `effect` and `player` or with several, without a `page` (before 0.9.5), or under a name that is no module ID | Gives that module no number, so it stays off with reason 26 and a project opens its track without it. Prefer a new field. |
| An entry of another form in `skipped`: without `crc32` or `reason`, or under a name that is no module ID | Loads the module. If it crashes, `crc32` and `reason` are added to the entry. |

It must keep to this:

- The fields above keep their meaning and range: `engine`, `effect`, `player` and `page` are whole numbers from 1 to
  255, `crc32` is eight lowercase hexadecimal digits, `reason` is 1 to 23 of `a-z`, `0-9` and `-`. Anything else there is
  damage.
- A whole number from 1 to 255 in an addition to `numbers`, at any depth, counts as held in every pool, so an older loader gives
  it to no other module. Write one that isn't a held number as text, or outside `numbers`.
- The file stays within 32 KiB, 2,048 JSON values, 256 modules in `numbers` and 32 skips. A rewrite past the first two isn't
  written.

Anything else needs a higher `schema_version`, and then an older loader gives out no numbers. A manager follows the same rules.

A skip applies only to the package with the recorded CRC. A replacement
package can load at the next start. The loader uses a temporary `.part` file
and rename for its writes, and discards unfinished package `.part` files at
startup.

**`crash.json` and status.** When the previous boot's crash record survives in
SDRAM (at `8bfff800`, or `800c1000` with full memory), the loader records the processor, exception, cause, PC and active module
count. A crash in a module's memory, or in its copy in on-chip memory, is attributed to it and records its ID and CRC. A crash with active
mods and no attribution causes a start with modules off. Two unattributed crashes
with mods active and no start with mods that ran for 30 seconds between them keep that setting in effect while the
crash report remains unacknowledged. SDRAM is retained across the relevant soft
reset only. Device qualification of the crash capture and restart path is pending.

Each `open-xy.status` record reports the processor, contract and package versions,
provided imports and capabilities, how the input files read, whether modules are
off for this start, whether the processors compared their results, and each module's state and reason. The states are
`loaded`, `accelerated` (loaded, and its code can run from L2), `resting` (ready to load but not
in use now, which is no error), `off`, `skipped` and `refused`.
It also gives each processor's heap budget (`heap_budget` for the audio processor, `gui_budget` for the GUI
processor; both depend on the base's memory layout, [budgets](loadable.md#heap-budgets)), the bytes counted against them (`budget_used`, `gui_used`)
and each module's `counted` and `counted_gui` bytes: the audio memory and the page its manifest
declares (`memory.audio`, `memory.gui`), 0 until it is first loaded. A file damaged past its manifest is `resting` until
then, and `refused` after. Only modules in memory count. In the audio processor's record an active synth or effect has `runs`, where its code
ran as the file was written: `l2`, or `ram` or a longer name that says why ([logs](loadable.md#logs)). A machine is loaded when a project or a track
names it; one that would cross a budget then is refused with reason 28 (`heap-budget`) until it is asked for again.
An extension whose claim, exclusive action, live input, Drumline page, Sample Studio or master processor name an earlier one has is refused with
reason 29, and `why` is `conflict:<id>` with that one's ID. One whose capability
would change stock code that is not what the base expects is refused with reason
30 (`stock-code-differs`).
A module can load in RAM when L2 placement is unavailable. See the
[loader reasons](loadable.md#display-and-track-control).

**Unfinished starts.** Each processor writes its own `open-xy.starting` version-1
record before it reads a package in a start that would load modules. Its `attempts` counts
consecutive marked starts. The audio processor clears its marker in the background worker 3 seconds after
the first [wanted set](loadable.md#wanted-set) is done. The GUI processor clears its own, in its worker, 3 seconds after
it has drawn a frame and has the answer to that set. So one switched off or restarted before that counts as unfinished,
and one that stops on either processor after it does not. A one-shot
start with modules off leaves the count as-is. After two marked starts without
completion, that processor starts with modules off, before it reads any package, and the other follows it. An unreadable marker
or a failed marker write also leaves modules off. When a start held that way finishes, its marker goes
down to one attempt: the next start tries the modules once more, and is held again if it doesn't finish. Each status reports the
reason and count. To resume loading at once, disable suspect modules
and remove the markers with the OS stopped. A partial `.part` file
leaves the last committed marker in effect.

## Package format

All package fields are little-endian. The fixed first 16 bytes identify the
package and carry the checksum at the same offset across format versions.

| Offset | Type | Field |
| --- | --- | --- |
| 0 | 4 bytes | `XYMD` |
| 4 | `u16` | Package format version, currently `4` |
| 6 | `u16` | Header size, `32` |
| 8 | `u32` | Total file size |
| 12 | `u32` | CRC-32 of the complete file with this word read as zero |
| 16 | `u16` | Section count |
| 18 | `u16` | Flags (`1` indicates a GUI part) |
| 20 | `u32` | Manifest offset |
| 24 | `u32` | Manifest size |
| 28 | `u32` | Kind, as the manifest names it: `0` synth, `1` drum, `2` sample engine, `3` effect, `4` player, `5` extension, `16` a whole synth |

The header is followed by a 16-byte row per section. Each row gives the
four-character tag, offset, size and a version-and-flags word. Bits 0–7 give
the minor version and bits 8–15 the major. Bit 16 marks a required section,
bit 17 an audio section and bit 18 a GUI section. A reader refuses an unknown
required tag or required major version and skips unknown optional sections.
A synth's mandatory sections are `DESC`, `REQS` and `AUDP`; any other kind's, and a whole
synth's, is `MACH` ([a machine's part](loadable.md#a-machines-part), [an extension's](loadable.md#extensions)). `GUIP`, `L2PL`, `SUMS`, `CONT` and
`SRCD` are optional. `L2PL` 1.1 encodes veneers targeting base exports by export
ordinal so the runtime patches them to the running base's export table (falling
back to RAM if an ordinal is out of range or the record is malformed). The GUI
can verify the sections it reads using the CRCs in `SUMS` instead of reading
every section for the whole-file CRC.

The file is at most 4 MiB with up to 32 sections. The manifest is at most
16 KiB. Sections and the manifest start on 16-byte boundaries, lie within the
file, and occupy disjoint ranges outside the header and table. Each part
carries at most 16,384 fix-ups, with every target bounded by its section.

## Package manifest and interface

The manifest is UTF-8 JSON of schema `open-xy.module`, version `1`. It includes
`id`, `name`, `kind`, `version`, `sdk`, `device` and `imports`, plus
`needs`, `memory`, `content` and authoring metadata. The runtime reads packages
whose `device` is `op-xy`. `id` is a lowercase letter, then letters,
digits or `_`: at most 15 characters for a machine and 19 for an extension. `name` is 1–15 printable ASCII
characters without quotes or backslashes. A mod whose own name is longer, as an
extension's may be, has its ID there, cut to 15 characters, and that name in `title`, which the builder
shows and the runtime does not read. `needs` lists up to 32 capabilities a
base may lack: `memory.voices` and `memory.shared`, and `content.artwork`, `content.presets` and
`content.catalog` when the base serves `CONT` directly from the package. The memory record describes
per-processor costs including temporary space. Heap allocation determines
whether a module fits when it is loaded. `start_marks` lets a start register a machine from the head and manifest
alone: `2` for a kit, `6` for one with `padMix`, `8` for a sample engine on the sampler's page, `16` for one there with its own
controls, `32` for one on the drum page, `0` for any other machine. A controller and an extension state none. A
file without a value that fits its kind is read whole at each start. `content` lists every file of `CONT`, and
`default_params` gives an effect's or player's eight default parameters, 0 to 32767, or those of an engine's
`presets/<id>/default.json`: a start lists both from here alone.

The format version describes how to parse the file. The `sdk` field records
source tooling information. `imports` describes the binary interface the file
calls: [the lowest version with all that the file can use](#the-version-a-file-states), whichever version packed it. The
base exports `{"open-xy":"1.2"}` and loads a package whose major version is the same and whose minor version is not above its own. One that asks for a higher minor is refused as
`needs a newer Open-XY`, and one with another major as `for another Open-XY`.

The interface's version decides, not the stock OS: a package names no OS, and one file is meant for every base with its
interface, whichever OS that base is built on ([what it may rely on](#what-a-package-may-rely-on)). Only a package that
truly depends on one OS states `os`, a list of versions (`["1.2.1"]`): a base on another refuses it as `for another OS`.
The packer writes none.

A minor version only adds, so what was built for an older one keeps working:

- a routine at the end of the export list, a new optional section, a new kind, or an entry at the end of a part's entries
  (a synth's new callback is one);
- an enumerator at the end of an enumeration a mod writes and the base reads (`Caption`, `Mapping`, `Paint`, `PathVerb`,
  `UpdateMode`, `CheckpointCommand`, a page's `LegacyStyle` and the telemetry `Mode`), or of one the base hands to a mod
  (`NoteSource`, `InstrumentKind`, `CheckpointResult`). A mod must read a value of those it doesn't know as the default
  that the enumeration's comment names (`OtherNote`, `OtherInstrument`, `unavailable`), and the check lets one grow
  only while that comment is there (`tooling/loadable_abi.py` `WRITTEN_ENUMS`, `HANDED_ENUMS`);
- a field at the end of a mod's record (`MachineRecord`, `ExtensionRecord`) or of a table the record points to that the
  base reads (a machine's rows, its `ControlMachine`, a player's `Player`, `PlayerShift` and `PlayerGlobal`, an
  extension's `Hooks`, `MotionHooks`, `LiveInput`, master processor `Registration`, `DrumlinePage` and Sample Studio
  tables). The base reads a copy of each as long as its own, the fields the package's minor version did not have yet zero,
  so a new field's zero must mean what a package without it did (`LoadFile.hpp` `placedTable` and its lists of sizes,
  `tooling/loadable_abi.py` `SIZES`). A longer one keeps its old size in its list as a number, `{<first minor>,
  <bytes>}`, and adds `{<new minor>, sizeof(...)}` after it;
- a field at the end of what the base fills and hands to a mod: a page's `Input`, track control's `Input` and `Overlay`
  (whose outputs the base clears before each call), an extension's `Context` (`BASE_FILLED`). A package may hold an
  older, shorter one itself and pass it to the base: a routine that was there before the new field neither reads nor
  writes it.

None of these may grow while another structure holds it whole rather than behind a pointer, and a table reached through
one of those tables does not grow: new data for it goes behind a new pointer at the end of the table that points to it.
`PlayerSaved` never grows, as it leads `PlayerSavedMore`. Anything else raises the major: moving or removing an export,
changing its arguments, what it gives or its meaning, or changing any other structure, enumerator or constant. An export
no longer wanted keeps its place and does something harmless.

#### The version a file states

A base refuses a file that asks for a higher minor version than its own, so the packer states the lowest one whose base
has all that the file can use (`tooling/loadable/interface.py`). A mod that uses nothing new, packed after a new minor version,
still loads on the bases before it. `sdk/abi/minors.json` has an entry for each minor version: how many of the exports it
has (`exports`), the older exports whose service every base links since it (`served`), and the sections, manifest fields and
values of `uses` that a file can have since it (`package`). The packer reads from the finished file:

| Added in a minor version | A file states that version when it |
| --- | --- |
| An export, or the service behind an older one | imports it, in any part or from its on-chip code |
| A section, or a new version of one | has it |
| A manifest field that a base reads | has it |
| A service that the base calls the mod for, with nothing else in the file to show it | names it in `uses`, a manifest field for the packer alone: `patternLoop` and `shiftButtons`, for a player that declares them |
| A field at the end of a mod's record or table | is a whole file (`MACH`), whether or not it sets the field: a machine's for a machine's tables, an extension's for an extension's. Only sample engines carry the sample table. A synth in parts has none |
| An enumerator, a field at the end of what the base fills, an entry of a part, a descriptor's record or display flag, or anything else | is packed with that version or a later one |
| A kind or a capability | a missing kind or capability causes refusal at any version. The `recorder.stereo` need also identifies the recorder hooks table, which requires interface 1.12 |

Newly compiled extensions with code declare `extensionControls` in `uses` and require interface 1.12.
Copying a callback argument such as `Context` reads the full record even when the code never names the
new fields. Previously packaged extensions retain their original minimum. Settings-only extensions have
no callbacks. An extension with an additional memory requirement still lists it alongside this service.

The sixth row is the safe answer for what a file does not show: an enumerator is a number in its code, and a new field
of `Input` a read past the end of what an older base passes. `"detectable": true` in a version's entry says that it
added only what the rows above it name, or what `shown` explains. Without it every file packed from then on states that
version or a later one. Leave it out too when a base starts to accept something without an addition here, such as a
larger limit. A file with something that no entry lists states the packer's own version. A wrong entry must only ever
make a file state too high a version: a mod on a base without what it uses can misbehave, and one refused can be packed
again.

Each entry also records what changed in the base alone, in two lists that a file does not show by themselves: the
options whose services every loader base links since that version (`links`, together `LOADER_BASE_USERS`), and the
player options no longer refused a package (`accepts`, from the first entry's `refuses`, together `PLAYER_REFUSED`).
`shown` names, for each of those and for each new structure, what in a file gives it away: a new export, or something in
`served` or `package` of the same entry. `PlayerSavedMore`, which a base reaches through a pointer older records have,
is shown by the manifest's `player`.

Version 1.2 is the players': their room and extra state (`player`), where a note came from and tones moved in pitch
(older exports, now served), pattern loops and Shift buttons (`uses`). A kit that declares `tonePitch` does not need it:
on an older base its tones have no offset, as without a player that gives one. A player with a room below the default
1,024 bytes does: an older base gives its `save` 1,024, and a 1.2 base leaves out whole what was saved beyond the room.

Interface additions land on staging only, never on a release branch, so that one minor version means the same everywhere.

`sdk/abi/layout.json` records those structures, callbacks and exports (a C++ export's declaration too: its symbol does
not say what it gives), and every structure, enumeration, alias and constant they reach in the SDK's headers
(`tooling/abi_types.py`; a name no header defines is an error). CI compares a pull request with its base
(`python -m tooling.loadable_abi --base main` does the same) and says what to do when an old export moved, something changed, or
something was added under the same version. After a change you mean, raise `abi` in `sdk/abi/exports.json`, add the new
version's entry to `sdk/abi/minors.json` and run `python -m tooling.loadable_abi --record`. The check refuses a changed
entry of an earlier version, a changed `LOADER_BASE_USERS` or `PLAYER_REFUSED` that no entry records, and `detectable`
beside an addition that a file does not show and `shown` does not explain. A new structure is such an addition. When one
change adds two versions, neither may be `detectable` beside one, as nothing says which it came with. An option that is
new and refused goes in the first entry's `refuses`, without a new version. The check reads declarations: a changed
meaning, or a routine that writes a new field of a shorter `Context` or `Input`, is for the reviewer. It also counts a
renamed field as a change.

A base fix that preserves the interface reaches installed packages at the next
start. The base supplies the voice pool, display renderer, and track-control
handling around the machine's callbacks.

### What a package may rely on

This is what lets a base on a later OS load a file built today, without looking into it. Within one major version:

**A package may use** its own memory, what the base passes to its callbacks, and the exports. Each `stock_<address>` is one
too: the address is only its name, that of OS 1.2.1, and the base binds it to where its own OS has the same thing. With the
export goes the layout of what it leads to, as the SDK's headers read it:

- a stock routine's arguments, result and effect;
- the GUI's objects: a page's base with its controls, path and text leaves, the drawn document, the hold strip
  ([`Screen.hpp`](../sdk/platform/opxy-1.2.1/display/Screen.hpp),
  [`DrumHoldStrip.hpp`](../sdk/platform/opxy-1.2.1/drum/DrumHoldStrip.hpp)), the envelope words
  ([`AmpEnvelope.hpp`](../sdk/platform/opxy-1.2.1/audio/AmpEnvelope.hpp)) and the level table
  ([`OutputLevels.hpp`](../sdk/platform/opxy-1.2.1/telemetry/OutputLevels.hpp));
- the audio side's data: a voice's fields and method table, a track's 58 words, the sample object and the region being
  played ([`StockSample.hpp`](../sdk/platform/opxy-1.2.1/sample/StockSample.hpp)), the pitch, amplitude and filter-envelope
  blocks, the filter object ([`DrumFilter.hpp`](../sdk/platform/opxy-1.2.1/drum/DrumFilter.hpp)), and an effect's object and
  method table with the send's requested, current and gain words
  ([`SendFade.hpp`](../sdk/platform/opxy-1.2.1/audio/SendFade.hpp));
- a player's object and method table ([`Players.hpp`](../sdk/platform/opxy-1.2.1/player/Players.hpp));
- stock's numbers in those: engines, effects, filter types and pages.

The boot ROM's float routines (`opxy_rom_<name>`) are the chip's, not the OS's. They are exports like the others: a base
answers for what they compute, not for where they are.

**A package may not** hold an address of stock's or of the boot ROM as a number, change stock's code, call or read anything of
stock's that is not an export, or tell OS versions apart. The packer refuses a number that is an address in the chip's memory
or of those ROM routines
([stock's memory](loadable.md#the-file)). For the rest it relies on the SDK: a machine's own source has no access to
stock, and the SDK's adapters keep to this.

**A base promises**, for the major version it states, that every export and every layout above is there with the same
meaning. If its OS has moved something, it binds the new address. If a layout or a routine there differs, it puts a routine
or a copy with the old form behind the export. If it can do neither for an export, it leaves that one unbound and refuses
only the files that import it (reason 32, `missing-export:<name>` in the status file), or it states another major version.
A base without a service's code, a build for named machines only, binds that service's exports the same way.

## Optional usage text

The top-level manifest and its package index entry may include `how_to`, a plain string of
1 to 240 printable ASCII characters. Display it as text, never markup. Omit the guide when absent or invalid.
It is for people and has no effect on the required loader interface. See [How to use](loadable.md#how-to-use).
