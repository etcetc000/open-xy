# Loadable

Makes and checks `.xymod` files, and the startup loader's build values ([the loader](../../docs/loadable.md),
[the format](../../docs/loadable-standard.md)).

| File | What it has |
|---|---|
| xymod.py | What the packer and the loader share: the format, the runtime interface, limits and reasons. |
| eligible.py | Which mods can be loaded, and which of their objects go into the file. |
| descriptors.py | A synth's DESC section: its parameters and the records after them. |
| container.py | A package's bytes: its head, manifest and sections, written and read. |
| budgets.py | The memory a mod takes on each processor, and what a start's budgets hold. |
| loader_source.py | The loader's source with a build's values, and its records. |
| part_link.py | A part linked apart from any base, and its relocations as fix-ups. |
| reference_loader.py | The runtime's checks and placement of a file, in Python. |
| packing.py | A machine's or extension's file from its linked parts. |
| verifier.py | Packages checked as files: one, or a folder with its index.json. |

The SDK tooling maintainers own this internal implementation.
