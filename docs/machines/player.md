# Note players

Read [the machine contract](../api.md), [parameters](../parameters.md) and [features](../features.md).
For a custom page, accept `const opxy::PlayerScreenInput&` in the drawing callback.
See the [display guide](../display.md) for the generated frame and borrowed inputs.

Use the [lifecycle contract](../player-lifecycle.md) for project changes.
The snapshot has a fixed layout. Check `opxy::player::hasTrackInstrument()`,
`hasNoteSource()`, `hasEncoderTurns()` and `hasShiftButtons()` before
interpreting optional fields. Undeclared values read as zero. Read Shift
through `isShiftHeld()`. On a standard page the SDK formats the eight
captions from descriptors before `display`. Write only custom overrides.


The SDK adds `"kind": "player"`. A player transforms live and sequenced notes
before the track's instrument receives them. Its `machine.json` declares no
identity or base; the layout assigns an unused player type and its own page.
Use four parameters (or five to eight, below), `"resources": {}` (or the
[track instrument](#a-players-track-instrument), the [lifecycle options](#a-players-lifecycle) and the [Shift buttons](#a-players-shift-buttons)), `player.cpp`
and `panel.svg.fragment` (or, drawing its [own page](#a-players-own-drawn-page),
a display in `resources`, `display.h` and `display.cpp`).
A parameter an encoder doesn't need may be left empty, declared `"absent": true`
as for a synth's empty slot: its title and value stay empty and its encoder turns nothing.
A player with five to eight parameters declares `"press": "page"`:
its last four are a second page, parameter `i` on encoder `i - 4`, and a press
of any encoder switches between the two. A slot the second page leaves out
stays empty. The page is per track, starts on the first four and is not saved.
Should stock not place the player's own page, its Maestro page shows the first
four and the player keeps that one page.
Stock keeps all eight parameter words in the project and sets them to the
declared defaults only when the player is chosen, so a project saved while a
player had four parameters opens a later version with five to eight with the 0
its words 4..7 held then, not the new parameters' defaults.
Its header shows [both pages in place](../ux.md#more-than-four-controls) (on the dot page; a
[drawn page](#a-players-own-drawn-page) draws it itself).
Players have no instrument presets, audio-render CPU estimate or browser audio preview.

Include `<opxy/player/Player.hpp>` and implement, in the machine's namespace:

```cpp
struct State { /* zero-initialized, at most 2048 bytes, alignment at most 4 */ };
bool press(State&, const opxy::player::Controls&, opxy::u32 note,
           opxy::u32 velocity, opxy::player::Plan&);
bool release(State&, opxy::u32 note);
void display(const State&, const opxy::player::Controls&, opxy::player::Display&);
```

(`display` is the dot page's; a player [drawing its own page](#a-players-own-drawn-page) supplies its
`display.cpp` instead.)

`press` returns false to pass a note through, or true with a plan of zero to
eight tones. Each tone has a MIDI pitch and velocity, and a delay in stock
player steps. Zero sounds on the next step. A plan's tones release together
with its root; at most eight roots can be held. A ninth plan is dropped.

`release` returns true for a silent control key, false to let stock release
its chord. Note callbacks do not allocate, block, log, perform I/O or draw.
State holds no resources. Display reads are advisory while sequencing runs.

A player step is 8 of the sequencer's 1920 ticks per quarter note:
`opxy::player::steps_per_quarter` is 240 (60 steps per sixteenth), and steps
follow the project tempo. That is read from stock's code (Maestro's step
interval of 8 ticks; Arpeggio's rates are its 96-per-quarter table times 20)
and has not been timed on a device. `clock_ticks(phase, ticks_per_quarter)`
runs a clock of another resolution on steps, e.g. a 96-per-quarter clock
ticks twice every five steps. `Controls.bpm_x10` is the audio clock's tempo
word in tenths of a BPM (0 outside 20..300 BPM), for players with time in
seconds. Whether it follows external MIDI sync, and how soon it follows a
tempo edit, has not been checked.

For live changes to held chords, optionally implement
`bool update(State&, const Controls&, Update&)`. After a taken press or any
release, and before every stock player step, the SDK drains at most eight
updates, stopping when it returns false. Calls run on the sequencer role,
so held chords can follow control changes without GUI-side note operations.
An update names an existing `root`, a `plan`, and mode `UpdateMode::Replace` or `UpdateMode::Add`.
`UpdateMode::Replace` releases the old tones and schedules the new plan; an empty plan
silences that root. `UpdateMode::Add` keeps sounding and queued tones and appends only
new pitches, up to eight total. A change never starts a root with no current
record. Invalid MIDI values or counts discard the update without changing
the chord. Cleared records are immediately reusable, including at capacity.

On a track muted in the current scene, the SDK drops every tone that comes due,
as stock drops a muted track's sequenced notes and its arpeggiator's notes (stock's
arpeggiator still plays the keys pressed live; a player's tones are dropped either way): the player
still gets its presses, releases, updates and steps (a free-running or held
player keeps its time), tones already sounding end at their own release, and a
dropped tone is never started or ended. From the unmute the player sounds again
from its next tone due, in time. An `UpdateMode::Add` of a pitch dropped this way asks for it
again. This applies to every player and needs no declaration.

Optional `void reset(State&)` clears held inputs after stock reset or
all-notes-off; it can preserve machine settings. Without it, the SDK zeroes
State. Keep machine root tracking bounded to eight and clear it on root
release and reset. These callbacks share the same restrictions as `press`.

`Controls.value` contains the Q31 parameter words in definition order: four,
or all eight for a player with a second page. Declared enums with
2..255 choices move one choice per encoder detent, storing the choice's centre.
Other mappings retain the Maestro controller's editing: 64 steps, four choices,
continuous, and off/on, respectively. On the second page they edit continuously.
`lowest_key` is the track keyboard's lowest F at its current octave. Stock's
octave setter publishes this independently of sample-engine selection.

The header uses the definition labels and `Display.values`, one entry per
parameter. A one-page player keeps the stock header. For a paged player the
SDK adds the [two-page header](../display.md#two-page-header) as the first nodes
of the artwork's root `<g>` and draws it: keep the player's own artwork below
y=38. `lit` shows the 24 `<id>_dot_0..23`
circles or filled paths; `text` replaces the centered `<id>_text` text leaf.
For v2, the SDK pre-fills the declared controls' `values` with formatted captions.
Override just the entries that need custom text. Terminate every string within its
fixed array. The SDK then fills `played[4]` from emitted, still-held stock chord records, ignoring queued
strum tones, and supplies `lowest_key` for the output keyboard.

The output keyboard is optional: omit all its key and activity nodes for an
input-only page. When present, it binds `<id>_key_0..127` paths and
`<id>_played_0..127` circles or filled paths. Author white keys as 10 by 44
paths and black keys as 6 by 27 paths at the origin, white keys before black
keys in SVG order, then activity dots. Use explicit fill and stroke and a
`matrix(1 0 0 1 x y)` transform on every binding. The SDK lays out these
keys in the lower 444-pixel-wide row at y=174, fitting whole F-to-E octaves
around the input keyboard and every emitted note. This preserves octaves
under voicing, spread and simultaneous chords. MIDI endpoints use partial
octaves. Hidden nodes move beyond the display.

### Held keys after rests

An experimental SDK 2 player can resume a held key after a silent
step. Add `"experimental": ["heldRootUpdates"]` to `machine.json` and set
`lifecycle` and `heldRootUpdates` to `1` in the definition's resources.
Keep the player stepping during rests with `running()`. The package requires the
`player.heldRoots` capability so older loader bases that cannot clear these
keys on a rebuild will reject it.

A valid press that the player takes owns that key even if its first plan is
empty. An empty `UpdateMode::Replace` silences the key. Another replacement
can restart it. `Add` still needs a sounding or queued chord. The limit of
eight chord records is unchanged.

Release revokes ownership before pending updates run. For an intentional
latch, return true from both `release` and `bool retain_root(const State&, u32 root)`.
To end a latch, send `UpdateMode::EndRoot` with an empty plan. A rebuild,
reset or all-notes-off forgets every key. Project data never restores a held key.

### A player's own drawn page

A player may instead draw its page as a synth draws its screen: declare
`"resources": {"display": {...}}` with the [display fields](../display.md#declaration)
(also the [extended](../display.md#extended-drawing) keys), and supply `display.h` (the `DisplayState` and
`Frame` types, as a synth's) and `display.cpp`:

```cpp
void display_reset(DisplayState&);
void display(DisplayState&, const State&, const opxy::player::Controls&,
             const opxy::PlayerScreenInput&, Frame&);
```

The SDK compiles `display.cpp` in the player's one unit, after `player.cpp`, so
it reads `State` directly: the same advisory GUI read as `display(const State&, ...)`
above, while the sequencer may be changing it. The frame, its validation and its
artwork bindings are a synth's ([display](../display.md#frame)); the dot page's
`<id>_dot_*`, `<id>_text`, keyboard and output-keyboard nodes are not used, and
the SDK fills no `played` notes. `PlayerScreenInput` supplies `slots()` for saved controls, `shown(i)`
and `position(i)` for visible encoders, and `line()` for the active page.
Use `elapsed()`, `track()`, `noteStarted()`, `noteSerial()`, [note activity](../display.md#note-activity),
`ampEnvelope()` and `isShiftHeld()` for animation. Read encoder activity from
`input.encoders` when available. Shift values and turns come from `Controls`.
The display resets on a new visit or a track change.

A one-page player keeps the stock header: its labels, and each value the frame's
`header` caption or else the amount 0..100. A paged player draws the
[two-page header](../display.md#two-page-header) itself, in its own frame and
artwork, as a paged synth does; the SDK adds none. No fragment is generated for a player: copy the
header block, with its cover over the stock header, from the `panel.svg.fragment` of an eight-control
synth (`sdk.py new --controls 8`), or the stock header's values show beneath its own. A `fullCanvas`
page has no header. `sdk.py test` checks the artwork against the declared display and runs
the display on the host with `player.cpp` over a held key's frames, refusing
invalid ones; it also builds the page's browser preview, which the builder shows (with
Clang's wasm32 target and Node.js, as a synth's preview needs).

Not yet run on a device: the renderer is the dot page's registration and
compositor path with the synth renderer's frame application, compiled into the
player's unit.

Player types remain stable when a subsequent build uses the saved layout.
Stock firmware replaces an unknown saved player with Arpeggio. Project
companions record each player type by machine ID
([`open-xy.player-types`](../projects.md#open-xyplayer-types)), so a project
opens with its players in a build that numbers them differently; a player the
build lacks becomes Arpeggio.

### A player's Shift layer

A player may declare a shift row: `"shift"` in `definition.json`, enum
controls of 2..255 choices (declared as an effect's, no packing limit), one to
four, or one to eight for a player whose press switches the page. The row's ids and labels are for the author only: the player
receives each control's word, not its label, so a page that shows the row
names its choices itself.

As in a [synth's Shift row](synth.md#a-synths-shift-row), entry `i` sits under page
`i / 4`, encoder `i % 4`. With Shift held, encoder k of the page shown steps
entry `row + k` one choice per detent, where `row` is 0 on the first page and
4 on the second; a player of one page always has row 0. On a player that
declares a shift row, every Shift + turn adds its signed detents to
`Controls.shift_turns[row + k]` (wrapping), declared entry or not. A player
without a shift row ignores Shift: Shift + turn edits its controls as a turn
does, and its `shift_turns` stay 0. `Controls.shift_value[i]` holds entry i's choice
centre word, 0 beyond the row; read it with
`opxy::player::choice(value, choices)`. So on a paged player:

| Page shown | Encoder k without Shift | Encoder k with Shift |
| --- | --- | --- |
| First | `value[k]` | `shift_value[k]`, `shift_turns[k]` |
| Second | `value[4 + k]` | `shift_value[4 + k]`, `shift_turns[4 + k]` |

A press with Shift held does not reach a player, so Shift and a press do not
switch pages (on a synth they do): let go of Shift, press, and hold it again.

Every player also receives `Controls.isShiftHeld()` (true while Shift is held, published
once per GUI frame) and `Controls.clicks[k]` (a wrapping count of encoder k's
clicks, a press released without a turn and without Shift, while the player's
page is shown). `clicks` counts only the presses the SDK does not take: a
paged player's press switches its page, so a paged player's `clicks` stay 0
(unless stock did not place its page: it then has one page and counts them).
On a player of one page stock still receives the click; on encoder 4 that is
stock's toggle of the fourth control (its hold switch: it sets that control to
its first or last value) and Maestro's hold-mode callback, which the SDK's turns
otherwise bypass, as without the SDK: a player that counts `clicks[3]` gets both
with every click. A player that acts on encoder 4's click itself declares
`"press": "click"` at the top of `definition.json` (one page of up to
four parameters): its presses are then only clicks, and encoder 4's click no
longer runs the toggle or the callback, which would otherwise flip whatever the
click did (a latch the click turns on, the toggle turns off).
Keep the last counts in `State` to see new ones.


Shift values and counters live beside `State` in the player object: they
start at the row's defaults and zero when the player is built (chosen, or a
project loads) and are **not saved with the project**, unlike the controls
(a one-page player can keep its row with the pattern: [`saveShift`](#a-players-lifecycle)).
Not verified on a device: that stock's Maestro controller reaches the SDK's
turn hook while Shift is held (if it does not, Shift turns do nothing), and
that stock delivers keyboard notes to the player while Shift is held. Shift +
encoder clicks and key events other than notes are not available to players,
except Shift + minus and Shift + plus, which a player can take
([Shift buttons](#a-players-shift-buttons)); the -/+ keys alone stay
stock's octave change, which `lowest_key` follows.

### A player's track instrument

A player declaring `"resources": {"trackInstrument": 1}` also receives `Controls.instrument`, the kind of instrument its track
holds, as stock classifies it:
`opxy::player::InstrumentKind::DrumInstrument` for stock's drum sampler, its drum synth or an
SDK drum kit, `InstrumentKind::OtherInstrument` for anything else (a synth, the keyboard
sampler, a sample engine, an empty track) and on a track outside the eight
instrument tracks. A player can then behave differently on a drum track, for
example playing fixed pads (keys 53..76) instead of notes of a scale. Like
`shift`, the GUI publishes it once per frame for every instrument track and
a callback reads the latest, so after the track's instrument changes, `press`,
`update` and `display` see the new kind within a frame. A sample engine that
forks the drum sampler reads `InstrumentKind::OtherInstrument`: stock does not classify it as
a drum.

Check `hasTrackInstrument()` before interpreting `instrument`. The SDK links
the [instrument service](../abi-1.2.1.md#players-track-instrument) on demand.

### Frame clock and focus

An SDK 2.1 player with its own page can request `"playerUiClock": 1` and
`"controlUpdates": 1` in `resources`. Accept `const opxy::player::UiControls&`
in the callbacks that need the clock. Other callbacks can keep taking
`const opxy::player::Controls&`. A separately installed player that uses
the clock needs loader 1.13 or later.

- `ui_frame` counts GUI frames even while playback is stopped. It wraps.
  Use unsigned differences between visible frames for animations.
- `ui_focused` is 1 when this track's player owns the visible Maestro page.
- `ui_focus_epoch` changes on a focus switch or a rebuild of the same player.
  Cancel pending gestures when focus is lost or the epoch changes. Compare
  the values for equality because the counter can wrap.

A new visible frame or loss of focus lets the sequencer call `update`
while idle. Hidden players still receive normal control and musical events.
Several frames can pass between updates. The clock never advances musical
steps. The browser preview stops advancing its clock while hidden.

### A player's lifecycle

For the v2 contract see [Player lifecycle](../player-lifecycle.md).

A note player can request three options in `resources`, each 0 or 1. A player declaring one
compiles its own code with it, and its build links the `player_lifecycle`
service ([firmware](../abi-1.2.1.md#players-lifecycle)). Every other player, in
any build, keeps its code exactly as without them, and a build without a
declaring player links nothing of it: its firmware is the same as without the
feature.

**`controlUpdates`.** Stock steps a player only while it holds a chord record,
so without this option `update` reads a turn, a Shift + turn or a click made
with nothing sounding only at the next key. Stock asks every track's player
once per sequencer tick whether it holds one, playing or stopped. With
`controlUpdates`, while stock will not step the player (no chord record held,
and with `lifecycle` not running), the SDK drains `update` before answering
whenever the controls it reads (`value`, `shift_value`, `shift_turns`,
`clicks` and, with [Shift buttons](#a-players-shift-buttons),
`shift_presses`, with [encoder turns](#a-players-encoder-turns), any
turn) differ from those the last drain read, and once after the player is
built, before any turn. With no record held an update can release nothing, so
such a drain only reads; a player stock steps keeps draining right before each
step, as without the option. No step is added and no tone moves: stock's clock,
and when every tone sounds and ends, are as without the option. Drains run on
stock's sequencer thread, as every other drain does; on the OP-XY that thread
runs on the GUI processor. `update` may be called with no root held;
an update naming a root that is not held changes nothing, as before. A control
that changes and changes back before the next tick is not seen, and one that
does not move (a turn at the end of its range) is not a change.

**`lifecycle`.**
- All-notes-off (the transport stopping, switching the player off) also clears
  the chord records, as stock reset does. `reset` (or the SDK's zeroing) has
  forgotten every root then, so a record whose key is already up could never
  be updated or released: its tones would hold, and its record slot be lost.
- Reset and all-notes-off keep a copy of `State`, and of the shift row and click
  counts beside it, as they left them, one per track and player. Whenever the
  player is built on that track again, the SDK restores that copy, so it keeps what its
  `reset` keeps (its settings, a sequence, a drawing): choosing it from the
  track's player menu after another player, or switching to a pattern whose
  track has it after one with another player. A pattern switch that keeps the
  same player on the track builds nothing, and `State` stays as reset left it.
  So a track's copy is shared by its patterns. The copies are not saved with
  the project (a player declaring [`projectState`](#a-players-project-state)
  saves its own bytes) and last until another project becomes active or the device
  restarts; before the first copy a player starts from a zeroed `State`.
- Choosing the player again from the menu also brings back its four
  parameters (and with `saveShift` the shift row) as they were when the menu
  switched it away, in place of the defaults stock stores; the first time it is
  chosen on a track, or after it left only through a pattern switch (whose
  pattern keeps its words), it gets the defaults as before.
- When another project becomes active (loaded, the workspace at startup
  included; a new project too, as read from stock's code), every SDK player
  is built again from a zeroed `State` for it and every copy is forgotten, so nothing carries from one project into another. Without
  `lifecycle` in the build, a player keeps its `State` through a project load
  when the new project has the same player on the track, as stock keeps the
  object.
- An optional `bool running(const State&)` keeps the player stepping without
  a chord record, for an engine that moves on its own (physics, a free-running
  clock): `update` runs before every step, as with a held chord. It is not
  asked from a reset or an all-notes-off until the next press, so stopping
  the transport or switching the player off stops it. A taken press with no
  chord record held, even one that sounds nothing, restarts stock's clock, as
  stock's own press does (its steps from the press with the transport stopped,
  the song's while playing), so a press's tones sound when they would without
  `running`. Starting the transport zeroes every player clock's start
  (`8d57ee34`) and the tick counter, so steps follow the song, as for a stock
  player.
  A player defining `running` must declare `lifecycle`: without it the SDK
  would never ask, and such a player is refused.
  `"runAfterReset": 1` (with `lifecycle` and `running`) keeps
  asking `running` after a reset or an all-notes-off, so an engine that moves on
  its own keeps moving through a transport stop, a mute or the player switched
  off and on; it stops once the player is off in the track's pattern (stock's own
  test before it routes a note to the player, `8d586150`), as any other player.
  a lifecycle player can define `void step(State&)`. It runs
  once per sequencer step, before control updates and stock playback. Use
  `running` to keep that clock active until the last delayed event has finished.
  A key press, release or control-only update does not advance this callback,
  Reserve the name `step` for this exact signature in the player namespace.
  a `step` in a player that does not declare `lifecycle`.

**`saveShift`.** A player's shift row starts at its defaults whenever the player
is built (chosen, or a project loads) and is not saved. With `saveShift`, a
player with a shift row and one page keeps it in its parameter words 4..7,
which stock saves with the pattern as it saves the four controls:
`Controls.shift_value[k]` is word `4 + k` (and `value[4 + k]` holds the same
word), Shift + encoder `k` edits it through stock's parameter setter one
choice a detent, and choosing the player stores the row's defaults there with
the four controls' (its catalog defaults). It is per pattern, as the controls
are. `shift_turns` and `clicks` are counters and are not saved. A project saved
before the player declared `saveShift` opens with what its words 4..7 held
(0, the first choice), not the row's defaults. A paged player's words 4..7 are
its second page, so stock has no room for its shift row: `saveShift` is refused
there, and with no shift row.

Not verified on a device: none of the three options has run on an OP-XY. That
stock asks every player once per tick while the transport is stopped is read
from stock's code (the per-track player clock `8d57e9fc`, called for all
sixteen tracks from the sequencer's tick); with stock's flag at `86bd0094`
set it skips the steps, but not the question, while the transport is stopped.

### A player's Shift buttons

A player declaring `"resources": {"shiftButtons": ["minus", "plus"]}` (either
or both, each once) takes those buttons pressed while
Shift is held on its own page: each such press adds one to
`Controls.shift_presses[b]` (a wrapping byte count; `b` is
`opxy::player::minus_button` or `plus_button`), and stock receives neither the
press nor its repeats nor its release, so it does nothing of its own with them.
Keep the last counts in `State` to see new ones, as for `clicks`:

```cpp
const u8 minus = controls.shift_presses[opxy::player::minus_button];
if (minus != state.last_minus) { /* act once per press */ state.last_minus = minus; }
```

A press counts only while all of these hold when it arrives: Shift is held,
stock takes key input, no menu or overlay is open over the player page, the last
GUI frame showed the player page (the page a
player's own page replaces), and the selected track's player is this one and
declares that button. Any other press is stock's, as is a press of a button
the player does not declare: the -/+ keys alone keep changing the track's
octave (`lowest_key` follows it), and Shift + a button stays stock's on every
other page and track. A press stock received keeps its repeats and release with
stock even if Shift is pressed meanwhile; a taken press keeps its release from
stock even if Shift or the page changes before it is let go. Other players see
nothing of another track's presses.

The counts live beside `State`, start at zero when the player is built (chosen,
or a project loads), are not saved, and with [`lifecycle`](#a-players-lifecycle)
are kept and restored with it. They arrive like the other controls: at the
next `press`, `release` or step, or, with
[`controlUpdates`](#a-players-lifecycle), at the next sequencer tick
with nothing held; a player that should act at once on a press with nothing
sounding declares both.

Declare `shiftButtons` to link the [button service](../abi-1.2.1.md#players-shift-buttons).
It sees queued keys before the extension key router.

Not verified on a device: none of it has run on an OP-XY. What stock itself does
with Shift + minus or plus on the player page is not known from its code (its
top controller's shifted key handler, then a global one); a declaring player
gives that up on its own page.

#### A player's project state

A player declaring `"resources": {"lifecycle": 1, "projectState": 1}` (`projectState` needs `lifecycle`) keeps its own bytes with the
project. It defines two more functions beside `press` and `release`:

```cpp
// Writes at most `capacity` bytes and answers how many; 0 saves nothing.
// An answer above `capacity` says the state does not fit: write nothing then.
u32 save(const State& state, u8* out, u32 capacity);
// The bytes save gave, on a zeroed State; false leaves State zeroed.
bool load(State& state, const u8* in, u32 size);
```

- **Saving.** Whenever stock saves the project, the SDK calls `save` for the
  player on each instrument track (0..7) that declares the option, on a copy
  of its `State` taken just before. `capacity` is
  `opxy::player::project_state_bytes`, 1024. The bytes go into the project's
  [companion](../projects.md#open-xyplayers). A track whose `save` answers 0, or
  more than the capacity, is saved without state: its bytes are never cut
  short. The copies `lifecycle` keeps of other declaring players
  the menu switched away from on the track are saved too (their `save` on the
  kept `State`, and their eight words), in the room the companion has left
  ([kept copies](../projects.md#open-xyplayers)), and a load makes them the
  project's kept copies again: switching back after a reopen or a project
  change restores them as a switch within the session does.
- **Loading.** When a project whose companion matches it becomes active, the
  first build of each track's player (the SDK rebuilds every SDK player for the
  new project, [lifecycle](#a-players-lifecycle)) calls `load` with the
  bytes that track saved, if the player there has the saved player's ID. A
  project saved without them (before the player declared the option, by stock,
  or with a companion that no longer matches) opens with a zeroed `State`, as
  every player did before.
- **Format.** The bytes are the player's own: put a version byte first if the
  layout may change, and have `load` refuse what it cannot read. Keep only what
  must survive (a sequence, a drawing, settings), packed, within 1024 bytes
  (or the room declared below); `State` itself may be larger.
- **Threads.** `save` runs where stock saves, on the GUI, while the player keeps
  running on the sequencer, on a copy of `State` that no change overlapped:
  every SDK entry that may change a declaring player's `State` (press, release,
  a step, a drain, reset, all-notes-off), and every build on the track, runs
  inside an odd count, and the copy is kept only when the count was even before
  it and the same after, with the same player still on the track. When no such
  copy comes in eight tries (the save began inside a change the GUI then holds
  up) or another player took the track, the track keeps the bytes last saved or
  loaded for that player there, or is left out when there are none; never a
  half-changed copy. `load` runs on the sequencer, in the build.

##### More room

A player declares the most its packed bytes can need,
`"projectStateBytes": n` (1 to 4096, with `projectState`), when that is more than 1024, or less, to leave room for other players. Its `save` then gets `capacity` n, and the SDK keeps and gives back up to
n bytes for it, in `tracks` and in kept copies; every other player in the build
is still given, and read back, 1024. Size the declaration from the player's
proven worst case, so `save` never has to leave anything out. A player declaring
more than 1024 brings the service's buffers for it in its own object: each track's
bytes, its save's output, the kept copy being read and each track's staged kept
copy, about 18 times its room (67 KiB at 3728). That memory counts as the player's
own, in the builder's and the site's figures for it, and only a build with the
player has it; the service itself keeps its 1024-byte buffers. In the project's
companion each track takes the bytes its player saved, not its room. When the
players and their kept copies do not fit beside the step locks, they all go to
the project's [players' part](../projects.md#players-part) (`song@players.oxy`), never cut
short; a build refuses a collection whose players could outgrow that part, or
whose machines would leave the step locks less than their most. A player cannot
declare `stateExtraBytes` with `globalState`: `save_global` runs on a `State`
outside any track, whose extra bytes would be another `State`'s.

A project load stages each track's kept copies before installing them, in 5,024
bytes of the track's slot. Each copy takes 44 bytes plus its bytes rounded up to 4;
a copy that did not fit would be left out whole, and that player's state on the
track lost. So a build refuses a collection whose `projectState` players at rooms
up to 1024, each counted at its room (1024 unless declared), need more than 5,024
bytes together; a player with more stages its own in its own buffers. For example,
four players at 1024 and two declaring 3 and 4 bytes need 4,368, which fits; five
at 1024 and the two small ones need 5,436, which is refused. A player whose bytes
are always few declares that, so the others keep their room. A
project saved with more than 1024 bytes for a player opens with that player
zeroed in a build that does not declare the room. Without such a player the
service is compiled as before, byte for byte.

The `player_project` object is shared: a collection has one. A sized player, or a
player with [extra state](#extra-state), changes it for the whole collection: it
lists each such player's ID and room, and finds a listed player's buffers and banks
through that player's calls, so a selection without the player links as well. Its
size is the default's, give or take that list. An [encrypted site bundle](../catalog.md#encrypted-site-bundles)
with a sized player seals only against a site without a `projectState` player,
where the object is the bundle's to add. Against a site with one, `seal` refuses
it, because the site's object would change. Adding a public `projectState`
player to a site later means resealing every such bundle against the new site kit.

##### Extra state

`State` has at most 2048 bytes. A player that must keep more on a track, for
example the edits of patterns it cannot fit in `State`, declares
`"stateExtraBytes": n` (1 to 4096, with `projectState`).
The SDK then keeps n more bytes for it on each instrument track, and
`opxy::player::state_extra(&state)` gives the ones that go with a `State`:

```cpp
// The track's: for the live State, a kept copy of it, and the State a project load fills.
// For the State save runs on (the SDK's copy), the copy of the track's bytes taken with it.
u8* more = opxy::player::state_extra(&state);
```

They follow `State` wherever the SDK copies it: a project save copies the track's
bytes beside its copy of `State`, inside the same unchanged writing count, so
`save` sees both as they were together; a kept copy keeps its track's. They are
not zeroed with `State`: a zeroed `State` (a new build, a failed `load`) must
mean they hold nothing, so keep in `State` whether they hold anything, for
example an ID written in both (a `State` copied to another track then finds
bytes that are not its own). On a host (the player's tests and page preview)
each `State` address has its own bytes, zeroed at first use, and
`opxy::player::state_extra_copy(&to, &from)` gives a copy the original's. Size
the project room so `save` can write all of `State` and the extra bytes that matter.
The player object keeps
nine banks of n bytes (one a track and the save's copy), counted as its memory, and
the shared `player_project` object lists the player, so the same sharing applies as
for [more room](#more-room). Every other player, and its units, is unchanged.

The SDK links the `player_project` service only with a declaring player
([firmware](../abi-1.2.1.md#players-project-state)); every other player, and
every build without one, keeps its code as without the option: the shared
startup object is the same either way, its calls into the service resolving to
a no-op at link time, so a build without a declaring player pays no RAM and no
companion bytes. The companion takes at most about 11.4 KiB for eight such
tracks; the service keeps about 11 KiB of RAM (the loaded bytes of eight
tracks, one `State` copy and one output buffer).

#### A player's pattern loop

A player declaring `"resources": {"lifecycle": 1, "patternLoop": 1}` may define

```cpp
void loop(State& state, bool start);  // or void loop(State& state);
```

The SDK calls it on the sequencer, as it calls `press`, right before the first
sequenced note of each new pass through the track's pattern and of each
transport start, so a player can return to a known state (reset a generator,
empty what earlier passes added) before that note arrives. A note begins a new
pass when the track's previous sequenced note was at a later step of the pattern,
or at the same step earlier in the song; the notes of one step (a chord) count once.
It begins a transport start when the song position went back since that note,
or it is the track's first sequenced note since boot; `start` tells the two apart. A pass or a start with no
sequenced note on the track is not seen. Notes played by hand, from the keyboard
or MIDI, never call it, and neither does recording them.

The check runs at the sequencer's lock pass for each step note, a site the
step-lock handles share ([firmware](../abi-1.2.1.md#players-pattern-loop)): a few
compares a note, and a call of `loop` only on a new pass.

#### A player's global state

A player declaring `"resources": {"lifecycle": 1, "projectState": 1,
"globalState": 1}` keeps up to
`opxy::player::global_state_bytes` (2048) device-wide bytes: one set for every
track and every project, kept in user storage across restarts. It defines

```cpp
// The device-wide part of State, at most `capacity` bytes; a larger answer keeps nothing.
u32 save_global(const State& state, u8* out, u32 capacity);
// Replaces the device-wide part of State with `in`, leaving the rest; size 0: none stored yet.
void load_global(State& state, const u8* in, u32 size);
```

- **Taking.** On the sequencer, before each press and each drain, the player is
  given the stored bytes whenever they changed since its `State` last took them:
  after each build, at the first GUI frame after boot (when the SDK reads them),
  and after another track's edit. Size 0 means none are stored yet (a first boot,
  or files that can't be read): the player's own defaults.
- **Noticing.** Every 30 GUI frames the SDK runs `save_global` on a copy of each
  declaring player's `State` (taken as the project save takes it). Bytes that
  differ from the stored ones, from a player that took the latest, become the
  stored ones, and every other track's player takes them next.
- **Writing.** 60 GUI frames after the last change the GUI writes them to
  `user/<id>.g0` or `user/<id>.g1`, whichever the last write did not use, with a
  header (format 1, a sequence number, the count and a checksum). A boot reads the
  valid file with the later sequence number; a write cut short leaves the other.
  Nothing is written from the audio side.
- **Format.** The bytes are the player's own: put a version byte first and have
  `load_global` fall back to its defaults for what it can't read.

The service keeps about 10.5 KiB of RAM for one declaring player (two copies of
the bytes, a `State` copy and an output buffer), 4 KiB more for a second; a
build holds at most two.

#### A player's encoder turns

A control word stops at its ends: an enum's at its first and last choice,
any other mapping at 0 and 1. A player that reads turns as movement (a jog, a
crank, a cursor, a pen) from the change in a word therefore stops seeing turns
in one direction once the word reaches that end, however far the thing it moves
still has to go. A player declaring `"resources": {"encoderTurns": 1}` gets `Controls.turns[row + k]` instead: the signed detents of
every turn of encoder k without Shift on its page (every turn, on a player
without a shift row), summed and wrapping, where
`row` is 0 on the first page and 4 on the second (as `shift_turns` for Shift +
turns). The encoder still edits its control as before; the count moves with
every detent whatever the control does, including an absent slot's encoder.

`Controls.turned[row + k]` is what most players want: the detents since the
counts the player was last handed in a `press` or an `update` (`update` only
where the player defines one; the first `update` of a drain, after which the
rest of that drain see 0, so each detent arrives once): the 16-bit difference of the
counts, right for up to 32767 detents either way between two takes (more wraps). Act on
it in each of them and keep nothing in `State`:

```cpp
if (const i32 detents = controls.turned[0]) jog(state, detents);
```

The SDK keeps that mark beside `State`, outside it, so nothing that changes
`State` changes it: a Stop or all-notes-off (the player's `reset`, or the SDK
zeroing a `State` without one), a lifecycle restore, a project's saved bytes.
Every build of the player (chosen, a project loading, and with
[`lifecycle`](#a-players-lifecycle) a build that restores `State`)
starts the counts and the mark from zero, so a build is never a turn, and a
turn after a Stop always arrives. `display` gets the turns not yet taken in
`turned` and takes none, so a page can show them ahead of the sequencer. A
player that ignores `turned` in a `press` (or an `update`) loses those detents:
the next one counts from there. The counts and the mark are not saved; a player
that keeps its own copy of `turns` must not save it either (the next build
starts from zero), and should clamp a difference, since a count can move far
while the player does not read it.

An encoder that should only count for a while (a jog that must not drag the
control it shares with a setting) is kept from editing its control by an
optional `u32 turns_only(const State&, const Controls&)` (or
`u32 turns_only(const State&)`) in the player's namespace: bit `row + k` set, a
turn of encoder k without Shift (or with it, on a player without a shift row) is
counted and edits nothing; the word, and the
pattern that stores it, stay as they were. The GUI asks it on every such turn,
before the next tick has run, reading `State` as the sequencer may be changing
it, so answer from a single field. The `Controls` it is handed are the ones that
tick will read: a Shift-row turn made since the last tick is already in
`shift_value` (and this turn's detents in `turns`), so a mode the player enters
from its Shift row on that tick can answer from the control rather than from
`State`, which has not seen it yet. A turn of such an encoder edits nothing
whether or not it carries detents (a continuous control's editor moves its word
on motion alone). The SDK calls whatever `turns_only(state, controls)` finds
through `State`'s namespace, else whatever `turns_only(state)` finds, returning a
value convertible to `u32`; one it cannot call either way (another namespace,
other parameters) is never asked, as if there were none, and every turn edits
its control.
They arrive like the other controls; with [`controlUpdates`](#a-players-lifecycle) a turn drains `update` at the
next tick even when its word did not move.

When `hasEncoderTurns()` is false the counters read as zero.

Not verified on a device: none of it has run on an OP-XY.

#### A player's note source

A player porting a hardware sequencer may treat a note differently by where it
came from: take a key of the OP-XY's own keyboard as a command while it plays
the notes MIDI in sends, for example. A player declaring
`"resources": {"noteSource": 1}` reads, in
`press` only, `Controls.note_source`:

Use `opxy::player::NoteSource` and its scoped values.

- `NoteSource::SequencedNote`: a step of the track's pattern, played back.
- `NoteSource::KeyboardNote`: a key of the OP-XY's own keyboard (a held key replayed when the
  octave or the selected track changes reads the same).
- `NoteSource::MidiNote`: a note-on from MIDI in, on the selected track or on the track its
  channel names.
- `NoteSource::OtherNote`: anything else that reaches the player. Stock hands a player no
  other kind of note on OS 1.2.1, so a player sees it only outside `press`.

Stock tells the player only whether a note is played live (`flag`): a key and a
MIDI note look the same to it. The SDK reads where the note came from out of
stock's own note start, right before stock calls the player
([firmware](../abi-1.2.1.md#players-note-source)), so the kinds above are stock's
own and do not depend on the track's instrument: a drum track's pads, a synth's
keys and a sample engine's read alike. In `update`, `display` and every other
callback `note_source` is `NoteSource::OtherNote`.

Declare `noteSource` before relying on the field. The service links only when requested.

Not verified on a device: none of it has run on an OP-XY.

#### A player's tone pitch

A player declaring `"resources": {"tonePitch": 1}`
can move the sound of each tone of a `Plan` (from `press`, or an `Update`'s
plan) by a number of semitones while the instrument still takes the tone's
`pitch` to choose what plays:

```cpp
const i32 tone_offset_most = 48;
struct Plan {
    u32 count;
    Tone tones[max_tones];
    i8 offset[max_tones];   // offset[i] moves tones[i]; -48..48, 0 leaves it as it is
};
```

The SDK sets every `offset` to 0 before calling `press` or `update`. A drum
track's pad keeps its sample (or its kit key its model and controls) and plays
it higher or lower; a synth plays the transposed note. The tone's `pitch` stays
the key stock starts, holds and releases, so its release ends exactly the voice
it started, and two tones of one chord need different pitches as before.

The offset scales the pitch stock computes for the voice (its phase increment)
by 2^(offset/12), on every kind of instrument, wherever stock computes it: at the
voice's start, and at a legato retune, where the voice takes the offset of the
key it glides to. By instrument, as read from stock 1.2.1
([firmware](../abi-1.2.1.md#players-tone-pitch)):

| Track's instrument | What moves | Verified |
| --- | --- | --- |
| Drum sampler | The pad's sample playback rate (its tuning and the track's transpose kept) | By reading; host test of the scaling |
| Drumline | The rate stock gives the drum synth's voice; whether every Drumline engine follows that rate was not traced | By reading the rate only |
| SDK drum kit | `pitch` in the kit's `render`, which stock's drum voice derives from the same rate; a kit that computes its rates from its key reads the offset itself ([kit's tone offsets](drum.md#a-kits-tone-offsets)) | By reading; host tests of two fixture kits' phase |
| Synth (stock or SDK) | The note's pitch | By reading |
| Keyboard sampler and SDK sample engines | The pitch increments the engine receives | By reading |

A kit or sample engine that ignores `pitch` does not move. Nothing else changes:
the key, its velocity, timing and release are the tone's.

Limits:
- A voice keeps the offset it started with (or took at a legato retune) while it
  sounds; a new note-on of the same key by anything else (a step of the
  pattern, a key, a tone without an offset) plays unmoved.
- A tone's offset reaches only the note-on that follows its message; if the end
  message sent after the tone's note start were lost, the track's next note-on
  would take the offset instead.
- Tones of an `Update` with `UpdateMode::Add` keep the offsets their pitches already had in
  the chord; new pitches take the plan's.
- Offsets past ±48 are held at ±48. An offset can move a voice above any rate
  stock's own keys reach (a drum sampler pad at +48 plays its sample 16 times
  faster); only the largest increment stock can represent caps it.

`offset` follows `tones` (`Plan` is then 44 bytes). It exists only for a player
declaring `tonePitch`: the SDK compiles that player's own code with it and links
the tone pitch services: eight hooks, 1.3 KB of audio-side state and two messages
around each tone that has an offset. Every other player keeps its `Plan` and its
code exactly as without it, and a build without a declaring player links nothing
of it. In a build with the service, on the audio processor each note-on costs
about 25 more instructions and each computation of a voice's pitch about 60, or
about 120 for a key with an offset. Stock computes it at a voice's start, at a
legato retune, and in each block for every sounding voice of a track whose pitch
it recomputes. On the GUI each tone a declaring player starts costs about 10,
and one with an offset two more messages to the audio processor.

Not verified on a device: none of it has run on an OP-XY. Not established from
the firmware either: whether a key or MIDI note started on another GUI task
between a tone's offset message and its note-on could take the offset, and how
stock's message queue behaves when a dense chord of moved tones fills it.
