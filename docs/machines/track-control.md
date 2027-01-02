# Track control

Read [the machine contract](../api.md), [parameters](../parameters.md) and [features](../features.md).
For a custom page, accept `const opxy::SynthScreenInput&` in the drawing callback.
See the [display guide](../display.md) for the generated frame and borrowed inputs.

Use `"kind": "controller"` with `"sdk": "^2.0"` in `machine.json` for a machine
that steers other tracks from an [Aux track](#aux-tracks). Use an
[extension](../extensions.md) for firmware behavior that runs without a track assignment.

Controllers share the synth engine and display interfaces. Supply a silent voice.
Omit instrument output settings, release callbacks, instrument page hiding, audio
telemetry and track stages. Existing SDK 1.x `"kind": "synth"`
machines with an Aux assignment keep their IDs, presets and project layout.
The builder lists both forms under **Controllers**. On the device, select
track 12 (CV) and press Shift + M1. Instrument tracks 1–8 exclude both forms.

Put controller presets in `definition.json`. The instrument preset folder in
`machine.json` does not apply to controllers.

A schema 2 definition declares
`"trackControl": {"stateBytes": n, "stateAlignment": a, "unique": true, "aux": ["externalCv"], "writes": ["modulate"]}`
in `resources`, and supplies
`control.cpp` with:

```cpp
struct ControlState { ... };  // trivial, standard-layout; starts zeroed
void control_reset(ControlState& state);
void control(ControlState& state, const opxy::track_control::Input& input, opxy::track_control::Overlay& overlay);
```

In SDK 2.x, omit `writes` for a read-only controller. List only the operations you need.

| Operation | Permission |
| --- | --- |
| `modulate` | Apply temporary parameter overlays |
| `play` | Send live notes or route live input to instruments. Routing also needs `inputNotes` |
| `store` | Save parameter edits on the target track |

The adapter discards requests without permission before the host applies them.
Live input (`inputNotes`) and controller state (`savedBytes`) are independent.

With `"pageKeys": true` in `trackControl`, the machine's own page can take the keyboard, the track, step, page and
transport keys and the encoders' presses, and light the steps (`Input::keys`, `Overlay::own_keys` and the fields after
them in `opxy/track_control/TrackControl.hpp`). What a page doesn't ask for stays with stock. Such a machine's file needs
interface 1.3; every other file keeps the version it needed.

None of these permissions writes sequencer notes. SDK 1.x Aux synths keep their
existing access.

`opxy::control::project_name(out, capacity)` copies the open project's name, and follows a rename. It answers 0 while a
project loads. A machine file that calls it needs interface 1.4.

`opxy::control::project_copied()`, inside `control_load` only, says whether the project is a copy of one that is still
there. A machine that keeps a file of its own outside the project makes the copy one from it: the answer is a number to
name it by, the same each time the copy is opened until it is saved. It is 0 for any other project. A machine file that
calls it needs interface 1.8.

