# Project companions

A player must declare its [lifecycle and project state](player-lifecycle.md)
before relying on companion storage. Test loading projects saved before the
player was installed and keep the saved parameter order stable.

Projects save each track's machine by engine, effect and page number, and each
pattern's note player by type number, and those numbers come from the
[layout](rules.md#identity) of the firmware that saved them (a loaded machine's
from the device's `state.json`). A **companion** is a small JSON file beside the
project, recording what those numbers meant by machine ID, so firmware with
another layout, or another user's firmware, can open the project with the right
machines and players. Sections let other firmware features keep their own data
in the same file.

Open-XY firmware writes a companion after every project save, listing its
machines and what its [track control](machines/track-control.md#track-control) machines keep with
the project, and reads it whenever it opens a project, the workspace at startup
included ([firmware](abi-1.2.1.md#project-companions)).
[`tooling/projects.py`](../tooling/projects.py) is the reference reader and
writer.

## Files

`song.oxy` sits beside `song.xy`, including `workspace.oxy` beside stock's
`/projects/workspace.xy`. Its own extension keeps stock from taking it for a
project. Stock's MTP view shows only the paths it allows, `.xy` but not `.oxy`
under `/projects`, so Open-XY firmware adds `.oxy` beside `.xy` to that view.
Copy both files when you share a project.

A project whose players kept more than fits beside its step locks also has
`song@players.oxy`, its [players' part](#players-part). It is an `.oxy`, so the
MTP view shows it in a project folder and copying a project's `.oxy` files takes
it too, the workspace's `workspace@players.oxy` included (the workspace's
pattern also shows other files under `/projects` named `workspace…xy`). Every save
writes the part first and then the companion, which names that part; a save
whose players fit in the companion empties a part an earlier save left, and
the empty `song@players.oxy` stays, shown over MTP like any other file (delete
it with the project, or leave it: an empty part is never read). The
device's own duplicate and rename take both files along (its delete leaves
them). A part that is missing, empty, or not the one its companion names
is not read, and only the players it held start fresh. The part's name is
the companion a project called `song@players` would have: beside such a
project the firmware writes no part (and says so, below), and never empties
or reads that project's companion as one. A project saved as `song@players`
after `song` has a part still writes its own companion over that part: in a
build with players, the screen then shows "players overwritten" (only when
that part still binds `song.xy`), and `song` loads with its players fresh.

Firmware back on stock leaves companions in place, unread and hidden from MTP.
A project saved on stock no longer matches its companion's
[binding](#binding), so returning to Open-XY reads that project's numbers as
saved, as it would without a companion.

## Format

```json
{
  "format": "open-xy-project",
  "project": {
    "bytes": 183204,
    "crc32": "9f1c0a42"
  },
  "sections": {
    "open-xy.machines": {
      "machines": {
        "karplus": {
          "engine": 36,
          "page": 84
        },
        "pingpong": {
          "effect": 40,
          "page": 21
        }
      },
      "profile": "opxy-1.2.1",
      "version": 1
    }
  },
  "version": 1
}
```

| Field | Contract |
| --- | --- |
| `format` | `open-xy-project` |
| `version` | The envelope's version, 1. Added fields do not change it; a reader ignores a file with a version it does not know |
| `project` | The [binding](#binding) |
| `sections` | Objects by name, each with a positive integer `version` |

A companion is UTF-8 JSON of at most 144 KiB. Readers ignore fields they do not
know. A file that is not valid JSON, has another `format` or a newer `version`,
or has an invalid binding or section, is ignored whole.

### Binding

`bytes` and `crc32` (zlib CRC-32, eight lowercase hex digits) of the `.xy`
file the companion describes. Readers use a companion only when both match the
project's bytes.

### Sections

A section name is `owner.name`, lowercase letters, digits and hyphens, where
the owner is the GitHub user or organisation that defines it; `open-xy` is the
SDK's. A section changes `version` only when an older reader would misread it,
and a reader ignores a section with a version it does not know, using the
rest.

A writer replacing a project rewrites its own sections. It keeps other owners'
sections unchanged while the previous companion still matched the project it
replaces, and drops them otherwise. The firmware writes `open-xy.machines`;
when a track control machine keeps anything, `open-xy.control`; and when a step
holds SDK locks, `open-xy.locks`; in a build with players, `open-xy.player-types`;
and when a track's note player keeps state with the project, `open-xy.players`.
A build with the Launchpad extension (LAUNCXY) writes `open-xy.launchpad`: version 1
holds the project's Keys root, scale, Brain flag and custom scale mask; version 2
adds the base64 `data` blob with its user settings, snapshots and per-track
level/send snapshots. The writer reserves 8,400 bytes for it while the
`pattern_cc` capability reports project state.

Four LFOs uses `open-xy.lfo-copies` version 4 without hidden locks and version 5
with them. The shared base64 payload starts
with sixteen little-endian 16-bit masks, one per track. Each set bit adds
one 106-byte row in track then pattern order, starting at bit zero. The row
holds the selected slot number, then three background copies. Each copy
has a slot number, enable byte, type byte and eight little-endian 32-bit
controls. Stock holds the selected slot's controls in the pattern itself.
An omitted row selects the first slot and clears the others. Versions 1
through 3 apply each track's settings to every existing pattern. Versions
1 and 2 cover instruments only. Version 1 selects the first slot.

Version 5 appends rows in increasing order, omitting empty rows. A byte
identifies the track times 16 plus the pattern, both zero-based. A little-endian
16-bit count precedes that many pairs of little-endian 16-bit words. The
first packs step, background slot and control as (step * 32 + slot * 8 + control)
in increasing order. The second holds the native locked value. The project
limit is 8,192 pairs. Readers reject duplicate or out-of-range entries,
truncation and trailing data.

The normal write budget stays at 64 KiB. Additional LFO pattern rows can
use another 80 KiB. Open-XY 0.9.2 and older ignore a companion above 64 KiB
whole, its machine numbers included. Back up the project and companion before
downgrading. While Four LFOs is off, a save writes the section back as it was
loaded, unless the heap had no room to keep it. Its rows go by pattern number, so
patterns moved or deleted meanwhile do not take their other LFOs with them.

### Canonical form

Writers emit one form: keys sorted, two-space indentation, LF line endings and
a final newline, with no timestamps. The same contents are the same bytes, and
a change diffs as the lines it touched. Readers accept any JSON within the
[reader limits](#reader-limits), but never `NaN` or `Infinity`, which are not
JSON. A key given twice in one object counts once, its last value deciding.

### Reader limits

The firmware reader streams the file and keeps no document, so a companion it
reads stays within these limits; one beyond them is ignored whole:

- at most 144 KiB;
- a value it skips (an unknown field, or another owner's section) nested at
  most 8 objects or arrays deep;
- section names at most 64 bytes;
- at most 256 distinct machines in `open-xy.machines` (the reference reader
  enforces this one too);
- at most 32 distinct players in `open-xy.player-types` (the reference reader
  too); more make that section translate nothing.

## `open-xy.machines`

Version 1. `profile` is the firmware profile that saved the project, and
`machines` its machines' numbers by ID, in the layout's form: an `engine` and
`page`, or an `effect` and `page`, each an integer. A machine ID is a
lowercase letter, then lowercase letters, digits or `_`, at most 15
characters; a section with any other is invalid. The firmware lists every
machine it holds, including ones the project does not use; the host writer
lists its whole layout.

A reader with the same profile maps each listed engine number (0 to 255) or
effect number (0 to 62) to that machine's number in its own layout. A machine missing from
its layout is never replaced by whatever holds its old number: the reader
opens that track with stock's fallback for a machine it lacks, Prism (engine
18) on an instrument track or no effect (0) on a send, and does not yet say
which machine was missing. A number two listed machines claim falls back the
same way, since neither can be trusted. Numbers the section does not list are
read as saved. A section for another profile is ignored.

## `open-xy.player-types`

Version 1. `profile` is the firmware profile that saved the project, and
`players` each player type number of that firmware by machine ID: every player
it holds, a loaded player whose file is off, refused or missing included,
whether or not the project uses it. A build without players writes no section.
A player row in `open-xy.machines` would make a reader before this section drop
the whole companion, so the types have a section of their own, which such a
reader skips as another owner's.

```json
"open-xy.player-types": {
  "players": {
    "probeplayer": 6,
    "probetones": 7
  },
  "profile": "opxy-1.2.1",
  "version": 1
}
```

When the companion's machines apply, the reader maps each pattern's player
type that the section lists in a build's own range (6 to 31) to that player's
type in its own build, every track and pattern at once, so two players can trade
numbers. Stock's types (0 to 4) and numbers the section does not list are read
as saved. A player missing from this build is never replaced by whatever holds
its old number: the pattern gets Arpeggio (2), what stock makes of a type no
player has, and so does a number two listed players claim. A section of another
version or profile, or whose `players` are not each a valid machine ID with a
non-negative integer, translates nothing; the rest of the companion applies.

The pattern's eight parameter words stay: Arpeggio reads the missing player's
values as its own. What the missing player kept with the project
(`open-xy.players` and its kept copies) is not loaded, as for any player not
in the build, and the next save writes Arpeggio, so the pattern's player is then
lost for good. Opening the project again in a build that has the player, before
saving it, still finds it.

A project saved before this section has no record of its types. When its
`open-xy.players` names a track's player (players keeping project state), the
type that track's current pattern holds (in the current scene) meant that player
when it was saved, so the reader translates that type in every pattern as it
would a listed one; never when two tracks give one type two players, or one
player two types, and never when the companion has an `open-xy.player-types`
section at all. Every other type is read as saved, as before.

A companion the card has no room for is cut short, and a reader refuses it whole.
The project itself is saved, and the screen shows "disk full, save again" (in a
build with players): what the companion holds is still there to save.

## `open-xy.control`

Version 1. `machines` holds what each track control machine kept with the
project, by machine ID, as a base64 string of at most 8192 bytes. The machine
alone knows what the bytes mean. After loading a project, the firmware gives
each machine its entry when the companion matches the project, and nothing
otherwise. An entry whose machine isn't running (off, refused, or not in this
firmware) is held as it stands and written with every save until another project
is opened, so turning the machine on again finds it. That goes for a string of
printable ASCII without escapes under a valid machine ID, whether or not it
decodes; anything else is dropped. A running machine gets an entry that doesn't
decode, or is longer than it keeps, as nothing, and its next save replaces it.

`aux` holds, by track index (`"11"` for track 12) and then by pattern index
(`"0"` to `"15"`), the stock role's eight controls kept aside for each pattern
a machine [took over](machines/track-control.md#aux-tracks), as base64 of eight little-endian
32-bit words. The project itself holds which machine each pattern runs, in its
engine number. A pattern whose loadable machine is off or refused stays that
machine's: its values and the kept controls stay, the stock role is silent and
its page changes nothing, until the machine runs again or `cv` is chosen for it.
After a load, a pattern whose machine the firmware has no number for is the
stock role again and gets those controls back; that pattern's machine and values
are then lost with the next save. Early test builds of aux tracks wrote one entry per
track instead (`"machine"` and `"controls"`); the reader skips it, so such a
project opens with CV on track 12, playing the machine's values as its controls.

With `machines`, `home` is the path the project was saved for, as base64, and
`home-stamp` a number of that save (`"%08x"`). A project opened under another
path is a copy while the one at `home` still has its file, and was renamed or
moved otherwise. The device's rename writes the new path, and its duplicate a
stamp of its own, with the path when the original's companion has none. The open
project saved under a name of its own is a copy as well, unless the one it was
is gone. Each machine hears of a copy with its data
([project_copied](machines/track-control.md)); `copies` lists, by machine ID,
the number of each one that had not heard when the project was saved, because it
was not running. A backup or an autosave is never a copy. A companion without
these fields, from an earlier version, is no copy's: a project copied on a
computer before this version has saved it shares what its machines keep elsewhere.

## `open-xy.launchpad`

The Launchpad extension writes this section when a project is saved. Version 1
holds the project's Keys settings:

```json
"open-xy.launchpad": {
  "brain": 0,
  "custom_mask": 4095,
  "root": 0,
  "scale": 1,
  "version": 1
}
```

`root` is the pitch class 0..11 (C..B), `scale` the scale choice, `brain` the
Brain enable flag (0 or 1), and `custom_mask` the 12-note custom scale mask.
Version 2 adds `"data"`, a base64 payload of user settings, scale slots,
snapshots and per-track level/send snapshots, and is written only when that
payload is non-empty. A reader uses version 1 settings on load and applies the
version 2 payload after them; a version it does not know is ignored. Version 1
with no valid key settings, and version 2 without valid `data`, keep the saved
defaults. A build without the `pattern_cc` capability writes no section and
reads none. The section's room is reserved in the companion budget while the
capability is enabled.

## `open-xy.locks`

Version 1. `pool` holds the values of the project's
[step-lock handles](abi-1.2.1.md#step-lock-handles), as base64 of their blocks in
handle order, each a run of little-endian 16-bit words: the handle (1..2457,
ascending), the entry count (1..25), then each entry's field mask (non-zero),
its key (a note 0..127, ascending, or 65535 for every key the step plays, last)
and one value per mask bit, lowest field first, as a signed 16-bit number. The
fields' meaning is the client's (a `padMix` kit's Shift row, a Shift-row synth's
entries or Drumline's second page). The pool takes at
most 24 KiB before base64.

The project itself holds which step carries which handle, in lock word 37. When
the firmware loads a project whose companion matches it and holds a valid
version 1 section, every handle the section does not give values for is cleared
from it. A save keeps the values of every handle that a pattern on such a client
holds, or on a [loadable machine](loadable.md) that is not active. Without one (no companion, a mismatched one, a newer version, or a pool
that is not valid base64 or whose blocks break these rules) the handles stay as
saved and play nothing; the rest of the companion still applies. The section is
sized before `open-xy.control`, which gets the room it leaves.

## `open-xy.players`

Version 1. `tracks` holds, by instrument track index (`"0"` to `"7"`), what the
note player on that track kept with the project
([projectState](machines/player.md#a-players-project-state)): `player`, its machine
ID, and `state`, its bytes as base64, 1 to 1024 of them (or 1 to the room a player
declares, [up to 4096](machines/player.md#more-room)). Only the player's own code knows what
they mean.

```json
"open-xy.players": {
  "tracks": {
    "0": {
      "player": "probesaved",
      "state": "AQIDBA=="
    }
  },
  "version": 1
}
```

Each entry holds the bytes its player saved, and the section takes exactly
their room. The firmware writes the section only when a track has something to keep, and
lists no track whose player answered nothing or more than its room (1024 bytes,
or what the player declares). When it
loads a project whose companion matches, each valid entry waits for that
track's first player build after the project becomes active, and reaches it
only if that player has the entry's ID. An entry with another track key, an
invalid ID, no bytes, more bytes than that player's room or invalid base64 is skipped whole,
never cut short; the other entries still apply. A newer version, or a companion
that does not match, gives every player a zeroed state, as a project without
the section does. `open-xy.locks` is sized first, all of it; the section goes
in the companion when all of it, kept copies included, fits in what is left,
else all of it goes to the [players' part](#players-part); `open-xy.control`
gets the room left. Nothing is ever cut short to fit.
[`tooling/projects.py`](../tooling/projects.py) `player_states` reads it, from
the part too when given the project's path.

The section may also hold `kept`: by track index, then by
machine ID, the copy a track keeps of a player the player menu switched away
from in this project, for each player declaring projectState that is not the
track's own. `state` is that player's bytes for its copy, as in `tracks`, and
`words` its eight parameter words, 32 bytes little-endian, base64; either may be
absent, not both. With `kept` and no track entry, `tracks` is `{}`.

```json
"open-xy.players": {
  "kept": {
    "0": {
      "probesaved": {
        "state": "AQIDBA==",
        "words": "AAABAAAAAgAAAAMAAAAEAAAABQAAAAYAAAAHAAAACAA="
      }
    }
  },
  "tracks": {},
  "version": 1
}
```

The kept copies go wherever `tracks` goes, each whole. On load, valid
copies become the published project's kept copies, so choosing that player
in the menu brings back its state and words; a copy with an invalid track key
or ID, bytes over the player's room, words not 32 bytes, or neither, is skipped whole.
Readers that do not know `kept` ignore it.

### Players' part

When `open-xy.players` does not fit in the companion beside `open-xy.locks`,
the firmware writes it to `song@players.oxy` instead, and the companion holds
`open-xy.parts`, naming that part by its size and CRC-32 as written with it:

```json
"open-xy.parts": {
  "players": {
    "bytes": 53749,
    "crc32": "0c1f2e3d"
  },
  "version": 1
}
```

The part is the same envelope as a companion, with the same `project`
binding, holding `open-xy.part` (`{"of": "oxy", "version": 1}`) and
`open-xy.players`; readers take it up to 256 KiB. A build refuses a collection
whose players could need more (eight tracks, each keeping every such player
at its room). The firmware reads the part only after its companion applies,
and only when the part's size and CRC-32 are the ones the companion names and
its binding matches the project; otherwise (no part, a part from another save
or project, an invalid one) the companion still applies and the players load
nothing, as without the section.

When the part cannot be written whole (no room on the card, the name taken),
the companion names none. It keeps the players' tracks and as many kept
copies as fit, each whole, beside the locks, and when anything is left out it
says so: `"open-xy.parts": {"players": "unwritten", "version": 1}`; the screen
shows "players not saved" once stock's own popup has gone (in a build with
players; when both notices apply, only the last is shown; a later good save
before it shows clears it). A kept copy
that a build changed between measuring and writing, and no longer fits the
companion, sends the whole section to the part instead of being left out; with
the part unwritten too, the companion is written again saying so.
`python sdk.py project check` reports a project's part as ok, missing, stale
or unwritten.

Firmware with an older SDK, and any reader without parts, reads the
companion alone: `open-xy.parts` is another owner's valid section, so its
machines, step locks and other sections apply, and its players start fresh.

## `open-xy.master-filter`

Version 2 contains `processor` (`eq` or the extension's stable `state_id`) and
`parameters`, an object mapping the shared parameter IDs to normalized Q31
integers, 0–2147483647. Missing parameters use their declared defaults; unknown
parameters are ignored. Invalid known values or unsupported versions do not
activate the processor. Version 1's integer `sweep` (0–1023, neutral 512) remains
readable: it maps to the first parameter as `sweep << 21`; later parameters use
their defaults. The extension identity `dj` remains stable.

Processor identity is independent of menu order. An unavailable processor falls
back to EQ, even if another processor now occupies its former menu index.

The SDK writes this section only with a master processor included, using the same
streaming writer, size/CRC binding and reader as machine remapping. Choice and
all parameters become active only when their matching project is published.
Missing/unusable state selects stock EQ and declared defaults. Stock EQ values
remain in `.xy`; projects without `.oxy` remain compatible. New projects and
abandoned loads cannot inherit pending state from another project.

## Commands

| Command | Does |
| --- | --- |
| `python sdk.py project write --layout layout.json <song.xy>...` | Writes each project's companion from the layout of the firmware that saved it, for projects saved before companions |
| `python sdk.py project check <song.xy>...` | Reports whether each project's companion applies to it, and which machines and players it names |
