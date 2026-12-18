# Moving a machine to definition schema 2

This draft covers definitions, generated controls and display headers.
Existing schema 1 machines can keep building. For a new machine try
`python sdk.py new --schema 2 --id myvoice --name "My Voice" --controls 8 --out ../myvoice`.

## Start with saved data

1. Work on a branch or a separate copy. Keep a published definition, presets,
   project examples, reference audio and screen captures outside that copy.
2. Run the existing host tests and preview. Record any failures before editing.
3. Inspect the proposed definition changes. The dry run writes no files.

```sh
python sdk.py migrate --machine ../myvoice --dry-run --against ../published/definition.json
python sdk.py migrate --machine ../myvoice --against ../published/definition.json
python sdk.py test --machine ../myvoice
```

`sdk.py definition upgrade --machine ../myvoice` performs the same upgrade
without scanning source for suggestions. `sdk.py definition generate` with
the same machine argument refreshes only the editor header. Configure the
editor to search `.opxy/generated`. Builds generate their own copy from the
definition. Leave editor output untracked.

The upgrade records `savedOrder`, writes slot indices and gives enum choices
stable IDs. Keep that record. Pass `--against` when checking a later version
so that deleting or editing the record cannot conceal a reorder. A mismatch
needs an explicit saved-data migration. Never fix it by accepting new indices.
The check covers IDs, absent slots and choice order. It cannot determine
whether a change in DSP or mapping preserves the sound of an existing preset.

## Review what the controls mean

The upgrade maps the old display field to a starting caption. Percent becomes
stock 00 through 99. Bipolar becomes signed percent. Duration becomes
milliseconds. Ratios and semitones get one decimal place. Enums and divisions
use their labels. Check actual units against the machine. A legacy display
may have supplied its own scaling. See [parameters](../parameters.md).

Use generated IDs and normalized getters one control at a time. Keep the
old DSP, pitch rounding and gain staging while comparing renders. Review
reported C++ and math candidates manually. The definition tool leaves those
files alone.

For a drawing machine, include its generated header, remove the duplicate
`Frame` alias and try `ParameterHeader`. Preserve special captions with
`setCaption`. Compare both pages, Shift, every enum boundary and the two
ends of each range. Check project reload, locks, presets and actual device
behavior separately. A host test or native compile alone cannot verify them.

To undo a trial, restore the original definition and any source files you
edited from your branch. Rebuild from a fresh output directory.
