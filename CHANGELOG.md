# SDK changelog

## Unreleased

- SDK 2.1 adds an optional [synth `note` callback](docs/machines/synth.md#lifecycle)
  for strike velocity in previews, built-in synths and machine files. Enable
  the experimental `synthVelocity` feature in the machine manifest.
- Projects are saved as one file, `song.openxy`, with everything mods keep with them. There is no limit any more on how
  much that is, and no second file to copy. Projects saved before open as they did. Saving one makes an `.openxy` file
  and moves the old files, with their history, to the group "backups", which stock's firmware and older Open-XY list
  too. They don't see the new files, so they can't save over them.
- A save that fails, on a full card for example, leaves the project on the card as it was and says "not saved". A power
  cut during a save leaves the old project or the new one.
- Renaming a project never replaces another one.
- A project keeps every mod it uses that isn't on this OP–XY: one that was never installed, was removed or is turned off.
  Its track is silent, its page shows its name and why, and saving keeps its settings, step locks and what its player
  stored. Before, a mod this OP–XY had no number for became Prism, no effect or Arpeggio, and saving made that final.
- What a player stored is still there when a project was saved on one scene and opens on another. Before, it was lost if
  the track has another player on that scene.
- When a project has something that this version can't use, the screen says that saving drops it. If it is the
  project that was open when the OP-XY was turned off, a whole copy first goes to the user folder.
- An edit of a step's locks while the project is being saved no longer loses the locks of the whole project.
- Mods from files no longer share a small set of numbers.
- Only memory limits how many mods from files can be on: there is room for over 700 in standard memory and over 7,000
  in full memory. The rest are left out as not fitting in memory, and projects keep what they use of them. Before, a
  start took at most 256, of which 16 could be extensions, and settings of up to 32 KiB. The menus of an aux track list
  all of them, with all their presets.
- A track keeps the settings of every player that was on it, not only of 26.
- A track controller keeps its settings when its track changes pattern, also with more than 32 controllers installed.
- Interface 1.9: only memory limits how many mods can be on. A tool can tell by it: an older one has the limits.

## 0.9.8 beta

- Starting with a project that has a tape machine open no longer upsets the master page's drive. The machine's first
  messages came before its audio part was loaded and were stored over the OP-XY's own audio state: once the drive's gain
  changed, a little mix turned loud and noisy until the next start. They now wait for the machine, in order, so the
  settings saved with the project also apply from the start.
- No other mod's early message can reach the OP-XY's audio state that way either: only its own four master EQ parameters
  are passed on.

## 0.9.7 beta

- Busy screens draw faster, with the same picture: bars and other rectangles are drawn from their corners, other shapes'
  outlines are sorted by rows, and shapes that stay hidden are passed over.
- A machine's `control` runs once an audio block on average instead of on every one of stock's updates. A key, a turn, a
  note, another selected track or a transport change still runs it at the next update. `input.elapsed_us` gives the time
  since the last call, as before; code that counts calls instead now counts fewer.

## 0.9.6 beta

- The loader now has room for every saved machine and all extension rows. Previously a start could leave mods
  off after the first 144. An extension that runs out of room now reports a capacity error.

## 0.9.5 beta

- Machines loaded from files no longer run out of screen pages. Before, each file ever turned on kept a page for good, and
  once 143 were given a further machine stayed off, even as the only one on ("Open-XY's mod numbers are damaged"). Pages
  are now given for one start and need no room in stock's table.
- When every engine, effect or player number is given out, a machine file gets one that the site reserves for its own
  machines.

## 0.9.4 beta

- On an aux page whose keyboard plays an instrument track (`play_keys_on`), the player key opens that track's player and
  selects it, and that player now plays the page's keys. Before, the key opened the aux track's own, which plays nothing.

## 0.9.3 beta

- Offer Four LFOs as a file, off by default: up to four LFOs on every instrument and Aux LFO page,
  including both sends. Every base has its hooks, which do nothing until the file is on. A project
  saved while it is off keeps its other LFOs as they were. A project with many LFO patterns has a companion that 0.9.2 and older
  ignore whole, its machine numbers included: back up both files before going back.
- Duplicating a project that isn't open, or renaming one, takes its companion files along. Before, the copy lost what they
  hold: extra LFOs, players' state, machines' own data.
- A controller machine can tell that its project is a copy (`opxy::control::project_copied`), to make its own copy of a file
  it keeps outside the project.
- On an aux page that takes the track keys (`own_track_keys`), the aux key goes back to the last other aux track, Brain at
  first. Before, there was no way to the other aux tracks from there.
- On an aux page whose keyboard plays an instrument track (`play_keys_on`), the player key opens that track's player and
  selects it, and that player now plays the page's keys. Before, the key opened the aux track's own, which plays nothing.
- When the disk has no room for a project's companion, the screen says "disk full, save again", and after a duplicate
  "no room, copy failed".
- Interface 1.8: `project_copied`.
- Interface 1.7: an extension's file can turn Four LFOs on.
- Interface 1.6: machine files can use the values a project's companion keeps, and a display can show what its processor
  shares (`<opxy/ui/Companion.hpp>`).
- Interface 1.5: a sample machine can take presses of encoders 1 and 4 with Shift, and single pad clicks on release
  (`extraShiftPresses`, `padReleaseMask`). A sample machine's file packed with this SDK needs Open-XY 0.9.3 or later;
  an older one refuses it by its interface version.
- A synth can read the project's tempo and transport (`transport`, SDK 2).
- List a machine file that plays on an Aux track with the Aux controllers, not the synths.
- A sample machine on stock's page keeps its eight live values through a project load, as one with its own screen does.
  Before, each load set them to the middle: Timestretch came back 6 dB quieter.
- Draw the text of a machine's browser preview in sans-serif. Before, a browser without the device's font used serif.
- Load an Aux controller's browser preview when it is opened before its card was on screen. Before, its screen stayed black.
- Publish TX Kit 1.1.0 and eleven Found Motive machines.
- Leave a drum machine's M3 and optional comparison runs out of its published CPU peak. The report still lists them.

## 0.9.2 beta

- Show a machine in grayscale on the device where its grayscale design has its own display code
  (`graphics.grayscale.include`). Such a machine is packaged with a second file for that design, which the builder shows
  and installs in grayscale. Before, a machine that came as a file stayed in colour.
- `sdk.py catalog package` packages a catalog entry of the `controller` kind. Before, it left the entry out without
  naming it.

## 0.9.1 beta

- Let an aux track machine's own page take keys (`trackControl.pageKeys`): the keyboard, the track, step, page and
  transport keys and the encoders' presses.
- Interface 1.4: an aux track machine can read the open project's name, which follows a rename
  (`opxy::control::project_name`). A base also gives machine files the input stock's mic and line page uses.
- Interface 1.3: a base can load a tape machine from its file, one that plays through the mixer, records tracks and the
  master, and pastes onto samplers. It stays in memory until the restart. Files that use none of this load where they did.
- Run a machine file's audio code from on-chip memory also where it divides 64-bit numbers, and package a machine whose
  compiled code only names an arithmetic helper without calling it. Before, the first ran from slower memory and the
  second could not be packaged.
- CPU enables the full 1 MiB L2 mapping on supported processors in native and browser builds.
  After an XY Forever warm start, each processor initializes unused L2 banks if needed.
  The loader keeps 319 KiB for code and the two send buffers share 512 KiB.

## 0.9.0 beta

- Show machines that come as files by their names again, not their IDs, and so in the order they had.
- Say in each section of the machines page how many of its machines are selected, and link each extension to its source.
- The installer always opens at the first screen, also in a browser that has connected before, and Connect has
  **I don’t have XY Forever**, back to it.
- The betas 2.0.0 and 2.0.1 are continued as 0.9.0: the number says how far Open-XY is, and 2.0 stays the SDK's.
- Let the artwork of a machine file's page take up to 640 KiB on the device, from 384 KiB. Only the page that shows has
  its artwork in memory. With standard memory the pages of the loaded machines get 256 KiB less for it. An Open-XY
  before 0.9.0, the betas 2.0.0 and 2.0.1 included, shows the generic page for artwork over 384 KiB.
- Move **Use shared RAM** from the bar below the machines to the Extensions page, and say what it gives: about three
  times the room for samples in a project. It stays on by default.
- Start Open-XY by itself after the site has installed it, with a countdown of five seconds. **Change something else**
  stops that, and it waits for **Start Open-XY** where another OS is set to start or something from an older Open-XY needs a look.

- Keep an Open-XY whose update over USB is cut off. A cable pulled, or the OP–XY switched off, while the new one took the
  place of the old could lose both: the next Install erased them. Connect now finishes the change or puts the old one
  back ([XY Forever's client](docs/builder.md#xy-forever-client) from commit `8bcc432c`).

- Say on the beta site that it is the beta, beside the version, and before an install to keep the cable connected.

- Connect has **Disconnect**: the page lets go of the OP–XY so other apps and tabs can use it, and doesn't take it again
  until **Connect** is clicked. Before, it held the port, and took it back by itself, until the tab was closed.

- Mix each key's own FX I and FX II sends again in builds with the CPU speed-ups. Since 0.0.8, `block_trims` took the
  place of the loops they are added in, so on Drumline's page 2 and in drum kits with per-key sends a key with its own
  amount never reached the effects. Tracks without such a key keep the speed-up. Sample Studio also gets each track's
  level again.

- Fix a freeze at start, before the first screen, in some builds that load machines from files. Clearing the branch
  predictor after code was written stopped the processor when the build happened to place that code badly.
  It now has one fixed place in its cache lines, for the fast-memory loader too.

- Show the screens and playable previews of machines installed from files again. `sdk.py catalog package` writes each
  one's preview beside its package, and the builder fetches it when its card is seen or the machine is opened. The
  grayscale switch now applies to installed machine files too: in grayscale the builder rewrites a file's artwork before
  a ZIP or a Connect install writes it. A file it can't recolour exactly, or whose preview file is missing, installs in
  colour, and the page says so. Connect updates a file for its look only where its machine is chosen.

- Every section of the builder's machine list has **Select all** and **Deselect all**, not only an unlocked bundle's. An
  extension's checkbox takes clicks on its icon and the space around it too.

- Seal a site's encrypted bundle from machine files for a site whose OS loads machines from files
  (`python -m tooling.site_bundle seal --packages <folder>`, [bundles of machine files](docs/catalog.md#bundles-of-machine-files)).
  Unlocked, its machines are the site's own packages, never downloaded; a later release opens the same bundle while
  its loader takes the files. Generated content leaves data symbols, artwork and presets out of the files. With
  preview files, the bundle carries them too (`opxy-site-bundle/5`), and its machines show their screens and play
  from it.

- Show Open-XY's own machines as Core again, selected at first, where the site installs them from files. The list of
  files didn't say which they were, so all counted as community machines; it also left out their tags, CPU figures
  and release dates.

- Say `not installed` on the page of a machine whose file was removed, where a project still uses it. It said `turned off`.

- Keep projects made with an earlier Open-XY working when their machines now load from files. The first start gave
  2op FM, Macro Osc, Ring Mod and Timestretch new numbers, and effects without a page of their own, such as Ping Pong,
  could get one too, so a project no longer found them. The first four now always have their own numbers, also where an
  earlier start gave others. The builder now also passes on the numbers of every other effect on a stock page; an OP–XY
  where an earlier 2.0 test build's start numbered one already keeps that number.

- Keep each pattern's note player when a project opens in a build that numbers players differently (another
  layout, or loaded players numbered by the device): every save records the types by machine ID in the companion
  ([`open-xy.player-types`](docs/projects.md#open-xyplayer-types)), and opening translates them. They all came back
  as Arpeggio, or as another player, and the next save kept that. A player the build lacks becomes Arpeggio. A
  project saved before this keeps the players its `open-xy.players` section names. Older firmware reads such a
  companion as before.

- Keep a note player's saved state when a project is saved before the track's player is built again after opening:
  the save wrote that track's player empty, or left it out, and the project reopened with the player at its
  defaults (its type and eight words kept).

- Loaded note players' saved state: a pattern change to another player no longer gives memory back on the
  sequencer's task, nor lets a save in progress read past a dropped entry; the last project's spilled kept copies go
  at every project change instead of staying held, and can no longer be saved into the next project; and state
  waiting for its track's build survives the player's file leaving memory.

- Load note players that read [where a note came from](docs/machines/player.md#a-players-note-source) (`noteSource`)
  or are told of each [pass through their pattern](docs/machines/player.md#a-players-pattern-loop) (`patternLoop`),
  and players that take [buttons pressed with Shift](docs/machines/player.md#a-players-shift-buttons) (`shiftButtons`)
  or [move tones in pitch](docs/machines/player.md#a-players-tone-pitch) (`tonePitch`), from `.xymod` files.
  Players that save more than 1,024 bytes with the project (`projectStateBytes`) or keep
  [extra state](docs/machines/player.md#extra-state) (`stateExtraBytes`) load too: the loader keeps a room
  for them. A project opened without the player, or without memory for its room, keeps each track's bytes for it and
  each kept copy of it when saved again; the screen says `players not kept` when there was no memory even for that.
  The loader's interface is now 1.2, which adds the call that says which track's slot a player's `State` is in and
  the layout of a player's larger saved record (`PlayerSavedMore`); files packed for 1.0 and 1.1 keep loading.

- Keep what a later version adds to [`state.json`](docs/loadable-standard.md#device-files). An entry the loader didn't
  know made it set the whole file aside as damaged, which silenced every loaded machine, and it dropped fields it didn't
  know. It now works with the rest, gives no machine a number such an entry may hold, and writes it back unchanged.

- Load machines that run their float maths in the chip's [boot ROM](docs/api.md#rom-float) (`romFloat`) from
  [`.xymod` files](docs/loadable.md). Synths whose screen reads the
  [last control touched](docs/display.md#the-last-control-touched) load too, as do machines of any kind that read the
  [device identity](docs/api.md#device-identity) or a device seed, synths and drum kits that hide pages, and synths whose
  voice pool is too large for module memory: the loader holds those voices and gives them back when the synth leaves.
  The loader's interface is now 1.1, which adds the device identity's reader; files packed for 1.0 keep loading.
- Accept a `.xymod` with its own samples in the builder, which refused it.
- List the extensions that load from files on the builder's **Extensions** page, no longer among the machines there, on
  **All community machines** and on the landing page.
- Install Open-XY [with XY Forever](docs/builder.md#with-xy-forever): the builder reads an OP-XY in XY Forever's menu,
  sends only what changed and starts Open-XY. Installing without it stays as it was.
- Replace an Open-XY without the loader when installing with XY Forever. Its machine numbers and open project are kept.
- See in the builder which machines and extensions are on the connected OP-XY, also those turned off, and remove them.
  Installing updates the ones that are off too; they stay off.
- Load a `.xymod` built for an older minor version of the loader's interface. A file states the version it was built
  for: the major must be the base's and the minor not above it. A file that asks for more says `needs a newer Open-XY`,
  also in the status file (`needs-newer-open-xy`, before `interface-minor-differs`).
- A `.xymod` names every address of the stock OS through the loader's interface, those in the chip's own memory too. The
  packer refuses a file whose code holds one as a number, and says where. Nothing in a machine's source changes.
- The interface's version decides whether a `.xymod` loads, not the OS it was built for: a file names an OS only if it
  depends on one. The format's document says
  [what a mod may rely on](docs/loadable-standard.md#what-a-package-may-rely-on), so that one file can later serve a base on
  another OS.
- The loader's interface is now 1.0: later 1.x versions only add to it, so a `.xymod` packed for 1.0 keeps loading. Pack
  earlier test files again. A file no longer lists the loader's own services (`service.*`) in `needs`.
- A `.xymod` states the lowest minor version of the loader's interface that has all it can use, not the version that packed
  it: a mod that uses nothing new keeps loading on older bases after the next minor version
  ([how it is found](docs/loadable-standard.md#the-version-a-file-states)).
- A `.xymod` that uses a service the base leaves out is refused (`not in this Open-XY`, reason 32), naming it in the
  logs and the status file (`missing-export:<name>`), instead of loading with that service answering 0. A file reads
  its interface version before the OS it names, and an escaped digit in that version is refused, as the builder does.

- Keep loading machines after the OP-XY was switched off or restarted soon after two starts in a row. A start now counts
  as finished 3 seconds after its machines are in use, on each processor, not 30. One that hangs before that, on either
  processor, still counts, and after two in a row the next start loads none.

- Remove the memory bars from the builder. Machines load from files as a project needs them, so a total of the
  selection said little. A selection that does not fit is still refused, with the reason beside the button.

- Load only the machines that a project uses. Each `.xymod` is registered at start and takes its memory when a project
  or a track names it: any number can be installed, and samples get the rest. A machine that finds no room says so and
  is tried again the next time it is asked for. A track keeps its old sound until the machine of a chosen preset is there.

- Give the memory of a loaded synth, drum kit, sample engine, send effect or note player back a few seconds after no
  pattern of the open project uses it and it is silent. Its tails end as they did. A player with the `lifecycle` option
  stays until the project changes.

- Keep the CV controls that a project saved beside a controller on track 12: opening the project could lose them.

- Play a loaded effect's controls 5 to 8 as set from the moment it is on a send. They played as 0 until its page was
  opened or the control was turned.

- Leave loaded machines that are no synth out of the CPU benchmark's mixed workload.

- Recover from a message lost between the processors at startup: a loaded file
  that went silent or lost its page for the session now starts a second later.

- Leave the pads of a kit that is off or refused as they are when its knobs are turned, and read them as a kit's
  while a project opens, so their step locks stay.

- Keep what a track control machine saved with a [project](docs/projects.md#open-xycontrol) while its file is off,
  refused or missing, and its track 12 patterns while it is off or refused.

- Show a loaded machine's own page from the first frame of a start, instead of a page saying `loading` until the audio
  processor has it too. A page that has to wait stays empty for a third of a second before it says so.

- Load [extensions from `.xymod` files](docs/loadable.md#extensions) at startup, as machines load. Of two with the
  same claim the first by ID loads. A loader build names the ones left off on screen after the start.
  Files can turn on `aux_brain` and `long_samples`, which the loader switches in stock's code, and can follow
  motion, monitor the input, process it live, replace the master EQ, give Drumline its second page and put an editor in the sample library. A project keeps the choice of a master
  processor whose file is off. Extension IDs in files have up to 19 characters.

- Include a loaded synth's track processor in its L2 copy when it fits
  alongside the voice in the primary arena.

- Fix heavy chords that could leave the audio processor stuck with notes held, in stock too, by finishing what
  stock's [voice limiter](docs/abi-1.2.1.md#voice-limiter) starts and always giving the rest of the processor a turn.

- Start faster with sound packs installed: the OS no longer lists every sample of
  every pack to find [the packs and their presets](docs/abi-1.2.1.md#presets).

- Count only real glitches in `sdk.py profile late`. At a high load the counter also reported a repeated and a dropped
  block when the audio task woke a few hundredths of a block late.

- Fix a loud click, or noise for as long as it stayed selected, when stock's `lofi` was chosen on a send after some
  effects (`lint`, `lustre`): stock builds an effect over the old one's memory, and `lofi` played what was left there.

- Decide the track mixer bypass at startup. A loaded synth's track stage
  can run without resetting an unused mixer on every block.

- Skip idle L2 retry scans and retry a shared synth adapter when the voice
  blocking its placement ends.

- Allow one large loaded synth to use the primary L2 arena when its shared
  voice adapter would otherwise keep it in external memory.

- Skip the kit registry scan for unrelated engines when kits are installed.

- Keep the shared voice render loop and eligible calls between packaged audio
  routines in [on-chip memory](docs/loadable.md#l2) during playback.

- Skip unused mixer and snapshot work in loader builds, reduce startup stack use and
  allow larger machine files to run from wide L2 when available.

- Reduce startup loader code and per-machine memory. Include whole synths in
  [loaded synth benchmarks](docs/profiling.md#loaded-machines).

- Send a 20-bit performance value from a [live input choice](docs/extensions.md#optional-live-input-performance-setting) to the audio callback.

- Declare [Aux controller permissions](docs/machines/track-control.md) and
  kit pitch access per machine. Use glyphs on kit and player screens.
- Request a [device seed](docs/api.md#device-seed) for local variation.
  Extensions can select an owned claim for note edits.
- Build with [`extensions/dev`](docs/dev-tools.md) to read the screen and state, press keys and
  select patterns from a computer.
- Build OS 1.2.1 with opt-in [full memory](docs/abi-1.2.1.md#full-memory): the module and one
  heap share about 220 MiB per processor.
- Load synths, drum kits, sample engines, send effects and note players from [`.xymod` files](docs/loadable.md)
  at startup, experimental: a base built with `--loader-base` runs the enabled files, so changing machines needs no new `os.ldr`.

- Select the new contract per machine. Existing machines can share the same build.
- Define mappings, units, captions and display budgets in schema 2. Generated
  headers supply parameter IDs, descriptors and the display frame.
- Use typed track, player and display inputs. See the [migration guide](docs/migration/v1-to-v2.md)
  for review steps and the [feature list](docs/features.md) for opt-ins.

## 1.x machine contract

- 1.1 adds display note activity; 1.2 an effect's delay buffer (resources.bufferBytes),
its tempo (resources.transport) and division captions; 1.3 the machine's own presets,
a press that switches a synth's whole page and up to 16 display text slots.

- 1.4 adds the reusable header and partial second pages sharing unassigned controls.

- 1.5 drops identity numbers: the layout gives every number, and a sample engine
names its base instead of a stock page.

- 1.5 also supports optional developer-authored grayscale artwork.

- 1.6 extends PadSettings to 18 bits and supplies held-pad and multi-edit services.

- 1.7 supplies a frozen source-audition clock for tempo-aware sample slicing, lets an
effect page its controls, have a shift row, draw its own page and fix its source dry
(dryLevel), and adds a saturating Q31 add and up to 32 display text slots.

- 1.8 adds note players and their input/output keyboard page, synthesis drum kits, and lets
a sample engine forking the sampler draw its own screen and read its sample's overview.

- 1.9 adds a synth's track control (resources.trackControl) and hidden stock pages (hidePages).

- 1.10 gives display code the track's amp envelope (draw::Input amp); lets Shift on a
sample engine's own screen give any encoder to one of the stock sampler page's own
controls (resources.stockShift); lets a sample engine ship its own samples
(machine.json `samples`), installed in the content folder, and its presets point at
them; gives each key of a drum kit a mixer channel of its own on Shift: pan,
level, small controls and sends, which lock per hit (resources.padMix and
resources.padControls); runs every kit's voices through stock's track filter (M3);
and calls a kit's drum_transport with the tempo before every render.

- 1.11 lets a track control play notes on instrument tracks, take its own encoder turns
and pass sixteen words to its display.

- 1.12 adds stereo synths (resources.stereoOutput: 64 interleaved left/right frames)
and a synth's voice release callback (resources.releaseCallback).

- 1.13 gives a synth a Shift row: up to eight more controls under its pages ("shift"),
kept in the instrument track's words 36 and 37, and opxy/synth_shift.hpp for its display.

- 1.16 gives an effect a bus shift: its send's audio raised by a fixed number of
bits around process (resources.busShift), and lets a note player page eight
controls ("press": "page"); and gives a note player a shift row ("shift"),
Shift turns and encoder clicks in its Controls, and its step clock's tempo.

- 1.17 lets a sample engine declare fewer than 256 voices, 27 at least
(resources.voiceCapacity); and adds the sample kernel
(opxy/sample_kernel.hpp): a sample voice's interpolation, level and crossfade
as one SDK routine.

- 1.18 adds saturating 1.15 helpers to opxy/q15.hpp and saturate, subtract and
shift_right to opxy/q31.hpp.

- 1.19 keeps a synth's voices in an arena reserved from the stock heap at boot
when its voice pool exceeds 128 KiB (voice_heap.py).

- 1.20 adds extended drawing for synth and effect screens (docs/display.md#extended-drawing):
affine nodes, direct colour, a whole-screen canvas, curves, open, segmented and counted
paths and larger path budgets; the encoders' activity, and a synth's last control
touched (opxy/control_interaction.hpp).

- 1.21 adds per-model drum value editing, played-pad display snapshots and sample-free kit presets.

- 1.22 adds the idle capability's machine API: an effect's declared tail
(resources.tailFrames) for its send hold, and an engine's settled() for the idle cut
(asked only of machines declaring 1.22 or later). IDLE_SDK is the one place to
renumber it, with the "SDK 1.22" text of docs/api.md.

- 1.23 adds the drum-kit controls (resources.padVolume, padRandom, ampEnvelope) and gives a
kit's screen its selected key (draw::Input::selected_key; KIT_CONTROLS_SDK in definitions.py).

- 1.24 adds a synth's track stage (resources.trackStage, track_stage.py): one state per
instrument track, processed in place on the track's voice sum once per block.

- 1.25 gives a note player its track's kind of instrument (Controls.instrument) and lets a
drum kit's value editor move the key to another model (resources.modelEdit; SDK_1_25 in definitions.py).
From 1.31 the instrument is only a declaring player's (below).

- 1.26 lets a note player draw its own page (resources.display): a draw::Frame from its
State and Controls each GUI frame, as a synth draws its screen. PLAYER_DRAWING_SDK is
the one place to renumber it, with the "SDK 1.26" text of docs/api.md and docs/display.md.

- 1.27 adds a screen's own audio (audio snapshots, for synths and effects, and for a synth's
track stage), stock's output and input levels on a screen, and glyph atlases
(docs/display.md). A renumber changes AUDIO_SDK in definitions.py, this line and the
"SDK 1.27" text of the docs.

- 1.28 extends extended drawing to a drum kit's screen, with a whole-screen kit whose
header shows only while Shift is held, and to a note player's own page
(EXTENDED_SCREENS_SDK in definitions.py).

- 1.29 adds more one-instruction helpers to opxy/q15.hpp (half, subtract_wrapped and the pair
helpers pack, low, high, multiply_pair, add_pair) and an arithmetic shift by a signed count,
shift, to opxy/q31.hpp. A renumber changes this line, SDK_VERSION and the "SDK 1.29" text of
those headers, docs/api.md (its CPU notes and the sdk row) and tests/test_fixed_point_helpers.py.

- 1.30 lets a machine of any kind read the device identity (resources.deviceIdentity,
opxy/device_identity.hpp; DEVICE_IDENTITY_SDK in definitions.py).

- 1.31 makes a note player's track instrument opt-in: Controls.instrument exists only for a
player declaring resources.trackInstrument (TRACK_INSTRUMENT_SDK in definitions.py).

- 1.32 adds a machine's builder title (machine.json `title`): the name the builder shows,
where the OP-XY shows definition.json's `name`. MACHINE_TITLE_SDK is the one place to
renumber it, with the "SDK 1.32" text of docs/api.md and tests/test_machine_title.py.

- 1.34 lets a machine of any kind run its own float operations and maths functions in the chip's
boot ROM (resources.romFloat, tooling/rom_float.py; ROM_FLOAT_SDK in definitions.py).

- 1.35 removes machine packs (sdk.py kit --machine-pack and the builder's machine ZIP import): unused,
and every capability had to carry pack agreement. Machines build as before.

- 1.36 adds encrypted site bundles (tooling/site_bundle.py, docs/catalog.md#encrypted-site-bundles) and the
numbers a site reserves for their machines (catalog/bundles.json, site_reserved). Machines build as before.

- 1.37 adds live note input and press/release routing for aux track controls (trackControl.inputNotes).

- 1.38 adds a note player's lifecycle options (resources.controlUpdates, lifecycle, saveShift; the
player_lifecycle service; PLAYER_LIFECYCLE_SDK in definitions.py). Players that declare none build as before.

- 1.39 lets a note player take buttons pressed with Shift on its page (resources.shiftButtons,
Controls.shift_presses; the player_buttons service; PLAYER_BUTTONS_SDK in definitions.py).

- 1.41 lets a note player keep its own bytes with the project (resources.projectState, save and load;
the player_project service; PLAYER_PROJECT_STATE_SDK in definitions.py). 1.40 is unused: the
numbering skips it. Players that declare none build as before.

- 1.42 lets a lifecycle player define void step(State&), run once per sequencer step
(PLAYER_TIMED_STEP_SDK in definitions.py); a 1.42 player names nothing else step at namespace
scope, and one without lifecycle defines none (player_steps).

- 1.43 adds Input::read_stored to the GUI track-control callback.

- 1.44 lets a lifecycle player define void loop(State&, bool start) or void loop(State&), run
before the first sequenced note of each pass through its pattern and of each transport start
(resources.patternLoop; the player_loops service; PLAYER_LOOP_SDK in definitions.py); a
projectState player keep device-wide bytes in user storage (resources.globalState; the
player_global service); a lifecycle player defining running() keep stepping after
stock's reset or all-notes-off (resources.runAfterReset); a note player read the detents
of its page's turns without Shift as wrapping counts that never stop at a control's ends
(resources.encoderTurns, Controls.turns; PLAYER_TURNS_SDK in definitions.py); a drum kit
take trackEnvelope, M2 as the synth ADSR page on every voice (TRACK_ENVELOPE_SDK in definitions.py);
and a projectState player declare its save's room, 1 to 4096 bytes in place of 1024
(resources.projectStateBytes; PROJECT_STATE_MOST in definitions.py), a collection's players
together within each track's kept-copy room (check_kept_room), and extra bytes kept beside
State on each track (resources.stateExtraBytes; STATE_EXTRA_MOST).

- 1.45 understands a grayscale design with its own display headers (machine.json `graphics.grayscale` as
{"artwork", "include"}) and grayscale artwork on any machine with its own drawn page (resources.display).
Declaring either needs no newer `sdk`: an SDK before 1.45 refuses the declaration outright, and the
machine keeps the rules of the SDK it targets. Machines without one build as before.

- 1.46 lets a note player's press read where its note came from (resources.noteSource,
Controls.note_source; the player_source service; NOTE_SOURCE_SDK in definitions.py) and a
player move a tone's sound by semitones while the instrument chooses the sound by its pitch
(resources.tonePitch, Plan.offset; the tone_pitch service; TONE_PITCH_SDK in definitions.py).
Players that declare neither build as before.

- 1.47 lets a synth, drum kit or sample engine raise the level stock gives its voices after the render
(resources.outputGainDb, 0 to 30.1 dB; OUTPUT_GAIN_SDK in definitions.py). Machines that declare none
build as before.
