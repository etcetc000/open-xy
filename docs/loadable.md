# Machine files (xymod, experimental)

`sdk.py build --loadable <id>` (repeatable) links a machine or an [extension](#extensions) into a format-4 package
`<id>.xymod` and writes the [runtime contract](loadable-standard.md) files. The loader loads the kinds the
[package header](loadable-standard.md#package-format) names. What follows says synth where every kind does the same;
[a machine's part](#a-machines-part) and the sections after it say what differs. Shared state is a request block, and
the loader holds a synth's [voices](#voices), a pool larger than module memory included (up to 1 MiB a voice, within the
[heap budgets](#heap-budgets)). Track control, hidden pages, a Shift row and the device identity come from base services
every loader base links. SDK 1.x and 2.x synths, and SDK 2.x controllers,
load alike: the callbacks' C signatures are the same, so one base plays both. The loader draws affine
pages with closed, counted or quadratic paths, including full-canvas pages.
A synth whose page uses another drawing option, or that has a track stage or its own audio on screen, is
packaged [whole](#a-machines-part). Every enabled file is registered at start, and is loaded into stock's heap when a
project or a track names it ([loading](#loading)); with the `l2_loader` capability its hot code is copied
to L2 as a built-in synth's is ([L2](#l2)).

```sh
python sdk.py build --machine <fm2op> --machine <sift> --machine <karplus> --loadable sift --loadable karplus \
  --loadable-root /yaffs2 --stock-os <stock-1.2.1>/os.ldr --out <builds>/loader
```

The package's `candidate/` holds `open-xy/modules/<id>.xymod`,
`open-xy/settings.json` and `open-xy/state.json`, beside `os.ldr` and `content/`.
The module carries its display artwork, presets and aux presets in `CONT`; the base
serves them directly from the package ([Content](#content)), so nothing of a loaded
synth is written below `content/`. The default device root is `/yaffs2`.

A base with the loader has [full memory](abi-1.2.1.md#full-memory) unless `--memory standard` is given (in the
builder, unless **Use shared RAM** is turned off). `--memory expanded` is refused: it makes stock's heaps smaller, and
loaded synths live there. One `<id>.xymod` serves both layouts: a part reaches stock only through the base's export
table, so it holds no stock address, and packaging refuses one that does (`part_link.check_addresses`). Changing a base from
one layout to the other keeps the packages, `settings.json` and `state.json`; only how many synths fit differs ([heap budgets](#heap-budgets)).

### Standalone catalog packages

`sdk.py catalog package --out <folder>` builds a format-4 `<id>.xymod` (stating
[the lowest interface version it needs](loadable-standard.md#the-version-a-file-states), with its display artwork and presets in `CONT`) for every published extension and machine of a kind the loader loads that can be a file,
without `--stock-os` or a base firmware link. It names each one it skips, with the reason; naming such a machine with
`--id` is an error, as is any other failure. A kit builds a skipped machine into its base when the machine is in the
kit's collection. Each links against
a deterministic table covering every symbol in `sdk/abi/exports.json`, is checked with
`reference_loader.checked`, `reference_loader.place` and `reference_loader.place_gui`, and is recorded in
`<folder>/index.json` (`open-xy.catalog-packages`, schema version 1) with its catalog
source pin, whether it is Core or community, its tags, CPU figures and release date, format, interface version, file size, SHA-256, CRC-32, `needs` and memory
figures. `python -m tooling.loadable verify <folder>` re-checks every package in a folder
against its `index.json`.

```sh
python sdk.py catalog package --cache local/catalog --out <folder>
python -m tooling.loadable verify <folder>
```

### Browser previews

Beside each machine's package, `catalog package` writes `<id>.preview.json`
(`open-xy.package-preview`, schema version 1): the machine's artwork, its controls' positions, whether a press
pages, and the browser preview a kit gives a machine it links in, built with `--cxx` (Clang++ with wasm32; default
`clang++`). Its index row lists the file as `preview` (`file`, `bytes`, `sha256`) with the labels of the machine's
`controls` and its `icon`, which the builder's lists show without the file. The builder fetches the file only when
the machine's card scrolls into view, the machine is inspected or Configure opens with it selected, checks its size and
hash, and otherwise shows the machine's icon; inspecting the machine again fetches a failed file again. The site's
landing page plays the machine from it. A machine on a stock page and an extension have no
file; one whose preview fails to build is listed without, and named (`NO PREVIEW`). The file holds a developer's
grayscale design without its own display code (`grayscaleArtwork`), and marks one with it (`grayscaleCode`).
`--no-previews` writes none. An index without previews opens as before.

`sdk.py catalog previews --packages <folder> --out <new folder>` copies a packages folder with the preview files
added, each built from the catalog release its package was packaged from (a package from another release gets none).

### A grayscale design with its own display code

A page can recolour a file's artwork, not its code. So `catalog package` builds a machine whose grayscale design
[carries its own display headers](display.md#a-grayscale-design-with-its-own-display-headers) twice: `<id>.xymod` as
ever, and `<id>.grayscale.xymod` with the design's headers and artwork in place of the machine's, and a preview file of
that (`<id>.grayscale.preview.json`). Its index row lists them as `grayscale` (`file`, `bytes`, `sha256`, `crc32`,
`memory`, `preview`). Both files are the same machine to the device: the same ID, name, version, needs and imports. The
builder shows the second preview and installs the second file, as `modules/<id>.xymod`, while the machine is set to
grayscale. A design of artwork alone has no second file.

### Looks

The builder installs a machine file in the look chosen for its machine, as it does a linked machine: in grayscale,
before a ZIP or a Connect install writes the file, it replaces the artwork in the file's display (`CONT`) with the one
`selectArtwork` gives (a developer's grayscale design, or the automatic conversion) and packs the file again as
`container.pack` and `packing.with_content` do: the same sections but `CONT`, the manifest's `content` sizes and
`load_overhead`, `SUMS`, size and CRC-32. The automatic conversion changes only colours, so the page the device counts
(`svgBytes`) stays the same. A developer's design can be larger: it is used only while the page stays within the artwork
room and has no more `<text>` elements than the published page, as the device checks each page's texts against its
kernel heap when it shows the page (`parseSvg`); otherwise the device would show the generic page. It needs the
machine's preview file (its artwork). A file it cannot rewrite (one not packed as `container.pack` packs one, whose
display doesn't hold that artwork once, or whose design doesn't fit as above) is installed as published, and so is a
grayscale design with its own display code that lists no `grayscale` file: that machine stays in colour, as the page
says. One that lists it installs that file as published, checked against its listing; its preview files need to be
listed, as for any look, but not fetched. Packaging lists both previews of such a machine or neither.
The original look installs the published bytes. A preview file the site doesn't have (a 4xx answer) or that isn't the
one listed keeps its machine in colour, installed as published, as the page says. One that couldn't be fetched
(offline, a timeout, a 5xx answer), like a machine file that couldn't be fetched, is tried again the next time; a
build or install that needs it in grayscale stops and says so rather than install it in colour. A wrong or missing
machine file always stops it.

Connect compares each chosen machine's file on the OP–XY with the one the page would install in the chosen look: a
file sent in that look is up to date, and the published file, or one in another look, is updated. A file there that
isn't chosen is updated only for a newer release: a copy of this release in either look is up to date. A rewritten
file is the same for the same published file and look, and a refusal is not tried again while the page is open. While
step 4 fetches and rewrites the files it needs, a few at a time, it says so.

### Changing a loaded synth

The base holds nothing of a loaded synth, so rebuilding after a change to its source
changes only its `<id>.xymod` if its packaged content is unchanged. `os.ldr` and the JSON records come out the same
(with the same machine list and `--layout`). Install the first build as any other
([build](build.md#5-install), writing `os.ldr` to the boot partition), then for each change:

```sh
python sdk.py build --machine <fm2op> --machine <sift> --loadable sift \
  --layout <builds>/loader/layout.json --stock-os <stock-1.2.1>/os.ldr --out <builds>/loader --overwrite
python sdk.py device push <builds>/loader/candidate
```

`device push` merges the build's enabled modules and seeded numbers into the existing
records. When the records already agree, it transfers the changed package. Exit file
transfer and restart to load the new part. With XY Forever, start the first build with
[`xyf dev`](build.md#with-xy-forever) instead of writing it to the boot partition. Some versions of `xyf` refuse a
folder that holds machine files (`candidate/content/open-xy/`).

## What the base holds

**Nothing per machine, on either role.** The base links no unit, row, string or symbol
of a machine built with `--loadable`. Its number is its slot's ([numbers](#numbers)).
Stock calls a machine's callbacks without saying whose they are, so the loader writes
each slot a few instructions of its own for each
([`LoadEntryPoints.hpp`](../sdk/platform/opxy-1.2.1/loadable/LoadEntryPoints.hpp)). There are as many slots as enabled
modules, as far as [their tables have room](#heap-budgets), and on the GUI processor 627 more for
[machines that aren't here](#numbers): as many as two projects, the open one and the next, and stock's clipboard can name.
Without an enabled module those are taken once a project names such a machine. Each processor allocates
one block for its slot data and SDK tables, reported as `slots taken count= left-out= bytes=` in its log. The loader extends the tables
that `MachineTables.cpp` built at startup and adds the rows each machine needs. Tasks and the audio
interrupt search these tables without a lock, so a row never moves: one that goes has its number
replaced by `kEmptyRow`, which matches nothing, and its place is taken again only once nothing can
still be reading it (`hideRows`, `freeRows`). A slot's rows for a player, for track control and for
project companions stay for good, as others keep pointers to them.

### Numbers

A mod's number is `0x10000` and its slot, whatever its kind, for one session: files name it by ID. Smaller numbers are
stock's and those of the machines compiled into the base. Both processors make the same slots from the same files, so a
number means the same on both.

- **Stock's records.** Stock reads a machine's number as a 32-bit word and multiplies it to find the machine's record.
  Each place that does so asks for the table's base and bound by number
  ([`registration_stock.cpp.in`](../sdk/platform/opxy-1.2.1/runtime/registration_stock.cpp.in)): from `0x10000` on that is a table of
  the mods' own by slot (`sdk_mod_records`). A number past the last slot gives one more record, which is silent, so to
  stock every number from `0x10000` is valid.
- **The SDK's tables.** What the audio path asks of a number is an array index with a bound check, also for kits
  (`sdk_mod_marks`) and players (`slotNumbered`).
- **A machine a project names that has no slot** is one that is off, was removed or was never installed here. It gets the
  next slot on the GUI processor when the project opens, and the same ID gets the same one, until no project needs it
  ([`LoadMissing.hpp`](../sdk/platform/opxy-1.2.1/loadable/LoadMissing.hpp)). Its number is past the audio processor's slots, so silent
  there. Its page shows its name in the project, its ID, why it isn't here and its values. A save lists it again with
  the name and version the project had, and with its controls, its player's state and its step locks. The slot keeps that
  name and version too, for a track that is pasted into another project or comes back with an undo. The open project
  and the one being opened always find room: a slot that neither names, nor a pattern or sound in stock's clipboard, is
  given to another machine. What a track keeps of a player that isn't here goes by the player's ID and needs no slot
  until a pattern brings the player to the track.
- **A small number no machine of the base has**, in an `.xy` whose [companion](projects.md#companions) doesn't list it,
  means what `state.json` or the [fixed numbers](rules.md#identity) say.

Both processors use `prepareSlot` to read a file, as far as its [start](#loading) needs, and `publishSlot` to register
the result. The placement records used for relocation and diagnostics last only for that
registration. The slot retains the blocks containing live code and data.

**Audio role**, at its synth initializer, after the built-in engines register: reads
the contract files, then for each enabled ID in bytewise order reads the head and manifest of `<id>.xymod`
([loading](#loading)) and registers the engine with a record built from the manifest (name), the kind (record flag) and the
slot's number, whose factory is the slot's. Its parameter names and its LFO row (from `DESC`, so a loaded machine with five to
eight parameters routes LFOs on the audio role as when built in) come when it is loaded. The
slot's factory gives silent voices until the slot is active ([wanted set](#wanted-set)). A
refused file registers a silent record, named by its ID.

**GUI role**, at its screen initializer (`sdk_startup_screen`, after the built-in
screens and before aux startup, so built-in machines always keep their screen slots; the
experiment's logs show `synth-init gui`, `screen-init`, then the first project load): reads the same contract files and as much of each enabled module's file as the
audio role does, makes the same checks and registers, in the slot: its page (a stock screen object with the runtime's
method table, the generic page with asset `xymod.svg` until the machine is loaded), then the record (name from
the manifest, parameter names through the slot's trampoline) and its companion row. Loading it keeps
`DESC` (0.2-1 KB), places the GUI part when it can draw it (below), and adds
its synth control row (encoder cycles, enum steps, continuous and absent
masks, paged flag and a value formatter that reads `DESC`'s [captions](#the-file)) and LFO row. The catalog adapter and the owned-page check (`startup.cpp.in`) ask the runtime for
its registered slots. The preset check answers from the start plan, reading the contract
files when necessary. Stock's preset scan can
run at boot before the screen initializer registers anything, so an answer that waited for
registration would hide every loaded machine's factory presets, and with them its folder
in the instrument browser (device test 8). The GUI log records when the scan first asks
(`preset-check slots= registered=`). A failed file registers the same
way with the ID as name and no parameters. Each `gui slot` line ends with the page the slot
got: `display=part reason=ok at=<part> gui-bytes=<part, state, renderer, frame> part=<image
and bss> imports=<n>`, or `display=generic reason=<why>` (`DISPLAY_REASONS`: `no-part` no
readable `GUIP`, `no-display` no display record, `budget` beyond the SDK's limits,
`no-state` no display-state request, `no-artwork` missing `display/<asset>` in `CONT`,
`bad-part`, `bad-fixup`, `reach`, `needs-export` an
export this runtime lacks, `no-room`, `failed` the machine did not load). A later screen initializer re-registers the slots
without reading again.

**The part page** (a file whose `GUIP` the GUI role placed): the machine's own page, as
when built in. After the descriptor, the GUI role places the part (the same `placePart` as
the audio role, its own fix-ups and imports), its display state (`REQS` GUI block, zeroed)
and the run-time renderer: per node its leaf, per text slot its leaf and applied characters,
per palette entry its IDs, per path its geometry and key, then the frame (`draw::Frame` of
the record's budget). The page's asset is the record's artwork (`display/<name>.svg`,
read directly from `CONT`); each frame it fills the display input as `ScreenDrawing.hpp` does for a
synth, calls `display_render`, and when `display_valid` accepts the frame applies it to the
artwork and the header values. The page object is rebuilt in place as the part page at the start of the first
frame after the GUI role has placed it, without waiting for the audio role ([wanted set](#wanted-set)). So the
project a start opens shows its machine's own page from its first frame. A slot whose part isn't there yet shows
an empty page for a third of a second (`kPatience`), then the generic page with `<id>: loading`; one that can't run
shows the failure page (below) at once.
Cost on the GUI role (test 10's six): 4-12 KB per machine, part plus renderer.

**The generic page** (no usable `GUIP`): stock's four-control header
(titles and values, as on every synth page), then the machine's name, a status line, and
one row per parameter, `<label> <value>` (the value as the machine's own page shows it), in
two columns. Its artwork (`xymod.svg`) is embedded in the
base and never installed below `content/`. Any artwork in `CONT` is not drawn.

**A machine that did not load** keeps its slot, its record (silent on the audio
role) and its page, is admitted to the menu when the menu file names it, and its page's
status line says `<id>: <message>`, from the GUI role's own reason or, when only the
audio role failed, the reason in the audio role's answer: 1 `not installed`;
2-4 and 12-16 `damaged file`; 5, 6 `for another Open-XY`; 7, 20, 21 `needs a newer
Open-XY`; 8 `not for the OP-XY`; 9 `for another OS`; 10 `kind not supported`; 11 `wrong file
name`; 17 `does not fit in memory`; 18 `engine number taken`; 19 `too many machines`;
22 `turned off`; 23 `processors disagree`; 28 `over the memory budget`; 29 `blocked by <id>` and 30 `OS code differs`
(extensions only); 31 `restart to use it`, for a file replaced since the start; 32 `not in this Open-XY`, for a file that
imports a service this base doesn't link, named in the logs and the status file (`tooling/loadable/xymod.py` `MESSAGES`).

**A machine that hangs** before its start has counted as finished, 3 seconds after its machines are in use on each
processor, counts against it: after two such starts in a row the next start loads no machines (25). One that hangs
only later, when a track plays it, isn't held back at the next start. To start without it, turn it off: leave it out of
the selection and use **Build & copy to XY** in the [builder](builder.md#expert-mode), or set its `enabled` to `false` in
`open-xy/settings.json`. To start once with every machine off, copy
[`next-start.json`](loadable-standard.md#device-files) to `open-xy/`.

**A machine turned off** has no slot at the start and its file is not read. When a project names it, it gets one
([numbers](#numbers)): the project opens that track with the machine, whose page says `<id>: turned off`, and saving keeps
it. So does one whose file was removed or never here, and its page says `<id>: not installed`. The GUI's status file then lists
it as `off`. Its factory presets stay hidden.

## Loading

At its initializer each role registers every enabled file in bytewise ID order. Of a machine's file it reads only the
head and the manifest, about 1 KB, in one go, and checks those (`readManifest`): with a thousand mods, opening a file or
moving in it a second time takes seconds. They hold all that stock asks about a machine that
doesn't run: its kind and name, the CRC of its file, its [presets and default parameters](#content), and in `start_marks` what
the engine list and the project reader need to know of a kit or a sample engine. An [extension](#extensions) is read whole, placed and stays. So is, and then given back, a
file with something wrong in its head or manifest, which gives the reason, and one that states no known marks: a controller's,
whose track control row comes from its part, or one packaged before the field existed.

A machine's part is loaded when something names it, and the rest of its file is checked then:

- **A project** (`sdk_loader_project`, in stock's load job): the engines and players of every pattern of all 16 tracks.
  The GUI role loads its side in the call, asks the audio role for the same, and waits for it, `kLoadWait` (5 s) at
  most: then it opens with the rest silent and `loading`. No playing is interrupted: stock stops the old project first. The project a start opens
  can't wait, as no frame runs yet that could ask: its audio side follows within the first half second or so, silent until
  then under the machines' own pages.
- **A preset**, chosen, auditioned or the default one of a chosen engine (`sdk_loader_preset`, in stock's three
  [preset jobs](abi-1.2.1.md#preset-jobs)): the track plays its old sound until both roles have the machine, `kLoadWait` at
  most. A newer choice for the track ends the wait, and the old one is dropped. A preset whose machine is loaded, off or
  refused, or stock's own, waits for nothing.
- **A track** (`followTracks`, each frame): whatever else puts an engine, effect, controller or player there, such as a
  chooser for an effect or player, or a pattern change. The track is silent until both roles have it. Its page is the machine's own
  once the GUI role has it, a player's once both do.

The frame only asks. Reading, placing and giving back happen in stock's `bg_worker` on both roles. A loaded synth
[leaves](#leaving) once nothing uses it; other machines stay until the restart.

- **Read.** The whole file into a temporary block of stock's application heap (the bounded
  allocation sample analysis and heap voices use; lock `8c03e6f4`, allocate `8c048788`, free
  `8d4d2910`), its whole CRC checked, then given back.
- **Place.** What the role uses in heap blocks of the slot's own: the audio role the audio
  part (image and bss, its request blocks) and its L2 record ([L2](#l2)); the GUI role the
  descriptor, the GUI part and its renderer. A call out of a part that its `CALL` cannot reach
  from where the heap put it (+-16 MiB) goes through a veneer the
  loader writes after the part (`tooling/loadable/reference_loader.py` `place_part`, the reference, does the
  same). Then the code's caches are synced and the branch predictor is cleared: it keeps branches by
  address, and another part may have run there.
- **Refuse.** A refused file gives back every block its slot took. What is wrong with a file stands until the restart,
  whether the start or its first load finds it, as do a file that changed since the start (31) and roles that disagree (23).
  A file damaged past its manifest, or cut short, is registered like any other and refused when it is first loaded: its
  track is silent and its page says why. Only a refusal that depends on what else is in memory (`forNow`: no room
  (17), the budget (28), a call out of reach (15)) is for now: the next project or track that names the machine tries again.
  One without room that the open project names is also tried again whenever a machine has left.

In full memory a loaded block is cut from the high end of the heap's largest free piece (`sdkPoolLoadedMalloc`), so what
comes and goes doesn't split the room for samples. No reserve is kept for it. The cut is in stock's 32-byte units, since
stock gets both pieces back and hands their room out again.

### Leaving

A synth, drum kit, sample engine, send effect or note player gives its memory back on both processors when no pattern of any
track of the open project names it, nothing is bringing it there, and it is silent. Stock keeps pointers into a machine it has used,
and following one after its memory went crashes the OS, so every step waits for the one before, and whatever is unsure
is looked at again later. `kRest` is the margin, 3 s (`loader_source.LEAVE_MS`). It has to pass both without use and without sound, counted at
the same time: a silent machine leaves 3 to 3.5 s after its last use, one with a tail 3 s after that ends.

1. **Unused** (GUI, `followUse`): about three times a second all patterns are read. What was asked for by a project, a preset or a
   track counts as used until stock's worker rests. The first scan that misses a use counts as its end. After `kRest`
   without use the GUI role drops the machine from the [wanted set](#wanted-set), and changes nothing else.
2. **Silent** (audio, `look`, `inUse`): the machine runs on, so its notes and tails end as stock ends them. About every 21 ms one
   scan of the voices tells for all machines, wanted or not, since when each is silent. A sounding voice of
   stock's 27 uses an engine if it has its number or one of its objects. The audio engine word of a track is no sign of use:
   stock leaves it as it was when another engine is chosen there, until that one's first note. A send uses an effect while its
   number is the requested or the current one, or its object is the effect's: stock builds the next effect over the old one
   once it has faded it out, and calls no destructor.
3. **Hidden** (audio, `hide`): once it isn't wanted and `kRest` has passed without such a voice or send, the slot goes off and its rows
   are hidden, unless a last look with interrupts masked finds it in use. Its factory gives the silent object, or the waiting effect, so nothing
   new reaches the part. A sample engine's analysis runs in jobs of the worker that does this, so none is under way.
4. **Freed** (audio, `leave`): its L2 copy is removed, then 100 ms, two passes of the background loop and three audio blocks go by. No sounding
   voice or send may hold one of its objects. Free voices keep their last object, and stock still calls it at a note's start and at a
   note-off before the next block: those get the silent object, a kit's voices the one for kits, with interrupts masked. The telemetry endpoint drops
   the part's bank. Then the blocks go back and the answer says resting.
5. **The GUI's part** (`stopGui`, `workGui`): only after that answer, at the start of a frame and with stock's worker at rest, the
   page becomes the generic one, the rows go, and the project holds what the machine's controller kept. The worker frees
   the part 16 frames later, a player's not before the sequencer has ended two passes too.

**A player** runs on the GUI processor only, so steps 2 to 4 find nothing of it on the audio side. The GUI role counts it as used while a
pattern names it (word 13, tracks 1 to 8), while a track has its object, or while a track keeps its `State` ([lifecycle](machines/player.md#a-players-lifecycle)),
whose words may point into the part (`playerHeld`). So it is never taken from a track: stock does that when the track gets another player
or pattern, and releases the notes it held. With the transport stopped that can wait until the track is next played, and a `lifecycle` player stays until
the project changes. Stock's sequencer builds players at any time, so the last look (`letGo`) and turning it off happen with interrupts masked;
if a track took the player up again, it runs on, also while the audio role's part is away. The sequencer counts its passes with the transport
stopped too, so the wait always ends.

Used again before step 3, it was never gone. After it, it leaves first and is loaded again. A sample's analysis stays
with the sample until stock evicts it, so an engine that comes back finds it, or has it made again. A send whose effect was
set to none keeps that effect loaded, as stock keeps its object. Extensions always stay (`leaves`).

For development, `--loadable-leave MS` replaces the margin and fills freed blocks with an instruction the processor doesn't
have, so a late call stops the run. In full memory it also stops the run where stock's allocator gives out a block that
isn't on a 32-byte boundary.

### Heap budgets

The heap is stock's, shared with sample analysis, heap voices and the machines stock creates
(its aux machines and master FX among them), so the heap refusing a block is not the limit:
stock fails later, when it allocates. The machines and extensions loaded at one time therefore count against a
**heap budget**, one for each processor:

| Memory | Audio processor | GUI processor |
| --- | --- | --- |
| Standard | 5.5 MiB (`budgets.HEAP_BUDGET`) | 4.875 MiB (`budgets.GUI_BUDGET`) |
| Full | 16 MiB (`budgets.FULL_BUDGET`) | 16 MiB |

Development builds replace them all with `--loadable-heap-budget`. The audio processor's counts
the audio memory its manifest declares (`memory.audio` code, data and working: the image, bss,
the blocks its `REQS` name for the audio role and its voice pool; `budgets.counted_bytes`).
The GUI processor's budget is less the estimated GUI heap of the base's own compiled-in machines' and extensions' display
SVGs (`sdk_loader_built_in_gui_bytes`, computed with the same `budgets.artwork_bytes` formula so a base
carrying built-in drums, effects, players, or sample engines keeps the same safety buffer), counted from
the same file at the same time: it counts the page (`memory.gui` code, data, working and
`page`; `budgets.counted_gui_bytes`), which is the descriptor, the GUI part's image, bss and blocks and the
renderer. Its [artwork](#a-pages-artwork) isn't counted.
In standard memory the file, read whole into the same heap, counts too while it loads.
One that would cross its role's budget is refused with 28 (`over the memory budget`, `heap-budget` in the status file)
and tried again when it is next asked for. What the enabled files would take together doesn't count
(`budgets.budget_plan` still adds up every file, as if all were loaded).

**The slots' tables** take about 1.6 KB for each enabled module on the audio processor and 2 KB on the GUI processor,
and 1 MB there for machines that aren't here. In standard memory they count against each processor's budget
(`slot_block` in its status file) and may take half of the GUI processor's, which is room for over 700 modules. In full
memory they have 16 MiB of their own, for over 7,000 (`tablesRoom`). Past that the first ones by ID have a slot and the
rest are left out as `does not fit in memory` (17), the same ones on both processors (`slotsFit`). A project that names
one of those keeps it, as it keeps a machine that isn't here. So a long list never takes the memory the OS needs to start.

`status-audio.json` gives `heap_budget`, `budget_used`, `gui_budget`, `gui_used` and each module's
`counted` and `counted_gui` bytes, 0 for a machine not loaded since the start. A synth refused keeps its engine with the generic page. The runtime picks the
budgets by where its module region starts (`heapBudget()`, `guiBudget()`: below `84000000` is full
memory).

**Standard memory.** The figures come from hardware measurements on OS 1.2.1. On the audio processor, stock holds about
0.10–0.25 MB even under sample-heavy 8-track multisampler/drum projects, so `5.5 MiB` leaves >12 MB free
(the 72 synths the catalog then held, plus 2 MiB extra heap, passed the stress routine; 6 MiB more hung the OS).
On the GUI processor (18.0 MiB standard heap), stock holds ~6.7 MB at boot/empty project, and rises to **12.88 MB
(`12.28 MiB`)** peak when all 8 tracks hold unique heavy sample presets (4 large Multisamplers + 4 24-sample
Drum Kits), leaving **5.72 MiB** of actual heap for all Open-XY mods (built-in display SVGs plus loaded
synths). `GUI_BUDGET` and the room for one page's artwork are 5.5 MiB together (minus built-in SVGs), which keeps ~1 MiB of actual headroom even under
that 8-track sample-heavy worst case.

**Full memory.** Samples, the OS and loaded synths share one heap on each processor. Samples already leave the OS its
21 MiB there ([full memory](abi-1.2.1.md#full-memory)). What loaded synths hold is counted besides that
(`sdk_pool_state.loadedUsed`: their blocks, and the room for a page's artwork), so synths never use up the OS's part:
samples get less room, and a sample that does not fit is refused as stock refuses one when its own sample pool is full.
The 16 MiB is reasoned, not measured: the largest module a build accepts leaves a 128 MiB heap; less the OS's 21 MiB and
the 63 MiB stock itself has for samples, 44 MiB remain. 16 MiB is well inside that and about twice what the whole catalog
takes on the fuller processor.

`tools/loadable_stress.py` checks a budget on the device: with the OS running a start, it puts every loaded
engine on a track, seven at a time on tracks 2-8, plays each alone as it arrives and then the seven at full
polyphony, sets every master effect on FX I and II, visits each aux track, steps tracks through patterns
and plays every engine again, recording the USB audio. Projects named with `--project` load first, one after
another. It fails when the OS stops answering, a
played step is silent (its loudest 0.1 s is under the floor; alone, that names the synth) or the recording does
not cover a step; the start's `status-audio.json` and `crash.json`, read from the menu afterwards, say the rest.
A build with `--loadable-heap-budget` past the default tests a larger budget.

What a track plays there depends on the start's project too. A track left on a synth that is now off stays
silent, as designed. And track 1 is left alone: stock's `SET_SYNTH_ENGINE` message changes the engine the GUI
processor shows for it, but for track index 0 the audio processor's engine-change function is never called
(seen on an unmodified stock OS as well: the track goes on playing its old engine), so nothing set there is
what plays.

`--loadable-preload` (a development build, for [profiling](profiling.md#loaded-machines))
makes the GUI role, where stock's diagnostic runs, place every enabled file's audio part too,
and hand the benchmark its slots in bytewise ID order (`sdk_benchmark_loaded`: a slot's ID,
engine number and factory, only once it is active; it reads no file).

### Pages

Stock's table has room for 256 pages, but only compares their numbers. So a mod's page has a number past the table,
`0x10000` and its slot, for one start ([`ModPages.hpp`](../sdk/platform/opxy-1.2.1/runtime/ModPages.hpp)), and a table of
the mods' own holds it. The one that shows is also in the last place of stock's table, which nothing else has
(`Registration.cpp add_screen`, `ScreenOrder.hpp`, `showPage`). Pages never run out: projects store none, and the `page` in
`state.json` is only for an Open-XY before 0.9.5, which shows the mod there.

### A page's artwork

Stock parses the artwork of all pages when it starts and keeps the result for good. For a mod's page that took 19 to
356 KB of the GUI processor's heap, and 96 bytes of a smaller one for each `<text>` in it (a mutex, from the 512 KiB
heap of stock's kernel). An empty base leaves about 200 KB of the kernel's, so some 100 mods, off or refused ones
included, used it up and the start halted, with either memory layout.

So a slot's page has its artwork only while it shows, and a start spends none of the kernel's heap on a mod:

- Its page is in stock's table only while it shows ([pages](#pages)), so stock's pass doesn't see it.
- A page counts as ready without its artwork, a player's and a sample engine's own too: `sdk_screen_ready` is bound to
  the loader's `sdk_loader_screen_ready` for a part, as the compositor asks it before it names the page. The checks of a
  whole machine and an effect (`sdk_engine_ready`, `sdk_effect_ready`) are bound the same way, as the shared tables ask
  them for a machine whose page is hidden: an effect put on a send without its page showing gets its controls 5 to 8.
- The screen order names the page of each frame before the page draws (`sdk_screen_show`, [`screen_order.cpp.in`](../sdk/platform/opxy-1.2.1/display/screen_order.cpp.in)).
  Generic pages share one text cache, rebound on every artwork load.
  When that is another slot's, `showPage` frees the artwork of the last one, then has stock load this one's, set its
  letter spacing and set up the page, as at a start. The log names each (`page slot= us=`).
- A page whose artwork wouldn't fit shows the generic page: over `budgets.ARTWORK_ROOM` (640 KiB, more than any
  published mod's), or leaving the kernel's heap less than 64 KiB
  (`kKernelReserve`). Stock keeps the lowest its kernel's heap has been (`0x11800048`): with all 111 published mods
  enabled, it stayed at 198,320 bytes or more on both layouts while every synth, kit and sample engine showed its page
  (in an emulator), against 201,392 in a session on an empty base. So the reserve is far more than a session takes.


What stock keeps is estimated from the SVG's text (`budgets.artwork_bytes`: 4096 bytes, 256 an element, 16 an
attribute, 32 a path command). Measured for the catalog synths, the estimate is never under what stock
kept and ~18% over in total.

## Wanted set

Each role registers every enabled machine on its own without activating it: the audio role's factory stays the silent
one, the GUI role's page the generic one. What runs is then the GUI role's choice: the extensions, and each machine it
has [loaded](#loading) because a project or a track named it.

The roles exchange board messages (stock's sender `11a00ec0` on the board link `841460b4`, type `0xe0`, which
no stock handler takes). A message names the slots it is about, 7 bytes each: the slot (2 bytes), what it says of it (1)
and a CRC-32 (4). It goes in as many parts as it needs, each within the link's 249-byte payload: `[type, the set's
number (2), rows in all (2), first row here (2)]` and up to 34 rows, low bytes first (`contract::sendRows`).

| Message | What it says of a slot | When |
|---|---|---|
| set (3), GUI to audio | 1 wanted, with its file's CRC there; 2 the last crash on the GUI processor is blamed on it, with its CRC then | whenever it changes |
| answer (2), audio to GUI | 0 active, 1-63 the refusal's reason, 65 leaving; one it leaves out rests | after working on a set |

1. The audio role takes messages in the board receiver's default case (`8d5b18c4`, `sdk_loader_board`;
   every other type still reaches stock's handler). A message counts once all its parts have come in order. Its
   background tick (`sdk_loader_tick`, on the shared audio tick site `8c0ba4f4`) posts a job to stock's `bg_worker`
   (`8d4dd728`), which does the rest.
2. A wanted slot whose file has another CRC on the audio processor gives back its blocks and is `processors disagree`
   (23) until the next start. The first set also ends a one-shot `next-start.json`, which both roles have read by then,
   and has the audio role keep a skip after a crash on the GUI processor.
3. The job then brings every slot to where the newest set has it. A slot that is wanted is loaded and becomes active: its factory
   becomes the part's. One that isn't rests: a new note is silent and a new send is empty, while what already sounds
   ends as it would. A machine [leaves](#leaving) instead: it answers leaving (65), still running until it is silent, then resting. It looks for a newer set after every slot and starts again with that one, so a slot only an older
   set wanted doesn't start. An extension stays active once it is.
4. The GUI role doesn't wait for the answer to show a machine: at the start of the frame after its part is placed, the
   machine starts there, with its own page (`startPlaced`). Nothing on a page needs the audio role: the values are the
   project's, and meters and notes stay still until it plays. Extensions, which change stock's code, and players, which a track
   that has begun to use one keeps, start with the answer. The GUI role follows an answer to its newest set at the start of its
   next frame. A slot refused there shows the failure page, and the worker gives the blocks back. That slot's track control row is turned off
   first: its callbacks are in those blocks, and a project save would call them. What it kept
   until then is held for the project's saves (docs/projects.md, `open-xy.control`).

A set always names every slot that is wanted, so the newest alone says what to do, and repeating it changes nothing. The GUI
role sends it again each second until it has the answer to it. An older set or answer that arrives late is ignored by its number.

There is no time limit: until its set is answered, a machine is silent.

For development, `--loadable-disagree ID` makes the GUI role report that machine's CRC wrong, and
`--loadable-drop want|answer` leaves out the first message of that kind.

## Content

A loaded synth's artwork, presets, aux presets and engine-chooser entry stay inside its
`.xymod` (`CONT`): managers install nothing below `content/` for loaded synths. A start takes
what there is from the manifest (`readManifest`), without reading `CONT`: the paths in `content` and
`default_params`. The GUI role keeps the presets' paths, about 30 bytes each, and no content. If a manifest names a
file `CONT` lacks, stock lists it and then finds none, as with a deleted file. Packages carrying those entries declare
`content.artwork`, `content.presets` and `content.catalog` in `needs`, which the base
offers so an older base refuses them instead of missing their content.

- **Artwork:** `sdk_loader_svg` (at `svg_loader`'s file read, `0x8d56d6b6`) parses the
  embedded generic page for `xymod.svg` and reads `display/<asset>` from the slot's
  `.xymod` (re-checking the CRC taken at placement) when the page shows ([a page's artwork](#a-pages-artwork)).
  A missing `display/<asset>` falls back to the generic page (`display=generic reason=no-artwork`).
- **Engine chooser:** `sdk_loader_factory_json` (at `0x8d4e06e4`) splices each listed
  slot's `engine_types` entry into stock's `content/op1_factory.json` text while `db2`
  reads it, with the manifest's `name` and `default_params`: an effect or player always, an engine when `content` names its
  `presets/<id>/default.json`. The packager takes an engine's `default_params` from that preset and `verify` compares them. An
  engine without them is listed with every parameter at its centre.
- **Presets and aux presets:** `sdk_loader_dir_open`, `sdk_loader_dir_next` and
  `sdk_loader_dir_close` overlay each enabled slot's `presets/<id>/` and `aux_presets/`
  after any real folders on disk (real files win). `sdk_loader_preset_type` types a
  `CONT` preset from its slot without reading it (enforced by `verify`), and
  `FileManager::read_file`'s hooks (`sdk_loader_file_size_hook`, `sdk_loader_file_open`,
  `sdk_loader_file_read`) and `sdk_loader_content_read` (for `AuxTracks.cpp`) read
  selected presets directly from the `.xymod`.
- **Long menus:** the engine, effect and player lists are made once, one a frame, when the first project's machines are in
  use (`buildNextList`), not when a menu opens ([stock browser](abi-1.2.1.md#stock-browser)).

## Playback

After each wanted set, the audio role bypasses mixer callbacks when no kit has per-key sends
and no Drumline page or Sample Studio is active. The track stage still runs if the
stage table has entries. An empty drum table leaves engine classification to stock.

The background tick runs the stock service once, then shares a register save across
snapshot delivery, L2 maintenance and loader jobs. The snapshot service starts when
the first audio owner registers. Loading files and writing logs stay off the audio task.

## L2

A file may carry `L2PL` ([the file](#the-file)): its audio part's on-chip-loader blob, made by
the packer from the part's own link with the same tooling as the module's blobs
(`tooling/native/loaded.py` `l2_part`), every address in it relative to the part. In a build with the
`l2_loader` capability, the audio role resolves it at the placed part's address into a heap
block of the slot (`l2Prepare`: the record's own length and every part offset checked),
numbered with the slot's engine, and adds it to the loader when the slot is activated
(`sdk_l2_add`; the loader checks it again against fixed bounds). From then on the loader copies
it to L2 when a track selects the machine, and evicts it, as for a built-in synth. Without
`L2PL`, without the capability, or when the loader refuses the blob, the part runs from the heap.

The packager can redirect a long call or tail jump to a helper in the same L2 copy.
It checks both relocations and the linked instructions. The register must hold the
address only for calls until the call clobbers it or the caller restores it. Any
uncertain use keeps the original address. The existing address rows in `L2PL` cover
these targets. The heap copy remains valid after eviction. Repackage a machine to
pick up these call fixes and rebuild the base to update the shared voice loop.

The packager tries the 63 KiB arena first. A part too large for that arena can
still carry an L2 plan for a base with [wide L2](cpu-capabilities.md#l2_wide).
The runtime checks the available ranges on the processor. If the plan cannot fit,
the machine stays in the heap. An `accelerated` status means the runtime accepted
the plan. The module's `runs` in `status-audio.json` says where its entry points ran as the file was written.

Synths with separate audio and GUI parts share one voice adapter in L2
(`tooling/l2_loader.py` `POOL`, class 2, number `sdk_loaded_engine_id`). The loader
normally brings the adapter in first. When a single distinct engine fits in the
primary arena only by itself and the wide range is unavailable, the adapter runs
from external RAM so the engine can run on chip. Several tracks using the same
engine count once. Whole machines have their own adapters. Unused copies are
reclaimed as needed. The background monitor uses the index returned at registration and checks
that the same blob still occupies that entry.

The eight method tables in `sdk_loaded_vtables` cover every combination of release callback,
stereo output and output gain. Each voice handle is in its machine's pool and its last byte says which one it is,
so a method finds the machine from the handle. Moving the adapter to L2 redirects eight render words regardless of slot count.

The loader copies halfwords, so a table at an odd address or of an odd size stays in the heap
(the record's `tables_kept` says why), for a built-in blob as for a loaded one. Veneers in
`L2PL` that target a base export are encoded by export ordinal (`L2PL` 1.1) and patched to
the running base's export table in `l2Prepare`, so a package keeps L2 acceleration across
different bases on the same runtime interface.

## The records

See the [runtime contract](loadable-standard.md#device-files) for enablement, one-shot
requests, old projects' numbers and crash records. The loader gives each enabled ID a slot, in bytewise order.
`LoadContract.hpp` keeps the numbers and skips in this order as it reads them, and writes the state from those records
directly.

## The file

The [format-4 package](loadable-standard.md#package-format) uses magic `XYMD`, interface
1.0, and a JSON manifest. Its sections include `DESC` 1.5
(below), `REQS` (GUI blocks for display and track control, at most 4 per role), `AUDP`
(one `audio` entry, the callback table), optional `L2PL` 1.1, and optional `GUIP` 1.0
(the display unit `display_binding.cpp` with entries
`display_reset(state)`, `display_render(state, input, frame)`; with track control its `control_binding.cpp` and entries
`control_reset(state)`, `control(state, input, overlay)`, then `control_save(state, data, most)`,
`control_load(state, data, bytes)` when it keeps data with projects; header flag bit 0),
and `CONT`. The GUI part also takes the machine's own objects its display or control draws on, until none is
needed (`gui_objects`): weave's display runs its engine, butterfly's reads tables in its voice unit. The GUI role
then has its own copy, as it has of a built-in machine.

The interface (the export table, the callbacks' signatures and the layouts the runtime passes) is
versioned: a runtime loads a file that states its own major version and its minor or an older one (reasons 6 and 7;
[what each may change](loadable-standard.md#package-manifest-and-interface)). A fix in the base that leaves the
interface alone keeps the number, so loaded mods take it up with no rebuild. Version 1.0 is the first that later ones keep to; files of
the 0.x versions before it are built again. The runtime defines `___muldi3` itself (`sdk_muldi3`; `defined_by` in
`sdk/abi/exports.json`).

Every loader base (`sdk.py build --loader-base`, and every builder build with a machine from a file) links the services
behind the exports that a packaged machine can use, so a file does not name them in `needs`. In a build made with
`--loadable <id>` and without `--loader-base`, only the services that the named machines use are linked; an export of any
other (`services` in `exports.json`) is bound to `kit_missing`, and a file that imports it is refused (32), but for one
whose 0 means none, bound to `kit_absent`, which answers 0. Other files belong on a loader base.
`packing.without_gui` writes the same file without `GUIP` (for a test, or what an older
runtime sees). The part is linked twice, 0x12340 apart, keeping relocations (`ld -q`); every
relocation in the image becomes a fix-up by base, and any other changed byte refuses the
build; `place` (the reference loader) must reproduce the link at the area's start.

**Stock's memory.** A part reaches stock only through the exports `stock_<address>`, in SDRAM and in the chip's L1 and L2
memory alike, and each base binds them to where its own stock OS has that routine or data. A number inside a file would be
wrong for good wherever the OS has moved, so the packer refuses one (`part_link.check_addresses`): it reads the linked
code, takes every constant that a register is loaded with, and names the function and the value when that is an address in
the chip's memory (`ON_CHIP` in [`l1_decode.py`](../tooling/l1_decode.py)). It can't tell a sound's number from an address:
one that happens to fall there is refused too, and the message says to add 0x10000 to it, 0.003% of full scale. Not read are
data, which holds tables of any numbers, and constants in stock's SDRAM, where many of a sound's numbers fall: a machine's
sources can't name a stock symbol, and SDK source has no such number (`tests/test_stock_symbols.py`).

The [boot ROM's float routines](api.md#rom-float) belong to the chip and not to an OS, but a file reaches them through the
base's exports `opxy_rom_<name>` too, so the base alone knows where they are. The packer refuses a number in the part of the
ROM that holds them in the same way (`ROM_ROUTINES` in [`rom_float.py`](../tooling/rom_float.py)).

### A machine's part

A synth's file holds what the base's own adapter calls, so the base's fixes to voices and pages reach it. Two
features don't fit that split: a [track stage](machines/synth.md#track-stage), and a page the base's renderer can't
draw or that shows the synth's own audio. A synth that declares one is packaged whole (`tooling/loadable/eligible.py` `whole`),
as every other kind is (those the loader loads are in `KINDS`), and its kind code is 16. Such a file holds the machine as a build links it in: its adapter, sources, page and
`record.cpp`, in one part, `MACH` 1.0, whose one entry is its `MachineRecord`. Both processors place the whole part. They read a copy of the record and of the
tables it points to, as long as this base's, with the fields zero that the file's minor version did not have yet
(`placedTable`), in a block after the part.

- **Imports.** The interface exports what the adapters of every kind of published machine import, enabled or not, so
  enabling a kind leaves its version alone. A part with the sample kernel (`opxy/sampling/Kernel.hpp`) carries its own copy.
- **Boot ROM float.** Every loader base links the entries to the chip's [boot ROM routines](api.md#rom-float)
  (`rom_float`), which a synth's parts and any other file import through the export table if the machine declares `romFloat`. Its on-chip
  copy reaches them through veneers, and its audio stack bound counts the routines' stack.
- **Last control touched.** Every loader base captures it and exports its reader (`control_interaction`), so a synth's
  screen in a file can use [`opxy/ui/ControlInteraction.hpp`](display.md#the-last-control-touched). Presses and turns are
  recorded under the number the device gave the synth.
- **Device identity.** Every loader base links the [device identity](api.md#device-identity) service (`device_identity`)
  and exports its reader, which a file of any kind imports by its export ordinal if the machine declares
  `deviceIdentity` or `deviceSeed`. A file
  reads the base's copy on each processor, so it gets the same bytes at the same time as a built-in machine.
- **Numbers.** The part is linked without the number and the page its slot gets (`machine_numbers`): each use of one is a
  fix-up of base 3 (index 0 the number, 1 the page). A stock page's number is a constant.
- **Registering.** The slot registers with stock under its own number, name, page and factory, as a synth's does. The
  part's registrar is bound to the loader's (`defined_by` in `sdk/abi/exports.json`), which only hands the `Record` it is
  given to the slot, so stock holds nothing of the part before it is [active](#wanted-set).
- **Activating.** The slot's factory answers with the part's (the voice index and the note's track, which kits and
  sample engines keep) and the GUI role registers its own page over the slot's. Until then, and in a refused slot, it
  shows the generic page and its voices are silent. A machine on a stock page moves its slot there now.
- **Rows.** Its rows join the shared tables (`showRows`) at activation on the audio role, and at registration on the GUI
  role, as a synth's do: stock loads the project before the audio role answers, and must know a kit as one by then. A
  machine refused after that has its rows taken out before its part is freed (`hideRows`), but for its track control
  row, which says it isn't ready and whose callbacks then do nothing. A kit's number is known as a kit's from
  registration on, whatever becomes of its part.
- **Not active.** The step locks a project holds for a machine that is missing, off or refused stay in it
  (`sdk_engine_waiting`, [open-xy.locks](projects.md#open-xylocks)).
- **Services.** Every loader base (`sdk.py build --loader-base`, and every builder build with a machine from a file) links the services a published machine of any kind can need, whichever machines it
  names and whether or not the kind is enabled (`LOADER_BASE_USERS`; the builder has the same list). Those of kits,
  sample engines, players, audio on screen and track stages take 48,980 bytes of code and data and 154,136 of zeroed
  memory on each processor, with either memory layout. An export whose service a base leaves out (a `--loadable` build
  links only its machines' services) is bound to `kit_missing`, and a file that imports it is refused (32), but for one
  whose 0 means none to a mod, which a link binds to `kit_absent` (`loader_source.answers_none`).
- **What stays in the part.** The shared tables' rows, the page's object and vtable, and an effect's or voice's own vtable
  point into it, so it stays placed while anything can reach them ([leaving](#leaving)). A record's diagnostic runs are not read.

`place_machine` is the reference loader's.

### Sample engines

An engine with a screen of its own shows it once it is active, by its number (`sdk_loader_sample_screen`).

[Samples an engine ships](rules.md#own-samples) are in its file too, in `CONT` as `samples/<id>/<name>.wav`. Stock
keeps a sample's file open and reads from it as it goes, so its WAV reader's open and seek (`sdk_loader_wav_open`,
`sdk_loader_wav_seek`) give it the `.xymod`, opened where the sample starts. A file at the same path in `content/` wins,
and a mod that is off still gives its samples, as a project may use one in another engine.

### Send effects

Stock builds an effect in a send's own 480 bytes when a project or the FX list picks it, which can be before it
is [active](#wanted-set). Until it is, and in a refused slot, the slot's factory builds an object that leaves the
send's sound alone and its dry level full (`waiting effect` in `LoadStandIns.hpp`); once the effect is active, that
object's next block builds the real one in its place. A project that uses an effect that is off, missing or refused keeps
its number and its settings, and plays it again when the file is back.

An effect that shows its own audio (`audioTransport`) keeps its snapshot banks in its part, and its row joins
`sdk_audio_owners` with its other rows, as a whole synth's does.

With [L2 buffers](cpu-capabilities.md#l2_data), the base binds the existing scratch import to the
send buffer service. A file built before this change uses the same import and needs no rebuild.
Only the two audio sends can take a region. A miss or a failed bank check keeps stock scratch.

In a build with the deprecated [`idle`](cpu-capabilities.md#idle) capability a loaded effect gets stock's 6 s hold, so a
longer tail is cut off.

### Extensions

An [extension](extensions.md)'s file (kind code 5) holds its sources in `MACH`, whose one entry is its `ExtensionRecord`
([`ExtensionRecord.hpp`](../sdk/platform/common/extension/ExtensionRecord.hpp)): its ID, the claims and actions it may
use, its `hooks`, and its motion callback, live input processor, master processor, Drumline page and Sample Studio editor and player when it has them. A build with the extension built in has the same record in its collection, so one table
([`ExtensionRuntime.cpp`](../sdk/platform/common/extension/ExtensionRuntime.cpp)) calls both.

- **Rows.** The table has a row on each processor for the built-in extensions first, always active, then for each enabled
  file in ID order, which is also the order they are called in. The loader brings the memory for its own
  (`sdkExtensionsGrow`), so there is no most.
- **No numbers.** It has no engine number, page or menu entry. Stock's tables never see it.
- **Conflicts.** Its file holds its row when it is placed. When a row before it has one of its claims, an exclusive action
  it asks for, or its ID, it is refused (29), and the one that was first stays on. Built-in extensions are always first.
- **Activating.** A held row is called by nothing. Both processors make it [active](#wanted-set) at the start, and an
  extension that is refused then gives its row back before its part is freed.
- **Saying so.** With no page to say it on, the ones that are off for any reason but a start without modules are named in
  stock's popup for two seconds after the start: `<id>: <message>`, or `<n> extensions off`.
- **Crashes.** An exception inside its callback is blamed on it, also in the SDK's or stock's code the callback called.
  A live input processor runs in stock's audio block, where only an exception in its own code is.
- **Live input.** The base links the [motion](extensions.md#subscribe-to-motion), input monitor and
  [live input](extensions.md#live-input-processor) services, whose hooks are part of its image and do nothing while no
  active extension uses them. One extension may have the `monitor_input` action and one a live input processor: the next
  is refused (29). The GUI processor reads the monitor's saved choice when the extension becomes active, so a file that
  is off or refused never monitors and its `user/<id>.cfg` stays as it was.
- **Master processors.** Any number may be on, listed in the [`filter` selector](extensions/master-filter.md) in row
  order. A processor's number is its row, the same on both processors, so a refused file leaves a gap and changes no
  other's number. One with the `state_id` or artwork file name of an earlier one is refused (29). Its artwork is served
  from `CONT` by file name, and counts against the GUI processor's budget as a machine's page does. The first project
  loads before any file is active: its choice waits, with stock's EQ playing, and takes over with the usual fade
  when the extension becomes active. While the file is off, refused or missing, saving the project keeps the choice as it was;
  choosing in the `filter` selector replaces it.
- **Drumline page.** One extension may give stock Drumline its [second page](extensions/drumline-page.md); the next is
  refused (29). While none is active, Drumline sounds and edits as stock's, and what pads and steps hold for a page is
  neither read nor changed, so saving a project with the file off loses nothing. A voice that began before the page
  was active stays stock's to its end.
- **Sample Studio.** One extension may give stock's sample library its [editor and player](extensions/sample-studio.md);
  the next is refused (29). Its artwork is served from `CONT` and counted as a master processor's is, so a file is not both.
  The services of `opxy/extension/SampleStudio.hpp` that the published one uses are exports. While none is active, the library's
  keys and screen are stock's and no sample file is touched.
- **Mixer.** Stock's mixer runs without the base's hooks unless a kit with sends, a Drumline page or a Sample Studio
  is active.
- **Capabilities.** A file may ask for `aux_brain` and `long_samples` ([settings extensions](extensions.md#settings-extensions)
  too, which have no code). Both only replace whole instructions of stock's code, seven in all. The base links what they
  call and holds the fixed table of them ([`LoadSites.hpp`](../sdk/platform/opxy-1.2.1/loadable/LoadSites.hpp), from the
  firmware profile), so a file names a capability and never an address or bytes. When its file is placed, every site of
  the capability must hold stock's instruction or the base's own, else nothing is written and the file is refused (30).
  `long_samples` is written then, on both processors, before stock opens the first project; `aux_brain` when the
  extension becomes active, on the GUI processor alone. A refused file's sites get stock's instructions back. An image
  with the capability built in already holds the base's bytes and keeps them. A build with the loader refuses a
  [`hot_code`](cpu-capabilities.md#hot_code) plan that copies one of these sites, whose copy would keep stock's instruction.

A file can't have other capabilities or the `checkpoint` action yet: these are parts of the base (`eligible.EXTENSION_REFUSED`, `disqualified_extension`). Such an extension is built in, beside the files.

### Four LFOs

`multi_lfo` is a part of every loader base, off: its hooks ask first and otherwise do what stock does. An extension's file
only turns it on (`ExtensionRecord::lfos`, `uses` in the manifest). The GUI processor's loader then takes the memory it works
in, `lfo_room_bytes`, from the slot's heap budget. The audio processor needs no slot heap for Four LFOs.
The base chooses [fast memory](cpu-capabilities.md#l2_data) automatically. A second such file conflicts with the first
(29). Only firmware without the startup loader can have the capability built in.

While it is off, the GUI processor keeps a project's `open-xy.lfo-copies` section as it was read, and a save writes it back.

Several tasks of the GUI processor change the feature's state, so each takes it in turn (`multi_lfo::Turn`). The sequencer
never waits: a step it reaches meanwhile runs when the turn ends.

### Note players

A player registers nothing with stock: a row in the shared player table (`sdk_players`) and its page are all of it.
Its slot has that row from the moment the start's plan is read, before stock reads a project, and whether or not its
file is there: stock replaces a player type no row has with Arpeggio. A [project](project-file.md) records each type by the
slot's ID, so a project saved where the player had another
number opens with it.

- **While it is not active**, and for good in a refused slot, the row gives a player of the base's own
  (`waiting_players`): a stock Maestro that tells stock it takes no notes, so the track's instrument plays and
  releases each as it does with no player. Its encoders turn nothing, so the project keeps the player's values, and its page is the
  generic one. Nothing of it points into the part.
- **Once it is activated**, the row gives the part's player. An object stock built before then becomes the player's at
  its next call, on the sequencer's thread, set up as a new one is (`sdk_player_become`). Notes held on the track end
  then, as when stock changes a track's player: their release would go to the player.
- **What is in use after a move away.** The object on a track holds the part's method table until stock builds another
  one there, so the part [stays](#leaving) until then.
- **What a project saved for it** (`projectState`). A project loaded before the player is activated, or without its
  file, gives its bytes to the base's own player, which holds them in the object's `State` as they came and saves
  them again as they are. Activation hands them to the player's `load` (`giveSavedStates`), for a track's player and
  the copies a track keeps of others.
- **Where a note came from** (`noteSource`). Every loader base links the `player_source` service, so a player's press
  reads where its note came from as it does built in.
- **Pattern loops** (`patternLoop`). Every loader base links the `player_loops` service, which tells the track's player
  of each new pass through its pattern and each transport start, whichever player it is.
- **Shift buttons** (`shiftButtons`). Every loader base links the `player_buttons` service, which counts the presses of
  the buttons the selected track's player claims in its record. A waiting player claims none, so stock has them.
- **Tones moved in pitch** (`tonePitch`). Every loader base links the `tone_pitch` and `tone_voices` services. The
  audio side's hooks run for every voice whether or not a player gives offsets, and a loaded kit declaring `tonePitch`
  reads the offsets a player gives, as it does beside a built-in one.
- **More saved with the project, and extra state** (`projectStateBytes`, `stateExtraBytes`). The manifest states the
  player's room and extra state (`"player": {"project_bytes": n, "extra_bytes": e}`), up to the 4,096 bytes of each a
  player may declare; a loader refuses a manifest past that by the field (reason 21). The file holds its extra state's
  banks, and asks the base which track's slot a `State` is in (`sdk_player_state_track`). A room above 1,024 bytes
  takes the project service's buffers from the loader's heap for the slot (`LoadRooms.hpp`), which the manifest counts
  in its GUI memory: when the file is placed (refused, 17, without the room), or when a project gives the slot more
  bytes than 1,024 before then. The waiting player keeps what its `State` cannot hold in those buffers, a bank for
  each track. They go back with the part, once no track holds the waiting player or a copy of a `State`; an entry
  still waiting there for its track's build moves to a spilled block first (below). A slot whose part was never placed
  keeps them until the restart.
- **Saved bytes without a room.** A slot whose file stated nothing (missing, off, or refused before its manifest was
  read) takes no room: its player cannot run. Nor does one whose room the heap or the GUI budget refuses. A track's
  entry for such a player is spilled instead, a heap block of the entry's own size in steps of 1,024 bytes, and so is
  each kept copy of it (a track's copy of a player it switched away from), which installs with its words. The
  track's entry becomes such a copy when the track gets another player. The next
  save writes them again as they came, and the player's own load gets them when its slot is activated. A project
  change gives them back, and so does a save once the player has its room. A block a player's build lets go (another
  player on the track) goes back at the next save or load, on the worker, never on the sequencer's task. Rooms held apart from a placed slot and
  spilled blocks count against the GUI budget. Only when there is no memory for a block are its bytes lost at the
  next save, and stock's popup says `players not kept`.
- **Options.** A player that declares an option whose service no loader base links is refused when it is packaged
  (`PLAYER_REFUSED`): `globalState`.

### Whole synths

A whole synth registers its engine as one in parts does, but its voices, page and controls are its own adapter's, as in
a build that links it in. Its [track stage](machines/synth.md#track-stage) joins `sdk_track_stages` when it is
activated. A track that looked for its engine's stage before then looks again, because the table has grown; a track
whose stage is running keeps it. Until a loaded synth has one, each track's call returns without looking.

The stage table holds a copy of the registration row. A packaged stage therefore
calls through a pointer in the machine file's RAM image. When both the voice
and the stage fit in the primary arena, the packager includes the stage as a
second entry in the same L2 plan. Eviction restores both original pointers.
If the combined plan cannot be built, the packager retries the voice alone.

### Voices

The voices of a loaded synth in parts are the base's, the same pool every built-in synth's adapter inlines
(`sdk/platform/opxy-1.2.1/audio/VoicePool.hpp`): the 256 handles stock calls, the method table, the
pool (sweep, steal, the one-block fade of a taken note), voice zeroing, the Shift row's words
(`SynthShift.hpp` `play`) and stock's pitch increments, around the file's engine
(`LoadedVoices.hpp`). So a fix to that glue reaches every loaded synth with a new base, its
file unchanged (`tests/test_loaded_voices.py` links one build of a synth's voice unit with two
bases that differ in a stand-in, and builds its file against both, byte for byte the same).

The audio part's one entry, `audio`, is a table of five callbacks with fixed C signatures
(`loaded_voice.cpp.in`, generated per synth): `initialize`, `start`, `destroy` (each
`(voice, shared, owner)`), `render(voice, shared, owner, output, controls, increments)` and
`release` (null without `releaseCallback`). `controls` are the eight parameter words, then a
Shift row's eight. The base reads the table at each call, so the on-chip loader re-points its
render word at the copy in L2 as it did a method table's (`tooling/l2_hot.py` `LOADED_VTABLE`),
and the eight shared render words at the pool's copy (`POOL_VTABLES`).

A split synth that opts in to [strike velocity](machines/synth.md#lifecycle)
requires `synth.velocity` in its manifest and sets flag 16 in `DESC`. For
that file alone, the base packs the strike (1–127) into the high 16 bits
of the third argument to `start`. The file's adapter calls `note` with the
strike and passes the original voice ID (1–256) to the engine's `start`.
Other files still receive the voice ID alone.

`DESC` 1.4's voice record says what the base holds: the voice's bytes, alignment and zeroed
prefix (`zeroed_bytes`, [API](api.md)), the voice capacity, the shared state's bytes and
alignment, and the output level (the packer reads the zeroed prefix and shared alignment from the
compiled part, `packing.voice_record`). The audio role takes one heap block per synth for its pool, voices
and shared state, all zeroed (`loaded::blockBytes`: about 3.5 KB plus the voices, at most 28,
and the shared state); a record it cannot hold refuses the file (12). A pool larger than a build keeps in module
memory is held the same way, never in the [stock heap's arena](rules.md#memory-and-limits) a built-in synth reserves: it counts
in the slot's budget and goes back when the synth [leaves](#leaving). A whole synth's voices are in its part's bss,
which both processors place.

`L2PL` 1.1: the audio part's L2 blob (`tooling/loadable/container.py` `encode_l2pl`, `decode_l2pl`), six
words (blob bytes, then the counts of segments, entries, patches, internal addresses and part
veneer halves) and rows of words: per segment its part offset, bytes and blob offset; per
entry the part offsets of the vtable word and of the function it names, and its blob offset;
per patch an offset and a value; per internal address (table or code) its blob offset, high or low half, and
target blob offset; per part veneer half its blob offset, high or low half, and target part
offset (a veneer into the part's code left in the heap); optionally followed by an export
veneer half count and rows of (blob offset, high or low half, export ordinal) for veneers
calling base exports, which `l2Prepare` resolves through `kExports[ordinal]`. Every offset
is inside the part, the blob or the record, and every ordinal is within the export table; an
invalid or unrecognized record falls back to RAM. The loader's limits apply (`L2PL_LIMITS`).

`DESC` 1.1: a head of eight words (record flag, output peak, flags: 1 stereo, 2 release
callback, 4 press, 8 paged, 16 strike velocity; hidden pages; parameter count; head bytes; parameter record
bytes; choice count), one 20-byte record per parameter (label, 16 bytes NUL-terminated;
the slot its encoder press moves to; enum steps; LFO strip position; flags: 1
continuous, 2 absent), then the choices the captions name, 16 bytes each. Both roles check it
(`desc_valid`).

`DESC` 1.2 adds two head words (head bytes 40): the display record's offset in `DESC` and its
bytes (0, 0 without a GUI part). The display record (`DISPLAY`, 96 bytes): its bytes, `paths`,
`points`, `nodes`, `texts`, `palette`, flags (1: pad sends as percent), the frame's bytes, the
artwork ID stem and the artwork file, 32 bytes each, NUL-terminated. Only the GUI role reads
it (`display_of`); a bad record means the generic page, never a refused file.

`DESC` 1.3 adds four head words (head bytes 56): the track control record's offset and bytes,
then the Shift row record's (0, 0: none). Track control (`CONTROL`, 52 bytes): saved bytes, the
aux tracks it may take over (a bit per track index), flags (1 unique, 2 shared LFO, 4 input
notes), the eight controls' defaults on an aux track, then (`DESC` 1.4) the control state's
bytes and alignment. The GUI role adds the slot's row to the track control table from it and
the part's control entries (`addControl`), as `adapters.track_control_row` writes a built-in
one's; without the GUI part it does not control.
Shift row (`SHIFT`, 148 bytes): count, each control's choices and default field, then eight
16-byte titles; the GUI role points the slot's synth control row at it (`SynthShift`), and the
audio role's voice pool plays it ([voices](#voices)).

`DESC` 1.4 adds two more (head bytes 64): the voice record's offset and bytes (`VOICE`, 24
bytes in 1.4: voice bytes, voice alignment, zeroed prefix, capacity, shared bytes, shared
alignment). `DESC` 1.5 appends the output level (`resources.outputGainDb` as Q31, 0 for stock's
own), which the voice pool answers stock's level method with. Both roles check the record
(`LoadedVoices.hpp` `valid`, `descriptors.voice_valid`): every file has one.

`DESC` 1.5 also adds the captions (head bytes 72): how each value reads. A 16-byte row per saved
slot, the eight parameters and then the eight Shift entries (`CAPTION`: style, decimal places,
flags with 1 for a sign on every value, a zero byte, count, first and an 8-byte suffix), then the
32-bit values some rows use. The styles are stock's percentage, a choice, a musical division, a
ratio, an amount, and SDK 2.x's numbers, values, and values with a unit. The runtime builds the
parameter's own SDK descriptor from the row and formats it with the code a built-in synth links
(`captionOf`, `opxy/parameters/Caption.hpp`), so a loaded synth reads as the same synth built in.
Both roles check the rows (`captions_valid`).

### Display and track control

As for the voices, the GUI role's glue is the base's. A loaded synth's display unit holds only
its `display_reset` and `display` behind the two entries; the base clears the frame's path keys
on a reset and checks every frame before applying it (`LoadPages.hpp` `frame_valid`, the
checks of `draw::valid` on the display record's frame). With track control, the base holds the
control state, a copy per track (16, aux tracks included) or one for a unique machine, in the
GUI request block of purpose 4 sized from the control record, and calls the part's callbacks
on the copy it picks through per-slot functions with the track control table's signatures; it
bounds what `control_save` may keep to the saved bytes.

The display descriptor's flags say that a page has affine nodes, counted paths, quadratic commands or the full canvas. For a quadratic path the descriptor's
points word stores the command capacity. The base validates frame bounds and
the artwork's preallocated command vector before updating it. Full-canvas
pages read the same synth controls without writing stock header text.

Loader reasons: 1 no file, 2 bad header, 3 bad length, 4 CRC mismatch, 5 standard
version, 6 interface major differs, 7 interface minor above this base's, 8 other device, 9 other stock OS, 10 kind,
11 ID mismatch, 12 bad sections, 13 bad part, 14 bad fix-up, 15 call out of range,
16 bad import, 17 no room (the heap refused a block), 18 number refused (by the registrar), 19 no free slot (up to 0.9.8),
20 unknown required section, 21 missing capability, 22 turned off, 23 processors
disagree, 24 skipped after a crash, 25 modules off this start, 26 no number (up to 0.9.8),
27 missing import, 28 over the heap budget, 29 conflict, 30 stock code differs, 31 file changed, and 32 an import
whose service this base doesn't link (`placePart`: the export is bound to `kit_missing`; the log's `needs=` and the
status file's `missing-export:<name>` name it).

## Logs

`open-xy/logs/audio.log` (audio role): the start plan, one line
per slot (`slot <k> <id> engine= page= ready ms= name= heap=<its blocks' bytes> at=<part>
file=<bytes> fixups= veneers= l2-bytes=<blob>|l2-none=<why>|l2=off bytes=<read> copy-at=<the
temporary block> read-us= check-us= place-us= sync-us= registered=`, the cycle clock taken as
400 MHz, `... head ms= name= bytes=<the file's>` and the stages for one read no further than its manifest, or
`... failed reason=<n> [needs=<capability>] registered=`), and `heap prepared=<bytes>` with what the start
took: `t=`, `list-ms=` tidying the folders, `plan-ms=` the contract files and the packages' heads, `slots-ms=` all slots,
and of those the four stages. Then
`compare t= gui slots=<n>` and a line per slot that is off (`slot <k> <id> off reason=<n>`,
with what the GUI role reported), a line on either role whenever one is loaded (`load t= slot <k> <id> ms= heap= at=`
and the stages, or `refused reason=`), a line whenever a slot changes (`slot <k> <id> active|resting l2-added=<1 or 0>`),
`wanted set <number> done t= heap used=` for the first set, and from then
on a line whenever a machine has left (`leave t= slot <k> <id> heap used=`; the GUI's log says `gui t= slot <k> <id> unused`).
Where an active machine's code runs is `runs` in `status-audio.json`: `l2`, `ram`, `ram-l2-full` (L2 had no room for it),
`ram-no-blob` or `ram-no-l2-loader`, as it was when the file was written.

`open-xy/logs/gui.log` (GUI): the start plan, one line per slot (`gui slot <k> <id> engine=
page= ms= name= bytes= read-us= check-us= place-us= sync-us= parameters=`, then `display=part
reason=ok at=<part> heap= part= imports= veneers=` or `display=generic reason=<why>`
(`DISPLAY_REASONS`: `no-part` no readable `GUIP`, `no-display` no display record, `budget`
beyond the SDK's limits, `no-state` no display-state request, `no-artwork` missing artwork in `CONT`,
`bad-part`, `bad-fixup`, `reach`,
`needs-export` an export this runtime lacks, `no-room`, `failed` the machine did not load), in a
preloading build `audio-at= audio-bytes=` (the audio part's place, which the CPU comparison
reads), `head` for one read no further than its manifest, then `screen= registered=`; or `... failed reason=<n> shows=<id>:
<message>`), `gui heap prepared=` with the same times as the audio role's, `manifests-ms=` for reading the heads and
manifests and `folders-ms=` for listing the presets to stock among them, `gui ready t= slots=`, and at the first answer `answer t=`, a line per slot as it changes (`gui t= slot <k> <id> active display=part|generic` when it starts here, `audio reason=<n>`
with the answer, for an extension or a player with `active` too, or with `off shows=<id>: <message>`) and `gui heap used=`. Boot and project events (a project load:
 `project-load slots=<n> uses=<slots> companion=<none | other | applied>`, the
 start's slots its patterns name, and what its numbers meant: as saved, for another OS version, or translated), the
 preset check (`preset-check slots= registered=`). Both logs are kept in RAM (at most 128 KiB and 384 bytes a module, then
 `full`) and rewritten whole.

The audio processor writes both files at the start, before and after its first set. From then on each processor writes its
status file and then its log once nothing has been loaded, left or changed for
2 seconds, and 30 seconds after the first change at the latest. So a failed load is in both files 2 to 30 seconds later.
The same worker loads modules: a write gives way to a waiting load, keeps the old file and starts again after it. One that
is 30 seconds late doesn't.

### Finding a hang at start

A start that hangs leaves no log: each is kept in RAM and written once its processor gets that far. To find the place:

1. Don't start the OS again before copying `open-xy/logs`: the next start rewrites the files.
2. Don't conclude that the last change is at fault because the build without it starts. Any change moves the code after
   it. Take the change's call out in place, so nothing moves, and start that image.
3. In a test image, write the log after every line, under another name so a normal start keeps it. Its last line names
   the step.
4. Compare where that step's code sits in an image that hangs and one that starts, within its 32-byte cache lines too.

One such hang came from clearing the branch predictor after code is written
([`CodeCache.hpp`](../sdk/platform/opxy-1.2.1/runtime/CodeCache.hpp)). In one image the `CSYNC` that follows switching
the predictor off was the last instruction of its cache line, and the audio processor stopped there at every start. Why
isn't known. The sequence is now aligned to stay in one line, and `test_the_predictor_is_off_within_one_cache_line`
checks it. An emulator didn't show the hang, so start a loader build on a device several times before sharing it.
