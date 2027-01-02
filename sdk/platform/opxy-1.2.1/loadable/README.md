# Loadable

Loads machine files at startup and registers them alongside built-in machines.

- `LoadJson.hpp` reads JSON into the room its caller has.
- `LoadContract.hpp` plans a start and assigns numbers.
- `LoadWanted.hpp` says which mods should run, and answers what does.
- `LoadManifest.hpp` checks compatibility and required services.
- `LoadContent.hpp` reads embedded files from memory or storage.
- `LoadedVoices.hpp` connects the shared synth voice pool to engine callbacks.
- `LoadExtensions.hpp` runs the extensions that come from files.
- `LoadSites.hpp` switches the base's own changes to stock's code on for them.

`loadable.cpp.in` is the loader itself, one compile unit. It has a build's values and includes the rest, in this order:

- `LoadValues.hpp` has example values, for checking one of these files alone.
- `LoadStock.hpp` declares what the loader calls, and the entry points it gives stock.
- `LoadBytes.hpp` has the CRC-32, copying, and comparing names.
- `LoadSlots.hpp` has the limits and the slots, a row for each mod.
- `LoadEntryPoints.hpp` writes the functions stock calls for each slot.
- `LoadStandIns.hpp` is what stock holds for a slot that isn't running.
- `LoadLog.hpp` keeps the log and a load's times.
- `LoadHeap.hpp` takes a slot's memory from stock's heap and gives it back.
- `LoadSource.hpp` reads a contract file whole, however long.
- `LoadCrash.hpp` records a crash and skips the mod it blames.
- `LoadPlan.hpp` reads the contract's files into a start's plan.
- `LoadPart.hpp` has the package format's constants and places one part.
- `LoadOnChip.hpp` prepares a slot's blob for on-chip memory.
- `LoadDescriptor.hpp` reads a file's descriptor.
- `LoadFile.hpp` reads, checks and places a whole file.
- `LoadRows.hpp` adds machines to stock's and the SDK's tables.
- `LoadActivate.hpp` takes a slot from its file to a running machine.
- `LoadLeaving.hpp` works towards the wanted set and frees machines on the audio processor.
- `LoadMessages.hpp` exchanges wanted sets and answers between the processors.
- `LoadPages.hpp` draws the generic page and a file's own.
- `LoadGui.hpp` registers, shows and stops slots on the GUI processor.
- `LoadStatus.hpp` writes the status file, and says when to write.
- `LoadPackage.hpp` reads a manifest's content list and a page's artwork.
- `LoadCatalog.hpp` adds loaded machines to the engine chooser's list.
- `LoadOverlay.hpp` gives stock the presets and samples only a package has.
- `LoadFollow.hpp` loads and lets go what projects and tracks name.
- `LoadEntries.hpp` has the other entry points: startup, projects, presets, the frame, the board and the tick.

The SDK platform maintainers own this internal OP-XY 1.2.1 code.
Machine authors use the public headers in `sdk/include/opxy`.
See the [guide](../../../../docs/loadable.md) and the
[file standard](../../../../docs/loadable-standard.md).
