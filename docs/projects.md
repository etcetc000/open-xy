# What a project keeps

A project is one [`.openxy` file](project-file.md): stock's own data, the mods it
uses, and a part for each thing that mods and Open-XY's own features keep with
it. This page describes how the firmware uses these files, what each part holds,
and the [companions](#companions) of projects that Open-XY saved up to 0.9.

A player must declare its [lifecycle and project state](player-lifecycle.md)
before it can keep anything. Test loading projects saved before the player was
installed, and keep the saved parameter order stable.

## Files

Everything the device saves is an `.openxy` file: projects, their history,
autosaves and `/projects/workspace.openxy`, the project that is open. They show
in the project list and in file transfer. Stock's firmware and older Open-XY
don't show them and don't change them, except that their autosave deletes the
oldest file in `/autosave`, whatever it is.

Projects with stock's ending, `.xy`, are in the list too, and only a save changes
that. It writes the `.openxy` file, with a number behind its name if that one is
taken. Once that file is whole and in place, it moves everything of the old project
to `/projects/backups/`: `song.xy`, its [companion](#companions) `song.oxy`,
`song@players.oxy` and its history `backups/song.xy/`. "backups" is a group in the
project list of every version, stock's too, so the song can be opened there as it was. If something
there has the name, all of its files get " 1", " 2" and so on. When a move fails,
the rest stays where it is.

After that, or a power cut between two moves, some of the files have moved and the others
haven't. After one in the middle of a move, that file is in both places, and both are
the same data on the card: deleting one damages the other. The firmware deletes
neither. When the new path wasn't stored yet, the next save makes "song 1", as for any
`.xy` whose name is taken.

A folder can have `song.xy` and `song.openxy`, for example after stock has saved the
song it had open once more. The list then shows "song" twice.

What is opened from "backups" and then saved becomes a new project in
`/projects/user/`, as stock does it for autosaves and factory projects. Its file in
"backups" stays. Duplicating an `.xy` that isn't open copies its files as they are,
and the copy opens from those. `workspace.xy` opens only while there is no `workspace.openxy`, and stays where it
is, for stock.

Which project is open is in `op1.json` as `openxy_project_path`, so stock's own
entry stays right for stock. When a start finds it empty, it takes over stock's,
and when that is empty too, a free name, `unnamed`: without one the open project
couldn't be saved.

**A save** writes the new file beside the old one as `.openxy.tmp`, reads it back
and only then replaces the old one. If anything fails, the old file is still
there and the screen says "not saved". Replacing takes the card two steps. When
the power goes or the card fails between them, the next start finds the old file
of the open project gone and a whole `.openxy.tmp`, and gives it its name. The
first save under a new name has no old file: when only its last step fails, the
whole `.openxy.tmp` stays on the card, and neither the list nor file transfer
shows it. A power cut can also leave the song's data under both names, where
writing or deleting one destroys the other. So a save that finds an `.openxy.tmp`
writes to `.openxy.tmp.tmp` instead, and deletes the old one only together with
the old song; one that finds only an `.openxy.tmp.tmp` first gives it the shorter
name. Deleting a song leaves such a file on the card. An autosave that the power cuts off is lost, and the one before it is
still there.

**A file that can't be opened** stays as it is, and the screen says "can't open
project" or "needs newer Open-XY". Stock then goes on with an empty project and
saves that as the workspace, so a workspace that can't be opened is first copied
to `/projects/user/`, and stays in its place until that save has replaced it. When
there is no room for the copy, nothing is saved over it.

**A mod that isn't here** (off, removed or never installed) stays the track's: it
is silent, and its page shows its name and why. Every save writes its values, its
parts, and the `name` and `version` the project had for it, so it plays again once
it is back. This needs the [loader](loadable.md#numbers).

**What can't be kept** is a mod that isn't here when there is no loader, or no memory
for its slots; a number from 65536 up that `openxy.json` doesn't list; and a
part that this firmware can't use. The pattern gets Prism, no effect or Arpeggio,
and the screen says "saving drops mod data": the next save is without it. The
version from before that save is in the project's history. A start saves the
workspace right away, so such a workspace is copied to `/projects/user/` in the
same way.

## Parts

A part's name is `owner.name`, lowercase letters, digits and hyphens, where the
owner is the GitHub user or organisation that defines it; `open-xy` is the SDK's.
A part changes its `version` only when an older reader would misread it. The
firmware reads and writes the ones below and drops others.

### `open-xy.control`

Version 1. `machines` holds what each track control machine kept with the
project, by machine ID, as a base64 string of at most 8192 bytes. The machine
alone knows what the bytes mean. After loading a project, the firmware gives
each machine its entry, or nothing when there is none. An entry whose machine isn't running (off, refused, or not in this
firmware) is held as it stands and written with every save until another project
is opened, so turning the machine on again finds it. That goes for a string of
printable ASCII without escapes under a valid machine ID, whether or not it
decodes; anything else is dropped. A running machine gets an entry that doesn't
decode, or is longer than it keeps, as nothing, and its next save replaces it.

`aux` holds, by track index (`"11"` for track 12) and then by pattern index
(`"0"` to `"15"`), the stock role's eight controls kept aside for each pattern
a machine [took over](machines/track-control.md#aux-tracks), as base64 of eight little-endian
32-bit words. The project itself holds which machine each pattern runs, in its
engine number. A pattern whose loadable machine is off, refused or not installed stays that
machine's: its values and the kept controls stay, the stock role is silent and
its page changes nothing, until the machine runs again or `cv` is chosen for it.
After a load in firmware without the loader, a pattern whose machine it lacks is the
stock role again and gets those controls back; that pattern's machine and values
are then lost with the next save. Early test builds of aux tracks wrote one entry per
track instead (`"machine"` and `"controls"`); the reader skips it, so such a
project opens with CV on track 12, playing the machine's values as its controls.

`home` is the path the project was saved for, as base64, and `home-stamp` a number
of that save (`"%08x"`). The device's "duplicate" writes another number into the
copy, so that two copies of one save differ even when the second gets the name that
the first had. Files copied on a computer keep the number: two copies of one save
that had the same name, one after the other, can't be told apart. Both are there only when a machine keeps something. A
project opened under another path is a copy while the one at `home` still has its
file, and was renamed or moved otherwise. The device's "rename" saves the project
first, with its new path as `home`. `.xy` and `.openxy` with the same name
are one project here. The open project saved under a name of its own is a copy as
well, unless the one it was is gone. Each machine hears of a copy with its data
([project_copied](machines/track-control.md)). `copies` lists, by machine ID, the
number of each one that had not heard when the project was saved, because it was
not running. A version in the history, a backup or an autosave is not a copy until
it is saved under a name of its own. Without `home`, as in projects from before it,
a project is no copy.

### `open-xy.locks`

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
the firmware loads a project with a valid part, every handle the part doesn't
give values for is cleared from it. A save keeps the values of every handle that a pattern on such a client
holds, or on a [loadable machine](loadable.md) that is not active. Without one (no part, a newer version, or a pool that isn't valid base64 or
whose blocks break these rules) the handles stay as saved and play nothing.

### `open-xy.players`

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

The firmware lists no track whose player answered nothing or more than its room
(1024 bytes, or what the player declares). When it loads a project, each valid
entry becomes the track's copy of that player, as those in `kept` do, once the project
becomes active. The player has it from its next build on that track, also when the
project opens on a scene whose pattern has another player there. An entry with
another track key, an invalid ID, no bytes, more bytes than that player's room
or invalid base64 is skipped whole, never cut short; the other entries still
apply. Without the part, every player gets a zeroed state.

The part may also hold `kept`: by track index, then by
machine ID, the copy a track keeps of a player the player menu switched away
from in this project, for each player declaring projectState. `state` is that
player's bytes for its copy, as in `tracks`, and `words` its eight parameter words,
32 bytes little-endian, base64; either may be absent, not both. The track's own
player has only `words` here, when the menu left it on another scene. With `kept` and no track entry, `tracks` is `{}`.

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

On load, valid
copies become the published project's kept copies, so choosing that player
in the menu brings back its state and words; a copy with an invalid track key
or ID, bytes over the player's room, words not 32 bytes, or neither, is skipped whole.
In a loader base the copies of players that aren't installed are kept too, under their IDs, however many a track has,
and the next save writes them again as they came.

### `open-xy.lfo-copies`

Four LFOs writes version 4 without hidden locks and version 5
with them. The field `copies` holds the shared payload as base64. It starts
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

While Four LFOs is off, a save writes the part back as it was loaded, unless the
heap had no room to keep it. Its rows go by pattern number, so patterns moved or
deleted meanwhile do not take their other LFOs with them.

### `open-xy.master-filter`

Version 2 contains `processor` (`eq` or the extension's stable `state_id`), `mod`,
the ID of the extension whose parameters they are, which may be absent, and
`parameters`, an object mapping the shared parameter IDs to normalized Q31
integers, 0–2147483647. Missing parameters use their declared defaults; unknown
parameters are ignored. Invalid known values or unsupported versions do not
activate the processor. The extension identity `dj` remains stable.

Processor identity is independent of menu order. While a processor isn't
available, stock's EQ plays, even if another processor now has its former place
in the menu, and saves keep the choice.

The firmware writes this part when it has a master processor, or holds the
choice of one that isn't running. The choice and all parameters become active
only when their project does. Without them, stock's EQ and the declared defaults
apply. Stock's own EQ values are in stock's data.

## Companions

Open-XY up to 0.9 saved `song.xy` with stock's own code and put a companion beside
it, `song.oxy`: a JSON file with the project's machine numbers by ID and with the
parts above. The firmware reads both when it opens such a project, and never
writes a companion.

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
| `version` | 1. A companion with a newer one is ignored |
| `project` | The size and CRC-32 (zlib's, eight lowercase hex digits) of the `.xy` it describes. When they don't match, stock or something else has saved the project since, and the companion isn't used |
| `sections` | Objects by name, each with a positive integer `version`: the [parts](#parts), and the sections below |

A companion that isn't valid JSON, is larger than 144 KiB, or has an invalid
section is ignored whole. Then, and for a number the companion doesn't list,
[`state.json` or the fixed numbers](loadable.md#numbers) say which mod it was; any
other number stays as saved. For an
earlier version in a project's history, `backups/song.xy/0003.xy`, the firmware
also looks at the companion beside the project itself: after stock has saved over
`song.xy`, that is where the mods of the version before still are. The same holds for
a song in "backups", whose history is in `backups/backups/song.xy/`.

- **`open-xy.machines`**: the numbers of engines and effects by machine ID, for one
  firmware `profile`. A section for another profile is ignored. A machine that
  isn't here is kept as [any other mod](#files) is. A number two machines claim
  becomes Prism or no effect.
- **`open-xy.player-types`**: the same for the note players' type numbers from 6 to
  31, in `players`. A type two players claim becomes Arpeggio. A companion from
  before this section says it only for tracks whose player has an entry in
  `open-xy.players`: the type in that track's current pattern meant that player,
  unless another track says something else.
- **`open-xy.parts`**: `open-xy.players` is in a file of its own,
  `song@players.oxy`, because it didn't fit. `players` has that file's `bytes` and
  `crc32`, or is `"unwritten"` when the save had no room for it. The file is a
  companion for the same project, up to 256 KiB. When it is missing or another
  save's, the players start fresh and the rest applies.

[`tooling/projects.py`](../tooling/projects.py) is the reference reader.

| Command | Does |
| --- | --- |
| `python sdk.py project write --layout layout.json <song.xy>...` | Writes each project's companion from the layout of the firmware that saved it, for projects saved before companions |
| `python sdk.py project check <song.xy>...` | Reports whether each project's companion applies to it, and which machines and players it names |
