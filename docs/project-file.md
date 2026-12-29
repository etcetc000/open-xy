# Project file

A `.openxy` file is a whole project: stock's own data, the list of the mods it
uses, and what mods and Open-XY's own features keep with it. This page is
enough to write a reader or a writer. The ending says what a file is: `.openxy`
is always this format, and `.xy` is always stock's data alone. A name that ends in `.openxy.tmp` is an `.openxy` too:
one that was being written. The reference is
[`tooling/project_file.py`](../tooling/project_file.py), and
[`project_files.json`](../tests/fixtures/project_files.json) has sample files.

The firmware doesn't save or open these files yet. It uses `.xy` files with
[companions](projects.md).

## Contents

The file is an ordinary ZIP file whose entries aren't compressed.

| Entry | Holds |
| --- | --- |
| `project.xy` | The project as stock's own code writes it. Taken out of the ZIP, it is a file stock opens |
| `openxy.json` | The mods the project uses |
| `parts/<name>.json` | One kind of data each, such as `parts/open-xy.locks.json` |

The first two are always there. All JSON is UTF-8. `project.xy` is stock's
format and not described here; [the firmware's notes](abi-1.2.1.md#project-companions)
say where its patterns hold the numbers of machines and players.

### `openxy.json`

```json
{
  "mods": [
    {
      "engine": 65540,
      "id": "karplus",
      "name": "Karplus",
      "version": "1.2.0"
    },
    {
      "effect": 65541,
      "id": "pingpong",
      "name": "Ping Pong",
      "version": "1.0.0"
    }
  ],
  "schema": "open-xy.project",
  "schema_version": 1,
  "written_by": "0.10.0"
}
```

| Field | Contract |
| --- | --- |
| `schema` | `open-xy.project` |
| `schema_version` | 1. It goes up only when an older reader would open the project wrongly |
| `mods` | Every mod the project has something of: a number in a pattern, or data in a part |
| `written_by` | Optional: the Open-XY version that saved the file, for people. Ignored unless it is a string |

A mod has these fields:

| Field | Contract |
| --- | --- |
| `engine`, `effect` or `player` | At most one: the number that stands for this mod in `project.xy`, 0 to 2147483647. The three count separately, and each lists a number once. A mod that no pattern uses has none; so may a kind of mod added later, and a reader ignores an entry it has no use for |
| `id` | The mod's ID: a lowercase letter, then lowercase letters, digits, `_`, `-` or `.`, at most 63 characters. A reader whose own IDs are shorter takes a longer one for a mod it doesn't have, and never cuts it. Listed once for each of the three, and once without |
| `name` | Optional: what to call the mod when it is missing. A string of at most 64 bytes, as `version`. A reader cuts a longer one between two characters and ignores one that isn't a string |
| `version` | Optional: the version of the mod that wrote this data. When a new version of a mod has to convert old data, this is how it knows |

A mod that writes its data also writes its own `name` and `version`, and no
`version` if it doesn't have one. When the project is saved and a mod hasn't run
since the project was opened, its data, `name` and `version` stay as they were.
A project can list any number of mods.

The numbers mean something in this file only. A reader replaces each with the
number that ID has on its own device. A number that isn't listed is stock's.

### Parts

A part is an object with a positive integer `version`. Its name is
`owner.name` as for a companion's [sections](projects.md#sections), which also
describes what each holds. A part's `version` goes up only when an older reader
would misread it. A mod's ID in a part follows the same rule as in `openxy.json`,
up to 63 characters, also where a companion allows only 15. A companion's lists of numbers and its links to other files
(`open-xy.machines`, `open-xy.player-types`, `open-xy.parts`) have no part:
`openxy.json` and the ZIP file do their work.

## Reading

1. The [end record](https://pkware.cachefly.net/webdocs/casestudies/APPNOTE.TXT)
   is the last 22 bytes, without a comment. The directory ends where it starts.
   Use the total count of entries and ignore the disk numbers. ZIP64 isn't used.
2. Each entry in the directory has the same name in the header in front of its
   data. ZIP has no checksum over the directory, so this is what tells a
   damaged name from an unknown entry, so compare the names of all entries, also
   of those the reader doesn't need.
3. An entry the reader needs is there once, not compressed, not encrypted, and
   matches its CRC-32. Take sizes and CRC-32 from the directory: a tool that
   writes to a pipe leaves them out of the header.

If any of this fails, for a known part too, or `openxy.json` doesn't follow the
rules above, the reader doesn't open the project and leaves the file as it is.
The same goes for a newer `schema_version`; it then says that a newer Open-XY is
needed.

What the reader doesn't know in `parts/<name>.json` is left out, and the project
opens: a whole part, whose data it then doesn't check, or a field in one. So is
an undamaged part that isn't JSON, isn't an object, has no valid `version` or a
newer one, or makes no sense to the reader. A save drops what was left out, so
one notice tells the user.

Unknown fields in `openxy.json` are ignored without a notice. Every save makes
that list anew from the patterns and the parts, so none of the project's data is
lost with them. Other entries in the ZIP are ignored too.

The order of entries and mods means nothing, and neither do dates, permissions
and extra fields. A writer sorts the keys of every object and never gives one twice,
and a reader may rely on both: what isn't sorted can end up left out.

To change a file by hand, unpack it and pack it with `zip -0`, which doesn't
compress.

## Writing

- Write `project.xy` first, then the parts sorted by `<name>`, then `openxy.json`.
- Sort `mods` by ID, and one ID's entries by `effect`, `engine`, `player`, the one
  without a number first.
- Write JSON as a companion's [canonical form](projects.md#canonical-form),
  with other characters than ASCII as `\u` escapes, and date every entry
  1 January 1980. Then the same project is the same file.
- Nest values at most eight deep below a field: readers don't look deeper.
- Write to another name, close the file, read it back and only then replace the
  old one.