[TrackControl.hpp](../../sdk/include/opxy/track_control/TrackControl.hpp) defines the types.
`control` runs on the GUI side while its machine holds
an aux track ([aux tracks](#aux-tracks)): on a stock GUI tick 2.9 ms after
the last run (once an audio block, on average), or on the next
tick when a key, a turn or a note waits, another track is selected, the sequencer
starts or stops, or stock sets a value a machine overlays. `input.elapsed_us` is
the time since the last run. Currently only track 12 is supported,
so one controller runs in each pattern. `unique: true` is required: it has one
`ControlState`. `opxy::control::copies(track)` reports the number of tracks
holding that machine (browser previews answer 1). `control_reset` runs before
its first call and whenever it arrives on a track.

| `Input` field | Contract |
| --- | --- |
| `track()` | The typed auxiliary track the machine holds |
| `value(track, word)` | Every track's 58 live parameter words (`all_tracks`, 16; aux tracks are 8..15), as stock sets them (edits, parameter locks, sequencing), without any machine's overlay. Indices 0..7 are the engine's controls; the rest are stock's own track parameters, in stock's units. The machine's own engine controls are the values its page shows, including its LFO. A track that is neither selected nor held by a machine with track control is read every fourth run |
| `elapsedMicroseconds()` | Microseconds since the previous tick, from the core clock: 0 on the first tick after a reset, at most one second |
| `transport()` | The project's tempo in tenths of BPM (0 when unknown), the song position in 96ths of a quarter note, which advances only while playing, and whether the sequencer plays |
| `pageKey()` | Last directly handled page key since the last tick: 1..4 for M1..M4, or 0. M1 returns to the machine page; M2/M3 leave the current page alone. With `sharedLfo: true`, M4 belongs to the shared LFO and is not delivered |
| `isMuted()` | 1 while the machine's track is muted in the current scene (aux + track key, or the mixer). As with stock's brain, a muted machine has no effect: none of its overlays apply. It still runs, so its page can say so |
| `isShiftHeld()` | 1 while Shift is held |
| `turns()` | While the copy takes its own turns (below): up to 16 turns of its track's encoders since the last tick, oldest first, each the parameter slot its position shows (0..7, after presses) and a direction: the detents it covers, signed, ±1 for a slow detent and up to ±8 when turned fast |
| `notesOverflowed()` and `notes()` | With `"inputNotes": true` in `trackControl`, up to 32 live note presses and releases received on this selected aux track since the previous GUI tick, oldest first. Each gives an integer note ID, velocity and `pressed`; release velocity is zero. `notesOverflowed()` is 1 when more arrived. Input is observed before stock handles it, including while stopped; sequencer notes are not included |

The integer note ID comes from stock's live-input call, not a pitch-wheel
value or measured sounding frequency. Earlier stock input processing may have
transformed the note. A machine receives no events for other tracks, after it
is no longer selected, or after a project change; a bounded queue can drop
events on overflow. The events alone do not sound notes. To forward them, set
`overlay.route(target)` each tick with an `opxy::hardware::InstrumentTrack`.
Call `overlay.clearRoute()` to stop forwarding. The SDK forwards presses and releases through stock's live note
service, without recording them. It releases routed notes when the selection,
route, machine, project or mute changes, or if input overflows. Routed notes
share the existing output capacity and may be dropped when it is full. This
routing requires `inputNotes`. SDK 2.x controllers also need `"play"` in `writes`.

`overlay` arrives empty; `overlay.add` appends up to 64 entries, each a
track, parameter index and value for this tick. Entries for the machine's own
track or outside the table are ignored, the last entry for a parameter wins and
negative values count as 0. When two machines overlay one parameter, the one on
the later track wins. A parameter no machine overlays any more returns to
stock's value. Overlays are live values only: saved projects keep stock's
values, and an edit or parameter lock under an overlay reaches `values` on the
next tick. Pages show an overlaid parameter's overlay, whether or not the
sequencer plays; for a moment after the parameter's encoder is turned, they
show the track's own value, which the turn changes.

A step's parameter lock plays as written: while a lock holds a parameter, no
overlay is written over it. The lock ends when stock sets the parameter to
something else, a step (24 ticks) after it was written if the track then plays
its own value, or when the sequencer stops; the next tick overlays it again. Loading or creating a project discards outstanding overlays.
Like the display, `control` is bounded
and allocation-free; it is not an audio callback. Browser previews do not run
it.

A machine can play notes on instrument tracks: `overlay.play(track, pitch, velocity, length_us)` appends up to 32 a tick, for tracks 0..7,
pitches 0..127, velocities 1..127 and lengths above 0; others are dropped. The
SDK starts each at once through stock's live note-on, as the track's keyboard
would play it, so the track's own machine sounds it, but stock never records
it. The SDK ends each note after its length (at most eight seconds), when the
sequencer stops, when a project loads, or when the copy leaves its track, and
a note on a track and pitch the copy already holds ends that one first. At
most 32 notes from every machine sound at once, and none starts while stock's
table of sounding notes (50, shared with the keyboard and the sequencer)
holds 32 or more, so the keyboard and sequencer always keep 18; notes over
either limit are dropped. Stock tells the SDK's notes from the keyboard's only
by track and pitch: a key held on the same track and pitch can end the
machine's note, or the machine's note-off can end the key's. A muted machine
plays no notes, and its sounding notes end. Notes start on GUI ticks, so a
machine that follows `transport()` plays each when the first tick after its
time arrives.

Calling `overlay.captureTurns(true)` asks for the machine's own encoders
for the next tick: while it does, a turn of its track's encoders on its page
edits nothing and arrives in `turns` instead, so the machine can give its pages
controls of its own (with `hidePages`, the pages it hides can be its own).
Presses still switch alternates, and Shift does not change the slot. Turns
wait for the next tick for one track only: turning a second track's encoders
first drops the first track's. A project load or a change of controller hands
the encoders back to stock until the active controller asks for its own turns.

A unique machine can keep data with each project, such as Morphose's states.
It adds `"savedBytes": n` (1..8192) to `trackControl` and supplies:

```cpp
u32 control_save(const ControlState& state, u8* data, u32 capacity);  // bytes written, at most capacity (n)
void control_load(ControlState& state, const u8* data, u32 bytes);
```

When stock saves a project, the workspace included, `control_save` writes what
to keep; the SDK stores it in the project's [companion](../projects.md). After
stock loads a project, `control_load` gets those bytes back, or `bytes` 0 when
the project has none (saved before, on stock, or without the machine) or is a
new one, so the machine can start empty. Both run on the GUI side. Such a
machine's `control_reset` runs just before each `control_load`, and when it
arrives on a track only if no load has run since startup: its state is the
project's, through every pattern change.

A machine's control and display are compiled separately, so they share no
variables. The control can pass sixteen words to its display each tick in
`overlay.display()`, which the display reads with
`opxy::control::from_control(index)`: the words of the copy on the selected
track, 0 when it did not run, and always 0 in browser previews.

A controller's display normally appears on its own page.

### Instrument screen

To show the controller's registered page on the selected instrument, add
`"experimental": ["instrumentScreen"]` to an SDK 2 controller's `machine.json`.
Build this controller into the firmware with a unique Aux assignment.
The [loader](../loadable.md) does not export the registration callback to
`.xymod` files. Other machines can still load from files.
No `writes` grant is needed for display.
Keep the callbacks bounded and allocation-free. Both run on the GUI thread.

```cpp
// The decision is available to control() on its next tick.
static bool visible = false;

static bool request(const opxy::track_control::InstrumentFrame& frame)
{
    const auto selectedKey = 1u << (frame.track.number() - 1);
    return frame.heldTracks == selectedKey && !frame.shift;
}

static void selected(opxy::core::Optional<opxy::hardware::InstrumentTrack>, bool shown)
{
    visible = shown;
}

void control(ControlState&, const opxy::track_control::Input&,
             opxy::track_control::Overlay& overlay)
{
    if (overlay.offerInstrumentScreen(request, selected)) {
        overlay.display()[0] = visible;
    }
}
```

Renew the offer each control tick. A false return means the adapter has no
opt-in or a callback is missing. Acceptance registers the pair for the tick.
The compositor makes the final decision each frame.

- `request` runs at most once per eligible instrument frame on M1, M2 or M3.
  The borrowed frame includes the selected instrument (1–8), module, source
  page for this layout, held track keys (bit 0 for track 1), Shift, Tempo and
  Instrument. Return true to offer the controller's own registered display.
- A registered loaded machine can also be the foreground instrument. Treat its
  logical page number as an opaque identifier. It can exceed 65535. The last
  physical slot stays with the loader and the controller keeps its own slot.
- An active player has priority. The controller replaces the selected page at
  the instrument layer, below stock overlays. While drawing that page,
  `from_control()` reads this Aux controller's words. All other pages keep
  their usual data. This leaves input, note routing and parameter edits alone.
- `selected` reports the result even when a page is ineligible. An empty
  track means no instrument is selected. A muted, replaced or duplicated
  provider loses its registration. Withdrawal or a project change clears
  the selection with an empty track and `false`. If multiple Aux hosts
  qualify, the lowest host track wins.

### Resident controller services

An SDK 2 controller can request these experimental features independently
of note input. Give it a unique Aux assignment. Build the controller into
the OS. The loader can still supply the instruments it controls.
A controller that only draws needs just `instrumentScreen`.

For example, to add panel input and show the selected instrument's M1 labels,
use this list in `machine.json` alongside any existing opt-ins.

```json
"experimental": ["instrumentScreen", "instrumentInput", "instrumentMapping"]
```

- **Panel input.** With `instrumentInput`, pass an
  `opxy::track_control::InstrumentInput` as the third argument to
  `overlay.offerInstrumentScreen(request, selected, input)`. Supply a
  side-effect-free `claim`, an ordered batch handler `receive` and a
  `cancel` callback. Release follows the owner of the press. On overflow
  or loss of focus, drop unfinished gestures without committing them.
  The optional active-track tap observer receives the module from key down.
  Both edges still reach stock so its hold menu remains available.
- **M1 mapping.** `instrumentMapping` requires `instrumentInput`, which
  requires `instrumentScreen`. Copy the layout passed to `input.layout`
  before returning. Use the target associated with the turn, including its
  bank and Shift state. Leave unsupported positions to stock.
- **Stored edits.** Add `guardedEdits` and grant `store` in
  `resources.trackControl.writes`. Call `overlay.edits().read(track, word)`
  in `control()`. A successful `write` submission only queues the edit.
  Wait for its completion callback. Retain the confirmed receipt to
  continue the edit, `restore` the original, or `keep` the change. A
  conflicting edit invalidates the receipt. Read again before continuing.
  Check `filterActive(track)` before offering edits on an off page.
  Reading the layout of a background instrument also requires `instrumentMapping`.
- **Performance input.** `performanceSources` requires the dedicated
  Aux 4 assignment (`externalCv`). Renew requests in each `control()`
  callback through `overlay.performance()`. For example, `midi(15)` requests
  CC15 and returns the latest matching value once if available. Use
  `pad(true)` to request pressure. A contact keeps its owner through release.
  Check `waiting` before using a new contact. Only a physical encoder turn
  permits an edit of its Aux lane.
- **Preset pairs.** `presetStorage` grants `overlay.presets()` during the
  GUI control callback. Use `capture` to obtain a project selection. This
  performs no file I/O. Use `scan` only for an explicit user action, with
  two separate equal-sized buffers of 1 to 8192 bytes. A key combines a slot
  from 0 to 98, two lowercase bank letters and a three-letter lowercase
  extension. The SDK owns the file stem. It reserves `morph` for
  `morphcapture` to preserve existing pairs. No `presetPrefix` field or
  arbitrary path is accepted.

Use `PresetIntent::Read` for recall. Check each copy's status, size and
machine-specific format before selecting it. For a save, scan with
`PresetIntent::Prepare` (which can create empty copies), then `write` only
the inactive copy in the same callback. The SDK allows one scan and one
prepared write. It rechecks both copies and the project selection before
replacement and reads back the new file. A failed operation may have
reached storage. Keep the last valid copy and re-read on the next action.
No buffers are retained. The project companion is separate from these
files. Deferred controller data must arrive before initializing empty
scene banks from the current sound.

### Saving controller edits with a project

Editing a scene on an instrument overlay can change only the controller's
saved bytes. Stock can then save the named project while leaving an older
scene in the startup workspace. With `presetStorage`, the SDK checks the
resident controller records after a successful save of the open project.
If they differ from the last workspace save for that project, the next GUI
tick requests a stock workspace save. This needs no extra machine callback.
A project change cancels a pending request.

Keep validated data from `control_load` available to `control_save` even
before the first usable track selection. Returning zero in that interval
can drop the controller's entry on an early workspace save. Discard pending
data when the controller resets or a different project loads.

To check recall, save two different scenes in a disposable project. Edit
only the overlay, overwrite that project and let the save finish. Restart
from the workspace without manually opening the named project. Check both
scenes, save without edits and restart again. Repeat using an AUX capture
that also changes a stock control. The two paths exercise different save
triggers.

### Reading and setting other tracks

A track control machine reaches instrument tracks 1-8 (indices 0..7) through these operations:

| To | Use | Lasts |
| --- | --- | --- |
| Get a value | `input.value(track, word)`: the live word, as stock sets it, without any overlay | Read each tick |
| Read it stored | `input.stored(track, word)`: read an optional signed word from the current instrument pattern | During `control()`, before this callback’s queued writes apply |
| Set it live | `overlay.add(track, word, value)` | This tick only: stock's value comes back when the machine stops adding it, and the project never saves it |
| Set it stored | `overlay.store(track, word, value)` | Until something else sets it: the track's current pattern keeps it, the project saves it and the page shows it, as an encoder edit would |

`input.stored(track, word)` returns an optional signed word. Check it
before reading the value. It can be absent during a project transition.
Use this function only during `control()`.

`store` returns false, and writes nothing, for a track outside 0..7, an index
outside 0..57 or once this tick holds `store_capacity` (16) stored writes. The
SDK applies them in order after `control` returns: it sets the stored value,
then calls stock's setter that an encoder edit ends in, which publishes it, so
`values` holds it from the next tick. It ignores a write to the machine's own
track, and every write while the machine's track is muted; negative values count
as 0. Beneath an overlay of the same parameter, the overlay still plays, and its
release restores the stored value. A step's parameter lock on it plays on as
written; stock's next step plays the stored value. Use `store` for changes the user should
keep (recalling a state), and overlays for movement (a morph or modulation):
each stored write changes the project, as an edit does.

Indices 0..7 are the engine's eight controls, the rest stock's own track
parameters. The SDK does not tell a machine a parameter's label, range or type:
the engine's controls are 0..32767 for whatever the engine on that track names
them, and stock's own words are in stock's units.

### Aux tracks

A track control machine, unique and with its own display, runs on an aux
track: it lists it in `"aux"` (`[12]`, CV) in `trackControl`. That track is the
only one for now, the one whose stock role the SDK keeps silent. Such a machine
is not in tracks 1-8's engine list: it is chosen on its aux track only.

- **Choosing:** Shift + M1 on track 12 opens a list, "engine", with the
  track's stock role (`cv`) first, then each machine that may take it over.
  As tracks 1-8 hold an engine, each pattern holds its own choice: it applies
  to the current pattern, is copied with it and saved with the project, and
  chained patterns switch between CV and the machine. While a machine holds the
  playing pattern, CV and gate stay silent. A new project starts with `cv`.
- **Its interface:** M1 shows the machine's display. Its encoders, clicks,
  fine turns and parameter locks use the machine's controls directly; CV's
  page dispatch does not run. M2/M3 are delivered as `pageKey()` actions and
  do not open stock pages. `hidePages` is unnecessary for an aux replacement.
- **Optional shared LFO:** `"sharedLfo": true` in `trackControl` gives M4 to the
  shared LFO page, naming destinations after the machine's first four
  parameters. By default M4 is another machine action, no stock page is
  exposed, and stock LFO modulation is excluded from the machine's controls.
  The shared LFO uses the track's existing LFO settings.
- **Its controls:** words 0..7 of track 12, so they are sequenced, locked and
  saved like any track parameter, and `values[11]` holds them. Taking a
  pattern over sets the machine's defaults; giving it back restores the role's
  values (a pattern copied from one the machine held takes another pattern's). A project opened with a build that lacks the machine gets the role's
  values back too; one whose [file](../loadable.md) is off or refused [stays the machine's](../projects.md#open-xycontrol), silent. Opened on stock firmware, CV plays the machine's values.
- **Presets:** Shift + track key on track 12 lists presets in two columns, as
  stock's preset browser does: folders, then the presets in them that can run
  on the track. Choosing one gives the track to its machine (or role) and sets
  its controls. The builders install a machine's definition presets as
  `content/aux_presets/<id>/<name>.json` (names lowercased, at most 15
  characters), and `content/aux_presets/cv/init.json` so CV is listed too;
  users add their own as `aux_presets/<folder>/<name>.json` over MTP. Each is
  `{"params": [eight values 0..32767], "platform": "OP-XY", "type": "<machine
  id or cv>", "version": 1}`. Without `params`, a preset only gives the track
  to its machine or role, leaving the controls as they were, as CV's `init`
  does.

It runs on the GUI side like any track control machine; nothing changes on the
audio side but the silenced CV output.
