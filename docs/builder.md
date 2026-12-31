# Open-XY browser builder

The builder uses the same C++17 contract, SDK library units and shared
[machine modules](api.md#sharing-a-machine-module) as the native build.
Review the [linkage rules](toolchain.md) before exporting a kit.
The public [C++ reference](https://open-xy.com/docs/api/) ships with the site.

Open-XY builds OP-XY firmware in the browser. It runs as a website or from a
single `opxy-builder.html` file, including offline from `file://`. A site with
[loadable synths](#loadable-synths) needs HTTP: it downloads their packages. Firmware never
leaves the browser.

For stereo recording, select CPU under Extensions, then select the recorder
extension. Its `.xymod` provides the MIX controls and display. The loader
base supplies audio and disk access. A base without `recorder.stereo` needs
a firmware update first. Choose only one recorder, including built-in ones.

## Just browsing

To look through the machines without an OS file, choose **Just browsing**, either
on the risk notice or at the top of the builder (not while an OP-XY is connected). It opens the machine collection
in audition preview at `#preview/machines`: you can search, filter and play the
machines, but not build or install. **Go to OS setup** or the **OS** button
returns to the normal builder. Until an OS is loaded, **Machines** and
**Extensions** in the sidebar open this preview again. Once an OS is loaded,
the **Just browsing** button is hidden and they open the normal builder.

## With XY Forever

On the site, **OS** first asks how to install: with [XY Forever](https://github.com/trappar/xy-forever), a firmware
manager for the OP–XY (Chrome, Edge or Opera on a computer), or **Install without it**, the guide below. **Get XY
Forever** opens its Install page, which leads back to `#connect`; **I already have XY Forever** goes there, and
**I don’t have XY Forever** there leads back. The site always opens at that first screen. The single-file builder only has the guide.

**Connect** (`builder/connect.mjs`) takes the place of step 1. It finds an OP–XY in XY Forever's menu over Web Serial,
reads OS 1.2.1, the installed Open-XY, its machines and extensions with their settings, and the
[machine numbers](#capacity-and-machine-numbers), then fills the builder with them and goes on to **Machines**. Reading
writes nothing to the OP–XY, and the OS is never kept in the browser.

- What the OP–XY has on replaces this browser's choice of loadable machines; compiled-in ones stay. With nothing there,
  or damaged settings, this browser's choice stays.
- Its machine numbers win over this browser's. One that no build here could keep is left out and
  that machine is numbered anew; the machines with fixed numbers have those whatever the OP–XY says.
- What a later Open-XY added to `state.json` stays as it is, and no machine is given a number in it.
- After a pulled cable it connects again by itself and keeps what was changed on the page meanwhile.
- While the page holds the OP–XY's serial port and writes nothing, **Disconnect** lets it go for other apps and tabs,
  cancelling a read under way; it isn't offered during an install. The page keeps its choices and step, and connects
  again only on **Connect**: not by itself when the OP–XY reappears, on another step or when coming back.
- An OP–XY without its copy of OS 1.2.1 can be given one: drop the official `.tfw`. One waiting in XY Forever's inbox is
  unpacked by starting it once, so the page asks first (**Unpack OS 1.2.1**); the OP–XY leaves the menu.

On **Machines** and **Extensions**, those with a file on the OP–XY are tagged **Installed** or **Installed, off**, as they
are after the next **Install**. Their details have **Remove**, which only marks them (**Will be removed**); **Don’t
remove** or ticking them takes that back. The marks last until the page is reloaded. Mods this site doesn't have aren't
listed; XY Forever's Mods page switches those.

**Install** (`builder/xy-install.mjs`) takes the place of step 4: it reads the OP–XY again, builds, and sends what
differs.

- The first Open-XY is added to the library and becomes the firmware that starts. Any later one, newer or older (from
  stable to beta and back), takes its place, and what starts stays as it was. XY Forever's client has the rules: which
  entry it is, its name, the numbers in `state.json`, and what a crash or a cut install left.
- Only an Open-XY that loads machines from files is written over. An older one, with its machines built in, stays until
  the new one is on the OP–XY and set to start; then it is [removed](#an-older-open-xy). Until then it is
  called "Old Open-XY", because XY Forever wants each name once. Beside one that is kept the new one is called
  "Open-XY 2".
- One that this site didn't install from this browser (the beta site counts as another), and that holds other files
  than the build, may be someone's own: Install asks before writing over it (**Replace it**). The plan names each
  machine whose file on the OP–XY is neither this site's nor one this browser sent, which Install writes over.
- Before it installs, the page says which version replaces which, what is updated, added and turned off, and which mods
  from elsewhere won't load on that version: those made for a newer [interface](loadable-standard.md#package-manifest-and-interface).
  It also names what the update undoes: a delete mark on the Open-XY it updates, which may be XY Forever's previous OS
  or another one without the loader that Open-XY has run from, and mods kept off after crashes, which load again.
- Going back to an older version, settings that it can't read are kept in `settings.newer.json`. What is on stays on;
  the options start over, and installing the newer version again doesn't bring them back.
- Machines and extensions of this site that are no longer ticked are turned off; their files stay. One whose file is
  there already is turned on without sending it again. Other mods, options and numbers aren't touched.
- One that is on the OP–XY gets this site's file when that is another one, also while it is off, and stays off.
- One marked with **Remove** is turned off and its file deleted. Its numbers stay in
  `state.json`, so projects find it again when it comes back.
- Only files that differ are sent. With the same OS file on the OP–XY already, that is machines alone, unless a crash or a
  cut install left something to clear.
- After a pulled cable it goes on by itself when the same OP–XY is back within two minutes; later, or with what looks
  like another OP–XY, the page asks. After a reload it offers **Finish installing**. Until then this browser remembers
  which firmware is to start and that **Replace it** was answered, for that OP–XY and Open-XY, for a day at most; another
  OP–XY leaves it as it is. Web Serial shows no serial number, so the page tells OP–XYs apart only by the other firmwares
  in their libraries.
- While it writes, or sends a `.tfw`, the page stays at `#connect`: Back is undone, since leaving would close the port.
- Nothing is written when there is no room, the library is full, or the build is one XY Forever would refuse. Nor when
  XY Forever's own add would refuse it: a firmware switch it left unfinished (press m4 in its menu, then come back),
  or an Open-XY to replace whose content is in place with no OP-XY 1.2.1 in the library to switch to meanwhile.
- The end says what starts when the OP–XY is switched on and, unless that is OP-XY 1.2.1 already, how to go back to it:
  switch on while holding ▶, turn knob 2 on the firmware row to OP-XY 1.2.1 and press m4 (XY Forever's menu).
- Open-XY then starts by itself after a countdown of five seconds. **Change something else** or opening another step
  stops that. It waits for **Start Open-XY** where another firmware is set to start, or an older Open-XY couldn't be removed or its project saved.

### An older Open-XY

An Open-XY without the loader is replaced, unless **Keep the old one too** is ticked; this browser remembers that. The box
is ticked to begin with when the older one may be someone's own build:

- The site's builds leave `/yaffs2/build.json`, with the hash of their `os.ldr`, and `/yaffs2/layout.json`, with their
  machines and numbers. They count only when that hash is the older one's and the two fit together. When this site has
  every machine and extension named there, the build is replaced. A build with changed code under the same IDs can't be
  told apart.
- Without them, or with a machine this site doesn't have, it stays unless the box is unticked.
- XY Forever's own entry of the OS from before it (`previous`) stays too while its library has no OP-XY 1.2.1: its
  uninstall restores OS 1.2.1 from its own copy first, and from that entry only without one.
- An Open-XY installed by its own guide before XY Forever is entry "Open-XY 0.0.8" in XY Forever's library, or
  "Previous OS" when XY Forever couldn't read its version; that one counts too when `build.json` names its image. One
  added through XY Forever's Firmware page has neither file: its numbers are only in the firmware, and the page says
  so.

Its numbers are used after those in `state.json` and before this browser's, machine by machine. Projects name a machine
by its engine, effect or player number, so one whose page another machine has keeps that number and gets a free page.
One whose number another machine has, or for which `state.json` holds another number, is named: projects made with the
old one may open it as another machine. A `layout.json` that belongs to no firmware there is used last, after this
browser's, and said. Install writes all these numbers to `state.json`, chosen or not, and then neither is said again.
Its machines and extensions are chosen when the OP–XY has none on and nothing was chosen in this browser.

Install marks it for deletion, as XY Forever's Firmware page does. The next start takes its files out of `content/`,
then deletes it, and goes on after a power cut. With another firmware set to start, the page's **Start Open-XY** boots
Open-XY once, which can leave the old one there (where that is what started last): the page then says it goes when the
OP–XY is next switched on. Before that, Install saves the project open in it as "From Open-XY 0.0.8" (XY Forever would
delete it too; the page says so before and after), and at the end deletes `layout.json`, once every number in it is
held, and `build.json`. Whatever a pulled cable leaves undone, the next Install does. One whose open project can't be
copied (too large for the room left, say) isn't marked: the page says why and keeps it from then on, until its box is
unticked. Marking needs XY Forever's protocol 1.49 or later; an older one is told to update.

## Expert mode

**Expert mode** is a compact build panel for installing without XY Forever: choose it at the top once that guide is
open. It isn't offered with XY Forever, nor on the page that asks how to install.
The mode and your machine/extension choices are remembered in this browser.
Load a `layout.json` config, or edit the selection, and choose a verified
`os.ldr`. **Save config** exports your selection and machine numbers before a
build. **Build ZIP** creates the normal download.

With the XY already in dev-menu MTP mode and other transfer apps closed,
**Build & copy to XY** requests the device in that click, builds the selection,
then sends it using the same MTP client as the guide. Each file is read back and
hash-checked before the next; content goes first and `os.ldr` last. Failed builds,
cancellation and readback failures cannot report a completed copy. The browser
still requires device permission, and the notice must be acknowledged on each
load. Writing the boot partition and rebooting remain physical device actions.
The compact completion screen shows those remaining actions in one line.

## MTP troubleshooting on macOS

Select **I’m having trouble connecting to MTP** in either the OS-copy guide or
build-upload guide. The same help is available before connecting and after a
failed transfer, including when copying manually.

The help button opens the fresh-install guide directly, assuming you have
already closed other transfer apps and checked the connection.

For a fresh installation, **Start fresh with OS 1.2.1** guides a full drive
format and official OS reinstall before installing Open-XY. It erases user content and
soundpacks; verify backups and obtain the official OS 1.2.1 update before
proceeding. If you cannot back up data you need, stop. The guide requires an
explicit acknowledgement before showing the format instructions and never
formats the device itself.

With the dev menu enabled, **5. format drive** is in **te-boot**, not the factory
menu (where track 5 writes the OS). Follow the device prompts and wait for
completion. Hold COM while switching on, then select **1. upload firmware**.
The guide links to official OS 1.2.1 and walks through copying the `.tfw` file
and ejecting the removable disk to start the update. After reinstalling,
it returns to the original copy or install flow. See the
[official update instructions](https://teenage.engineering/guides/op-xy/te-boot).

A format and reinstall resolved a reported persistent MTP failure on a device
with soundpacks installed. Soundpacks have **not** been established as the cause,
and this procedure is not a guaranteed fix.

If MTP connects but `os.ldr` is missing, use **The OS file is missing · Help me
recover it** instead. That separate path guides an official reinstall without
directing you to format.

## Using the builder

1. Use a desktop browser exposing both Web MIDI and WebUSB, such as Chrome, Edge
   or Opera. Compatible browsers go straight to the risk notice; acknowledge it
   on every load. Unsupported browsers see a centered blocking message with no
   Continue button. Developer preview links still display the guide without
   enabling device access; returning to the builder restores the risk notice
   or browser block as appropriate.
2. Choose Mac or Windows. **Help me get the OS file** starts the guided setup;
   **I already have the OS file** opens the file picker. At the dev menu check,
   **No, it’s missing** is the first option and leads to enabling the menu.
   Choose the OS: the decrypted OP-XY OS 1.2.1 file `os.ldr`, or an Open-XY
   build to change. Only OS 1.2.1 is supported; the `.tfw` update files teenage
   engineering hosts are a different, encrypted format. The stock file is in a
   device capture at `/upgrade/firmware/blackfin/bin/os.ldr`; a previously
   installed Open-XY build is at `/os.ldr`. On a Mac with WebUSB in a compatible browser,
   follow the OS file guide and select **Read original OS**. The guide confirms OS 1.2.1, opens
   Mac file transfer mode and asks you to quit Field Kit and OpenMTP. It reads
   the original firmware path, checks the exact stock hash and loads the OS
   directly into the builder, with an optional backup download. It does not change device files or fall back to
   the patched root OS. Keep file transfer open to resume installation later.
   Windows uses the manual copy guide; Mac users
   can also choose **Copy it myself instead**.
   Both transfer guides show a notice for the rare case where a factory
   reset or initialization leaves `OPXY/upgrade/firmware/blackfin/bin/os.ldr`
   missing. **The OS file is missing · Help me recover it** shows how to exit
   file transfer, then **Disable dev menu** connects and sends the disable command
   in one click. The next page links to the official OS 1.2.1 download and explains
   how to power cycle, check that the menu is gone, and reinstall. After reinstalling,
   **Try again** goes straight to enabling the dev menu for the same computer.
3. Select machines. Synth and drum kit rows have a playable preview of their C++
   sound and display code; a note player that draws its own page has a silent
   preview of the page, whose keys run the player. Open **Preview controls** to adjust parameters, play the
   keyboard and set its volume. The controls start collapsed; reopening them
   keeps parameter values, and closing them stops preview notes. A kit's keyboard
   is its 24 keys, each set up as the kit sets it up: pressing one selects it and
   plays its machine, and **Machine** and the sliders edit the selected key, as
   Shift and the encoders do on the device ([kit previews](preview.md#drum-kits)). Each row shows
   its code, data and state size.
   Machines from the [catalog](catalog.md) are marked
   **Community** and start unselected; their details name the maintainer and
   link to the machine's code at the commit the catalog pins. Open-XY's own
   example machines from the catalog are labelled as Open-XY machines. A
   [personal kit](#export-a-kit)'s own machines are marked **Yours**.
   A machine whose catalog CPU measurement is above 4.5% of an audio block is
   marked **CPU-high**, in its row and details; hover or focus the mark for an immediate explanation of its effect on voice count
   ([catalog](catalog.md)).
   Above the list, search by name, maintainer, repository (such as a collection's
   name), description, kind or keyword, sort by name, maintainer, kind or
   **Recently updated** (the newest catalog release first, dated by the commit the
   catalog pins; machines without one after), and filter by kind, by the catalog's [keywords](catalog.md#keywords) or by your
   favorites. Keyword filters take up to three lines, in alphabetical order:
   when they don't all fit, the most used ones show, with any you are filtering
   by, and **+N more** shows the rest. Star a row to make it a
   favorite; favorites are kept in this browser only. A row tagged **New** is a
   machine this browser hadn't seen before, and **Updated** one with a release it
   hadn't seen; each tag shows for two weeks from that visit. The first visit
   tags nothing, and what was seen is kept in this browser only
   (`core.machineNews`). Filtering never changes
   the selection: the count under the filters says how many selected machines
   it hides. **Presets**, beside the selection count, saves the selected
   machines under a name and chooses them again in one step, replacing the
   selected machines and leaving the extensions; one saved while an extension was a machine chooses that
   extension's file too. **Update** on a preset replaces its machines with the current
   selection, as saving its name again does. Presets are kept in this browser
   only and name machines by ID: a machine the collection no longer offers is
   left out and named.
4. Choose optional extensions using the same checkbox rows as machines. Select
   a row to read what it does and how to use it in the details panel, with its maintainer and source when it has one.
   On a site with [loadable machines](#loadable-synths) the packaged extensions are here too, each with its file's
   size; one can be built without any machine.
   Firmware extensions start off; continuing with none is valid. The summary lists your
   machines, extensions and memory choice. Conflicting Record-double-tap
   claims cannot be selected together.
   **Grayscale machine graphics** is also available on this page, including in
   collections without firmware extensions. It starts off; enabling it changes custom
   screens while leaving stock screens unchanged. It adds no extension runtime
   memory; the selection summary lists the graphics choice separately.
   Open **Configure** to see and customize the selected machines together. Checking
   the option sets grayscale as the default for all selected custom screens. Each custom screen has a **Screen appearance** control:
   **Enforce grayscale** or **Keep original design**, showing its current setting.
   Choosing a different appearance creates an individual override; choosing the
   overall default again clears it. The extension checkbox is on whenever any
   selected custom screen is configured for grayscale, and off when all use their
   original designs. Opening or closing **Configure** does not change it.
   Stock screens remain unchanged and have no
   override control. Overrides are retained while changing the selection in this
   session; only selected machines' overrides enter the installation package.
   The same dialog previews every selected machine with its setting applied.
   For machines with a browser module, it renders the default UI once and caches
   a frozen SVG snapshot; a drum kit's shows its first key as the kit sets it up. There is no animation loop or audio; changing graphics
   reuses the same frame, and reopening reuses the cached snapshots. Machines
   without a browser module show their static artwork with a fallback label.
   Machines using stock screens are identified when no visual preview is available.
   The dialog always shows the installation settings. **Make all grayscale** and
   **Restore all originals** set the default and apply it to every selected custom screen,
   clearing those machines' overrides. Unselected machines' explicit overrides
   stay in place. Both buttons update the graphics checkbox on Extensions;
   stock screens remain unchanged. Use **Screen appearance** below each screen
   to make individual exceptions. **Done** or Escape closes the dialog while
   keeping the choices.
   Checking **Grayscale machine graphics** sets every selected custom screen to
   grayscale; unchecking it restores all their original designs. Both actions
   clear the selected machines' overrides and preserve unselected machines'
   overrides. Grayscale converts the selected machines' custom SVG screens,
   including text, strokes,
   fills and the palette entries used by animations. It preserves geometry,
   opacity and motion; sample engines and effects retain their stock screens.
   Custom screens that are already grayscale, including all animation palette
   entries, retain their original SVG bytes and hashes unchanged.
   For colorful originals, a machine's validated developer-authored
   [grayscale variant](display.md#grayscale-artwork) takes priority over automatic
   conversion, which never applies to such a machine. A variant with
   [its own display headers](display.md#a-grayscale-design-with-its-own-display-headers)
   also links its own display units while the machine is set to grayscale.
   Without one, the builder separates distinct hue families into gray ranges,
   using brightness as a secondary cue and one consistent palette throughout
   animations. The tonal spacing adapts to the number of distinct
   colors and shades, giving sparse palettes wider separation. Neutral grays
   remain unchanged. Both routes check the packaged SVG paints before
   installation; see the [conversion behavior](display.md#grayscale-artwork).
   Invalid declared variants or unsupported paints stop the build
   with a message naming the machine; choose colorful or use corrected artwork.
   Changing the default or a per-machine override discards the prepared download
   and requires a new build. The build manifest records the default and selected
   overrides; machine sources and saved sound parameters are unchanged.
5. Build the firmware, then follow the installation guide using the remembered computer choice. Mac
   browsers with WebUSB send the files directly; Windows downloads a ZIP to
   copy with File Explorer. The OS write step on the device is still manual. After
   copying, the guide has you restart into the dev menu with COM held before
   writing the OS: writing straight from file transfer can fail once soundpacks
   are installed.

The ZIP contains:

| File | Install |
| --- | --- |
| `os.ldr` | Device root, replacing the existing file |
| `content/op1_factory.json` | Replaces the menu file |
| `content/display/*.svg` | New screens for the selected machines; keep the stock files. Never replace a stock screen: stock halts at boot when one lacks an element it looks up, so the builder refuses a machine named after stock content ([Registration boundary](rules.md#registration-boundary)) |
| `content/presets/<machine>/*.json` | Each selected instrument's init preset, `default.json`, and its own [presets](rules.md#presets), in the instrument's folder |
| `open-xy/` | On a site with [loadable synths](#loadable-synths): their packages and which are on |
| `layout.json`, hashes | Keep `layout.json`: it holds your machines' numbers, and loading it into the builder next time keeps them for your projects |

The ZIP and direct transfer use the same prepared files. `build.json` records
the graphics setting and hashes of the final artwork. Disabling **Grayscale machine graphics** keeps the original SVG bytes; automatic grayscale conversion changes
only paint attributes in the packaged
screens, without modifying the machines' source or audio code.

Every build shows its release at boot, `OPEN 0.0.3-1.2.1` for 0.0.3, the version in
[`VERSION`](../VERSION) that the builder also shows under its name and records in
`build.json`, with its `channel` (`beta` from beta.open-xy.com, else `stable`) and, where
it loads machines from files, the `interface` it offers them. Timestretch starts without a sample;
choose one on its sample page. Ring Mod is a send effect and has no preset.

The builder accepts the stock OS 1.2.1 file or any Open-XY OS made from it,
including one from an earlier release: it rebuilds the stock image by undoing
the reviewed edits and accepts it only if it matches OS 1.2.1 exactly. An exact
output of the same collection also restores its machine and extension
selection when there are no saved or edited choices. Otherwise the current
choices are kept (the layout still keeps machine numbers). Saved selection files also retain extensions; older selection files
without that field select none.
Encrypted `.tfw`, unknown patches and damaged files are rejected. Projects,
presets and samples on the device are not touched.

### Loadable synths

`sdk.py kit --loader-base --packages <folder>` exports a kit whose OS loads synths from the drive
([loadable synths](loadable.md)). The kit's `packages/` folder is served beside the page, over HTTP or
HTTPS: a browser refuses to read it from `file://`. The builder downloads the selected synths' packages when it
builds, checks each against the kit's index and puts it at `open-xy/modules/<id>.xymod`. The base doesn't
change with the synths chosen.

Sending over USB writes, in this order:

- The content and packages, each skipped when the device already has the same file.
- `os.ldr`, also skipped when the same. The file on the drive doesn't say which OS the device runs, so the guide
  still shows the steps that write it, and you can skip them if you have written that file before.
- `open-xy/state.json`, when your layout holds numbers for a selected synth that the device has none for. Numbers the
  device holds are kept.
- `open-xy/settings.json` last. The selected synths are turned on and this site's others off. Options and synths that
  came from anywhere else keep their settings. A file a newer Open-XY wrote is left alone, and the guide says so.

The device can't replace a file in one step, so `open-xy/settings.previous.json` and `open-xy/state.previous.json` keep
what a file held until its replacement is verified, and are then deleted. After an interrupted send, the next send
restores a missing or cut-off file from its copy. While `open-xy/state.damaged.json` waits for repair, the state's copy is
not used.

A ZIP can't read the device. Its `open-xy/settings.json` replaces the device's, which turns off synths from
anywhere else, and it has no `state.json`: the device numbers a synth it holds no numbers for.

### Dev menu

The MIDI helper, adapted from [Ferret](https://github.com/bagofwaffles/ferret)
(MIT, Bag of Waffles; see `builder/ferret.mjs` and `builder/ferret.LICENSE`),
enables or disables the dev menu after an explicit click and browser MIDI
permission. Each enable or disable button connects and sends the requested
command in one action; failures and cancellation leave the action available
on the same page. It sets or removes only the `bootloader.dev` flag; it never
transfers firmware. After enabling, separate illustrated steps guide you through
pressing track 8 to open the system menu, then track 8 to return, before asking
whether the dev menu appears. After installation, **Disable dev menu** sends the command directly
before restarting; if already restarted, return to te-boot first. MIDI
needs a desktop browser and a secure context; otherwise the helper links to
hosted Ferret. The separate WebUSB MTP client reads or sends files only after
an explicit click and USB permission, and releases the connection afterwards.

### XY Forever client

`builder/xy-forever.mjs` (MIT, `builder/xy-forever.LICENSE`) is the client of
[XY Forever](https://github.com/trappar/xy-forever), unchanged: `dist/xy-forever.mjs` of its npm package. For now it is
built from commit `8bcc432c`, which is not on npm yet, and its first line says so. [Connect](#with-xy-forever)
talks to an OP–XY in XY Forever's menu through it, over Web Serial, which `Permissions-Policy` allows for the site
itself only. The single-file builder leaves it out.

The client has its own version (npm `xy-forever` 0.4.0), apart from XY Forever's on the OP–XY (0.7.1 when this was
written). It works with an OP–XY whose XY Forever speaks protocol 1.48 or later; an older one is told to update XY
Forever. To update the client, take the file from an exact npm version, then put that version and the file's SHA-256 in
`tests/test_xy_forever.mjs`:

```sh
npm pack xy-forever@X.Y.Z && tar xzf xy-forever-X.Y.Z.tgz
cp package/dist/xy-forever.mjs builder/xy-forever.mjs
```

From a commit, `pnpm install && pnpm --filter xy-forever run build` in its repository writes the same file to
`clients/ts/dist`; add a first line that names the commit.

## Capacity and machine numbers

In standard mode, the firmware reserves **2 MiB** of the application heap: 2032 KiB that every
selected machine shares for code, data and state, and 16 KiB for relocated stock
tables; see [memory and limits](rules.md#memory-and-limits). The builder shows no running total: it refuses a
selection that does not fit and says why. CPU headroom is not measured.

The memory options are on the Extensions page. The builder selects **Use shared RAM (220 MiB)** by default for new
selections on OS 1.2.1.
Saved selections keep their memory setting. If a kit does not support shared RAM,
the builder selects **Use 3.84 MiB for machines** when available. Otherwise it uses standard memory.

The experimental 3.84 MiB option grows the reservation to 3936 KiB, about 3.84 MiB (3920 KiB for
machines), by shortening the application heap from 18 MiB to 16544 KiB (about
16.2 MiB), using the profile's reviewed `experimental_memory` layout: the module
starts 1888 KiB lower and the two heap edits write the smaller size, while the
tables, hooks and every other edit are unchanged. Every layout size is a whole
number of 16 KiB, so the module's start keeps its place within 16 KiB and its
sections pad and cache alike in both layouts. The option was 4 MiB at first
(4080 KiB for machines, a 16 MiB heap); it gave 208 KiB back to the heap after
the stock heap ran out once at that size, as 3888 KiB (about 3.8 MiB), and then
took 48 KiB of it again for a saved selection that had outgrown 3888 KiB. An OS
or layout from an earlier size recovers or restores as one from another site
(its machines are chosen again; a layout keeps its numbers). A selection that
does not fit is refused with one short line
("Over the memory limit by 3.0 KiB.", and the larger memory's hint when it would make room)
beside **Choose extensions** on the machines page, at the top of the extensions page and in the
build's reason, not as the site opens with a saved selection. The stock OS needs that heap for its interface, projects,
presets, file browsing and MTP, and running out of it is fatal, so this build
may be unstable under heavy use. A synth that keeps a large voice pool in
the stock heap with standard memory keeps it in module memory with this
option, where it counts like any other state ([memory and limits](rules.md#memory-and-limits)).
The selection summary shows the choice,
`build.json` and `layout.json` record it (`reserved_bytes`, and
`"memory": "expanded"` in the layout). Loader-base sites do not offer this
option because expanding module memory shrinks the working heap that loaded
synths share with stock; loading an expanded-memory OS there keeps the current
choice. Loading an open-xy OS sets the option to what that OS
used (a stock OS keeps the current choice), and so does restoring a `layout.json`
that lists machines. An OS built at the earlier 4 MiB is recovered as stock OS
1.2.1 with its machines to choose again, keeping the current choice. A layout
from an experimental size this site doesn't offer, such as 4 MiB, keeps the
current choice; machines that need more than the memory chosen use
this site's option when it is on, and otherwise the builder says to turn it on.
`sdk.py build` and `sdk.py compile` offer the same option as `--memory expanded`
([build](build.md#3-add-your-machine)): the same module and OS as this site for the same
selection, with profiling on or off, a large voice pool kept in module memory as here. A 3.84 MiB
`layout.json` turns it on there too (one from 4 MiB is refused there: pass `--memory`);
`sdk.py project write` accepts it.

**Use shared RAM (220 MiB)** is experimental. Selecting either memory option clears the other. The
stock OS moves to low memory, and the module and one heap for samples, the OS and the C library
share the rest. The heap gets what the selection leaves.
The bootloader reads up to 8 MiB from `os.ldr`. Stock OS 1.2.1 uses about 2.26 MiB.
That leaves about 5.74 MiB for machine code, graphics, extensions and loader records. Zero-initialized
buffers use RAM without adding their full size to the file. The builder checks
the final file size after any CPU extension changes. In
[shared RAM](abi-1.2.1.md#full-memory), Sampler and
Multisampler share the remaining pool after a 21 MiB OS reserve. If the OS needs more RAM, less is available for samples. For example, a 213 MiB pool
allows up to 192 MiB for samples. The boot partition and transfer tool can have
lower file size limits. The choice is saved with the selection, `layout.json` records it as
`"memory": "full"`, and `build.json` adds the heap's address and size (`pool_base`,
`pool_bytes`). Loading an open-xy OS or a `layout.json` that used it turns it on, and recovering
such an OS gives back stock OS 1.2.1. A loader-base site starts with this option on, and with it off
uses standard memory. Machines from files take memory only when a project names them, within the
loader's [budgets](loadable.md#heap-budgets), so the builder does not add them up.
`sdk.py build --memory full` builds the same module and OS.

Projects save each track's machine by number, so a machine keeps its numbers
in your firmware for good ([layouts](rules.md#identity)). The builder remembers
your layout in this browser and writes it to `layout.json` in every download;
load that file under the machine list to build from another browser or
computer. A layout from a build for OS 1.2.0 still loads. Numbers given to a machine you drop stay held, so its projects never
open another machine. Earlier releases gave some synths, drum machines and sample engines effect numbers,
which effects need: the first build from a layout that holds one gives that
machine a new engine number once, keeping its screen. Projects saved on Open-XY
firmware that writes [project companions](projects.md) reopen with the same
machines. A project without its companion (saved on the first Open-XY release,
or saved again on stock firmware since) may open such a track with another
machine or none. Adding a machine to the collection means adding it to
the native build; the builder is not a plugin loader and does not raise the
voice limit.

Changes you make to the machine or extension selection are saved in this browser,
including an empty selection. Refreshing keeps these choices; machines removed
from the catalog are left out, and new entries stay unselected. If saved extensions
now conflict, the choices remain visible and Build explains which conflict to
resolve; valid machine choices are preserved. Browser storage
is local to this site and browser. If storage is unavailable the machine page
says so. The OS file must be selected again after a refresh. A disabled Build
button explains what is missing: leave audition preview using **Go to OS setup**,
load a verified OS, and choose machines that fit the memory limit.

## Web development

The app is in `builder/`. Use Node 22.12+:

```sh
npm ci
npm run dev        # http://127.0.0.1:8918/
npm run test:web
```

The website root is the landing page. Its header is the OP–XY screen's header
bar: eight blocks stepping through the screen's greys, with **source** and
**os builder** on the lightest two. The hero's **go to os builder** opens `install.html`,
which retains the browser check and risk acknowledgement. Before its last
**go to os builder**, the landing page lists the install steps, the browsers it
needs and the risk. On a phone or tablet, which can't run the installer, the
hero's button is **explore machines** instead, with a note that installing needs
a desktop browser. The landing page
randomly features up to four machines with custom artwork from the configured
collection: one in the spotlight and three as cards. The spotlight picks one of
the featured machines listed in `FEATURED` in `builder/showcase.mjs` that the collection has
with a synth or drum browser preview; without one, it picks any such machine.
The cards can also show static artwork. The shuffle button picks three other
cards; the spotlight stays as it is.

**see all machines** opens `machines.html`, which lists every machine with the
same card, in three columns; a screen loads as its card nears the view. The bar above them has the
installer's search, sort, kind and keyword controls
(`builder/browse-controls.mjs`, over `browseMachines` in `builder/core.mjs`):
every search word and every chosen keyword must match, and the list starts with
Open-XY's own machines. Keywords take one line, the least used behind **+N more**.
The address holds the filters, so a list can be shared:
`machines.html?q=moog&kind=synth&tag=bass&tag=fm&sort=updated`.
On both pages, clicking a machine's screen, the spotlight's or a card's, opens that
machine's player in a dialog. A
machine without artwork has a text card. An Aux controller, effect, sample engine
or note player with artwork is
marked **Screen preview** on its card; its dialog shows the screen alone, with
the machine's description and **Go to OS builder**, where it can be chosen to
hear it on the OP–XY.

Drum previews use the 24 kit keys and each key's model and control values.
A hit continues after key release. Octave and polyphony controls apply to synths.

The landing page's spotlight is the machine's screen, larger than a card's,
beside the introduction, with its name and author below it. It plays a silent,
looping demo of the machine's animations that the visitor only watches: a
melody, chords, then an arpeggio while each of its first four controls sweeps up
and down in turn, then a rest. The demo pauses while the screen is out of view,
the page is hidden or a preview is open, and a visitor who asks for reduced
motion sees the still screen instead. Clicking it opens the machine's preview.

In the preview dialog the player is the machine's screen with the OP–XY's
encoders and keyboard drawn below it, and a line below them says how to play
once the machine can be played. The encoder last pointed at, focused or turned
has its control's name and value repeated at the end of the caption row, larger
than the screen's own header shows them.
To try a machine, drag its four encoders up or down (Shift for fine control);
clicking an encoder, as pressing it on the device, moves it to its other
control or page. Press the drawn keys, F3–E5, or use the computer-keyboard keys
A W S E D F T G Y H U J K for C4–C5. **Oct −**
and **Oct +** (or Z and X) move every key an octave, up to three either way.
Arrow keys adjust a focused encoder and Enter presses it; Space or Enter plays a
focused key. A narrow player, on a phone, shows the screen at full width, then
the encoders and one octave of the keyboard, F to E, drawn larger to tap; the
octave buttons move it. Audio starts on a key press, with volume and **Stop
sound** controls. **Polyphony**, on by default, lets held keys sound together, up to
the machine's voices; turned off, the newest key plays alone. Escape, leaving
the page or losing focus stops playback. The player's screen updates with the
controls and notes; the cards' screens remain frozen snapshots. Auditions use
the SDK preview gate, without device envelopes or effects, and require no
device access.

Both pages read the public `showcase.json`, which lists every machine's name,
kind, author, description, keywords, origin and release date, the loadable machines of a loader-base kit included;
extensions aren't listed. Those show the screen
from their package and can't be played in the browser. Artwork and browser modules load from
`showcase/<id>.json`, only for the screens a visitor reaches. These files exclude
firmware objects and stock content. Release builds derive them from the
installer's verified kit.
For landing-page styling without a kit, set `OPEN_XY_SHOWCASE` in `.env.local`
to a JSON file containing a `machines` array of these public preview fields;
this development-only override is ignored by builds.

Open `http://127.0.0.1:8918/install.html#preview/machines` to browse and audition the machine
collection without uploading an OS file. Append a machine ID, for example
`#preview/machines/fm2op`, to open its details directly. Installation stays disabled;
the **OS** button returns to the normal builder entry. A configured collection is
required for machine previews.

`#preview/settings` remains an alias for the Extensions preview without an OS file. It also keeps
installation disabled; returning to Machines auditions the chosen graphics mode.

The extension picker has a direct preview at `#preview/extensions`, with no OS
file required. Append an extension ID, for example `#preview/extensions/capture`,
to open its details. Building remains disabled in preview mode.

Installation screens have direct preview links, such as
`http://127.0.0.1:8918/install.html#preview/mac/transfer`, `#preview/mac/restart-com`
and `#preview/mac/write-os`. The original-OS flow uses
`#preview/source/mac/close-field-kit` and `#preview/source/mac/transfer`.
Use `#preview/source/mac/missing-os` to preview the recovery side path.
Replace `mac` with `windows` to see the manual
copy route. These developer links open the selected step immediately, skipping
the disclaimer and requiring no OS file or build. Device actions are disabled in previews;
**Preview next step** continues past the send screen. These URLs are developer
tools and are not linked from the installation interface. **Back to builder** shows the usual disclaimer
if it has not been acknowledged; opening a preview does not acknowledge it.

The dev server serves only the browser source allowlist and the configured
collection; do not replace it with a server rooted at the repository. Previews
and bundles need a collection: point the ignored `.env.local` at a verified
export from [Export a kit](#export-a-kit):

```dotenv
OPEN_XY_KIT=C:/Users/YOUR_USER/AppData/Local/OPXY-SDK/private/builds/browser-kit-001/opxy-builder.html
OPEN_XY_OUT_DIR=C:/Users/YOUR_USER/AppData/Local/OPXY-SDK/private/sites/browser-kit-001
```

`OPEN_XY_KIT` may also name an exported `kit.json`. Collections contain stock
menu content, so they and site output must live outside every checkout; the
server and build reject checkout-local paths, including through symlinks,
junctions and other worktrees. UI changes need no native rebuild; machine source
changes need a new export.

Install Doxygen 1.18.0 for the release build and web tests. Set `DOXYGEN`
to its executable when it is outside PATH. Set `PYTHON` to the interpreter
used for SDK checks if necessary. Run `npm run build -- --mode reference`
to check the public reference locally without a kit. A release generates
`docs/api/` afresh from public headers and stops on documentation warnings.
The internal reference stays in the development checkout.

`npm run build:release` writes the site to `OPEN_XY_OUT_DIR` (or `--outDir`),
which must be a fresh directory; `npm run preview` serves it at
http://127.0.0.1:8919/. Asset URLs are relative, so the site can be hosted at a
domain root or a subpath; serve it over HTTPS for MIDI. CI runs `npm run build`
with no collection as a UI check and never consumes private inputs.

### Cloudflare deployment

`wrangler.jsonc` names the site `open-xy` and binds `open-xy.com`. The site is
static assets only, with no Worker script. The `beta` environment is a separate
`open-xy-beta` site at `beta.open-xy.com`, deployed from `staging`; production
is deployed from `main`. Merge work into `staging`, release beta, then open a
pull request from `staging` (or a `release/<version>` branch cut from it) to `main` and release
production. Catalog changes
merge into `main` (then `main` into `staging`), so a new machine can reach
production without an SDK release.

On either [release platform](toolchain.md#hosts), sign in with `npx wrangler login`
before publishing. For a release with no encrypted bundles, run

```powershell
python sdk.py release --stock-os <stock-1.2.1>/os.ldr --out <builds>/release-001 --deploy beta
```

It fetches every published [catalog](catalog.md) machine at its pinned commit
(confirming its tag), packs every one the loader loads as a `.xymod` file
([`sdk.py catalog package`](catalog.md)), exports the release kit with the startup loader
and those files ([Loadable synths](#loadable-synths), [Export a kit](#export-a-kit), with release
verification), runs the
builder's web tests, builds the site around the kit and deploys it. It deploys
beta only from `staging` and production only from `main`, and only when the
checkout is exactly that branch on `origin`: no local edits, nothing unpushed or
behind. With `--deploy`, `--dry-run` does everything except publish; without
`--deploy` it stops after the kit. `--toolchain` and `--compiler` name the
pinned tools when they are not in `local/toolchain`. With `--reuse-check`, when
the native check (`sdk.py check --native-package`, or a kit's own) last passed on this clean tree with the same
stock files, Blackfin tools and `--host-cxx`, the kit runs only the package's own tests
instead of the whole fixture suite; see
[release verification](build.md#release-verification) for what you vouch for.
`--out` must be a new folder outside every checkout; the kit and the site are
written inside it.

The deploy rebuilds in release mode, fails without a valid collection, and
uploads only the release directory. `npm run deploy:beta` and
`npm run deploy:cloudflare` remain for deploying an existing kit, with
`.env.local` set as above and a fresh `OPEN_XY_OUT_DIR`.

#### Rehearse a release on Apple silicon

Use a native arm64 terminal with Xcode Command Line Tools, Homebrew,
Python 3.11+ and Node 22.12+. From a fresh checkout with `origin/staging`
available, install the tools once:

```sh
brew install llvm lld doxygen
doxygen --version  # use 1.18.0, or set DOXYGEN to that executable
python3 -m venv local/venv
local/venv/bin/python -m pip install numpy==2.3.5
local/venv/bin/python sdk.py toolchain fetch
npm ci
```

Put the device's OS and the encrypted bundles listed for `VERSION` in the
private folders below. Run this from the checkout for each rehearsal:

```sh
export PATH="$(brew --prefix llvm)/bin:$(brew --prefix lld)/bin:$PATH"
private="$HOME/Library/Application Support/OPXY-SDK/private"
local/venv/bin/python sdk.py doctor --preview &&
local/venv/bin/python sdk.py release --full-check --deploy beta --dry-run \
  --stock-os "$private/stock-1.2.1/os.ldr" --bundles "$private/bundles/$(cat VERSION)" \
  --out "$private/builds/beta-$(date +%Y%m%d-%H%M%S)"
```

A dry run builds the catalog, checks the native kit, runs the web tests
and invokes Wrangler without uploading. It does not test account access.
Before publishing, check `npx wrangler whoami`, use the matching clean
branch and remove `--dry-run`. For production use `--deploy production`
from `main` and a fresh output folder.

#### Custom domains

To add a custom domain, make its parent an
active Cloudflare zone, then use **Workers & Pages → open-xy → Settings →
Domains & Routes → Add → Custom Domain**; see the
[custom-domain guide](https://developers.cloudflare.com/workers/configuration/routing/custom-domains/).

## Export a kit

The builder no longer accepts machine packs (`sdk.py kit --machine-pack` and the builder's machine ZIP import):
unused, and every capability had to carry pack agreement. A personal kit is the way to build custom
machines in the browser.

A site can also list machines it does not publish, unlocked in the browser by a file the person owns
and then selectable like its own ([encrypted site bundles](catalog.md#encrypted-site-bundles)).
A site whose catalog lists none exports the kit it did before.

With the [pinned native tools](build.md) and Clang++ for wasm32:

```powershell
python sdk.py kit --preview-cxx clang++ --stock-os "$env:LOCALAPPDATA/OPXY-SDK/private/stock-1.2.1/os.ldr" --out "$env:LOCALAPPDATA/OPXY-SDK/private/builds/browser-kit-001"
```

`--stock-content` defaults to the repository's copy of `op1_factory.json`. The export runs the
full native build and its checks, then packages the native objects in link
order with each machine's `machine.json` and definition. The HTML carries the
authenticated stock menu and the SDK screen template; firmware stays
user-supplied. It is named only after every check passes.

A published kit comes from either release platform after
[release verification](build.md#release-verification). It holds the
[catalog](catalog.md)'s machines fetched at their pinned commits
(`--collection local/catalog/collection.json`), each with its repository, tag,
commit and maintainer, and the SDK's own extensions (`extensions/`, such as
`cpu`), which ship with the SDK rather than the catalog and show as Core. For
your own machines,
add `--personal`. It runs on any pinned host
and skips only that verification. Open the resulting `opxy-builder.html`, or
serve it as in [web development](#web-development), to select machines,
preview them and use the installation guide with your device. It accepts your
stock OS and builds of its own collection.

### Link jobs

The on-chip loader's analysis links each machine a kit's package does not
link, and each machine with a grayscale design or larger-layout units, once
more on its own. Those links run side by side, each in a Python process of its
own (the analysis is Python, which threads would hold to one core) and its own
copy of the build folder, merged in collection order: at most four at once, or
`OPXY_LINK_JOBS`, up to 16 (each job is a Python process holding its own parse of the
units, a module's disassembly and its own copy of the build folder, so size it
to memory and disk). The kit is the same
at any count. A machine's grayscale design compiles only the units that include
one of its headers again; units including none of them serve both looks.

### Reuse

A personal kit can be kept and reused whole: `--reuse [<folder>]` (default
`%LOCALAPPDATA%/OPXY-SDK/kit-reuse`, or `~/.cache/opxy-sdk/kit-reuse`) keeps
the finished export with everything it was seen to read, and a later export
with the same arguments copies it instead of building when every one of those
inputs is unchanged. What an export reads is observed, not listed
(`tooling/kit_reuse.py`):

- the arguments (`--out`, `--overwrite` and `--reuse` aside), Python, the
  platform, the `OPXY_` variables and those GCC and Clang read for paths and
  options, and each compiler driver by its report;
- the names of every file and folder in the checkout (outside `.git`,
  `__pycache__`, `node_modules` and `local/`) and in each collection folder:
  an export may only ask whether a file exists. Keep `--out` outside the
  checkout or under `local/`: a new file elsewhere in it is a changed input;
- every file its Python read or listed (an audit hook), and every file of
  `tooling/`;
- what each program it starts reads: a compiler's sources and headers (asked
  again with `-M`), an assembler's source and includes, a linker's or binary
  tool's files and scripts, and each git command's answer. Any other program
  but a check, or a compile input that cannot be found, leaves the export
  unkept.

The page is not kept: a reused export writes it again from `builder/`, and
runs again every check the kept one ran (preview contracts, the GNU ld subset
check, the firmware check) on the copied files. A change to the builder alone
reuses the kit; a change to any SDK source, tool, machine or setting it read
builds it again. An export is kept only when its inputs are still those it
read once it ends. Kept exports expire after 30 days and are capped at two
per set of arguments and 6 GiB in all. A release kit is always built and
checked in full.

### Capabilities

A kit carries an extension's [capabilities](extensions.md#settings-extensions)
by what each needs. The builder shows no setting for any of them: a selected
extension turns on every build capability it declares, and a capability with a
setting (`release_floor`) takes the extension's own value. An OS file it loads
restores its selection only; values an earlier builder wrote (such as `cpu`'s
fast helpers at 0) are not carried, so the next build has everything on. A published kit
holds no extension for developers alone ([`dev_tools`](dev-tools.md)).

- **image edits**: fixed bytes at stock sites (`long_samples`, `release_floor`,
  and the build capabilities `load_governor` and
  `pitch_constants`). The browser writes them when the extension is selected.
- **data moves**: `fast_memory`'s fixed-byte edits, which the browser writes with
  the extension, its loader zero-fill records, which it adds after the module, and the
  data symbols, which every link defines where the selection keeps the data
  (stock's addresses without it). It has no unit of its own.
- **SDK units**: a capability whose hooks enter SDK code its service links
  (`block_trims`, `output_slack`, `aux_brain`): the kit holds those units' objects, compiled
  with the rest, and links them only with the extension. A unit capability
  (`fast_helpers`) chooses which source two units every build links compile
  from: the kit holds the objects of the build without it (0) and with it (1)
  (`unitSources`) and links the one the selection needs under the same names, in
  the same place.
  A switch whose units change when it is on (`l2_wide`, [CPU capabilities](cpu-capabilities.md#l2_wide))
  works the same way: a kit whose collection declares the switch holds the units
  a build with it on compiles (`switchUnits`) and links them when it is on in place of its
  own of the same names. The `l2_loader` switch selects the startup code that calls
  the warm-start hook. If the kit offers the input overlay, it carries startup
  code with and without that hook for each overlay setting. A switch stays
  separate from `unitSources` because it does
  not fit that mechanism: `unitSources` is for a capability with no image edits
  whose units are plain SDK units every build links, it carries both values'
  objects, and the export's GNU ld check and recovery try each value alone. A
  switch has edits (recovery reads it from them), some units link only with
  another switch on (`l2_wide` needs `l2_loader`), the kit already
  holds its off objects, and its links when on hold the loader's records, which the GNU
  ld check does not link as extra rows. The per-service alternates (`requiresService`,
  `unlessService`) do not fit either: they choose between two objects of
  different names by whether a service is linked, for a fixed set of input
  overlay units. A new alternate-object need should use one of these three, not
  add a fourth.
- **machine code**: a capability marked `"adapters": true` in the registry
  ([deprecated idle](cpu-capabilities.md#idle)) changes the code generated for every machine. A kit's objects serve every selection, so `sdk.py kit`
  refuses an extension that names one, before it builds anything; `sdk.py
  build` still takes it. The [`l2_data`](cpu-capabilities.md#l2_data) switch carries both versions of
  each buffered effect adapter and the benchmark. Its loader replaces the wide-only loader when selected.
- **a step after the link**: `hot_code` ([CPU capabilities](cpu-capabilities.md#hot_code))
  runs on the built image. The builder runs the same step (`builder/hot_code.mjs`,
  a port of `tooling/hot_code.py` and `tooling/l1_decode.py`) and places the
  audio code first as `sdk.py build` does, so its OS file is `sdk.py
  build`'s byte for byte, profiling on or off
  (`tests/test_browser_kit_export_hot_code.py`). It needs the collection's hot-code
  plan: a kit exported from a collection that names one carries it (`hotCode`),
  and the builder runs the step whenever a selected extension declares `hot_code`;
  a kit without one builds without it, as `sdk.py build` of its collection does. The export's
  GNU ld check links each checked selection with it, with `sdk.py build`'s placed linker
  script. Without it nothing of it is in the build. An OS built with it is recovered like any other:
  the builder undoes the step with the kit's plan (`unplace`, as
  `tooling/hot_code.py` does), finding the moved group's record after the
  module's, copying each region back from its copy and dropping the record,
  then reverses the edits; the stock OS comes back byte for byte, with the
  selection.

Recovery can still rebuild an OS made when `fast_helpers`, `hot_code`, `l2_loader`
and `l2_wide` had settings (`cpu` at 0): it links with the values the image shows
(`linkKit` and `patchFirmware` take them as an override that only recovery passes),
and the release check's GNU ld links cover `fast_helpers` 0 and `hot_code` 0
beside the extension for that alone.

The site's `cpu` extension is the SDK's `cpu`. A build of the kit's whole
collection with it is byte for byte the `sdk.py build` of that collection with
`cpu` at the same profiling (the site's downloads have profiling off), every
speed-up it names on; without it, the `sdk.py build` of the machines alone. A smaller
selection links the same objects, as every kit's selections do. Recovery tries
both fast helpers values for an extension choice with `cpu`, since no site in
the OS image shows which one a build has (an OS from an earlier builder may have
them off). Their objects pass the GNU ld check at export; the native build's
stack and one-definition checks run on the build with `cpu`.

The browser links the normalized ELF32 Blackfin objects itself, supporting the
LUIMM16, HUIMM16, PCREL24, PCREL24_JUMP_L and BYTE4 relocations. Unsupported
sections, COMMON or weak symbols, unresolved imports, overlapping relocations,
range overflow, constructors and memory overflow are errors. No shared object
names a machine: each machine's objects define its record (its registration
entry points and its rows in the SDK's shared tables), and the one object a
selection adds, which the browser writes itself exactly as the pinned assembler
does, lists the selected machines' records by kind, then ID, and reserves the
space startup builds the shared tables in. A deselected machine's code, state
and record are omitted, so its menu name is left to stock. Extensions omit
themselves differently: a generated accessor returns their callback descriptor,
or resolves to `kit_absent` when deselected.
The registry skips absent descriptors and retains collection order. Deselected
extensions contribute no code or state; shared controller hooks still forward
stock behavior with an empty extension registry. Export a fresh kit after this
SDK change; older kits containing the fixed extension registry are rejected.

The export checks that:

- selecting the machines the native package links, with every extension, reproduces
  its `os.ldr` byte for byte: every machine, or Open-XY's own when the collection
  doesn't fit at once ([memory](rules.md#memory-and-limits));
- checked machine selections fit with extensions off. The checked selections
  are the linked machines and each machine alone; `OPXY_ALL_SELECTIONS=1` adds
  every combination of Open-XY's own machines and each other machine beside
  them, for changes to the builder's linker (that sweep doubles with each
  official machine). The check compares links
  against GNU ld, including symbols and BSS for choices that fit, and capacity
  rejection for choices that exceed the selected memory layout, in both memory
  layouts. Each machine runs alone and with each set of extensions that cannot
  accept another extension without a conflict. Sample engines also run with
  Sample Studio alone. The native machine set tests each extension alone, no
  extensions and each maximal set, with fresh numbering and the saved layout.
  It also tests older capability settings for recovery.
  Set `OPXY_ALL_EXTENSIONS=1` to test every compatible extension combination
  on the native set and each extension and recovery setting on each machine.
  `OPXY_ALL_SELECTIONS=1` includes these extra checks. Links run one per CPU at once (by
  default at most 16) and firmware checks in at most 8 workers, since each holds
  the whole kit. `OPXY_RELEASE_JOBS` sets the link count as given and the
  firmware workers up to 8. With `OPXY_LINK_CHECK_CACHE` naming a folder, a
  selection whose browser module and every input GNU ld reads (ld and objcopy,
  the script, each object, the definitions and aliases, a placed link's order)
  match one proven identical before skips the GNU link; the browser still
  links it. Proofs unused for 30 days go, then the oldest beyond 200,000;
- browser output matches the Python writer, with correct catalog, artwork and ZIP;
- every output is recognized and its selection restored, and corruption inside
  or outside the allowed edits is rejected.

Restoring a build removes the appended module record, restores the profile's
edit intervals and FIRST record, checks the stock SHA-256, and accepts the file
only if relinking its selection reproduces it exactly. Uploaded code is never
executed or reused, so only outputs of the same kit are recognized.
